// The ship's controls (frontend/src/ph_boat.cpp): the Go / Stop lever read back from the sprite buffer and flipped
// only when it shows the other way, the jump, the chart, the cannon, the view, and the mode at sea.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>

#include "ph_boat.hpp"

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
    const Addresses a = addresses_for("AZEE", 0);
    CHECK(a.oam_lo && a.oam_hi > a.oam_lo);
    CHECK(addresses_for("AZEP", 0).oam_lo == a.oam_lo && addresses_for("AZEP", 0).oam_hi == a.oam_hi);
    CHECK(!addresses_for("AZEJ", 0).oam_lo);
    std::map<uint32_t, uint32_t> mem;
    const auto peek = [&](uint32_t p) { auto it = mem.find(p); return it == mem.end() ? 0u : it->second; };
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
    // (the slate: the Sea Chart button bottom right, nothing at the left)
    CHECK(deck_from_screen({obj(245, 175, 8, 16, 8, 0x810C), obj(213, 159, 32, 32, 8, 0x810E)}) == 0);
    CHECK(deck_from_screen({obj(0, 168, 32, 16, 3, 0x3014)}) == 0);  // (another picture there)
    CHECK(deck_from_screen({}) == 0);  // (a fade: nothing shown)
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
    const Readback none_read;
    CHECK(mode(0, none_read) == ntr::VehicleMode::Boat);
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


// The salvage slider: read only with its list pointer in place; the stick takes the handle from where it is.
static void test_salvage() {
    Addresses a = addresses_for("AZEE", 0);
    CHECK(a.salvage);
    CHECK(!addresses_for("AZEP", 0).salvage);
    std::map<uint32_t, uint32_t> mem;
    const auto peek = [&](uint32_t p) { auto it = mem.find(p); return it == mem.end() ? 0u : it->second; };
    CHECK(!read_salvage(a, peek).on);
    mem[a.salvage - 0x10] = a.salvage + 0x760, mem[a.salvage + 4] = uint32_t(-50), mem[a.salvage + 8] = 0;
    SalvageRead rd = read_salvage(a, peek);
    CHECK(rd.on && rd.x == -50 && rd.y == 0);
    mem[a.salvage + 4] = 400;  // (not the slider: off)
    CHECK(!read_salvage(a, peek).on);
    Salvage s;
    CHECK(!s.step(rd, 0, 0).on);                 // (at rest: no touch)
    ntr::TouchPoint t = s.step(rd, 1.0f, 0);       // picked up at the handle, slid right
    CHECK(t.on && t.x == kSlideX - 50 + 6 && t.y == kSlideY);
    for (int i = 0; i < 30; i++) t = s.step(rd, 1.0f, 1.0f);
    CHECK(t.on && t.x == kSlideX + kSlideW && t.y == kSlideY + kSlideH);
    for (int i = 0; i < 30 && t.on; i++) t = s.step(rd, 0, 0);  // let go: back to the middle, then up
    CHECK(!t.on && !s.down());
    SalvageRead off;
    s.step(rd, 1.0f, 0);
    CHECK(!s.step(off, 1.0f, 0).on);
}

static void test_crane_helm_fish() {
    // CraneSticks: DTCM readback on USA/Europe, two sticks, re-grab when knocked loose.
    std::map<uint32_t, uint32_t> mem;
    const auto peek = [&](uint32_t p) { auto it = mem.find(p); return it == mem.end() ? 0u : it->second; };
    const uint32_t ship = 0x021B1000u;
    mem[0x027E0F90u] = ship;
    mem[ship + 0x32Cu] = uint32_t(-20);
    mem[ship + 0x330u] = 0;
    mem[ship + 0x334u] = 3;  // descending
    CraneSticks::In cin = read_crane(CraneSticks::kScreen, false, peek);
    CHECK(cin.active && cin.lever == -20 && cin.gear == 0);
    CHECK(!read_crane(1, false, peek).active);

    CraneSticks crane;
    CHECK(!crane.step(cin).on);  // sticks at rest
    cin.along = 1.0f;
    cin.speed = 1.0f;  // fast gear
    ntr::TouchPoint ct = crane.step(cin);
    CHECK(ct.on && ct.x == CraneSticks::kMiddle - 20 && ct.y == CraneSticks::kLever);  // grabs first
    for (int i = 0; i < CraneSticks::kGrabs; i++) ct = crane.step(cin);
    CHECK(ct.on && ct.x > CraneSticks::kMiddle - 20 && ct.y == CraneSticks::kLever + CraneSticks::kFast);

    // HelmSticks: strokes across the top of the wheel, lifting between strokes.
    mem[0x027E103Cu] = 0x021C0000u;
    mem[0x021C0010u] = 0x00u;  // no Course/Jump buttons
    CHECK(is_helm(0, 1, false, peek));
    mem[0x021C0010u] = 0x40u;
    CHECK(!is_helm(0, 1, false, peek));

    HelmSticks helm;
    CHECK(!helm.step(true, 0.1f).on);
    ntr::TouchPoint ht = helm.step(true, 1.0f);
    CHECK(ht.on && ht.y == HelmSticks::kTop && ht.x >= HelmSticks::kMiddle - HelmSticks::kHalf);

    // FishSticks: pull stroke wins over winding, gauge asks Pull when low and Wind when high.
    mem[ship] = 0x0218AAACu;
    mem[ship + 0x28u] = 6u;
    mem[ship + 0x3C4u] = uint32_t(-30);
    Addresses eu = addresses_for("AZEP", 0);
    FishSticks::In fin = read_fishing(eu, 2, 1, false, false, peek);
    CHECK(fin.active && fin.gauge == -30);
    FishSticks rod;
    fin.ry = 0.8f;
    FishSticks::Out fout = rod.step(fin);
    CHECK(fout.ask == FishSticks::Ask::Pull && fout.touch.on && fout.touch.x == FishSticks::kMiddleX);
    fin.ry = 0.0f;
    fin.lx = 1.0f;
    fin.gauge = 10;
    for (int i = 0; i < FishSticks::kSettles; i++) fout = rod.step(fin);
    CHECK(fout.ask == FishSticks::Ask::Wind && fout.touch.on && fout.touch.x == FishSticks::kMiddleX + FishSticks::kRound);
}

int main() {
    test_lever();
    test_lever_gives_up();
    test_no_readback();
    test_no_lever();
    test_jump_chart();
    test_fire();
    test_look();
    test_read();
    test_salvage();
    test_crane_helm_fish();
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
