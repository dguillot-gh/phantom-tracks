// HD letters behind sprites (hd_cover.hpp): a list's row under the strip below it, cut at its edge, or left alone.
#include <cstdio>
#include <functional>
#include <map>
#include <vector>

#include "hd_cover.hpp"

namespace {

int failures = 0;
#define CHECK(c) \
    do { \
        if (!(c)) std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c), failures++; \
    } while (0)

using Read = std::function<uint16_t(uint32_t)>;

// Engine B's memory: sprites 32 x 16 (shape 1, size 2), 1D tiles of 32 bytes.
struct Screen {
    std::map<uint32_t, uint16_t> mem;
    int n = 0;
    Screen() {
        for (int i = 0; i < 128; i++) mem[0x07000400u + i * 8] = 0x0200;  // (hidden)
    }
    void sprite(int x, int y, int tile, int palette, int priority = 0, int mode = 0, int flip = 0) {
        const uint32_t a = 0x07000400u + uint32_t(n++) * 8;
        mem[a] = uint16_t(0x4000 | (mode << 10) | (y & 0xFF));
        mem[a + 2] = uint16_t(0x8000 | flip | (x & 0x1FF));
        mem[a + 4] = uint16_t(tile | (priority << 10) | (palette << 12));
    }
    void fill(int tile, int from_row, int to_row) {  // solid pixel rows of a 32 x 16 sprite
        for (int y = from_row; y < to_row; y++)
            for (int x = 0; x < 4; x++)
                for (int k = 0; k < 2; k++) mem[0x06600000u + uint32_t(tile + (y / 8) * 4 + x) * 32 + uint32_t(y % 8) * 4 + k * 2] = 0x1111;
    }
    ntr::ObjCover<Read> cover(uint32_t dispcnt = 0x10) {
        return ntr::ObjCover<Read>([this](uint32_t a) { const auto i = mem.find(a); return i == mem.end() ? uint16_t(0) : i->second; }, 1, dispcnt);
    }
};

// Two letters of a box 32 x 16 at (100, y).
std::vector<ntr::HdGlyph> word(float y) {
    std::vector<ntr::HdGlyph> out(2);
    for (int i = 0; i < 2; i++) {
        ntr::HdGlyph& g = out[size_t(i)];
        g.ds_x = 102.0f + float(i) * 10, g.ds_y = y, g.cell_h = 16, g.slot_w = 8;
        g.box_x0 = 100, g.box_y0 = y, g.box_x1 = 132, g.box_y1 = y + 16;
    }
    return out;
}
bool cut(Screen& s, std::vector<ntr::HdGlyph>& w) { return s.cover().cut(w.data(), w.data() + w.size(), 15); }
bool whole(const ntr::HdGlyph& g) { return g.clip_y0 < -500 && g.clip_y1 > 500; }

void rows() {
    {  // Under a solid strip that comes first: not seen.
        Screen s;
        s.fill(0, 0, 16), s.sprite(96, 150, 0, 13), s.sprite(128, 150, 0, 13), s.sprite(100, 150, 64, 15);
        auto w = word(150);
        CHECK(!cut(s, w));
    }
    {  // Half way under it: cut at its edge, the top left free.
        Screen s;
        s.fill(0, 0, 16), s.sprite(96, 156, 0, 13), s.sprite(100, 150, 64, 15);
        auto w = word(150);
        CHECK(cut(s, w) && w[0].clip_y1 == 156 && w[0].clip_y0 < -500 && w[1].clip_y1 == 156);
    }
    {  // Above the list: the lower part is seen.
        Screen s;
        s.fill(0, 0, 16), s.sprite(96, 140, 0, 13), s.sprite(100, 150, 64, 15);
        auto w = word(150);
        CHECK(cut(s, w) && w[0].clip_y0 == 156 && w[0].clip_y1 > 500);
    }
    {  // The strip's own see-through rows hide nothing, upside down too.
        Screen s;
        s.fill(0, 8, 16), s.sprite(96, 150, 0, 13), s.sprite(100, 150, 64, 15);
        auto w = word(150);
        CHECK(cut(s, w) && w[0].clip_y1 == 158);
        Screen f;
        f.fill(0, 8, 16), f.sprite(96, 150, 0, 13, 0, 0, 0x2000), f.sprite(100, 150, 64, 15);
        w = word(150);
        CHECK(cut(f, w) && w[0].clip_y0 == 158);
    }
}

