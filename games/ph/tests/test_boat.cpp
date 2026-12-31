// The ship's controls (frontend/src/ph_boat.cpp): the Go / Stop lever read back from the sprite buffer and flipped
// only when it shows the other way, the jump, the chart, the cannon, the view, and the mode at sea.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <utility>
#include <vector>

#include "cannon_aim.hpp"
#include "layout.hpp"
#include "ph_boat.hpp"
#include "ph_freecam.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ph::boat;

namespace {
ntr::VehicleIntent none() { return {}; }
ntr::VehicleIntent go_stop(int step) {
    ntr::VehicleIntent i;
    i.gear_step = step;
    return i;
}
struct Played {
    ntr::TouchPoint first, last;
    int taps = 0, frames = 0;
};
// Plays the sequence out, one step a frame: its first and last touch, and how many separate touches.
Played play(ntr::TouchSeq& seq) {
    Played p;
    int x = 0, y = 0;
    bool was = false;
    while (seq.busy()) {
        const bool on = seq.step(x, y);
        const ntr::TouchPoint t{on, x, y};
        if (on && !p.first.on) p.first = t;
        if (on) p.last = t;
        if (on && !was) p.taps++;
        was = on;
        p.frames++;
    }
    return p;
}
void idle(Boat& b, ntr::TouchSeq& seq, const Readback& rb, int frames) {
    ntr::TouchPoint look;
    for (int i = 0; i < frames; i++) {
        int x, y;
        seq.step(x, y);
        b.step(none(), rb, seq, look);
    }
}
Readback lever(bool going) {
    Readback r;
    r.valid = r.lever = true;
    r.going = going;
    return r;
}
}  // namespace

// The lever is tapped only when it shows the other way: Go while going does nothing, Stop taps it once.
static void test_lever() {
    Boat b;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    b.step(go_stop(+1), lever(true), seq, look);
    CHECK(!seq.busy());
    CHECK(b.wanted() == -1 && b.going());
    b.step(go_stop(-1), lever(true), seq, look);
    const Played p = play(seq);
    CHECK(p.taps == 1 && p.first.x == kLeverX && p.first.y == kLeverStopY);
    // The game shows Stop: nothing more.
    idle(b, seq, lever(false), kLeverSettle + 5);
    CHECK(!seq.busy() && !b.going() && b.wanted() == -1);
    CHECK(b.hud().gear == 0);
    // Go: one tap on the Go half.
    b.step(go_stop(+1), lever(false), seq, look);
    const Played g = play(seq);
    CHECK(g.taps == 1 && g.first.y == kLeverGoY);
}

// The lever did not move (a scene took the tap): tried twice, then left to the player.
static void test_lever_gives_up() {
    Boat b;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    b.step(go_stop(+1), lever(false), seq, look);
    int taps = play(seq).taps;
    for (int i = 0; i < 4 * kLeverSettle; i++) {
        int x, y;
        seq.step(x, y);
        b.step(none(), lever(false), seq, look);
        taps += play(seq).taps;
    }
    CHECK(taps == 2);
    CHECK(b.wanted() == -1);
}

// Not read (another release): each press is one tap, taken as made.
static void test_no_readback() {
    Boat b;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    const Readback rb;  // (not valid)
    b.step(go_stop(+1), rb, seq, look);
    CHECK(play(seq).taps == 1 && b.going());
    idle(b, seq, rb, kLeverSettle);
    b.step(go_stop(+1), rb, seq, look);  // (asked again: tapped again, nothing to read)
    CHECK(play(seq).taps == 1);
}

// No lever on the screen (the chart, a scene): Go and Stop wait for nothing, they are dropped.
static void test_no_lever() {
    Boat b;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    Readback rb;
    rb.valid = true;
    b.step(go_stop(+1), rb, seq, look);
    CHECK(!seq.busy() && b.wanted() == -1);
}

static void test_jump_chart() {
    Boat b;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    ntr::VehicleIntent j;
    j.jump = j.jump_pressed = true;
    b.step(j, lever(true), seq, look);
    Played p = play(seq);
    CHECK(p.taps == 1 && p.first.x == kJumpX && p.first.y == kJumpY);
    ntr::VehicleIntent m;
    m.map = m.map_pressed = true;
    b.step(m, lever(true), seq, look);
    p = play(seq);
    CHECK(p.taps == 1 && p.first.x == kRouteX && p.first.y == kRouteY);
}

