// Phantom Hourglass's pages that want a symbol drawn (ph_assist.hpp, draw_spot), for a player without a stylus: which symbol
// belongs on the one that is up, and whether they may have it drawn (symbol_draw.hpp plays the lines, the game judges them).
// USA addresses. Header only (tests/test_symbols.cpp).
//
// What the game does (read from ov014 and ov026):
// - A symbol door takes one line inside x 60 to 196, y 32 to 176 and judges it when the pen lifts, by the DS's pattern
//   recogniser: its symbol among the best three guesses, at 0.70 (the temple's) or 0.80 (the ruins').
// - The temple's door (Temple of the Ocean King; the class at 0x0217AA5C) has two: the hourglass, always taken, and the
//   Triforce, taken only once the adventure flag in its map entry (+0x28: 0x21, Zauz has shown the crest) is set.
//   Which ones is a table by the door's variant (+0x124). The ruins' (0x021566E8) has one, its kind at +0xB0.
// - The number sign by Oshus's sword door judges all that was drawn since its last Rewrite each time the pen lifts, inside
//   x 16 to 240, y 24 to 170, and only opens on the right number: a wrong one does nothing at all.
#pragma once

#include <bit>
#include <cstdint>

#include "clue_memory.hpp"
#include "ph_assist.hpp"
#include "setting_defaults.hpp"
#include "symbol_draw.hpp"