void order() {
    {  // A row's own plate comes after its words, or behind them: nothing is cut.
        Screen s;
        s.fill(0, 0, 16), s.sprite(100, 150, 64, 15), s.sprite(96, 150, 0, 13);
        auto w = word(150);
        CHECK(cut(s, w) && whole(w[0]) && whole(w[1]));
        Screen b;
        b.fill(0, 0, 16), b.sprite(96, 150, 0, 13, 2), b.sprite(100, 150, 64, 15, 1);
        w = word(150);
        CHECK(cut(b, w) && whole(w[0]));
    }
    {  // A later sprite of a priority in front does cover.
        Screen s;
        s.fill(0, 0, 16), s.sprite(100, 150, 64, 15, 1), s.sprite(96, 150, 0, 13, 0);
        auto w = word(150);
        CHECK(!cut(s, w));
    }
    {  // A see-through sprite lets the words show; blended at full weight it is solid.
        Screen s;
        s.fill(0, 0, 16), s.sprite(96, 150, 0, 13, 0, 1), s.sprite(100, 150, 64, 15);
        s.mem[0x04001052u] = 0x0808;
        auto w = word(150);
        CHECK(cut(s, w) && whole(w[0]));
        s.mem[0x04001052u] = 0x0010;
        CHECK(!cut(s, w));
    }
    {  // A box whose sprites are not found is left as it is, and so are words the DS drew.
        Screen s;
        s.fill(0, 0, 16), s.sprite(96, 150, 0, 13);
        auto w = word(150);
        CHECK(cut(s, w) && whole(w[0]));
        s.sprite(100, 150, 64, 15);
        for (auto& g : w) g.ds_drawn = true;
        CHECK(cut(s, w) && whole(w[0]));
    }
}

// A frame on layer 2 (priority 1), solid from pixel row `from` down: map at block 14, tile 1 solid.
void frame(Screen& s, int from) {
    s.mem[0x0400100Cu] = 0x0E01;
    for (int k = 0; k < 16; k++) s.mem[0x06200020u + k * 2] = 0x1111;
    for (int ty = from / 8; ty < 32; ty++)
        for (int tx = 0; tx < 32; tx++) s.mem[0x06207000u + (ty * 32 + tx) * 2] = 1;
}
bool cut_layers(Screen& s, std::vector<ntr::HdGlyph>& w, uint32_t dispcnt = 0x410) {
    auto c = s.cover(dispcnt);
    c.add_layers();
    return c.cut(w.data(), w.data() + w.size(), 15);
}

void layers() {
    Screen s;
    frame(s, 160), s.sprite(100, 164, 64, 15, 2);
    auto w = word(164);
    CHECK(!cut_layers(s, w));  // Spirit Tracks' fourth car, all of it behind the frame's lower edge...
    w = word(164);
    CHECK(cut(s, w) && whole(w[0]));               // (only where the layers are asked for)
    CHECK(cut_layers(s, w, 0x10) && whole(w[0]));  // (a layer that is off)
    CHECK(cut_layers(s, w, 0x2410) && whole(w[0]));  // (the DS's windows on: not known, so left alone)
    s.mem[0x04001050u] = 0x3D44, s.mem[0x04001052u] = 0x1000;
    CHECK(cut_layers(s, w) && whole(w[0]));  // (blended away)
    s.mem[0x04001052u] = 0x0010;
    CHECK(!cut_layers(s, w));
    s.mem[0x04001050u] = 0;
    w = word(164), s.mem[0x0400101Au] = uint16_t(-16);  // ...scrolled down by 16, its edge at 176...
    CHECK(cut_layers(s, w) && w[0].clip_y1 == 176 && w[0].clip_y0 < -500);
    s.mem[0x0400100Cu] = 0x0E02;  // ...and a layer of the words' own priority is behind them.
    w = word(164), s.mem[0x0400101Au] = 0;
    CHECK(cut_layers(s, w) && whole(w[0]));
    // An opened letter: its words in front of its paper, a title of the list behind it in the same box and colours.
    s.mem[0x0400100Cu] = 0x0E01;
    auto c = s.cover(0x410);
    c.add_layers();
    w = word(164);
    CHECK(c.cut(w.data(), w.data() + w.size(), 15, 1) && whole(w[0]));
    w = word(164);
    CHECK(!c.cut(w.data(), w.data() + w.size(), 15, 2));
}

}  // namespace

int main() {
    rows();
    order();
    layers();
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::printf("hd_cover: ok\n");
    return 0;
}
