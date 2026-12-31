// The temple's sand and time (ph_sand_timer.hpp) with "HD text and menus" on: our own drawings of the four hourglasses,
// the digits and the colon, dark and red, taken from the sheet the 2D sprites use (ntr/hd_art.hpp, drawn by
// engine/tools/hd_art/timer.py) into one picture for the presenter. Plain work, no OpenGL (tests/test_sand_timer.cpp).
#pragma once

#include <algorithm>
#include <cmath>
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

// Our hourglass with any amount of sand: the drawing with all of it above and the one with all of it below, each shown
// where the sand is. (ph_sand_glass.hpp does this grain by grain with the game's own picture.)
class Glass {
public:
    static constexpr int kSize = 32;  // DS pixels, square

    bool build(const Picture& p) {
        *this = Glass{};
        if (!p.ok()) return false;
        up_ = p.h / kH;
        const int n = kSize * up_;
        full_.resize(size_t(n) * size_t(n));
        std::vector<uint32_t> below(full_.size());
        const auto from = [&](const Cell& c, std::vector<uint32_t>& to) {
            for (int y = 0; y < n; y++)
                for (int x = 0; x < n; x++) to[size_t(y * n + x)] = p.argb[size_t(c.y * up_ + y) * size_t(p.w) + size_t(c.x * up_ + x)];
        };
        from(glass(0), full_), from(glass(3), below);
        std::vector<float> keys[2];
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                const size_t i = size_t(y * n + x);
                const bool low = y >= n / 2;
                const auto yellow = [](uint32_t p) { return int(p >> 16 & 255) - int(p & 255); };
                const int more = yellow(low ? below[i] : full_[i]) - yellow(low ? full_[i] : below[i]);
                if (more < 24) continue;  // (not sand: the frame, whose edges are not quite the same in the two)
                const float fx = (float(x) + 0.5f) / float(up_) - kMiddle, fy = (float(y) + 0.5f) / float(up_);
                const float bell = std::max(0.0f, 1.0f - fx * fx / 36.0f);
                // (a dip in the middle above, a heap below)
                spots_.push_back({int(i), low, low ? fy + 1.6f * bell : fy - 1.1f * bell, fx, fy, low ? below[i] : full_[i], low ? full_[i] : below[i]});
                keys[low].push_back(spots_.back().key);
            }
        for (int half = 0; half < 2; half++) {
            if (keys[half].size() < 16) return *this = Glass{}, false;
            std::sort(keys[half].begin(), keys[half].end(), [](float a, float b) { return a > b; });
            // (the surface for 0, 1/64 ... all of the sand)
            for (int k = 0; k <= kSteps; k++) at_[half][k] = keys[half][(keys[half].size() - 1) * size_t(k) / kSteps];
        }
        return true;
    }

    bool ok() const { return !spots_.empty(); }
    int size() const { return kSize * up_; }

    // The picture (as Picture::argb, size() square) with `level` of the sand (0..1) above and the rest below; if it
    // `falls`, a thin stream of it, moving with `time` (seconds).
    const std::vector<uint32_t>& picture(float level, bool falls, float time) {
        level = std::clamp(level, 0.0f, 1.0f);
        out_ = full_;
        falls = falls && level > 0;
        const float part[2] = {level, 1.0f - level}, top[2] = {surface(0, part[0]), surface(1, part[1])};
        for (const Spot& s : spots_) {
            const float in = s.key - top[s.low], one = 1.0f / float(up_);
            float sand = part[s.low] <= 0 ? 0.0f : part[s.low] >= 1 ? 1.0f : std::clamp(in / one + 0.5f, 0.0f, 1.0f);
            uint32_t c = mix(s.without, s.with, sand);
            if (part[s.low] < 1) c = mix(c, kRim, sand * 0.8f * std::clamp((0.8f - in) / one + 0.5f, 0.0f, 1.0f));  // (its edge)
            if (falls && s.low && sand < 1) {
                const float line = std::clamp((0.5f - std::abs(s.x)) / one + 0.5f, 0.0f, 1.0f);
                float drop = line;
                for (int k = 0; k < 2; k++) {  // (two grains that jump where it lands)
                    const float t = time * 1.6f + 0.5f * float(k), f = t - std::floor(t);
                    const float gx = (k ? 1.0f : -1.0f) * (0.6f + 2.6f * f), gy = top[1] - 1.6f - 5.0f * f * (0.8f - f);
                    drop = std::max(drop, std::clamp((0.36f - std::hypot(s.x - gx, s.y - gy)) / one + 0.5f, 0.0f, 1.0f));
                }
                c = mix(c, mix(kSand, kLight, 0.5f + 0.5f * std::sin((s.y - 9.0f * time) * 2.6f)), drop * (1 - sand));
            }
            out_[size_t(s.at)] = c;
        }
        return out_;
    }

private:
    static constexpr float kMiddle = 16.5f;
    static constexpr int kSteps = 64;
    static constexpr uint32_t kRim = 0xFF83832A, kSand = 0xFFD5AC18, kLight = 0xFFF2E25A;
    struct Spot {
        int at;
        bool low;
        float key, x, y;
        uint32_t with, without;
    };
    static uint32_t mix(uint32_t a, uint32_t b, float t) {
        if (t <= 0) return a;
        if (t >= 1) return b;
        uint32_t c = 0;
        for (int s = 0; s < 32; s += 8) {
            const float x = float(a >> s & 255), y = float(b >> s & 255);
            c |= uint32_t(x + (y - x) * t + 0.5f) << s;
        }
        return c;
    }
    float surface(int half, float part) const {
        const float f = part * float(kSteps);
        const int k = std::min(int(f), kSteps - 1);
        return at_[half][k] + (at_[half][k + 1] - at_[half][k]) * (f - float(k));
    }

    int up_ = 0;
    std::vector<uint32_t> full_, out_;
    std::vector<Spot> spots_;
    float at_[2][kSteps + 1] = {};
};

}  // namespace ph::timer_art