// The cannon: a view tap is tapped where it was; the Fire button shoots ahead, again every kFireGap frames while held.
static void test_fire() {
    Boat b;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    ntr::VehicleIntent t;
    t.fire = t.fire_pressed = t.aim_valid = true;
    t.aim_x = 40, t.aim_y = 70;
    b.step(t, lever(true), seq, look);
    CHECK(b.fired());  // (the rumble's pulse)
    Played p = play(seq);
    CHECK(p.taps == 1 && p.first.x == 40 && p.first.y == 70);
    b.step(ntr::VehicleIntent{}, lever(true), seq, look);
    CHECK(!b.fired());

    Boat f;
    ntr::VehicleIntent held;
    held.fire = true;
    int shots = 0;
    for (int i = 0; i < 3 * kFireGap; i++) {
        held.fire_pressed = i == 0;
        int x, y;
        seq.step(x, y);
        f.step(held, lever(true), seq, look);
        if (seq.busy() && seq.frames_left() == 3) {  // (a new tap queued this frame: 2 down, 1 up)
            shots++;
            CHECK(play(seq).first.x == kAheadX);
        }
    }
    CHECK(shots == 3);
}

// The view: a touch held at the edge the stick points to, the stronger way, once the stick has asked kLookStart
// frames running; once down it stays kLookMinHold frames (never a tap); none while a tap plays.
static void test_look() {
    Boat b;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    ntr::VehicleIntent v;
    v.cam_dx = -3;
    for (int i = 1; i < kLookStart; i++) {
        b.step(v, lever(true), seq, look);
        CHECK(!look.on);  // (not yet: a blip of drift must not touch)
    }
    b.step(v, lever(true), seq, look);
    CHECK(look.on && look.x == kLookLeft[0] && look.y == kLookLeft[1]);
    v.cam_dx = 1, v.cam_dy = 4;
    b.step(v, lever(true), seq, look);
    CHECK(look.on && look.x == kLookDown[0] && look.y == kLookDown[1]);
    // Let go early: held on where it was until kLookMinHold, then up.
    v.cam_dx = 0.2f, v.cam_dy = 0;
    int held = 0;
    for (int i = 0; i < kLookMinHold + 2; i++) {
        b.step(v, lever(true), seq, look);
        if (look.on) {
            held++;
            CHECK(look.x == kLookDown[0] && look.y == kLookDown[1]);
        }
    }
    CHECK(held == kLookMinHold - 2);
    CHECK(!look.on);
    // Drift: the stick over the line now and then, never kLookStart frames running - no touch at all.
    for (int i = 0; i < 60; i++) {
        v.cam_dx = (i % kLookStart == 0) ? 0.0f : -0.8f;
        b.step(v, lever(true), seq, look);
        CHECK(!look.on);
    }
    // Looking, then a jump: the view's touch is lifted first, so the jump is a tap of its own.
    v.cam_dx = 5;
    for (int i = 0; i < kLookStart; i++) b.step(v, lever(true), seq, look);
    CHECK(look.on);
    ntr::VehicleIntent j;
    j.jump = j.jump_pressed = true;
    b.step(j, lever(true), seq, look);
    int x, y;
    CHECK(seq.busy() && !seq.step(x, y));  // (up first)
    CHECK(!look.on);
    // "Invert sea camera": the stick's sideways turn goes the other way; up and down stay.
    Boat inv;
    ntr::TouchSeq seq2;
    inv.set_invert_view(true);
    v = {};
    v.cam_dx = -3;  // (held kLookStart frames: a shorter push is taken for drift)
    for (int i = 0; i < kLookStart; i++) inv.step(v, lever(true), seq2, look);
    CHECK(look.on && look.x == kLookRight[0] && look.y == kLookRight[1]);
    v.cam_dx = 0, v.cam_dy = 3;
    inv.step(v, lever(true), seq2, look);
    CHECK(look.on && look.x == kLookDown[0] && look.y == kLookDown[1]);
}

