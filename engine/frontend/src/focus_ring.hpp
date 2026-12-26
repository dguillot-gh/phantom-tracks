// The selector's highlight in the Single layout: a gold line with a dark edge and a soft warm glow, and corner brackets
// that breathe outward (LinkFarore's PH-PC-Recomp, runtime/src/single.c `focus_ring`, GPL-2.0-or-later), its lines a
// share of the window's height, not of a DS pixel. The other layouts keep choice_highlight's plain frame.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "gl_present.hpp"

namespace ntr {

// `box`: the thing chosen, window pixels; `window_h`: the window's height; `seconds`: a clock; `alpha` 0..1.
inline void focus_ring(GlPresenter& gl, Rect box, float window_h, double seconds, float alpha = 1.0f) {
    if (box.w <= 0 || box.h <= 0 || alpha <= 0) return;
    const float T = std::max(1.5f, window_h * 0.008f), pad = window_h * 0.006f;
    box = {box.x - pad, box.y - pad, box.w + 2 * pad, box.h + 2 * pad};
    const float breath = 0.5f + 0.5f * float(std::sin(std::fmod(seconds, 1000.0) * 3.2));
    const float r = std::min(std::min(box.w, box.h) * 0.22f, T * 6.0f);
    const auto color = [&](uint32_t rgb, float a) {
        return uint32_t(std::clamp(a * alpha, 0.0f, 1.0f) * 255.0f + 0.5f) << 24 | rgb;
    };
    // A band `from`..`to` outside the box's edge (negative: inside it).
    const auto band = [&](float from, float to, uint32_t argb) {
        const Rect q{box.x - to, box.y - to, box.w + 2 * to, box.h + 2 * to};
        gl.round_rect(q, std::max(1.0f, r + to), argb, to - from);
    };
    gl.round_rect(box, r, color(0xFFF2C8, (22 + 18 * breath) / 256.0f));  // the warm tint
    constexpr int kGlow = 6;
    const float soft = T * (3.0f + 2.0f * breath), step = soft / kGlow;
    for (int i = 0; i < kGlow; i++) {
        const float k = 1.0f - (float(i) + 0.5f) / kGlow;
        band(T * 0.9f + float(i) * step, T * 0.9f + float(i + 1) * step, color(0xFFD25A, (70 + 50 * breath) / 256.0f * k * k));
    }
    band(-T * 0.15f, T * 1.25f, color(0x3A2410, 0.82f));  // the dark edge
    band(T * 0.1f, T * 0.95f, color(0xFFDF78, 1.0f));     // the gold line
    band(T * 0.1f, T * 0.4f, color(0xFFF6D8, 0.59f));     // its highlight
    const float out = T * (2.2f + 1.6f * breath), len = std::min(std::min(box.w, box.h) * 0.32f, T * 9.0f), thick = T * 1.15f;
    for (int pass = 0; pass < 2; pass++) {  // the brackets' shadow, then the brackets
        const float o = pass ? 0.0f : T * 0.35f;
        const uint32_t c = pass ? color(0xFFE08A, 1.0f) : color(0x2A1A0C, 0.59f);
        for (int k = 0; k < 4; k++) {
            const bool right = k & 1, low = k & 2;
            const float x = (right ? box.x + box.w + out : box.x - out) + o, y = (low ? box.y + box.h + out : box.y - out) + o;
            gl.round_rect({right ? x - len : x, low ? y - thick : y, len, thick}, thick * 0.5f, c);
            gl.round_rect({right ? x - thick : x, low ? y - len : y, thick, len}, thick * 0.5f, c);
        }
    }
}

}  // namespace ntr