namespace ph::symbols {

using P = ntr::SymbolPoint;

// The lines of the game's own prototypes (ov003), one that is drawn without lifting the pen where there is one.
inline constexpr P kHourglassAt[] = {{0, 0}, {60, 0}, {0, 60}, {60, 60}, {0, 0}};
inline constexpr P kTriforceAt[] = {{30, 0}, {0, 50}, {30, 50}, {15, 25}, {45, 25}, {30, 50}, {60, 50}, {30, 0}};
inline constexpr P kRuinsAt[] = {{1, 4}, {63, 2}, {60, 62}, {26, 26}, {1, 62}, {1, 3}};
inline constexpr P k0At[] = {{24, 1}, {11, 15}, {17, 52}, {36, 63}, {51, 37}, {43, 3}, {24, 0}};
inline constexpr P k1At[] = {{31, 0}, {32, 62}};
inline constexpr P k2At[] = {{18, 19}, {13, 7}, {30, 0}, {47, 21}, {13, 63}, {50, 62}};
inline constexpr P k3At[] = {{16, 11}, {24, 0}, {44, 5}, {46, 24}, {26, 28}, {51, 50}, {32, 63}, {11, 52}};
inline constexpr P k4At[] = {{33, 0}, {12, 44}, {50, 44}, ntr::kPenUp, {34, 9}, {36, 63}};
inline constexpr P k5At[] = {{15, 2}, {49, 0}, ntr::kPenUp, {12, 2}, {16, 31}, {34, 28}, {50, 44}, {36, 63}, {14, 57}};
inline constexpr P k6At[] = {{29, 0}, {19, 30}, {20, 55}, {29, 63}, {44, 51}, {37, 36}, {19, 38}};
inline constexpr P k7At[] = {{10, 1}, {53, 0}, {25, 62}};
inline constexpr P k8At[] = {{39, 11}, {23, 0}, {14, 16}, {44, 37}, {48, 53}, {37, 63}, {19, 58}, {16, 38}, {43, 17}};
inline constexpr P k9At[] = {{46, 16}, {32, 0}, {15, 12}, {24, 31}, {46, 19}, {36, 61}};

template <size_t N>
constexpr ntr::Symbol symbol(const char* name, const P (&at)[N]) { return {name, at, N}; }
inline constexpr ntr::Symbol kHourglass = symbol("hourglass", kHourglassAt), kTriforce = symbol("Triforce", kTriforceAt),
                             kRuins = symbol("crest", kRuinsAt);
inline constexpr ntr::Symbol kDigits[10] = {symbol("0", k0At), symbol("1", k1At), symbol("2", k2At), symbol("3", k3At),
                                            symbol("4", k4At), symbol("5", k5At), symbol("6", k6At), symbol("7", k7At),
                                            symbol("8", k8At), symbol("9", k9At)};

// The kinds of door symbol the game knows (its own numbers; 0, a star, is on no door).
enum Kind : uint32_t { kKindRuins = 1, kKindTriforce = 2, kKindHourglass = 3 };

// The ruins' crest: the story flag the first knight sets as he sends Link to draw it on the corridor door. (The game keeps no
// flag of the five star tablets that show it: the port notices their texts, clues 0 to 4: clue_memory.hpp.)
constexpr int kRuinsStory = 0x4B;
constexpr uint32_t kRuinsClues = 0x1F;
inline constexpr ntr::ClueText::Line kClueTexts[] = {{21, 16, 20, 0}};  // (wisdom_dngn)

constexpr uint32_t kTempleDoor = 0x0217AA5Cu, kRuinsDoor = 0x021566E8u;  // the two doors' classes
constexpr uint32_t kTempleCounts = 0x021793DCu, kTempleKinds = 0x021793E0u;  // u16 a variant; two u32 a variant
constexpr ntr::SymbolPlace kDoorPlace{128, 104, 80}, kSignPlace{128, 98, 80};
constexpr ntr::TouchPoint kRewrite{true, assist::WallPicture::kMapX, assist::WallPicture::kMapY};

// The temple's crest is told by four tablets in the door's own room (course 37's map 7, floor B6): reading one sets its flag of
// that map, 0x0B to 0x0E. The game keeps them with the map, and in its save file.
constexpr uint32_t kTempleCourse = 37, kTempleMap = 7, kFirstTablet = 0x0B;
// (The game drops those flags when it is saved and loaded again, so the port keeps them too: clues 8 to 11.)
constexpr int kTablets = 4, kTabletClue = 8;
template <class Peek32>
uint32_t tablets_read(const Peek32& peek) {  // (as clues)
    const auto ram = [](uint32_t a) { return a >> 24 == 2; };
    const uint32_t manager = peek(0x027E0E60u), course = ram(manager) ? peek(manager) : 0;
    if (!ram(course) || peek(course) != kTempleCourse) return 0;
    const uint32_t maps = peek(course + 0xB0) & 0xFF;
    for (uint32_t i = 0; i < maps && i < 40; i++) {
        const uint32_t map = peek(course + 0xCC + 4 * i);  // (+1 its number, +0x20 its first 32 flags)
        if (ram(map) && (peek(map) >> 8 & 0xFF) == kTempleMap) return (peek(map + 0x20) >> kFirstTablet & 0xFu) << kTabletClue;
    }
    return 0;
}

// The page up now (its options empty: the player draws it by hand). `spot`: assist::draw_spot; `object`: the one it found;
// `flag(n)`: an adventure flag. `mode`: Auto Puzzle Solve; `clues`: the port's own (ClueMemory).
// The sign: the number its door wants (+0x64), Right away; else the D-pad picks one: whether the palm trees it stands for were
// counted, nobody can tell.
template <class Peek32, class Flag>
ntr::SymbolPage page(assist::DrawSpot spot, uint32_t object, const Peek32& peek, const Flag& flag, ntr::PuzzleSolve mode, uint32_t clues) {
    ntr::SymbolPage p;
    if (spot == assist::DrawSpot::None || !object) return p;
    p.open = true, p.id = object;
    if (spot == assist::DrawSpot::Sign) {
        const uint32_t right = peek(object + 0x64);
        if (mode == ntr::PuzzleSolve::Now && right < 10) p.options[p.count++] = &kDigits[right];
        else for (const ntr::Symbol& d : kDigits) p.options[p.count++] = &d;
        p.judged_once = false, p.clear = kRewrite, p.place = kSignPlace;
        return p;
    }
    p.place = kDoorPlace;
    // (a symbol the story allows: offered, or how many of its clues were found)
    const auto offer = [&](const ntr::Symbol& s, int found, int total) {
        if (mode == ntr::PuzzleSolve::Now || found >= total) p.options[p.count++] = &s;
        else if (mode == ntr::PuzzleSolve::Clues) p.found = found, p.total = total;
    };
    const uint32_t cls = peek(object);
    if (cls == kRuinsDoor) {
        if (peek(object + 0xB0) == kKindRuins && flag(kRuinsStory)) offer(kRuins, std::popcount(clues & kRuinsClues), 5);
    } else if (cls == kTempleDoor) {
        const uint32_t variant = peek(object + 0x124);
        if (variant != 0) return p;  // (the only one on any map)
        const uint32_t n = peek(kTempleCounts) & 0xFFFFu;
        const int learnt = int(peek(object + 0x28) & 0xFFFFu);
        for (uint32_t i = 0; i < n && i < 2; i++) {
            const uint32_t kind = peek(kTempleKinds + 4 * i);
            if (kind == kKindHourglass) offer(kHourglass, std::popcount((clues | tablets_read(peek)) & 0xFu << kTabletClue), kTablets);
            // (the newest one first: it is the way on)
            if (kind == kKindTriforce && learnt != 0 && flag(learnt)) p.first = p.count, p.options[p.count++] = &kTriforce;
        }
    }
    if (p.count) p.found = p.total = 0;  // (one of the two is known: nothing to look for)
    return p;
}

}  // namespace ph::symbols
