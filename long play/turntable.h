// Display-thread transport. Angles are 4096 units per revolution; cue_at is
// always a sample position, never reconstructed from a rounded screen pixel.
static struct {
    u32 since, last, fraction;
    int angle, speed, arm, from, to, travel, height, lever, hand;
} deck;

// Sixteenths of a pixel: a 10 s turn is less than one display pixel.
// Shift before multiplying to stay within a 32-bit word for a full side.
enum { OUTER = R_OUT << 4, INNER = R_IN << 4 };
static int radius_at(u32 at) {
    if (at >= SIDE) return INNER;
    return OUTER - (int)divu((at >> 4) * (OUTER - INNER), SIDE >> 4);
}

// Between the cradle and the inner margin the distance to the spindle
// decreases monotonically. Solve only when the groove changes.
static int arm_angle(int radius) {
    static int last, angle;
    if (radius == last) return angle;
    last = radius;
    int a = 0, b = 640;
    while (a < b) {
        int m = (a + b) >> 1, s, c;
        sincos(m, &s, &c);
        int x = ((PX - CX) * 1024 - ARM_LEN * s) >> 3;
        int y = ((PY - CY) * 1024 + ARM_LEN * c) >> 3;
        if (x*x + y*y > radius*radius*64) a = m + 1;
        else b = m;
    }
    return angle = a;
}

static void enter(Pose next) {
    lp.pose = next;
    deck.since = op1f_ms();
}

static int progress(u32 ms) {
    u32 dt = op1f_ms() - deck.since;
    if (dt >= ms) return 1024;
    int u = (int)divu(dt << 10, ms);
    return (((u*u) >> 10) * (3072 - 2*u)) >> 10;
}

static void spin(void) {
    u32 now = op1f_ms(), dt = now - deck.last;
    deck.last = now;
    if (dt > 100) dt = 100;
    if (lp.rec_paused) deck.speed = 0;
    else if (lp.pose == REST) {
        deck.speed -= (int)dt;
        if (deck.speed < 0) deck.speed = 0;
    } else {
        deck.speed += 3 * (int)dt;
        if (deck.speed > 3000) deck.speed = 3000;
    }
    // 33 1/3 rpm. Keep the fractional turn across uneven display frames.
    u32 f = deck.fraction + dt * (u32)deck.speed * 4096u;
    u32 step = divu(f, 5400000u);
    deck.fraction = f - step * 5400000u;
    deck.angle = (deck.angle + (int)step) & 4095;
}

static void move_arm(int to, Pose state) {
    deck.from = deck.arm;
    deck.to = to;
    int diff = to - deck.arm;
    if (diff < 0) diff = -diff;
    // Chord length / arm length = 2 sin(delta / 2).
    deck.travel = 600 + ((3200 * sin_quarter(diff >> 1)) >> 10);
    if (deck.travel < 800) deck.travel = 800;
    if (deck.travel > 2400) deck.travel = 2400;
    enter(state);
}

static void approach(void) {
    if (lp.destination == HOME) move_arm(0, RETURN);
    else move_arm(lp.cue_at < 0 ? 0 : arm_angle(radius_at(lp.cue_at)), MOVE);
}

static void start_drop(Destination dest) {
    lp.destination = dest;
    enter(DROP);
}

static void seek_to(int at, Destination dest) {
    lp.cue_at = at;
    lp.destination = dest;
    if (lp.phase == PH_PLAY) arm(NEXT_OFF);
    if (lp.pose == REST && deck.speed < 3000) enter(SPIN);
    else if (deck.height == 1024) approach();
    else enter(LIFT);
}

static void lift_needle(void) {
    deck.hand = 1;
    if (lp.pose == PLAYING) {
        lp.cue_at = (int)(side_origin(lp.play_index) + heard());
        lp.pick = nth_of(lp.play_index);
        arm(NEXT_OFF);
    } else lp.cue_at = -1;
    lp.destination = HAND;
    enter(LIFT);
}

static void stop_pressed(void) {
    lp.blank_groove = 0;
    lp.rec_armed = 0;
    if (lp.phase == PH_REC) {
        lp.rec_paused = 0;
        arm(NEXT_FLUSH);
    } else if (lp.phase == PH_PLAY) arm(NEXT_OFF);
    if (lp.pose == REST || lp.pose == RETURN || lp.pose == CRADLE || lp.pose == PARK) return;
    lp.destination = HOME;
    if (lp.pose == SPIN) { lp.cue_at = -1; enter(REST); return; }
    if (lp.pose == LIFT) return;
    if (deck.height == 1024) approach();
    else {
        // A cancelled drop reverses at its current height without a jump.
        u32 elapsed = op1f_ms() - deck.since;
        int reverse = lp.pose == DROP && elapsed < DROP_MS;
        enter(LIFT);
        if (reverse) deck.since -= (DROP_MS - elapsed) >> 1;
    }
}

static void flip_side(void) {
    lp.side_pending = 1;
    stop_pressed();
}