// The sprite buffer as measured: the lit half at x 222, palette 8 (Go) or 9 (Stop).
static void test_read() {
    const Addresses a = addresses_for(ph::Release::Usa, 0);
    CHECK(a.oam_lo && a.oam_hi > a.oam_lo);
    CHECK(addresses_for(ph::Release::Europe, 0).oam_lo == a.oam_lo && addresses_for(ph::Release::Europe, 0).oam_hi == a.oam_hi);
    CHECK(!addresses_for(ph::Release::Unknown, 0).oam_lo);
    std::map<uint32_t, uint32_t> mem;
    const auto peek = [&](uint32_t p) { auto it = mem.find(p); return it == mem.end() ? 0u : it->second; };
    // (Korea: as read from states at sea, Go and Stop)
    const Addresses korea = addresses_for(ph::Release::Korea, 0);
    CHECK(korea.known() && read(korea, peek).valid && !read(korea, peek).lever);
    mem[0x02064AC8] = 0x40DE4067, mem[0x02064ACC] = 0x80FA;
    CHECK(read(korea, peek).lever && read(korea, peek).going && !read(a, peek).lever);
    mem[0x02064AC8] = 0x80DE406F, mem[0x02064ACC] = 0x90FE;
    CHECK(read(korea, peek).lever && !read(korea, peek).going);
    mem.clear();
    // (the unlit buttons, palette 7, as in the states)
    mem[0x02063F5C] = 0x40DE4067, mem[0x02063F60] = 0x70FA;
    Readback r = read(a, peek);
    CHECK(r.valid && !r.lever);
    mem[0x02063F9C] = 0x40DE4067, mem[0x02063FA0] = 0x80FA;  // Go lit (going)
    r = read(a, peek);
    CHECK(r.lever && r.going);
    mem[0x02063F9C] = 0x80DE406F, mem[0x02063FA0] = 0x90FE;  // Stop lit
    r = read(a, peek);
    CHECK(r.lever && !r.going);
    mem[0x02063FA0] = 0x90FE;
    mem[0x02063F9C] = 0x80DE426F;  // (hidden)
    CHECK(!read(a, peek).lever);
    CHECK(!read({}, peek).valid);
}

// The game's Hand Setting on Left-handed: the lever at the left edge, as read from a state at sea.
static void test_left_handed() {
    const Addresses a = addresses_for(ph::Release::Usa, 0);
    std::map<uint32_t, uint32_t> mem;
    const auto peek = [&](uint32_t p) { auto it = mem.find(p); return it == mem.end() ? 0u : it->second; };
    mem[0x02063F5C] = 0x40024067, mem[0x02063F60] = 0x70FA;  // (unlit)
    mem[0x02063F64] = 0x70064066, mem[0x02063F68] = 0x9124;  // (its frame, x 6)
    mem[0x02063F6C] = 0x00020057, mem[0x02063F70] = 0x8106;  // (a square sprite passing there)
    CHECK(!read(a, peek).lever);
    mem[0x02063F9C] = 0x80024057, mem[0x02063FA0] = 0x8106;  // Go lit
    Readback r = read(a, peek);
    CHECK(r.lever && r.going && r.left);
    mem[0x02063F9C] = 0x8002406F, mem[0x02063FA0] = 0x90FE;  // Stop lit
    r = read(a, peek);
    CHECK(r.lever && !r.going && r.left);

    Boat b;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    b.step(go_stop(+1), r, seq, look);
    const Played p = play(seq);
    CHECK(p.taps == 1 && p.first.x == kLeverLeftX && p.first.y == kLeverGoY);

    CHECK(control_at(kLeverLeftX, kLeverGoY, true, true) && control_at(kLeverLeftX, kLeverStopY, true, true));
    CHECK(!control_at(kLeverX, kLeverGoY, true, true) && !control_at(kLeverLeftX, kLeverGoY, true));
    CHECK(!control_at(kLeverLeftX, kLeverGoY, false, true) && !control_at(-10, kLeverGoY, true, true));

    // (the save's own setting, the lever shown or not: as read from the same save loaded both ways)
    CHECK(!left_handed(a, peek) && !left_handed({}, peek) && !left_handed(a, {}));
    mem[0x020EC6F4] = 0x00400000;
    CHECK(!left_handed(a, peek));
    mem[0x020EC6F4] = 0x00000100, mem[0x020EC6F8] = 1;  // (its neighbours)
    CHECK(!left_handed(a, peek));
    mem[0x020EC6F4] = 0x40010100;
    CHECK(left_handed(a, peek) && !left_handed(addresses_for(ph::Release::Europe, 0), peek));
    mem[0x020EC754] = 0x40010100;
    CHECK(left_handed(addresses_for(ph::Release::Europe, 0), peek) && !left_handed(addresses_for(ph::Release::Unknown, 0), peek));
    CHECK(!left_handed(addresses_for(ph::Release::Korea, 0), peek));
    mem[0x020ED640] = 0x06010001;
    CHECK(left_handed(addresses_for(ph::Release::Korea, 0), peek));
}

