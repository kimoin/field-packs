// long play: two sides of a record beside the stock album. Each song is a WAV file in the pack
// folder, so disk mode can copy it off. The list is a small text file. The audio is longer than the
// base's file helper can write, so the frame callback reads and writes it with the firmware's file
// calls. The audio thread only moves samples through a ring. The pack changes no place of the firmware.
//
// A side is 25:00. Songs sit from the outside in. The SVG layers share one spindle;
// the tonearm swings around its own pivot. Blue press stops. Yellow press
// starts the chosen song. Turning it chooses another song, and during play the choice waits
// until yellow is pressed. One groove runs the whole side: a short blank stretch sits between
// songs, and the needle stays down through that and through the empty end until it meets the
// margin before the label. White is manual: press
// lifts, turn moves the arm anywhere, press lowers. Red press arms a recording. Holding red opens the level,
// normal or auto and how loud the start must be. Sound there only moves the meter.
// The same level opens while a take is waiting to start, or while a take is paused.
// tracks.txt is the list a person reads over MTP. album.txt stays the pack's own index.
// T2, while stopped, plays the chosen track. Shift and T2 imports tape or an album side.
// A long press of COM on the album enters, and after that a short press returns. A long press
// in the page goes back to the album. The page also opens from Settings, under PACKS.

#include "build_r6e_card.h"

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef signed short s16;

enum { KEY_T1 = 6, KEY_T2 = 7, KEY_T3 = 8, KEY_T4 = 9, KEY_LIFT = 10, KEY_DROP = 11 };
enum { KEY_REC_BTN = 33, KEY_PLAY_BTN = 34, KEY_STOP_BTN = 35 };
enum { KEY_HELP = 0, KEY_LEFT = 36, KEY_RIGHT = 37, KEY_SHIFT = 38, KEY_COM = 44, OUTPUT = 44, HOLD_MS = 600, JUMP = 10 * 44100 };
enum { UI_MAIN = 0, UI_NAME = 2, UI_ASK = 4, UI_LEVEL = 7, UI_ADD = 8 };
enum { ADD_CLIP = 1, ADD_A = 2, ADD_B = 3 };
enum { ASK_NONE = 0, ASK_DELETE = 1 };
enum { KNOB_BLUE = 0, KNOB_YELLOW = 1, KNOB_WHITE = 2, KNOB_RED = 3 };
enum { TRACKS = 48, NAME = 32, ROWS = 6, FOLDER = 0, ASK_RING = 0, ASK_STAGE = 1 };
enum { WAV = 44, SIDE = 25 * 60 * 44100, RING = 1 << 16, RING_MASK = RING - 1, BUDGET = 2048 };
enum { KEY_PRESS_BLUE = 61, KEY_PRESS_YELLOW = 62, KEY_CLICK_YELLOW = 55, KEY_PRESS_WHITE = 63, KEY_CLICK_WHITE = 56, KEY_PRESS_RED = 64 };
enum Pose { REST, SPIN, LIFT, MOVE, HOVER, DROP, CUE, PLAYING, GAP, RUNOUT, DWELL, RETURN, CRADLE, PARK, CUT };
enum Destination { HOME, HAND, SONG, RECORD };
enum { CX = 97, CY = 105, R_OUT = 90, R_IN = 36, PX = 207, PY = 37, ARM_LEN = 150 };
enum { LEAD_MS = 3000, RETURN_MS = 2400, DWELL_MS = 1000, LIFT_MS = 600, DROP_MS = 1200, GAP_MS = 1000 };
enum { PH_OFF = 0, PH_WAIT = 1, PH_REC = 2, PH_FLUSH = 3, PH_PLAY = 4 };
enum { NEXT_OFF, NEXT_FLUSH };
enum Album { STARTUP, USB, READY, RETRY, NO_INDEX, BAD_INDEX };
enum { INDEX_ROOM = 4096, LIST_ROOM = 64 * 48, LINE = 64, LEAF = 40, PATH = 96 };

static_assert(SIDE < 0x40000000u, "a side's bytes fit the low word");
static_assert(SIDE == 25 * 60 * 44100, "a side is 25:00");
static_assert(RING * 4 == 262144, "the ring is the memory ask");
static_assert(JUMP == 441000, "ten seconds");

static const char LOG_FILE[] = "op1f/long_play.cpp";
static const char INDEX[] = "album.txt";
static const char LISTING[] = "tracks.txt";
static const char WRITE_MODE[] = "w+b";
static const char FREE_PATH[] = "/yaffs2";
static const char LETTERS[] = " abcdefghijklmnopqrstuvwxyz0123456789-";
enum { LETTER_N = sizeof(LETTERS) - 1 };
#define READ_MODE ((const char*)0x848daec0u)

typedef int (*FileOpenFn)(const char* path, const char* mode);
typedef int (*FileReadFn)(void* buffer, int size, int count, int descriptor);
typedef int (*FileCloseFn)(int descriptor);
typedef int (*FileSeekFn)(int descriptor, unsigned offset_low, unsigned offset_high, int from);
typedef int (*FileMakeFn)(const char* path, const char* mode);
typedef int (*FileWriteFn)(const void* data, unsigned size, unsigned count, int handle);
typedef void (*FileShutFn)(int handle);
typedef long long (*FreeSpaceFn)(const char* path);
typedef int (*RenameFn)(const char* from, const char* to);

#define STOCK_FILE_OPEN ((FileOpenFn)0x8fc8a9d8u)
#define STOCK_FILE_READ ((FileReadFn)0x8fc8a9a8u)
#define STOCK_FILE_CLOSE ((FileCloseFn)0x8fc8a994u)
#define STOCK_FILE_SEEK ((FileSeekFn)0x8c0a3630u)
#define STOCK_FILE_MAKE ((FileMakeFn)0x8fcba988u)
#define STOCK_FILE_WRITE ((FileWriteFn)0x8fcba8c0u)
#define STOCK_FILE_SHUT ((FileShutFn)0x8fcba8acu)
#define STOCK_FREE_SPACE ((FreeSpaceFn)0x8c0a4730u)
#define STOCK_RENAME ((RenameFn)0x8c051f88u)

typedef int (*PartOpenFn)(const char* name);
typedef int (*PartReadFn)(int handle, unsigned offset, unsigned bytes, void* buffer);
typedef int (*PartShutFn)(int handle);

#define PART_OPEN ((PartOpenFn)0x8d501008u)
#define PART_READ ((PartReadFn)0x8d500688u)
#define PART_SHUT ((PartShutFn)0x8d500438u)

extern "C" const Op1fCard op1f_card_long_play OP1F_NAMED("op1f_card_long_play");

struct Track {
    u16 id;
    u8 side;
    u32 frames;
    u32 fade;
    char name[NAME + 1];
};

static Track song[TRACKS];


static const int METER_FS = 1024;
static const int TRIG_PEAK[8] = { 20, 40, 70, 120, 200, 340, 560, 900 };
static int add_ch[4];
static char add_leaf[LEAF];
static char add_note[24];
static char add_text[1024];
static int add_acc[512 * 2];

static char edit_text[NAME + 1];
static char index_text[INDEX_ROOM];
static char listed[LIST_ROOM];
struct PlaybackState {
    int cue_at;
    u16 next_id;
    int sel;
    int rec_fd;
    int play_fd;
    int add_part;
    int add_fd;
    u8 song_n;
    int cur_side, side_pending;
    int rec_side;
    u32 rec_origin;
    Pose pose;
    Destination destination;
    int gap_next, elapsed_time;
    int holding, held_index;
    u32 held_frame;
    int phase, after, wait_fresh;
    int play_index;
    u32 was_shown;
    u32 wait_tick;
    int rec_on, rec_interrupted;
    int play_on;
    u32 rec_id, max_take, wrote, file_frame, eof;
    volatile u32 audio_mode, audio_seen, audio_ticks, blank_groove;
    volatile u32 rec_w, rec_r, play_w, play_r;
    volatile u32 missed, dropped;
    volatile void* ring;
    volatile int g_turn, g_press, g_arrow, g_yel, g_red;
    volatile u32 g_yel_press;
    volatile u32 g_t1, g_t2, g_t3, g_t4, g_name, g_delete;
    volatile u32 g_stop_btn, g_blue_press;
    volatile u32 blue_down, blue_fired, blue_at;
    volatile u32 red_down, red_fired, red_at, red_short;
    int rec_armed;
    int rec_paused;
    int rec_auto, rec_level, meter_hold;
    u32 meter_ms;
    volatile int rec_listen, rec_trig, rec_live, hear_raw, trig_peak, rec_meter;
    int pick;
    int add_kind, add_run, add_wide, add_ch_n, add_album, add_scan;
    u32 add_frames, add_done, add_from, add_last, add_id, add_note_at;
    volatile u32 shift_held, help_held;
    volatile u32 com_down, com_fired, com_at, com_wait, com_quick;
    void* document;
    Album album;
    u32 asked, opening, dirty, notice, said_version, said_stage;
    int window;
    int title_track_id, title_row, title_width, title_start, title_trim;
    u32 title_at;
    int ui, ask;
    int edit_at, edit_on, edit_turned;
};
static PlaybackState lp;
static short piece[BUDGET * 2] __attribute__((aligned(32)));

static void wake(void) {
    static volatile int ready;
    if (ready) return;
    lp.cue_at = -1;
    lp.next_id = 1;
    lp.sel = -1;
    lp.rec_fd = -1;
    lp.play_fd = -1;
    lp.add_part = -1;
    lp.add_fd = -1;
    ready = 1;
}

static void publish(volatile u32* word, u32 value) {
    unsigned was = op1f_mask();
    *word = value;
    op1f_unmask(was);
}

#pragma GCC push_options
#pragma GCC optimize ("Os")
static u32 divu(u32 n, u32 d) {
    u32 q = 0, r = 0;
    for (int i = 31; i >= 0; --i) {
        r <<= 1;
        if ((n >> i) & 1u) r |= 1u;
        if (r >= d) {
            r -= d;
            q |= 1u << i;
        }
    }
    return q;
}

static u32 modu(u32 n, u32 d) {
    u32 r = 0;
    for (int i = 31; i >= 0; --i) {
        r <<= 1;
        if ((n >> i) & 1u) r |= 1u;
        if (r >= d) r -= d;
    }
    return r;
}

