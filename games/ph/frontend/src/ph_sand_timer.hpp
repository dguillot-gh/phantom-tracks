// The Phantom Hourglass's sand and time, which the game shows on the DS's map screen in the Temple of the Ocean King (its
// top left corner): in the Single layout that screen is only the small minimap, so they are drawn at the top centre of the
// picture, with the game's own pictures (ph_adventure_art.hpp, kPicTimer...). Read from the map screen's sprites, so it is
// there exactly while the game shows it, with its own time, sand and colour, on both releases.
//
// The sprites (mapDungeon.bin, cells 11 to 25; 29 to 39 the same digits in red, for the last of the sand): a 32x32
// hourglass (four pictures, 4 tile numbers apart), the digits 16x16 and a colon 8x16. The digits' tile numbers follow each
// other, 0 to 9 and the colon, 16 after the first hourglass's, wherever the game put them in video memory.
// Header only (tests/test_sand_timer.cpp).
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "obj_rect.hpp"

namespace ph::sand_timer {

struct Timer {
    bool shown = false;
    bool low = false;           // the red digits
    int glass = 0;              // which of the four hourglasses
    int minutes = 0, seconds = 0;
    bool operator==(const Timer&) const = default;
};

// `parts`, if given: the timer's own sprites among them (their places in `map_objs`).
inline Timer read(const std::vector<ntr::ObjRect>& map_objs, std::vector<size_t>* parts = nullptr) {
    if (parts) parts->clear();
    constexpr int kCorner = 40;  // (the timer's row: the top of the screen)
    const auto tile = [](const ntr::ObjRect& o) { return int(o.a2 & 0x3FF); };
    const auto is = [](const ntr::ObjRect& o, int w, int h) { return !o.affine && o.palette >= 0 && o.w() == w && o.h() == h && o.y0 < kCorner; };
    for (const ntr::ObjRect& colon : map_objs) {
        if (!is(colon, 8, 16)) continue;
        const int zero = tile(colon) - 10;
        const ntr::ObjRect* glass = nullptr;
        std::vector<const ntr::ObjRect*> digits;
        for (const ntr::ObjRect& o : map_objs) {
            const int g = tile(o) - (zero - 16);
            if (is(o, 32, 32) && o.x0 < colon.x0 && g >= 0 && g < 16 && g % 4 == 0) glass = &o;
            if (is(o, 16, 16) && o.y0 == colon.y0 && o.palette == colon.palette && tile(o) >= zero && tile(o) < zero + 10) digits.push_back(&o);
        }
        if (!glass || digits.size() < 3 || digits.size() > 4) continue;
        std::sort(digits.begin(), digits.end(), [](const auto* a, const auto* b) { return a->x0 < b->x0; });
        const size_t n = digits.size();
        if (digits[n - 3]->x0 >= colon.x0 || digits[n - 3]->x1 < colon.x0 || digits[n - 2]->x0 < colon.x0) continue;  // (one right before the colon, two after)
        const auto d = [&](size_t i) { return tile(*digits[i]) - zero; };
        Timer t;
        t.shown = true, t.low = colon.palette != glass->palette, t.glass = (tile(*glass) - (zero - 16)) / 4;
        t.seconds = d(n - 2) * 10 + d(n - 1), t.minutes = d(n - 3) + (n == 4 ? d(0) * 10 : 0);
        if (parts) {
            for (const ntr::ObjRect* o : digits) parts->push_back(size_t(o - map_objs.data()));
            parts->push_back(size_t(&colon - map_objs.data())), parts->push_back(size_t(glass - map_objs.data()));
        }
        return t;
    }
    return {};
}

// While the big timer is up, the small one is taken off the minimap: its sprites are hidden as the game hands them over
// (ph_text_oam_flush), marked with the mosaic bit, which the game's own hidden sprites do not have, so the time can still
// be read from them.
constexpr uint16_t kTakenOff = 0x1200, kTakenOffMask = 0x1300;
constexpr uint16_t take_off(uint16_t a0) { return uint16_t((a0 & ~kTakenOffMask) | kTakenOff); }
// A sprite as it was before it was taken off (any other: as it is).
constexpr uint16_t put_back(uint16_t a0) { return (a0 & kTakenOffMask) == kTakenOff ? uint16_t(a0 & ~kTakenOffMask) : a0; }

}  // namespace ph::sand_timer