static ntr::ObjRect obj(float x, float y, float w, float h, int pal, uint16_t a2) {
    ntr::ObjRect o;
    o.x0 = x, o.y0 = y, o.x1 = x + w, o.y1 = y + h, o.palette = pal, o.a2 = a2;
    return o;
}

static void test_deck_from_screen() {
    // (the deck, no route: Menu bottom left and its edge)
    CHECK(deck_from_screen({obj(0, 168, 32, 16, 3, 0x3013), obj(32, 168, 8, 16, 3, 0x301B)}) == 1);
    CHECK(deck_from_screen({obj(-3, 168, 32, 16, 5, 0x5013)}) == 1);  // (the Menu bar sliding open over it)
    CHECK(deck_from_screen({obj(222, 87, 16, 16, 8, 0x810C)}) == 1);  // (the lever, Go)
    CHECK(deck_from_screen({obj(2, 87, 32, 16, 8, 0x8106)}) == 1);  // (left-handed)
    CHECK(deck_from_screen({obj(2, 87, 16, 16, 8, 0x8106)}) == 0);
    // (the slate: the Sea Chart button bottom right, nothing at the left)
    CHECK(deck_from_screen({obj(245, 175, 8, 16, 8, 0x810C), obj(213, 159, 32, 32, 8, 0x810E)}) == 0);
    CHECK(deck_from_screen({obj(0, 168, 32, 16, 3, 0x3014)}) == 0);  // (another picture there)
    CHECK(deck_from_screen({}) == 0);  // (a fade: nothing shown)
    // The Cannon Game: no Menu, no lever; its Jump button, lit or not. The timer's board alone is the talk before.
    const ntr::ObjRect board = obj(118, -3, 32, 32, 1, 0x1105), jump = obj(127, 176, 32, 16, 7, 0x7889),
                       mirrored = obj(96, 176, 32, 16, 7, 0x7889), lit = obj(135, 176, 16, 16, 11, 0xB893);
    CHECK(jump_shown({board, jump, mirrored}) && jump_shown({board, lit, jump, mirrored}));
    CHECK(deck_from_screen({board, jump, mirrored}) == 0);
    CHECK(!route_shown({board, jump, mirrored}) && !route_shown({}) && route_shown({jump, obj(208, 168, 32, 16, 3, 0x3020)}));
    CHECK(!jump_shown({board}) && !jump_shown({}) && !jump_shown({obj(127, 176, 32, 16, 7, 0x788A)}));
}

static void test_mode() {
    Readback r = lever(true);
    CHECK(mode(0, r) == ntr::VehicleMode::Boat);
    CHECK(mode(51, r) == ntr::VehicleMode::Boat);  // (the lever wherever it is shown)
    r.lever = false;
    CHECK(mode(0, r) == ntr::VehicleMode::Map);    // (the chart, a scene, the Ghost Ship's wheel)
    CHECK(mode(0, r, 1) == ntr::VehicleMode::Boat);  // (no lever, no chart: the deck, no route)
    CHECK(mode(0, r, 0) == ntr::VehicleMode::Map);     // (the chart open)
    CHECK(mode(11, r) == ntr::VehicleMode::None);
    CHECK(mode(kShipBattle, r, 1) == ntr::VehicleMode::Boat);     // (the Ghost Ship fight: never a lever)
    CHECK(mode(kShipBattle, r, 0) == ntr::VehicleMode::None);     // (its scenes)
    CHECK(mode(kShipBattle, r) == ntr::VehicleMode::None);        // (not known yet)
    CHECK(mode(kCannonGame, r, 1) == ntr::VehicleMode::Boat);     // (the Cannon Game: never a lever either)
    CHECK(mode(kCannonGame, r, 0) == ntr::VehicleMode::None);     // (Salvatore's talk, the end)
    CHECK(mode(kCannonGame, r) == ntr::VehicleMode::None);
    CHECK(mode(2, r, 1) == ntr::VehicleMode::None);               // (fishing: not the ship's)
    const Readback none_read;
    CHECK(mode(0, none_read) == ntr::VehicleMode::Boat);
    CHECK(mode(kShipBattle, none_read) == ntr::VehicleMode::Boat);
    CHECK(mode(kShipBattle, none_read, 0) == ntr::VehicleMode::None);
    CHECK(mode(0, lever(true), 0) == ntr::VehicleMode::Map);   // (the slate over the deck, a route set)
    CHECK(mode(0, lever(true), -1) == ntr::VehicleMode::Boat);
    CHECK(mode(-1, none_read) == ntr::VehicleMode::None);
}

