// The SVG owns z-order: wax, blank area, stylus ring, label, arm. No reads
// from the frame buffer and no per-pixel disc rasterization in the pack.
enum Ink {
    BLACK = 0, WAX = OP1F_COLOUR(42,45,52), ASH = OP1F_COLOUR(154,163,173),
    DENIM = OP1F_COLOUR(94,156,201), MINT = OP1F_COLOUR(114,184,154),
    HONEY = OP1F_COLOUR(241,196,101), IVORY = OP1F_COLOUR(244,235,215),
    POPPY = OP1F_COLOUR(255,85,53)
};
static const unsigned inks[] = {DENIM, HONEY, IVORY, POPPY};
enum Part { BLUE, GREEN, A, B, PRINT, ARM_BAR, HEAD, LEVER, BLANK, LAID, SOUND, RECORDING, TICK, BANDS };
static void* part[BANDS + ROWS + 1];
static const char title_id[][3] = {"n0","n1","n2","n3","n4","n5"};
enum { TITLE_WIDTH = 134 };

static __attribute__((noinline)) void set_title(int r, const char* name, int width = TITLE_WIDTH) {
    op1f_text(lp.document, title_id[r], name, width);
}

static void bind_face(void) {
    static const char ids[][6] = {
        "blue","green","a","b","print","arm","head","lever","blank","laid","sound","cut","tick",
        "r0","r1","r2","r3","r4","r5","r6"
    };
    static_assert(sizeof ids / sizeof ids[0] == sizeof part / sizeof part[0], "one name per part");
    for (int i = 0; i < BANDS + ROWS + 1; ++i) part[i] = op1f_node(lp.document, ids[i]);
    for (int i = 0; i < ROWS; ++i) set_title(i, "");
}

static void matrix(void* node, int c, int s, int dx, int dy) {
    int m[9];
    m[0] = c; m[1] = s; m[2] = 0;
    m[3] = -s; m[4] = c; m[5] = 0;
    m[6] = dx; m[7] = dy; m[8] = 1024;
    op1f_move(node, m);
}

static void transform(int id, int c, int s, int x, int y) {
    matrix(part[id], c, s, x*(1024-c) + y*s, y*(1024-c) - x*s);
}

static void rotate(int id, int angle, int x, int y) {
    int s, c;
    sincos(angle, &s, &c);
    transform(id, c, s, x, y);
}

static void ring_at(int id, int r) {
    static int radius[BANDS + ROWS + 1];
    if (radius[id] == r) return;
    radius[id] = r;
    op1f_show(part[id], r > 0);
    if (r > 0) transform(id, (int)divu((u32)r*1024 + OUTER/2, OUTER), 0, CX, CY);
}

static void mechanics(int n, u32 used) {
    static int side = -1, count = -1, last_arm = -1, height = -1, handle = -1;
    if (side != lp.cur_side || count != n || (n && lp.title_track_id < 0)) {
        side = lp.cur_side; count = n;
        for (int i = BLUE; i <= B; ++i) op1f_show(part[i], (i & 1) == side);
        // Keep the pressing still while the list scrolls. Sample boundaries
        // across the entire side when there are more cuts than ring nodes.
        for (int r = 0; r <= ROWS; ++r) {
            int nth = n <= ROWS+1 ? r : (int)divu((n-1)*r, ROWS);
            int ix = side_nth(side, nth);
            ring_at(BANDS+r, ix < 0 ? -1 : radius_at(side_origin(ix)));
        }
    }
    int pos = lp.cue_at < 0 ? OUTER : radius_at(lp.cue_at);
    int writing = lp.pose == CUT;
    int ix = side_nth(side, lp.pick);
    int preview = ix >= 0 && !lp.rec_armed && (lp.pose == REST || (lp.pose == PLAYING && ix != lp.play_index) ||
        (lp.destination == SONG && (lp.pose == MOVE || lp.pose == HOVER || lp.pose == LIFT || lp.pose == SPIN)));
    int edge = radius_at(used);
    if (used && edge > OUTER-3*16) edge = OUTER-3*16;
    ring_at(BLANK, writing && pos < edge ? pos : edge);
    ring_at(LAID, writing ? radius_at(used) : -1);
    ring_at(SOUND, lp.pose == PLAYING || lp.pose == GAP ? pos : -1);
    ring_at(RECORDING, writing ? pos : -1);
    ring_at(TICK, preview ? radius_at(side_origin(ix)) : lp.pose == CUE && lp.cue_at >= 0 ? pos : -1);
    rotate(PRINT, deck.angle, CX, CY);
    if (last_arm != deck.arm || height != deck.height) {
        int s, c;
        sincos(deck.arm, &s, &c);
        int k = 1024 - (deck.height >> 5);
        transform(ARM_BAR, (c*k)>>10, (s*k)>>10, PX, PY);
        transform(HEAD, 1024 + (deck.height >> 3), 0, PX, PY + ARM_LEN);
        last_arm = deck.arm; height = deck.height;
    }
    if (handle != deck.lever) {
        rotate(LEVER, (deck.lever * 15) >> 3, 228, 113);
        handle = deck.lever;
    }
}

