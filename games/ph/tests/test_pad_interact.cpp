// A in Phantom Hourglass (frontend/src/ph_pad_hooks.cpp, ph_pad_interact): the hook itself, on a made-up memory, with the
// game's world-to-screen stood in for. Where the tap goes: to what the action prompt names, to the enemy he faces, or
// where the pads' own aim has it.
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

#include "ntr/recomp.h"
#include "ntr/runtime.hpp"
#include "ph_freecam.hpp"
#include "ph_mapobj.hpp"
#include "ph_pad_hooks.hpp"
#include "ph_prompt.hpp"

extern "C" int ph_pad_interact(NtrCpu* c);
extern "C" int ph_pad_roll(NtrCpu* c);
extern "C" int ph_pad_move(NtrCpu* c);

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ph;

// The guest's memory: every page missing, so each access takes the runtime's slow path, here.
static std::map<uint32_t, uint8_t> memory;
static uint32_t rd(uint32_t a, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++)
        if (const auto f = memory.find(a + uint32_t(i)); f != memory.end()) v |= uint32_t(f->second) << (8 * i);
    return v;
}
static void wr(uint32_t a, uint32_t v, int n) {
    for (int i = 0; i < n; i++) memory[a + uint32_t(i)] = uint8_t(v >> (8 * i));
}
static void wf(uint32_t a, double v) { wr(a, uint32_t(int32_t(std::lround(v * 4096))), 4); }
extern "C" {
uint32_t ntr_read32_slow(NtrCpu*, uint32_t a) { return rd(a, 4); }
uint32_t ntr_read16_slow(NtrCpu*, uint32_t a) { return rd(a, 2); }
uint32_t ntr_read8_slow(NtrCpu*, uint32_t a) { return rd(a, 1); }
void ntr_write32_slow(NtrCpu*, uint32_t a, uint32_t v) { wr(a, v, 4); }
void ntr_write16_slow(NtrCpu*, uint32_t a, uint32_t v) { wr(a, v, 2); }
void ntr_write8_slow(NtrCpu*, uint32_t a, uint32_t v) { wr(a, v, 1); }
// World-to-screen (r1 the point, r2 and r3 where x and y go): 16 pixels to a unit from the middle, height not seen.
static int told_what = 0;
static double told_x = 0, told_z = 0, seen_up = 0;  // (seen_up: how high the last place put on the screen is)
static uint32_t expected_map_act = 0x020857DCu;
static bool told_takes = true;
constexpr uint32_t kPutsDown = 0x02077770;  // (the stand-in for Actor::vfunc_2c of what can be put down)
void ntr_call(NtrCpu* c, uint32_t target) {
    if (target == kPutsDown) return void(c->r[0] = 0xFFFFFFFFu);
    if (target == expected_map_act) {  // (the map object at a point told something)
        told_what = c->r[0] == 0x02220000 ? int(c->r[2]) : -1;
        told_x = int32_t(rd(c->r[1], 4)) / 4096.0, told_z = int32_t(rd(c->r[1] + 8, 4)) / 4096.0;
        return void(c->r[0] = told_takes ? 0 : 0xFFFFFFFFu);
    }
    const auto at = [&](uint32_t o) { return double(int32_t(rd(c->r[1] + o, 4))) / 4096.0; };
    seen_up = at(4);
    const int x = 128 + int(std::lround(at(0) * 16)), y = 96 + int(std::lround(at(8) * 16));
    wr(c->r[2], uint32_t(x) & 0xFFFF, 2), wr(c->r[3], uint32_t(y) & 0xFFFF, 2);
    c->r[0] = 0;
}
}
namespace ph::freecam {
float applied_yaw() { return 0; }
}

constexpr uint32_t kActors = 0x02200000, kTable = 0x02200100, kObjects = 0x02210000, kArray = 0x02210100;
constexpr uint32_t kPot = 0x02211000, kCandle = 0x02212000, kPlayer = 0x02340000;
static int actors = 0;
static mapobj::Library library;
static mapobj::Typer types(&library);

