// Astrid's basement (Isle of Ember): the map on the wall by her door, where the island's three torches are marked. The
// only thing the game takes there is three taps, and there is no way back out without them. With a controller or the
// keyboard they are made for the player (the "Auto Puzzle Solve" setting; map_tap_runner.hpp), or by hand with the pointer.
// Header only (tests/test_torch_map.cpp).
//
// What the game does (USA ov020, a map object's class; Europe's lies 0xA0 further, the same code; Korea's has a class of
// its own address, matched by its routines and seen in the running game):
// - The object's state (+8): 3 its text is up; 4 it takes taps; 5 it judges them, half a second after the third; 6 and 7
//   say whether they were right; 8 solved, the door's scene; 0 as before. It leaves 3 for 4 only once the adventure's flag
//   of its puzzle is set (Kayo has told the secret: 0x43), else it just closes. So nothing can be marked too early, and
//   nothing here has to ask: state 4 is the game's own word that it may be solved.
// - A tap counts when the stylus goes down (u16 +0x64: how many so far), and within 14 pixels of a place it is that
//   place's (+0x88, one word a tap: which, or -1).
// - The places are in a table before the class's routines, 32 bytes a puzzle (u32 +0x68: which): their number, then x, y.
#pragma once

#include "ph_game_memory.hpp"

#include <cstdint>

#include "map_tap_runner.hpp"

namespace ph::torch_map {

constexpr int kCourse = 13, kMap = 20;         // isle_flame, the basement
constexpr uint32_t kObjects = 0x027E0F68u;     // -> +0xC the map's objects, u16 +0x10 how many
constexpr uint32_t kSetState = 0x80;           // one of the class's routines, in their list
// Where the class's routines are listed (from, to), and how far before the list that one is.
struct Class {
    uint32_t lo = 0, hi = 0, to_set_state = 0;
};
constexpr Class class_for(Release release) {
    if (game_memory::has_western_layout(release)) return {0x02178800u, 0x02179500u, 0x56C4};
    if (release == Release::Korea) return {0x02179DA4u, 0x02179DA8u, 0x5764};
    return {};
}
constexpr uint32_t kToTable = 0x48;            // the table, before the list
constexpr uint32_t kTakesTaps = 4, kAsks = 3, kRight = 6;  // its states: waiting for the taps; its words before, and after three right ones

template <class Peek32>
ntr::MapTapPuzzle read(int course, int map, Peek32&& peek32, Release release) {
    ntr::MapTapPuzzle out;
    const Class known = class_for(release);
    if (!known.lo || course != kCourse || map != kMap) return out;
    const auto ram = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u && (a & 3) == 0; };
    const uint32_t om = peek32(kObjects);
    const uint32_t list = ram(om) ? peek32(om + 0xC) : 0, count = ram(list) ? peek32(om + 0x10) & 0xFFFFu : 0;
    for (uint32_t i = 0; i < count && i < 512; i++) {
        const uint32_t obj = peek32(list + 4 * i);
        if (!ram(obj)) continue;
        const uint32_t state = peek32(obj + 8);
        if (state != kTakesTaps && state != kAsks && state != kRight) continue;
        const uint32_t cls = peek32(obj);
        if (!ram(cls) || cls < known.lo || cls >= known.hi || (peek32(cls + kSetState) & ~1u) != cls - known.to_set_state) continue;
        if (state != kTakesTaps) return out.text = true, out;
        const uint32_t puzzle = peek32(obj + 0x68);
        if (puzzle > 1) return out;
        const uint32_t row = cls - kToTable + 32 * puzzle;
        const uint32_t n = peek32(row) & 0xFFFFu;
        if (n == 0 || n > 3) return out;
        out.taken = int(peek32(obj + 0x64) & 0xFFFFu);
        for (uint32_t k = 0; k < n; k++) {
            out.targets[k] = {int(peek32(row + 4 + 8 * k)), int(peek32(row + 8 + 8 * k)), false};
            if (out.targets[k].x < 0 || out.targets[k].x > 255 || out.targets[k].y < 0 || out.targets[k].y > 191) return out;
        }
        for (uint32_t t = 0; t < 3 && int(t) < out.taken; t++)
            if (const uint32_t hit = peek32(obj + 0x88 + 4 * t); hit < n) out.targets[hit].done = true;
        out.count = n, out.open = true;
        return out;
    }
    return out;
}

}  // namespace ph::torch_map