static void text(void* canvas, int x, int y, const char* str, unsigned ink, int scale = 2) {
    op1f_paint_text(canvas, x, y, str, ink, scale);
}

static void centre(void* canvas, int x, int y, const char* str, unsigned ink) {
    text(canvas, x - 6*text_len(str) + 1, y, str, ink);
}

static void strip(void* canvas, const char* a, const char* b, const char* c, const char* d) {
    const char* captions[] = {a,b,c,d};
    for (int i = 0; i < 4; ++i) {
        if (captions[i][0]) centre(canvas, 60 + 120*i, 205, captions[i], inks[i]);
    }
}

static const char captions[][7] = {
    "", "flip", "stop", "import", "next", "play", "up", "down", "rec", "time",
    "mode", "stop", "pause", "resume", "home", "start", "cancel"
};

static void buttons(void* canvas) {
    if (lp.shift_held && !lp.side_pending) {
        if (lp.pose == REST) {
            if (side_count(lp.cur_side))
                strip(canvas, "rename", "import", lp.cur_side ? "to a" : "to b", "delete");
            else
                strip(canvas, "", "import", "", "");
        }
        return;
    }
    key_map();
    strip(canvas, captions[actions[0]], captions[actions[1]], captions[actions[2]], captions[actions[3]]);
}

static void paint_help(void* canvas) {
    static const char press[][5] = {"stop","play","up","rec"};
    static const char turn[][7] = {"","select","cue",""};
    static const char hold[][5] = {"flip","","","mode"};
    static const char shifted[][7] = {"rename","import","to b","delete"};
    op1f_paint_box(canvas, 0, 0, 480, 224, BLACK);
    text(canvas, 159, 6, "long play", IVORY, 3);
    for (int i = 0; i < 4; ++i) {
        int x = 108 + i*108;
        // Fluted encoder cap, with a dark index notch.
        for (int y = -15; y <= 15; ++y) {
            int w = 15;
            while (w*w + y*y > 225) --w;
            op1f_paint_box(canvas, x-w, 52+y, w*2+1, 1, inks[i]);
        }
        op1f_paint_box(canvas, x-1, 37, 3, 11, BLACK);
        centre(canvas, x, 78, press[i], inks[i]);
        if (turn[i][0]) centre(canvas, x, 96, turn[i], IVORY);
        if (hold[i][0]) centre(canvas, x, 114, hold[i], IVORY);
    }
    text(canvas, 8, 78, "press", ASH);
    text(canvas, 8, 96, "turn", ASH);
    text(canvas, 8, 114, "hold", ASH);
    text(canvas, 8, 132, "shift", ASH);
    centre(canvas, 216, 132, "move", HONEY);
    op1f_paint_box(canvas, 24, 154, 432, 2, WAX);
    centre(canvas, 240, 164, "shift", ASH);
    for (int i = 0; i < 4; ++i) {
        const char* word = shifted[i];
        if (i == 2 && lp.cur_side) word = "to a";
        centre(canvas, 108 + i*108, 186, word, inks[i]);
    }
}

