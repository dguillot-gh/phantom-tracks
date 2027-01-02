// The item-aware aiming adapter (frontend/src/st_aim.cpp): the equipped item read from the game into an AimCtx.
// The item lives in the gameplay ItemManager, two hops from the player struct (the struct's +0x2C -> the
// manager's +0x00). The struct carries a twin manager at +0x28, the scene-init/course one: the save import
// writes the stored equip into it at load, then it sits dormant through gameplay, so reading it (as the
// adapter once did) reports its resting 0 - Nothing, which maps to the Whirlwind - whatever is equipped,
// and the Boomerang's Path profile never engages. The struct's +0x04 is not an item field either: it sat
// at 0 through a whole boot (and read garbage once, at a scene change). Fake memory throughout: the live
// manager at +0x2C, the dormant twin at +0x28 holding first Nothing and then the import artefact, the old
// field holding first 0 and then the scene-change garbage.
#include <cstdint>
#include <cstdio>
#include <map>

#include "ntr/runtime.hpp"
#include "st_aim.hpp"
#include "st_hooks.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

// Button actions' hooks (st_pad.cpp) report Link's place and the way he faces; the test stands in for them.
namespace st {
bool link_on_screen(int& x, int& y) {
    x = 128, y = 100;
    return true;
}
bool link_facing(float& x, float& y) {
    x = 0.0f, y = -1.0f;
    return true;
}
}  // namespace st

namespace {
constexpr uint32_t kPlayerPtr = 0x027E0CE0;       // where the game keeps the player struct's address
constexpr uint32_t kPlayer = 0x02000100;          // the player struct
constexpr uint32_t kItemManager = 0x02000200;     // the gameplay ItemManager (the struct's +0x2C)
constexpr uint32_t kDormantManager = 0x02000300;  // the scene-init/course twin (the struct's +0x28)

std::map<uint32_t, uint32_t> g_mem;
uint32_t peek(uint32_t addr) {
    const auto it = g_mem.find(addr);
    return it == g_mem.end() ? 0 : it->second;
}

// One frame with R held and Link free to move: the context the adapter reads.
ntr::AimCtx frame() { return st::aim::context(peek, ntr::KeyR, true, nullptr, 0); }
}  // namespace

static void test_item_from_item_manager() {
    g_mem.clear();
    g_mem[kPlayerPtr] = kPlayer;
    g_mem[kPlayer + 0x04] = 0;  // (the field the adapter once read: 0 whatever is equipped)
    g_mem[kPlayer + 0x2C] = kItemManager;
    g_mem[kItemManager + 0x00] = 1;  // the Boomerang
    g_mem[kPlayer + 0x28] = kDormantManager;
    g_mem[kDormantManager + 0x00] = 0;  // (the dormant twin at rest: Nothing)
    ntr::AimCtx c = frame();
    CHECK(c.item == 1);
    CHECK(c.item_out);
    CHECK(c.profile == ntr::AimProfile::Path);
    CHECK(c.range_px == 128);
    // The old field at its scene-change garbage (1346917453, seen in a boot's log): the item does not move.
    g_mem[kPlayer + 0x04] = 1346917453;
    c = frame();
    CHECK(c.item == 1 && c.profile == ntr::AimProfile::Path);
    // The Whirlwind: Radial at 64 px (nearer, Link turns too slowly), and it needs the microphone.
    g_mem[kItemManager + 0x00] = 0;
    c = frame();
    CHECK(c.item == 0 && c.profile == ntr::AimProfile::Radial && c.radius_px == 64 && c.needs_mic);
    // The import artefact: the dormant twin now holds the save's stored Boomerang (1), as it does through
    // the load window, while the live manager has the Whip (2) equipped. The adapter reads the live one.
    g_mem[kDormantManager + 0x00] = 1;
    g_mem[kItemManager + 0x00] = 2;
    c = frame();
    CHECK(c.item == 2 && c.profile == ntr::AimProfile::Reticle);
}

