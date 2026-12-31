// The temple's sand and time (ph_sand_timer.hpp) with "HD text and menus" on: our own drawings of the four hourglasses,
// the digits and the colon, dark and red, taken from the sheet the 2D sprites use (ntr/hd_art.hpp, drawn by
// engine/tools/hd_art/timer.py) into one picture for the presenter. Plain work, no OpenGL (tests/test_sand_timer.cpp).
#pragma once

#include <cstdint>
#include <vector>

#include "ntr/hd_art.hpp"

namespace ph::timer_art {

// The game's sprites by their pixels (HdArtPiece::id); the red digits have the same, in other colours.
constexpr uint32_t kGlassIds[4] = {0xd4834e83, 0x674d66e5, 0x343306f4, 0x2fc30a15};
constexpr uint32_t kDigitIds[11] = {0x2830bc54, 0x6395d4ee, 0xff5bece9, 0xf222b932, 0x895a4670, 0x7ad66449,
                                    0x594d8204, 0x278c1733, 0xd4b3d1d8, 0x329618c9, 0x2900880b};  // (0-9 and the colon)

// Their places in the picture, in DS pixels: the hourglasses, under them the digits, under those the red ones.
struct Cell {
    int x, y, w, h;
};
constexpr int kW = 192, kH = 72, kGap = 2;
constexpr Cell glass(int i) { return {i * (32 + kGap), 0, 32, 32}; }
constexpr Cell digit(int d, bool low) { return {d * (16 + kGap), 32 + kGap + (low ? 16 + kGap : 0), d == 10 ? 8 : 16, 16}; }

struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> argb;  // (not premultiplied, as GlPresenter::set_ui_image takes it)
    bool ok() const { return !argb.empty(); }
};

// Nothing when the sheet does not have them all (a player's own sheet may not): the game's pictures are shown then.
inline Picture build(const ntr::HdArtSheet* sheet) {
    Picture p;
    if (!sheet || !sheet->rgba || sheet->up < 1) return p;
    const int up = sheet->up;
    p.w = kW * up, p.h = kH * up;
    p.argb.assign(size_t(p.w) * size_t(p.h), 0x00F6F6F6u);  // (clear, in the outline's white: no dark rim when it is shown smaller)
    const auto put = [&](uint32_t id, bool low, const Cell& c) {
        for (int i = 0; i < sheet->count; i++) {
            const ntr::HdArtPiece& a = sheet->pieces[i];
            if (a.id != id || a.w != c.w || a.h != c.h || (a.mean[0] > a.mean[2] + 30) != low) continue;
            for (int y = 0; y < c.h * up; y++)
                for (int x = 0; x < c.w * up; x++) {
                    const uint8_t* q = reinterpret_cast<const uint8_t*>(&sheet->rgba[size_t(a.y + y) * size_t(sheet->width) + size_t(a.x + x)]);
                    const uint32_t n = q[3];
                    if (!n) continue;
                    const auto full = [n](uint32_t v) { const uint32_t f = (v * 255 + n / 2) / n; return f > 255 ? 255u : f; };
                    p.argb[size_t(c.y * up + y) * size_t(p.w) + size_t(c.x * up + x)] = n << 24 | full(q[0]) << 16 | full(q[1]) << 8 | full(q[2]);
                }
            return true;
        }
        return false;
    };
    bool all = true;
    for (int i = 0; i < 4; i++) all = put(kGlassIds[i], false, glass(i)) && all;
    for (int d = 0; d < 11; d++) all = put(kDigitIds[d], false, digit(d, false)) && put(kDigitIds[d], true, digit(d, true)) && all;
    if (!all) p = {};
    return p;
}

}  // namespace ph::timer_art
