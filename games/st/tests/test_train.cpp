// The train's controls (frontend/src/st_train.cpp): gears with the reverse detent, the queued rail switch, the
// whistle, the view, and reading the game's train back.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <utility>
#include <vector>

#include "cannon_aim.hpp"
#include "layout.hpp"
#include "st_train.hpp"
#include "st_train_hints.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace st::train;

namespace {
ntr::VehicleIntent none() { return {}; }
ntr::VehicleIntent gear(int step) {
    ntr::VehicleIntent i;
    i.gear_step = step;
    return i;
}
ntr::VehicleIntent sw(int dir) {
    ntr::VehicleIntent i;
    i.switch_dir = dir;
    return i;
}
// Plays the sequence out (as the frontend does, one step a frame), returning its first and last touch.
struct Played {
    ntr::TouchPoint first, last;
    int frames = 0;
};
Played play(ntr::TouchSeq& seq) {
    Played p;
    int x = 0, y = 0;
    while (seq.busy()) {
        const bool on = seq.step(x, y);
        const ntr::TouchPoint t{on, x, y};
        if (on && !p.first.on) p.first = t;
        if (on) p.last = t;
        p.frames++;
    }
    return p;
}
// Frames with no input (the sequence stepped meanwhile), the game's state as given.
void idle(Train& t, ntr::TouchSeq& seq, const Readback& rb, int frames) {
    ntr::TouchPoint look;
    for (int i = 0; i < frames; i++) {
        int x, y;
        seq.step(x, y);
        t.step(none(), rb, seq, look);
    }
}
}  // namespace

// Without read back: each press is one notch, dragged from the last notch to the next.
static void test_gear_steps() {
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    const Readback rb;
    t.step(gear(+1), rb, seq, look);
    Played p = play(seq);
    CHECK(p.first.on && p.first.x == kLeverX && p.first.y == kNotchY[kStop]);
    CHECK(p.last.x == kLeverX && p.last.y == kNotchDragY[kSlow]);
    CHECK(t.gear() == kSlow);
    t.step(gear(+1), rb, seq, look);
    p = play(seq);
    CHECK(p.first.y == kNotchY[kSlow] && p.last.y == kNotchDragY[kFast]);
    t.step(gear(+1), rb, seq, look);  // (top notch: nothing)
    CHECK(!seq.busy() && t.gear() == kFast);
}

// Two presses while the first drag runs: the second waits, then drags on from where the first ended.
static void test_gear_quick_presses() {
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    Readback rb;
    rb.valid = true, rb.gear = kFast;
    t.step(none(), rb, seq, look);
    t.step(gear(-1), rb, seq, look);
    CHECK(seq.busy());
    int x, y;
    seq.step(x, y);
    rb.gear = kSlow;  // (the game took the first)
    t.step(gear(-1), rb, seq, look);
    CHECK(t.target() == kStop);
    while (seq.busy()) seq.step(x, y);
    t.step(none(), rb, seq, look);
    // (the first drag ended; the second starts on the slow notch)
    CHECK(seq.busy());
    Played p = play(seq);
    CHECK(p.first.y == kNotchY[kSlow] && p.last.y == kNotchDragY[kStop]);
}

// The detent: stepping down to Stop stops there; a press soon after is eaten, one after a pause reverses. From rest
// (a trip's start) one press reverses.
static void test_reverse_detent() {
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    const Readback rb;
    CHECK(!t.hud().reverse_armed);  // (at rest: no cue)
    t.step(gear(+1), rb, seq, look);
    play(seq);
    t.step(gear(-1), rb, seq, look);  // slow -> stop
    play(seq);
    CHECK(t.gear() == kStop && !t.hud().reverse_armed);
    t.step(gear(-1), rb, seq, look);  // too soon: eaten
    CHECK(!seq.busy() && t.gear() == kStop);
    idle(t, seq, rb, kDetentFrames);
    CHECK(t.hud().reverse_armed);
    Train v;  // (the cue goes after a while; the detent stays open)
    v.step(gear(+1), rb, seq, look);
    play(seq);
    v.step(gear(-1), rb, seq, look);
    play(seq);
    idle(v, seq, rb, kDetentCueFrames + 1);
    CHECK(!v.hud().reverse_armed);
    v.step(gear(-1), rb, seq, look);
    play(seq);
    CHECK(v.gear() == kReverse);
    t.step(gear(-1), rb, seq, look);
    Played p = play(seq);
    CHECK(t.gear() == kReverse && p.last.y == kNotchDragY[kReverse]);
    CHECK(t.hud().gear == -1);
    // Off: straight through.
    Train u;
    u.options().reverse_detent = false;
    u.step(gear(+1), rb, seq, look);
    play(seq);
    u.step(gear(-1), rb, seq, look);
    play(seq);
    u.step(gear(-1), rb, seq, look);
    play(seq);
    CHECK(u.gear() == kReverse);
}

