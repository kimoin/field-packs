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
static const char* const title_id[] = {"n0","n1","n2","n3","n4","n5"};

static void bind_face(void) {
    static const char* const ids[] = {
        "blue","green","a","b","print","arm","head","lever","blank","laid","sound","cut","tick",
        "r0","r1","r2","r3","r4","r5","r6"
    };
    static_assert(sizeof ids == sizeof part, "one name per part");
    for (int i = 0; i < BANDS + ROWS + 1; ++i) part[i] = op1f_node(document, ids[i]);
    for (int i = 0; i < ROWS; ++i) op1f_text(document, title_id[i], "", 134);
}

static void transform(int id, int c, int s, int x, int y) {
    int m[9] = {c, s, 0, -s, c, 0, x*(1024-c) + y*s, y*(1024-c) - x*s, 1024};
    op1f_move(part[id], m);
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
    if (side != cur_side || count != n) {
        side = cur_side; count = n;
        for (int i = BLUE; i <= B; ++i) op1f_show(part[i], (i & 1) == side);
        // Keep the pressing still while the list scrolls. Sample boundaries
        // across the entire side when there are more cuts than ring nodes.
        for (int r = 0; r <= ROWS; ++r) {
            int nth = n <= ROWS+1 ? r : (int)divu((n-1)*r, ROWS);
            int ix = side_nth(side, nth);
            ring_at(BANDS+r, ix < 0 ? -1 : radius_at(side_origin(ix)));
        }
    }
    int pos = cue_at < 0 ? OUTER : radius_at(cue_at);
    int writing = pose == CUT;
    int ix = side_nth(side, pick);
    int preview = ix >= 0 && !rec_armed && (pose == REST || (pose == PLAYING && ix != play_index) ||
        (destination == SONG && (pose == MOVE || pose == HOVER || pose == LIFT || pose == SPIN)));
    int edge = radius_at(used);
    if (used && edge > OUTER-3*16) edge = OUTER-3*16;
    ring_at(BLANK, writing && pos < edge ? pos : edge);
    ring_at(LAID, writing ? radius_at(used) : -1);
    ring_at(SOUND, pose == PLAYING || pose == GAP ? pos : -1);
    ring_at(RECORDING, writing ? pos : -1);
    ring_at(TICK, preview ? radius_at(side_origin(ix)) : pose == CUE && cue_at >= 0 ? pos : -1);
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

static void buttons(void* canvas) {
    static const char* const captions[] = {
        "", "flip", "stop", "add", "next", "play", "lift", "drop", "arm", "time",
        "level", "keep", "pause", "resume", "back", "cut"
    };
    if (shift_held && !side_pending) {
        if (pose == REST && side_count(cur_side)) strip(canvas, "name", "", "", "delete");
        return;
    }
    key_map();
    strip(canvas, captions[actions[0]], captions[actions[1]], captions[actions[2]], captions[actions[3]]);
}

static void paint_help(void* canvas) {
    static const char* const tap[] = {"stop","play","lift","arm"};
    static const char* const turn[] = {"","select","10 sec","trigger"};
    op1f_paint_box(canvas, 0, 0, 480, 224, BLACK);
    text(canvas, 159, 12, "long play", IVORY, 3);
    for (int i = 0; i < 4; ++i) {
        int x = 60 + i*120;
        // Fluted encoder cap, with a dark index notch.
        for (int y = -17; y <= 17; ++y) {
            int w = 17;
            while (w*w + y*y > 289) --w;
            op1f_paint_box(canvas, x-w, 71+y, w*2+1, 1, inks[i]);
        }
        op1f_paint_box(canvas, x-1, 54, 3, 13, BLACK);
        centre(canvas, x, 101, tap[i], inks[i]);
        centre(canvas, x, 123, turn[i], IVORY);
    }
    centre(canvas, 60, 145, "hold flip", ASH);
    centre(canvas, 420, 145, "hold level", ASH);
    centre(canvas, 240, 188, "shift at rest: name / delete", ASH);
}

static void meter(void* canvas, int y) {
    int w = meter_hold >= METER_FS ? 216 : (meter_hold * 216) >> 10;
    op1f_paint_box(canvas, 250, y, 216, 6, WAX);
    if (w) op1f_paint_box(canvas, 250, y, w, 6, POPPY);
    if (rec_auto) op1f_paint_box(canvas, 250 + ((TRIG_PEAK[rec_level]*216)>>10), y-3, 2, 12, HONEY);
}

static void record_mode(char* str) {
    char* p = put_s(str, str+12, rec_auto ? "auto " : "normal");
    if (rec_auto) put_u(p, str+12, rec_level);
}

static void paint_name(void* canvas) {
    op1f_paint_box(canvas, 0, 0, 480, 200, BLACK);
    for (int i = 0; i < NAME; ++i) {
        char one[2] = {edit_text[i], 0};
        int x = 48 + i*12;
        text(canvas, x, 29, one, i == edit_at ? HONEY : IVORY);
        if (i == edit_at || one[0] == ' ') op1f_paint_box(canvas, x, 47, 9, 2, i == edit_at ? HONEY : WAX);
    }
    char one[2] = {edit_text[edit_at], 0};
    if (*one == ' ') op1f_paint_box(canvas, 219, 110, 42, 6, HONEY);
    else text(canvas, 220, 75, one, edit_on ? HONEY : IVORY, 8);
    centre(canvas, 240, 161, edit_on ? "turn letter / press next" : "turn cursor / press edit", ASH);
    strip(canvas, "save", "cancel", "", "");
}

static void panel(void* canvas) {
    op1f_paint_box(canvas, 240, 0, 240, 200, BLACK);
    if (ui == UI_LEVEL) {
        char mode[12];
        record_mode(mode);
        text(canvas, 250, 21, "trigger", ASH);
        text(canvas, 250, 55, mode, POPPY, 3);
        for (int i = 0; i < 8; ++i)
            op1f_paint_box(canvas, 250+i*28, 99, 20, 9, rec_auto && i <= rec_level ? POPPY : WAX);
        meter(canvas, 134);
        text(canvas, 250, 163, "turn red to set", ASH);
        strip(canvas, "back", "", "", "done");
    } else if (ui == UI_ADD) {
        text(canvas, 250, 43, cur_side ? "add to b" : "add to a", IVORY, 3);
        if (add_run) {
            text(canvas, 250, 97, "copying", HONEY);
            op1f_paint_box(canvas, 250, 126, 216, 3, WAX);
            int w = (int)divu((add_done >> 5)*216, (add_frames >> 5)+1);
            if (w) op1f_paint_box(canvas, 250, 126, w, 3, HONEY);
        } else {
            text(canvas, 250, 95, "lifted cut or", ASH);
            text(canvas, 250, 119, "stock album side", ASH);
            strip(canvas, "cut", "album a", "album b", "back");
        }
    } else {
        char name[NAME+1];
        marquee(name, name+NAME+1, song[sel].name, 18, 1);
        text(canvas, 250, 44, "delete?", POPPY, 3);
        text(canvas, 250, 96, name, IVORY);
        text(canvas, 250, 123, "cannot undo", ASH);
        strip(canvas, "cancel", "", "", "delete");
    }
}

static void header(void* canvas, u32 used) {
    static const char* const states[] = {
        "free","spin","lift","move","hover","drop","cue","","gap","runout","end","return","rest","lower","rec"
    };
    char buf[12];
    const char* status = states[pose];
    u32 value = used < SIDE ? SIDE-used : 0;
    unsigned ink = IVORY;
    int neg = 0;
    if (side_pending) status = "flip";
    else if (pose == CUT || rec_on) {
        status = rec_paused ? "hold" : "rec";
        value = captured();
        ink = POPPY;
    } else if (pose == CUE && rec_armed) { status = "arm"; ink = POPPY; }
    else if (pose == PLAYING || (cue_at >= 0 && !rec_armed && destination != HOME &&
             (pose == CUE || pose == SPIN || pose == MOVE || pose == HOVER || pose == DROP || pose == LIFT))) {
        int nth = pose == PLAYING ? nth_of(play_index) : nth_at(cur_side, cue_at);
        int ix = side_nth(cur_side, nth);
        if (pose == PLAYING) {
            ink = HONEY;
            buf[0] = '0' + (int)divu(nth+1,10);
            buf[1] = '0' + (int)modu(nth+1,10);
            buf[2] = 0;
            status = buf;
        }
        if (ix >= 0) {
            u32 into = (u32)cue_at - side_origin(ix);
            neg = !elapsed_time;
            value = neg ? song[ix].frames - into + 44099 : into;
        } else value = cue_at;
    } else if (pose == GAP || pose == RUNOUT || pose == DWELL) value = 0;
    text(canvas, 247, 12, cur_side ? "b" : "a", cur_side ? MINT : DENIM, 3);
    text(canvas, 273, 16, status, ink);
    format_clock(buf, value, neg);
    text(canvas, neg ? 362 : 380, 12, buf, ink, 3);
}

static void track_rows(void* canvas, int focus) {
    for (int r = 0; r < ROWS; ++r) {
        int row = window + r, ix = side_nth(cur_side, row), y = 47 + 23*r;
        int here = pose == PLAYING && ix == play_index;
        int chosen = row == focus;
        char title[NAME+1];
        if (ix < 0) title[0] = 0;
        else if (song[ix].name[0]) marquee(title, title+NAME+1, song[ix].name, NAME_VIS, chosen || here);
        else put_u(title, title+NAME+1, row + 1);
        op1f_text(document, title_id[r], title, 134);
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
    int n = side_count(cur_side);
    u32 used = side_used(cur_side);
    int focus = rec_armed || rec_on ? n : pick;
    if (focus < window) window = focus;
    if (focus >= window + ROWS) window = focus - ROWS + 1;
    int max_first = n + (focus == n ? 1 : 0) - ROWS;
    if (window > max_first) window = max_first;
    if (window < 0) window = 0;
    mechanics(n, used);
    if (!canvas) { track_rows(0, focus); return; }
    if (help_held) { paint_help(canvas); return; }
    if (ui == UI_NAME) paint_name(canvas);
    else if (ui != UI_MAIN) panel(canvas);
    else {
        header(canvas, used);
        buttons(canvas);
        track_rows(canvas, focus);
        if (rec_armed || rec_on) {
            char mode[12];
            record_mode(mode);
            text(canvas, 250, 47 + (n-window)*23, rec_on ? rec_paused ? "paused" : "recording" : mode, POPPY);
            if (!rec_on && rec_auto) meter(canvas, 185);
        } else if (!n) {
            text(canvas, 250, 77, "blank side", IVORY);
            text(canvas, 250, 105, "t2 to add a cut", ASH);
            text(canvas, 250, 128, "red to arm", ASH);
        }
    }
    if (add_note[0] && op1f_ms() - add_note_at < 2500u) {
        op1f_paint_box(canvas, 240, 148, 240, 40, BLACK);
        text(canvas, 250, 159, add_note, POPPY);
    }
}
