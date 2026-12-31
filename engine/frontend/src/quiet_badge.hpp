// A small word on the picture that says what a button does now ("LT  Zelda"), shown for a moment after it changes and
// then gone: a round box in the colours of the game's own menu buttons, its letters the HD font's, as the action
// prompt's are (action_prompt.hpp). Header only, no SDL (engine/tests/test_quiet_badge.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "button_icons.hpp"

namespace ntr::badge {

constexpr double kShown = 2.5, kFade = 0.4;  // seconds
constexpr double kAway = 5.0;                // not asked for this long: it is new again

// When it shows: from a change of its words on.
class Timer {
public:
    // How much of it shows (0 none, 1 all) with these words at `now` (seconds). Call it each picture it could show.
    float step(const std::string& words, double now) {
        if (words != words_ || now - asked_ > kAway || now < asked_) words_ = words, since_ = now;
        asked_ = now;
        const double t = now - since_;
        return t <= kShown ? 1.0f : float(std::max(0.0, 1.0 - (t - kShown) / kFade));
    }

private:
    std::string words_;
    double since_ = 0, asked_ = -1e9;
};

struct Look {
    uint32_t box, line, ink, key;
};
constexpr Look kRails{0xE04A2C1Cu, 0xFFDEAA4Cu, 0xFFFFFAE8u, 0xFFFFD877u};  // Spirit Tracks: brown and gold

inline uint32_t faded(uint32_t argb, float show) {
    const float a = float(argb >> 24) * std::clamp(show, 0.0f, 1.0f);
    return uint32_t(std::lround(a)) << 24 | (argb & 0xFFFFFFu);
}

// `key` and `words` at (x, y), a point of the DS's screen drawn on `on` (x from -extra to 256 + extra): the box's left
// middle, or with `centred` its middle. Kept whole inside `on`. `ui`: the window's scale. `G`: the presenter
// (gl_present.hpp); `R`: its rectangle.
template <class G, class R>
void draw(G& gl, const R& on, int extra, float ui, float x, float y, const std::string& key, const std::string& words,
          bool centred, float show, const Look& look) {
    if (show <= 0.0f) return;
    const float h = std::max(18 * ui, on.h * 0.044f), cap = h * 0.42f;
    const float icap = icons::starts_with_icon(key) ? h * 0.52f : cap;
    const bool sharp = gl.sharp_label(0, 0, cap, "A", 0, 0, 0, false) > 0;  // (without the HD font: the 8x8 one)
    const auto width = [&](const std::string& s, float c) {
        return s.empty() ? 0.0f : sharp ? gl.sharp_label(0, 0, c, s, 0, 0, 0, false) : c * float(icons::cells(s));
    };
    const float gap = key.empty() || words.empty() ? 0.0f : h * 0.3f, kw = width(key, icap);
    const float w = kw + gap + width(words, cap) + h * 0.8f;
    const float X = on.x + (x + float(extra)) * on.w / (256.0f + 2.0f * float(extra)), Y = on.y + y * on.h / 192.0f;
    const float line = std::max(1.0f, h * 0.06f);
    const auto inside = [&](float at, float size, float from, float room) {
        return std::round(std::clamp(at, from + line, std::max(from + line, from + room - size - line)));
    };
    const float bx = inside(centred ? X - w / 2 : X, w, on.x, on.w), by = inside(Y - h / 2, h, on.y, on.h);
    gl.round_rect({bx, by, w, h}, h * 0.3f, faded(look.box, show));
    gl.round_rect({bx, by, w, h}, h * 0.3f, faded(look.line, show), line);
    const auto put = [&](float at, float c, const std::string& s, uint32_t ink) {
        if (s.empty()) return;
        if (sharp) gl.sharp_label(at, by + h / 2, c, s, faded(ink, show));
        else gl.text(at, by + h / 2 - c / 2, c, s, faded(ink, show));
    };
    put(bx + h * 0.4f, icap, key, look.key);
    put(bx + h * 0.4f + kw + gap, cap, words, look.ink);
}

}  // namespace ntr::badge