// Read back: a gear the game did not take is tried once more, then left; a gear the game changes itself is followed.
static void test_gear_readback() {
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    Readback rb;
    rb.valid = true, rb.gear = kStop;
    t.step(gear(+1), rb, seq, look);
    play(seq);
    t.step(none(), rb, seq, look);  // still Stop: again
    CHECK(seq.busy());
    play(seq);
    t.step(none(), rb, seq, look);  // and again not: given up
    CHECK(!seq.busy() && t.target() == kStop);
    rb.gear = kFast;  // (the game's own change)
    t.step(none(), rb, seq, look);
    CHECK(t.gear() == kFast && t.hud().gear == 2 && !seq.busy());
}

// The switch: queued until the handle is up, slid from the far side; the same way again cancels.
static void test_switch_queue() {
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    Readback rb;
    rb.valid = true, rb.gear = kFast;
    t.step(sw(+1), rb, seq, look);
    CHECK(!seq.busy() && t.queued_switch() == 1 && t.hud().queued_switch == 1);
    t.step(sw(+1), rb, seq, look);
    CHECK(t.queued_switch() == 0);
    t.step(sw(-1), rb, seq, look);
    idle(t, seq, rb, 30);
    CHECK(!seq.busy() && t.queued_switch() == -1);
    rb.switch_shown = true;
    t.step(none(), rb, seq, look);
    Played p = play(seq);
    CHECK(p.first.x == kSwitchRightX && p.first.y == kSwitchY && p.last.x == kSwitchLeftX);
    CHECK(t.queued_switch() == 0);
    // Not queued (the setting off, or nothing to read back): at once.
    Train u;
    u.step(sw(+1), Readback{}, seq, look);
    p = play(seq);
    CHECK(p.first.x == kSwitchLeftX && p.last.x == kSwitchRightX);
}

// The whistle: the cord pulled from the top, held as long as the button.
static void test_whistle() {
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    const Readback rb;
    ntr::VehicleIntent w;
    w.whistle = w.whistle_pressed = true;
    t.step(w, rb, seq, look);
    int x, y, held = 0;
    CHECK(seq.step(x, y) && x == kCordX && y == kCordTopY);
    w.whistle_pressed = false;
    for (int i = 0; i < 60; i++) {
        if (seq.step(x, y) && y == kCordPulledY) held++;
        t.step(w, rb, seq, look);
    }
    CHECK(held >= 50);
    t.step(none(), rb, seq, look);
    Played p = play(seq);
    CHECK(p.frames <= 6);  // (let go: what is queued runs out)
}

// A tap is a whistle the game's creatures hear: the cord all the way down (72 pixels or more below where it was taken)
// for 8 of the game's frames, whichever of our frames it looks at (every other one). Held past the game's 5 seconds, the cord is let go and pulled again.
static void test_whistle_full() {
    for (const int sees : {0, 1, 2, 3}) {
        Train t;
        t.options().left_handed = sees >= 2;
        ntr::TouchSeq seq;
        ntr::TouchPoint look;
        const Readback rb;
        ntr::VehicleIntent w;
        w.whistle = w.whistle_pressed = true;
        int full = 0, taken = -1, x, y;
        for (int i = 0; i < 80; i++) {
            t.step(i ? none() : w, rb, seq, look);
            if (!seq.step(x, y) || i % 2 != sees % 2) continue;
            if (taken < 0) taken = y;
            if (y >= taken + 72) full++;
        }
        CHECK(full >= 8 && full < 20 && !seq.busy());
    }
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    const Readback rb;
    ntr::VehicleIntent w;
    w.whistle = w.whistle_pressed = true;
    int pulls = 0, longest = 0, run = 0, up = 0, x, y;
    for (int i = 0; i < 1000; i++) {
        t.step(w, rb, seq, look);
        w.whistle_pressed = false;
        if (seq.step(x, y)) {
            if (!run++) {
                pulls++;
                CHECK(y == kCordTopY);
            }
            longest = std::max(longest, run);
        } else {
            run = 0, up++;
        }
    }
    CHECK(pulls == 4 && longest <= 306 && up <= 2 * (pulls - 1));
}