static void test_sight_tap() {
    int x = 0, y = 0;
    sight_tap(128, 125, 100, 60, x, y);  // inside the box: where it points
    CHECK(x == 100 && y == 60);
    sight_tap(128, 125, 0, 125, x, y);  // the left edge, level with the cannon: kept off the view's strip
    CHECK(x == kSightEdge && y == 125);
    sight_tap(128, 125, 255, 59, x, y);  // the right edge, ahead: along the same line, inside
    CHECK(x == 255 - kSightEdge && y > 59 && y < 125);
    CHECK(std::abs((x - 128) * (59 - 125) - (y - 125) * (255 - 128)) < 140);  // (same direction, within a pixel)
    sight_tap(128, 125, 128, 0, x, y);  // straight ahead at the top: just below the top strip
    CHECK(x == 128 && y == kSightTop);
    sight_tap(128, 125, -80, 70, x, y);  // widescreen, beside the DS's pixels: inside, same side
    CHECK(x == kSightEdge && y < 125 && y > 70);
    sight_tap(128, 125, 340, 100, x, y);
    CHECK(x == 255 - kSightEdge && y < 125 && y > 100);
}


// The salvage arm: read from what the player is in, on its own screen; the lever is taken where it is, stays where it is
// put, and is taken again when it is knocked loose.
static void test_crane() {
    std::map<uint32_t, uint32_t> mem;
    const auto peek = [&](uint32_t p) { auto it = mem.find(p); return it == mem.end() ? 0u : it->second; };
    const uint32_t who = 0x021B1000u;
    CHECK(!read_crane(Crane::kScreen, false, peek).active);  // (nobody there)
    mem[0x027E0F90u] = who, mem[who + 0x32C] = uint32_t(-20), mem[who + 0x330] = 0, mem[who + 0x334] = 3;
    Crane::In in = read_crane(Crane::kScreen, false, peek);
    CHECK(in.active && in.lever == -20 && in.gear == 0);
    CHECK(!read_crane(1, false, peek).active && !read_crane(Crane::kScreen, true, peek).active);
    mem[who + 0x334] = 6;
    CHECK(!read_crane(Crane::kScreen, false, peek).active);

    Crane c;
    CHECK(!c.step(in).on);  // (at rest: no touch)
    in.along = 1.0f;
    ntr::TouchPoint t = c.step(in);
    CHECK(t.on && t.x == Crane::kMiddle - 20 && t.y == Crane::kLever);  // (taken where it is)
    const auto follow = [&](int frames) {
        for (int i = 0; i < frames; i++) {
            t = c.step(in);
            if (t.on) in.lever = t.x - Crane::kMiddle, in.gear = t.y - Crane::kLever;
        }
    };
    follow(80);
    CHECK(t.on && t.x == Crane::kMiddle + Crane::kEnd && t.y == Crane::kLever);  // (as far as it goes)
    in.along = 0, in.speed = -1.0f;
    follow(1);
    CHECK(t.on && t.x == Crane::kMiddle + Crane::kEnd && t.y == Crane::kLever + Crane::kSlow);
    in.speed = 1.0f;
    follow(1);
    CHECK(t.y == Crane::kLever + Crane::kFast);
    in.speed = 0;
    follow(Crane::kRests + 2);
    CHECK(!t.on && !c.down() && in.lever == Crane::kEnd);  // (let go: it stays)

    in.along = -1.0f;
    bool lifted = false;
    for (int i = 0; i < 60 && !lifted; i++) lifted = !c.step(in).on && i > Crane::kWaits;  // (it does not follow)
    CHECK(lifted);
    in.lever = 0;
    for (int i = 0; i < Crane::kWaits + 1; i++) t = c.step(in);
    CHECK(t.on && t.x == Crane::kMiddle);  // (taken again where it is now)
    in.active = false;
    CHECK(!c.step(in).on);
}

