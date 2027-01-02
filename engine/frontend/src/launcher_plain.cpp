#include "launcher_plain.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace ntr::launcher_plain {
namespace {

#include "launcher_plain_names.inc"

constexpr int kW = 1024, kH = 768;
constexpr float kPi = 3.14159265f;
struct P {
    float x, y;
};

// A picture drawn by distances: each shape's edge is as soft as one pixel.
class Canvas {
public:
    Canvas(uint32_t top, uint32_t bottom) : c_(size_t(kW) * kH) {
        const Colour a = colour(top), b = colour(bottom);
        for (int y = 0; y < kH; y++)
            for (int x = 0; x < kW; x++)
                for (size_t i = 0; i < 3; i++) c_[at(x, y)][i] = a[i] + (b[i] - a[i]) * float(y) / kH;
    }
    void line(P a, P b, float width, uint32_t rgb, float alpha = 1) {
        const float r = width / 2, dx = b.x - a.x, dy = b.y - a.y, len2 = std::max(dx * dx + dy * dy, 1e-6f);
        fill(std::min(a.x, b.x) - r, std::min(a.y, b.y) - r, std::max(a.x, b.x) + r, std::max(a.y, b.y) + r, rgb, alpha,
             [=](float x, float y) {
                 const float t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / len2, 0.f, 1.f);
                 return r - std::hypot(x - a.x - t * dx, y - a.y - t * dy);
             });
    }
    void ring(P o, float radius, float width, uint32_t rgb, float alpha = 1) {
        const float r = radius + width / 2;
        fill(o.x - r, o.y - r, o.x + r, o.y + r, rgb, alpha,
             [=](float x, float y) { return width / 2 - std::abs(std::hypot(x - o.x, y - o.y) - radius); });
    }
    void disc(P o, float r, uint32_t rgb) {
        fill(o.x - r, o.y - r, o.x + r, o.y + r, rgb, 1, [=](float x, float y) { return r - std::hypot(x - o.x, y - o.y); });
    }
    void triangle(P a, P b, P c, uint32_t rgb) {
        if ((b.x - a.x) * (c.y - a.y) < (b.y - a.y) * (c.x - a.x)) std::swap(b, c);
        const auto side = [](P p, P q, float x, float y) {
            return ((q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x)) / std::hypot(q.x - p.x, q.y - p.y);
        };
        fill(std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y}), rgb, 1,
             [=](float x, float y) { return std::min({side(a, b, x, y), side(b, c, x, y), side(c, a, x, y)}); });
    }
    void glow(P o, float r, uint32_t rgb, float alpha) {
        fill(o.x - r, o.y - r, o.x + r, o.y + r, rgb, alpha, [=](float x, float y) {
            const float t = std::max(0.f, 1 - std::hypot(x - o.x, y - o.y) / r);
            return t * t - .5f;
        });
    }
    RomPicture picture() const {
        RomPicture out;
        out.w = kW, out.h = kH;
        out.argb.resize(c_.size());
        uint32_t grain = 1;  // (a trace of it, so that the slow shades have no steps)
        for (size_t i = 0; i < c_.size(); i++) {
            grain = grain * 1664525u + 1013904223u;
            const float g = float(grain >> 16 & 255) / 255.f;
            uint32_t p = 0xFF;
            for (const float v : c_[i]) p = p << 8 | uint32_t(std::clamp(v + g, 0.f, 255.f));
            out.argb[i] = p;
        }
        return out;
    }

private:
    using Colour = std::array<float, 3>;
    static Colour colour(uint32_t rgb) { return {float(rgb >> 16 & 255), float(rgb >> 8 & 255), float(rgb & 255)}; }
    static size_t at(int x, int y) { return size_t(y) * kW + size_t(x); }
    // inside(x, y): how far inside the edge, in pixels.
    template <class F>
    void fill(float x0, float y0, float x1, float y1, uint32_t rgb, float alpha, const F& inside) {
        const Colour c = colour(rgb);
        for (int y = std::max(0, int(y0) - 1); y < std::min(kH, int(y1) + 2); y++)
            for (int x = std::max(0, int(x0) - 1); x < std::min(kW, int(x1) + 2); x++) {
                const float a = std::clamp(inside(float(x) + .5f, float(y) + .5f) + .5f, 0.f, 1.f) * alpha;
                if (a > 0)
                    for (size_t i = 0; i < 3; i++) c_[at(x, y)][i] += (c[i] - c_[at(x, y)][i]) * a;
            }
    }
    std::vector<Colour> c_;
};