// A tap on the view (the touch zones): a tap there for the game, after what is queued; the whistle pulled again after.
static void test_tap() {
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    const Readback rb;
    ntr::VehicleIntent f;
    f.fire_pressed = f.fire = true;  // (the mouse's button alone: no aim, nothing)
    t.step(f, rb, seq, look);
    CHECK(!seq.busy());
    f.aim_valid = true, f.aim_x = 140, f.aim_y = 70;
    t.step(f, rb, seq, look);
    Played p = play(seq);
    CHECK(p.first.x == 140 && p.first.y == 70 && p.last.x == 140 && p.frames == 3);
    // While the cord is held: let go, the tap, the cord pulled again from the top.
    ntr::VehicleIntent w;
    w.whistle = w.whistle_pressed = true;
    t.step(w, rb, seq, look);
    w.whistle_pressed = false;
    int x, y;
    for (int i = 0; i < 20; i++) seq.step(x, y), t.step(w, rb, seq, look);
    ntr::VehicleIntent wf = w;
    wf.fire_pressed = wf.fire = wf.aim_valid = true, wf.aim_x = 60, wf.aim_y = 90;
    t.step(wf, rb, seq, look);
    bool lifted = false, tapped = false, repulled = false;
    for (int i = 0; i < 40; i++) {
        const bool on = seq.step(x, y);
        if (!on && !tapped) lifted = true;
        if (on && x == 60 && y == 90) {
            CHECK(lifted);
            tapped = true;
        }
        if (on && tapped && x == kCordX && y == kCordTopY) repulled = true;
        t.step(w, rb, seq, look);
    }
    CHECK(tapped && repulled);
}

// The stylus is seen lifted between any two gestures (the game looks every other frame): the lever let go before the
// cord is pulled again, or before the view's touch, else the lever goes along to it.
static void test_lift() {
    for (const bool view : {false, true}) {
        Train t;
        ntr::TouchSeq seq;
        ntr::TouchPoint look;
        Readback rb;
        rb.valid = true, rb.gear = kSlow;
        ntr::VehicleIntent in;
        in.whistle = !view, in.cam_dx = view ? 1.0f : 0.0f;
        int last = -1, up = 0, changes = 0;
        for (int i = 0; i < 120; i++) {
            in.gear_step = i == 40 ? 1 : 0;
            in.whistle_pressed = !view && i == 0;
            int x = 0, y = 0;
            bool on = seq.step(x, y);  // (as the game's frame does: what was queued plays, then this step's view)
            t.step(in, rb, seq, look);
            if (!on && look.on) on = true, x = look.x, y = look.y;
            if (on && x == kLeverX && y == kNotchDragY[kFast]) rb.gear = kFast;
            if (on && last >= 0 && x != last) {
                changes++;
                CHECK(up >= kLiftFrames);
            }
            if (on) last = x, up = 0;
            else up++;
        }
        CHECK(changes == 2 && rb.gear == kFast);  // (to the lever, and back)
    }
}

// The view: the stronger way of the stick to that edge; nothing while a gesture runs; a gesture after it lifts first.
static void test_look() {
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    const Readback rb;
    ntr::VehicleIntent c;
    c.cam_dx = -3, c.cam_dy = 1;
    for (int i = 0; i < kLookStart; i++) t.step(c, rb, seq, look);  // (asked a few frames running: then it touches)
    CHECK(look.on && look.x == kLookLeft[0] && look.y == kLookLeft[1]);
    c.cam_dx = 0.1f, c.cam_dy = 4;
    t.step(c, rb, seq, look);
    CHECK(look.on && look.x == kLookDown[0] && look.y == kLookDown[1]);
    c.cam_dy = 0.2f;  // (let go early: the touch stays down for its minimum, at the last point)
    t.step(c, rb, seq, look);
    CHECK(look.on && look.x == kLookDown[0] && look.y == kLookDown[1]);
    for (int i = 0; i < kLookMinHold; i++) t.step(c, rb, seq, look);
    CHECK(!look.on);
    c.cam_dy = -2, c.gear_step = 1;
    t.step(c, rb, seq, look);  // (the drag queued first: no view this frame)
    CHECK(!look.on && seq.busy());
    ntr::TouchSeq s2;
    Train u;
    ntr::VehicleIntent l;
    l.cam_dx = 5;
    for (int i = 0; i < kLookStart; i++) u.step(l, rb, s2, look);
    CHECK(look.on);
    u.step(gear(+1), rb, s2, look);
    int x, y;
    for (int i = 0; i < kLiftFrames; i++) CHECK(!s2.step(x, y));  // (lifted first)
    CHECK(s2.step(x, y) && x == kLeverX);
}