// The mouse on the deck's own controls is the stylus; the lever only while it is shown.
// Wherever the crosshair is - the wide picture's margins too - a shot is no press of the lever, Jump, Menu or Route.
static void test_shot_off_controls() {
    for (const bool lever : {true, false})
        for (const bool left : {false, true}) {
            const auto control = [&](int x, int y) { return control_at(x, y, lever, left); };
            for (int extra : {0, 43, 96})
                for (int y = 0; y < 192; y += 3)
                    for (int x = -extra; x <= 255 + extra; x += 3)
                        for (const auto& link : {std::pair<int, int>{128, 125}, {60, 150}, {190, 90}, {240, 100}}) {
                            int tx, ty;
                            sight_tap(float(link.first), float(link.second), float(x), float(y), tx, ty);
                            const int bx = tx, by = ty;
                            ntr::shot_clear_of(float(link.first), float(link.second), control, tx, ty);
                            CHECK(!control(tx, ty) && tx >= 16 && tx <= 239 && ty >= 12 && ty <= 191);
                            CHECK(control(bx, by) || (tx == bx && ty == by));  // (clear of them: where it points)
                        }
            int tx = 239, ty = 100;  // the crosshair at the right edge, level with the lever (the players' case)
            ntr::shot_clear_of(128, 125, control, tx, ty);
            CHECK(lever && !left ? tx == 213 && ty > 100 && ty < 110 : tx == 239 && ty == 100);
        }
}

// A shot the game does not take (no ball after the tap) is tapped again higher, until a ball is there.
static void test_shot_again() {
    const auto play = [](ShotAgain& a, int y0, int takes_above, std::vector<int>& rows, int frames = 60) {
        int64_t ball = 7;  // (an older ball still flying)
        int x = 239, y = y0, due = y0 <= takes_above ? 5 : -1, down = 3;
        a.step(true, x, y, ball, true);
        rows = {y0};
        for (int i = 1; i < frames; i++) {
            if (down > 0) down--;
            if (due > 0 && --due == 0) ball = 8;
            x = y = -1;
            if (a.step(false, x, y, ball, down > 0)) {
                CHECK(x == 239 && down == 0);
                rows.push_back(y), down = 3, due = y <= takes_above ? 5 : -1;
            }
        }
        CHECK(!a.busy());
    };
    std::vector<int> rows;
    { ShotAgain a; play(a, 164, 170, rows); CHECK(rows == std::vector<int>{164}); }  // (taken where it was)
    { ShotAgain a; play(a, 164, 110, rows); CHECK((rows == std::vector<int>{164, 122, 100})); }
    { ShotAgain a; play(a, 164, 0, rows); CHECK((rows == std::vector<int>{164, 122, 100, 80})); }  // (then left alone)
    { ShotAgain a; play(a, 60, 0, rows); CHECK(rows == std::vector<int>{60}); }
    ShotAgain a;
    play(a, 164, 170, rows, 20);
    int x = 239, y = 164;
    a.step(true, x, y, 8, true);  // (loading: the tap may be lost, the place is not to blame)
    CHECK(!a.busy());
    for (int i = 0; i < ShotAgain::kReload; i++) CHECK(!a.step(false, x, y, 8, false));
    a.step(true, x, y, 8, true);  // (A mashed: the ball of a press made while loading counts too)
    for (int i = 1; i < 6; i++) a.step(false, x, y, i < 5 ? 8 : 9, false);
    CHECK(!a.busy() && a.watching());
    a.step(true, x, y, 9, true);
    for (int i = 0; i < 4; i++) a.step(false, x, y, 9, false);
    CHECK(!a.busy());
    for (int i = 0; i < 38; i++) a.step(false, x, y, 9, false);
    a.step(true, x, y, 9, true);  // (still loading)
    a.step(false, x, y, 10, false);
    a.step(true, x, y, 10, true);
    CHECK(!a.busy());
    for (int i = 0; i < 2 * ShotAgain::kReload; i++) CHECK(!a.step(false, x, y, 0, false));
    CHECK(!a.watching());
    a.step(true, x, y, -1, true);  // (not readable: never again)
    CHECK(!a.busy());
    a.step(true, x, y, 0, true);
    CHECK(a.busy());
    a.cancel();
    CHECK(!a.busy());
}

