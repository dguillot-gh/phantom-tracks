// The randomizer's swap of what a chest holds (Phantom Hourglass; USA, overlay 14). A chest that is opened is asked for
// its item by its own function (0x02125850), which ends by reading the item's number from the chest (+0x24); the
// number then decides the picture, the message and what Link gets. Only that answer is changed: nothing is written
// into the game's memory. Which chest: the course, the map of its grid Link is on, and the chest's number there
// (+0x34), the one its "opened" mark is kept under in the save, so the mark does not depend on the item.
// Pure: the game's memory through `peek8` / `peek32` (tests/test_rando_chest.cpp). The hook: ph_hooks.cpp, hooks.txt.
#pragma once

#include <cstdint>
#include <cstdio>

namespace ph::rando_chest {

constexpr uint32_t kMapManager = 0x027E0E60u;  // -> the MapManager; +0 -> the course (+0 its index, +0x1C/+0x1D the
                                               // place x, y in its 10x10 grid of map numbers at +0x20)
constexpr int kItems = 0x88;                   // (the item numbers of the game's own table end below this)

struct Chest {
    int course = -1, map = -1, mark = -1;
    bool operator==(const Chest& o) const { return course == o.course && map == o.map && mark == o.mark; }
};
struct Swap {
    Chest chest;
    int item = -1;
};

constexpr bool in_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }

// The chest at `obj`; course -1 if the game is not on a map.
template <class Peek8, class Peek32>
Chest chest_at(uint32_t obj, const Peek8& peek8, const Peek32& peek32) {
    const uint32_t mm = peek32(kMapManager);
    const uint32_t course = in_ram(mm) ? peek32(mm) : 0;
    if (!in_ram(course) || !in_ram(obj)) return {};
    const uint32_t x = peek8(course + 0x1C), y = peek8(course + 0x1D);
    if (x > 9 || y > 9) return {};
    const int mark = int16_t(uint16_t(peek8(obj + 0x34) | peek8(obj + 0x35) << 8));
    return {int(peek32(course)), int(peek8(course + 0x20 + x * 10 + y)), mark};
}

// A test's swap, "course,map,mark=item" ("17,11,0=24"); false if it is anything else.
inline bool parse_swap(const char* text, Swap& out) {
    Swap s;
    char rest = 0;
    if (!text || std::sscanf(text, "%d,%d,%d=%d%c", &s.chest.course, &s.chest.map, &s.chest.mark, &s.item, &rest) != 4) return false;
    if (s.chest.course < 0 || s.chest.map < 0 || s.chest.mark < 0 || s.item < 0 || s.item >= kItems) return false;
    out = s;
    return true;
}

}  // namespace ph::rando_chest