// The ship's tap guard, ported: a right-stick flick at the corner must not deliver the game's tap (a shot).
// A blip shorter than kLookStart never touches at all, and a touch that does start is held to kLookMinHold
// even if the stick is let go at once, so it reads as the view's drag, never a tap.
static void test_look_tap_guard() {
    const Readback rb;
    for (const int blip : {1, kLookStart - 1}) {
        Train t;
        ntr::TouchSeq seq;
        ntr::TouchPoint look;
        ntr::VehicleIntent c;
        c.cam_dx = 3;  // (a flick to the right corner)
        for (int i = 0; i < blip; i++) {
            t.step(c, rb, seq, look);
            CHECK(!look.on);
        }
        c.cam_dx = 0;  // let go at once: nothing ever touched, so no tap was delivered
        for (int i = 0; i < kLookMinHold + 2; i++) {
            t.step(c, rb, seq, look);
            CHECK(!look.on);
        }
    }
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    ntr::VehicleIntent c;
    c.cam_dx = 3;
    for (int i = 0; i < kLookStart; i++) t.step(c, rb, seq, look);
    CHECK(look.on && look.x == kLookRight[0] && look.y == kLookRight[1]);
    c.cam_dx = 0;  // (let go the moment it touched: held to the minimum all the same)
    int held = 1;
    for (int i = 0; i < kLookMinHold; i++) {
        t.step(c, rb, seq, look);
        if (look.on) {
            held++;
            CHECK(look.x == kLookRight[0] && look.y == kLookRight[1]);
        }
    }
    CHECK(held == kLookMinHold);
    t.step(c, rb, seq, look);
    CHECK(!look.on);
}

// The view's left and right: the bottom corners, below the lever's box (drawn to y 156 at its edge) and its
// handle's travel (the notches end at y 133), above the Route and Menu buttons (y 182), in a save of either
// hand. A held look there never starts on the handle, as it did at the old mid height on the lever's own
// side. The points are the same in both hands: the view turns toward the edge touched, so they do not
// mirror with the controls the game moves.
static void test_look_clear_of_lever() {
    const Readback rb;
    for (int hand = 0; hand < 2; hand++) {
        Train t;
        t.options().left_handed = hand != 0;
        ntr::TouchSeq seq;
        ntr::TouchPoint look;
        ntr::VehicleIntent c;
        c.cam_dx = -3;
        for (int i = 0; i < kLookStart; i++) t.step(c, rb, seq, look);
        CHECK(look.on && look.x == 4 && look.y == 165);
        c.cam_dx = 3;
        t.step(c, rb, seq, look);
        CHECK(look.on && look.x == 252 && look.y == 165);
    }
    CHECK(kLookLeft[1] == kLookRight[1] && kLookLeft[1] > kNotchY[kReverse]);
}

// Reading the game: the train's pointer and the controller's signature, else nothing.
static void test_read() {
    const Addresses a = addresses_for("BKIE", 0);
    CHECK(a.train_ptr == 0x0213F558 && a.ctrl_offset == 0x80);
    CHECK(addresses_for("BKIP", 0).train_ptr == 0 && addresses_for("BKIP", 1).train_ptr == 0);
    std::map<uint32_t, uint32_t> mem;
    auto peek = [&](uint32_t addr) { return mem.count(addr) ? mem[addr] : 0u; };
    CHECK(!read(a, peek).valid);
    const uint32_t c = 0x022C9DAC;
    mem[a.train_ptr] = c - 0x80;
    CHECK(!read(a, peek).valid);  // (no signature)
    mem[c + 0x0C] = c + 0x10;
    mem[c + 0x1FC] = kSlow;
    mem[c + 0x354] = 0x00000001;
    mem[c + 0x338] = 12;
    Readback r = read(a, peek);
    CHECK(r.valid && r.gear == kSlow && r.switch_shown && r.whistling);
    mem[c + 0x1FC] = 7;
    CHECK(!read(a, peek).valid);
    mem[c + 0x1FC] = kFast;
    mem[a.train_ptr] = 0xE8BD8010;  // (on foot: the overlay's place holds code)
    CHECK(!read(a, peek).valid);
    CHECK(!read(Addresses{}, peek).valid);
}


