// HD dialogue letters at the HD font's own widths (hd_layout.hpp).
#include <cmath>
#include <cstdio>
#include <vector>

#include "hd_layout.hpp"

#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                                     \
        }                                                                                 \
    } while (0)

static bool near(float a, float b) { return std::fabs(a - b) < 0.01f; }

using ntr::HdGlyph;

// A line of `count` letters from DS x `x`, `step` apart (each `step` wide), on row `y`, in a box 8..248.
static void line(std::vector<HdGlyph>& gl, std::vector<float>& xs, float x, float y, int count, float step,
                 int space_after = -1) {
    for (int i = 0; i < count; ++i) {
        HdGlyph g;
        g.ds_x = x, g.ds_y = y, g.slot_w = step, g.char_w = step;
        g.box_x0 = 8, g.box_y0 = 140, g.box_x1 = 248, g.box_y1 = 190;
        gl.push_back(g), xs.push_back(x);
        x += step + (i == space_after ? 5.0f : 0.0f);
    }
}

int main() {
    std::vector<float> out;
    {  // A left-aligned line: from where the game starts it, letters at the HD advances.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 4, 8);
        const std::vector<float> adv(4, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[0], 16) && near(out[1], 22) && near(out[2], 28) && near(out[3], 34));
    }
    {  // A space in the game's line is the HD font's space.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 4, 8, 1);  // "ab cd"
        const std::vector<float> adv(4, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[1], 22) && near(out[2], 31) && near(out[3], 37));
    }
    {  // A letter that starts well into its slot (an i, a !) is no space: the pens tell.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 3, 8);
        gl[1].ds_left = 3, xs[1] += 3, gl[1].ds_x += 3;  // "lit": the i 3 px into its slot
        gl[2].ds_left = 0;
        const std::vector<float> adv(3, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[1], 22) && near(out[2], 28));
    }
    {  // The game's letter spacing (a pixel after every letter) is no space; a wider gap is.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 5, 8, 2);  // "abc de", each letter 7 wide and 1 apart, 5 more at the space
        for (HdGlyph& g : gl) g.char_w = 7;
        const std::vector<float> adv(5, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[1], 22) && near(out[2], 28) && near(out[3], 37) && near(out[4], 43));
    }
    {  // A symbol the DS draws (left out of the list) splits the line: the piece after it starts at its DS place.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 2, 8);  // "to", then the symbol at 32..48
        line(gl, xs, 48, 150, 2, 8);  // "go"
        gl[2].after_kept = true;
        const std::vector<float> adv(4, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[1], 22) && near(out[2], 48) && near(out[3], 54));
    }
    {  // Room the game keeps for a picture (twice the box's word gap) splits the line too.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 2, 8);  // "to", then 16 px of room
        line(gl, xs, 48, 150, 2, 8);  // "go"
        line(gl, xs, 16, 166, 4, 8, 1);  // "ab cd" below: a 5 px word gap
        const std::vector<float> adv(8, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[1], 22) && near(out[2], 48) && near(out[3], 54));
    }
    {  // Wide word gaps (Phantom Hourglass's are 8 px or more) are spaces, not room.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        for (float x : {16.0f, 44.0f, 72.0f}) line(gl, xs, x, 150, 2, 8);  // "ab cd ef", 12 px between words
        const std::vector<float> adv(6, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[2], 31) && near(out[4], 46));
    }
    {  // One gap of a cell's height in a box with no other word gap is room.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 2, 8);
        line(gl, xs, 48, 150, 2, 8);  // 16 px after "to"
        const std::vector<float> adv(4, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[2], 48));
    }
    {  // Two rows: each starts where the game starts it.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 3, 8);
        line(gl, xs, 16, 166, 3, 8);
        const std::vector<float> adv(6, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[2], 28) && near(out[3], 16) && near(out[5], 28));
    }
    {  // A centred line stays centred: the game's 64 px from 96, ours 48 px, so from 104.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 96, 150, 8, 8);  // 96..160 in a box 8..248: 88 px each side
        const std::vector<float> adv(8, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[0], 104) && near(out[7], 146));
    }
    {  // A right-aligned line keeps its end.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 216, 150, 4, 8);  // 216..248
        const std::vector<float> adv(4, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[0], 224) && near(out[3], 242));
    }
    {  // Wider HD letters never make the line longer than the game's: squeezed to fit.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 4, 8);  // the game's 32 px
        const std::vector<float> adv(4, 10.0f);  // ours 40
        ntr::hd_layout::tighten(gl, xs, adv, 3.0f, out);
        CHECK(near(out[0], 16) && near(out[3], 16 + 30 * 0.8f));
    }
    {  // A smaller cell: the space scales with it.
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 2, 8, 0);
        for (HdGlyph& g : gl) g.cell_h = 8;
        const std::vector<float> adv(2, 6.0f);
        ntr::hd_layout::tighten(gl, xs, adv, 4.0f, out);
        CHECK(near(out[1], 24));
    }
    {  // Button pictures side by side with no gap: the letters after them keep their own spacing (Korean's is 2 pixels).
        std::vector<HdGlyph> gl; std::vector<float> xs;
        line(gl, xs, 16, 150, 2, 12);  // two keys, touching
        line(gl, xs, 40, 150, 4, 12);  // four letters, 10 wide and 2 apart
        for (size_t i = 0; i < 2; ++i) gl[i].codepoint = uint16_t(ntr::icons::kFirst);
        for (size_t i = 2; i < 6; ++i) gl[i].codepoint = 0xAC00, gl[i].char_w = 10;
        const std::vector<float> adv{12, 12, 9, 9, 9, 9};
        ntr::hd_layout::tighten(gl, xs, adv, 4.0f, out);
        CHECK(near(out[1], 28) && near(out[2], 40) && near(out[3], 49) && near(out[4], 58) && near(out[5], 67));
    }
    std::puts("hd_layout: ok");
    return 0;
}
