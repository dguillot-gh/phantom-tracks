// HD dialogue letters in the DS's own places (fit: the game's text boxes), or at the HD font's own widths (tighten: a
// remark's pale box, #271). There: the game lays each line out for its DS font, whose letters
// are wide-set; drawn in a narrower TrueType font at those places, the letters stood apart. So each line is laid out
// again: its letters one after another at the HD font's advances (with kerning), a word gap the HD font's space, and
// the line kept where the game put it: its start, or its middle (a centred line), or its end (a right-aligned one).
// A line never comes out wider than the game's: one that would is squeezed to fit. A symbol the DS draws itself (one
// the HD font lacks) splits its line: the piece after it starts where the game put it, so no word runs under it. No OpenGL and no font here
// (tests/test_hd_layout.cpp): the presenter gives each letter's advance in DS pixels.
#pragma once

#include <cmath>
#include <vector>

#include "hd_text.hpp"

namespace ntr::hd_layout {

// The gap between one letter's pen step and the next letter's pen (pens, not slots: a DS letter like i, ! or ? starts
// well into its slot). The game puts its letter spacing there too, a pixel or so after every letter: so the smallest
// gap in a text box is its letter spacing, and a gap this much wider (DS pixels) is a space.
constexpr float kSpaceGap = 1.5f;
// The most a game's letter spacing is taken to be (DS pixels).
constexpr float kMaxSpacing = 2.0f;
// Room the game keeps for a picture drawn apart from the text (Spirit Tracks' train lever in its lessons): a gap at
// least twice its box's word gap (the smallest gap that is a space) and this wide (DS pixels), or with no word gap in
// the box to compare, a cell's height. The words after it start at their DS place, as after a symbol the DS draws.
// (A word gap alone can be 8 DS pixels or more: Phantom Hourglass's is.)
constexpr float kKeptRoom = 8.0f;

// How wide a letter `ink` DS pixels wide is drawn in the DS letter's place, `slot` wide: as wide as the DS's, but never so
// far from its own width that its shape looks wrong. One upright stroke (i, l, a full stop) keeps its own: made wider it
// would only be a thicker stroke than its neighbours'.
inline float fit(float ink, float slot) {
    if (ink < 3.2f) return ink;
    return std::fmin(std::fmax(slot * 0.97f, ink * 0.88f), ink * 1.18f);
}

inline float pen_gap(const std::vector<HdGlyph>& gl, const std::vector<float>& xs, size_t i) {
    return (xs[i + 1] - gl[i + 1].ds_left) - (xs[i] - gl[i].ds_left + gl[i].char_w);
}

inline bool same_box(const HdGlyph& a, const HdGlyph& b) {
    return a.box_x0 == b.box_x0 && a.box_y0 == b.box_y0 && a.box_x1 == b.box_x1 && a.box_y1 == b.box_y1;
}
// A line this far (DS pixels) from its box's left edge, with about as much room on its right, is centred; this far
// from the left with its end at the box's right edge is right-aligned.
constexpr float kAlignedAway = 12.0f;
constexpr float kAlignSlack = 4.0f;

inline bool same_row(const HdGlyph& a, const HdGlyph& b) {
    return std::fabs(a.ds_y - b.ds_y) < 0.5f && a.cell_h == b.cell_h && same_box(a, b);
}

// Two letters one after the other on a row, with no symbol the DS draws between.
inline bool row_next(const HdGlyph& a, float ax, const HdGlyph& b, float bx) {
    return same_row(a, b) && bx > ax && !b.after_kept;
}

// `xs`: each letter's DS x (its slot's left, after any HUD move). `adv`: its HD advance in DS pixels (kerning with
// the next letter included). `space`: the HD font's space in DS pixels, at a line's cell height of 16 (scaled for
// others). `out`: the left of each letter's HD advance box, in DS pixels.
inline void tighten(const std::vector<HdGlyph>& gl, const std::vector<float>& xs, const std::vector<float>& adv,
                    float space, std::vector<float>& out) {
    const size_t n = gl.size();
    out.assign(n, 0.0f);
    std::vector<float> pos;
    // Each text box's letter spacing (its smallest gap between two letters of a row), and from it the room a picture
    // takes (kKeptRoom).
    std::vector<float> spacing(n, 0.0f), room(n, 0.0f);
    for (size_t a = 0; a < n;) {
        size_t z = a + 1;
        while (z < n && same_box(gl[a], gl[z])) ++z;
        float least = 1e9f;
        for (size_t i = a + 1; i < z; ++i)
            if (row_next(gl[i - 1], xs[i - 1], gl[i], xs[i])) least = std::fmin(least, pen_gap(gl, xs, i - 1));
        // (at most kMaxSpacing: a box whose only gap is a space, "a b", has no letter spacing to see)
        const float sp = least < 1e8f ? std::fmin(least, kMaxSpacing) : 0.0f;
        float word = 1e9f;
        for (size_t i = a + 1; i < z; ++i) {
            if (!row_next(gl[i - 1], xs[i - 1], gl[i], xs[i])) continue;
            const float g = pen_gap(gl, xs, i - 1);
            if (g >= sp + kSpaceGap) word = std::fmin(word, g);
        }
        // (with one wide gap only, it's the box's word gap too: a room then needs a cell's height)
        float lone = 0.0f;
        int wide = 0;
        for (size_t i = a + 1; i < z; ++i)
            if (row_next(gl[i - 1], xs[i - 1], gl[i], xs[i]) && pen_gap(gl, xs, i - 1) >= sp + kSpaceGap) ++wide;
        if (wide <= 1) lone = gl[a].cell_h;
        const float r = lone > 0.0f ? std::fmax(kKeptRoom, lone) : std::fmax(kKeptRoom, 2.0f * word);
        for (size_t i = a; i < z; ++i) spacing[i] = sp, room[i] = r;
        a = z;
    }
    // One piece of a line: the next letter on its row, with no symbol or kept room between.
    auto same_line = [&](size_t i) {
        return row_next(gl[i - 1], xs[i - 1], gl[i], xs[i]) && pen_gap(gl, xs, i - 1) < room[i];
    };
    for (size_t a = 0; a < n;) {
        size_t b = a + 1;
        while (b < n && same_line(b)) ++b;

        const float sp = space * gl[a].cell_h / 16.0f;
        pos.assign(b - a, 0.0f);
        float pen = 0.0f;
        for (size_t i = a; i < b; ++i) {
            pos[i - a] = pen;
            pen += adv[i];
            if (i + 1 < b && pen_gap(gl, xs, i) >= spacing[i] + kSpaceGap) pen += sp;
        }
        const float ds_start = xs[a];
        const float ds_end = xs[b - 1] + std::fmax(gl[b - 1].slot_w, 1.0f);
        const float ds_w = ds_end - ds_start;
        float w = pen;
        if (w > ds_w && w > 0.0f) {  // (wider than the game's line: squeezed to its width)
            const float f = ds_w / w;
            for (float& p : pos) p *= f;
            w = ds_w;
        }
        const float lgap = ds_start - gl[a].box_x0, rgap = gl[a].box_x1 - ds_end;
        // (a piece of a line beside a symbol or a kept room: from its own DS start, whatever the line's alignment)
        const bool by_symbol = (a > 0 && same_row(gl[a - 1], gl[a]) && xs[a] > xs[a - 1]) ||
                               (b < n && same_row(gl[a], gl[b]) && xs[b] > xs[b - 1]);
        float start = ds_start;
        if (by_symbol) start = ds_start;
        else if (lgap > kAlignedAway && std::fabs(lgap - rgap) <= kAlignSlack) start = ds_start + (ds_w - w) * 0.5f;
        else if (lgap > kAlignedAway && rgap <= kAlignSlack) start = ds_end - w;
        for (size_t i = a; i < b; ++i) out[i] = start + pos[i - a];
        a = b;
    }
}

}  // namespace ntr::hd_layout
