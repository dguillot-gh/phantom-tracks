// The randomizer's chest (frontend/src/ph_rando_chest.hpp): which chest it is, and a test's swap read from text.
#include <cstdio>
#include <map>

#include "ph_rando_chest.hpp"

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x), ++failures; \
    } while (0)

using namespace ph::rando_chest;

int main() {
    std::map<uint32_t, uint8_t> mem;
    const auto peek8 = [&](uint32_t a) { return uint32_t(mem.count(a) ? mem[a] : 0); };
    const auto peek32 = [&](uint32_t a) { return peek8(a) | peek8(a + 1) << 8 | peek8(a + 2) << 16 | peek8(a + 3) << 24; };
    const auto poke32 = [&](uint32_t a, uint32_t v) {
        for (int i = 0; i < 4; i++) mem[a + i] = uint8_t(v >> 8 * i);
    };
    const uint32_t mm = 0x02206198, course = 0x022061B8, obj = 0x02251F80;
    CHECK(chest_at(obj, peek8, peek32) == Chest{});  // (no map: the title)
    poke32(kMapManager, mm), poke32(mm, course), poke32(course, 17);
    mem[course + 0x1C] = 1, mem[course + 0x1D] = 6, mem[course + 0x20 + 16] = 11;
    CHECK(chest_at(obj, peek8, peek32) == Chest{});  // (not a chest)
    poke32(obj, kSmall);
    poke32(obj + 0x34, 0xFA010000);  // (what follows the number is not part of it)
    CHECK((chest_at(obj, peek8, peek32) == Chest{17, 11, 0}));
    // The big ones' marks are a list of their own; the third kind's are in either.
    poke32(obj, kBig);
    CHECK((chest_at(obj, peek8, peek32) == Chest{17, 11, 0, true}));
    poke32(obj, kAppears), poke32(obj + 0x6C, 2);
    CHECK((chest_at(obj, peek8, peek32) == Chest{17, 11, 0, true}));
    poke32(obj + 0x6C, 1);
    CHECK((chest_at(obj, peek8, peek32) == Chest{17, 11, 0, false}));
    poke32(obj, kSmall);
    mem[obj + 0x34] = 0x23, mem[obj + 0x35] = 0x01;
    CHECK((chest_at(obj, peek8, peek32) == Chest{17, 11, 0x123}));
    mem[obj + 0x34] = mem[obj + 0x35] = 0xFF;  // (a chest with no mark)
    CHECK((chest_at(obj, peek8, peek32) == Chest{17, 11, -1}));
    CHECK(chest_at(0, peek8, peek32) == Chest{});
    mem[course + 0x1C] = 0xFF;
    CHECK(chest_at(obj, peek8, peek32) == Chest{});

    Swap s;
    CHECK(parse_swap("17,11,0=24", s) && s.chest == (Chest{17, 11, 0}) && s.item == 24);
    Swap b;
    CHECK(parse_swap("28,2,b0=25", b) && b.chest == (Chest{28, 2, 0, true}) && b.item == 25);
    CHECK(!parse_swap("28,2,b-1=25", b) && !parse_swap("28,2,c0=25", b) && b.item == 25);
    for (const char* bad : {"", "17,11,0", "17,11=24", "17,11,0=24x", "17,11,-1=24", "17,11,0=-1", "17,11,0=136", "a"}) CHECK(!parse_swap(bad, s));
    CHECK(!parse_swap(nullptr, s));
    CHECK(s.item == 24);  // (a bad text leaves it alone)

    if (failures) return std::fprintf(stderr, "%d check(s) failed\n", failures), 1;
    std::puts("rando chest: all checks passed");
    return 0;
}