static u32 mul10(u32 n) { return (n << 3) + (n << 1); }
static u32 mul60(u32 n) { return (n << 6) - (n << 2); }

static int same(const char* a, const char* b) {
    int i = 0;
    while (a[i] && a[i] == b[i]) ++i;
    return a[i] == 0 && b[i] == 0;
}

static char* put_c(char* p, char* end, char c) {
    if (!p || p + 1 >= end) return 0;
    *p++ = c;
    *p = 0;
    return p;
}

static char* put_s(char* p, char* end, const char* s) {
    while (p && *s) p = put_c(p, end, *s++);
    return p;
}

static char* put_u(char* p, char* end, u32 n) {
    char tmp[10];
    int i = 0;
    if (!n) tmp[i++] = '0';
    while (n && i < 10) {
        u32 q = divu(n, 10);
        tmp[i++] = (char)('0' + (n - mul10(q)));
        n = q;
    }
    while (i && p) p = put_c(p, end, tmp[--i]);
    return p;
}

static char* put_time(char* p, char* end, u32 frames) {
    u32 sec = divu(frames, 44100u);
    u32 m = divu(sec, 60u);
    u32 s = sec - mul60(m);
    p = put_u(p, end, m);
    p = put_c(p, end, ':');
    if (s < 10u) p = put_c(p, end, '0');
    return put_u(p, end, s);
}

static void format_clock(char* dst, u32 frames, int neg) {
    u32 sec = divu(frames, 44100u);
    u32 m = divu(sec, 60u);
    u32 s = sec - mul60(m);
    u32 mt, mo, st, so;
    if (m > 99u) m = 99u;
    mt = divu(m, 10u);
    mo = m - mul10(mt);
    st = divu(s, 10u);
    so = s - mul10(st);
    if (neg) *dst++ = '-';
    dst[0] = (char)('0' + mt);
    dst[1] = (char)('0' + mo);
    dst[2] = ':';
    dst[3] = (char)('0' + st);
    dst[4] = (char)('0' + so);
    dst[5] = 0;
}

static void copy_track(Track* d, const Track* s) {
    d->id = s->id;
    d->side = s->side;
    d->frames = s->frames;
    d->fade = s->fade;
    for (int i = 0; i < NAME + 1; ++i) d->name[i] = s->name[i];
}

static void insert_at(int ix, const Track* t);
static void write_listing(void);
static u32 side_used(int side) {
    u32 n = 0;
    for (int i = 0; i < (int)lp.song_n; ++i)
        if (song[i].side == (u8)side) n += song[i].frames;
    return n;
}

static int side_count(int side) {
    int n = 0;
    for (int i = 0; i < (int)lp.song_n; ++i)
        if (song[i].side == (u8)side && song[i].frames) ++n;
    return n;
}

static int side_nth(int side, int n) {
    for (int i = 0; i < (int)lp.song_n; ++i) {
        if (song[i].side != (u8)side || !song[i].frames) continue;
        if (n == 0) return i;
        --n;
    }
    return -1;
}

static u32 side_origin(int ix) {
    u32 n = 0;
    u8 side = song[ix].side;
    for (int i = 0; i < ix; ++i)
        if (song[i].side == side) n += song[i].frames;
    return n;
}

static int nth_at(int side, u32 frame) {
    u32 t = 0;
    int n = 0;
    for (int i = 0; i < (int)lp.song_n; ++i) {
        if (song[i].side != (u8)side || !song[i].frames) continue;
        if (frame < t + song[i].frames) return n;
        t += song[i].frames;
        ++n;
    }
    return -1;
}

static int nth_of(int ix) {
    int n = 0;
    int i;
    if (ix < 0 || ix >= (int)lp.song_n) return -1;
    for (i = 0; i < ix; ++i)
        if (song[i].side == song[ix].side && song[i].frames) n++;
    return n;
}

static int side_slot(int side) {
    if (side == 0) {
        for (int i = 0; i < (int)lp.song_n; ++i)
            if (song[i].side) return i;
    }
    return (int)lp.song_n;
}

static int row_count(void) { return (int)lp.song_n; }

static void clamp_sel(void) {
    int n = row_count();
    if (n <= 0) { lp.sel = -1; return; }
    if (lp.sel >= n) lp.sel = n - 1;
    if (lp.sel < -1) lp.sel = -1;
    if (lp.sel < 0) lp.sel = 0;
}

static int known(u32 id) {
    for (int i = 0; i < (int)lp.song_n; ++i)
        if (song[i].id == id) return 1;
    return 0;
}

static void id_wav(char* name, u32 id) {
    name[0] = 't';
    for (int i = 4; i > 0; --i) {
        u32 q = divu(id, 10u);
        name[i] = (char)('0' + (id - mul10(q)));
        id = q;
    }
    name[5] = '.';
    name[6] = 'w';
    name[7] = 'a';
    name[8] = 'v';
    name[9] = 0;
}

static void leaf_of(const Track* t, char* out) {
    if (!t->name[0]) { id_wav(out, t->id); return; }
    int i = 0;
    while (t->name[i] && i < NAME) { out[i] = t->name[i]; ++i; }
    out[i++] = '.';
    out[i++] = 'w';
    out[i++] = 'a';
    out[i++] = 'v';
    out[i] = 0;
}

// A zero-byte read checks the file size without loading any audio. Only
// NO_FILE makes a name safe to create, even when it's absent from album.txt.
enum FileState { MISSING, PRESENT, READ_ERROR };
static FileState file_state(const char* leaf) {
    int size = op1f_read(&op1f_card_long_play, FOLDER, leaf, 0, 0);
    if (size == OP1F_NO_FILE) return MISSING;
    return size == OP1F_TOO_LARGE || size == 0 ? PRESENT : READ_ERROR;
}

static int indexed(const char* leaf) {
    char other[LEAF];
    for (int i = 0; i < (int)lp.song_n; ++i) {
        leaf_of(&song[i], other);
        if (same(leaf, other)) return 1;
    }
    return 0;
}

static int track_path(const char* leaf, char* out) {
    return op1f_path(&op1f_card_long_play, FOLDER, leaf, out, PATH) > 0;
}

static void remove_at(int ix) {
    for (int i = ix; i + 1 < (int)lp.song_n; ++i) copy_track(&song[i], &song[i + 1]);
    if (lp.song_n) lp.song_n--;
}

static void drop_try(const char* name) {
    // Never retry by name across USB: the computer may have replaced it.
    op1f_remove(&op1f_card_long_play, FOLDER, name);
}

static int take_u(const char** p, const char* end, u32* n) {
    const char* s = *p;
    if (s >= end || *s < '0' || *s > '9') return 0;
    u32 v = 0;
    while (s < end && *s >= '0' && *s <= '9') {
        if (v > 400000000u) return 0;
        v = mul10(v) + (u32)(*s - '0');
        ++s;
    }
    *n = v;
    *p = s;
    return 1;
}

static int parse_track(const char* line, const char* end, Track* t, int with_fade, int with_side) {
    const char* p = line;
    u32 id, frames;
    if (!take_u(&p, end, &id) || id == 0 || id > 9999u) return 0;
    if (p >= end || *p != ' ') return 0;
    ++p;
    if (!take_u(&p, end, &frames) || !frames || frames > SIDE) return 0;
    t->fade = 0;
    t->side = 0;
    if (with_fade) {
        u32 fade;
        if (p >= end || *p != ' ') return 0;
        ++p;
        if (!take_u(&p, end, &fade)) return 0;
        t->fade = fade;
    }
    if (with_side) {
        u32 sd;
        if (p >= end || *p != ' ') return 0;
        ++p;
        if (!take_u(&p, end, &sd) || sd > 1u) return 0;
        t->side = (u8)sd;
    }
    if (p < end && *p++ != ' ') return 0;
    int i = 0;
    while (p < end && *p != '\r' && i < NAME) {
        char c = *p++;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != ' ' && c != '-' && (c < 'a' || c > 'z') && (c < '0' || c > '9')) return 0;
        t->name[i++] = c;
    }
    if (p != end) return 0;
    while (i > 0 && t->name[i - 1] == ' ') --i;
    t->name[i] = 0;
    t->id = (u16)id;
    t->frames = frames;
    return 1;
}

static const char* next_line(const char* p, const char** start, const char** end) {
    if (*p == 0) return 0;
    *start = p;
    while (*p && *p != '\n') ++p;
    *end = p;
    if (*end > *start && *(*end - 1) == '\r') *end = *end - 1;
    if (*p == '\n') ++p;
    return p;
}

static int parse_index(int bytes, int& changed) {
    index_text[bytes] = 0;
    const char *p = index_text, *a, *b;
    p = next_line(p, &a, &b);
    if (!p || b != a + 1 || (*a != '2' && *a != '3' && *a != '4')) return 0;
    int with_fade = *a == '3' || *a == '4';
    int with_side = *a == '4';
    p = next_line(p, &a, &b);
    if (!p || b - a < 6 || a[0] != 'n' || a[1] != 'e' || a[2] != 'x' || a[3] != 't' || a[4] != ' ') return 0;
    const char* q = a + 5;
    u32 nxt;
    if (!take_u(&q, b, &nxt) || q != b || nxt > 9999u) return 0;
    p = next_line(p, &a, &b);
    if (!p || b - a < 3 || a[0] != 'n' || a[1] != ' ') return 0;
    q = a + 2;
    u32 count;
    if (!take_u(&q, b, &count) || q != b || count > (u32)TRACKS) return 0;
    for (u32 i = 0; i < count; ++i) {
        Track t;
        char leaf[LEAF];
        p = next_line(p, &a, &b);
        if (!p || !parse_track(a, b, &t, with_fade, with_side)) return 0;
        leaf_of(&t, leaf);
        if (known(t.id) || indexed(leaf) || t.frames > SIDE - side_used(t.side)) return 0;
        if (t.id != song[i].id || t.frames != song[i].frames || t.side != song[i].side ||
            !same(t.name, song[i].name)) changed = 1;
        copy_track(&song[i], &t);
        lp.song_n++;
    }
    lp.next_id = nxt < 1u ? 1u : (u16)nxt;
    if (*p && *p != '\r' && *p != '\n') {
        p = next_line(p, &a, &b);
        if (b - a < 6 || a[0] != 'a' || a[1] != 't' || a[2] != ' ') return 0;
        q = a + 3;
        u32 hx, hf;
        if (!take_u(&q, b, &hx) || q == b || *q++ != ' ' || !take_u(&q, b, &hf) || q != b) return 0;
        if (hx < lp.song_n && hf < song[hx].frames) {
            lp.holding = 1;
            lp.held_index = (int)hx;
            lp.held_frame = hf;
        }
    }
    while (*p == '\r' || *p == '\n') ++p;
    return p == index_text + bytes;
}