static void put(uint32_t at, double d, double deg) {
    wf(at, d * std::sin(deg * 0.0174532925)), wf(at + 4, 0), wf(at + 8, d * std::cos(deg * 0.0174532925));
}
// Link in the middle facing down the screen, a pot and a candle far away, no actors.
static void start() {
    memory.clear(), actors = 0;
    wr(prompt::kLinkState, 0x02300000, 4), wr(prompt::kLinkStates, 0x02300100, 4), wr(0x02300100, 0x02300000, 4);
    wr(mapobj::kMapManager, 0x02220000, 4), wr(0x02220000, 0x02221000, 4);
    const char name[] = "isle_main";
    for (uint32_t i = 0; i < sizeof name; i++) wr(0x0222100C + i, uint8_t(name[i]), 1);
    wr(0x02221020, 1, 1);
    wr(mapobj::kObjManager, kObjects, 4), wr(kObjects + 0xC, kArray, 4), wr(kObjects + 0x10, 2, 4);
    wr(kArray, kPot, 4), wr(kArray + 4, kCandle, 4);
    wr(kPot, 0x02050010, 4), wr(kPot + 0x14, 3, 1), wr(kPot + 0x15, 4, 1), put(kPot + 0x18, 20, 0);
    wr(kCandle, 0x02050020, 4), wr(kCandle + 0x14, 5, 1), wr(kCandle + 0x15, 6, 1), put(kCandle + 0x18, 20, 0);
    wr(kCandle + 8, 1, 4);
    types.frame([](uint32_t a) { return rd(a & ~3u, 4); });
    wr(prompt::kActorManager, kActors, 4), wr(kActors + 0x10, kTable, 4);
}
static void actor(uint32_t category, double d, double deg, bool shown = true, uint32_t type = 0x4E504320u) {
    const uint32_t a = 0x02300800 + 0x400 * uint32_t(actors);
    wr(kTable + 4 * uint32_t(actors), a, 4), actors++;
    wr(kActors, uint32_t(actors), 2), wr(kActors + 2, uint32_t(actors), 2), wr(kActors + 4, uint32_t(actors - 1), 4);
    wr(a + 4, type, 4), wr(a + 0x12C, category, 4), wr(a + 0x118, 1, 1), wr(a + 0x11A, shown, 1), wf(a + 0x88, 0.4), put(a + 0x48, d, deg);
}
// Whether A, pressed now, taps that place.
static bool taps(double d, double deg) {
    static uint8_t* pages[1 << 20] = {};
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    c.r[4] = kPlayer, c.r[13] = 0x02350000, c.r[5] = 0x02360000;
    for (int i = 0; i < 6; i++) padhooks::set_buttons(0, 0);
    int x = 0, y = 0;
    while (padhooks::tap(x, y)) {}
    padhooks::set_buttons(ntr::KeyA, ntr::KeyA);
    ph_pad_interact(&c);
    if (!padhooks::tap(x, y)) return false;
    const double r = deg * 0.0174532925;
    return std::abs(x - 128 - 16 * d * std::sin(r)) <= 1.01 && std::abs(y - 96 - 16 * d * std::cos(r)) <= 1.01;
}

// Whether a strike at that actor taps there, on this tick.
static bool strike_taps(uint32_t target, int wx, int wy, bool fresh = true) {
    static uint8_t* pages[1 << 20] = {};
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    c.r[4] = kPlayer, c.r[13] = 0x02350000, c.r[5] = 0x02360000;
    int x = 0, y = 0;
    while (padhooks::tap(x, y)) {}
    padhooks::set_buttons(0, 0), padhooks::set_strike(0x4000, target, fresh);
    ph_pad_interact(&c);
    return padhooks::tap(x, y) && x == wx && y == wy;
}