static void follow(void) {
    if (!lp.eof || lp.play_w != lp.play_r) return;
    int n = nth_of(lp.play_index);
    lp.gap_next = side_nth(lp.cur_side, n + 1);
    lp.cue_at = (int)(side_origin(lp.play_index) + song[lp.play_index].frames);
    close_play();
    lp.blank_groove = 1;
    arm(NEXT_OFF);
    if (lp.gap_next < 0) {
        move_arm(arm_angle(INNER), RUNOUT);
    } else {
        move_arm(arm_angle(radius_at(lp.cue_at)), GAP);
    }
}

static void land(void) {
    if (lp.destination == RECORD) {
        if (lp.rec_on || (lp.rec_armed && begin_rec())) { enter(CUT); return; }
        lp.rec_armed = 0;
        say_add("no room");
    } else {
        int nth = nth_at(lp.cur_side, lp.cue_at);
        int ix = side_nth(lp.cur_side, nth);
        if (ix < 0) { move_arm(arm_angle(INNER), RUNOUT); return; }
        lp.pick = nth;
        if (begin_play(ix, (u32)lp.cue_at - side_origin(ix))) { enter(PLAYING); return; }
        say_add("no audio");
    }
    stop_pressed();
}

static int glide(int ms) {
    int u = progress(ms);
    deck.arm = deck.from + (((deck.to - deck.from)*u + 512) >> 10);
    return u == 1024;
}

static void deck_anim(void) {
    spin();
    switch (lp.pose) {
    case REST:
        if (lp.side_pending && !deck.speed && lp.phase == PH_OFF) {
            lp.cur_side ^= 1;
            lp.pick = lp.window = lp.side_pending = deck.angle = 0;
        }
        break;
    case SPIN:
        if (deck.speed == 3000) enter(LIFT);
        break;
    case LIFT:
        deck.height = progress(LIFT_MS);
        if (deck.hand) deck.lever = deck.height;
        if (deck.height == 1024) {
            if (lp.destination == HAND) enter(CUE);
            else approach();
        }
        break;
    case MOVE:
        if (glide(deck.travel)) enter(HOVER);
        break;
    case HOVER:
        if (progress(400) == 1024) {
            if (lp.destination == HAND || lp.destination == RECORD) enter(CUE);
            else start_drop(SONG);
        }
        break;
    case CUE: break;
    case DROP:
    case PARK:
        deck.height = 1024 - progress(DROP_MS);
        if (deck.hand) deck.lever = deck.height;
        if (!deck.height) {
            deck.hand = 0;
            if (lp.pose == PARK) { lp.cue_at = -1; enter(REST); }
            else land();
        }
        break;
    case PLAYING:
        lp.cue_at = (int)(side_origin(lp.play_index) + heard());
        deck.arm = arm_angle(radius_at(lp.cue_at));
        break;
    case CUT:
        if (lp.phase == PH_OFF) { stop_pressed(); break; }
        lp.cue_at = (int)(lp.rec_origin + captured());
        deck.arm = arm_angle(radius_at(lp.cue_at));
        break;
    case GAP:
        if (glide(GAP_MS) && lp.phase == PH_OFF) {
            if (lp.pick == nth_of(lp.play_index)) ++lp.pick;
            if (begin_play(lp.gap_next, 0)) enter(PLAYING);
            else stop_pressed();
        }
        break;
    case RUNOUT:
        if (glide(LEAD_MS)) enter(DWELL);
        break;
    case DWELL:
        if (progress(DWELL_MS) == 1024) stop_pressed();
        break;
    case RETURN:
        if (glide(RETURN_MS)) enter(CRADLE);
        break;
    case CRADLE:
        if (progress(DWELL_MS) == 1024) enter(PARK);
        break;
    }
}

static void open_level(void) {
    if (lp.ui != UI_MAIN || !(lp.pose == REST || lp.pose == CUE || lp.rec_paused)) return;
    lp.ui = UI_LEVEL;
    lp.meter_hold = lp.hear_raw = 0;
}

static void rec_mode_turn(int delta) {
    int mode = (lp.rec_auto ? lp.rec_level + 1 : 0) + delta;
    if (mode > 8) mode = 8;
    lp.rec_auto = mode > 0;
    lp.rec_level = lp.rec_auto ? mode - 1 : 0;
}

static int track_clock(void) {
    return lp.pose == PLAYING || (lp.cue_at >= 0 && !lp.rec_armed && lp.destination != HOME &&
        (lp.pose == CUE || lp.pose == SPIN || lp.pose == MOVE || lp.pose == HOVER || lp.pose == DROP || lp.pose == LIFT));
}