static void meter(void* canvas, int y) {
    int w = lp.meter_hold >= METER_FS ? 216 : (lp.meter_hold * 216) >> 10;
    op1f_paint_box(canvas, 250, y, 216, 6, WAX);
    if (w) op1f_paint_box(canvas, 250, y, w, 6, POPPY);
    if (lp.rec_auto) op1f_paint_box(canvas, 250 + ((TRIG_PEAK[lp.rec_level]*216)>>10), y-3, 2, 12, HONEY);
}

static void record_mode(char* str) {
    char* p = put_s(str, str+12, lp.rec_auto ? "auto " : "manual");
    if (lp.rec_auto) put_u(p, str+12, lp.rec_level);
}

static void paint_name(void* canvas) {
    op1f_paint_box(canvas, 0, 0, 480, 200, BLACK);
    for (int i = 0; i < NAME; ++i) {
        char one[2] = {edit_text[i], 0};
        int x = 48 + i*12;
        text(canvas, x, 29, one, i == lp.edit_at ? HONEY : IVORY);
        if (i == lp.edit_at || one[0] == ' ') op1f_paint_box(canvas, x, 47, 9, 2, i == lp.edit_at ? HONEY : WAX);
    }
    char one[2] = {edit_text[lp.edit_at], 0};
    if (*one == ' ') op1f_paint_box(canvas, 219, 110, 42, 6, HONEY);
    else text(canvas, 220, 75, one, lp.edit_on ? HONEY : IVORY, 8);
    centre(canvas, 240, 161, lp.edit_on ? "turn letter / press next" : "turn cursor / press edit", ASH);
    strip(canvas, "save", "cancel", "", "");
}

static void panel(void* canvas) {
    op1f_paint_box(canvas, 240, 0, 240, 200, BLACK);
    if (lp.ui == UI_LEVEL) {
        char mode[12];
        record_mode(mode);
        text(canvas, 250, 21, "record start mode", ASH);
        text(canvas, 250, 55, mode, POPPY, 3);
        for (int i = 0; i < 8; ++i)
            op1f_paint_box(canvas, 250+i*28, 99, 20, 9, lp.rec_auto && i <= lp.rec_level ? POPPY : WAX);
        meter(canvas, 134);
        text(canvas, 250, 155, "turn orange to set", ASH);
        text(canvas, 250, 175, "play to test sound", ASH);
        strip(canvas, "back", "", "", "");
    } else if (lp.ui == UI_ADD) {
        if (lp.add_run) {
            text(canvas, 250, 43, "import track", IVORY, 3);
            text(canvas, 250, 97, lp.add_scan ? "reading" : "copying", HONEY);
            op1f_paint_box(canvas, 250, 126, 216, 3, WAX);
            int w = (int)divu((lp.add_done >> 5)*216, (lp.add_frames >> 5)+1);
            if (w) op1f_paint_box(canvas, 250, 126, w, 3, HONEY);
            strip(canvas, "cancel", "", "", "");
        } else if (lp.add_album) {
            text(canvas, 250, 43, "stock album", IVORY, 3);
            text(canvas, 250, 95, "whole album side", ASH);
            text(canvas, 250, 119, "quiet ends trimmed", ASH);
            strip(canvas, "from a", "from b", "", "back");
        } else {
            text(canvas, 250, 43, "import track", IVORY, 3);
            text(canvas, 250, 95, "tape clipboard", ASH);
            text(canvas, 250, 119, "or stock album", ASH);
            strip(canvas, "tape", "album", "", "cancel");
        }
    } else {
        char name[NAME+1];
        marquee(name, name+NAME+1, song[lp.sel].name, 19, 1);
        text(canvas, 250, 44, "delete?", POPPY, 3);
        text(canvas, 250, 96, name, IVORY);
        text(canvas, 250, 123, "cannot undo", ASH);
        strip(canvas, "cancel", "", "", "delete");
    }
}

