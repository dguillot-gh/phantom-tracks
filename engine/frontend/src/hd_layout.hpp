// Where the HD text's letters go. The game places its own letters, each as wide as its own font has it; another font's
// in those places stand unevenly ("D eber ía mos"). Here a word begins where the game's does and its letters follow at
// their own widths, with the game's pull on each so that the word ends about where the game's does. (Each letter's place
// depends on the ones before it only: text typed out letter by letter does not move. No OpenGL: engine/tests/test_layout.cpp.)
#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

#include "hd_text.hpp"

namespace ntr {

// A letter of the HD font, in DS pixels: its ink's width, where the ink begins, and how far the next letter is.
struct HdInk {
    float width = 0, bearing = 0, advance = 0;
};

// `b` goes on the word that `a` is in: the next letter of the same line of the same box, with no space between.
// (HdGlyph: hd_text.hpp; the same line within half a pixel, a gap under 2.5 DS pixels.)
inline bool hd_same_word(const HdGlyph& a, const HdGlyph& b) {
    return std::fabs(a.ds_y - b.ds_y) < 0.5f && a.box_x0 == b.box_x0 && a.box_y0 == b.box_y0 && b.ds_x > a.ds_x &&
           b.ds_x - a.ds_x - a.char_w < 2.5f;
}

// Where the ink of each letter of `text` begins (DS pixels); `ink(glyph)` is its HdInk.
// Out: `left`, resized to text.size(), left[i] for text[i].
template <class Ink>
void hd_layout(const std::vector<HdGlyph>& text, std::vector<float>& left, Ink ink) {
    constexpr float kTrack = 0.35f;  // between letters, on average (the HD font is this much the narrower)
    constexpr float kPull = 0.35f;   // of the distance to the game's place, at each letter
    left.resize(text.size());
    HdInk was{};
    for (size_t i = 0; i < text.size(); i++) {
        const HdGlyph& g = text[i];
        const HdInk now = ink(g);
        if (i && hd_same_word(text[i - 1], g)) {
            const float natural = left[i - 1] - was.bearing + was.advance + now.bearing + kTrack;
            const float game = g.ds_x + (g.slot_w - now.width) * 0.5f;  // in the middle of the game's letter
            left[i] = natural + (game - natural) * kPull;
        } else {
            left[i] = g.ds_x;  // (a line's first letters are one under the other)
        }
        was = now;
    }
}

}  // namespace ntr
