// Fourteen white keys, each a chord. The colours on the right are the four knobs:
// blue the root, ochre the type, grey the grip, red the note. Hold shift and
// that column becomes the scale, swing, end or now, and a strum. Press ochre
// for fitted or strict, red to hold. With shift, left removes a step, tap red to save
// an altered fingering or hold until EDIT pulses, then release both. Red edits the string, grey
// moves the fret window while editing and on an edited key.

#include "build_r6e_card.h"
#include "shapes.h"

#pragma GCC optimize ("Os")

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

enum { KEY_HELP = 0, KEY_T1 = 6, KEY_T2 = 7, KEY_T3 = 8, KEY_T4 = 9, KEY_LIFT = 10, KEY_DROP = 11, KEY_SHIFT = 38, KEY_LEFT = 36, KEY_RIGHT = 37, KEY_BLUE_CLICK = 54, KEY_BLUE = 61, KEY_OCHRE = 62, KEY_GREY = 63, KEY_RED = 64 };
enum { KNOB_BLUE = 0, KNOB_YELLOW = 1, KNOB_WHITE = 2, KNOB_RED = 3 };
enum { CHART_X = 57, NUT_Y = 46, STRING_GAP = 43, FRET_GAP = 40, FRETS = 5, LAST_BASE = 24 - FRETS + 1, TEXT_X = 310 };
enum { KEYS = 14, STEP_MAX = 32, LENGTHS = 7, SCALES = 10 };
enum { PICK_GATE = 96 }; // One beat per string, independent of step length.
enum { RED_UP, RED_TAP, RED_EDIT, RED_LATCHED };
enum { EDIT_DELAY = 600 };

static const char LOG_FILE[] = "op1f/guitar_chords.cpp";
extern "C" const Op1fCard op1f_card_guitar_chords OP1F_NAMED("op1f_card_guitar_chords");

