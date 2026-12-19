// Fourteen white keys, each a chord. The colours on the right are the four knobs:
// blue the root, ochre the type, grey the grip, red the note. Hold shift and
// that column becomes the scale, swing, end or now, and a strum. Press ochre
// for fitted or strict, grey to undo, red to hold. With shift, tap red to stop
// or hold it and turn to edit the string selected with a black key.

#include "build_r6e_card.h"
#include "shapes.h"

#pragma GCC optimize ("Os")

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

enum { KEY_HELP = 0, KEY_T1 = 6, KEY_T2 = 7, KEY_T3 = 8, KEY_T4 = 9, KEY_SHIFT = 38, KEY_LEFT = 36, KEY_RIGHT = 37, KEY_BLUE_CLICK = 54, KEY_OCHRE = 62, KEY_GREY = 63, KEY_RED = 64 };
enum { KNOB_BLUE = 0, KNOB_YELLOW = 1, KNOB_WHITE = 2, KNOB_RED = 3 };
enum { CHART_X = 57, NUT_Y = 46, STRING_GAP = 43, FRET_GAP = 40, FRETS = 4, TEXT_X = 310 };
enum { KEYS = 14, STEP_MAX = 32, LENGTHS = 7, SCALES = 10 };
enum { RED_UP, RED_TAP, RED_EDIT };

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
static const u8 STRING_KEY[6] = { 1, 3, 5, 8, 10, 13 };
static const u8 STRING_CODE[6] = { 13, 14, 15, 32, 22, 23 };
static const char LENGTH_NAME[LENGTHS][5] = { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64" };
static const u16 LENGTH_PULSE[LENGTHS] = { 384, 192, 96, 48, 24, 12, 6 };

struct KeySlot {
    u8 root, quality, shape, len;
    // Keep the stock grip as the reset point. The chart, picks and sequencer
    // all use the same six positions: -1 muted, 0 open, 1..4 on the chart.
    signed char fret[6];
    u8 base, edited, name_root, name_type;
    u8 step[STEP_MAX];  // One bit per picked string, zero for a rest.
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
    volatile int swing;
    u32 clock_from, span, rake_when, strum_last;
    int offbeat, play_step, rake_i, clock_length;
    int strum_dir, strum_rest, strum_string;
    int red_state, selected;
    u8 sounding[6], rake_mask, fit_prev;
    void *document, *controls, *guide;
    int showing_help;
    int stood;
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
    k.base = (raw[0] & 15) + 1;
    for (int i = 0; i < 6; ++i) k.fret[i] = take(raw, 4 + 3 * i) - 1;
    k.edited = 0;
    k.name_root = k.root;
    k.name_type = k.quality;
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
    gc.sounding[s] = 0;
}

static void silence(void) {
    for (int s = 0; s < 6; ++s) release_string(s);
    gc.rake_mask = 0;
    gc.strum_dir = 0;
}

static void edit_string(int step) {
    gc.red_state = RED_EDIT;
    KeySlot& k = gc.part[gc.key];
    int s = gc.selected;
    int fret = k.fret[s] + step;
    fret = fret < -1 ? -1 : fret > FRETS ? FRETS : fret;
    if (fret == k.fret[s]) return;
    release_string(s);
    k.fret[s] = fret;

    // Match all distinct pitches, not just a subset. Try the starting root
    // first so symmetric chords such as augmented triads keep their spelling.
    const u8* raw = stock(k);
    int tones = 0;
    k.edited = 0;
    for (int i = 0; i < 6; ++i) {
        if (k.fret[i] != take(raw, 4 + 3 * i) - 1) k.edited = 1;
        if (k.fret[i] >= 0) tones |= 1 << rel_pc(pitch_class(k, i), k.root);
    }
    if (!k.edited) { restore(k); return; }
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

static void strike_one(int string, const KeySlot& k, unsigned velocity) {
    // A pick on a muted string moves the X but still emits no note.
    gc.struck_at[string] = op1f_ms();
    if (k.fret[string] < 0) return;
    unsigned note = OPEN_MIDI[string] + absolute_fret(k, string);
    release_string(string);
    if (op1f_note_on(&op1f_card_guitar_chords, note, velocity, 0)) gc.sounding[string] = (u8)note;
}

static void arm_rake(u8 mask, u32 now) {
    gc.rake_mask = mask;
    gc.rake_i = 0;
    gc.rake_when = now;
}

static void sound_mask(u8 mask, const KeySlot& k) {
    for (int s = 0; s < 6; ++s) if (mask & (1 << s)) strike_one(s, k, 110);
}

static u8 chord_strings(const KeySlot& k) {
    u8 mask = 0;
    for (int s = 0; s < 6; ++s) if (k.fret[s] >= 0) mask |= 1 << s;
    return mask;
}

static void keep(void) {
    KeySlot* k = &gc.part[gc.key];
    gc.strum_dir = 0;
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

static void begin_step(u8 mask, int at_once, const KeySlot& k) {
    if (gc.fitted && mask) mask = fitted_mask(mask, k);
    if (at_once) sound_mask(mask, k);
    else arm_rake(mask, 0);
}

static void start_sound(int i) {
    silence();
    show_key(i);
    KeySlot& k = gc.part[i];
    gc.play_key = k.len ? i : -1;
    gc.queued = -1;
    if (k.len) {
        gc.play_step = 0;
        gc.need_sync = 1;
        gc.fit_prev = 255;
        begin_step(k.step[0], 1, k);
    } else {
        sound_mask(chord_strings(k), k);
    }
}

static void release_white(int i) {
    int n;
    gc.white_held &= ~(1u << i);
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
    gc.play_key = -1;
    gc.queued = -1;
    silence();
}

static void press_white(int i) {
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
        if (gc.red_state) { gc.red_state = RED_EDIT; return; }
        gc.strings_down = (u8)(gc.strings_down | bit);
        strike_one(string, gc.part[gc.key], 104);
        if (shifted || gc.shift_held) gc.gesture |= bit;
    } else {
        gc.strings_down = (u8)(gc.strings_down & (u8)~bit);
        if (!gc.strings_down && shifted) commit_gesture();
    }
}

static void append_step(u8 mask) {
    KeySlot* k = &gc.part[gc.key];
    if (k->len < STEP_MAX) k->step[k->len++] = mask;
}

static void commit_gesture(void) {
    if (!gc.gesture) return;
    append_step(gc.gesture);
    gc.gesture = 0;
}

static void drop_last(void) {
    KeySlot* k = &gc.part[gc.key];
    if (!k->len) return;
    k->len--;
}

// A sweep is live only. Each detent picks the next sounding string; a
// reversal or a pause starts a fresh sweep from the appropriate edge.
static void play_strum(int raw) {
    if (!raw) return;
    int dir = raw > 0 ? 1 : -1;
    u32 now = op1f_ms();
    if (dir != gc.strum_dir || now - gc.strum_last >= 460) {
        gc.strum_dir = dir;
        gc.strum_string = dir > 0 ? 0 : 5;
        gc.strum_rest = 0;
    }
    gc.strum_last = now;
    if ((unsigned)gc.strum_string >= 6) return;
    gc.strum_rest += raw * dir;
    const KeySlot& k = gc.part[gc.key];
    u8 playable = chord_strings(k);
    while (gc.strum_rest >= 1024 && (unsigned)gc.strum_string < 6) {
        int s = gc.strum_string;
        gc.strum_string += dir;
        if (!(playable & (1 << s))) continue;
        gc.strum_rest -= 1024;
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
        "grip\0when\0undo\0\0"
        "note\0strum\0hold\0stop/edit\0"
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

static void panel(void* canvas, int shifted, const KeySlot& k) {
    char buf[3];
    op1f_text_set(gc.document, "f", digits(k.base, buf), 0, OP1F_CENTRE);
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
    if (gc.red_state) label("s", "black keys");
    else if (gc.scale_on) {
        disc(canvas, 463, 69, 7, DENIM);
        disc(canvas, 463, 69, 4, BLACK);
        op1f_paint_box(canvas, 454, 71, 19, 12, DENIM);
        label("s", ROOTS[gc.sroot], SCALE_NAME[gc.stype]);
    } else label("s", "scale off");
    label("fit", gc.fitted ? "fitted" : "strict");
    if (gc.red_state) {
        int fret = absolute_fret(k, gc.selected);
        label("m", "");
        label("g", "string", digits(6 - gc.selected, buf));
        label("k", "key", digits(gc.key + 1, buf));
        if (fret > 0) label("n", "fret", digits(fret, buf));
        else label("n", fret ? "mute" : "open");
    } else if (shifted) {
        label("m", "swing", digits(gc.swing, buf));
        label("g", "");
        label("k", gc.at_end ? "end" : "now");
        label("n", "strum");
    } else {
        char grip[] = { (char)('1' + k.shape), '/', (char)('0' + shape_count(k.root * GC_QUALITIES + k.quality)), 0 };
        label("m", "");
        if (k.edited) label("g", "edited");
        else label("g", "grip ", grip);
        label("k", "key", digits(gc.key + 1, buf));
        label("n", LENGTH_NAME[gc.length], gc.hold_mode ? " hold" : "");
    }
    op1f_paint_box(canvas, TEXT_X, 183, 164, 2, WAX);
    int steps = k.len;
    label("p", digits(steps, buf), steps == 1 ? "step" : "steps");
    if (gc.play_key == gc.key) {
        for (int i = 0; i < 10; ++i)
            op1f_paint_box(canvas, 462 + i, 195 + i, 1, 19 - 2 * i, HONEY);
    }
}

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
    const u8* raw = stock(k);
    int base = k.base;
    panel(canvas, shifted, k);

    // The top edge stays heavier on higher grips, but only fret one has a nut.
    const int left = CHART_X - 14, width = STRING_GAP * 5 + 29;
    op1f_paint_box(canvas, left, NUT_Y, width, FRET_GAP * FRETS, BOARD);
    int top = base == 1 ? 10 : 6;
    op1f_paint_box(canvas, left, NUT_Y - top, width, top, base == 1 ? IVORY : ASH);
    for (int fret = 1; fret <= FRETS; ++fret)
        op1f_paint_box(canvas, left, NUT_Y + fret * FRET_GAP, width, 3, STEEL);
    for (int string = 0; string < 6; ++string) {
        int sx = CHART_X + string * STRING_GAP;
        int fret = k.fret[string];
        int gauge = 4 - (string >> 1);
        int selected = gc.red_state && gc.selected == string;
        unsigned ink = selected || (gc.strings_down & (1 << string)) ? POPPY : ASH;
        if (selected) op1f_paint_box(canvas, sx - 10, 214, 21, 4, POPPY);
        op1f_paint_box(canvas, sx - (gauge >> 1), NUT_Y, gauge, FRET_GAP * FRETS, ink);
        // Damped sideways vibration, independent of tempo and key release.
        static const signed char wobble[] = { 3, -3, 2, -2, 1, -1 };
        u32 age = (ms - gc.struck_at[string]) >> 4;
        if (age < sizeof wobble) sx += wobble[age];
        if (fret < 0) {
            paint(canvas, sx - 7, 9, "X", selected ? POPPY : ASH);
        } else if (!fret) {
            disc(canvas, sx, 19, 10, tone_colour(k, string));
            disc(canvas, sx, 19, 6, BLACK);
        } else {
            int cy = NUT_Y + (fret - 1) * FRET_GAP + FRET_GAP / 2 + 1;
            disc(canvas, sx, cy, 18, BOARD);
            disc(canvas, sx, cy, 16, tone_colour(k, string));
            int finger = k.edited ? 0 : take(raw, 22 + 3 * string);
            if (finger >= 1 && finger <= 4) {
                char mark[] = { (char)('0' + finger), 0 };
                paint(canvas, sx - 7, cy - 10, mark, BOARD);
            }
        }
    }
}

static void wake(void) {
    if (gc.said) return;
    for (int i = 0; i < KEYS; ++i) restore(gc.part[i]);
    gc.said = 1;
    gc.length = 3;
    gc.key = 0;
    gc.play_key = -1;
    gc.queued = -1;
    gc.at_end = 1;
    gc.fitted = 1;
    gc.swing = 50;
    gc.clock_length = -1;
}

extern "C" void guitar_chords_open(void) OP1F_NAMED("guitar_chords_open");
extern "C" void guitar_chords_open(void) { gc.pending = 1; }

extern "C" void guitar_chords_frame(const Op1fFrame* now) OP1F_NAMED("guitar_chords_frame");
extern "C" void guitar_chords_frame(const Op1fFrame* now) {
    if (now->bytes < 40) return;
    wake();
    if (gc.said == 1) {
        gc.said = 2;
        op1f_log(3, LOG_FILE, 1, "guitar chords: version 12");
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
        gc.red_state = RED_UP;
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
        if (e->key == (u32)KNOB_RED) {
            if (gc.red_state) edit_string(step);
            else if (shifted) play_strum(e->turn);
            else if (step) gc.length = wrap(gc.length, step, LENGTHS);
            return 1;
        }
        if (step == 0) return 1;
        const KeySlot& k = gc.part[gc.key];
        if (!shifted && k.edited && k.name_type != GC_QUALITIES &&
            (e->key == KNOB_BLUE || e->key == KNOB_YELLOW)) {
            gc.root = k.name_root;
            gc.quality = k.name_type;
        }
        if (e->key == (u32)KNOB_BLUE) {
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
            if (shifted) gc.at_end ^= 1;
            else if (k.edited) keep();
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
        if (key == (u32)KEY_SHIFT) gc.shift_held = 1;
        if (key == (u32)KEY_BLUE_CLICK && shifted) { gc.scale_on ^= 1; return 1; }
        if (key == (u32)KEY_GREY) { drop_last(); return 1; }
        if (key == (u32)KEY_OCHRE) { gc.fitted ^= 1; return 1; }
        if (key == (u32)KEY_RED) {
            if (shifted) {
                gc.red_state = RED_TAP;
                gc.strum_dir = 0;
                return 1;
            }
            gc.hold_mode ^= 1;
            if (!gc.hold_mode && !gc.white_held) { gc.play_key = -1; gc.queued = -1; silence(); }
            return 1;
        }
        if (key == (u32)KEY_T1 || key == (u32)KEY_T2 || key == (u32)KEY_T3 || key == (u32)KEY_T4) return 1;
        if (key == (u32)KEY_RIGHT && e->shift && !gc.strings_down && !gc.gesture) { append_step(0); return 1; }
        if (key == (u32)KEY_LEFT && e->shift) { drop_last(); return 1; }
        for (int i = 0; i < KEYS; ++i) if (key == (u32)WHITE_CODE[i]) { press_white(i); return 1; }
        for (int i = 0; i < 6; ++i) if (key == (u32)STRING_CODE[i]) { on_string(i, 1, e->shift); return 1; }
    }
    if (e->what == (u32)OP1F_UP && e->key == (u32)KEY_SHIFT) {
        gc.shift_held = 0;
        gc.strum_dir = 0;
        commit_gesture();
    }
    if (e->what == (u32)OP1F_UP) {
        u32 key = e->key;
        // Either release order ends the gesture. Only an unused press stops.
        if (gc.red_state && (key == KEY_RED || key == KEY_SHIFT)) {
            if (gc.red_state == RED_TAP) {
                gc.play_key = gc.queued = -1;
                silence();
            }
            gc.red_state = RED_UP;
        }
        if (key == (u32)KEY_T1 || key == (u32)KEY_T2 || key == (u32)KEY_T3 || key == (u32)KEY_T4) return 1;
        if (key == (u32)KEY_GREY || key == (u32)KEY_OCHRE || key == (u32)KEY_RED || key == (u32)KEY_BLUE_CLICK) return 1;
        for (int i = 0; i < KEYS; ++i) if (key == (u32)WHITE_CODE[i]) { release_white(i); return 1; }
        for (int i = 0; i < 6; ++i) if (key == (u32)STRING_CODE[i]) { on_string(i, 0, e->shift); return 1; }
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
        gc.shift_held = gc.help_held = 0;
        gc.red_state = RED_UP;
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
    for (string = 0; string < 6; ++string) {
        if (e->key != (int)STRING_KEY[string]) continue;
        on_string(string, down, gc.shift_held);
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
    // 1/50 in Q22: same rounding for all seven grids without a runtime helper.
    return (pulses * gc.swing * 83886u + (1u << 21)) >> 22;
}

extern "C" void guitar_chords_tick(const Op1fTick* now) OP1F_NAMED("guitar_chords_tick");
extern "C" void guitar_chords_tick(const Op1fTick* now) {
    int step, length_at;
    u32 pulses;
    KeySlot* part;
    if (!gc.seq_on || now->bytes < 32) return;
    wake();
    int playing = gc.play_key;
    if (playing < 0) return;
    if (now->jumped) gc.play_step = -1;
    length_at = gc.length;
    if (length_at < 0 || length_at >= LENGTHS) length_at = 3;
    pulses = LENGTH_PULSE[length_at];
    if (gc.need_sync || now->jumped || gc.clock_length != length_at) {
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
    if (next >= 0) {
        int done = part->len < 1 || (step > 0 && gc.play_step >= 0 && gc.play_step + step >= part->len);
        if (!gc.at_end || done) {
            start_sound(next);
            if (done && step) gc.need_sync = 0;
            return;
        }
    }
    if (part->len < 1) return;
    if (gc.play_step < 0) {
        gc.play_step = 0;
        begin_step(part->step[0], 0, *part);
    } else if (step) {
        gc.play_step += step;
        while (gc.play_step >= part->len) gc.play_step -= part->len;
        if (gc.play_step == 0) gc.fit_prev = 255;
        begin_step(part->step[gc.play_step], 0, *part);
    }
    if (gc.rake_mask && gc.rake_when == 0) gc.rake_when = now->count;
    u32 elapsed = now->count - gc.clock_from;
    while (gc.rake_mask && (gc.rake_i == 0 || now->count - gc.rake_when >= 2 || elapsed + 1 >= gc.span)) {
        while (gc.rake_i < 6 && (gc.rake_mask & (u8)(1 << gc.rake_i)) == 0) gc.rake_i++;
        if (gc.rake_i >= 6) { gc.rake_mask = 0; break; }
        strike_one(gc.rake_i, *part, 104);
        gc.rake_mask = (u8)(gc.rake_mask & (u8)~(1 << gc.rake_i));
        gc.rake_i++;
        if (gc.rake_i == 1) gc.rake_when = now->count;
        else gc.rake_when += 2;
    }
}