constexpr P kMiddle{512, 300};
P around(float angle, float r) { return {kMiddle.x + r * std::cos(angle), kMiddle.y + r * std::sin(angle)}; }

RomPicture compass() {
    Canvas c(0x1F6475, 0x12404F);
    c.glow(kMiddle, 430, 0x5FB6B8, .35f);
    for (int k = 0; k < 5; k++)  // the sea
        for (int x = -10; x < kW + 10; x += 10) {
            const auto wave = [k](int at) { return P{float(at), 600 + k * 34 + 9 * std::sin(at / 46.f + k * 1.7f)}; };
            c.line(wave(x), wave(x + 10), 3.2f, 0x8ED0CB, .34f - .05f * k);
        }
    constexpr uint32_t kBrass = 0xEBD9A6;
    c.ring(kMiddle, 196, 5, kBrass);
    c.ring(kMiddle, 178, 2, kBrass, .8f);
    c.ring(kMiddle, 118, 2, kBrass, .5f);
    for (int k = 0; k < 72; k++) c.line(around(k * kPi / 36, 180), around(k * kPi / 36, k % 6 ? 170.f : 160.f), 2, kBrass, .8f);
    const auto points = [&](float turn, float length, float waist, uint32_t light, uint32_t dark) {
        for (int k = 0; k < 4; k++) {
            const float a = turn + k * kPi / 2;
            c.triangle(kMiddle, around(a, length), around(a - kPi / 4, waist), light);
            c.triangle(kMiddle, around(a, length), around(a + kPi / 4, waist), dark);
        }
    };
    points(kPi / 4, 112, 24, 0x8CC9C2, 0x4E97A0);
    points(0, 152, 30, 0xF4E6BC, 0xC99A5B);
    c.disc(kMiddle, 9, 0x12404F);
    return c.picture();
}

RomPicture wheel() {
    Canvas c(0x4C6B45, 0x2C442F);
    c.glow(kMiddle, 430, 0xB9C77A, .28f);
    for (int x = -20; x < kW + 40; x += 54) c.line({float(x), 607}, {float(x + 26), 607}, 15, 0x8A6A48, .9f);
    c.line({-10, 590}, {kW + 10, 590}, 9, 0xD9CFAE);
    constexpr uint32_t kWood = 0xC99A5B, kPale = 0xF2E2B4;
    c.ring(kMiddle, 188, 20, kWood);
    c.ring(kMiddle, 200, 3, kPale);
    c.ring(kMiddle, 160, 4, kPale, .85f);
    for (int k = 0; k < 10; k++) c.line(around((k + .5f) * kPi / 5, 40), around((k + .5f) * kPi / 5, 160), 13, kPale);
    c.disc(kMiddle, 52, kWood);
    c.ring(kMiddle, 52, 4, kPale);
    c.disc(kMiddle, 20, 0x2C442F);
    c.ring(kMiddle, 20, 4, kPale);
    return c.picture();
}

