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
// T2, while stopped, takes a lifted cut or an album side onto the end of the open side.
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
enum { TRACKS = 48, NAME = 32, ROWS = 6, NAME_VIS = 12, FOLDER = 0, ASK_RING = 0, ASK_STAGE = 1 };
enum { WAV = 44, SIDE = 25 * 60 * 44100, RING = 1 << 16, RING_MASK = RING - 1, BUDGET = 2048 };
enum { KEY_PRESS_BLUE = 61, KEY_PRESS_YELLOW = 62, KEY_CLICK_YELLOW = 55, KEY_PRESS_WHITE = 63, KEY_CLICK_WHITE = 56, KEY_PRESS_RED = 64 };
enum Pose { REST, SPIN, LIFT, MOVE, HOVER, DROP, CUE, PLAYING, GAP, RUNOUT, DWELL, RETURN, CRADLE, PARK, CUT };
enum Destination { HOME, HAND, SONG, RECORD };
enum { CX = 97, CY = 105, R_OUT = 90, R_IN = 36, PX = 207, PY = 37, ARM_LEN = 150 };
enum { LEAD_MS = 3000, RETURN_MS = 2400, DWELL_MS = 1000, LIFT_MS = 600, DROP_MS = 1200, GAP_MS = 1000 };
enum { PH_OFF = 0, PH_WAIT = 1, PH_REC = 2, PH_FLUSH = 3, PH_PLAY = 4 };
enum { NEXT_OFF, NEXT_FLUSH };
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
static u8 song_n;
static int cur_side, side_pending;
static int cue_at = -1;
static int rec_side;
static u32 rec_origin;
static Pose pose;
static Destination destination;
static int gap_next, elapsed_time;
static u16 next_id = 1;
static int sel = -1;
static int holding, held_index;
static u32 held_frame;

static int phase, after, wait_fresh;
static int play_index;
static u32 was_shown;
static u32 wait_tick;
static int rec_on, play_on, rec_fd = -1, play_fd = -1;
static u32 rec_id, max_take, wrote, file_frame, eof;

static volatile u32 audio_mode, audio_seen, audio_ticks, blank_groove;
static volatile u32 rec_w, rec_r, play_w, play_r;
static volatile u32 missed, dropped;
static volatile void* ring;
static volatile int g_turn, g_press, g_arrow, g_yel, g_red;
static volatile u32 g_yel_press;
static volatile u32 g_t1, g_t2, g_t3, g_t4, g_name, g_delete;
static volatile u32 g_stop_btn, g_blue_press;
static volatile u32 blue_down, blue_fired, blue_at;
static volatile u32 red_down, red_fired, red_at, red_short;
static int rec_armed;
static int rec_paused;
static int rec_auto, rec_level, meter_hold;
static u32 meter_ms;
static volatile int rec_listen, rec_trig, rec_live, hear_raw, trig_peak, rec_meter;
static const int METER_FS = 1024;
static const int TRIG_PEAK[8] = { 20, 40, 70, 120, 200, 340, 560, 900 };
static int pick;
static int add_kind, add_run, add_wide, add_ch_n;
static int add_part = -1;
static int add_fd = -1;
static u32 add_frames, add_done, add_id, add_note_at;
static int add_ch[4];
static char add_leaf[LEAF];
static char add_note[24];
static char add_text[1024];
static int add_acc[512 * 2];
static volatile u32 shift_held, help_held;
static volatile u32 com_down, com_fired, com_at, com_wait, com_tap;
static int com_quick, page_shown;

static void* document;
static u32 asked, open_later, loaded, dirty, drop_wait, said_version, said_stage;
static int window;
static int ui, ask;
static char edit_text[NAME + 1];
static int edit_at, edit_on, edit_turned;
static char drop_name[LEAF];
static char index_text[INDEX_ROOM];
static char listed[LIST_ROOM];
static short piece[BUDGET * 2] __attribute__((aligned(32)));

static void publish(volatile u32* word, u32 value) {
    unsigned was = op1f_mask();
    *word = value;
    op1f_unmask(was);
}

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
static u32 mul100(u32 n) { return (n << 6) + (n << 5) + (n << 2); }
static u32 mul1000(u32 n) { return (n << 10) - (n << 4) - (n << 3); }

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
    for (int i = 0; i < (int)song_n; ++i)
        if (song[i].side == (u8)side) n += song[i].frames;
    return n;
}

static int side_count(int side) {
    int n = 0;
    for (int i = 0; i < (int)song_n; ++i)
        if (song[i].side == (u8)side && song[i].frames) ++n;
    return n;
}