// Route/Menu latch, a toot pressed during a drag is not lost, gear preempts a held whistle and it re-pulls,
// and a real touch down lifts before a gesture grabs.
static void test_overhaul() {
    Train t; ntr::TouchSeq seq; ntr::TouchPoint look; const Readback rb;
    ntr::VehicleIntent r; r.map_pressed = true;
    t.step(r, rb, seq, look); Played p = play(seq);
    CHECK(p.first.x == kRouteX && p.first.y == kRouteY);
    ntr::VehicleIntent m; m.menu_pressed = true;
    t.step(m, rb, seq, look); p = play(seq);
    CHECK(p.first.x == kMenuX && p.first.y == kMenuY);
    // Whistle tap during a gear drag: toot after.
    t.step(gear(+1), rb, seq, look);
    ntr::VehicleIntent w; w.whistle_pressed = true;
    t.step(w, rb, seq, look);
    while (seq.busy()) { int x,y; seq.step(x,y); }
    t.step(none(), rb, seq, look);
    CHECK(seq.busy()); p = play(seq); CHECK(p.first.x == kCordX);
    // Held whistle, then gear: cord let go, lever moves, cord re-pulls while held.
    Train u; ntr::TouchSeq s2;
    ntr::VehicleIntent h; h.whistle = h.whistle_pressed = true;
    u.step(h, rb, s2, look); h.whistle_pressed = false;
    for (int i=0;i<20;i++){int x,y;s2.step(x,y);u.step(h,rb,s2,look);}
    ntr::VehicleIntent hg=h; hg.gear_step=1; u.step(hg,rb,s2,look);
    bool lever=false, repull=false;
    for (int i=0;i<60;i++){int x,y; bool on=s2.step(x,y); if(on&&x==kLeverX)lever=true; if(on&&lever&&x==kCordX&&y==kCordTopY)repull=true; u.step(h,rb,s2,look);}
    CHECK(lever && repull && u.gear()==kSlow);
    // Real finger down: lifted first.
    Train v; ntr::TouchSeq s3; ntr::VehicleIntent g=gear(+1); g.touch_down=true;
    v.step(g,rb,s3,look); int x,y; for (int i=0;i<kLiftFrames;i++) CHECK(!s3.step(x,y)); CHECK(s3.step(x,y)&&x==kLeverX);
    // HUD: current never the wish, pending separate.
    Train q; ntr::TouchSeq s4; Readback ok; ok.valid=true; ok.gear=kStop;
    q.step(gear(+1),ok,s4,look); CHECK(q.hud().valid && q.hud().gear==0 && q.hud().target_gear==1);
}