// One frame of the game with these buttons and this stick, its hooks in the game's order: Link walks, the touch check, the roll.
struct Frame {
    bool walks = false, rolls = false, tap = false;
    int x = 0, y = 0;
};
static bool asks_roll = true;  // (the game does not ask for a roll in the middle of one)
static Frame frame(uint32_t held, uint32_t pressed, float sx, float sy, bool control = true) {
    static uint8_t* pages[1 << 20] = {};
    Frame out;
    padhooks::set_stick(sx, sy), padhooks::set_buttons(held, pressed);
    out.tap = padhooks::tap(out.x, out.y);
    if (!control) return out;
    const auto cpu = [] {
        NtrCpu c = {};
        c.read_pages = c.write_pages = pages;
        c.r[1] = 0x02370000, c.r[2] = 0x02370100, c.r[3] = 0x02370104;
        c.r[4] = kPlayer, c.r[13] = 0x02350000, c.r[5] = 0x02360000;
        return c;
    };
    NtrCpu c = cpu();
    c.r[1] = 0, ph_pad_interact(&c);
    c = cpu(), wr(kPlayer + 0x58, 0, 4), ph_pad_move(&c), out.walks = rd(kPlayer + 0x58, 4) != 0;
    if (asks_roll) c = cpu(), ph_pad_roll(&c), out.rolls = c.r[0] == 1;
    return out;
}
// The stick held down the screen for a while, then A too: the frame it rolls on or taps on (-1: not), where, and the frame
// he walks again.
struct Pressed {
    int roll = -1, tap = -1, walk = -1, x = 0, y = 0;
};
static Pressed walk_and_press(int frames = 130, float turn_x = 0, float turn_y = 1, int turn_at = 1000, int let_go = 1000) {
    Pressed p;
    for (int i = 0; i < 20; i++) frame(0, 0, 0, 0);
    for (int i = 0; i < 20; i++) CHECK(frame(0, 0, 0, 1).walks);
    for (int i = 0; i < frames; i++) {
        const bool gone = i >= let_go, turned = i >= turn_at;
        const Frame f = frame(i < 6 ? ntr::KeyA : 0u, i == 0 ? ntr::KeyA : 0u, gone ? 0 : turned ? turn_x : 0, gone ? 0 : turned ? turn_y : 1);
        if (f.rolls && p.roll < 0) p.roll = i;
        if (f.tap && p.tap < 0) p.tap = i, p.x = f.x, p.y = f.y;
        if (f.walks && i > 0 && p.walk < 0) p.walk = i;
    }
    return p;
}
static void test_walking() {
    // Nothing there, or something behind him: a roll, at once, and no tap.
    start();
    Pressed p = walk_and_press();
    CHECK(p.roll == 0 && p.tap < 0 && p.walk == 1);
    start(), put(kPot + 0x18, 1.5, 180);
    p = walk_and_press();
    CHECK(p.roll == 0 && p.tap < 0);
    // A pot or a person ahead: no roll; he stands, the tap is on it, and the stick has him back in the end.
    for (const bool person : {false, true}) {
        start(), person ? actor(5, 2.0, 0) : put(kPot + 0x18, 1.5, 0);
        p = walk_and_press();
        CHECK(p.roll < 0 && p.tap == 9 && p.x == 128 && p.y == 96 + (person ? 32 : 24));
        CHECK(p.walk > 90 && p.walk < 110);
    }
    // The way the stick points, not the way he faces: a pot to his right while he is steered left is not it.
    start(), put(kPot + 0x18, 1.5, 90), wr(prompt::kPlayerAngle, 0x4000, 2);
    CHECK(walk_and_press().roll == 0);
    // An enemy near, on any side: always the roll. Far, or on another floor, it does not matter.
    for (const double deg : {0.0, 90.0, 180.0}) {
        start(), actor(2, 3.0, deg), put(kPot + 0x18, 1.2, 0);
        CHECK(walk_and_press().roll == 0);
    }
    start(), actor(2, 6.0, 180), put(kPot + 0x18, 1.2, 0);
    CHECK(walk_and_press().roll < 0);
    start(), actor(2, 2.0, 180), wf(0x02300800 + 0x4C, 3), put(kPot + 0x18, 1.2, 0);
    CHECK(walk_and_press().roll < 0);
    // A candle is not A's: a roll.
    start(), put(kCandle + 0x18, 1.0, 0);
    CHECK(walk_and_press().roll == 0);
    // Turned back, the stick has him at once and nothing is tapped; let go before the tap, the tap still comes.
    start(), put(kPot + 0x18, 1.5, 0);
    p = walk_and_press(40, 0, -1, 4);
    CHECK(p.walk == 4 && p.tap < 0 && p.roll < 0);
    start(), put(kPot + 0x18, 1.5, 0);
    p = walk_and_press(40, 0, 1, 1000, 3);
    CHECK(p.tap == 9 && p.roll < 0 && p.walk < 0);
    // Done (Link was at it, state 2, and is free again), he walks on at once.
    start(), put(kPot + 0x18, 1.5, 0);
    walk_and_press(12);
    wr(0x02300108, 0x02300200, 4), wr(prompt::kLinkState, 0x02300200, 4);
    for (int i = 0; i < 20; i++) CHECK(!frame(0, 0, 0, 1).walks);
    wr(prompt::kLinkState, 0x02300000, 4);
    frame(0, 0, 0, 1);
    CHECK(frame(0, 0, 0, 1).walks);
    // The Europe release: people and map objects too.
    padhooks::set_release(ph::Release::Europe);
    start(), actor(5, 2.0, 0);
    CHECK(walk_and_press().tap == 9);
    // The Korean release has no map-object library.
    padhooks::set_release(ph::Release::Korea);
    start(), actor(5, 2.0, 0);
    CHECK(walk_and_press().tap == 9);
    start(), put(kPot + 0x18, 1.2, 0);
    CHECK(walk_and_press().roll == 0);
    padhooks::set_release(ph::Release::Usa);
    for (int i = 0; i < 100; i++) frame(0, 0, 0, 0);
}

// What the game is told of what he carries, after that button (the stick held that way too): 0 nothing, 1 thrown, 2 put down;
// and where, from him.
static int dropped(uint32_t button, float sx, float sy, double& x, double& z) {
    static uint8_t* pages[1 << 20] = {};
    for (int i = 0; i < 8; i++) frame(0, 0, sx, sy);
    CHECK(!frame(button, button, sx, sy).rolls);
    int out = 0;
    for (const bool put_down : {true, false}) {  // (the game asks in this order)
        NtrCpu c = {};
        c.read_pages = c.write_pages = pages;
        c.r[0] = 0x027E0FB8, c.r[1] = 0x02371000;
        if (!out && (put_down ? ph_pad_put(&c) : ph_pad_throw(&c))) {
            CHECK(c.r[0] == 1);
            out = put_down ? 2 : 1;
            x = int32_t(rd(0x02371000, 4)) / 4096.0, z = int32_t(rd(0x02371008, 4)) / 4096.0;
        }
    }
    return out;
}
static bool at(double x, double z, double wx, double wz) { return std::abs(x - wx) < 0.01 && std::abs(z - wz) < 0.01; }
// Link carries something of this type.
static void carry(uint32_t type, bool puts_down) {
    start(), actor(4, 0.05, 0, true, type);
    const uint32_t a = 0x02300800;
    wf(a + 0x4C, 1.14), wr(a, 0x02372000, 4), wr(0x0237202C, puts_down ? kPutsDown : 0x02077700, 4), wr(a + 8, 0x1234, 4);
    wr(prompt::kPlayerLink, 0x02373000, 4), wr(0x0237303C, 0x1234, 4), wr(0x02373040, 0, 4);
}
// How high up someone A taps: their hitbox's middle; for a person whose hitbox is higher up than its size (the mergirl in
// her pool: 1.5 up, 1 in size), no higher than that size, where the game takes the tap.
static void test_tap_height() {
    const auto height = [](uint32_t category, double middle, double size) {
        start(), actor(category, 1.5, 0);
        wf(0x02300800 + 0x80, middle), wf(0x02300800 + 0x88, size);
        CHECK(taps(1.5, 0));
        return seen_up;
    };
    const auto near_to = [](double a, double b) { return std::abs(a - b) < 0.001; };
    CHECK(near_to(height(5, 0.5, 0.5), 0.5) && near_to(height(5, 0.7, 0.7), 0.7));
    CHECK(near_to(height(5, 1.5, 1.0), 1.0));
    CHECK(near_to(height(5, 0, 0.5), 0.25) && near_to(height(5, 0.5, 0.1), 0.25));
}

