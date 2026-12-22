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
void ntr_call(NtrCpu* c, uint32_t) {
    const auto at = [&](uint32_t o) { return double(int32_t(rd(c->r[1] + o, 4))) / 4096.0; };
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

int main() {
    library["isle_main"].push_back({1, {{3, 3, 4}, {6, 5, 6}}});
    padhooks::set_active(true), padhooks::set_map_types(&types), padhooks::set_release(false);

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
    // The Europe release: the pads' own aim alone.
    padhooks::set_release(true);
    start(), put(kPot + 0x18, 1.2, 0), actor(5, 2.5, 20);
    CHECK(taps(2.5, 20));
    padhooks::set_release(false);
    CHECK(taps(1.2, 0));

    if (failures) std::fprintf(stderr, "test_pad_interact: %d failures\n", failures);
    else std::printf("test_pad_interact: all passed\n");
    return failures ? 1 : 0;
}