// A left-handed save: lever, cord and Menu drawn on the left, Route on the right (the captured S25 layout:
// lever box at the left edge in its band, timer above it on the right). Every assist mirrors; the switch stays.
static void test_left_handed() {
    auto obj=[](float x0,float y0,float x1,float y1){ntr::ObjRect o;o.x0=x0;o.y0=y0;o.x1=x1;o.y1=y1;return o;};
    CHECK(controls_side({obj(0,72,32,156),obj(0,104,48,128),obj(176,4,256,36),obj(96,156,160,180)})==-1);
    CHECK(controls_side({obj(224,72,256,156),obj(208,104,256,128),obj(0,4,80,36)})==1);
    CHECK(controls_side({})==0);
    CHECK(controls_side({obj(96,156,160,180)})==0);
    // (the lever's own sprites as the game places them, either hand)
    const std::vector<ntr::ObjRect> right{obj(229,64,261,128),obj(229,128,261,160),obj(210,86,242,118)}, left{obj(-4,64,28,128),obj(-4,128,28,160)};
    CHECK(lever_shown(right,false) && lever_shown(left,true) && !lever_shown(right,true) && !lever_shown(left,false));
    CHECK(!lever_shown({},false) && !lever_shown({obj(96,156,160,180)},false));
    // (a rabbit's field: the round frame's corners, the clock's frame - no lever; the Collection's pictures - neither)
    const std::vector<ntr::ObjRect> rabbit{obj(144,154,176,186),obj(80,154,112,186),obj(194,130,258,194),obj(194,-2,258,62),obj(-2,130,62,194),obj(-2,-2,62,62)};
    const std::vector<ntr::ObjRect> pages{obj(203,63,235,95),obj(235,63,251,95),obj(203,95,235,103),obj(212,63,276,95),obj(229,43,245,59)};
    CHECK(!lever_shown(rabbit,false) && !lever_shown(rabbit,true) && rabbit_clock_shown(rabbit));
    CHECK(!lever_shown(pages,false) && !rabbit_clock_shown(pages) && !rabbit_clock_shown(right) && !rabbit_clock_shown({}));
    Train t; t.options().left_handed=true; ntr::TouchSeq seq; ntr::TouchPoint look; const Readback rb;
    ntr::VehicleIntent th; th.throttle=kFast; t.step(th,rb,seq,look); Played p=play(seq);
    CHECK(p.first.x==255-kLeverX && p.first.y==kNotchY[kStop] && p.last.y==kNotchDragY[kFast]);
    ntr::VehicleIntent w; w.whistle_pressed=true; t.step(w,rb,seq,look); p=play(seq);
    CHECK(p.first.x==255-kCordX && p.first.y==kCordTopY && p.last.y==kCordPulledY);
    ntr::VehicleIntent r; r.map_pressed=true; t.step(r,rb,seq,look); p=play(seq);
    CHECK(p.first.x==255-kRouteX && p.first.y==kRouteY);
    ntr::VehicleIntent m; m.menu_pressed=true; t.step(m,rb,seq,look); p=play(seq);
    CHECK(p.first.x==255-kMenuX && p.first.y==kMenuY);
    t.step(sw(+1),rb,seq,look); p=play(seq);
    CHECK(p.first.x==kSwitchLeftX && p.last.x==kSwitchRightX);
}

static void test_route_and_fire_latch() {
    // Route (map_pressed) pressed during a gear drag is latched and fires once the lever finishes.
    Train t;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    const Readback rb;
    t.step(gear(+1), rb, seq, look);
    ntr::VehicleIntent r;
    r.map_pressed = true;
    t.step(r, rb, seq, look);
    while (seq.busy()) { int x, y; seq.step(x, y); }
    t.step(none(), rb, seq, look);
    CHECK(seq.busy());
    Played p = play(seq);
    CHECK(p.first.x == kRouteX && p.first.y == kRouteY);

    // Route pressed while whistle is held preempts the whistle and taps Route.
    ntr::VehicleIntent w;
    w.whistle = w.whistle_pressed = true;
    t.step(w, rb, seq, look);
    w.whistle_pressed = false;
    for (int i = 0; i < 15; i++) { int x, y; seq.step(x, y); t.step(w, rb, seq, look); }
    ntr::VehicleIntent wr = w;
    wr.map_pressed = true;
    t.step(wr, rb, seq, look);
    bool route_tapped = false;
    for (int i = 0; i < 30; i++) {
        int x, y;
        if (seq.step(x, y) && x == kRouteX && y == kRouteY) route_tapped = true;
        t.step(none(), rb, seq, look);
    }
    CHECK(route_tapped);

    // Fire (fire_pressed + aim_valid) fires directly at the CannonAim point without pointer_.
    ntr::VehicleIntent f;
    f.fire_pressed = f.fire = f.aim_valid = true;
    f.aim_x = 128, f.aim_y = 80;
    t.step(f, rb, seq, look);
    p = play(seq);
    CHECK(p.first.x == 128 && p.first.y == 80 && p.frames == 3);
}

// The mouse on the game's own controls is the stylus: every point the module itself taps is on one, both ways round.
// The bottom buttons take a tap from y 165 or 166.
static void test_bottom_row() { CHECK(st::train::control_at(16, 165, false, false) && !st::train::control_at(16, 162, false, false)); }

// A shot is no press of the lever, the cord, the switch, Route or Menu, wherever the crosshair is.
static void test_shot_off_controls() {
    for (const bool left : {false, true})
        for (const bool shown : {false, true}) {
            const auto control = [&](int x, int y) { return st::train::control_at(x, y, left, shown); };
            for (int extra : {0, 43, 96})
                for (int y = 0; y < 192; y += 3)
                    for (int x = -extra; x <= 255 + extra; x += 3) {
                        int tx, ty;
                        ntr::edge_safe_touch(128, 120, float(x), float(y), tx, ty);
                        const int bx = tx, by = ty;
                        ntr::shot_clear_of(128, 120, control, tx, ty);
                        CHECK(!control(tx, ty) && tx >= 16 && tx <= 239 && ty >= 12);
                        CHECK(control(bx, by) || (tx == bx && ty == by));
                    }
        }
}