static void test_carrying() {
    constexpr uint32_t kTsub = 0x54535542, kBomb = 0x424F4D42, kKey = 0x424B4559;
    double x = 0, z = 0;
    // A pot: A throws it far, the way he faces or the stick points; B drops it as near as it goes.
    carry(kTsub, false);
    CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 1 && at(x, z, 0, 8));
    CHECK(dropped(ntr::KeyA, -1, 0, x, z) == 1 && at(x, z, -8, 0));
    CHECK(dropped(ntr::KeyB, 0, 0, x, z) == 1 && at(x, z, 0, 1.25));
    // A bomb: B puts it down.
    carry(kBomb, true);
    CHECK(dropped(ntr::KeyA, 1, 0, x, z) == 1 && at(x, z, 8, 0));
    CHECK(dropped(ntr::KeyB, 0, 0, x, z) == 2 && at(x, z, 0, 0.6));
    CHECK(dropped(ntr::KeyB, 1, 0, x, z) == 2 && at(x, z, 0.6, 0));
    // An enemy the way he throws: at it. Off to the side, too far or gone: not.
    actor(2, 4, 10);
    CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 1 && at(x, z, 4 * std::sin(0.174533), 4 * std::cos(0.174533)));
    CHECK(dropped(ntr::KeyA, 1, 0, x, z) == 1 && at(x, z, 8, 0));
    for (const auto& [d, deg, shown] : {std::array{4.0, 45.0, 1.0}, {7.5, 0.0, 1.0}, {4.0, 0.0, 0.0}}) {
        carry(kBomb, true), actor(2, d, deg, shown != 0);
        CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 1 && at(x, z, 0, 8));
    }
    // The Boss Key: A standing is the tap in front of him it always was, and no enemy is thrown it; with the stick, as far
    // as that tap throws.
    carry(kKey, true), actor(2, 4, 0);
    CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 0);
    CHECK(taps(1.875, 0));  // (30 pixels)
    CHECK(dropped(ntr::KeyA, 0, 1, x, z) == 1 && at(x, z, 0, 1.9));
    // Nothing carried, Select held, or Button actions off: the game's own.
    start();
    CHECK(dropped(ntr::KeyB, 0, 0, x, z) == 0);
    carry(kTsub, false);
    CHECK(dropped(ntr::KeyA | ntr::KeySelect, 0, 0, x, z) == 0);
    padhooks::set_active(false);
    CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 0);
    padhooks::set_active(true);
}

