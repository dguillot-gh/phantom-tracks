// Spirit Tracks's two doors that want a symbol drawn, for a player without a stylus: the one that takes the pen now, which
// symbol belongs on it, and whether the player may have it drawn (symbol_draw.hpp plays the line, the game judges it).
// USA addresses. Header only (tests/test_st_symbols.cpp).
//
// What the game does (ov033, map object DOPA): the door's state is at +0x50 (0 closed, 3 the touch screen takes the pen, 5
// it judges, 6 and 7 it opens, 4 open), the symbol's kind at +0x4C. It takes one line and judges it when the pen lifts, by
// the DS's pattern recogniser: its symbol among the best three guesses, at 0.70 (the Z of the Tower of Spirits, 10th floor)
// or 0.65 (the figure eight of the Ocean Sanctuary). The game keeps no flag of the player having seen either clue: the story
// says when they may have it drawn (kOceanStory).
#pragma once

#include <bit>
#include <cstdint>

#include "clue_memory.hpp"
#include "setting_defaults.hpp"
#include "symbol_draw.hpp"

namespace st::symbols {

using P = ntr::SymbolPoint;

// (the lines of the game's own prototypes, ov033)
inline constexpr P kZAt[] = {{0, 0}, {60, 0}, {0, 60}, {60, 60}};
inline constexpr P kEightAt[] = {{30, 30}, {45, 0}, {60, 30}, {45, 60}, {30, 30}, {15, 0}, {0, 30}, {15, 60}, {30, 30}};
inline constexpr ntr::Symbol kZ{"symbol", kZAt, 4}, kEight{"symbol", kEightAt, 9};

enum Kind : uint32_t { kKindEight = 5, kKindZ = 6 };

// The Ocean's story flag: set as Carben goes ahead to the Ocean Sanctuary.
constexpr int kOceanStory = 0x4D;  // (the Tower's has none: whoever stands at it has come far enough)

// Their clues, noticed by the port (clue_memory.hpp): 0 to 5 the six statues around the Ocean Sanctuary's door, seen once Link
// has stood by them (they have neither text nor flag); 6 the tablet on the Tower's floor.
constexpr uint32_t kOceanClues = 0x3F, kTowerClues = 1u << 6;
inline constexpr ntr::ClueText::Line kClueTexts[] = {{13, 43, 43, 6}};  // (tower)
constexpr int kOceanScene = 50, kOceanRoom = 2;                         // f_water2
struct Spot { float x, z; };
inline constexpr Spot kStatues[6] = {{-24.5f, -1.5f}, {-12.5f, -15.5f}, {-12.5f, 13.5f}, {10.5f, -15.5f}, {24.5f, -1.5f}, {10.5f, 13.5f}};
constexpr float kNear = 5;
template <class Peek32>
uint32_t statues_near(const Peek32& peek, int scene, int room) {
    if (scene != kOceanScene || room != kOceanRoom) return 0;
    // (main RAM or DTCM: Link's own records are in the latter)
    const auto ram = [](uint32_t a) { return ((a >= 0x02000000u && a < 0x02400000u) || (a >= 0x027E0000u && a < 0x027E4000u)) && (a & 3) == 0; };
    const uint32_t players = peek(0x027E0CE0u), link = ram(players) ? peek(players + 0x40) : 0;
    const uint32_t at = ram(link) ? peek(link + 0x32C) : 0;  // (fixed point, 12 bits: x, y, z)
    if (!ram(at)) return 0;
    const float x = float(int32_t(peek(at))) / 4096, z = float(int32_t(peek(at + 8))) / 4096;
    uint32_t bits = 0;
    for (int i = 0; i < 6; i++) {
        const float dx = x - kStatues[i].x, dz = z - kStatues[i].z;
        if (dx * dx + dz * dz < kNear * kNear) bits |= 1u << i;
    }
    return bits;
}

constexpr uint32_t kMapObjects = 0x027E0CE8u;  // gpMapObjManager: +0 the table, +4 its end
constexpr uint32_t kStoryFlags = 0x027E09B8u;  // -> +0x14: u32[32]
constexpr uint32_t kDoorClass = 0x02121794u, kTakesPen = 3;
constexpr ntr::SymbolPlace kPlace{128, 100, 80};

// The door taking the pen now, its options empty if the player draws it by hand.
template <class Peek32>
ntr::SymbolPage page(const Peek32& peek, ntr::PuzzleSolve mode, uint32_t clues) {
    ntr::SymbolPage p;
    // (a symbol the story allows: offered, or how many of its clues were found)
    const auto offer = [&](const ntr::Symbol& s, uint32_t all) {
        const int found = std::popcount(clues & all), total = std::popcount(all);
        if (mode == ntr::PuzzleSolve::Now || found == total) p.options[p.count++] = &s;
        else if (mode == ntr::PuzzleSolve::Clues) p.found = found, p.total = total;
    };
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
        if (kind == kKindZ) offer(kZ, kTowerClues);
        if (kind == kKindEight && story(kOceanStory)) offer(kEight, kOceanClues);
        break;
    }
    return p;
}

}  // namespace st::symbols
