// The small message at the bottom of the window ("Saved to slot 3", "Autosaved", what went wrong), both games: a round
// box in the colours of the game's own menu buttons, its letters the HD font's. A message too long for the window goes
// on in more lines. Header only, no SDL (engine/tests/test_notice.cpp).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "button_icons.hpp"

namespace ntr::notice {

struct Look {
    uint32_t box, line, ink;
};
constexpr Look kSea{0xF0165C3Au, 0xFFD6B054u, 0xFFFFFAE8u};    // Phantom Hourglass: green and gold
constexpr Look kRails{0xF04A2C1Cu, 0xFFDEAA4Cu, 0xFFFFFAE8u};  // Spirit Tracks: brown and gold
constexpr uint32_t kEdge = 0xFF1E160Eu;                        // (the dark line around either)

// The look of the key hints (single_draw.hpp's hint_pill, vehicle_hints_draw.hpp): the game running's, set as it starts.
inline Look& hint_look() {
    static Look look = kSea;
    return look;
}

// The box alone, `h` high, times `alpha`: a key hint's (the message's own is `draw`'s; its lines are as thick at its height).
template <class G>
void plate(G& gl, float x, float y, float w, float h, const Look& look, float alpha = 1.0f) {
    const auto a = [&](uint32_t argb) { return (uint32_t(float(argb >> 24) * alpha) << 24) | (argb & 0xFFFFFFu); };
    const float ui = h / 34, r = 10 * ui, edge = std::max(1.0f, 1.5f * ui), line = std::max(1.0f, 1.75f * ui);
    gl.round_rect({x - edge, y - edge + 2 * ui, w + 2 * edge, h + 2 * edge}, r + edge, a(0x50000000u));  // the shadow
    gl.round_rect({x, y, w, h}, r, a(look.box));
    gl.round_rect({x - edge, y - edge, w + 2 * edge, h + 2 * edge}, r + edge, a(kEdge), edge);
    gl.round_rect({x, y, w, h}, r, a(look.line), line);
}

// `s` in lines no wider than `room` (`width` measures one), broken at spaces; a word wider than that stays whole.
template <class Width>
std::vector<std::string> wrap(const std::string& s, float room, const Width& width) {
    std::vector<std::string> lines;
    std::string line;
    for (size_t at = 0; at < s.size();) {
        const size_t space = std::min(s.find(' ', at), s.size());
        const std::string word = s.substr(at, space - at);
        at = space + 1;
        if (word.empty()) continue;
        const std::string longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && width(longer) > room) lines.push_back(line), line = word;
        else line = longer;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// `s` at the bottom middle of a window `w` x `h`, `ui` its scale. `G`: the presenter (gl_present.hpp).
template <class G>
void draw(G& gl, float w, float h, float ui, const std::string& s, const Look& look) {
    // Without the HD font: the 8x8 one.
    const bool sharp = gl.sharp_label(0, 0, 11 * ui, "A", 0, 0, 0, false) > 0;
    const float cap = (sharp ? 11 : 12) * ui, pad = 16 * ui, step = cap + 9 * ui;
    const auto width = [&](const std::string& t) {
        return sharp ? gl.sharp_label(0, 0, cap, t, 0, 0, 0, false) : cap * float(icons::cells(t));
    };
    const std::vector<std::string> lines = wrap(s, std::max(cap, w - 2 * pad - 16 * ui), width);
    if (lines.empty()) return;
    float widest = 0;
    for (const std::string& l : lines) widest = std::max(widest, width(l));
    const float bw = widest + 2 * pad, bh = step * float(lines.size()) + 14 * ui;
    const float x = std::max(0.0f, (w - bw) / 2), y = h - bh - 12 * ui, r = 10 * ui;
    const float edge = std::max(1.0f, 1.5f * ui), line = std::max(1.0f, 1.75f * ui);
    gl.round_rect({x - edge, y - edge + 2 * ui, bw + 2 * edge, bh + 2 * edge}, r + edge, 0x50000000u);  // the shadow
    gl.round_rect({x, y, bw, bh}, r, look.box);
    gl.round_rect({x - edge, y - edge, bw + 2 * edge, bh + 2 * edge}, r + edge, kEdge, edge);
    gl.round_rect({x, y, bw, bh}, r, look.line, line);
    for (size_t i = 0; i < lines.size(); i++) {
        const float tx = x + (bw - width(lines[i])) / 2, cy = y + 7 * ui + step * (float(i) + 0.5f);
        if (sharp) gl.sharp_label(tx, cy, cap, lines[i], look.ink);
        else gl.text(tx, cy - cap / 2, cap, lines[i], look.ink);
    }
}

}  // namespace ntr::notice