// A Force Gem and its pedestals, the Boss Key and its lock (classes whose +0x1C says 21 and 33). In both releases.
constexpr uint32_t kPlaces = 0x02213000, kPlaceClass = 0x02061000, kPlaceType = 0x02062000, kInteract = 0x02374000;
static uint32_t place(uint32_t type, double d, double deg, double y = 0) {
    const uint32_t n = rd(kObjects + 0x10, 4), o = kPlaces + 0x100 * n, cls = kPlaceClass + 0x100 * type, fn = kPlaceType + 8 * type;
    wr(kArray + 4 * n, o, 4), wr(kObjects + 0x10, n + 1, 4);
    wr(o, cls, 4), wr(cls + 0x1C, fn, 4), wr(fn, 0xE3A00000u | type, 4), wr(fn + 4, 0xE12FFF1Eu, 4);
    put(o + 0x18, d, deg), wf(o + 0x1C, y), wr(o + 0x64, 0xFFFFFFFFu, 4);
    return o;
}
// What he carries leaves his hands, thrown that far from him: whether the game looks for its place there, and where that is.
static bool goes_in(double& x, double& y, double& z, bool tapped = false) {
    static uint8_t* pages[1 << 20] = {};
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    c.r[0] = kInteract, c.r[1] = 0x5000, c.r[2] = tapped, c.r[13] = 0x02350000;
    told_what = 0;
    wf(kInteract + 0x18, x), wf(kInteract + 0x1C, y), wf(kInteract + 0x20, z);
    ph_pad_release(&c);
    CHECK(c.r[0] == kInteract && c.r[1] == 0x5000);
    x = int32_t(rd(kInteract + 0x18, 4)) / 4096.0, y = int32_t(rd(kInteract + 0x1C, 4)) / 4096.0, z = int32_t(rd(kInteract + 0x20, 4)) / 4096.0;
    // (the place itself is told, once, or it never learns of the gem)
    if (!tapped && c.r[2] == 1) CHECK(told_what == 11 && at(told_x, told_z, x, z));
    if (tapped) CHECK(told_what == 0);
    return c.r[2] == 1;
}
static void test_places() {
    padhooks::set_placing(true);
    constexpr uint32_t kGem = 0x464F5243, kKey = 0x424B4559, kTsub = 0x54535542;
    double x = 0, y = 0, z = 0;
    for (const auto& [region, target] : {std::pair{ph::Release::Usa, 0x020857DCu},
                                         std::pair{ph::Release::Europe, 0x0208583Cu},
                                         std::pair{ph::Release::Korea, 0x020864C0u}}) {
        padhooks::set_release(region);
        expected_map_act = target;
        // An unsupported selection must leave the previous map_act target in place.
        padhooks::set_release(ph::Release::Unknown);
        for (const double deg : {0.0, 90.0, 180.0, 270.0}) {  // (whichever side of it he is, looking down the screen)
            carry(kGem, true), place(21, 2.5, deg, 1.2);
            CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 1 && at(x, z, 2.5 * std::sin(deg * 0.0174532925), 2.5 * std::cos(deg * 0.0174532925)));
            y = 0;
            CHECK(goes_in(x, y, z) && std::abs(y - 1.2) < 0.01);
            CHECK(dropped(ntr::KeyB, 0, 0, x, z) == 2 && at(x, z, 0, 0.6));  // (B lays it at his feet)
        }
        // Two: the one the stick points at.
        carry(kGem, true), place(21, 2, 45), place(21, 2, -45);
        CHECK(dropped(ntr::KeyA, 1, 0, x, z) == 1 && x > 1.4);
        CHECK(dropped(ntr::KeyA, -1, 0, x, z) == 1 && x < -1.4);
        // One that is taken (its state, the gem it names, a gem on it): the other, or a throw.
        for (const int how : {0, 1, 2}) {
            carry(kGem, true);
            const uint32_t o = place(21, 1.8, 0);
            how == 0 ? wr(o + 8, 4, 4) : how == 1 ? wr(o + 0x64, 0x77, 4) : actor(4, 1.8, 0, true, kGem);
            CHECK(dropped(ntr::KeyA, 0, 1, x, z) == 1 && at(x, z, 0, 1.9));
            y = 0;
            CHECK(!goes_in(x, y, z) && at(x, z, 0, 1.9) && y == 0);
            place(21, 2.5, 60);
            CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 1 && at(x, z, 2.5 * std::sin(1.0471976), 1.25) && goes_in(x, y, z));
        }
        // Too far, or on another floor: A stays the tap in front of him.
        for (const auto& [d, h] : {std::pair{5.2, 0.0}, {2.0, 3.0}}) {
            carry(kGem, true), place(21, d, 0, h);
            CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 0);
            x = 0, y = 0, z = d;
            CHECK(!goes_in(x, y, z));
        }
        // The last one, from between the two in front of it: when he faces it.
        carry(kGem, true), place(21, 4.3, 0);
        CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 1 && at(x, z, 0, 4.3));
        y = 0;
        CHECK(goes_in(x, y, z));
        CHECK(dropped(ntr::KeyA, 1, 0, x, z) == 1 && at(x, z, 1.9, 0));
        // The pointer's or a finger's tap on the block under it, not its top; not one well beside it. The game's own is left.
        carry(kGem, true), place(21, 2.5, 0, 1.2);
        x = 0.6, y = 0, z = 1.5;
        CHECK(goes_in(x, y, z) && at(x, z, 0, 2.5));
        x = 1.4, y = 0, z = 1.5;
        CHECK(!goes_in(x, y, z) && at(x, z, 1.4, 1.5));
        x = 0.6, y = 0, z = 1.5;
        CHECK(goes_in(x, y, z, true) && at(x, z, 0.6, 1.5));
        // The Boss Key: A at its lock; B still puts it down. Not in a gem's place, nor a gem in the lock, nor a pot in either.
        carry(kKey, true), place(33, 2, 30, 0.5);
        CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 1 && at(x, z, 1, 2 * std::cos(0.5235988)));
        y = 0;
        CHECK(goes_in(x, y, z) && std::abs(y - 0.5) < 0.01);
        CHECK(dropped(ntr::KeyB, 0, 0, x, z) == 2 && at(x, z, 0, 0.6));
        carry(kKey, true), wr(place(33, 2, 30) + 8, 5, 4);  // (open already)
        CHECK(dropped(ntr::KeyA, 0, 0, x, z) == 0);
        for (const auto& [what, type] : {std::pair{kKey, 21u}, {kGem, 33u}, {kTsub, 21u}, {kTsub, 33u}}) {
            carry(what, what != kTsub), place(type, 2, 0);
            x = 0, y = 0, z = 2;
            CHECK(!goes_in(x, y, z));
        }
    }
    padhooks::set_release(ph::Release::Usa), expected_map_act = 0x020857DCu;
    // It takes none: a throw.
    carry(kGem, true), place(21, 2, 0), told_takes = false;
    x = 0.5, y = 0, z = 1.5;
    CHECK(!goes_in(x, y, z) && at(x, z, 0.5, 1.5));
    told_takes = true;
    // Button actions off: the game's own.
    carry(kGem, true), place(21, 2, 0);
    padhooks::set_placing(false);
    x = 0, y = 0, z = 2;
    CHECK(!goes_in(x, y, z));
    padhooks::set_placing(true);
}

