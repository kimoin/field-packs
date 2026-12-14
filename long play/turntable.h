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
    pose = next;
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
    if (rec_paused) deck.speed = 0;
    else if (pose == REST) {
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
    if (destination == HOME) move_arm(0, RETURN);
    else move_arm(cue_at < 0 ? 0 : arm_angle(radius_at(cue_at)), MOVE);
}

static void start_drop(Destination dest) {
    destination = dest;
    enter(DROP);
}

static void seek_to(int at, Destination dest) {
    cue_at = at;
    destination = dest;
    if (phase == PH_PLAY) arm(NEXT_OFF);
    if (pose == REST && deck.speed < 3000) enter(SPIN);
    else if (deck.height == 1024) approach();
    else enter(LIFT);
}

static void lift_needle(void) {
    deck.hand = 1;
    if (pose == PLAYING) {
        cue_at = (int)(side_origin(play_index) + heard());
        pick = nth_of(play_index);
        arm(NEXT_OFF);
    } else cue_at = -1;
    destination = HAND;
    enter(LIFT);
}

static void stop_pressed(void) {
    blank_groove = 0;
    rec_armed = 0;
    if (phase == PH_REC) {
        rec_paused = 0;
        arm(NEXT_FLUSH);
    } else if (phase == PH_PLAY) arm(NEXT_OFF);
    if (pose == REST || pose == RETURN || pose == CRADLE || pose == PARK) return;
    destination = HOME;
    if (pose == SPIN) { cue_at = -1; enter(REST); return; }
    if (pose == LIFT) return;
    if (deck.height == 1024) approach();
    else {
        // A cancelled drop reverses at its current height without a jump.
        u32 elapsed = op1f_ms() - deck.since;
        int reverse = pose == DROP && elapsed < DROP_MS;
        enter(LIFT);
        if (reverse) deck.since -= (DROP_MS - elapsed) >> 1;
    }
}

static void flip_side(void) {
    side_pending = 1;
    stop_pressed();
}

static void follow(void) {
    if (!eof || play_w != play_r) return;
    int n = nth_of(play_index);
    gap_next = side_nth(cur_side, n + 1);
    cue_at = (int)(side_origin(play_index) + song[play_index].frames);
    close_play();
    blank_groove = 1;
    arm(NEXT_OFF);
    if (gap_next < 0) {
        move_arm(arm_angle(INNER), RUNOUT);
        op1f_log(3, LOG_FILE, 34, "long play: runout");
    } else {
        move_arm(arm_angle(radius_at(cue_at)), GAP);
        op1f_log(3, LOG_FILE, 33, "long play: gap");
    }
}