static int save_index(void) {
    char* p = index_text;
    char* end = index_text + INDEX_ROOM;
    p = put_s(p, end, "4\nnext ");
    p = put_u(p, end, lp.next_id);
    p = put_s(p, end, "\nn ");
    p = put_u(p, end, lp.song_n);
    p = put_c(p, end, '\n');
    for (int i = 0; i < (int)lp.song_n && p; ++i) {
        p = put_u(p, end, song[i].id);
        p = put_c(p, end, ' ');
        p = put_u(p, end, song[i].frames);
        p = put_c(p, end, ' ');
        p = put_u(p, end, song[i].fade);
        p = put_c(p, end, ' ');
        p = put_u(p, end, song[i].side);
        if (song[i].name[0]) {
            p = put_c(p, end, ' ');
            p = put_s(p, end, song[i].name);
        }
        p = put_c(p, end, '\n');
    }
    if (p && lp.holding) {
        p = put_s(p, end, "at ");
        p = put_u(p, end, (u32)lp.held_index);
        p = put_c(p, end, ' ');
        p = put_u(p, end, lp.held_frame);
        p = put_c(p, end, '\n');
    }
    if (!p) return 0;
    int bytes = (int)(p - index_text);
    int answer = op1f_write(&op1f_card_long_play, FOLDER, INDEX, index_text, (unsigned)bytes);
    if (answer == bytes) write_listing();
    return answer == bytes;
}

static void write_listing(void) {
    char* p = index_text;
    char* end = index_text + INDEX_ROOM;
    int side, n, i, ix;
    p = put_s(p, end, "Side A\n");
    for (side = 0; side < 2 && p; ++side) {
        if (side == 1) p = put_s(p, end, "Side B\n");
        n = side_count(side);
        for (i = 0; i < n && p; ++i) {
            ix = side_nth(side, i);
            if (ix < 0) continue;
            p = put_u(p, end, (u32)(i + 1));
            p = put_s(p, end, ". ");
            if (song[ix].name[0]) p = put_s(p, end, song[ix].name);
            else {
                p = put_s(p, end, "track ");
                p = put_u(p, end, (u32)(i + 1));
            }
            p = put_s(p, end, " (");
            p = put_time(p, end, song[ix].frames + 22050u);
            p = put_s(p, end, ")\n");
        }
    }
    if (!p) return;
    op1f_write(&op1f_card_long_play, FOLDER, LISTING, index_text, (unsigned)(p - index_text));
}

static int is_wav(const char* name) {
    int n = 0;
    while (name[n]) ++n;
    if (n < 5) return 0;
    return name[n - 4] == '.' && (name[n - 3] | 32) == 'w' &&
           (name[n - 2] | 32) == 'a' && (name[n - 1] | 32) == 'v';
}

static void say_add(const char* s);

static Album read_album(void) {
    int before = lp.song_n, changed = 0;
    lp.song_n = lp.holding = lp.dirty = 0;
    lp.next_id = 1;
    int got = op1f_list(&op1f_card_long_play, FOLDER, listed, LIST_ROOM);
    if (got < 0) return RETRY;
    int bytes = op1f_read(&op1f_card_long_play, FOLDER, INDEX, index_text, INDEX_ROOM - 1);
    if (bytes == OP1F_TOO_LARGE) return BAD_INDEX;
    if (bytes == OP1F_NO_FILE) {
        const char* p = listed;
        char take[LEAF];
        id_wav(take, lp.rec_id);
        for (int i = 0; i < got; ++i) {
            if (same(p, INDEX)) return RETRY;
            if (is_wav(p) && !(lp.rec_on && same(p, take))) return NO_INDEX;
            while (*p++) {}
        }
    } else {
        if (bytes < 0) return RETRY;
        if (!parse_index(bytes, changed)) return BAD_INDEX;
    }

    // A directory listing can be truncated. Only prune when the individual
    // lookup also says missing, and commit nothing until every check succeeds.
    int missing = 0;
    for (int i = lp.song_n - 1; i >= 0; --i) {
        char leaf[LEAF];
        leaf_of(&song[i], leaf);
        FileState state = file_state(leaf);
        if (state == PRESENT) continue;
        if (state == READ_ERROR) return RETRY;
        const char* p = listed;
        for (int j = 0; j < got; ++j) {
            if (same(p, leaf)) return RETRY;
            while (*p++) {}
        }
        remove_at(i);
        ++missing;
    }
    if (missing) {
        lp.holding = 0;
        lp.dirty = 1;
        if (!lp.song_n) lp.next_id = 1;
    } else if (bytes >= 0 || got) write_listing();

    if (!lp.song_n && (missing || before)) say_add("album cleared");
    else if (missing) {
        char note[24];
        char* p = put_u(note, note + sizeof note, missing);
        put_s(p, note + sizeof note, missing == 1 ? " track missing" : " tracks missing");
        say_add(note);
    } else if (lp.album == USB && (changed || before != lp.song_n)) {
        say_add(before ? "album updated" : "album restored");
    }
    lp.notice = add_note[0] != 0;
    return READY;
}

static u32 disk_room(void) {
    union { long long n; u32 w[2]; } f;
    f.n = STOCK_FREE_SPACE(FREE_PATH);
    if (f.w[0] == 0xffffffffu && f.w[1] == 0xffffffffu) return 0;
    if (f.w[1] != 0) return (u32)SIDE;
    u32 margin = 1u << 20;
    if (f.w[0] <= margin + 64u) return 0;
    u32 frames = (f.w[0] - margin) >> 2;
    if (frames > (u32)SIDE) frames = (u32)SIDE;
    return frames;
}