// Link in this state of his seven (3 follow, with what he does there: 10 on a post; 4 roll).
static void link_is(uint32_t state, uint32_t does = 0) {
    for (uint32_t i = 0; i < 7; i++) wr(0x02300100 + 4 * i, 0x02300000 + 0x10 * i, 4);
    wr(prompt::kLinkState, 0x02300000 + 0x10 * state, 4), wr(0x02300000 + 0x10 * state + 4, does, 4);
}
static bool slashes() {
    static uint8_t* pages[1 << 20] = {};
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    c.r[5] = 0x02371000;
    return ph_pad_slash(&c) == 1;
}
// A press during a roll or a stroke: kept 14 frames; anywhere else, 3.
static void test_kept() {
    for (const int later : {2, 5, 12, 16}) {
        for (const bool rolling : {true, false}) {
            for (const bool b : {false, true}) {
                start(), link_is(rolling ? 4 : 0);
                for (int i = 0; i < 40; i++) frame(0, 0, 0, 1);
                asks_roll = false;
                frame(b ? ntr::KeyB : ntr::KeyA, b ? ntr::KeyB : ntr::KeyA, 0, 1);
                for (int i = 1; i < later; i++) frame(0, 0, 0, 1);
                asks_roll = true, link_is(0);
                const bool acts = b ? (frame(0, 0, 0, 1), slashes()) : frame(0, 0, 0, 1).rolls;
                CHECK(acts == (later <= (rolling ? 12 : 2)));
                CHECK(!frame(0, 0, 0, 1).rolls && !slashes());  // (once)
            }
        }
    }
    // A roll kept is no roll once the stick is let go, nor after a message.
    for (const bool message : {false, true}) {
        start(), link_is(4);
        for (int i = 0; i < 40; i++) frame(0, 0, 0, 1);
        asks_roll = false, frame(ntr::KeyA, ntr::KeyA, 0, 1), asks_roll = true;
        for (int i = 0; i < 6; i++) message ? frame(0, 0, 0, 1, false) : (link_is(0), frame(0, 0, 0, 0));
        link_is(0);
        CHECK(!frame(0, 0, 0, message ? 1.0f : 0.0f).rolls);
    }
    // A second stroke during the first.
    start(), link_is(0);
    for (int i = 0; i < 40; i++) frame(0, 0, 0, 0);
    frame(ntr::KeyB, ntr::KeyB, 0, 0);
    CHECK(slashes());
    for (int i = 0; i < 6; i++) frame(0, 0, 0, 0);
    frame(ntr::KeyB, ntr::KeyB, 0, 0);
    for (int i = 0; i < 9; i++) frame(0, 0, 0, 0);
    CHECK(slashes() && !slashes());
}
// Whether he hops down, asked as the game does when the stick is pushed.
static bool hops() {
    static uint8_t* pages[1 << 20] = {};
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    return ph_pad_post(&c) == 1 && c.r[0] == 1;
}
static void test_posts() {
    const auto post = [](double d, double deg) { start(), link_is(0), wr(kPot + 0x12, 13, 1), put(kPot + 0x18, d, deg); };
    const auto taps_in = [](int frames, float sx, float sy) {
        for (int i = 0; i < 20; i++) frame(0, 0, 0, 0);
        for (int i = 0; i < frames; i++)
            if (const Frame f = frame(0, 0, sx, sy); f.tap) return i;
        return -1;
    };
    // The stick pushed against one: he hops on, once. Not pushed far, away from it, or one out of reach: not.
    post(0.77, 0);
    const int at = taps_in(60, 0, 1);
    CHECK(at >= 6 && at <= 24);
    post(0.77, 0);
    CHECK(taps_in(60, 0, 0.4f) < 0);
    post(0.77, 0);
    CHECK(taps_in(60, 1, 0) < 0);
    post(1.2, 0);
    CHECK(taps_in(60, 0, 1) < 0);
    // A pot is not one.
    start(), link_is(0), put(kPot + 0x18, 0.77, 0);
    CHECK(taps_in(60, 0, 1) < 0);
    // A at one, standing: on it.
    post(1.2, 0);
    CHECK(taps(1.2, 0));

    // On it, the stick held as it got him up: he stays. Another way, or let go and pushed again: down, after a moment.
    const auto on = [&] {
        post(0.77, 0), taps_in(24, 0, 1), put(kPot + 0x18, 0, 0), wf(kPot + 0x1C, -0.9), link_is(3, 10);
    };
    on();
    for (int i = 0; i < 80; i++) {
        frame(0, 0, 0, 1);
        CHECK(!hops());
    }
    for (const bool let_go : {true, false}) {
        on();
        for (int i = 0; i < 20; i++) frame(0, 0, 0, let_go ? 0.0f : 1.0f);
        int off = -1;
        for (int i = 0; i < 40 && off < 0; i++) {
            frame(0, 0, 0, let_go ? 1.0f : -1.0f);
            if (hops()) off = i;
        }
        CHECK(off >= 12 && off <= 18);
    }
    // (a light push only turns him; the stylus is the game's own)
    on();
    for (int i = 0; i < 20; i++) frame(0, 0, 0, 0);
    CHECK(!hops());
    for (int i = 0; i < 60; i++) {
        frame(0, 0, 0.4f, 0);
        CHECK(!hops());
    }
    // A: at once, the stick pushed or not.
    for (const float x : {0.0f, 1.0f}) {
        on();
        for (int i = 0; i < 20; i++) frame(0, 0, 0, 0);
        const Frame f = frame(ntr::KeyA, ntr::KeyA, x, 0);
        CHECK(f.walks && !f.rolls && hops() && !hops());
        CHECK(!frame(0, 0, 0, 0).tap);
    }
    // Button actions off: the game's own.
    on(), padhooks::set_active(false);
    CHECK(!hops());
    padhooks::set_active(true);
}