static void test_item_missing() {
    g_mem.clear();
    g_mem[kPlayerPtr] = kPlayer;
    g_mem[kPlayer + 0x2C] = 0;  // no gameplay ItemManager yet (the title, transitions)
    g_mem[kPlayer + 0x28] = kDormantManager;
    g_mem[kDormantManager + 0x00] = 1;  // (the dormant twin holding an item does not stand in for it)
    ntr::AimCtx c = frame();
    CHECK(c.item == -1 && c.profile == ntr::AimProfile::None);
    g_mem.clear();  // no player struct either
    c = frame();
    CHECK(c.item == -1 && c.profile == ntr::AimProfile::None);
}

// The Whip Race and the Pirate Hideout keep an item out: aimed without L or R there, and only there.
static void test_game_holds_item() {
    g_mem.clear();
    CHECK(!st::aim::game_holds_item(56, peek) && !st::aim::game_holds_item(59, peek));  // (put away)
    g_mem[0x027E057C] = 0x304;
    CHECK(st::aim::game_holds_item(56, peek) && st::aim::game_holds_item(59, peek));
    CHECK(st::aim::reach(56, 2, 64) == 320.0f && st::aim::reach(56, 3, 96) == 96.0f && st::aim::reach(0, 2, 64) == 64.0f);
    CHECK(!st::aim::game_holds_item(74, peek) && !st::aim::game_holds_item(-1, peek));
    g_mem[0x027E057C] = 4;
    CHECK(!st::aim::game_holds_item(56, peek));
}

// Dizziness off (st_hooks.hpp) and the Swordsman's Scroll, as the game counts: two spins make 4, the third (3 or more)
// is the great spin, which adds 5 as it ends; never dizzy (7), however many follow.
static void test_no_dizziness() {
    constexpr uint32_t o = 0x02200000;
    std::map<uint32_t, uint32_t> m{{st::kDizzy, o}, {o + 4, 0x027E0478}, {o + 8, 0x027E05CC}, {o + 0x30, 0x000F0000}};
    const auto peek = [&](uint32_t a) { return m.count(a) ? m[a] : 0u; };
    const auto poke = [&](uint32_t a, uint32_t v) { m[a] = v; return true; };
    const auto meter = [&] { return int(m[o + 0x30] & 0xFFFF); };
    const auto step = [&](uint32_t state, uint32_t add) {
        m[o + 0x68] = state, m[o + 0x30] += add;
        CHECK(meter() < 7 || state == 38 || state == 39);
        st::no_dizziness(peek, poke);
        CHECK(m[o + 0x30] >> 16 == 0x000F);  // (its timer, the other half)
    };
    m[o + 0x2C] = 0;  // (filled by spins)
    for (uint32_t great : {38u, 39u, 38u}) {
        m[o + 0x30] = 0x000F0000;
        step(36, 2), step(37, 2);
        CHECK(meter() == 4);
        step(great, 0);
        CHECK(meter() == 0);
        m[o + 0x30] += 5;
        CHECK(meter() < 7);
        st::no_dizziness(peek, poke);
    }
    for (int spin = 0; spin < 10; ++spin) step(36, 2);  // (without the scroll: spin after spin)
    m[o + 0x2C] = 1, m[o + 0x30] = 0x000F0002;          // (rolls)
    st::no_dizziness(peek, poke);
    CHECK(meter() == 0);
    m[o + 4] = 0, m[o + 0x30] = 0x000F0006;  // (not Link's: left alone)
    st::no_dizziness(peek, poke);
    CHECK(meter() == 6);
}

int main() {
    test_no_dizziness();
    test_game_holds_item();
    test_item_from_item_manager();
    test_item_missing();
    if (failures) {
        std::fprintf(stderr, "aim: %d check(s) failed\n", failures);
        return 1;
    }
    std::printf("aim: all checks passed\n");
    return 0;
}