static int side_nth(int side, int n) {
    for (int i = 0; i < (int)song_n; ++i) {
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
    for (int i = 0; i < (int)song_n; ++i) {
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
    if (ix < 0 || ix >= (int)song_n) return -1;
    for (i = 0; i < ix; ++i)
        if (song[i].side == song[ix].side && song[i].frames) n++;
    return n;
}

static int side_slot(int side) {
    if (side == 0) {
        for (int i = 0; i < (int)song_n; ++i)
            if (song[i].side) return i;
    }
    return (int)song_n;
}

static int row_count(void) { return (int)song_n; }

static void clamp_sel(void) {
    int n = row_count();
    if (n <= 0) { sel = -1; return; }
    if (sel >= n) sel = n - 1;
    if (sel < -1) sel = -1;
    if (sel < 0) sel = 0;
}

static int known(u32 id) {
    for (int i = 0; i < (int)song_n; ++i)
        if (song[i].id == id) return 1;
    return 0;
}

static void id_wav(char* name, u32 id) {
    u32 d0 = divu(id, 1000u);
    u32 r0 = id - mul1000(d0);
    u32 d1 = divu(r0, 100u);
    u32 r1 = r0 - mul100(d1);
    u32 d2 = divu(r1, 10u);
    u32 d3 = r1 - mul10(d2);
    name[0] = 't';
    name[1] = (char)('0' + d0);
    name[2] = (char)('0' + d1);
    name[3] = (char)('0' + d2);
    name[4] = (char)('0' + d3);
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

static int leaf_taken(const char* leaf, int except) {
    char other[LEAF];
    for (int i = 0; i < (int)song_n; ++i) {
        if (i == except) continue;
        leaf_of(&song[i], other);
        if (same(leaf, other)) return 1;
    }
    return 0;
}

static int track_path(const char* leaf, char* out) {
    return op1f_path(&op1f_card_long_play, FOLDER, leaf, out, PATH) > 0;
}

static void remove_at(int ix) {
    for (int i = ix; i + 1 < (int)song_n; ++i) copy_track(&song[i], &song[i + 1]);
    if (song_n) song_n--;
}

static void remember_drop(const char* name) {
    int i = 0;
    while (name[i] && i < LEAF - 1) { drop_name[i] = name[i]; ++i; }
    drop_name[i] = 0;
    drop_wait = 1;
}

static void drop_try(const char* name) {
    int answer = op1f_remove(&op1f_card_long_play, FOLDER, name);
    if (answer == OP1F_NOT_NOW) remember_drop(name);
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
    if (!take_u(&p, end, &frames)) return 0;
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
    if (p < end && *p == ' ') ++p;
    int i = 0;
    while (p < end && *p != '\r' && i < NAME) {
        char c = *p++;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != ' ' && c != '-' && (c < 'a' || c > 'z') && (c < '0' || c > '9')) return 0;
        t->name[i++] = c;
    }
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

static int load_index(void) {
    int n = op1f_read(&op1f_card_long_play, FOLDER, INDEX, index_text, INDEX_ROOM - 1);
    song_n = 0;
    holding = 0;
    next_id = 1;
    if (n == OP1F_NO_FILE) return 1;
    if (n < 0) return 0;
    index_text[n] = 0;
    const char *p = index_text, *a, *b;
    p = next_line(p, &a, &b);
    if (!p || b != a + 1 || (*a != '2' && *a != '3' && *a != '4')) return 1;
    int with_fade = *a == '3' || *a == '4';
    int with_side = *a == '4';
    p = next_line(p, &a, &b);
    if (!p || b - a < 5 || a[0] != 'n') return 0;
    const char* q = a + 5;
    u32 nxt;
    if (!take_u(&q, b, &nxt) || nxt > 9999u) return 0;
    p = next_line(p, &a, &b);
    if (!p || a[0] != 'n' || a[1] != ' ') return 0;
    q = a + 2;
    u32 count;
    if (!take_u(&q, b, &count) || count > (u32)TRACKS) return 0;
    for (u32 i = 0; i < count; ++i) {
        p = next_line(p, &a, &b);
        if (!p || !parse_track(a, b, &song[i], with_fade, with_side)) return 0;
        song_n++;
    }
    next_id = nxt < 1u ? 1u : (u16)nxt;
    if (p && *p) {
        const char* rest = next_line(p, &a, &b);
        if (rest && b - a > 3 && a[0] == 'a' && a[1] == 't') {
            q = a + 3;
            u32 hx, hf;
            if (take_u(&q, b, &hx) && q < b && *q == ' ' && (++q, take_u(&q, b, &hf)) && hx < song_n) {
                holding = 1;
                held_index = (int)hx;
                held_frame = hf;
                sel = held_index;
            }
        }
    }
    return 1;
}

static int save_index(void) {
    char* p = index_text;
    char* end = index_text + INDEX_ROOM;
    p = put_s(p, end, "4\nnext ");
    p = put_u(p, end, next_id);
    p = put_s(p, end, "\nn ");
    p = put_u(p, end, song_n);
    p = put_c(p, end, '\n');
    for (int i = 0; i < (int)song_n && p; ++i) {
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
    if (p && holding) {
        p = put_s(p, end, "at ");
        p = put_u(p, end, (u32)held_index);
        p = put_c(p, end, ' ');
        p = put_u(p, end, held_frame);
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
    return name[n - 4] == '.' && name[n - 3] == 'w' && name[n - 2] == 'a' && name[n - 1] == 'v';
}

static void sweep(void) {
    int got = op1f_list(&op1f_card_long_play, FOLDER, listed, LIST_ROOM);
    if (got < 0) return;
    char* p = listed;
    for (int i = 0; i < got; ++i) {
        if (is_wav(p) && !leaf_taken(p, -1)) drop_try(p);
        while (*p) ++p;
        ++p;
    }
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
    u32 w = play_w, r = play_r;
    u32 ahead = w >= r ? w - r : 0;
    return file_frame >= ahead ? file_frame - ahead : 0;
}

static void close_play(void) {
    if (!play_on) return;
    STOCK_FILE_CLOSE(play_fd);
    play_on = 0;
    play_fd = -1;
}

static void give_frames(u32 from, u32 n, const short* src) {
    volatile short* r = (volatile short*)ring;
    for (u32 i = 0; i < n; ++i) {
        u32 at = ((from + i) & RING_MASK) << 1;
        r[at] = src[i << 1];
        r[at + 1] = src[(i << 1) + 1];
    }
}

static void take_frames(u32 from, u32 n, short* dst) {
    volatile short* r = (volatile short*)ring;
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
    play_fd = fd;
    play_on = 1;
    file_frame = frame;
    eof = 0;
    return 1;
}

static void fade_piece(u32 pos, u32 frames) {
    if (play_index < 0 || play_index >= (int)song_n || !frames) return;
    u32 fade = song[play_index].fade;
    u32 len = song[play_index].frames;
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
        if (!play_on || eof || !ring) return;
        u32 w = play_w, r = play_r;
        u32 have = w >= r ? w - r : 0;
        if (have >= (u32)RING) return;
        u32 space = (u32)RING - have;
        u32 need = play_index >= 0 && play_index < (int)song_n ? song[play_index].frames : 0;
        u32 left = need > file_frame ? need - file_frame : 0;
        if (!left) { eof = 1; return; }
        if (space > left) space = left;
        if (space > (u32)BUDGET) space = (u32)BUDGET;
        int got = STOCK_FILE_READ(piece, 1, (int)(space << 2), play_fd);
        if (got <= 0) { eof = 1; return; }
        u32 frames = (u32)got >> 2;
        if (!frames) { eof = 1; return; }
        fade_piece(file_frame, frames);
        give_frames(w, frames, piece);
        publish(&play_w, w + frames);
        file_frame += frames;
        if (frames < space) eof = 1;
        spins++;
    }
}

static void arm(u32 next) {
    audio_mode = 0;
    after = (int)next;
    wait_tick = audio_ticks;
    wait_fresh = 1;
    phase = PH_WAIT;
}

static int begin_play(int ix, u32 at) {
    if (ix < 0 || ix >= song_n || at >= song[ix].frames || !ring ||
        op1f_stage(&op1f_card_long_play, ASK_STAGE) != 1) return 0;
    char leaf[LEAF];
    leaf_of(&song[ix], leaf);
    if (!open_play(song[ix].id, leaf, at)) {
        op1f_log(3, LOG_FILE, 3, "long play: could not open");
        return 0;
    }
    play_index = sel = ix;
    holding = 0;
    play_w = play_r = missed = 0;
    fill();
    phase = PH_PLAY;
    audio_mode = 1;
    blank_groove = 0;
    op1f_log(3, LOG_FILE, 4, "long play: play %u at %u", (u32)ix, at);
    return 1;
}

static u32 fresh_id(void) {
    u32 id = next_id < 1 ? 1u : next_id;
    for (int n = 0; n < 9999; ++n) {
        if (!known(id)) return id;
        id = id >= 9999u ? 1u : id + 1u;
    }
    return 0;
}

static int begin_rec(void) {
    phase = PH_OFF;
    if (!ring || op1f_stage(&op1f_card_long_play, ASK_STAGE) != 1) {
        if (!said_stage) { said_stage = 1; op1f_log(3, LOG_FILE, 2, "long play: no stage"); }
        return 0;
    }
    if (song_n >= TRACKS) {
        op1f_log(3, LOG_FILE, 5, "long play: full");
        return 0;
    }
    u32 used = side_used(cur_side);
    if (used >= (u32)SIDE) {
        op1f_log(3, LOG_FILE, 5, "long play: full");
        return 0;
    }
    u32 remain = disk_room();
    u32 left = (u32)SIDE - used;
    if (remain > left) remain = left;
    if (!remain) {
        op1f_log(3, LOG_FILE, 6, "long play: disk full");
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
        op1f_log(3, LOG_FILE, 3, "long play: could not open");
        return 0;
    }
    u8 head[WAV];
    wav_header(head, 0);
    if (STOCK_FILE_WRITE(head, 1, WAV, fd) != WAV) {
        STOCK_FILE_SHUT(fd);
        drop_try(leaf);
        op1f_log(3, LOG_FILE, 3, "long play: could not open");
        return 0;
    }
    rec_fd = fd;
    rec_on = 1;
    rec_id = id;
    rec_side = cur_side;
    rec_origin = used;
    max_take = (u32)SIDE - rec_origin;
    if (max_take > remain) max_take = remain;
    wrote = 0;
    dropped = 0;
    if (!rec_live) rec_w = rec_r = 0;
    rec_live = 0;
    holding = 0;
    phase = PH_REC;
    audio_mode = 2;
    rec_paused = 0;
    op1f_log(3, LOG_FILE, 7, "long play: record, %u frames free", remain);
    return 1;
}

static void pause_rec(void) {
    audio_mode = 0;
    rec_paused = 1;
    op1f_log(3, LOG_FILE, 19, "long play: paused");
}

static void resume_rec(void) {
    rec_paused = 0;
    phase = PH_REC;
    audio_mode = 2;
    op1f_log(3, LOG_FILE, 20, "long play: resume");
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
    return leaf_taken(leaf, -1);
}

static void title_track(char* dst, int ver) {
    char* p = dst;
    char* end = dst + NAME + 1;
    const char* w = "track ";
    int nr = side_count(rec_side) + 1;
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
    id_wav(leaf, rec_id);
    if (rec_on && wrote) {
        u8 head[WAV];
        wav_header(head, wrote);
        seek_byte(rec_fd, 0);
        STOCK_FILE_WRITE(head, 1, WAV, rec_fd);
    }
    if (rec_on) {
        STOCK_FILE_SHUT(rec_fd);
        rec_on = 0;
        rec_fd = -1;
    }
    if (!wrote) {
        drop_try(leaf);
        op1f_log(3, LOG_FILE, 8, "long play: empty take dropped");
    } else if (song_n < TRACKS) {
        Track t;
        t.id = (u16)rec_id;
        t.side = (u8)rec_side;
        t.frames = wrote;
        t.fade = 0;
        choose_take_name(t.name);
        if (t.name[0]) {
            char old_leaf[LEAF], new_leaf[LEAF], old_path[PATH], new_path[PATH];
            id_wav(old_leaf, rec_id);
            leaf_of(&t, new_leaf);
            if (!same(old_leaf, new_leaf) && (!track_path(old_leaf, old_path) || !track_path(new_leaf, new_path) || !STOCK_RENAME(old_path, new_path))) {
                int i;
                for (i = 0; i < NAME + 1; ++i) t.name[i] = 0;
            }
        }
        int ix = side_slot(rec_side);
        insert_at(ix, &t);
        if (next_id < 9999) next_id++;
        sel = ix;
        pick = nth_of(ix);
        holding = 0;
        dirty = 1;
        op1f_log(3, LOG_FILE, 9, "long play: kept %u, %u frames", rec_id, wrote);
        if (dropped) op1f_log(3, LOG_FILE, 29, "long play: dropped %u", dropped);
    }
    rec_w = rec_r = play_w = play_r = 0;
    rec_armed = 0;
    rec_paused = 0;
    phase = PH_OFF;
    audio_mode = 0;
}

/* The screen can run slower than the sound. One frame has to empty the ring, or a take
   starts to skip once the ring has filled, about twenty seconds in. */
static int drain_rec(void) {
    int spins = 0;
    while (spins < 48) {
        u32 w = rec_w, rd = rec_r;
        u32 have = w >= rd ? w - rd : 0;
        u32 room = max_take > wrote ? max_take - wrote : 0;
        if (have > room) have = room;
        if (have > (u32)BUDGET) have = (u32)BUDGET;
        if (!have) return 1;
        take_frames(rd, have, piece);
        int got = STOCK_FILE_WRITE(piece, 1, have << 2, rec_fd);
        if (got != (int)(have << 2)) {
            if (got > 0) wrote += (u32)got >> 2;
            op1f_log(3, LOG_FILE, 10, "long play: write stopped");
            return 0;
        }
        publish(&rec_r, rd + have);
        wrote += have;
        if (wrote >= max_take) return 1;
        spins++;
    }
    return 1;
}

static void flush(const Op1fFrame* now) {
    u32 w, rd;
    if (now->disk || !rec_on) {
        if (!now->disk && !rec_on) phase = PH_OFF;
        return;
    }
    if (!drain_rec()) { finish_rec(); return; }
    w = rec_w;
    rd = rec_r;
    if (w == rd || wrote >= max_take) finish_rec();
}

static int quiet(void) {
    if (phase != PH_WAIT) return 0;
    if (wait_fresh) { wait_fresh = 0; return 0; }
    if (audio_seen != 0) return 0;
    int live = op1f_stage(&op1f_card_long_play, ASK_STAGE) == 1;
    if (live && audio_ticks == wait_tick) return 0;
    return 1;
}

static void settle(void) {
    if (after == NEXT_FLUSH) { phase = PH_FLUSH; return; }
    if (play_on) {
        held_index = play_index;
        held_frame = heard();
        holding = 1;
        dirty = 1;
        op1f_log(3, LOG_FILE, 11, "long play: paused %u", held_frame);
        close_play();
    }
    rec_w = rec_r = play_w = play_r = 0;
    phase = PH_OFF;
}

static void delete_sel(void) {
    if (sel < 0 || sel >= (int)song_n) return;
    char leaf[LEAF];
    leaf_of(&song[sel], leaf);
    u32 id = song[sel].id;
    remove_at(sel);
    drop_try(leaf);
    if (holding) {
        if (held_index == sel) holding = 0;
        else if (held_index > sel) held_index--;
    }
    dirty = 1;
    clamp_sel();
    op1f_log(3, LOG_FILE, 14, "long play: deleted %u", id);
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
    if (sel < 0 || sel >= (int)song_n) return;
    n = song[sel].name;
    for (i = 0; i < NAME; ++i) edit_text[i] = ' ';
    edit_text[NAME] = 0;
    for (i = 0; n[i] && i < NAME; ++i) edit_text[i] = LETTERS[letter_ix(n[i])];
    edit_at = 0;
    edit_on = 0;
    edit_turned = 0;
    ui = UI_NAME;
}

static int commit_name(void) {
    if (sel < 0 || sel >= (int)song_n) { ui = UI_MAIN; return 0; }
    char tmp[NAME + 1];
    int i = 0, j = 0;
    while (i < NAME && edit_text[i] == ' ') ++i;
    while (i < NAME && edit_text[i] && j < NAME) tmp[j++] = edit_text[i++];
    while (j > 0 && tmp[j - 1] == ' ') --j;
    tmp[j] = 0;
    Track next;
    copy_track(&next, &song[sel]);
    for (i = 0; i <= j; ++i) next.name[i] = tmp[i];
    char old_leaf[LEAF], new_leaf[LEAF];
    leaf_of(&song[sel], old_leaf);
    leaf_of(&next, new_leaf);
    if (same(old_leaf, new_leaf)) { ui = UI_MAIN; return 1; }
    if (leaf_taken(new_leaf, sel)) {
        op1f_log(3, LOG_FILE, 5, "long play: name used");
        return 0;
    }
    char old_path[PATH], new_path[PATH];
    if (!track_path(old_leaf, old_path) || !track_path(new_leaf, new_path) || !STOCK_RENAME(old_path, new_path)) {
        op1f_log(3, LOG_FILE, 3, "long play: name stayed");
        return 0;
    }
    copy_track(&song[sel], &next);
    dirty = 1;
    ui = UI_MAIN;
    return 1;
}

static void insert_at(int ix, const Track* t) {
    for (int i = (int)song_n; i > ix; --i) copy_track(&song[i], &song[i - 1]);
    copy_track(&song[ix], t);
    song_n++;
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
    add_note_at = op1f_ms();
    op1f_log(3, LOG_FILE, 41, "long play: %s", add_note);
}

static void add_stop(int keep) {
    char leaf[LEAF];
    int i = 0;
    if (add_part >= 0) {
        PART_SHUT(add_part);
        add_part = -1;
    }
    if (add_fd >= 0) {
        STOCK_FILE_SHUT(add_fd);
        add_fd = -1;
    }
    while (add_leaf[i] && i < LEAF - 1) { leaf[i] = add_leaf[i]; ++i; }
    leaf[i] = 0;
    add_leaf[0] = 0;
    add_run = 0;
    add_kind = 0;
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
    if (song_n >= TRACKS) { say_add("no room"); return 0; }
    used = side_used(cur_side);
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
    add_fd = STOCK_FILE_MAKE(path, WRITE_MODE);
    if (add_fd < 0) { add_leaf[0] = 0; return 0; }
    wav_header(head, 0);
    if (STOCK_FILE_WRITE(head, 1, WAV, add_fd) != WAV) {
        add_stop(0);
        return 0;
    }
    add_id = id;
    add_done = 0;
    add_run = 1;
    return 1;
}

static void begin_add(int kind) {
    u32 frames = 0;
    char part[24];
    int named = 0;
    int i, n;
    if (add_run) return;
    add_ch_n = 0;
    add_wide = 0;
    if (kind == ADD_CLIP) {
        if (!load_user("user/clipboard.json")) { say_add("nothing there"); return; }
        if (!json_u(add_text, "framecount", &frames)) frames = 0;
        n = json_channels(add_text, add_ch, 4);
        if (n < 0) { add_ch[0] = 0; n = frames ? 1 : 0; }
        if (!frames || n <= 0) { say_add("nothing there"); return; }
        for (i = 0; i < n; ++i)
            if (add_ch[i] < 0 || add_ch[i] > 3) { say_add("nothing there"); return; }
        add_ch_n = n;
        add_wide = 1;
        if (n == 1) { clip_name(part, add_ch[0]); named = 1; }
    } else {
        if (!load_user("user/album.json")) { say_add("nothing there"); return; }
        if (!json_u(add_text, kind == ADD_A ? "frame_count_a" : "frame_count_b", &frames)) frames = 0;
        if (!frames) { say_add("nothing there"); return; }
        add_ch_n = 1;
        album_name(part, kind == ADD_B);
        named = 1;
    }
    if (!fits_add(frames)) return;
    if (named) {
        add_part = open_part(part);
        if (add_part < 0) {
            op1f_log(3, LOG_FILE, 42, "long play: part missed");
            say_add("nothing there");
            return;
        }
    }
    add_frames = frames;
    add_kind = kind;
    if (!prepare_file()) {
        if (add_part >= 0) { PART_SHUT(add_part); add_part = -1; }
        add_kind = 0;
        say_add("no room");
    }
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
    wav_header(head, add_done);
    seek_byte(add_fd, 0);
    STOCK_FILE_WRITE(head, 1, WAV, add_fd);
    if (add_part >= 0) { PART_SHUT(add_part); add_part = -1; }
    STOCK_FILE_SHUT(add_fd);
    add_fd = -1;
    t.id = (u16)add_id;
    t.side = (u8)cur_side;
    t.frames = add_done;
    t.fade = 0;
    for (i = 0; i < NAME + 1; ++i) t.name[i] = 0;
    rec_side = cur_side;
    choose_take_name(t.name);
    if (t.name[0]) {
        char old_leaf[LEAF], new_leaf[LEAF], old_path[PATH], new_path[PATH];
        for (i = 0; i < LEAF; ++i) old_leaf[i] = add_leaf[i];
        leaf_of(&t, new_leaf);
        if (!same(old_leaf, new_leaf) && (!track_path(old_leaf, old_path) || !track_path(new_leaf, new_path) || !STOCK_RENAME(old_path, new_path))) {
            for (i = 0; i < NAME + 1; ++i) t.name[i] = 0;
        }
    }
    ix = side_slot(cur_side);
    insert_at(ix, &t);
    if (next_id < 9999) next_id++;
    sel = ix;
    pick = nth_of(ix);
    if (pick < 0) pick = 0;

    dirty = 1;
    add_leaf[0] = 0;
    add_run = 0;
    add_kind = 0;
    ui = UI_MAIN;
    op1f_log(3, LOG_FILE, 43, "long play: added %u", add_done);
}

static int add_one(void) {
    u32 left = add_frames - add_done;
    int n = left > 512u ? 512 : (int)left;
    int i, c;
    if (n <= 0) return 1;
    if (add_ch_n <= 1) {
        if (add_part < 0 || !pull_part(add_part, add_done, n, add_wide)) return 0;
    } else {
        for (i = 0; i < n * 2; ++i) add_acc[i] = 0;
        for (c = 0; c < add_ch_n; ++c) {
            char part[24];
            int h;
            clip_name(part, add_ch[c]);
            h = open_part(part);
            if (h < 0 || !pull_part(h, add_done, n, 1)) {
                if (h >= 0) PART_SHUT(h);
                return 0;
            }
            PART_SHUT(h);
            for (i = 0; i < n * 2; ++i) add_acc[i] += (int)piece[i];
        }
        for (i = 0; i < n * 2; ++i) {
            int v = sdiv(add_acc[i], add_ch_n);
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            piece[i] = (short)v;
        }
    }
    if (STOCK_FILE_WRITE(piece, 1, (unsigned)(n << 2), add_fd) != (n << 2)) return 0;
    add_done += (u32)n;
    return 1;
}

static void add_step(void) {
    int spins = 0;
    if (!add_run) return;
    while (spins < 8 && add_done < add_frames) {
        if (!add_one()) {
            say_add("no room");
            add_stop(0);
            return;
        }
        ++spins;
    }
    if (add_run && add_done >= add_frames) add_finish();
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

static void apply_deck(const Op1fFrame* now) {
    static int seen_turn, seen_press, seen_arrow, seen_yel, seen_red;
    static u32 last1, last2, last3, last4, last_name, last_delete;
    static u32 seen_red_short, seen_stop_btn, seen_yel_press, seen_blue_press;
    int turn = g_turn, press = g_press, arrow = g_arrow, yel = g_yel, red = g_red;
    int dturn = turn - seen_turn;
    int dpress = press - seen_press;
    int darrow = arrow - seen_arrow;
    int dyel = yel - seen_yel;
    int dred = red - seen_red;
    seen_turn = turn; seen_press = press; seen_arrow = arrow;
    seen_yel = yel; seen_red = red;
    int t1 = edge(g_t1, last1), t2 = edge(g_t2, last2);
    int t3 = edge(g_t3, last3), t4 = edge(g_t4, last4);
    int rename = edge(g_name, last_name), del = edge(g_delete, last_delete);
    int rec_edge = edge(red_short, seen_red_short);
    int yel_edge = edge(g_yel_press, seen_yel_press);
    int stop = edge(g_stop_btn, seen_stop_btn) | edge(g_blue_press, seen_blue_press);
    if (now->disk || (help_held && !stop)) return;
    if (ui == UI_NAME) {
        int click = dpress || yel_edge;
        int spin = dturn + dyel;
        if (t2 || stop) { ui = UI_MAIN; edit_on = 0; }
        else if (t1) { if (!commit_name()) say_add("name not saved"); }
        else if (click) {
            if (!edit_on) edit_on = 1;
            else if (edit_turned && edit_at + 1 < NAME) ++edit_at;
            else edit_on = 0;
            edit_turned = 0;
        } else if (spin && edit_on) {
            int l = letter_ix(edit_text[edit_at]) + spin;
            edit_turned = 1;
            while (l < 0) l += LETTER_N;
            while (l >= LETTER_N) l -= LETTER_N;
            edit_text[edit_at] = LETTERS[l];
        } else if (spin) {
            int at = edit_at + spin;
            if (at < 0) at = 0;
            if (at >= NAME) at = NAME - 1;
            edit_at = at;
        }
        return;
    }
    if (ui == UI_ASK) {
        if (t4 || t1 || stop) {
            if (t4 && ask == ASK_DELETE && !stop && !t1) delete_sel();
            ui = UI_MAIN;
            ask = ASK_NONE;
            if (pick >= side_count(cur_side)) pick = side_count(cur_side) - 1;
            if (pick < 0) pick = 0;
        }
        return;
    }
    if (ui == UI_LEVEL) {
        if (dred) rec_mode_turn(dred);
        if (rec_edge || t4 || t1 || stop) ui = UI_MAIN;
        if (stop) stop_pressed();
        return;
    }
    if (ui == UI_ADD) {
        if (!add_run) {
            if (t4 || stop) ui = UI_MAIN;
            else if (t1) begin_add(ADD_CLIP);
            else if (t2) begin_add(ADD_A);
            else if (t3) begin_add(ADD_B);
        }
        return;
    }
    int key = t1 ? 1 : t2 ? 2 : t3 ? 3 : t4 ? 4 : 0;
    controls(key, rename, del, stop, yel_edge, dpress, rec_edge, dyel, dturn, dred, darrow);
}

static u32 captured(void) {
    if (phase != PH_REC && phase != PH_FLUSH && phase != PH_WAIT) return 0;
    u32 w = rec_w, r = rec_r;
    u32 ring_frames = w >= r ? w - r : 0;
    u32 n = wrote + ring_frames;
    return n > max_take ? max_take : n;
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
    int raw = hear_raw;
    u32 now;
    int drop;
    if (raw < 0) raw = 0;
    if (raw > 32767) raw = 32767;
    if (raw > meter_hold) meter_hold = raw;
    now = op1f_ms();
    if (now - meter_ms < 40u) return;
    meter_ms = now;
    drop = meter_hold >> 2;
    if (drop < 400) drop = 400;
    if (meter_hold > drop) meter_hold -= drop;
    else meter_hold = 0;
    if (raw > meter_hold) meter_hold = raw;
}

#include "display.h"

static void step_rec(const Op1fFrame* now) {
    if (now->disk) { arm(NEXT_FLUSH); return; }
    if (!drain_rec()) { arm(NEXT_FLUSH); return; }
    if (wrote >= max_take) arm(NEXT_FLUSH);
}

extern "C" void long_play_frame(const Op1fFrame* now) OP1F_NAMED("long_play_frame");
extern "C" void long_play_frame(const Op1fFrame* now) {
    if (now->bytes < 40) return;
    if (!said_version) {
        said_version = 1;
        op1f_log(3, LOG_FILE, 1, "long play: version 137");
    }
    if (!ring) ring = op1f_memory(&op1f_card_long_play, ASK_RING);
    if (!asked) {
        asked = 1;
        document = op1f_picture(&op1f_card_long_play, "long-play.svg");
        if (document) bind_face();
        else op1f_log(3, LOG_FILE, 15, "long play: no picture");
    }
    if (open_later && document) {
        op1f_page_open(&op1f_card_long_play, document);
        open_later = 0;
    }
    int shown = now->page == &op1f_card_long_play;
    if (com_down && !com_fired && op1f_ms() - com_at >= (u32)HOLD_MS) {
        com_fired = 1;
        if (shown) {
            op1f_page_close(&op1f_card_long_play);
            shown = 0;
            com_quick = 0;
            op1f_log(3, LOG_FILE, 24, "long play: com album");
        } else if (now->screen == (u32)OUTPUT && document) {
            op1f_page_open(&op1f_card_long_play, document);
            shown = 1;
            com_quick = 1;
            op1f_log(3, LOG_FILE, 23, "long play: com quick");
        } else com_wait = 1;
    }
    if (com_wait && !com_down && op1f_ms() - com_at > 2000u) com_wait = 0;
    if (com_wait && !shown && now->screen == (u32)OUTPUT && document) {
        com_wait = 0;
        op1f_page_open(&op1f_card_long_play, document);
        shown = 1;
        com_quick = 1;
        op1f_log(3, LOG_FILE, 23, "long play: com quick");
    }
    if (com_tap && document && !shown) {
        com_tap = 0;
        op1f_page_open(&op1f_card_long_play, document);
        shown = 1;
        op1f_log(3, LOG_FILE, 25, "long play: com tap");
    }
    if (!loaded && !now->disk && phase == PH_OFF) {
        if (load_index()) { sweep(); write_listing(); }
        else {
            song_n = 0;
            next_id = 1;
            holding = 0;
            op1f_log(3, LOG_FILE, 16, "long play: list ignored");
        }
        clamp_sel();
        loaded = 1;
    }
    if (drop_wait && !now->disk) {
        drop_wait = 0;
        drop_try(drop_name);
    }
    if (was_shown && !shown && !rec_on) {
        if (pose == PLAYING) lift_needle();
        else if (pose == GAP || destination == SONG) stop_pressed();
    }
    was_shown = shown;
    if (phase == PH_WAIT && quiet()) settle();
    if (blue_down && !blue_fired && op1f_ms() - blue_at >= (u32)HOLD_MS) {
        blue_fired = 1;
        if (shown && !now->disk && ui == UI_MAIN && !rec_on) flip_side();
    }
    if (red_down && !red_fired && op1f_ms() - red_at >= (u32)HOLD_MS) {
        red_fired = 1;
        if (shown && !now->disk) {
            if (ui == UI_LEVEL) ui = UI_MAIN;
            else open_level();
        }
    }
    if (ui == UI_LEVEL && (!shown || now->disk)) ui = UI_MAIN;
    if (add_run && (!shown || now->disk)) add_stop(0);
    if (ui == UI_ADD && (!shown || now->disk)) ui = UI_MAIN;
    apply_deck(now);
    if (add_run && shown && !now->disk) add_step();
    {
        int tuning = ui == UI_LEVEL;
        trig_peak = TRIG_PEAK[rec_level < 0 ? 0 : (rec_level > 7 ? 7 : rec_level)];
        rec_meter = tuning || (rec_armed && rec_auto && !rec_on && phase == PH_OFF);
        rec_listen = !tuning && rec_armed && rec_auto && !rec_on && phase == PH_OFF && pose == CUE && cue_at >= 0;
        if (rec_meter) meter_tick();
    }
    if (ui != UI_LEVEL && rec_trig && !rec_on && phase != PH_REC && phase != PH_FLUSH) {
        rec_trig = 0;
        if (rec_armed && pose == CUE && begin_rec()) start_drop(RECORD);
        else {
            audio_mode = 0;
            rec_live = 0;
            if (rec_armed && pose == CUE) { say_add("no room"); stop_pressed(); }
        }
    }
    if (phase == PH_REC) step_rec(now);
    else if (phase == PH_PLAY) { fill(); follow(); }
    else if (phase == PH_FLUSH) flush(now);
    if (dirty && !now->disk && phase != PH_REC) {
        if (save_index()) dirty = 0;
    }
    page_shown = shown;
    if (document) {
        deck_anim();
        if (shown) dress(now->canvas);
    }
}

extern "C" int long_play_input(const Op1fInput* e) OP1F_NAMED("long_play_input");
extern "C" int long_play_input(const Op1fInput* e) {
    if (e->bytes < 40) return 0;
    if (e->what == (u32)OP1F_UP) {
        if (e->key == (u32)KEY_COM) {
            int tap = com_down && !com_fired;
            com_down = 0;
            if (tap && com_quick && !page_shown) com_tap = 1;
            if (e->mine || com_quick) return 1;
            return 0;
        }
        if (e->key == (u32)KEY_PRESS_RED) {
            if (red_down && !red_fired) ++red_short;
            red_down = 0;
            return e->mine ? 1 : 0;
        }
        if (e->key == (u32)KEY_PRESS_BLUE) {
            blue_down = 0;
            return e->mine ? 1 : 0;
        }
        if (e->key == (u32)KEY_SHIFT) { shift_held = 0; return 0; }
        if (e->key == (u32)KEY_HELP) { help_held = 0; return e->mine ? 1 : 0; }
        return 0;
    }
    if ((e->what == (u32)OP1F_DOWN || e->what == (u32)OP1F_DOWN_SHIFT) && e->key == (u32)KEY_COM) {
        if (e->shift || e->what == (u32)OP1F_DOWN_SHIFT || shift_held) return 0;
        com_down = 1;
        com_fired = 0;
        com_at = op1f_ms();
        if (e->mine || com_quick) return 1;
        return OP1F_SEEN;
    }
    if (!e->mine) return 0;
    if (e->what == (u32)OP1F_DOWN || e->what == (u32)OP1F_DOWN_SHIFT) {
        u32 key = e->key;
        int elsewhere = key == 1u || key == 21u || key == 43u || (key >= 2u && key <= 5u) || (key >= 16u && key <= 20u) || (key >= 45u && key <= 47u);
        if (elsewhere) {
            op1f_page_close(&op1f_card_long_play);
            return 0;
        }
    }
    if (e->what == (u32)OP1F_TURN) {
        int step = e->turn < 0 ? -((-(e->turn)) >> 10) : e->turn >> 10;
        if (e->key == (u32)KNOB_BLUE) return 0;
        if (e->key == (u32)KNOB_WHITE) g_turn += step;
        else if (e->key == (u32)KNOB_YELLOW) g_yel += step;
        else if (e->key == (u32)KNOB_RED) g_red += step;
        else return 0;
        return 1;
    }
    if (e->what != (u32)OP1F_DOWN && e->what != (u32)OP1F_DOWN_SHIFT) return 0;
    if (e->key == (u32)KEY_SHIFT) { shift_held = 1; return OP1F_SEEN; }
    if (e->key == (u32)KEY_HELP) { help_held = 1; return 1; }
    int shifted = e->shift || e->what == (u32)OP1F_DOWN_SHIFT || shift_held;
    if (e->key == (u32)KEY_T1) {
        if (shifted) ++g_name;
        else ++g_t1;
        return 1;
    }
    if (e->key == (u32)KEY_T2) {
        if (!shifted) ++g_t2;
        return 1;
    }
    if (e->key == (u32)KEY_T3) { ++g_t3; return 1; }
    if (e->key == (u32)KEY_T4) {
        if (shifted) ++g_delete;
        else ++g_t4;
        return 1;
    }
    if (e->key == (u32)KEY_DROP) return 1;
    if (e->key == (u32)KEY_LIFT) return 1;
    if (e->key == (u32)KEY_LEFT || e->key == (u32)KEY_RIGHT) {
        g_arrow += e->key == (u32)KEY_RIGHT ? 1 : -1;
        return 1;
    }
    if (e->key == (u32)KEY_REC_BTN) { ++red_short; return 1; }
    if (e->key == (u32)KEY_PLAY_BTN) { ++g_yel_press; return 1; }
    if (e->key == (u32)KEY_STOP_BTN) { ++g_stop_btn; return 1; }
    if (e->key == (u32)KEY_PRESS_WHITE) { ++g_press; return 1; }
    if (e->key == (u32)KEY_CLICK_WHITE) return 1;
    if (e->key == (u32)KEY_PRESS_BLUE) {
        ++g_blue_press;
        blue_down = 1;
        blue_fired = 0;
        blue_at = op1f_ms();
        return 1;
    }
    if (e->key == (u32)KEY_PRESS_YELLOW) { ++g_yel_press; return 1; }
    if (e->key == (u32)KEY_CLICK_YELLOW) return 1;
    if (e->key == (u32)KEY_PRESS_RED) {
        red_down = 1;
        red_fired = 0;
        red_at = op1f_ms();
        return 1;
    }
    if (e->key >= 54u && e->key <= 57u) return 1;
    if (e->key >= 61u && e->key <= 64u) return 1;
    return 0;
}

extern "C" void long_play_process(const Op1fBlock* now) OP1F_NAMED("long_play_process");
extern "C" void long_play_process(const Op1fBlock* now) {
    u32 mode = audio_mode;
    audio_seen = mode;
    audio_ticks++;
    if (!now || now->bytes < 36 || !ring) return;
    u32 n = now->frames;
    if (n > 64u) n = 64u;
    // Do not let the live mix leak through between adjacent album cuts.
    if (!mode && blank_groove) {
        for (u32 i = 0; i < n; ++i) now->left[i] = now->right[i] = 0;
        return;
    }
    volatile short* r = (volatile short*)ring;
    if (mode != 2 && (rec_listen || rec_meter)) {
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
        hear_raw = peak;
        if (rec_listen && peak >= trig_peak) {
            rec_live = 1;
            rec_trig = 1;
            audio_mode = 2;
            mode = 2;
        }
    }
    if (mode == 2) {
        u32 w = rec_w, rd = rec_r;
        u32 have = w >= rd ? w - rd : 0;
        u32 room = have < (u32)RING ? (u32)RING - have : 0;
        u32 use = n < room ? n : room;
        for (u32 i = 0; i < use; ++i) {
            u32 at = ((w + i) & RING_MASK) << 1;
            r[at] = (short)((u32)now->left[i] >> 16);
            r[at + 1] = (short)((u32)now->right[i] >> 16);
        }
        if (use < n) dropped += n - use;
        publish(&rec_w, w + use);
        return;
    }
    if (mode == 1) {
        u32 w = play_w, rd = play_r;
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
        if (use < n) missed += n - use;
        publish(&play_r, rd + use);
    }
}

extern "C" void long_play_open(void) OP1F_NAMED("long_play_open");
extern "C" void long_play_open(void) {
    if (document) op1f_page_open(&op1f_card_long_play, document);
    else open_later = 1;
}