static void test_cannon_targets() {
    CHECK(!addresses_for(ph::Release::Europe, 0).cannon_camera);
    CHECK(!addresses_for(ph::Release::Unknown, 0).cannon_camera);
    for (auto release : {ph::Release::Usa, ph::Release::Korea}) {
        const bool korea = release == ph::Release::Korea;
        const uint32_t table = addresses_for(release, 0).cannon_camera;
        CHECK(table == (korea ? 0x02057868u : 0x02056BA0u));
        constexpr uint32_t manager = 0x021BAFA4, list = 0x02200000, actor = 0x0223487C, cam = 0x021B73EC;
        std::map<uint32_t, uint32_t> mem{
            {0x027E0FE4, manager}, {manager, 1}, {manager + 16, list}, {list, actor},
            {actor, korea ? 0x0218F438u : 0x0218DFB8u}, {actor + 0x118, 0x10001}, {actor + 0x12C, 2},
            {actor + 0x48, 40 * 4096}, {actor + 0x50, 5 * 4096}, {0x027E0F94, 40 * 4096},
            {0x027E0F64, manager}, {manager + 4, cam}, {korea ? 0x027E0778u : 0x027E077Cu, 1},
            {table, 1}, {cam + 4, 8192}, {cam + 0x260, 40 * 4096}, {cam + 0x26C, 40 * 4096}, {cam + 0x274, 4096}};
        auto peek = [&](uint32_t a) { return mem[a]; };
        std::vector<ntr::CannonTarget> out;
        auto scan = [&](uint32_t type, bool game) {
            mem[actor + 4] = type;
            cannon_targets(peek, ph::freecam::active_camera(peek, table), game, 0, out);
            return out.size();
        };
        CHECK(scan(0x474F3245, false) == 1);  // Ghost Ship eye
        CHECK(!out.empty() && out[0].id == actor && out[0].x == 128 && out[0].tap_y > out[0].y);
        CHECK(scan(0x474F3245, true) == 0);
        for (auto type : {0x534D544E, 0x534D5453, 0x534D544C}) CHECK(scan(type, true) == 1);
        for (auto type : {0x4B4D4D45, 0x47464953, 0x424A4653, 0x4C4F4E44, 0x42554949, 0x53544E44, 0x434E424C})
            CHECK(scan(type, false) == 0);
        CHECK(scan(0x53454B45, false) == 1);  // SEKE
        mem[actor + 0x118] = 1;
        CHECK(scan(0x474F3245, false) == 0);
    }
}

static void test_control_at() {
    CHECK(control_at(kLeverX, kLeverGoY, true) && control_at(kLeverX, kLeverStopY, true));
    CHECK(!control_at(kLeverX, kLeverGoY, false));
    CHECK(control_at(30, 167, false) && !control_at(30, 164, false));  // (Menu takes a tap from y 167)
    CHECK(control_at(kJumpX, kJumpY, false) && control_at(kRouteX, kRouteY, false) && control_at(16, 178, false));
    // (the buttons at rest: the sea between them is the cannon's)
    for (int x : {58, 82, 100, 155, 180, 205}) CHECK(!control_at(x, 180, true, false, Bottom::Buttons) && control_at(x, 180, true));
    for (int x : {0, 16, 55, 108, kJumpX, 147, 208, kRouteX, 255}) CHECK(control_at(x, 180, true, false, Bottom::Buttons));
    CHECK(control_at(kLeverX, kLeverGoY, true, false, Bottom::Buttons));
    // (the Ghost Ship's fight: no Route)
    for (int x : {58, 100, 155, 206, kRouteX, 255}) CHECK(!control_at(x, 180, false, false, Bottom::NoRoute));
    for (int x : {0, 16, 55, 108, kJumpX, 147}) CHECK(control_at(x, 180, false, false, Bottom::NoRoute));
    // (the Cannon Game: Jump alone)
    for (int x : {0, 16, 82, 100, 155, 180, kRouteX, 255}) CHECK(!control_at(x, 180, false, false, Bottom::Jump));
    for (int x : {108, kJumpX, 147}) CHECK(control_at(x, 180, false, false, Bottom::Jump));
    CHECK(!control_at(kAheadX, kAheadY, true) && !control_at(280, 100, true) && !control_at(-10, 180, true));
}