// The same action drives a caption and its T key. An empty slot is inert.
enum Action { NONE, FLIP, STOP, ADD, NEXT, PLAY, UP, DOWN, ARM, CLOCK, LEVEL, KEEP, PAUSE, RESUME, BACK, START, CANCEL };
static Action actions[4];
static void key_map(void) {
    Action a = STOP, b = NONE, c = NONE, d = NONE;
    int n = side_count(lp.cur_side);
    if (lp.pose == REST && !lp.side_pending) {
        a = FLIP; b = n ? PLAY : NONE; c = UP; d = ARM;
    } else if (lp.pose == PLAYING) {
        b = lp.pick != nth_of(lp.play_index) ? PLAY : lp.pick + 1 < n ? NEXT : NONE;
        c = UP; d = track_clock() ? CLOCK : NONE;
    } else if (lp.pose == CUE) {
        if (lp.rec_armed) { a = CANCEL; c = START; d = LEVEL; }
        else { b = n ? PLAY : NONE; c = lp.cue_at < 0 ? BACK : DOWN; d = track_clock() ? CLOCK : NONE; }
    } else if (lp.pose == CUT) {
        a = KEEP; c = lp.rec_paused ? RESUME : PAUSE; d = lp.rec_paused ? LEVEL : NONE;
    } else if (lp.pose == RETURN || lp.pose == PARK || lp.pose == CRADLE || lp.side_pending) a = NONE;
    actions[0] = a; actions[1] = b; actions[2] = c; actions[3] = d;
}

static void controls(int key, int rename, int del, int stop, int yellow, int white, int red,
                     int choose, int turn, int level, int arrow) {
    if (stop || (key == 1 && lp.phase == PH_WAIT)) { stop_pressed(); return; }
    if (lp.side_pending || lp.phase == PH_WAIT || lp.phase == PH_FLUSH) return;
    int n = side_count(lp.cur_side);
    if ((rename || del) && lp.pose == REST && n) {
        lp.sel = side_nth(lp.cur_side, lp.pick);
        if (del) { lp.ask = ASK_DELETE; lp.ui = UI_ASK; }
        else begin_name();
        return;
    }
    if (lp.shift_held && lp.pose == REST) {
        if (key == 2) { add_note[0] = 0; lp.add_album = 0; lp.ui = UI_ADD; return; }
        if (n && choose) move_on_side(choose);
        if (n && key == 3) toss_side();
        if (n && arrow) {
            int ix = lp.pick + arrow;
            lp.pick = ix < 0 ? 0 : ix >= n ? n - 1 : ix;
        }
        return;
    }
    if (lp.shift_held && key) return;
    if (lp.rec_armed && !lp.rec_on && level) rec_mode_turn(level);
    int hand = lp.pose == CUE || ((lp.pose == MOVE || lp.pose == HOVER) && lp.destination == HAND);
    int selectable = !lp.rec_armed && (lp.pose == REST || lp.pose == PLAYING || hand);
    if (selectable && n && (choose || arrow)) {
        int ix = lp.pick + (arrow ? arrow : choose);
        if (hand && lp.cue_at < 0 && ix > 0) ix--;
        lp.pick = ix < 0 ? 0 : ix >= n ? n - 1 : ix;
        if (hand || (arrow && lp.pose == PLAYING && lp.pick != nth_of(lp.play_index)))
            seek_to(side_origin(side_nth(lp.cur_side, lp.pick)), hand ? HAND : SONG);
    }
    if (hand && !lp.rec_armed && turn) {
        int at = lp.cue_at;
        if (at < 0 && turn > 0) { at = 0; --turn; }
        if (turn > 150) turn = 150;
        if (turn < -150) turn = -150;
        at += turn * JUMP;
        if (at > SIDE) at = SIDE;
        if (at < 0) at = -1;
        int nth = at < 0 ? -1 : nth_at(lp.cur_side, at);
        if (nth >= 0) lp.pick = nth;
        if (at != lp.cue_at) {
            seek_to(at, HAND);
            // Fine cueing can change the timestamp without changing the pixel.
            if (deck.to == deck.arm) enter(CUE);
        }
    }
    // A drop requested in transit waits for arrival and the hover, even if
    // it was pressed on the very same frame as the final encoder detent.
    if (hand && lp.pose != CUE && lp.cue_at >= 0 && (white || key == 3)) {
        lp.destination = SONG;
        return;
    }
    key_map();
    Action act = key ? actions[key-1] : NONE;
    if (white) act = actions[2];
    if (red && selectable) act = ARM;
    if (yellow && selectable && n && (lp.pose != PLAYING || lp.pick != nth_of(lp.play_index))) act = PLAY;
    switch (act) {
    case FLIP: flip_side(); break;
    case STOP: case KEEP: case CANCEL: stop_pressed(); break;
    case ADD: add_note[0] = 0; lp.add_album = 0; lp.ui = UI_ADD; break;
    case NEXT: case PLAY:
        if (act == NEXT) ++lp.pick;
        if (n) seek_to(side_origin(side_nth(lp.cur_side, lp.pick)), SONG);
        break;
    case UP: lift_needle(); break;
    case DOWN: start_drop(SONG); break;
    case BACK: enter(PARK); break;
    case ARM:
        if (lp.song_n >= TRACKS || side_used(lp.cur_side) >= SIDE) { say_add("no room"); break; }
        lp.rec_armed = 1;
        lp.rec_trig = lp.rec_live = 0;
        seek_to(side_used(lp.cur_side), RECORD);
        break;
    case START: start_drop(RECORD); break;
    case CLOCK: lp.elapsed_time ^= 1; break;
    case LEVEL: open_level(); break;
    case PAUSE: pause_rec(); break;
    case RESUME: resume_rec(); break;
    case NONE: break;
    }
}