static void header(void* canvas, u32 used) {
    static const char states[][7] = {
        "left","spin","up","move","hover","down","up","","gap","runout","end","return","rest","lower","rec"
    };
    char buf[12];
    const char* status = states[lp.pose];
    u32 value = used < SIDE ? SIDE-used : 0;
    unsigned ink = IVORY;
    int neg = 0;
    if (lp.side_pending) status = "flip";
    else if (lp.pose == CUT || lp.rec_on) {
        status = lp.rec_paused ? "pause" : "rec";
        value = captured();
        ink = POPPY;
    } else if (lp.pose == CUE && lp.rec_armed) { status = "ready"; ink = POPPY; value = 0; }
    else if (track_clock()) {
        int nth = lp.pose == PLAYING ? nth_of(lp.play_index) : nth_at(lp.cur_side, lp.cue_at);
        int ix = side_nth(lp.cur_side, nth);
        if (lp.pose == PLAYING) {
            ink = HONEY;
            buf[0] = '0' + (int)divu(nth+1,10);
            buf[1] = '0' + (int)modu(nth+1,10);
            buf[2] = 0;
            status = buf;
        }
        if (ix >= 0) {
            u32 into = (u32)lp.cue_at - side_origin(ix);
            neg = !lp.elapsed_time;
            value = neg ? song[ix].frames - into + 44099 : into;
        } else value = lp.cue_at;
    } else if (lp.pose == GAP || lp.pose == RUNOUT || lp.pose == DWELL) value = 0;
    text(canvas, 247, 12, lp.cur_side ? "b" : "a", lp.cur_side ? MINT : DENIM, 3);
    text(canvas, 273, 16, status, ink);
    format_clock(buf, value, neg);
    text(canvas, neg ? 362 : 380, 12, buf, ink, 3);
}

// A selection gets one pass. Keep the native text inside the black gutter
// by dropping a leading glyph only once it's entirely outside the window.
static void title_offset(int r, int pixels) {
    matrix(op1f_text_node(lp.document, title_id[r]), 1024, 0, -pixels*1024, 0);
}