static void test_control_at() {
    for (const bool left : {false, true}) {
        const auto at = [&](int x, int y, bool sw = false) { return control_at(left ? 255 - x : x, y, left, sw); };
        for (int y : kNotchY) CHECK(at(kLeverX, y) && at(209, y) && at(253, y));  // (all of the lever the game takes)
        CHECK(!at(208, kNotchY[1]) && !at(206, kNotchY[1]));  // (beside the lever is the cannon's now, not a grab)
        CHECK(at(222, 40) && at(246, 40) && !at(221, 40) && !at(247, 40));  // (the cord, exactly where the game takes it)
        CHECK(at(kCordX, kCordTopY) && at(kCordX, kCordPulledY) && at(kRouteX, kRouteY) && at(kMenuX, kMenuY));
        CHECK(at(kSwitchLeftX, kSwitchY, true) && at(kSwitchRightX, kSwitchY, true) && !at(kSwitchLeftX, kSwitchY));
        for (int y : {170, 180, 191}) CHECK(!at(34, y) && !at(128, y) && !at(198, y) && at(33, y) && at(200, y));  // (Route | view | Menu)
        CHECK(!at(128, 80) && !at(20, 100) && !at(20, 40));  // (the view, the other side's too)
    }
    CHECK(!control_at(270, 100, false, true) && !control_at(-20, 180, false, true));  // (the widescreen margins)
}

// The mouse over every pixel of every picture shape, either hand, as the main loop does it: the crosshair is where the
// mouse is; a click works a control where one is drawn and fires anywhere else; Fire always fires; no shot is on a control.
static void test_mouse_grid() {
    long shots = 0, presses = 0;
    for (const int extra : {0, 26, 43, 96, 179, 213, 320})  // (4:3, 16:10, 16:9, 21:9, then 32:9 and the Both layout's)
        for (const bool left : {false, true})
            for (const bool fork : {false, true}) {
                const auto control = [&](int x, int y) { return st::train::control_at(x, y, left, fork); };
                // (the pieces moved out to the picture's edges, as the renderer gives them)
                std::vector<ntr::HudMove> moves;
                if (extra) {
                    moves = {{0, 168, 32, 192, -extra}, {202, 168, 256, 192, extra}, {209, 72, 256, 160, extra}, {222, 0, 247, 72, extra}};
                    if (left) for (ntr::HudMove& m : moves) m = {256 - m.x1, m.y0, 256 - m.x0, m.y1, -m.dx};
                }
                ntr::CannonAim aim;
                ntr::CannonMouse mouse;
                ntr::CannonRaw r;
                r.active = true, r.wide_extra = extra;
                for (int y = 0; y < 192; y += 1)
                    for (int x = -extra; x <= 255 + extra; x += 1) {
                        const bool at = ntr::control_shown_at(x, y, moves.data(), int(moves.size()), control);
                        const auto frame = [&](bool click, bool fire, ntr::VehicleRaw& v) {
                            mouse.update(click, true, true, at);
                            r.mouse_valid = mouse.aims(), r.mouse_left = mouse.fires(), r.mouse_x = float(x), r.mouse_y = float(y);
                            r.fire_held = fire;
                            return ntr::cannon_frame(aim, r, v, control);
                        };
                        ntr::VehicleRaw idle, click, up, fire;
                        const ntr::CannonOut o = frame(false, false, idle);
                        CHECK(o.shown && o.x == float(x) && o.y == float(y) && !idle.aim_valid);
                        frame(true, false, click), frame(false, false, up), frame(false, true, fire);
                        CHECK(click.aim_valid == !at && (!at || mouse.aims()));
                        CHECK(fire.aim_valid && !control(int(fire.aim_x), int(fire.aim_y)));
                        CHECK(at || !control(int(click.aim_x), int(click.aim_y)));
                        // (a control is only ever where its picture is: in the wide picture never at its old place)
                        for (const ntr::HudMove& m : moves)
                            if (at && std::abs(m.dx) >= 60) CHECK(!(x >= m.x0 && x < m.x1 && y >= m.y0 && y < m.y1));
                        (at ? presses : shots)++;
                    }
            }
    CHECK(shots > presses && presses > 0);
}