// The cannon: the item flag, in the game; true where it cannot be read.
static void test_has_cannon() {
    uint32_t mode = 2, im = 0x02100000, flags = 0;
    const auto peek = [&](uint32_t a) -> uint32_t {
        return a == 0x027E0618 ? mode : a == 0x027E0FB4 ? im : a == im + 0x12C ? flags : 0;
    };
    set_release(ph::Release::Usa, 0);
    CHECK(!has_cannon(peek));
    flags = 1u << 9;
    CHECK(has_cannon(peek));
    flags = 0, mode = 0;
    CHECK(has_cannon(peek));
    mode = 2, im = 0;
    CHECK(has_cannon(peek));
    im = 0x02100000;
    set_release(ph::Release::Europe, 0);
    flags = 0;
    CHECK(!has_cannon(peek));
    flags = 1u << 9;
    CHECK(has_cannon(peek));
    flags = 0;
    set_release(ph::Release::Unknown, 0);
    CHECK(has_cannon(peek));
    // (Korea: the game mode is 4 bytes before, the flags where they are)
    set_release(ph::Release::Korea, 0);
    CHECK(has_cannon(peek));
    const auto korea = [&](uint32_t a) -> uint32_t { return a == 0x027E0614 ? 2u : a == 0x027E0618 ? 0u : peek(a); };
    CHECK(!has_cannon(korea));
    flags = 1u << 9;
    CHECK(has_cannon(korea));
}

// The view's stick held on while a button is pressed: the tap is one of its own, on a button that is there. The stylus is
// up long enough before it (Route: until it has slid back) and two frames after it, as the game looks every other frame.
static void test_tap_while_looking() {
    for (int what = 0; what < 3; what++) {  // (Go, Jump, Route)
        Boat b;
        ntr::TouchSeq seq;
        ntr::TouchPoint look;
        ntr::VehicleIntent in;
        in.cam_dx = 5;
        int before = 0, after = 0, taps = 0, up = 0;
        bool tapped = false, was_tap = false;
        for (int i = 0; i < 60; i++) {
            int x = 0, y = 0;
            const bool tap = seq.step(x, y);
            in.gear_step = what == 0 && i == 20 ? 1 : 0;
            in.jump_pressed = what == 1 && i == 20, in.map_pressed = what == 2 && i == 20;
            b.step(in, lever(tapped && what == 0), seq, look);
            if (tap) {
                if (!was_tap) taps++, before = up;
                tapped = true, up = 0;
            } else if (look.on) {
                if (tapped && !after) after = up;
                up = 0;
            } else {
                up++;
            }
            was_tap = tap;
        }
        CHECK(taps == 1 && before >= (what == 2 ? kRouteGap : kLookGap) && after >= 2);
        CHECK(look.on);  // (and the view goes on)
    }
    // Route right after the view was let go: still not before the button is back.
    Boat b;
    ntr::TouchSeq seq;
    ntr::TouchPoint look;
    ntr::VehicleIntent in;
    in.cam_dx = 5;
    for (int i = 0; i < 20; i++) b.step(in, lever(true), seq, look);
    in.cam_dx = 0;
    int up = 0, x, y;
    while (up < 30 && !seq.step(x, y)) {
        in.map_pressed = up == 2;
        b.step(in, lever(true), seq, look);
        CHECK(!look.on);
        up++;
    }
    CHECK(up >= kRouteGap && up < 14);
}

// The mouse over every pixel of every picture shape, either hand, as the main loop does it: the crosshair is where the
// mouse is; a click works a control where one is drawn and fires anywhere else; Fire always fires; no shot is on a control.
static void test_mouse_grid() {
    long shots = 0, presses = 0;
    for (const int extra : {0, 26, 43, 96, 179, 213, 320})  // (4:3, 16:10, 16:9, 21:9, then 32:9 and the Both layout's)
        for (const bool left : {false, true})
            for (const Bottom rest : {Bottom::Bar, Bottom::Buttons, Bottom::NoRoute, Bottom::Jump}) {
                const auto control = [&](int x, int y) { return control_at(x, y, true, left, rest); };
                // (the pieces moved out to the picture's edges, as the renderer gives them)
                std::vector<ntr::HudMove> moves;
                if (extra) moves = {{0, 168, 32, 192, -extra}, {208, 168, 256, 192, extra},
                                    left ? ntr::HudMove{0, 64, 42, 138, -extra} : ntr::HudMove{214, 64, 256, 138, extra}};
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

int main() {
    test_mouse_grid();
    test_tap_while_looking();
    test_control_at();
    test_shot_off_controls();
    test_shot_again();
    test_left_handed();
    test_has_cannon();
    test_cannon_targets();
    test_lever();
    test_lever_gives_up();
    test_no_readback();
    test_no_lever();
    test_jump_chart();
    test_fire();
    test_look();
    test_read();
    test_crane();
    test_mode();
    test_deck_from_screen();
    test_sight_tap();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("test_boat: all passed\n");
    return 0;
}