static void track_rows(void* canvas, int focus) {
    int selected = side_nth(lp.cur_side, focus);
    int id = selected < 0 ? -1 : song[selected].id;
    int active = selected < 0 ? 0 : focus-lp.window+1;
    // The canvas is one frame behind the SVG. Clip the previous selection
    // before painting the bracket, play marker and time over it.
    if (canvas && lp.title_row && lp.title_width > TITLE_WIDTH) {
        int y = 44+23*(lp.title_row-1);
        op1f_paint_box(canvas, 240, y, 26, 20, BLACK);
        op1f_paint_box(canvas, 402, y, 78, 20, BLACK);
    }
    if (lp.title_track_id != id || lp.title_row != active) {
        if (lp.title_row) {
            title_offset(lp.title_row-1, 0);
            set_title(lp.title_row-1, "");
        }
        lp.title_track_id = id;
        lp.title_row = active;
        lp.title_start = lp.title_trim = lp.title_width = 0;
        lp.title_at = op1f_ms();
    }
    for (int r = 0; r < ROWS; ++r) {
        int row = lp.window + r, ix = side_nth(lp.cur_side, row), y = 47 + 23*r;
        int here = lp.pose == PLAYING && ix == lp.play_index;
        int chosen = row == focus;
        char number[12];
        const char* title = ix < 0 ? "" : song[ix].name;
        if (ix >= 0 && !title[0]) {
            put_u(number, number+12, row + 1);
            title = number;
        }
        const char* key = title_id[r];
        if (chosen && ix >= 0) {
            if (!lp.title_width) {
                // A width change alone doesn't invalidate the base's text cache.
                set_title(r, "");
                set_title(r, title, 480);
                lp.title_width = op1f_text_width(lp.document, key);
            }
            int span = lp.title_width - TITLE_WIDTH;
            if (span > 0) {
                int step = (int)((op1f_ms()-lp.title_at) >> 5) - 32;
                if (step > span + 50) {
                    lp.title_start = lp.title_trim = 0;
                    lp.title_width = -1;
                    title_offset(r, 0);
                    set_title(r, "");
                } else if (step > 0) {
                    int x = step > span ? span : step;
                    while (x - lp.title_trim >= 20 && title[lp.title_start]) {
                        set_title(r, title + ++lp.title_start, 480);
                        lp.title_trim = lp.title_width - op1f_text_width(lp.document, key);
                    }
                    title_offset(r, x - lp.title_trim);
                }
            }
            title += lp.title_start;
        }
        set_title(r, title, chosen && lp.title_width > TITLE_WIDTH ? 480 : TITLE_WIDTH);
        if (ix < 0 || !canvas) continue;
        char clock[12];
        format_clock(clock, song[ix].frames, 0);
        text(canvas, 410, y, clock, ASH);
        if (chosen) {
            op1f_paint_box(canvas, 245, y, 2, 14, HONEY);
            op1f_paint_box(canvas, 245, y, 6, 2, HONEY);
            op1f_paint_box(canvas, 245, y+12, 6, 2, HONEY);
        }
        if (here) for (int i = 0; i < 6; ++i)
            op1f_paint_box(canvas, 255+i, y+1+i, 1, 12-2*i, HONEY);
    }
}

static void dress(void* canvas) {
    int n = side_count(lp.cur_side);
    u32 used = side_used(lp.cur_side);
    int focus = lp.rec_armed || lp.rec_on ? n : lp.pick;
    if (focus < lp.window) lp.window = focus;
    if (focus >= lp.window + ROWS) lp.window = focus - ROWS + 1;
    int max_first = n + (focus == n ? 1 : 0) - ROWS;
    if (lp.window > max_first) lp.window = max_first;
    if (lp.window < 0) lp.window = 0;
    mechanics(n, used);
    if (!canvas) { track_rows(0, focus); return; }
    if (lp.help_held) { paint_help(canvas); return; }
    if (lp.ui == UI_NAME) paint_name(canvas);
    else if (lp.ui != UI_MAIN) panel(canvas);
    else {
        header(canvas, used);
        track_rows(canvas, focus);
        if (lp.album != READY) {
            text(canvas, 250, 77, lp.album == RETRY ? "read error" :
                 lp.album == NO_INDEX ? "index missing" : "index unreadable", POPPY);
            text(canvas, 250, 105, lp.album == RETRY ? "reopen long play" : "restore album.txt", IVORY);
            return;
        }
        if (lp.notice) strip(canvas, "ok", "", "", "");
        else buttons(canvas);
        if (lp.rec_armed || lp.rec_on) {
            char mode[12];
            record_mode(mode);
            text(canvas, 250, 47 + (n-lp.window)*23, lp.rec_on ? lp.rec_paused ? "pause" : "rec" : mode, POPPY);
            if (!lp.rec_on && lp.rec_auto) meter(canvas, 185);
        } else if (!n && lp.pose == REST) {
            text(canvas, 250, 77, "blank side", IVORY);
            text(canvas, 250, 105, "import or", ASH);
            text(canvas, 250, 128, "record a track", ASH);
        }
    }
    if (add_note[0] && (lp.notice || op1f_ms() - lp.add_note_at < 2500u)) {
        if (lp.ui == UI_NAME) {
            op1f_paint_box(canvas, 0, 148, 480, 40, BLACK);
            centre(canvas, 240, 161, add_note, POPPY);
            return;
        }
        op1f_paint_box(canvas, 240, 148, 240, 40, BLACK);
        text(canvas, 250, 159, add_note, POPPY);
    }
}