// The speeds (the "Train speed" setting, the boosts): Normal is what v0.2.9 drove at, 1st gear never goes past the speed
// limit signs' 143, each setting is faster than the one before, a boost is the same at every setting and always the fastest.
static void test_speeds() {
    using st::train::Boost, st::train::Speeds, st::train::speeds;
    CHECK(speeds(false, Boost::None, 0) == st::train::kGameSpeeds);
    CHECK(speeds(true, Boost::None, 0) == (Speeds{-215, 72, 115, 50, 289, 30, 18}));
    CHECK(speeds(true, Boost::One, 0) == (Speeds{-572, 100, 772, 80, 772, 80, 18}));
    CHECK(speeds(true, Boost::Both, 0) == (Speeds{-572, 100, 772, 80, 1544, 160, 18}));
    CHECK(speeds(false, Boost::One, 0) == st::train::kGameSpeeds);  // (no boost without Button actions)
    CHECK(speeds(true, Boost::None, 1).fast == 433 && speeds(true, Boost::None, 2).fast == 578);
    CHECK(speeds(false, Boost::None, 1).fast == 289 && speeds(false, Boost::None, 2).fast == 386);
    CHECK(speeds(true, Boost::None, 2).reverse == -430 && speeds(true, Boost::None, 2).decel == 72);
    CHECK(speeds(true, Boost::None, 0).emergency == 50 && speeds(true, Boost::None, 2).emergency == 200);
    for (const bool play : {false, true})
        for (int s = 0; s < 3; s++) {
            const Speeds v = speeds(play, Boost::None, s), b = speeds(true, Boost::One, s);
            CHECK(v.slow == (s ? st::train::kSignLimit : 115) && v.slow < v.fast);
            if (s) {
                const Speeds under = speeds(play, Boost::None, s - 1);
                CHECK(v.fast > under.fast && v.reverse < under.reverse && v.slow >= under.slow);
            }
            CHECK(v.fast < b.fast && v.slow < b.slow && v.reverse > b.reverse && b == speeds(true, Boost::One, 0));
            const Speeds n = speeds(play, Boost::None, 0);  // (the way to a stop, speed squared over twice the brake: never much longer)
            CHECK(v.fast * v.fast / v.decel <= n.fast * n.fast / n.decel * 102 / 100);
            CHECK(v.fast * v.fast / v.emergency <= n.fast * n.fast / n.emergency * 102 / 100);
        }
}

// The boost's name: beside the lever between its two ends, with its word, only in a gear.
static void test_boost_hint() {
    ntr::VehicleHintKeys k;
    k.up = "RT", k.down = "LT", k.act = "X", k.map = "Y", k.menu = "+", k.left = "<", k.right = ">";
    CHECK(st::train::hint_spots(k, false, true, true).count == 7);  // (nothing bound to it)
    k.boost = "LB", k.boost_word = "Boost";
    CHECK(st::train::hint_spots(k, false, true, false).count == 7);
    for (const bool left : {false, true}) {
        const ntr::VehicleHintSpots s = st::train::hint_spots(k, left, true, true);
        CHECK(s.count == 8);
        int words = 0;
        for (int i = 0; i < s.count; i++) {
            if (!s.at[i].word) continue;
            words++;
            CHECK(*s.at[i].key == "LB" && *s.at[i].word == "Boost" && s.at[i].side == (left ? 1 : -1));
            CHECK(s.at[i].y - s.at[0].y > ntr::kVehicleHintHeight && s.at[1].y - s.at[i].y > ntr::kVehicleHintHeight);
        }
        CHECK(words == 1);
    }
}

int main() {
    test_speeds();
    test_boost_hint();
    test_mouse_grid();
    test_control_at();
    test_shot_off_controls();
    test_bottom_row();
    test_gear_steps();
    test_gear_quick_presses();
    test_reverse_detent();
    test_gear_readback();
    test_switch_queue();
    test_whistle();
    test_whistle_full();
    test_lift();
    test_tap();
    test_look();
    test_look_tap_guard();
    test_look_clear_of_lever();
    test_read();
    test_overhaul();
    test_left_handed();
    test_route_and_fire_latch();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("train: all checks passed\n");
    return 0;
}