// Locked on to something to his right, 3 units off: he looks at it after his update and walks as pushed in the next; the
// sword and a throw go its way.
static void test_locked() {
    static uint8_t* pages[1 << 20] = {};
    const auto face = [] {
        NtrCpu c = {};
        c.read_pages = c.write_pages = pages;
        ph_pad_face(&c);
        return rd(prompt::kPlayerAngle, 2);
    };
    const padhooks::Locked to{1.5707963f, 3.0f};
    start(), link_is(0), padhooks::set_lock(nullptr);
    for (int i = 0; i < 20; i++) frame(0, 0, 0, 0);
    frame(0, 0, 0, 1);
    const uint32_t run = rd(kPlayer + 0x58, 4);
    CHECK(face() == 0);
    padhooks::set_lock(&to);
    CHECK(frame(0, 0, 0, 1).walks);
    CHECK(rd(kPlayer + 0x58, 4) < run && rd(kPlayer + 0x6A, 2) == 0);  // (slower past it, still the way he is steered)
    CHECK(face() == 0x4000);
    frame(0, 0, 0, 1);
    CHECK(rd(prompt::kPlayerAngle, 2) == 0);
    CHECK(face() == 0x4000);
    frame(0, 0, 1, 0);
    CHECK(rd(kPlayer + 0x58, 4) == run);  // (towards it: a run)
    float x = 0, y = 0;
    CHECK(padhooks::link_facing(x, y) && x > 0.99f);
    wr(prompt::kPlayerAngle, 0, 2);
    for (int i = 0; i < 6; i++) frame(0, 0, 0, 0);
    frame(ntr::KeyB, ntr::KeyB, 0, 0);
    CHECK(slashes() && rd(prompt::kPlayerAngle, 2) == 0x4000);
    // Not in the middle of something else.
    link_is(4), wr(prompt::kPlayerAngle, 0, 2);
    CHECK(face() == 0);
    link_is(0), padhooks::set_active(false);
    CHECK(face() == 0);
    padhooks::set_active(true);
    constexpr uint32_t kBomb = 0x424F4D42;
    double tx = 0, tz = 0;
    carry(kBomb, true);
    CHECK(dropped(ntr::KeyA, 0, 0, tx, tz) == 1 && at(tx, tz, 3, 0));
    CHECK(dropped(ntr::KeyA, 0, 1, tx, tz) == 1 && at(tx, tz, 3, 0));
    padhooks::set_lock(nullptr);
    CHECK(dropped(ntr::KeyA, 0, 0, tx, tz) == 1 && at(tx, tz, 0, 8));
}

// The stick's speed: the game's own rule for a touch just begun (its square, less 1) on the distance asked.
static void test_speed() {
    const auto speed = [](float tilt) {
        const double d = padhooks::stick_distance(tilt) / 4096.0 / 80.0;
        return std::clamp(d * d - 1.0, 0.0, 1.0);
    };
    CHECK(std::abs(speed(0.25f) - 0.36) < 0.01);  // (a walk, at the edge of the dead zone)
    CHECK(speed(0.83f) == 1.0 && speed(1.0f) == 1.0 && speed(1.4f) == 1.0);
    for (float t = 0.25f; t < 0.8f; t += 0.05f) CHECK(speed(t + 0.05f) > speed(t));
}