using Map = std::vector<float>;
// Outlines filled (what they wind around), `px` to the em, each pixel judged at 4 rows of 4.
Map filled(std::span<const int16_t> data, int w, int h, float x0, float base, float px) {
    constexpr int kFine = 4;
    Map out(size_t(w) * size_t(h));
    std::vector<std::pair<float, int>> hits;
    for (int row = 0; row < h * kFine; row++) {
        const float y = (float(row) + .5f) / kFine;
        hits.clear();
        for (size_t i = 0; i < data.size();) {
            const size_t n = size_t(data[i++]);
            for (size_t k = 0; k < n; k++) {
                const size_t p = i + 2 * k, q = i + 2 * ((k + 1) % n);
                const P a{x0 + data[p] * px / 1000, base + data[p + 1] * px / 1000}, b{x0 + data[q] * px / 1000, base + data[q + 1] * px / 1000};
                if ((a.y <= y) == (b.y <= y)) continue;
                hits.push_back({a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y), a.y < b.y ? 1 : -1});
            }
            i += 2 * n;
        }
        std::sort(hits.begin(), hits.end());
        int winding = 0;
        for (size_t k = 0; k + 1 < hits.size(); k++) {
            winding += hits[k].second;
            if (!winding) continue;
            const int from = std::max(0, int(std::ceil(hits[k].first * kFine - .5f)));
            const int to = std::min(w * kFine, int(std::ceil(hits[k + 1].first * kFine - .5f)));
            for (int x = from; x < to; x++) out[size_t(row / kFine) * size_t(w) + size_t(x / kFine)] += 1.f / (kFine * kFine);
        }
    }
    return out;
}
Map blurred(Map in, int w, int h, int r) {
    for (int pass = 0; pass < 4; pass++) {  // (twice each way: soft)
        const int step = pass % 2 ? w : 1, n = pass % 2 ? h : w, lines = pass % 2 ? w : h;
        Map out(in.size());
        for (int l = 0; l < lines; l++) {
            const size_t start = size_t(pass % 2 ? l : l * w);
            for (int i = 0; i < n; i++) {
                float sum = 0;
                for (int k = std::max(0, i - r); k <= std::min(n - 1, i + r); k++) sum += in[start + size_t(k) * size_t(step)];
                out[start + size_t(i) * size_t(step)] = sum / float(2 * r + 1);
            }
        }
        in = std::move(out);
    }
    return in;
}

}  // namespace

RomPicture scene(const std::string& game) { return game == "st" ? wheel() : compass(); }

RomPicture name(const std::string& game) {
    const std::span<const int16_t> data = game == "st" ? std::span<const int16_t>(kStName) : std::span<const int16_t>(kPhName);
    constexpr float kPx = 96;
    constexpr int kRoom = 14;  // for the shadow
    int x0 = INT16_MAX, x1 = INT16_MIN, y0 = INT16_MAX, y1 = INT16_MIN;
    for (size_t i = 0; i < data.size();)
        for (int n = data[i++]; n > 0; n--, i += 2)
            x0 = std::min<int>(x0, data[i]), x1 = std::max<int>(x1, data[i]), y0 = std::min<int>(y0, data[i + 1]), y1 = std::max<int>(y1, data[i + 1]);
    RomPicture out;
    out.w = int(std::ceil(float(x1 - x0) * kPx / 1000)) + 2 * kRoom;
    out.h = int(std::ceil(float(y1 - y0) * kPx / 1000)) + 2 * kRoom;
    const Map letters = filled(data, out.w, out.h, kRoom - float(x0) * kPx / 1000, kRoom - float(y0) * kPx / 1000, kPx);
    const Map shadow = blurred(letters, out.w, out.h, 4);
    out.argb.resize(letters.size());
    for (size_t i = 0; i < letters.size(); i++) {
        const float a = std::min(letters[i], 1.f);
        const float s = i >= size_t(out.w) * 2 ? std::min(shadow[i - size_t(out.w) * 2] * 1.5f, .85f) : 0;  // (2 pixels lower)
        const float all = a + s * (1 - a);
        uint32_t p = uint32_t(all * 255 + .5f);
        static constexpr float kLetter[3] = {250, 247, 236}, kShade[3] = {4, 10, 20};
        for (int c = 0; c < 3; c++) p = p << 8 | (all > 0 ? uint32_t((kLetter[c] * a + kShade[c] * s * (1 - a)) / all + .5f) : 0u);
        out.argb[i] = p;
    }
    return out;
}

}  // namespace ntr::launcher_plain