static void le32(u8* p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

static void le16(u8* p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}

static void wav_header(u8* h, u32 frames) {
    u32 data = frames << 2;
    h[0] = 'R'; h[1] = 'I'; h[2] = 'F'; h[3] = 'F';
    le32(h + 4, 36u + data);
    h[8] = 'W'; h[9] = 'A'; h[10] = 'V'; h[11] = 'E';
    h[12] = 'f'; h[13] = 'm'; h[14] = 't'; h[15] = ' ';
    le32(h + 16, 16);
    le16(h + 20, 1);
    le16(h + 22, 2);
    le32(h + 24, 44100u);
    le32(h + 28, 176400u);
    le16(h + 32, 4);
    le16(h + 34, 16);
    h[36] = 'd'; h[37] = 'a'; h[38] = 't'; h[39] = 'a';
    le32(h + 40, data);
}

static void seek_audio(int fd, u32 frame) {
    u32 low = frame << 2;
    u32 high = frame >> 30;
    if (low > 0xffffffffu - (u32)WAV) high++;
    low += (u32)WAV;
    STOCK_FILE_SEEK(fd, low, high, 0);
}

static void seek_byte(int fd, u32 pos) {
    STOCK_FILE_SEEK(fd, pos, 0, 0);
}

static u32 heard(void) {
    u32 w = lp.play_w, r = lp.play_r;
    u32 ahead = w >= r ? w - r : 0;
    return lp.file_frame >= ahead ? lp.file_frame - ahead : 0;
}

static void close_play(void) {
    if (!lp.play_on) return;
    STOCK_FILE_CLOSE(lp.play_fd);
    lp.play_on = 0;
    lp.play_fd = -1;
}

static void give_frames(u32 from, u32 n, const short* src) {
    volatile short* r = (volatile short*)lp.ring;
    for (u32 i = 0; i < n; ++i) {
        u32 at = ((from + i) & RING_MASK) << 1;
        r[at] = src[i << 1];
        r[at + 1] = src[(i << 1) + 1];
    }
}

static void take_frames(u32 from, u32 n, short* dst) {
    volatile short* r = (volatile short*)lp.ring;
    for (u32 i = 0; i < n; ++i) {
        u32 at = ((from + i) & RING_MASK) << 1;
        dst[i << 1] = r[at];
        dst[(i << 1) + 1] = r[at + 1];
    }
}

static int open_play(u32 id, const char* leaf, u32 frame) {
    char path[PATH];
    (void)id;
    if (!track_path(leaf, path)) return 0;
    int fd = STOCK_FILE_OPEN(path, READ_MODE);
    if (fd < 0) return 0;
    seek_audio(fd, frame);
    lp.play_fd = fd;
    lp.play_on = 1;
    lp.file_frame = frame;
    lp.eof = 0;
    return 1;
}

static void fade_piece(u32 pos, u32 frames) {
    if (lp.play_index < 0 || lp.play_index >= (int)lp.song_n || !frames) return;
    u32 fade = song[lp.play_index].fade;
    u32 len = song[lp.play_index].frames;
    if (!fade || !len) return;
    if (fade > len) fade = len;
    for (u32 i = 0; i < frames; ++i) {
        u32 at = pos + i;
        u32 left = len > at ? len - at : 0;
        if (left >= fade) continue;
        int g = (int)divu(left << 10, fade);
        int l = piece[i << 1];
        int r = piece[(i << 1) + 1];
        int ln = l < 0;
        int rn = r < 0;
        if (ln) l = -l;
        if (rn) r = -r;
        l = (l * g) >> 10;
        r = (r * g) >> 10;
        if (ln) l = -l;
        if (rn) r = -r;
        piece[i << 1] = (short)l;
        piece[(i << 1) + 1] = (short)r;
    }
}

static void fill(void) {
    int spins = 0;
    while (spins < 48) {
        if (!lp.play_on || lp.eof || !lp.ring) return;
        u32 w = lp.play_w, r = lp.play_r;
        u32 have = w >= r ? w - r : 0;
        if (have >= (u32)RING) return;
        u32 space = (u32)RING - have;
        u32 need = lp.play_index >= 0 && lp.play_index < (int)lp.song_n ? song[lp.play_index].frames : 0;
        u32 left = need > lp.file_frame ? need - lp.file_frame : 0;
        if (!left) { lp.eof = 1; return; }
        if (space > left) space = left;
        if (space > (u32)BUDGET) space = (u32)BUDGET;
        int got = STOCK_FILE_READ(piece, 1, (int)(space << 2), lp.play_fd);
        if (got <= 0) { lp.eof = 1; return; }
        u32 frames = (u32)got >> 2;
        if (!frames) { lp.eof = 1; return; }
        fade_piece(lp.file_frame, frames);
        give_frames(w, frames, piece);
        publish(&lp.play_w, w + frames);
        lp.file_frame += frames;
        if (frames < space) lp.eof = 1;
        spins++;
    }
}

static void arm(u32 next) {
    lp.audio_mode = 0;
    lp.after = (int)next;
    lp.wait_tick = lp.audio_ticks;
    lp.wait_fresh = 1;
    lp.phase = PH_WAIT;
}

static int begin_play(int ix, u32 at) {
    if (ix < 0 || ix >= lp.song_n || at >= song[ix].frames || !lp.ring ||
        op1f_stage(&op1f_card_long_play, ASK_STAGE) != 1) return 0;
    char leaf[LEAF];
    leaf_of(&song[ix], leaf);
    if (!open_play(song[ix].id, leaf, at)) {
        op1f_log(3, LOG_FILE, 3, "could not open");
        return 0;
    }
    lp.play_index = lp.sel = ix;
    lp.holding = 0;
    lp.play_w = lp.play_r = lp.missed = 0;
    fill();
    lp.phase = PH_PLAY;
    lp.audio_mode = 1;
    lp.blank_groove = 0;
    return 1;
}

static u32 fresh_id(void) {
    u32 id = lp.next_id < 1 ? 1u : lp.next_id;
    for (int n = 0; n < 9999; ++n) {
        if (!known(id)) {
            char leaf[LEAF];
            id_wav(leaf, id);
            FileState state = file_state(leaf);
            if (state == MISSING) return id;
            if (state == READ_ERROR) return 0;
        }
        id = id >= 9999u ? 1u : id + 1u;
    }
    return 0;
}

static int begin_rec(void) {
    lp.phase = PH_OFF;
    if (!lp.ring || op1f_stage(&op1f_card_long_play, ASK_STAGE) != 1) {
        if (!lp.said_stage) { lp.said_stage = 1; op1f_log(3, LOG_FILE, 2, "no stage"); }
        return 0;
    }
    if (lp.song_n >= TRACKS) {
        op1f_log(3, LOG_FILE, 5, "full");
        return 0;
    }
    u32 used = side_used(lp.cur_side);
    if (used >= (u32)SIDE) {
        op1f_log(3, LOG_FILE, 5, "full");
        return 0;
    }
    u32 remain = disk_room();
    u32 left = (u32)SIDE - used;
    if (remain > left) remain = left;
    if (!remain) {
        op1f_log(3, LOG_FILE, 6, "disk full");
        return 0;
    }
    u32 id = fresh_id();
    if (!id) return 0;
    char leaf[LEAF];
    char path[PATH];
    id_wav(leaf, id);
    if (!track_path(leaf, path)) return 0;
    int fd = STOCK_FILE_MAKE(path, WRITE_MODE);
    if (fd < 0) {
        op1f_log(3, LOG_FILE, 3, "could not open");
        return 0;
    }
    u8 head[WAV];
    wav_header(head, 0);
    if (STOCK_FILE_WRITE(head, 1, WAV, fd) != WAV) {
        STOCK_FILE_SHUT(fd);
        drop_try(leaf);
        op1f_log(3, LOG_FILE, 3, "could not open");
        return 0;
    }
    lp.rec_fd = fd;
    lp.rec_on = 1;
    lp.rec_id = id;
    lp.rec_side = lp.cur_side;
    lp.rec_origin = used;
    lp.max_take = (u32)SIDE - lp.rec_origin;
    if (lp.max_take > remain) lp.max_take = remain;
    lp.wrote = 0;
    lp.dropped = 0;
    if (!lp.rec_live) lp.rec_w = lp.rec_r = 0;
    lp.rec_live = 0;
    lp.holding = 0;
    lp.phase = PH_REC;
    lp.audio_mode = 2;
    lp.rec_paused = 0;
    return 1;
}

static void pause_rec(void) {
    lp.audio_mode = 0;
    lp.rec_paused = 1;
}

static void resume_rec(void) {
    lp.rec_paused = 0;
    lp.phase = PH_REC;
    lp.audio_mode = 2;
}

static int name_used(const char* name) {
    Track t;
    char leaf[LEAF];
    int i = 0;
    for (; i < NAME + 1; ++i) t.name[i] = 0;
    t.id = 0;
    i = 0;
    while (name[i] && i < NAME) { t.name[i] = name[i]; ++i; }
    leaf_of(&t, leaf);
    return file_state(leaf) != MISSING || indexed(leaf);
}

static void title_track(char* dst, int ver) {
    char* p = dst;
    char* end = dst + NAME + 1;
    const char* w = "track ";
    int nr = side_count(lp.rec_side) + 1;
    while (*w && p + 1 < end) *p++ = *w++;
    *p = 0;
    p = put_u(p, end, (u32)nr);
    if (ver >= 0 && p) {
        p = put_c(p, end, ' ');
        p = put_c(p, end, (char)('a' + ver));
    }
    if (!p) dst[0] = 0;
}

static void choose_take_name(char* dst) {
    char trial[NAME + 1];
    int v;
    title_track(trial, -1);
    if (trial[0] && !name_used(trial)) {
        int i = 0;
        while (trial[i]) { dst[i] = trial[i]; ++i; }
        dst[i] = 0;
        return;
    }
    for (v = 0; v < 26; ++v) {
        title_track(trial, v);
        if (trial[0] && !name_used(trial)) {
            int i = 0;
            while (trial[i]) { dst[i] = trial[i]; ++i; }
            dst[i] = 0;
            return;
        }
    }
    dst[0] = 0;
}

static void finish_rec(void) {
    char leaf[LEAF];
    id_wav(leaf, lp.rec_id);
    if (lp.rec_on && lp.wrote) {
        u8 head[WAV];
        wav_header(head, lp.wrote);
        seek_byte(lp.rec_fd, 0);
        STOCK_FILE_WRITE(head, 1, WAV, lp.rec_fd);
    }
    if (lp.rec_on) {
        STOCK_FILE_SHUT(lp.rec_fd);
        lp.rec_on = 0;
        lp.rec_fd = -1;
    }
    // A take interrupted by MTP can finish on its open handle, but must
    // never delete or rename by path, or displace a restored track.
    int keep = !lp.rec_interrupted || (file_state(leaf) == PRESENT && !known(lp.rec_id) &&
               !indexed(leaf) && lp.wrote <= SIDE - side_used(lp.rec_side));
    if (!lp.wrote) {
        if (!lp.rec_interrupted) drop_try(leaf);
        op1f_log(3, LOG_FILE, 8, "empty take dropped");
    } else if (keep && lp.song_n < TRACKS) {
        Track t;
        t.id = (u16)lp.rec_id;
        t.side = (u8)lp.rec_side;
        t.frames = lp.wrote;
        t.fade = 0;
        if (lp.rec_interrupted) t.name[0] = 0;
        else choose_take_name(t.name);
        if (t.name[0]) {
            char old_leaf[LEAF], new_leaf[LEAF], old_path[PATH], new_path[PATH];
            id_wav(old_leaf, lp.rec_id);
            leaf_of(&t, new_leaf);
            if (!same(old_leaf, new_leaf) && (!track_path(old_leaf, old_path) || !track_path(new_leaf, new_path) || !STOCK_RENAME(old_path, new_path))) {
                int i;
                for (i = 0; i < NAME + 1; ++i) t.name[i] = 0;
            }
        }
        int ix = side_slot(lp.rec_side);
        insert_at(ix, &t);
        lp.next_id = t.id == 9999 ? 1 : t.id + 1;
        lp.sel = ix;
        lp.pick = nth_of(ix);
        lp.holding = 0;
        lp.dirty = 1;
        if (lp.dropped) op1f_log(3, LOG_FILE, 29, "dropped %u", lp.dropped);
    }
    lp.rec_w = lp.rec_r = lp.play_w = lp.play_r = 0;
    lp.rec_armed = 0;
    lp.rec_paused = 0;
    lp.rec_interrupted = 0;
    lp.phase = PH_OFF;
    lp.audio_mode = 0;
}

/* The screen can run slower than the sound. One frame has to empty the ring, or a take
   starts to skip once the ring has filled, about twenty seconds in. */
static int drain_rec(void) {
    int spins = 0;
    while (spins < 48) {
        u32 w = lp.rec_w, rd = lp.rec_r;
        u32 have = w >= rd ? w - rd : 0;
        u32 room = lp.max_take > lp.wrote ? lp.max_take - lp.wrote : 0;
        if (have > room) have = room;
        if (have > (u32)BUDGET) have = (u32)BUDGET;
        if (!have) return 1;
        take_frames(rd, have, piece);
        int got = STOCK_FILE_WRITE(piece, 1, have << 2, lp.rec_fd);
        if (got != (int)(have << 2)) {
            if (got > 0) lp.wrote += (u32)got >> 2;
            op1f_log(3, LOG_FILE, 10, "write stopped");
            return 0;
        }
        publish(&lp.rec_r, rd + have);
        lp.wrote += have;
        if (lp.wrote >= lp.max_take) return 1;
        spins++;
    }
    return 1;
}

static void flush(void) {
    u32 w, rd;
    if (!lp.rec_on) { lp.phase = PH_OFF; return; }
    if (!drain_rec()) { finish_rec(); return; }
    w = lp.rec_w;
    rd = lp.rec_r;
    if (w == rd || lp.wrote >= lp.max_take) finish_rec();
}

static int quiet(void) {
    if (lp.phase != PH_WAIT) return 0;
    if (lp.wait_fresh) { lp.wait_fresh = 0; return 0; }
    if (lp.audio_seen != 0) return 0;
    int live = op1f_stage(&op1f_card_long_play, ASK_STAGE) == 1;
    if (live && lp.audio_ticks == lp.wait_tick) return 0;
    return 1;
}

static void settle(void) {
    if (lp.after == NEXT_FLUSH) { lp.phase = PH_FLUSH; return; }
    if (lp.play_on) {
        lp.held_index = lp.play_index;
        lp.held_frame = heard();
        lp.holding = 1;
        lp.dirty = 1;
        close_play();
    }
    lp.rec_w = lp.rec_r = lp.play_w = lp.play_r = 0;
    lp.phase = PH_OFF;
}

static void delete_sel(void) {
    if (lp.sel < 0 || lp.sel >= (int)lp.song_n) return;
    char leaf[LEAF];
    leaf_of(&song[lp.sel], leaf);
    remove_at(lp.sel);
    drop_try(leaf);
    if (lp.holding) {
        if (lp.held_index == lp.sel) lp.holding = 0;
        else if (lp.held_index > lp.sel) lp.held_index--;
    }
    lp.dirty = 1;
    clamp_sel();
}

static int letter_ix(char c) {
    int i;
    for (i = 0; i < LETTER_N; ++i)
        if (LETTERS[i] == c) return i;
    return 0;
}

static void begin_name(void) {
    const char* n;
    int i;
    if (lp.sel < 0 || lp.sel >= (int)lp.song_n) return;
    n = song[lp.sel].name;
    for (i = 0; i < NAME; ++i) edit_text[i] = ' ';
    edit_text[NAME] = 0;
    for (i = 0; n[i] && i < NAME; ++i) edit_text[i] = LETTERS[letter_ix(n[i])];
    lp.edit_at = 0;
    lp.edit_on = 0;
    lp.edit_turned = 0;
    add_note[0] = 0;
    lp.ui = UI_NAME;
}

static void commit_name(void) {
    if (lp.sel < 0 || lp.sel >= (int)lp.song_n) { lp.ui = UI_MAIN; return; }
    char tmp[NAME + 1];
    int i = 0, j = 0;
    while (i < NAME && edit_text[i] == ' ') ++i;
    while (i < NAME && edit_text[i] && j < NAME) tmp[j++] = edit_text[i++];
    while (j > 0 && tmp[j - 1] == ' ') --j;
    tmp[j] = 0;
    Track next;
    copy_track(&next, &song[lp.sel]);
    for (i = 0; i <= j; ++i) next.name[i] = tmp[i];
    char old_leaf[LEAF], new_leaf[LEAF];
    leaf_of(&song[lp.sel], old_leaf);
    leaf_of(&next, new_leaf);
    if (same(old_leaf, new_leaf)) { lp.ui = UI_MAIN; return; }
    FileState state = file_state(new_leaf);
    if (state != MISSING || indexed(new_leaf)) {
        say_add(state == READ_ERROR ? "read error" : "name already used");
        return;
    }
    char old_path[PATH], new_path[PATH];
    if (!track_path(old_leaf, old_path) || !track_path(new_leaf, new_path) || !STOCK_RENAME(old_path, new_path)) {
        say_add("name not saved");
        return;
    }
    copy_track(&song[lp.sel], &next);
    lp.title_track_id = -1;
    lp.dirty = 1;
    lp.ui = UI_MAIN;
}

static void insert_at(int ix, const Track* t) {
    for (int i = (int)lp.song_n; i > ix; --i) copy_track(&song[i], &song[i - 1]);
    copy_track(&song[ix], t);
    lp.song_n++;
}

static u32 captured(void);

static const short SIN_Q[65] = {
    0, 25, 50, 75, 100, 125, 150, 175, 200, 224, 249, 273, 297, 321, 345, 369,
    392, 415, 438, 460, 483, 505, 526, 548, 569, 590, 610, 630, 650, 669, 688, 706,
    724, 742, 759, 775, 792, 807, 822, 837, 851, 865, 878, 891, 903, 915, 926, 936,
    946, 955, 964, 972, 980, 987, 993, 999, 1004, 1009, 1013, 1016, 1019, 1021, 1023, 1024, 1024
};

static int sdiv(int n, int d) {
    int neg = 0;
    if (d < 0) { n = -n; d = -d; }
    if (n < 0) { n = -n; neg = 1; }
    int q = (int)divu((u32)n, (u32)d);
    return neg ? -q : q;
}

static void say_add(const char* s) {
    int i = 0;
    while (s[i] && i < 23) { add_note[i] = s[i]; ++i; }
    add_note[i] = 0;
    lp.add_note_at = op1f_ms();
    op1f_log(3, LOG_FILE, 41, "%s", add_note);
}

// Ochre while shift: walk the cut along this side. One array swap per step.
static void move_on_side(int steps) {
    int n = side_count(lp.cur_side);
    if (n < 2 || !steps) return;
    while (steps) {
        int dir = steps > 0 ? 1 : -1;
        int to = lp.pick + dir;
        if (to < 0 || to >= n) break;
        int a = side_nth(lp.cur_side, lp.pick);
        int b = side_nth(lp.cur_side, to);
        Track tmp;
        if (a < 0 || b < 0) break;
        copy_track(&tmp, &song[a]);
        copy_track(&song[a], &song[b]);
        copy_track(&song[b], &tmp);
        lp.pick = to;
        steps -= dir;
    }
    lp.sel = side_nth(lp.cur_side, lp.pick);
    lp.dirty = 1;
}

// Shift+T3: flip the cut onto the other side at the end, when it fits.
static void toss_side(void) {
    int n = side_count(lp.cur_side);
    int ix, other, dest;
    Track t;
    if (!n || lp.pick < 0 || lp.pick >= n) return;
    ix = side_nth(lp.cur_side, lp.pick);
    if (ix < 0) return;
    other = lp.cur_side ^ 1;
    {
        u32 used = side_used(other);
        if (used >= (u32)SIDE || song[ix].frames > (u32)SIDE - used) {
            say_add("no room");
            return;
        }
    }
    copy_track(&t, &song[ix]);
    t.side = (u8)other;
    remove_at(ix);
    if (lp.holding) {
        if (lp.held_index == ix) lp.holding = 0;
        else if (lp.held_index > ix) lp.held_index--;
    }
    dest = side_slot(other);
    insert_at(dest, &t);
    lp.cur_side = other;
    lp.sel = dest;
    lp.pick = nth_of(dest);
    if (lp.pick < 0) lp.pick = 0;
    lp.dirty = 1;
}

static void add_stop(int keep) {
    char leaf[LEAF];
    int i = 0;
    if (lp.add_part >= 0) {
        PART_SHUT(lp.add_part);
        lp.add_part = -1;
    }
    if (lp.add_fd >= 0) {
        STOCK_FILE_SHUT(lp.add_fd);
        lp.add_fd = -1;
    }
    while (add_leaf[i] && i < LEAF - 1) { leaf[i] = add_leaf[i]; ++i; }
    leaf[i] = 0;
    add_leaf[0] = 0;
    lp.add_run = 0;
    lp.add_kind = 0;
    lp.add_scan = 0;
    if (!keep && leaf[0]) drop_try(leaf);
}

static int json_u(const char* text, const char* key, u32* out) {
    const char* p = text;
    while (*p) {
        if (*p == '"') {
            int i = 0;
            const char* s = p + 1;
            while (key[i] && s[i] == key[i]) i++;
            if (!key[i] && s[i] == '"') {
                u32 v = 0;
                s += i + 1;
                while (*s && (*s < '0' || *s > '9')) {
                    if (*s == '-') return 0;
                    ++s;
                }
                if (*s < '0' || *s > '9') return 0;
                while (*s >= '0' && *s <= '9') {
                    if (v > 400000000u) { *out = 400000000u; return 1; }
                    v = mul10(v) + (u32)(*s - '0');
                    ++s;
                }
                *out = v;
                return 1;
            }
        }
        ++p;
    }
    return 0;
}

static int json_channels(const char* text, int* out, int cap) {
    const char* p = text;
    const char* key = "channels";
    while (*p) {
        if (*p == '"') {
            int i = 0;
            const char* s = p + 1;
            while (key[i] && s[i] == key[i]) i++;
            if (!key[i] && s[i] == '"') {
                int n = 0;
                s += i + 1;
                while (*s && *s != '[' && *s != '}') ++s;
                if (*s != '[') return 0;
                ++s;
                while (*s && *s != ']' && n < cap) {
                    if (*s >= '0' && *s <= '9') {
                        int v = 0;
                        while (*s >= '0' && *s <= '9') {
                            v = (int)mul10((u32)v) + (*s - '0');
                            ++s;
                        }
                        out[n++] = v;
                    } else ++s;
                }
                return n;
            }
        }
        ++p;
    }
    return -1;
}

static int load_user(const char* path) {
    int fd = STOCK_FILE_OPEN(path, READ_MODE);
    int n;
    if (fd < 0) return 0;
    n = STOCK_FILE_READ(add_text, 1, 1023, fd);
    STOCK_FILE_CLOSE(fd);
    if (n < 0) n = 0;
    if (n > 1023) n = 1023;
    add_text[n] = 0;
    return n > 0;
}

static int open_part(const char* name) {
    if (!name || !name[0]) return -1;
    return PART_OPEN(name);
}

/* The partition names are built here. Stored in a row, as the firmware keeps them, the publication check refuses the pack. */
static void album_name(char* out, int b) {
    const char* src = "album/side_a.raw";
    int i = 0;
    while (src[i] && i < 23) { out[i] = src[i]; ++i; }
    out[i] = 0;
    if (b) out[11] = 'b';
}

static void clip_name(char* out, int ch) {
    const char* src = "clipboard/track_1.raw";
    int i = 0;
    if (ch < 0) ch = 0;
    if (ch > 3) ch = 3;
    while (src[i] && i < 23) { out[i] = src[i]; ++i; }
    out[i] = 0;
    out[16] = (char)('1' + ch);
}

static int fits_add(u32 frames) {
    u32 used, disk;
    if (!frames) { say_add("nothing there"); return 0; }
    if (lp.song_n >= TRACKS) { say_add("no room"); return 0; }
    used = side_used(lp.cur_side);
    if (used >= (u32)SIDE || frames > (u32)SIDE - used) { say_add("no room"); return 0; }
    disk = disk_room();
    if (frames > disk) { say_add("no room"); return 0; }
    return 1;
}

static int prepare_file(void) {
    char path[PATH];
    u8 head[WAV];
    u32 id = fresh_id();
    if (!id) return 0;
    id_wav(add_leaf, id);
    if (!track_path(add_leaf, path)) { add_leaf[0] = 0; return 0; }
    lp.add_fd = STOCK_FILE_MAKE(path, WRITE_MODE);
    if (lp.add_fd < 0) { add_leaf[0] = 0; return 0; }
    wav_header(head, 0);
    if (STOCK_FILE_WRITE(head, 1, WAV, lp.add_fd) != WAV) {
        add_stop(0);
        return 0;
    }
    lp.add_id = id;
    lp.add_done = 0;
    lp.add_run = 1;
    return 1;
}

static void begin_add(int kind) {
    u32 frames = 0;
    char part[24];
    int named = 0;
    int i, n;
    if (lp.add_run) return;
    lp.add_ch_n = 0;
    lp.add_wide = 0;
    if (kind == ADD_CLIP) {
        if (!load_user("user/clipboard.json")) { say_add("nothing there"); return; }
        if (!json_u(add_text, "framecount", &frames)) frames = 0;
        n = json_channels(add_text, add_ch, 4);
        if (n < 0) { add_ch[0] = 0; n = frames ? 1 : 0; }
        if (!frames || n <= 0) { say_add("nothing there"); return; }
        for (i = 0; i < n; ++i)
            if (add_ch[i] < 0 || add_ch[i] > 3) { say_add("nothing there"); return; }
        lp.add_ch_n = n;
        lp.add_wide = 1;
        if (n == 1) { clip_name(part, add_ch[0]); named = 1; }
    } else {
        if (!load_user("user/album.json")) { say_add("nothing there"); return; }
        if (!json_u(add_text, kind == ADD_A ? "frame_count_a" : "frame_count_b", &frames)) frames = 0;
        if (!frames) { say_add("nothing there"); return; }
        lp.add_ch_n = 1;
        album_name(part, kind == ADD_B);
        named = 1;
    }
    if (kind == ADD_CLIP && !fits_add(frames)) return;
    if (named) {
        lp.add_part = open_part(part);
        if (lp.add_part < 0) {
            op1f_log(3, LOG_FILE, 42, "part missed");
            say_add("nothing there");
            return;
        }
    }
    lp.add_frames = frames;
    lp.add_kind = kind;
    lp.add_from = kind == ADD_CLIP ? 0 : 0xffffffffu;
    lp.add_last = 0;
    lp.add_scan = kind != ADD_CLIP;
    lp.add_done = 0;
    lp.add_run = 1;
}

static short hi_sample(const unsigned char* p) {
    int v = (int)p[2] | ((int)p[3] << 8);
    if (v & 0x8000) v -= 0x10000;
    return (short)v;
}

static void pack_high(int frames) {
    short* dst = piece + 2048;
    int i;
    for (i = 0; i < frames; ++i) {
        unsigned char* p = (unsigned char*)piece + (i << 3);
        dst[i * 2] = hi_sample(p);
        dst[(i * 2) + 1] = hi_sample(p + 4);
    }
    for (i = 0; i < frames * 2; ++i) piece[i] = dst[i];
}

static int pull_part(int handle, u32 frame, int frames, int wide) {
    unsigned bps = wide ? 8u : 4u;
    unsigned bytes = (unsigned)frames * bps;
    unsigned rounded = (bytes + 511u) & ~511u;
    unsigned off = frame * bps;
    int rc;
    if (rounded < bytes) rounded = bytes;
    if (rounded > 8192u) return 0;
    rc = PART_READ(handle, off, rounded, piece);
    if (rc < 0) return 0;
    if (wide) pack_high(frames);
    return 1;
}

static void add_finish(void) {
    u8 head[WAV];
    Track t;
    int ix, i;
    wav_header(head, lp.add_done);
    seek_byte(lp.add_fd, 0);
    STOCK_FILE_WRITE(head, 1, WAV, lp.add_fd);
    if (lp.add_part >= 0) { PART_SHUT(lp.add_part); lp.add_part = -1; }
    STOCK_FILE_SHUT(lp.add_fd);
    lp.add_fd = -1;
    t.id = (u16)lp.add_id;
    t.side = (u8)lp.cur_side;
    t.frames = lp.add_done;
    t.fade = 0;
    for (i = 0; i < NAME + 1; ++i) t.name[i] = 0;
    lp.rec_side = lp.cur_side;
    choose_take_name(t.name);
    if (t.name[0]) {
        char old_leaf[LEAF], new_leaf[LEAF], old_path[PATH], new_path[PATH];
        for (i = 0; i < LEAF; ++i) old_leaf[i] = add_leaf[i];
        leaf_of(&t, new_leaf);
        if (!same(old_leaf, new_leaf) && (!track_path(old_leaf, old_path) || !track_path(new_leaf, new_path) || !STOCK_RENAME(old_path, new_path))) {
            for (i = 0; i < NAME + 1; ++i) t.name[i] = 0;
        }
    }
    ix = side_slot(lp.cur_side);
    insert_at(ix, &t);
    lp.next_id = t.id == 9999 ? 1 : t.id + 1;
    lp.sel = ix;
    lp.pick = nth_of(ix);
    if (lp.pick < 0) lp.pick = 0;

    lp.dirty = 1;
    add_leaf[0] = 0;
    lp.add_run = 0;
    lp.add_kind = 0;
    lp.add_scan = 0;
    lp.ui = UI_MAIN;
}

static int add_one(void) {
    u32 left = lp.add_frames - lp.add_done;
    int n = left > 512u ? 512 : (int)left;
    int i, c;
    if (n <= 0) return 1;
    if (lp.add_ch_n <= 1) {
        if (lp.add_part < 0 || !pull_part(lp.add_part, lp.add_from + lp.add_done, n, lp.add_wide)) return 0;
    } else {
        for (i = 0; i < n * 2; ++i) add_acc[i] = 0;
        for (c = 0; c < lp.add_ch_n; ++c) {
            char part[24];
            int h;
            clip_name(part, add_ch[c]);
            h = open_part(part);
            if (h < 0 || !pull_part(h, lp.add_done, n, 1)) {
                if (h >= 0) PART_SHUT(h);
                return 0;
            }
            PART_SHUT(h);
            for (i = 0; i < n * 2; ++i) add_acc[i] += (int)piece[i];
        }
        for (i = 0; i < n * 2; ++i) {
            int v = sdiv(add_acc[i], lp.add_ch_n);
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            piece[i] = (short)v;
        }
    }
    if (STOCK_FILE_WRITE(piece, 1, (unsigned)(n << 2), lp.add_fd) != (n << 2)) return 0;
    lp.add_done += (u32)n;
    return 1;
}

static void add_step(void) {
    int spins = 0;
    if (!lp.add_run) return;
    if (lp.add_scan) {
        while (spins < 32 && lp.add_done < lp.add_frames) {
            u32 left = lp.add_frames - lp.add_done;
            int n = left > 512u ? 512 : (int)left;
            int i;
            if (lp.add_part < 0 || !pull_part(lp.add_part, lp.add_done, n, 0)) {
                say_add("nothing there");
                add_stop(0);
                return;
            }
            for (i = 0; i < n; ++i) {
                int l = piece[i << 1], r = piece[(i << 1) + 1];
                u32 at;
                if (l < 0) l = -l;
                if (r < 0) r = -r;
                if (l <= 64 && r <= 64) continue;
                at = lp.add_done + (u32)i;
                if (lp.add_from == 0xffffffffu) lp.add_from = at;
                lp.add_last = at;
            }
            lp.add_done += (u32)n;
            ++spins;
        }
        if (lp.add_done < lp.add_frames) return;
        if (lp.add_from == 0xffffffffu) {
            say_add("nothing there");
            add_stop(0);
            return;
        }
        {
            u32 start = lp.add_from > 4410u ? lp.add_from - 4410u : 0;
            u32 end = lp.add_last + 1u + 4410u;
            if (end > lp.add_frames) end = lp.add_frames;
            lp.add_from = start;
            lp.add_frames = end - start;
        }
        lp.add_done = 0;
        lp.add_scan = 0;
        if (!fits_add(lp.add_frames)) {
            add_stop(0);
            return;
        }
    }
    if (lp.add_fd < 0 && !prepare_file()) {
        say_add("no room");
        add_stop(0);
        return;
    }
    while (spins < 8 && lp.add_done < lp.add_frames) {
        if (!add_one()) {
            say_add("no room");
            add_stop(0);
            return;
        }
        ++spins;
    }
    if (lp.add_run && lp.add_done >= lp.add_frames) add_finish();
}

static int sin_quarter(int i) {
    if (i < 0) i = 0;
    if (i >= 1024) return 1024;
    int idx = i >> 4;
    int frac = i & 15;
    int lo = SIN_Q[idx];
    int hi = SIN_Q[idx + 1];
    return lo + (((hi - lo) * frac + 8) >> 4);
}

static void sincos(int ang, int* s, int* c) {
    ang &= 4095;
    int q = ang >> 10;
    int i = ang & 1023;
    if (q == 0) { *s = sin_quarter(i); *c = sin_quarter(1024 - i); }
    else if (q == 1) { *s = sin_quarter(1024 - i); *c = -sin_quarter(i); }
    else if (q == 2) { *s = -sin_quarter(i); *c = -sin_quarter(1024 - i); }
    else { *s = -sin_quarter(1024 - i); *c = sin_quarter(i); }
}

#include "turntable.h"

// Take one snapshot of each input. Events received while a panel is open
// must not be replayed as deck commands when the panel closes.
static int edge(u32 count, u32& seen) {
    int changed = count != seen;
    seen = count;
    return changed;
}

static void apply_deck(void) {
    static int seen_turn, seen_press, seen_arrow, seen_yel, seen_red;
    static u32 last1, last2, last3, last4, last_name, last_delete;
    static u32 seen_red_short, seen_stop_btn, seen_yel_press, seen_blue_press;
    int turn = lp.g_turn, press = lp.g_press, arrow = lp.g_arrow, yel = lp.g_yel, red = lp.g_red;
    int dturn = turn - seen_turn;
    int dpress = press - seen_press;
    int darrow = arrow - seen_arrow;
    int dyel = yel - seen_yel;
    int dred = red - seen_red;
    seen_turn = turn; seen_press = press; seen_arrow = arrow;
    seen_yel = yel; seen_red = red;
    int t1 = edge(lp.g_t1, last1), t2 = edge(lp.g_t2, last2);
    int t3 = edge(lp.g_t3, last3), t4 = edge(lp.g_t4, last4);
    int rename = edge(lp.g_name, last_name), del = edge(lp.g_delete, last_delete);
    int rec_edge = edge(lp.red_short, seen_red_short);
    int yel_edge = edge(lp.g_yel_press, seen_yel_press);
    int stop = edge(lp.g_stop_btn, seen_stop_btn) | edge(lp.g_blue_press, seen_blue_press);
    if (lp.album != READY || (lp.help_held && !stop)) return;
    if (lp.notice) {
        // Consume the whole frame, including the T1 that would normally flip.
        if (t1 && lp.was_shown && !lp.help_held) {
            add_note[0] = 0;
            lp.notice = 0;
        }
        return;
    }
    if (lp.ui == UI_NAME) {
        int click = dpress || yel_edge;
        int spin = dturn + dyel;
        if (t1 || t2 || stop || click || spin) add_note[0] = 0;
        if (t2 || stop) { lp.ui = UI_MAIN; lp.edit_on = 0; }
        else if (t1) commit_name();
        else if (click) {
            if (!lp.edit_on) lp.edit_on = 1;
            else if (lp.edit_turned && lp.edit_at + 1 < NAME) ++lp.edit_at;
            else lp.edit_on = 0;
            lp.edit_turned = 0;
        } else if (spin && lp.edit_on) {
            int l = letter_ix(edit_text[lp.edit_at]) + spin;
            lp.edit_turned = 1;
            while (l < 0) l += LETTER_N;
            while (l >= LETTER_N) l -= LETTER_N;
            edit_text[lp.edit_at] = LETTERS[l];
        } else if (spin) {
            int at = lp.edit_at + spin;
            if (at < 0) at = 0;
            if (at >= NAME) at = NAME - 1;
            lp.edit_at = at;
        }
        return;
    }
    if (lp.ui == UI_ASK) {
        if (t4 || t1 || stop) {
            if (t4 && lp.ask == ASK_DELETE && !stop && !t1) delete_sel();
            lp.ui = UI_MAIN;
            lp.ask = ASK_NONE;
            if (lp.pick >= side_count(lp.cur_side)) lp.pick = side_count(lp.cur_side) - 1;
            if (lp.pick < 0) lp.pick = 0;
        }
        return;
    }
    if (lp.ui == UI_LEVEL) {
        if (dred) rec_mode_turn(dred);
        if (rec_edge || t1 || stop) lp.ui = UI_MAIN;
        if (stop) stop_pressed();
        return;
    }
    if (lp.ui == UI_ADD) {
        if (lp.add_run) {
            if (t1 || stop) {
                add_stop(0);
                lp.add_album = 0;
                lp.ui = UI_MAIN;
                add_note[0] = 0;
            }
        } else if (stop) { lp.add_album = 0; lp.ui = UI_MAIN; add_note[0] = 0; }
        else if (lp.add_album) {
            if (t4) lp.add_album = 0;
            else if (t1) begin_add(ADD_A);
            else if (t2) begin_add(ADD_B);
        } else if (t4) { lp.ui = UI_MAIN; add_note[0] = 0; }
        else if (t1) begin_add(ADD_CLIP);
        else if (t2) lp.add_album = 1;
        return;
    }
    int key = t1 ? 1 : t2 ? 2 : t3 ? 3 : t4 ? 4 : 0;
    controls(key, rename, del, stop, yel_edge, dpress, rec_edge, dyel, dturn, dred, darrow);
}

static u32 captured(void) {
    if (lp.phase != PH_REC && lp.phase != PH_FLUSH && lp.phase != PH_WAIT) return 0;
    u32 w = lp.rec_w, r = lp.rec_r;
    u32 ring_frames = w >= r ? w - r : 0;
    u32 n = lp.wrote + ring_frames;
    return n > lp.max_take ? lp.max_take : n;
}

static int text_len(const char* s) {
    int n = 0;
    while (s[n]) ++n;
    return n;
}

static void marquee(char* dst, char* end, const char* src, int vis, int scroll_on) {
    int n = text_len(src);
    int off = 0;
    if (scroll_on && n > vis) {
        int span = n - vis;
        int period = span + span + 8;
        int t = (int)modu(divu(op1f_ms(), 220u), (u32)period);
        if (t < span) off = t;
        else if (t < span + 4) off = span;
        else if (t < span + 4 + span) off = span - (t - span - 4);
        else off = 0;
    }
    int i = 0;
    while (i < vis && src[off + i] && dst && dst + 1 < end) {
        *dst++ = src[off + i];
        ++i;
    }
    if (dst && dst < end) *dst = 0;
}

static void meter_tick(void) {
    int raw = lp.hear_raw;
    u32 now;
    int drop;
    if (raw < 0) raw = 0;
    if (raw > 32767) raw = 32767;
    if (raw > lp.meter_hold) lp.meter_hold = raw;
    now = op1f_ms();
    if (now - lp.meter_ms < 40u) return;
    lp.meter_ms = now;
    drop = lp.meter_hold >> 2;
    if (drop < 400) drop = 400;
    if (lp.meter_hold > drop) lp.meter_hold -= drop;
    else lp.meter_hold = 0;
    if (raw > lp.meter_hold) lp.meter_hold = raw;
}

#include "display.h"

static void step_rec(void) {
    if (!drain_rec()) { arm(NEXT_FLUSH); return; }
    if (lp.wrote >= lp.max_take) arm(NEXT_FLUSH);
}

static void park_for_usb(void) {
    lp.album = USB;
    lp.rec_listen = lp.rec_meter = 0;
    lp.audio_mode = lp.blank_groove = 0;
    lp.rec_armed = lp.rec_trig = lp.rec_live = 0;
    if (lp.phase == PH_PLAY) arm(NEXT_OFF);
    if (lp.phase == PH_REC) arm(NEXT_FLUSH);
    lp.rec_interrupted = lp.rec_on;
    if (lp.add_run) add_stop(1); // Close only: the computer owns the names.
    lp.ui = UI_MAIN;
    lp.ask = lp.add_album = lp.side_pending = 0;
    lp.pose = REST;
    lp.destination = HOME;
    lp.cue_at = -1;
    deck.speed = deck.arm = deck.height = deck.lever = deck.hand = 0;
}

static void refresh_album(void) {
    // A second USB visit without changes must not dismiss a pending notice.
    if (!lp.notice) add_note[0] = 0;
    lp.album = read_album();
    if (lp.album != READY) {
        lp.notice = 0;
        add_note[0] = 0;
        lp.song_n = lp.holding = 0;
        if (lp.rec_on) {
            STOCK_FILE_SHUT(lp.rec_fd);
            lp.rec_fd = -1;
            lp.rec_on = lp.rec_paused = lp.rec_interrupted = 0;
            lp.phase = PH_OFF;
        }
    }
    if (!lp.song_n) lp.cur_side = 0;
    lp.pick = lp.window = 0;
    lp.sel = side_nth(lp.cur_side, 0);
    lp.title_track_id = -1;
}

extern "C" void long_play_open(void) OP1F_NAMED("long_play_open");
extern "C" void long_play_open(void) {
    lp.opening = 1;
    if (lp.document) op1f_page_open(&op1f_card_long_play, lp.document);
}

extern "C" void long_play_frame(const Op1fFrame* now) OP1F_NAMED("long_play_frame");
extern "C" void long_play_frame(const Op1fFrame* now) {
    wake();
    if (now->bytes < 40) return;
    if (!lp.said_version) {
        lp.said_version = 1;
        op1f_log(3, LOG_FILE, 1, "version 144");
    }
    if (!lp.ring) lp.ring = op1f_memory(&op1f_card_long_play, ASK_RING);
    if (!lp.asked) {
        lp.asked = 1;
        lp.document = op1f_picture(&op1f_card_long_play, "long-play.svg");
        if (lp.document) {
            bind_face();
            if (lp.opening) long_play_open();
        } else op1f_log(3, LOG_FILE, 15, "no picture");
    }
    const int shown = now->page == &op1f_card_long_play;
    if (lp.com_down && !lp.com_fired && op1f_ms() - lp.com_at >= (u32)HOLD_MS) {
        lp.com_fired = 1;
        if (shown) {
            op1f_page_close(&op1f_card_long_play);
            lp.com_quick = 0;
        } else lp.com_wait = 1;
    }
    if (lp.com_wait && (shown || (!lp.com_down && op1f_ms() - lp.com_at > 2000u))) lp.com_wait = 0;
    if (lp.com_wait && now->screen == (u32)OUTPUT && lp.document) {
        lp.com_wait = 0;
        // Keep COM's page attached to the album, not whichever instrument
        // was active when the shortcut was pressed. Settings opens normally.
        lp.opening = 1;
        if (!op1f_page_show(&op1f_card_long_play, lp.document, OP1F_PAGE_STAYS)) long_play_open();
        lp.com_quick = 1;
    }
    if (now->disk && lp.album != USB) park_for_usb();
    if (lp.phase == PH_WAIT && quiet()) settle();
    if (now->disk || (lp.album == USB && lp.phase == PH_WAIT)) {
        apply_deck(); // consume key edges without acting on them
        lp.was_shown = 0;
        return;
    }
    if (lp.album == STARTUP || lp.album == USB || (lp.album == RETRY && shown && !lp.was_shown))
        refresh_album();
    if (lp.was_shown && !shown && !lp.rec_on) {
        if (lp.pose == PLAYING) lift_needle();
        else if (lp.pose == GAP || lp.destination == SONG) stop_pressed();
    }
    lp.was_shown = shown;
    if (lp.notice) lp.blue_down = lp.red_down = 0;
    if (lp.blue_down && !lp.blue_fired && op1f_ms() - lp.blue_at >= (u32)HOLD_MS) {
        lp.blue_fired = 1;
        if (shown && lp.album == READY && lp.ui == UI_MAIN && !lp.rec_on) flip_side();
    }
    if (lp.red_down && !lp.red_fired && op1f_ms() - lp.red_at >= (u32)HOLD_MS) {
        lp.red_fired = 1;
        if (shown && lp.album == READY) {
            if (lp.ui == UI_LEVEL) lp.ui = UI_MAIN;
            else open_level();
        }
    }
    if (lp.ui == UI_LEVEL && !shown) lp.ui = UI_MAIN;
    if (lp.add_run && !shown) add_stop(0);
    if (lp.ui == UI_ADD && !shown) { lp.add_album = 0; lp.ui = UI_MAIN; }
    apply_deck();
    if (lp.add_run && shown) add_step();
    {
        int tuning = lp.ui == UI_LEVEL;
        lp.trig_peak = TRIG_PEAK[lp.rec_level < 0 ? 0 : (lp.rec_level > 7 ? 7 : lp.rec_level)];
        lp.rec_meter = tuning || (lp.rec_armed && lp.rec_auto && !lp.rec_on && lp.phase == PH_OFF);
        lp.rec_listen = !tuning && lp.rec_armed && lp.rec_auto && !lp.rec_on && lp.phase == PH_OFF && lp.pose == CUE && lp.cue_at >= 0;
        if (lp.rec_meter) meter_tick();
    }
    if (lp.ui != UI_LEVEL && lp.rec_trig && !lp.rec_on && lp.phase != PH_REC && lp.phase != PH_FLUSH) {
        lp.rec_trig = 0;
        if (lp.rec_armed && lp.pose == CUE && begin_rec()) start_drop(RECORD);
        else {
            lp.audio_mode = 0;
            lp.rec_live = 0;
            if (lp.rec_armed && lp.pose == CUE) { say_add("no room"); stop_pressed(); }
        }
    }
    if (lp.phase == PH_REC) step_rec();
    else if (lp.phase == PH_PLAY) { fill(); follow(); }
    else if (lp.phase == PH_FLUSH) flush();
    if (lp.dirty && lp.album == READY && lp.phase != PH_REC) {
        if (save_index()) lp.dirty = 0;
    }
    if (lp.document) {
        deck_anim();
        // The base draws the SVG before our callback. Prepare it on request,
        // but the canvas still belongs to the previous page until shown.
        if (shown || lp.opening) dress(shown ? now->canvas : 0);
        lp.opening = 0;
    }
}

extern "C" int long_play_input(const Op1fInput* e) OP1F_NAMED("long_play_input");
extern "C" int long_play_input(const Op1fInput* e) {
    wake();
    if (e->bytes < 40) return 0;
    if (e->what == (u32)OP1F_UP) {
        if (e->key == (u32)KEY_COM) {
            lp.com_down = 0;
            return e->mine ? 1 : 0;
        }
        if (e->key == (u32)KEY_PRESS_RED) {
            if (lp.red_down && !lp.red_fired) ++lp.red_short;
            lp.red_down = 0;
            return e->mine ? 1 : 0;
        }
        if (e->key == (u32)KEY_PRESS_BLUE) {
            lp.blue_down = 0;
            return e->mine ? 1 : 0;
        }
        if (e->key == (u32)KEY_SHIFT) { lp.shift_held = 0; return 0; }
        if (e->key == (u32)KEY_HELP) { lp.help_held = 0; return e->mine ? 1 : 0; }
        return 0;
    }
    if ((e->what == (u32)OP1F_DOWN || e->what == (u32)OP1F_DOWN_SHIFT) && e->key == (u32)KEY_COM) {
        if (e->shift || e->what == (u32)OP1F_DOWN_SHIFT || lp.shift_held) return 0;
        lp.com_at = op1f_ms();
        if (lp.com_quick && !e->mine) {
            // Let stock COM select the album. If the base dropped the waiting
            // page (e.g. on an instrument change), restore it there.
            lp.com_wait = 1;
            return 0;
        }
        lp.com_fired = 0;
        lp.com_down = 1;
        return e->mine ? 1 : OP1F_SEEN;
    }
    if (!e->mine) return 0;
    if (e->what == (u32)OP1F_DOWN || e->what == (u32)OP1F_DOWN_SHIFT) {
        u32 key = e->key;
        int elsewhere = key == 1u || key == 21u || key == 43u || (key >= 2u && key <= 5u) || (key >= 16u && key <= 20u) || (key >= 45u && key <= 47u);
        if (elsewhere) {
            if (!lp.com_quick || key < 2u || key > 5u) op1f_page_close(&op1f_card_long_play);
            return 0;
        }
    }
    if (e->what == (u32)OP1F_TURN) {
        int step = e->turn < 0 ? -((-(e->turn)) >> 10) : e->turn >> 10;
        if (e->key == (u32)KNOB_BLUE) return 0;
        if (e->key == (u32)KNOB_WHITE) lp.g_turn += step;
        else if (e->key == (u32)KNOB_YELLOW) lp.g_yel += step;
        else if (e->key == (u32)KNOB_RED) lp.g_red += step;
        else return 0;
        return 1;
    }
    if (e->what != (u32)OP1F_DOWN && e->what != (u32)OP1F_DOWN_SHIFT) return 0;
    if (e->key == (u32)KEY_SHIFT) { lp.shift_held = 1; return OP1F_SEEN; }
    if (e->key == (u32)KEY_HELP) { lp.help_held = 1; return 1; }
    int shifted = e->shift || e->what == (u32)OP1F_DOWN_SHIFT || lp.shift_held;
    int overlay = lp.ui != UI_MAIN;
    if (e->key == (u32)KEY_T1) {
        if (shifted && !overlay) ++lp.g_name;
        else ++lp.g_t1;
        return 1;
    }
    if (e->key == (u32)KEY_T2) { ++lp.g_t2; return 1; }
    if (e->key == (u32)KEY_T3) { ++lp.g_t3; return 1; }
    if (e->key == (u32)KEY_T4) {
        if (shifted && !overlay) ++lp.g_delete;
        else ++lp.g_t4;
        return 1;
    }
    if (e->key == (u32)KEY_DROP) return 1;
    if (e->key == (u32)KEY_LIFT) return 1;
    if (e->key == (u32)KEY_LEFT || e->key == (u32)KEY_RIGHT) {
        lp.g_arrow += e->key == (u32)KEY_RIGHT ? 1 : -1;
        return 1;
    }
    if (e->key == (u32)KEY_REC_BTN) { ++lp.red_short; return 1; }
    if (e->key == (u32)KEY_PLAY_BTN) { ++lp.g_yel_press; return 1; }
    if (e->key == (u32)KEY_STOP_BTN) { ++lp.g_stop_btn; return 1; }
    if (e->key == (u32)KEY_PRESS_WHITE) { ++lp.g_press; return 1; }
    if (e->key == (u32)KEY_CLICK_WHITE) return 1;
    if (e->key == (u32)KEY_PRESS_BLUE) {
        ++lp.g_blue_press;
        lp.blue_down = 1;
        lp.blue_fired = 0;
        lp.blue_at = op1f_ms();
        return 1;
    }
    if (e->key == (u32)KEY_PRESS_YELLOW) { ++lp.g_yel_press; return 1; }
    if (e->key == (u32)KEY_CLICK_YELLOW) return 1;
    if (e->key == (u32)KEY_PRESS_RED) {
        lp.red_down = 1;
        lp.red_fired = 0;
        lp.red_at = op1f_ms();
        return 1;
    }
    if (e->key >= 54u && e->key <= 57u) return 1;
    if (e->key >= 61u && e->key <= 64u) return 1;
    return 0;
}

#pragma GCC pop_options
extern "C" void long_play_process(const Op1fBlock* now) OP1F_NAMED("long_play_process");
extern "C" void long_play_process(const Op1fBlock* now) {
    wake();
    u32 mode = lp.audio_mode;
    lp.audio_seen = mode;
    lp.audio_ticks++;
    if (!now || now->bytes < 36 || !lp.ring) return;
    u32 n = now->frames;
    if (n > 64u) n = 64u;
    // Do not let the live mix leak through between adjacent album cuts.
    if (!mode && lp.blank_groove) {
        for (u32 i = 0; i < n; ++i) now->left[i] = now->right[i] = 0;
        return;
    }
    volatile short* r = (volatile short*)lp.ring;
    if (mode != 2 && (lp.rec_listen || lp.rec_meter)) {
        int peak = 0;
        u32 i;
        for (i = 0; i < n; ++i) {
            int left = (int)(now->left[i] >> 16);
            int right = (int)(now->right[i] >> 16);
            if (left < 0) left = -left;
            if (right < 0) right = -right;
            if (left > peak) peak = left;
            if (right > peak) peak = right;
        }
        lp.hear_raw = peak;
        if (lp.rec_listen && peak >= lp.trig_peak) {
            lp.rec_live = 1;
            lp.rec_trig = 1;
            lp.audio_mode = 2;
            mode = 2;
        }
    }
    if (mode == 2) {
        u32 w = lp.rec_w, rd = lp.rec_r;
        u32 have = w >= rd ? w - rd : 0;
        u32 room = have < (u32)RING ? (u32)RING - have : 0;
        u32 use = n < room ? n : room;
        for (u32 i = 0; i < use; ++i) {
            u32 at = ((w + i) & RING_MASK) << 1;
            r[at] = (short)((u32)now->left[i] >> 16);
            r[at + 1] = (short)((u32)now->right[i] >> 16);
        }
        if (use < n) lp.dropped += n - use;
        publish(&lp.rec_w, w + use);
        return;
    }
    if (mode == 1) {
        u32 w = lp.play_w, rd = lp.play_r;
        u32 have = w >= rd ? w - rd : 0;
        u32 use = n < have ? n : have;
        for (u32 i = 0; i < n; ++i) {
            int left = 0, right = 0;
            if (i < use) {
                u32 at = ((rd + i) & RING_MASK) << 1;
                left = (int)((u32)(unsigned short)r[at] << 16);
                right = (int)((u32)(unsigned short)r[at + 1] << 16);
            }
            now->left[i] = left;
            now->right[i] = right;
        }
        if (use < n) lp.missed += n - use;
        publish(&lp.play_r, rd + use);
    }
}
