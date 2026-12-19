// Unit tests for engine/frontend/src/hd_layout.hpp (evenly spaced HD text layout, no OpenGL needed).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "hd_layout.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {

bool near(float a, float b, float eps) { return std::fabs(a - b) <= eps; }

// A line of text as the game places it: its letters at the widths of its font.
std::vector<ntr::HdGlyph> line_of(const char* text, float x, float y, float box = 0) {
    std::vector<ntr::HdGlyph> out;
    for (const char* c = text; *c; c++) {
        const float w = *c == 'i' || *c == 'l' ? 3.0f : *c == 'm' ? 10.0f : 7.0f;
        if (*c != ' ') {
            ntr::HdGlyph g;
            g.codepoint = uint16_t(*c), g.ds_x = x, g.ds_y = y, g.slot_w = w - 1, g.char_w = w, g.box_x0 = box;
            out.push_back(g);
        }
        x += *c == ' ' ? 5.0f : w;
    }
    return out;
}

ntr::HdInk ink_of(const ntr::HdGlyph& g) {  // (another font: its letters narrower, but for the wide ones)
    const float w = g.codepoint == 'i' || g.codepoint == 'l' ? 2.5f : g.codepoint == 'm' ? 10.5f : 6.0f;
    return {w - 0.8f, 0.4f, w};
}

}  // namespace

int main() {
    const char* texts[] = {"Deberiamos ir al templo", "mmmmmmmm", "illilli", "a", "ola m i"};
    for (const char* text : texts) {
        const std::vector<ntr::HdGlyph> all = line_of(text, 20, 30);
        std::vector<float> left, part;
        ntr::hd_layout(all, left, ink_of);
        CHECK(left.size() == all.size());
        for (size_t i = 0; i < all.size(); i++) {
            const bool first = i == 0 || !ntr::hd_same_word(all[i - 1], all[i]);
            if (first) CHECK(left[i] == all[i].ds_x);  // (a word begins where the game's does)
            // Near the game's letter, whatever the word; after the one before it, never on it.
            CHECK(std::fabs(left[i] - all[i].ds_x) < 3.0f);
            if (!first) CHECK(left[i] > left[i - 1] + ink_of(all[i - 1]).width);
            // Typed out letter by letter: those already there do not move.
            ntr::hd_layout(std::vector<ntr::HdGlyph>(all.begin(), all.begin() + ptrdiff_t(i) + 1), part, ink_of);
            for (size_t k = 0; k <= i; k++) CHECK(part[k] == left[k]);
        }
    }
    // Even: in a word of like letters, the same from each to the next (but for the first, pulled into its place).
    std::vector<float> left;
    ntr::hd_layout(line_of("aaaaaaaaaaaa", 0, 0), left, ink_of);
    for (size_t i = 6; i + 1 < left.size(); i++) CHECK(near(left[i + 1] - left[i], left[i] - left[i - 1], 0.1f));

    // A space, another line, another box and a letter before it begin a word.
    const auto words = line_of("ab cd", 0, 0);
    CHECK(ntr::hd_same_word(words[0], words[1]) && !ntr::hd_same_word(words[1], words[2]) &&
          ntr::hd_same_word(words[2], words[3]));
    ntr::HdGlyph a = words[0], b = words[1];
    b.ds_y += 16;
    CHECK(!ntr::hd_same_word(a, b));
    b = words[1];
    b.box_x0 += 40;
    CHECK(!ntr::hd_same_word(a, b) && !ntr::hd_same_word(words[1], words[0]));

    ntr::hd_layout({}, left, ink_of);
    CHECK(left.empty());

    std::printf("hd_layout: all tests passed\n");
    return 0;
}