static void land(void) {
    if (destination == RECORD) {
        if (rec_on || (rec_armed && begin_rec())) { enter(CUT); return; }
        rec_armed = 0;
        say_add("no room");
    } else {
        int nth = nth_at(cur_side, cue_at);
        int ix = side_nth(cur_side, nth);
        if (ix < 0) { move_arm(arm_angle(INNER), RUNOUT); return; }
        pick = nth;
        if (begin_play(ix, (u32)cue_at - side_origin(ix))) { enter(PLAYING); return; }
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
    switch (pose) {
    case REST:
        if (side_pending && !deck.speed && phase == PH_OFF) {
            cur_side ^= 1;
            pick = window = side_pending = deck.angle = 0;
            op1f_log(3, LOG_FILE, 28, "long play: side");
        }
        break;
    case SPIN:
        if (deck.speed == 3000) enter(LIFT);
        break;
    case LIFT:
        deck.height = progress(LIFT_MS);
        if (deck.hand) deck.lever = deck.height;
        if (deck.height == 1024) {
            if (destination == HAND) enter(CUE);
            else approach();
        }
        break;
    case MOVE:
        if (glide(deck.travel)) enter(HOVER);
        break;
    case HOVER:
        if (progress(400) == 1024) {
            if (destination == HAND || destination == RECORD) enter(CUE);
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
            if (pose == PARK) { cue_at = -1; enter(REST); }
            else land();
        }
        break;
    case PLAYING:
        cue_at = (int)(side_origin(play_index) + heard());
        deck.arm = arm_angle(radius_at(cue_at));
        break;
    case CUT:
        if (phase == PH_OFF) { stop_pressed(); break; }
        cue_at = (int)(rec_origin + captured());
        deck.arm = arm_angle(radius_at(cue_at));
        break;
    case GAP:
        if (glide(GAP_MS) && phase == PH_OFF) {
            if (pick == nth_of(play_index)) ++pick;
            if (begin_play(gap_next, 0)) enter(PLAYING);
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
    if (ui != UI_MAIN || !(pose == REST || pose == CUE || rec_paused)) return;
    ui = UI_LEVEL;
    meter_hold = hear_raw = 0;
}

static void rec_mode_turn(int delta) {
    int mode = (rec_auto ? rec_level + 1 : 0) + delta;
    if (mode > 8) mode = 8;
    rec_auto = mode > 0;
    rec_level = rec_auto ? mode - 1 : 0;
}

// The same action drives a caption and its T key. An empty slot is inert.
enum Action { NONE, FLIP, STOP, ADD, NEXT, PLAY, UP, DOWN, ARM, CLOCK, LEVEL, KEEP, PAUSE, RESUME, BACK, START };
static Action actions[4];
static void key_map(void) {
    Action a = STOP, b = NONE, c = NONE, d = NONE;
    int n = side_count(cur_side);
    if (pose == REST && !side_pending) {
        a = FLIP; b = ADD; c = UP; d = ARM;
    } else if (pose == PLAYING) {
        b = pick != nth_of(play_index) ? PLAY : pick + 1 < n ? NEXT : NONE;
        c = UP; d = CLOCK;
    } else if (pose == CUE) {
        if (rec_armed) { c = START; d = LEVEL; }
        else { b = n ? PLAY : NONE; c = cue_at < 0 ? BACK : DOWN; d = CLOCK; }
    } else if (pose == CUT) {
        a = KEEP; c = rec_paused ? RESUME : PAUSE; d = rec_paused ? LEVEL : NONE;
    } else if (pose == RETURN || pose == PARK || pose == CRADLE || side_pending) a = NONE;
    actions[0] = a; actions[1] = b; actions[2] = c; actions[3] = d;
}

static void controls(int key, int rename, int del, int stop, int yellow, int white, int red,
                     int choose, int turn, int level, int arrow) {
    if (stop || (key == 1 && phase == PH_WAIT)) { stop_pressed(); return; }
    if (side_pending || phase == PH_WAIT || phase == PH_FLUSH) return;
    int n = side_count(cur_side);
    if ((rename || del) && pose == REST && n) {
        sel = side_nth(cur_side, pick);
        if (del) { ask = ASK_DELETE; ui = UI_ASK; }
        else begin_name();
        return;
    }
    if (shift_held && key) return;
    if (rec_armed && !rec_on && level) rec_mode_turn(level);
    int hand = pose == CUE || ((pose == MOVE || pose == HOVER) && destination == HAND);
    int selectable = !rec_armed && (pose == REST || pose == PLAYING || hand);
    if (selectable && n && (choose || arrow)) {
        int ix = pick + (arrow ? arrow : choose);
        if (hand && cue_at < 0 && ix > 0) ix--;
        pick = ix < 0 ? 0 : ix >= n ? n - 1 : ix;
        if (hand || (arrow && pose == PLAYING && pick != nth_of(play_index)))
            seek_to(side_origin(side_nth(cur_side, pick)), hand ? HAND : SONG);
    }
    if (hand && !rec_armed && turn) {
        int at = cue_at;
        if (at < 0 && turn > 0) { at = 0; --turn; }
        if (turn > 150) turn = 150;
        if (turn < -150) turn = -150;
        at += turn * JUMP;
        if (at > SIDE) at = SIDE;
        if (at < 0) at = -1;
        int nth = at < 0 ? -1 : nth_at(cur_side, at);
        if (nth >= 0) pick = nth;
        if (at != cue_at) {
            seek_to(at, HAND);
            // Fine cueing can change the timestamp without changing the pixel.
            if (deck.to == deck.arm) enter(CUE);
        }
    }
    // A drop requested in transit waits for arrival and the hover, even if
    // it was pressed on the very same frame as the final encoder detent.
    if (hand && pose != CUE && cue_at >= 0 && (white || key == 3)) {
        destination = SONG;
        return;
    }
    key_map();
    Action act = key ? actions[key-1] : NONE;
    if (white) act = actions[2];
    if (red && selectable) act = ARM;
    if (yellow && selectable && n && (pose != PLAYING || pick != nth_of(play_index))) act = PLAY;
    switch (act) {
    case FLIP: flip_side(); break;
    case STOP: case KEEP: stop_pressed(); break;
    case ADD: add_note[0] = 0; ui = UI_ADD; break;
    case NEXT: case PLAY:
        if (act == NEXT) ++pick;
        if (n) seek_to(side_origin(side_nth(cur_side, pick)), SONG);
        break;
    case UP: lift_needle(); break;
    case DOWN: start_drop(SONG); break;
    case BACK: enter(PARK); break;
    case ARM:
        if (song_n >= TRACKS || side_used(cur_side) >= SIDE) { say_add("no room"); break; }
        rec_armed = 1;
        rec_trig = rec_live = 0;
        seek_to(side_used(cur_side), RECORD);
        break;
    case START: start_drop(RECORD); break;
    case CLOCK: elapsed_time ^= 1; break;
    case LEVEL: open_level(); break;
    case PAUSE: pause_rec(); break;
    case RESUME: resume_rec(); break;
    case NONE: break;
    }
}
