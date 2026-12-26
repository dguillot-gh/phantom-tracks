// Spirit Tracks's two doors that want a symbol drawn, for a player without a stylus: the one that takes the pen now, which
// symbol belongs on it, and whether the player may have it drawn (symbol_draw.hpp plays the line, the game judges it).
// USA addresses. Header only (tests/test_st_symbols.cpp).
//
// What the game does (ov033, map object DOPA): the door's state is at +0x50 (0 closed, 3 the touch screen takes the pen, 5
// it judges, 6 and 7 it opens, 4 open), the symbol's kind at +0x4C. It takes one line and judges it when the pen lifts, by
// the DS's pattern recogniser: its symbol among the best three guesses, at 0.70 (the Z of the Tower of Spirits, 10th floor)
// or 0.65 (the figure eight of the Ocean Sanctuary). The game keeps no flag of the player having seen either clue: the story
// says when they may have it drawn (kOceanStory, kTowerStory).
#pragma once

#include <cstdint>

#include "symbol_draw.hpp"

namespace st::symbols {

using P = ntr::SymbolPoint;

// (the lines of the game's own prototypes, ov033)
inline constexpr P kZAt[] = {{0, 0}, {60, 0}, {0, 60}, {60, 60}};
inline constexpr P kEightAt[] = {{30, 30}, {45, 0}, {60, 30}, {45, 60}, {30, 30}, {15, 0}, {0, 30}, {15, 60}, {30, 30}};
inline constexpr ntr::Symbol kZ{"symbol", kZAt, 4}, kEight{"symbol", kEightAt, 9};

enum Kind : uint32_t { kKindEight = 5, kKindZ = 6 };

// Story flags. The Ocean's: set as Carben goes ahead to the Ocean Sanctuary. The Tower's: the blue door of the same floor is
// open, the way to the tablet that tells of the symbol.
constexpr int kOceanStory = 0x4D, kTowerStory = 0x14B;

constexpr uint32_t kMapObjects = 0x027E0CE8u;  // gpMapObjManager: +0 the table, +4 its end
constexpr uint32_t kStoryFlags = 0x027E09B8u;  // -> +0x14: u32[32]
constexpr uint32_t kDoorClass = 0x02121794u, kTakesPen = 3;
constexpr ntr::SymbolPlace kPlace{128, 100, 80};

// The door taking the pen now, its options empty if the player draws it by hand.
template <class Peek32>
ntr::SymbolPage page(const Peek32& peek) {
    ntr::SymbolPage p;
    const auto ram = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u && (a & 3) == 0; };
    const auto story = [&](int flag) {
        const uint32_t at = peek(kStoryFlags);
        return ram(at) && (peek(at + 0x14 + 4 * uint32_t(flag >> 5)) >> (flag & 31) & 1) != 0;
    };
    const uint32_t om = peek(kMapObjects);
    if (!ram(om)) return p;
    const uint32_t at = peek(om), end = peek(om + 4);
    if (!ram(at) || !ram(end) || end < at || end - at > 0x1000u) return p;
    for (uint32_t a = at; a < end; a += 4) {
        const uint32_t obj = peek(a);
        if (!ram(obj) || peek(obj) != kDoorClass || peek(obj + 0x50) != kTakesPen) continue;
        const uint32_t kind = peek(obj + 0x4C);
        p.open = true, p.id = obj, p.place = kPlace;
        if (kind == kKindZ && story(kTowerStory)) p.options[p.count++] = &kZ;
        if (kind == kKindEight && story(kOceanStory)) p.options[p.count++] = &kEight;
        break;
    }
    return p;
}

}  // namespace st::symbols