// Long Play's palette, with the same four encoder colours in hardware order.
enum Ink {
    BLACK = 0, BOARD = OP1F_COLOUR(16,16,24), WAX = OP1F_COLOUR(42,45,52),
    STEEL = OP1F_COLOUR(68,73,83),
    ASH = OP1F_COLOUR(154,163,173), DENIM = OP1F_COLOUR(94,156,201),
    MINT = OP1F_COLOUR(114,184,154), HONEY = OP1F_COLOUR(241,196,101),
    IVORY = OP1F_COLOUR(244,235,215), POPPY = OP1F_COLOUR(255,85,53)
};
static const u16 CHORD_MASK[GC_QUALITIES] = {
    145, 137, 73, 273, 2193, 1161, 1169, 2197, 1165, 1173, 2229, 1197, 1205, 2741, 1717
};
static const u16 SCALE_MASK[SCALES] = { 2741, 1709, 1451, 2773, 1717, 1453, 1387, 2477, 2733, 2485 };
// Inline short names avoid a pointer and a loader relocation per label.
static const char SCALE_NAME[SCALES][5] = {
    "maj", "dor", "phr", "lyd", "mix", "min", "loc", "hmin", "mel", "hmaj"
};
static const u8 OPEN_PC[6] = { 4, 9, 2, 7, 11, 4 };
static const u8 OPEN_MIDI[6] = { 40, 45, 50, 55, 59, 64 };
static const char ROOTS[GC_KEYS][3] = {
    "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
};
static const char QUALITIES[GC_QUALITIES][6] = {
    "", "m", "dim", "aug", "maj7", "m7", "7", "maj9", "m9", "9", "maj11", "m11", "11", "maj13", "13"
};
static const u8 WHITE[KEYS] = { 0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23 };
static const u8 WHITE_CODE[KEYS] = { 39, 40, 41, 42, 28, 29, 30, 31, 48, 49, 50, 51, 52, 53 };
static const u8 BLACK_KEY[10] = { 1, 3, 5, 8, 10, 13, 15, 17, 20, 22 };
static const u8 BLACK_CODE[10] = { 13, 14, 15, 32, 22, 23, 24, 25, 26, 27 };
static const char LENGTH_NAME[LENGTHS][6] = { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T" };
static const u16 LENGTH_PULSE[LENGTHS] = { 96, 48, 32, 24, 16, 12, 8 };
enum { LENGTH_EIGHTH = 1 };

// The last four kinds follow black keys 7..10 in order.
enum { PICK, DOWNSTROKE, UPSTROKE, BRUSH_DOWN, BRUSH_UP, SLOW_DOWN, SLOW_UP };
struct Step {
    u8 mask, kind;    // A pick with no strings is a rest.
    u8 when[5];       // Clock offsets after the first string, in stroke order.
};

struct Rake {
    u32 start;
    u8 mask, up, kind, due[6];
};

struct KeySlot {
    u8 root, quality, shape, len;
    // -1 muted, 0 open, 1..5 relative to base (only 1..4 at the nut).
    signed char fret[6];
    u8 base, edited, name_root, name_type;
    const u8* fingers;
    Step step[STEP_MAX];
};

// Keep shared state together: the loader relocates each absolute address.
struct GuitarChords {
    int root, quality, shape;
    int key, length;
    u32 pending, said;
    volatile u32 seq_on;
    volatile int play_key, queued, need_sync, hold_mode, shift_held, at_end, fitted, scale_on, sroot, stype, help_held;
    volatile u8 strings_down, gesture;
    volatile u16 white_held;
    volatile u32 struck_at[6];
    volatile int swing, octave;
    volatile u32 pulse;
    u32 clock_from, span, strum_last, strum_start;
    int offbeat, play_step, clock_length;
    int strum_dir, strum_rest, strum_count, strum_slot;
    u8 remaining;
    int red_state, selected;
    u32 red_start;
    u16 preview;
    u8 audition;
    volatile int blue_held, scale_view;
    u32 blue_start, blue_release;
    u8 sounding[6], gate[6], fit_prev;
    signed char alt_fret[6];
    signed char clip_key;
    Rake pattern, live;
    const Step* ahead;
    void *document, *controls, *guide;
    int showing_help;
    int stood;
    u8 page_ready, disk_seen, page_saved_ok;
    u32 page_seen, page_saved, page_dirty_at;
    KeySlot part[KEYS];
} gc;

static int shape_count(int chord) {
    u8 pair = gc_pack[chord >> 1];
    return (chord & 1) ? pair >> 4 : pair & 15;
}

static int shape_at(int which) {
    int at = 0;
    for (int i = 0; i < which; ++i) at += shape_count(i);
    return at;
}

static int take(const u8* raw, int shift) {
    int bit = shift & 7;
    int value = raw[shift >> 3] >> bit;
    if (bit > 5) value |= raw[(shift >> 3) + 1] << (8 - bit);
    return value & 7;
}

static int wrap(int value, int step, int count) {
    value += step;
    while (value < 0) value += count;
    while (value >= count) value -= count;
    return value;
}

static const u8* stock(const KeySlot& k) {
    return gc_pack + GC_COUNTS + (shape_at(k.root * GC_QUALITIES + k.quality) + k.shape) * 5;
}

static void restore(KeySlot& k) {
    const u8* raw = stock(k);
    k.fingers = raw;
    k.base = (raw[0] & 15) + 1;
    for (int i = 0; i < 6; ++i) k.fret[i] = take(raw, 4 + 3 * i) - 1;
    k.edited = 0;
    k.name_root = k.root;
    k.name_type = k.quality;
}

static int fret_rows(int base) {
    return base == 1 ? FRETS - 1 : FRETS;
}

static int absolute_fret(const KeySlot& k, int s) {
    return k.fret[s] > 0 ? k.base + k.fret[s] - 1 : k.fret[s];
}

static int rel_pc(int pc, int root) {
    int rel = pc - root;
    if (rel < 0) rel += 12;
    return rel;
}

static int pitch_class(const KeySlot& k, int string) {
    int v = OPEN_PC[string] + absolute_fret(k, string);
    while (v >= 12) v -= 12;
    return v;
}

static unsigned tone_colour(const KeySlot& k, int string) {
    if (k.name_type == GC_QUALITIES) return IVORY;
    int rel = rel_pc(pitch_class(k, string), k.name_root);
    if (rel == 0) return POPPY;
    if (rel == 3 || rel == 4) return MINT;
    if (rel == 6 || rel == 7 || rel == 8) return HONEY;
    if ((CHORD_MASK[k.name_type] >> rel) & 1) return DENIM;
    return IVORY;
}

static void disc(void* canvas, int cx, int cy, int radius, unsigned colour) {
    int limit = radius * radius + (radius > 2 ? radius : 1);
    for (int dy = -radius; dy <= radius; ++dy) {
        int yy = dy * dy, dx = radius;
        while (dx > 0 && dx * dx + yy > limit) dx--;
        op1f_paint_box(canvas, cx - dx, cy + dy, dx + dx + 1, 1, colour);
    }
}

static int paint(void* canvas, int x, int y, const char* text, unsigned colour, int scale = 3) {
    return op1f_paint_text(canvas, x, y, text, colour, scale);
}

static void release_string(int s) {
    if (gc.sounding[s]) op1f_note_off(&op1f_card_guitar_chords, gc.sounding[s], 0);
    gc.sounding[s] = gc.gate[s] = 0;
    // A later pattern note on this string must survive the editor key-up.
    gc.audition &= ~(1 << s);
}

static void release_notes() {
    for (int s = 0; s < 6; ++s) release_string(s);
    gc.pattern.mask = gc.live.mask = 0;
    gc.ahead = 0;
}

static void cancel_ahead() {
    if (gc.ahead) gc.pattern.mask = 0;
    gc.ahead = 0;
}

static void silence(void) {
    release_notes();
    gc.strum_dir = 0;
}

// Using an edit control before the hold completes keeps the quick,
// momentary gesture. Only an uninterrupted hold latches the editor.
static void keep_alternates(void);

static void use_edit() {
    if (gc.red_state == RED_TAP) {
        gc.red_state = RED_EDIT;
        keep_alternates();
    }
}

static void leave_edit() {
    if (gc.preview) silence();
    for (int s = 0; gc.audition && s < 6; ++s)
        if (gc.audition & (1 << s)) release_string(s);
    gc.preview = 0;
    gc.red_state = RED_UP;
}

// Only run after an edit. An exact match at the same absolute frets can
// supply finger numbers, but must never replace the player's window.
static void identify(KeySlot& k) {
    k.edited = 1;
    const u8* raw = gc_pack + GC_COUNTS;
    for (int r = 0; r < GC_KEYS; ++r) {
        for (int q = 0; q < GC_QUALITIES; ++q) {
            int count = shape_count(r * GC_QUALITIES + q);
            for (int n = 0; n < count; ++n, raw += 5) {
                int i = 0;
                for (; i < 6; ++i) {
                    int f = take(raw, 4 + 3 * i) - 1;
                    if (f > 0) f += raw[0] & 15;
                    if (f != absolute_fret(k, i)) break;
                }
                if (i == 6) {
                    k.fingers = raw;
                    k.name_root = r;
                    k.name_type = q;
                    return;
                }
            }
        }
    }
    k.fingers = 0;
    // A familiar set of pitches can have a name without a known fingering.
    int tones = 0;
    for (int i = 0; i < 6; ++i) {
        if (k.fret[i] >= 0) tones |= 1 << rel_pc(pitch_class(k, i), k.root);
    }
    for (int r = 0; r < GC_KEYS; ++r) {
        for (int q = 0; q < GC_QUALITIES; ++q) {
            if (tones != CHORD_MASK[q]) continue;
            k.name_root = wrap(k.root, r, GC_KEYS);
            k.name_type = q;
            return;
        }
        tones = (tones >> 1) | ((tones & 1) << 11);
    }
    k.name_type = GC_QUALITIES;
}

static void edit_string(int step) {
    use_edit();
    KeySlot& k = gc.part[gc.key];
    int s = gc.selected;
    int fret = k.fret[s] + step;
    int rows = fret_rows(k.base);
    fret = fret < -1 ? -1 : fret > rows ? rows : fret;
    if (fret == k.fret[s]) return;
    cancel_ahead();
    release_string(s);
    k.fret[s] = fret;
    identify(k);
}

static void move_window(KeySlot& k, int step) {
    use_edit();
    int base = k.base + step;
    base = base < 1 ? 1 : base > LAST_BASE ? LAST_BASE : base;
    // Don't lose a finger or change the intervals when the nut returns.
    if (base == 1) {
        for (int s = 0; s < 6; ++s) if (k.fret[s] == FRETS) base = 2;
    }
    if (base == k.base) return;
    silence();
    k.base = base;
    identify(k);
}

static int tone_in_scale(int pc);
static void clear_alternates(void) {
    for (int s = 0; s < 6; ++s) gc.alt_fret[s] = -2;
}

static int shown_fret(const KeySlot& k, int string) {
    if (gc.scale_on && gc.alt_fret[string] >= -1 &&
        (&k == &gc.part[gc.key] || (gc.play_key >= 0 && &k == &gc.part[gc.play_key])))
        return gc.alt_fret[string];
    return k.fret[string];
}

static int shown_absolute(const KeySlot& k, int string) {
    int fret = shown_fret(k, string);
    return fret > 0 ? k.base + fret - 1 : fret;
}

// A zero gate is reserved for held chords and editor previews with a key-up.
static void strike_note(int string, unsigned note, unsigned velocity, u8 gate) {
    gc.struck_at[string] = op1f_ms();
    release_string(string);
    // A different string may still own this pitch from the previous octave.
    // The base rejects a second note-on until that pitch has been released.
    for (int s = 0; s < 6; ++s) if (gc.sounding[s] == note) release_string(s);
    if (op1f_note_on(&op1f_card_guitar_chords, note, velocity, 0)) {
        gc.sounding[string] = (u8)note;
        gc.gate[string] = gate;
    }
}

static void strike_one(int string, const KeySlot& k, unsigned velocity, u8 gate = PICK_GATE) {
    // A pick on a muted string moves the X but still emits no note.
    int fret = shown_fret(k, string);
    if (fret < 0) {
        gc.struck_at[string] = op1f_ms();
        release_string(string);
        return;
    }
    // Transpose new attacks only. Note-offs use the original sounding pitch.
    strike_note(string, OPEN_MIDI[string] + shown_absolute(k, string) + 12 * gc.octave, velocity, gate);
}

// HOLD can keep a chord ringing after the white key is up. A key with no
// steps leaves play_key at -1, so that held chord has to count as playback.
static int held_chord(void) {
    if (gc.play_key >= 0 || gc.white_held || !gc.hold_mode) return 0;
    for (int s = 0; s < 6; ++s) if (gc.sounding[s] && !gc.gate[s]) return 1;
    return 0;
}

static int playing_now(void) {
    return gc.white_held || gc.play_key >= 0 || held_chord();
}

static void keep_alternates(void) {
    KeySlot& k = gc.part[gc.key];
    int changed = 0;
    for (int s = 0; s < 6; ++s) if (gc.alt_fret[s] >= -1) {
        k.fret[s] = gc.alt_fret[s];
        changed = 1;
    }
    if (!changed) return;
    identify(k);
    clear_alternates();
}

// Cycle scale notes on this string: next higher, then the lowest, then the chord note.
// Above the nut the open string is included when it belongs to the scale.
static int next_scale_fret(const KeySlot& k, int string) {
    int frets[6], many = 0, rows = fret_rows(k.base);
    int start = k.base == 1 ? 0 : 1;
    int pc = OPEN_PC[string] + k.base - 1 + start;
    int chord = k.fret[string];
    int current = shown_fret(k, string);
    if (k.base != 1 && tone_in_scale(OPEN_PC[string])) frets[many++] = 0;
    for (int row = start; row <= rows; ++row, ++pc) {
        int pitch = pc;
        while (pitch >= 12) pitch -= 12;
        if (tone_in_scale(pitch)) frets[many++] = row ? row : 0;
    }
    if (!many) return chord;
    if (current == chord) {
        if (chord < 0) return frets[many - 1];
        for (int i = 0; i < many; ++i) if (frets[i] > chord) return frets[i];
        return frets[0] == chord ? chord : frets[0];
    }
    if (chord < 0 || current < chord) {
        if (chord < 0) {
            for (int i = many - 1; i > 0; --i) if (frets[i] == current) return frets[i - 1];
            return chord;
        }
        for (int i = 0; i < many; ++i) if (frets[i] > current && frets[i] < chord) return frets[i];
        return chord;
    }
    for (int i = 0; i < many; ++i) if (frets[i] > current) return frets[i];
    return frets[0] == chord ? chord : frets[0];
}

static void sound_mask(u8 mask, const KeySlot& k, u8 gate) {
    for (int s = 0; s < 6; ++s) if (mask & (1 << s)) strike_one(s, k, 110, gate);
}

static u8 chord_strings(const KeySlot& k) {
    u8 mask = 0;
    for (int s = 0; s < 6; ++s) if (k.fret[s] >= 0) mask |= 1 << s;
    return mask;
}

static void move_slot(KeySlot* to, const KeySlot* from) {
    u32* d = (u32*)to;
    const u32* s = (const u32*)from;
    for (int i = 0; i < (int)(sizeof(KeySlot) / 4); ++i) d[i] = s[i];
}

static void keep(void) {
    KeySlot* k = &gc.part[gc.key];
    silence();
    k->root = (u8)gc.root;
    k->quality = (u8)gc.quality;
    k->shape = (u8)gc.shape;
    restore(*k);
}

static void show_key(int i) {
    KeySlot* k;
    if (i < 0 || i >= KEYS) return;
    gc.key = i;
    k = &gc.part[i];
    gc.root = k->root;
    gc.quality = k->quality;
    gc.shape = k->shape;
}

static int prefer_slot(int lane, int many) {
    int num, slot, acc;
    if (many <= 1) return 0;
    num = lane * (many - 1);
    slot = 0;
    acc = 0;
    while (acc + 5 <= num && slot + 1 < many) { acc += 5; slot++; }
    return slot;
}

static int take_slot(int slot, int many, int* avail) {
    int chosen, alt;
    if (slot < 0) slot = 0;
    if (slot >= many) slot = many - 1;
    chosen = avail[slot];
    if (gc.fit_prev != 255 && chosen == (int)gc.fit_prev && many > 1) {
        alt = slot + 1 < many ? slot + 1 : slot - 1;
        if (avail[alt] == (int)gc.fit_prev && slot > 0) alt = slot - 1;
        chosen = avail[alt];
    }
    gc.fit_prev = (u8)chosen;
    return chosen;
}

static u8 fitted_mask(u8 mask, const KeySlot& k) {
    int avail[6], many = 0;
    u8 picks = 0;
    for (int i = 0; i < 6; ++i) if (k.fret[i] >= 0) avail[many++] = i;
    if (!many) return 0;
    for (int lane = 0; lane < 6; ++lane) {
        if (mask & (1 << lane)) picks |= 1 << take_slot(prefer_slot(lane, many), many, avail);
    }
    return picks;
}

// Keep the four brush keys independent of a playing pattern. Each gate belongs
// to the note, not the string: a later pick cancels its pending note-off.
static void play_due(Rake& r, const KeySlot& k) {
    int age = (int)(gc.pulse - r.start);
    if (age < 0) return;
    for (int i = 0; r.mask && i < 6; ++i) {
        int s = r.up ? 5 - i : i;
        if (!(r.mask & (1 << s)) || age < r.due[s]) continue;
        r.mask &= ~(1 << s);
        u8 gate = PICK_GATE;
        if (r.kind >= BRUSH_DOWN) {
            int length = r.kind >= SLOW_DOWN ? 96 : 48;
            gate = age < length ? length - age : 1;
        }
        strike_one(s, k, 104, gate);
    }
}

static void brush(Rake& r, const KeySlot& k, int kind, u8 mask, const u8* when, u32 span, u32 until_beat = 0) {
    int up = kind == UPSTROKE || kind == BRUSH_UP || kind == SLOW_UP;
    int preset = kind >= BRUSH_DOWN;
    int sweep = kind == DOWNSTROKE || kind == UPSTROKE;
    if (preset) mask = chord_strings(k);
    int count = 0;
    for (int m = mask; m; m &= m - 1) ++count;
    // Fitted sweeps take consecutive playable strings from the chosen edge.
    // Never duplicate a string to make up for a shorter grip.
    if (sweep && gc.fitted) mask = chord_strings(k);
    else if (sweep) mask &= chord_strings(k);
    r.mask = 0;
    r.up = up;
    r.kind = kind;
    r.start = gc.pulse;
    // Both pairs sweep the same strings. Narrow the spacing on short steps.
    int gap = 2;
    if (preset) {
        gap = kind >= SLOW_DOWN ? 9 : 3;
        while (gap > 1 && count > 1 && (u32)(gap * (count - 1)) >= span) --gap;
    }
    int n = 0, shrink = 0;
    u32 last = 0;
    // Preserve the rhythm of a hand sweep, halving it to fit shorter steps.
    if (sweep && count > 1) {
        while ((u32)(when[count - 2] >> shrink) >= span) ++shrink;
    }
    u8 pending = 0;
    for (int i = 0; i < 6 && n < count; ++i) {
        int s = up ? 5 - i : i;
        if (!(mask & (1 << s))) continue;
        u32 delay = sweep && n ? when[n - 1] >> shrink : n * gap;
        if (sweep && n && delay <= last) delay = last + 1;
        // Offsets are bytes. Reserve a tick for each remaining string so
        // a slow sweep can't wrap the final attack back to the first one.
        u32 limit = 255 - (count - n - 1);
        if (delay > limit) delay = limit;
        last = delay < span ? delay : span - 1;
        r.due[s] = last;
        pending |= 1 << s;
        ++n;
    }
    r.mask = pending;
    if (until_beat) {
        // Centre the actual sweep, including uneven hand-recorded spacing.
        r.start += until_beat - (last + 1) / 2;
        return;
    }
    play_due(r, k);
}

static void begin_step(const Step& step, int at_once, const KeySlot& k) {
    u8 mask = step.mask;
    if (step.kind == PICK && gc.fitted && mask) mask = fitted_mask(mask, k);
    if (at_once && step.kind == PICK) {
        sound_mask(mask, k, PICK_GATE);
        return;
    }
    // A queued key arriving on the boundary has no lead-in time left.
    u32 span = at_once && !gc.need_sync ? 1 : gc.span;
    // A cold start has no lead-in. Reserve the last quarter of the step
    // for the next stroke, including a possible repeat of a one-step loop.
    if (at_once && step.kind >= SLOW_DOWN && (k.len == 1 || k.step[1].kind != PICK))
        span -= (span - 1) >> 2;
    brush(gc.pattern, k, step.kind, mask, step.when, span);
}

// Commit at the first incoming attack. Step zero is still ahead, so the
// existing END release rules will finish the new pattern, even on key-up.
static void enter_strum(int key, u32 left) {
    show_key(key);
    gc.play_key = key;
    gc.play_step = -1;
    gc.queued = -1;
    gc.strum_dir = gc.live.mask = 0;
    // Let the second half replace its strings after the beat. Strings left
    // out of the new grip or hand sweep still stop at the boundary.
    for (int s = 0; s < 6; ++s) {
        u32 end = left;
        if ((gc.pattern.mask & (1 << s)) && gc.pattern.due[s] > end) end = gc.pattern.due[s];
        if (gc.sounding[s] && (!gc.gate[s] || gc.gate[s] > end)) gc.gate[s] = end;
    }
}

// Reuse the pattern rake after the current stroke finishes. Until the first
// attack, changing or releasing the queued key can still replace this plan.
static void play_pattern(const KeySlot& k) {
    int i = gc.play_step + 1;
    int queued = i >= k.len ? gc.queued : -1;
    const KeySlot& target = queued >= 0 ? gc.part[queued] : k;
    const Step* next = i < k.len ? &k.step[i] : 0;
    if (!next && target.len && (gc.white_held || gc.hold_mode)) next = &target.step[0];
    if (gc.ahead && gc.ahead != next) cancel_ahead();
    u32 left = gc.clock_from + gc.span - gc.pulse;
    if (!gc.ahead) {
        if (gc.pattern.mask) play_due(gc.pattern, k);
        if (gc.pattern.mask || !next || next->kind == PICK) return;
        gc.ahead = next;
        // Keep both halves clear of other attacks. Swing can leave much
        // less room after the beat, and a late key press less before it.
        u32 room = 2 * left - 1;
        u32 after = 2 * LENGTH_PULSE[gc.clock_length] - gc.span;
        if (room > gc.span) room = gc.span;
        if (next->kind >= SLOW_DOWN && room > after) room = after;
        if (room > 2 * after) room = 2 * after;
        brush(gc.pattern, target, next->kind, next->mask, next->when, room, left);
    }
    if (!gc.pattern.mask || (int)(gc.pulse - gc.pattern.start) < 0) return;
    if (queued >= 0) enter_strum(queued, left);
    play_due(gc.pattern, target);
}

static u32 long_step(u32 pulses);

static void start_sound(int i, int on_boundary = 0) {
    silence();
    clear_alternates();
    show_key(i);
    KeySlot& k = gc.part[i];
    gc.play_key = k.len ? i : -1;
    gc.queued = -1;
    if (k.len) {
        gc.play_step = 0;
        gc.need_sync = !on_boundary;
        gc.fit_prev = 255;
        if (!on_boundary) gc.span = long_step(LENGTH_PULSE[gc.length]);
        begin_step(k.step[0], 1, k);
    } else {
        sound_mask(chord_strings(k), k, 0);
    }
}

static void paste_key(void) {
    if (gc.clip_key < 0) return;
    silence();
    clear_alternates();
    move_slot(&gc.part[gc.key], &gc.part[gc.clip_key]);
    show_key(gc.key);
    gc.queued = -1;
    if (gc.play_key == gc.key) start_sound(gc.key);
}

static void release_white(int i) {
    int n;
    if (gc.preview & (1u << i)) {
        gc.preview &= ~(1u << i);
        if (!gc.preview) silence();
        return;
    }
    if (!(gc.white_held & (1u << i))) return;
    gc.white_held &= ~(1u << i);
    if (!playing_now()) clear_alternates();
    if (gc.hold_mode) return;
    for (n = 0; n < KEYS; ++n) if (gc.white_held & (1u << n)) break;
    if (n < KEYS) {
        if (gc.at_end && gc.play_key >= 0 && gc.part[gc.play_key].len > 0) {
            // Without HOLD only a still-depressed key may take over at the boundary.
            if (gc.queued == i) gc.queued = -1;
            if (gc.queued < 0 && !(gc.white_held & (1u << gc.play_key))) gc.queued = n;
            return;
        }
        if (n != gc.play_key) start_sound(n);
        return;
    }
    gc.queued = -1;
    if (gc.at_end && gc.play_key >= 0 && gc.part[gc.play_key].len) return;
    gc.play_key = -1;
    release_notes();
}

static void press_white(int i) {
    if (gc.red_state == RED_LATCHED) {
        // Audition the selected chord, never another key's pattern or HOLD.
        gc.play_key = gc.queued = -1;
        gc.white_held = 0;
        gc.preview |= 1u << i;
        silence();
        const KeySlot& k = gc.part[gc.key];
        sound_mask(chord_strings(k), k, 0);
        return;
    }
    gc.white_held |= 1u << i;
    if (gc.play_key >= 0 && gc.play_key != i && gc.part[gc.play_key].len > 0 && gc.at_end) {
        gc.queued = i;
        return;
    }
    start_sound(i);
}

static void commit_gesture(void);

static void on_string(int string, int down, int shifted) {
    u8 bit = (u8)(1 << string);
    if (down) {
        gc.selected = string;
        // Playback turns the string key into a scale toggle. A pattern stays
        // silent and picks the new note later. A held chord moves that string now.
        if (!shifted && !gc.red_state && gc.scale_on && playing_now()) {
            int chord = gc.part[gc.key].fret[string];
            int chosen = next_scale_fret(gc.part[gc.key], string);
            gc.alt_fret[string] = chosen == chord ? -2 : (signed char)chosen;
            if (held_chord()) {
                const KeySlot& k = gc.part[gc.key];
                if (shown_fret(k, string) < 0) release_string(string);
                else strike_one(string, k, 110, 0);
            }
            return;
        }
        if ((shifted || gc.shift_held) && playing_now() && !gc.red_state) return;
        strike_one(string, gc.part[gc.play_key >= 0 ? gc.play_key : gc.key], 104, gc.red_state ? 0 : PICK_GATE);
        if (gc.red_state) {
            use_edit();
            if (!gc.preview && gc.sounding[string]) gc.audition |= bit;
            return;
        }
        gc.strings_down = (u8)(gc.strings_down | bit);
        if ((shifted || gc.shift_held) && !playing_now()) gc.gesture |= bit;
    } else if (gc.audition & bit) {
        release_string(string);
    } else {
        gc.strings_down = (u8)(gc.strings_down & (u8)~bit);
        if (!gc.strings_down && shifted) commit_gesture();
    }
}

static int append_step(u8 mask, u8 kind = PICK) {
    gc.strum_dir = 0;
    KeySlot& k = gc.part[gc.key];
    if (k.len >= STEP_MAX) return -1;
    int slot = k.len;
    k.step[slot].mask = mask;
    k.step[slot].kind = kind;
    k.len = slot + 1;
    return slot;
}

static void commit_gesture(void) {
    if (!gc.gesture) return;
    append_step(gc.gesture);
    gc.gesture = 0;
}

static void drop_last(void) {
    gc.strum_dir = 0;
    KeySlot* k = &gc.part[gc.key];
    if (!k->len) return;
    k->len--;
    if (gc.ahead == &k->step[k->len]) cancel_ahead();
}

static void on_black(int index, int down, int shifted) {
    if (index < 6) {
        on_string(index, down, shifted);
        return;
    }
    if (!down || gc.red_state) return;
    int kind = BRUSH_DOWN + index - 6;
    if (shifted && !playing_now()) append_step(0, kind);
    brush(gc.live, gc.part[gc.key], kind, 0, 0, 48);
}

// Only a new gesture reloads the strings. Extra travel past the last string
// belongs to this sweep, even when it arrives in later encoder events.
static void play_strum(int raw) {
    if (!raw) return;
    KeySlot& k = gc.part[gc.key];
    int dir = raw > 0 ? 1 : -1;
    u32 now = op1f_ms();
    if (dir != gc.strum_dir || now - gc.strum_last >= 460) {
        gc.remaining = chord_strings(k);
        gc.strum_count = 0;
        gc.strum_rest = 0;
    }
    gc.strum_last = now;
    gc.strum_dir = dir;
    if (!gc.remaining) return;
    gc.strum_rest += raw * dir;
    while (gc.remaining && gc.strum_rest >= 1024) {
        gc.strum_rest -= 1024;
        int s = dir > 0 ? 0 : 5;
        while (!(gc.remaining & (1 << s))) s += dir;
        gc.remaining &= ~(1 << s);
        if (!gc.strum_count) {
            gc.strum_start = gc.pulse;
            gc.strum_slot = append_step(1 << s, dir > 0 ? DOWNSTROKE : UPSTROKE);
            gc.strum_dir = dir;
        } else if (gc.strum_slot >= 0) {
            Step& step = k.step[gc.strum_slot];
            if (gc.ahead == &step) cancel_ahead();
            u32 dt = gc.pulse - gc.strum_start;
            step.when[gc.strum_count - 1] = dt > 255 ? 255 : dt;
            step.mask |= 1 << s;
        }
        ++gc.strum_count;
        strike_one(s, k, 108);
    }
}

// The firmware lays out the labels once and updates only changed words.
static void bind_labels() {
    // Row and column form the part id. Empty cells need no SVG placeholder.
    static const char words[] =
        "turn\0shift turn\0press\0shift press\0"
        "root\0scale\0\0lock\0"
        "type\0swing\0fit\0\0"
        "grip\0when\0\0\0"
        "note\0strum\0hold\0save/edit\0"
        "root\0third\0fifth\0" "7th+";
    gc.controls = op1f_node(gc.document, "panel");
    gc.guide = op1f_node(gc.document, "help");
    const char* word = words;
    for (int i = 0; i < 24; ++i) {
        char id[] = { (char)('a' + (i >> 2)), (char)('0' + (i & 3)), 0 };
        if (*word) op1f_text_set(gc.document, id, word, 0, OP1F_CENTRE);
        while (*word) ++word;
        ++word;
    }
    if (gc.guide) op1f_show(gc.guide, 0);
}

static void paint_help(void* canvas) {
    static const u16 ink[] = { DENIM, HONEY, IVORY, POPPY };
    static const u16 tone[] = { POPPY, MINT, HONEY, DENIM };
    op1f_paint_box(canvas, 8, 29, 464, 2, WAX);
    op1f_paint_box(canvas, 8, 160, 464, 2, WAX);
    for (int i = 0; i < 4; ++i) {
        int y = 48 + i * 32;
        disc(canvas, 22, y, 12, ink[i]);
        op1f_paint_box(canvas, 21, y - 12, 3, 9, BLACK);
        disc(canvas, 60 + 120 * i, 181, 10, tone[i]);
    }
}

// All counters fit in two digits. Avoid a division helper on the Blackfin.
static const char* digits(int n, char* buf) {
    buf[0] = '0';
    while (n >= 10) { ++buf[0]; n -= 10; }
    buf[1] = (char)('0' + n);
    buf[2] = 0;
    return buf + (buf[0] == '0');
}

static void label(const char* id, const char* a, const char* b = "") {
    char text[20];
    int i = 0;
    while (*a && i < 19) text[i++] = *a++;
    if (*b && i < 19) text[i++] = ' ';
    while (*b && i < 19) text[i++] = *b++;
    text[i] = 0;
    op1f_text(gc.document, id, text, 0);
}

static void panel(void* canvas, int shifted, const KeySlot& k, u32 ms) {
    char buf[3];
    op1f_text_set(gc.document, "f", k.base == 1 ? "1" : "", 0, OP1F_CENTRE);
    op1f_text_set(gc.document, "hi", k.base == 1 ? "" : digits(k.base, buf), 0, OP1F_CENTRE);
    int oct = gc.octave;
    buf[0] = oct < 0 ? '-' : '+';
    buf[1] = (char)('0' + (oct < 0 ? -oct : oct));
    buf[2] = 0;
    op1f_text_set(gc.document, "oct", oct ? buf : "", 0, OP1F_CENTRE);
    if (k.name_type == GC_QUALITIES) {
        paint(canvas, TEXT_X, 12, "CUSTOM", IVORY, 4);
    } else {
        const char* type = k.name_type ? QUALITIES[k.name_type] : "maj";
        // Keep the root and suffix on one baseline, even for C#maj13.
        int w = paint(canvas, TEXT_X, 5, ROOTS[k.name_root], shifted ? IVORY : DENIM, 6);
        int size = w + 6 + paint(0, 0, 0, type, 0, 4) > 164 ? 3 : 4;
        paint(canvas, TEXT_X + w + 6, 47 - size * 7, type, shifted ? IVORY : HONEY, size);
    }
    op1f_paint_box(canvas, TEXT_X, 54, 164, 2, WAX);
    if (gc.red_state) label("s", "string", digits(6 - gc.selected, buf));
    else if (gc.scale_on || gc.scale_view) {
        if (gc.scale_view) {
            for (int x = -10; x <= 10; ++x) {
                int h = 6 - ((x * x) >> 4);
                op1f_paint_box(canvas, 439 + x, 72 - h, 1, 2, DENIM);
                op1f_paint_box(canvas, 439 + x, 72 + h, 1, 2, DENIM);
            }
            disc(canvas, 439, 73, 3, DENIM);
        }
        if (gc.scale_on) {
            disc(canvas, 463, 69, 7, DENIM);
            disc(canvas, 463, 69, 4, BLACK);
            op1f_paint_box(canvas, 454, 71, 19, 12, DENIM);
        }
        label("s", ROOTS[gc.sroot], SCALE_NAME[gc.stype]);
    } else label("s", "scale off");
    if (gc.red_state == RED_LATCHED) {
        label("fit", "");
        // Two-second pulse. Keep the lettering visible at the dimmest point.
        int phase = ((ms - gc.red_start - EDIT_DELAY) >> 3) & 255;
        int fade = phase < 128 ? phase : 255 - phase;
        fade -= fade >> 2;
        paint(canvas, 404, 123, "EDIT", OP1F_COLOUR(255 - fade, 85 - (fade >> 1), 53 - (fade >> 2)));
    } else label("fit", gc.fitted ? "fitted" : "strict");
    if (gc.red_state) {
        int fret = absolute_fret(k, gc.selected);
        label("m", "");
        label("g", "pos", digits(k.base, buf));
        label("k", "key", digits(gc.key + 1, buf));
        if (fret > 0) label("n", "fret", digits(fret, buf));
        else label("n", fret ? "mute" : "open");
    } else if (shifted) {
        label("m", "swing", digits(gc.swing, buf));
        label("g", "");
        label("k", gc.at_end ? "end" : "now");
        label("n", playing_now() ? "save" : "strum");
    } else {
        char grip[] = { (char)('1' + k.shape), '/', (char)('0' + shape_count(k.root * GC_QUALITIES + k.quality)), 0 };
        label("m", "");
        if (k.edited) label("g", "pos", digits(k.base, buf));
        else label("g", "grip ", grip);
        label("k", "key", digits(gc.key + 1, buf));
        label("n", LENGTH_NAME[gc.length], gc.hold_mode ? " hold" : "");
    }
    op1f_paint_box(canvas, TEXT_X, 183, 164, 2, WAX);
    int steps = k.len;
    if (gc.red_state == RED_LATCHED) label("p", "red exits");
    else label("p", digits(steps, buf), steps == 1 ? "step" : "steps");
    if (gc.play_key == gc.key) {
        for (int i = 0; i < 10; ++i)
            op1f_paint_box(canvas, 462 + i, 195 + i, 1, 19 - 2 * i, HONEY);
    }
}

static int tone_in_scale(int pc);

static void draw(void* canvas, int shifted, u32 ms) {
    // The document is painted before the canvas callback: switch its groups
    // for the next frame, keeping the current marks with the current labels.
    int help = gc.showing_help;
    if (help != gc.help_held) {
        gc.showing_help = gc.help_held;
        if (gc.guide) op1f_show(gc.guide, gc.showing_help);
        if (gc.controls) op1f_show(gc.controls, !gc.showing_help);
    }
    if (help) { paint_help(canvas); return; }
    const KeySlot& k = gc.part[gc.key];
    const u8* raw = k.fingers;
    int base = k.base;
    panel(canvas, shifted, k, ms);

    // Above position one the X/O strip becomes the first playable row.
    const int left = CHART_X - 14, width = STRING_GAP * 5 + 29;
    int rows = fret_rows(base);
    int top = base == 1 ? NUT_Y : NUT_Y - FRET_GAP;
    int first = top + FRET_GAP / 2 + 1;
    op1f_paint_box(canvas, left, top, width, FRET_GAP * rows, BOARD);
    if (base == 1) op1f_paint_box(canvas, left, top - 10, width, 10, IVORY);
    else op1f_paint_box(canvas, left, top - 3, width, 3, STEEL);
    for (int fret = 1; fret <= rows; ++fret)
        op1f_paint_box(canvas, left, top + fret * FRET_GAP, width, 3, STEEL);
    for (int string = 0; string < 6; ++string) {
        int sx = CHART_X + string * STRING_GAP;
        int fret = shown_fret(k, string);
        int gauge = 4 - (string >> 1);
        int selected = gc.red_state && gc.selected == string;
        unsigned ink = selected || (gc.strings_down & (1 << string)) ? POPPY : ASH;
        if (selected) op1f_paint_box(canvas, sx - 10, 214, 21, 4, POPPY);
        op1f_paint_box(canvas, sx - (gauge >> 1), top, gauge, FRET_GAP * rows, ink);
        // Damped sideways vibration, independent of tempo and key release.
        static const signed char wobble[] = { 3, -3, 2, -2, 1, -1 };
        u32 age = (ms - gc.struck_at[string]) >> 4;
        int mx = sx + (age < sizeof wobble ? wobble[age] : 0);
        if (fret <= 0) {
            int cy = base == 1 ? 19 : first;
            if (base != 1) disc(canvas, mx, cy, 14, BOARD);
            if (fret < 0) paint(canvas, mx - 7, cy - 10, "X", selected ? POPPY : ASH);
            else {
                disc(canvas, mx, cy, 10, fret == k.fret[string] ? tone_colour(k, string) : IVORY);
                disc(canvas, mx, cy, 6, BLACK);
            }
        } else {
            int cy = first + (fret - 1) * FRET_GAP;
            disc(canvas, mx, cy, 18, BOARD);
            disc(canvas, mx, cy, 16, fret == k.fret[string] ? tone_colour(k, string) : IVORY);
            int finger = fret == k.fret[string] && raw ? take(raw, 22 + 3 * string) : 0;
            if (finger >= 1 && finger <= 4) {
                char mark[] = { (char)('0' + finger), 0 };
                paint(canvas, mx - 7, cy - 10, mark, BOARD);
            }
        }
        if (gc.scale_view) {
            // Row zero is the open pitch above the nut. Higher positions
            // start at the numbered fret, even on a string marked X or O.
            int start = base == 1 ? 0 : 1;
            int pc = OPEN_PC[string] + base - 1 + start;
            for (int row = start; row <= rows; ++row, ++pc) {
                while (pc >= 12) pc -= 12;
                if ((row && row == fret) || !tone_in_scale(pc)) continue;
                int x = row == start && fret <= 0 ? sx + 18 : sx;
                int y = row ? first + (row - 1) * FRET_GAP : 19;
                disc(canvas, x, y, 4, IVORY);
                disc(canvas, x, y, 2, BOARD);
            }
        }
    }
}

static void wake(void) {
    if (gc.said) return;
    for (int i = 0; i < KEYS; ++i) restore(gc.part[i]);
    gc.said = 1;
    clear_alternates();
    gc.length = LENGTH_EIGHTH;
    gc.key = 0;
    gc.play_key = -1;
    gc.queued = -1;
    gc.at_end = 1;
    gc.fitted = 1;
    gc.swing = 50;
    gc.clock_length = -1;
    gc.clip_key = -1;
}

enum { PAGE_HEAD = 16, PAGE_STEP = 7, PAGE_KEY = 14 + STEP_MAX * PAGE_STEP, PAGE_BYTES = PAGE_HEAD + KEYS * PAGE_KEY };
static const char PAGE_FILE[] = "page";
static u8 page_bytes[PAGE_BYTES];

static u32 page_hash(void) {
    u32 hash = 2166136261u;
    for (int i = 0; i < PAGE_BYTES; ++i) {
        hash ^= page_bytes[i];
        hash *= 16777619u;
    }
    return hash;
}

static void pack_page(void) {
    u8* p = page_bytes;
    p[0] = 'G'; p[1] = 'C'; p[2] = 'H'; p[3] = '1';
    p[4] = 1;
    p[5] = (u8)gc.key;
    p[6] = (u8)gc.length;
    p[7] = (u8)gc.swing;
    p[8] = (u8)(gc.octave + 3);
    p[9] = (u8)gc.scale_on;
    p[10] = (u8)gc.sroot;
    p[11] = (u8)gc.stype;
    p[12] = (u8)gc.scale_view;
    p[13] = (u8)gc.fitted;
    p[14] = (u8)gc.at_end;
    p[15] = 0;
    p += PAGE_HEAD;
    for (int i = 0; i < KEYS; ++i) {
        const KeySlot& k = gc.part[i];
        p[0] = k.root; p[1] = k.quality; p[2] = k.shape; p[3] = k.len;
        for (int s = 0; s < 6; ++s) p[4 + s] = (u8)k.fret[s];
        p[10] = k.base; p[11] = k.edited; p[12] = k.name_root; p[13] = k.name_type;
        p += 14;
        for (int n = 0; n < STEP_MAX; ++n) {
            p[0] = k.step[n].mask;
            p[1] = k.step[n].kind;
            for (int w = 0; w < 5; ++w) p[2 + w] = k.step[n].when[w];
            p += PAGE_STEP;
        }
    }
}

static int unpack_page(void) {
    const u8* p = page_bytes;
    if (p[0] != 'G' || p[1] != 'C' || p[2] != 'H' || p[3] != '1' || p[4] != 1) return 0;
    if (p[5] >= KEYS || p[6] >= LENGTHS || p[7] < 50 || p[7] > 75 || p[8] > 6) return 0;
    if (p[9] > 1 || p[10] >= GC_KEYS || p[11] >= SCALES || p[12] > 1 || p[13] > 1 || p[14] > 1) return 0;
    p += PAGE_HEAD;
    for (int i = 0; i < KEYS; ++i) {
        int base = p[10], edited = p[11], len = p[3];
        int rows = fret_rows(base);
        if (p[0] >= GC_KEYS || p[1] >= GC_QUALITIES || len > STEP_MAX || edited > 1) return 0;
        if (base < 1 || base > LAST_BASE || p[12] >= GC_KEYS || p[13] > GC_QUALITIES) return 0;
        if (!edited && p[2] >= shape_count(p[0] * GC_QUALITIES + p[1])) return 0;
        for (int s = 0; s < 6; ++s) {
            int fret = (signed char)p[4 + s];
            if (fret < -1 || fret > rows) return 0;
        }
        const u8* steps = p + 14;
        for (int n = 0; n < len; ++n, steps += PAGE_STEP) {
            if (steps[0] > 63 || steps[1] > SLOW_UP) return 0;
        }
        p += PAGE_KEY;
    }
    p = page_bytes;
    gc.key = p[5];
    gc.length = p[6];
    gc.swing = p[7];
    gc.octave = (int)p[8] - 3;
    gc.scale_on = p[9];
    gc.sroot = p[10];
    gc.stype = p[11];
    gc.scale_view = p[12];
    gc.fitted = p[13];
    gc.at_end = p[14];
    p += PAGE_HEAD;
    for (int i = 0; i < KEYS; ++i) {
        KeySlot& k = gc.part[i];
        k.root = p[0]; k.quality = p[1]; k.shape = p[2]; k.len = p[3];
        k.base = p[10]; k.edited = p[11]; k.name_root = p[12]; k.name_type = p[13];
        for (int s = 0; s < 6; ++s) k.fret[s] = (signed char)p[4 + s];
        p += 14;
        for (int n = 0; n < STEP_MAX; ++n) {
            k.step[n].mask = p[0];
            k.step[n].kind = p[1];
            for (int w = 0; w < 5; ++w) k.step[n].when[w] = p[2 + w];
            p += PAGE_STEP;
        }
        if (k.edited) identify(k);
        else restore(k);
    }
    show_key(gc.key);
    clear_alternates();
    return 1;
}

static void load_page(void) {
    int got = op1f_read(&op1f_card_guitar_chords, 0, PAGE_FILE, page_bytes, PAGE_BYTES);
    if (got == OP1F_NOT_NOW || got == OP1F_NO_FOLDER) return;
    gc.page_ready = 1;
    if (got == PAGE_BYTES && unpack_page()) {
        pack_page();
        gc.page_seen = gc.page_saved = page_hash();
        gc.page_saved_ok = 1;
    }
}

static void save_page(u32 ms) {
    u32 hash;
    if (!gc.page_ready) return;
    pack_page();
    hash = page_hash();
    if (hash != gc.page_seen) {
        gc.page_seen = hash;
        gc.page_dirty_at = ms;
    }
    if (gc.page_saved_ok && hash == gc.page_saved) return;
    if (ms - gc.page_dirty_at < 800) return;
    if (op1f_write(&op1f_card_guitar_chords, 0, PAGE_FILE, page_bytes, PAGE_BYTES) == PAGE_BYTES) {
        gc.page_saved = hash;
        gc.page_saved_ok = 1;
    }
}

extern "C" void guitar_chords_open(void) OP1F_NAMED("guitar_chords_open");
extern "C" void guitar_chords_open(void) { gc.pending = 1; }

extern "C" void guitar_chords_frame(const Op1fFrame* now) OP1F_NAMED("guitar_chords_frame");
extern "C" void guitar_chords_frame(const Op1fFrame* now) {
    if (now->bytes < 40) return;
    wake();
    if (now->disk) gc.disk_seen = 1;
    else {
        if (!gc.page_ready || gc.disk_seen) {
            gc.disk_seen = 0;
            load_page();
        }
        save_page(now->ms);
    }
    if (gc.said == 1) {
        gc.said = 2;
        op1f_log(3, LOG_FILE, 1, "guitar chords: version 16");
        gc.document = op1f_picture(&op1f_card_guitar_chords, "chords.svg");
        if (gc.document) bind_labels();
    }
    if (!gc.stood) gc.stood = op1f_page_stand_in(&op1f_card_guitar_chords, 0, gc.document);
    if (gc.pending) {
        gc.pending = 0;
        op1f_page_show(&op1f_card_guitar_chords, gc.document, 0);
    }
    if (now->page != &op1f_card_guitar_chords) {
        gc.help_held = 0;
        gc.blue_held = 0;
        leave_edit();
    } else if (gc.red_state == RED_TAP && now->ms - gc.red_start >= EDIT_DELAY) {
        gc.red_state = RED_LATCHED;
        gc.queued = -1;
        gc.gesture = 0;
        keep_alternates();
    }
    if (gc.blue_held == 1 && now->ms - gc.blue_start >= 600) {
        gc.blue_held = 2;
        gc.scale_view ^= 1;
    }
    if (now->page == &op1f_card_guitar_chords && now->canvas) draw(now->canvas, now->shift, now->ms);
}

static int tone_in_scale(int pc) {
    int rel = pc - gc.sroot;
    if (rel < 0) rel += 12;
    return (SCALE_MASK[gc.stype] >> rel) & 1;
}

static int chord_fits(int root, int quality) {
    int tones = CHORD_MASK[quality];
    int rel;
    for (rel = 0; rel < 12; ++rel) {
        if ((tones >> rel) & 1) {
            int pc = root + rel;
            if (pc >= 12) pc -= 12;
            if (!tone_in_scale(pc)) return 0;
        }
    }
    return 1;
}

static int root_fits(int root) {
    int q;
    for (q = 0; q < GC_QUALITIES; ++q) if (chord_fits(root, q)) return 1;
    return 0;
}

static void snap_quality(void) {
    int q;
    if (chord_fits(gc.root, gc.quality)) return;
    for (q = 0; q < GC_QUALITIES; ++q) if (chord_fits(gc.root, q)) { gc.quality = q; return; }
}

static void step_scale(int step) {
    int dir = step < 0 ? -1 : 1;
    int n = step < 0 ? -step : step;
    if (!gc.scale_on) {
        gc.scale_on = 1;
        gc.sroot = gc.root;
        gc.stype = dir < 0 ? SCALES - 1 : 0;
        n--;
    }
    while (n > 0) {
        gc.stype += dir;
        if (gc.stype >= SCALES) { gc.stype = 0; gc.sroot++; if (gc.sroot >= GC_KEYS) gc.sroot = 0; }
        if (gc.stype < 0) { gc.stype = SCALES - 1; gc.sroot--; if (gc.sroot < 0) gc.sroot = GC_KEYS - 1; }
        n--;
    }
}

static void step_locked_root(int step) {
    int dir = step < 0 ? -1 : 1;
    int n = step < 0 ? -step : step;
    int guard = 0;
    while (n > 0 && guard < 96) {
        gc.root += dir;
        if (gc.root >= GC_KEYS) gc.root = 0;
        if (gc.root < 0) gc.root = GC_KEYS - 1;
        guard++;
        if (root_fits(gc.root)) { snap_quality(); n--; }
    }
    gc.shape = 0;
    keep();
}

static void step_locked_quality(int step) {
    int dir = step < 0 ? -1 : 1;
    int n = step < 0 ? -step : step;
    int guard = 0;
    int q = gc.quality;
    while (n > 0 && guard < GC_QUALITIES) {
        q += dir;
        if (q >= GC_QUALITIES) q = 0;
        if (q < 0) q = GC_QUALITIES - 1;
        guard++;
        if (chord_fits(gc.root, q)) { gc.quality = q; n--; }
    }
    gc.shape = 0;
    if (!chord_fits(gc.root, gc.quality)) step_locked_root(dir);
    else keep();
}

extern "C" int guitar_chords_input(const Op1fInput* e) OP1F_NAMED("guitar_chords_input");
extern "C" int guitar_chords_input(const Op1fInput* e) {
    if (e->bytes < 40 || !e->mine) return 0;
    // The page still gets first refusal while the firmware shows SEQ OFF.
    if (e->what == OP1F_DOWN || e->what == OP1F_DOWN_SHIFT) {
        u32 key = e->key;
        if ((key >= 1 && key <= 5) || (key >= 16 && key <= 21) || key == 43 || (key >= 45 && key <= 47)) {
            op1f_page_close(&op1f_card_guitar_chords);
            return 0;
        }
    }
    if (!gc.seq_on) return 0;
    wake();
    if (e->key != (u32)KEY_SHIFT) {
        if (gc.gesture && !e->shift) commit_gesture();
        gc.shift_held = e->shift ? 1 : 0;
    }
    if (e->key == (u32)KEY_HELP && e->what != (u32)OP1F_TURN) {
        gc.help_held = e->what == (u32)OP1F_UP ? 0 : 1;
        return 1;
    }
    if (e->what == (u32)OP1F_TURN) {
        int step = e->turn < 0 ? -((-(e->turn)) >> 10) : e->turn >> 10;
        int n, shifted = e->shift || gc.shift_held;
        if (gc.red_state == RED_LATCHED && e->key != KNOB_RED && e->key != KNOB_WHITE) return 1;
        if (e->key == (u32)KNOB_RED) {
            if (gc.red_state) edit_string(step);
            else if (shifted) {
                if (!playing_now()) play_strum(e->turn);
            } else if (step) gc.length = wrap(gc.length, step, LENGTHS);
            return 1;
        }
        if (step == 0) return 1;
        KeySlot& k = gc.part[gc.key];
        if (!shifted && k.edited && k.name_type != GC_QUALITIES &&
            (e->key == KNOB_BLUE || e->key == KNOB_YELLOW)) {
            gc.root = k.name_root;
            gc.quality = k.name_type;
        }
        if (e->key == (u32)KNOB_BLUE) {
            gc.blue_held = 0;
            if (shifted) step_scale(step);
            else if (gc.scale_on) step_locked_root(step);
            else { gc.root = wrap(gc.root, step, GC_KEYS); gc.shape = 0; keep(); }
        } else if (e->key == (u32)KNOB_YELLOW) {
            if (shifted) {
                int swing = gc.swing + step;
                gc.swing = swing < 50 ? 50 : swing > 75 ? 75 : swing;
            } else if (gc.scale_on) step_locked_quality(step);
            else { gc.quality = wrap(gc.quality, step, GC_QUALITIES); gc.shape = 0; keep(); }
        }
        else if (e->key == (u32)KNOB_WHITE) {
            if (gc.red_state || (!shifted && k.edited)) move_window(k, step);
            else if (shifted) gc.at_end ^= 1;
            else {
                n = shape_count(gc.root * GC_QUALITIES + gc.quality);
                if (n < 1) n = 1;
                gc.shape = wrap(gc.shape, step, n);
                keep();
            }
        }
        return 1;
    }
    if (e->what == (u32)OP1F_DOWN || e->what == (u32)OP1F_DOWN_SHIFT) {
        u32 key = e->key;
        int shifted = e->shift || gc.shift_held;
        if (key == KEY_SHIFT) {
            gc.shift_held = 1;
            return OP1F_SEEN; // Receive release even between two quick partial sweeps.
        }
        if (gc.red_state == RED_LATCHED) {
            if (key == KEY_RED) { leave_edit(); return 1; }
            if (key == KEY_OCHRE || key == KEY_BLUE || key == KEY_BLUE_CLICK ||
                key == KEY_LEFT || key == KEY_RIGHT) return 1;
        }
        if (key == KEY_BLUE && shifted) {
            gc.blue_start = op1f_ms();
            gc.blue_held = 1;
            return 1;
        }
        if (key == KEY_BLUE_CLICK && shifted) {
            // The firmware may also send a click when the physical press ends.
            if (!gc.blue_held && op1f_ms() - gc.blue_release > 100) { gc.scale_on ^= 1; clear_alternates(); }
            return 1;
        }
        if (key == KEY_GREY) return 1;
        if (key == (u32)KEY_OCHRE) { gc.fitted ^= 1; cancel_ahead(); return 1; }
        if (key == (u32)KEY_RED) {
            if (shifted) {
                gc.red_start = op1f_ms();
                gc.red_state = RED_TAP;
                gc.strum_dir = 0;
                return 1;
            }
            gc.hold_mode ^= 1;
            if (!gc.hold_mode && !gc.white_held) { gc.play_key = -1; gc.queued = -1; silence(); clear_alternates(); }
            return 1;
        }
        if (key == (u32)KEY_T1 || key == (u32)KEY_T2 || key == (u32)KEY_T3 || key == (u32)KEY_T4) return 1;
        if (key == KEY_LIFT) { gc.clip_key = (signed char)gc.key; return 1; }
        if (key == KEY_DROP) { paste_key(); return 1; }
        if (key == KEY_LEFT || key == KEY_RIGHT) {
            if (!shifted) {
                int oct = gc.octave + (key == KEY_LEFT ? -1 : 1);
                if (oct >= -3 && oct <= 3) gc.octave = oct;
            } else if (!playing_now() && key == KEY_LEFT) drop_last();
            else if (!playing_now() && !gc.strings_down && !gc.gesture) append_step(0);
            return 1;
        }
        for (int i = 0; i < KEYS; ++i) if (key == (u32)WHITE_CODE[i]) { press_white(i); return 1; }
        for (int i = 0; i < 10; ++i) if (key == BLACK_CODE[i]) { on_black(i, 1, shifted); return 1; }
    }
    if (e->what == (u32)OP1F_UP && e->key == (u32)KEY_SHIFT) {
        gc.shift_held = 0;
        gc.strum_dir = 0;
        commit_gesture();
    }
    if (e->what == (u32)OP1F_UP) {
        u32 key = e->key;
        if (gc.blue_held && (key == KEY_BLUE || key == KEY_SHIFT)) {
            gc.blue_release = op1f_ms();
            if (gc.blue_held == 1) { gc.scale_on ^= 1; clear_alternates(); }
            gc.blue_held = 0;
        }
        // Either release order is safe. A latched edit ends on a new press.
        if (gc.red_state != RED_LATCHED && (key == KEY_RED || key == KEY_SHIFT)) {
            if (gc.red_state == RED_TAP) keep_alternates();
            leave_edit();
        }
        if (key == (u32)KEY_T1 || key == (u32)KEY_T2 || key == (u32)KEY_T3 || key == (u32)KEY_T4) return 1;
        if (key == (u32)KEY_GREY || key == (u32)KEY_OCHRE || key == (u32)KEY_RED || key == (u32)KEY_BLUE_CLICK) return 1;
        for (int i = 0; i < KEYS; ++i) if (key == (u32)WHITE_CODE[i]) { release_white(i); return 1; }
        for (int i = 0; i < 10; ++i) if (key == BLACK_CODE[i]) { on_black(i, 0, e->shift); return 1; }
    }
    return 0;
}

extern "C" void guitar_chords_run(unsigned host, unsigned how) OP1F_NAMED("guitar_chords_run");
extern "C" void guitar_chords_run(unsigned host, unsigned how) {
    (void)host;
    gc.seq_on = how == (unsigned)OP1F_RUN_ON;
    if (!gc.seq_on) {
        gc.play_key = gc.queued = -1;
        gc.white_held = gc.strings_down = gc.gesture = 0;
        gc.shift_held = gc.help_held = gc.blue_held = 0;
        leave_edit();
        clear_alternates();
        silence();
    }
    gc.clock_from = 0;
    gc.play_step = -1;
}

extern "C" int guitar_chords_playing(unsigned host) OP1F_NAMED("guitar_chords_playing");
extern "C" int guitar_chords_playing(unsigned host) {
    (void)host;
    return gc.seq_on && gc.play_key >= 0 ? 1 : 0;
}

extern "C" int guitar_chords_key(const Op1fKey* e) OP1F_NAMED("guitar_chords_key");
extern "C" int guitar_chords_key(const Op1fKey* e) {
    int down, i, string;
    if (!gc.seq_on || e->bytes < 32 || e->key < 0 || e->key > 23) return 0;
    wake();
    down = e->what == (u32)OP1F_DOWN;
    if (!down && e->what != (u32)OP1F_UP) return 0;
    for (string = 0; string < 10; ++string) {
        if (e->key != BLACK_KEY[string]) continue;
        on_black(string, down, e->shift || gc.shift_held);
        return 1;
    }
    for (i = 0; i < KEYS; ++i) {
        if (e->key != (int)WHITE[i]) continue;
        if (down) press_white(i);
        else release_white(i);
        return 1;
    }
    return 0;
}

// Sample the knob once per pair. The short step pays back the exact delay,
// even across an odd-length loop or an END transition to another pattern.
static u32 long_step(u32 pulses) {
    // 1/50 in Q22: same rounding for every step length without a runtime helper.
    return (pulses * gc.swing * 83886u + (1u << 21)) >> 22;
}

extern "C" void guitar_chords_tick(const Op1fTick* now) OP1F_NAMED("guitar_chords_tick");
extern "C" void guitar_chords_tick(const Op1fTick* now) {
    int step, length_at;
    u32 pulses;
    KeySlot* part;
    if (!gc.seq_on || now->bytes < 32) return;
    wake();
    gc.pulse = now->count;
    for (int s = 0; s < 6; ++s) if (gc.gate[s] && !--gc.gate[s]) release_string(s);
    if (gc.live.mask) play_due(gc.live, gc.part[gc.key]);
    int playing = gc.play_key;
    if (playing < 0) return;
    if (now->jumped) gc.play_step = -1;
    length_at = gc.length;
    if (length_at < 0 || length_at >= LENGTHS) length_at = LENGTH_EIGHTH;
    pulses = LENGTH_PULSE[length_at];
    if (gc.need_sync || now->jumped || gc.clock_length != length_at) {
        cancel_ahead();
        gc.need_sync = 0;
        gc.clock_from = now->count;
        gc.clock_length = length_at;
        gc.offbeat = 0;
        gc.span = long_step(pulses);
    }
    step = 0;
    while (step < STEP_MAX && now->count - gc.clock_from >= gc.span) {
        gc.clock_from += gc.span;
        gc.offbeat ^= 1;
        gc.span = gc.offbeat ? 2 * pulses - gc.span : long_step(pulses);
        step++;
    }
    if (now->count - gc.clock_from >= gc.span) gc.clock_from = now->count;
    part = &gc.part[playing];
    int next = gc.queued;
    int done = !part->len || (step && gc.play_step >= 0 && gc.play_step + step >= part->len);
    if (!gc.at_end || done) {
        if (next >= 0) {
            start_sound(next, done && step);
            return;
        }
        if (!gc.white_held && !gc.hold_mode) {
            gc.play_key = -1;
            release_notes();
            clear_alternates();
            return;
        }
    }
    if (part->len < 1) return;
    if (gc.play_step < 0 && !gc.ahead) {
        gc.play_step = 0;
        begin_step(part->step[0], 0, *part);
    } else if (step) {
        gc.play_step += step;
        while (gc.play_step >= part->len) gc.play_step -= part->len;
        if (gc.play_step == 0) gc.fit_prev = 255;
        const Step& current = part->step[gc.play_step];
        // A prepared stroke continues across the beat without restarting.
        if (step != 1 || gc.ahead != &current) begin_step(current, 0, *part);
        gc.ahead = 0;
    }
    play_pattern(*part);
}