int main() {
    library["isle_main"].push_back({1, {{3, 3, 4}, {6, 5, 6}}});
    padhooks::set_active(true), padhooks::set_map_types(&types), padhooks::set_release(ph::Release::Usa);

    test_walking();
    test_carrying();
    test_places();
    test_tap_height();
    test_speed();
    test_kept();
    test_posts();
    test_locked();

    // A pot, a map object: where it is, also well to his side. A pot set down (an actor) there too.
    start(), put(kPot + 0x18, 1.2, 67);
    CHECK(taps(1.2, 67));
    start(), actor(4, 1.2, 67);
    CHECK(taps(1.2, 67));
    // An enemy he faces keeps A from either; one that is gone from sight does not.
    for (const bool set_down : {false, true}) {
        for (const auto& [ed, ea, pd, pa] : {std::array{2.3, -5.0, 1.2, 67.0}, {2.3, -13.0, 0.9, 57.0}, {1.7, 0.0, 1.5, 67.0}, {1.4, 0.0, 0.85, 82.0}}) {
            start(), actor(2, ed, ea);
            set_down ? actor(4, pd, pa) : put(kPot + 0x18, pd, pa);
            CHECK(taps(ed, ea));
            start(), actor(2, ed, ea, false);
            set_down ? actor(4, pd, pa) : put(kPot + 0x18, pd, pa);
            CHECK(taps(pd, pa));
        }
    }
    start(), actor(2, 2.3, 0), put(kPot + 0x18, 1.0, 10);
    CHECK(taps(1.0, 10));
    // A person or a pot, the nearer; not a rupee before the pot the prompt names; alone, the pads' own aim takes it.
    start(), actor(5, 2.0, 0), put(kPot + 0x18, 1.0, 0);
    CHECK(taps(1.0, 0));
    start(), actor(5, 0.9, 0), put(kPot + 0x18, 1.9, 0);
    CHECK(taps(0.9, 0));
    start(), actor(0, 0.8, 0), put(kPot + 0x18, 1.3, 10);
    CHECK(taps(1.3, 10));
    start(), actor(0, 1.5, 0);
    CHECK(taps(1.5, 0));
    start(), actor(5, 4.0, 0);  // (past the prompt's reach, and walked to as before)
    CHECK(taps(4.0, 0));
    // Between two as good as each other, the one the prompt holds. A bomb he has set is not what A is for.
    start(), put(kPot + 0x18, 1.2, 10), actor(4, 1.1, -30);
    CHECK(taps(1.2, 10));
    start(), put(kPot + 0x18, 20, 0), actor(4, 1.1, -30);
    prompt::Chooser chooser;
    chooser.frame([](uint32_t a) { return rd(a & ~3u, 4); }, types, 0, 0, 0, true);
    put(kPot + 0x18, 1.2, 10);
    CHECK(taps(1.1, -30));
    chooser.reset();
    start(), actor(4, 0.8, -20, true, 0x424F4D42u), actor(2, 2.0, 0);
    CHECK(taps(2.0, 0));
    // A candle is blown at, which no tap does: A is the pads' own aim's, an enemy's or a step's.
    start(), put(kCandle + 0x18, 1.0, 0), actor(2, 2.0, 40);
    CHECK(taps(2.0, 40));
    // An enemy against his side or his back is struck; not one a step off there or on another level, nor a rupee there. One
    // ahead of him, as near, comes first.
    for (const double deg : {62.0, -90.0, 180.0}) {
        start(), actor(2, 1.2, deg);
        CHECK(taps(1.2, deg));
        start(), actor(2, 1.9, deg);
        CHECK(!taps(1.9, deg));
        start(), actor(0, 1.2, deg);
        CHECK(!taps(1.2, deg));
        start(), actor(2, 1.2, deg), wf(0x02300800 + 0x4C, -1.2);
        CHECK(!taps(1.2, deg));
        start(), actor(2, 0.5, deg), actor(2, 1.3, 0);
        CHECK(taps(1.3, 0));
    }
    // The Europe release: the same.
    padhooks::set_release(ph::Release::Europe);
    start(), put(kPot + 0x18, 1.2, 0);
    CHECK(taps(1.2, 0));
    // In Korea, fall back to actor targeting.
    padhooks::set_release(ph::Release::Korea);
    start(), put(kPot + 0x18, 1.2, 0), actor(5, 2.5, 20);
    CHECK(taps(2.5, 20));
    padhooks::set_release(ph::Release::Usa);
    CHECK(taps(1.2, 0));

    // Gongoron's strike (set_strike): one tap on whom it is for, and none off the screen, on a button, or as Link.
    start(), actor(2, 3, 90), actor(2, 20, 90), actor(2, 5.5, 180);
    wr(0x027E0FCC, 0x02100300, 4), wr(0x027E0FD8, 0x02100100, 4), wr(0x02100104, 0x02100300, 4);
    const uint32_t near_ = 0x02300800, far_ = near_ + 0x400, portrait = near_ + 0x800;
    CHECK(strike_taps(near_, 176, 96) && padhooks::strike_refused() == 0);
    CHECK(!strike_taps(near_, 176, 96, false));  // (the same strike still: no second tap)
    CHECK(strike_taps(near_, 176, 96));
    CHECK(!strike_taps(far_, 0, 0) && padhooks::strike_refused() == far_);
    CHECK(!strike_taps(portrait, 0, 0) && padhooks::strike_refused() == portrait);
    padhooks::set_strike(-1);
    CHECK(padhooks::strike_refused() == 0);
    wr(0x027E0FCC, 0x02100200, 4);
    CHECK(!strike_taps(near_, 176, 96));
    padhooks::set_strike(-1);

    if (failures) std::fprintf(stderr, "test_pad_interact: %d failures\n", failures);
    else std::printf("test_pad_interact: all passed\n");
    return failures ? 1 : 0;
}
