// The Single screen layout's layer renders (frontend/src/single_layers.hpp): the jobs it asks for, finding their
// pictures in a frame, and the 2D engine registers it reads (the backdrop background, a fade).
#include <cstdio>
#include <string>
#include <vector>

#include "single_layers.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr;

static LayerJob job(int engine, uint8_t layers, bool backdrop = false) {
    LayerJob j;
    j.engine = engine;
    j.layers = layers;
    j.backdrop = backdrop;
    return j;
}

static void test_wants() {
    LayerWants w;
    CHECK(w.count() == 0);
    CHECK(w.add(job(0, LayerJob::BG1 | LayerJob::OBJ)));
    CHECK(w.add(job(0, LayerJob::BG1 | LayerJob::OBJ)));  // (once)
    CHECK(w.count() == 1);
    CHECK(w.add(job(0, LayerJob::BG1 | LayerJob::OBJ, true)));  // (another: with the backdrop)
    CHECK(w.add(job(1, LayerJob::BG1 | LayerJob::OBJ)));        // (another: the other engine)
    CHECK(w.count() == 3);
    for (int i = 0; i < kMaxLayerJobs; i++) w.add(job(1, uint8_t(i + 1)));
    CHECK(w.count() == kMaxLayerJobs);
    CHECK(!w.add(job(0, 0x1F, true)));  // (full)
    LayerWants a, b;
    a.add(job(0, 1));
    b.add(job(0, 1));
    CHECK(a == b);
    b.add(job(1, 1));
    CHECK(a != b);
    b.clear();
    CHECK(b.count() == 0);
}

struct FakeRuntime {
    std::vector<int> sent;
    void set_layer_jobs(const LayerJob*, int count) { sent.push_back(count); }
};

static void test_requester() {
    FakeRuntime rt;
    LayerRequester req;
    LayerWants w;
    w.add(job(0, 2));
    req.send(rt, w);
    req.send(rt, w);  // (unchanged: not sent again)
    CHECK(rt.sent.size() == 1 && rt.sent[0] == 1);
    w.add(job(1, 4));
    req.send(rt, w);
    CHECK(rt.sent.size() == 2 && rt.sent[1] == 2);
    req.stop(rt);
    req.stop(rt);  // (once)
    CHECK(rt.sent.size() == 3 && rt.sent[2] == 0);
    LayerRequester fresh;  // (a first stop is sent: the runtime may hold jobs from before)
    fresh.stop(rt);
    CHECK(rt.sent.size() == 4);
}

static void test_find() {
    Frame f;
    const LayerJob logo = job(1, LayerJob::BG1 | LayerJob::BG2 | LayerJob::OBJ);
    const LayerJob sky = job(0, LayerJob::BG0, true);
    CHECK(find_layer(f, logo) == -1);  // (no pictures: the software renderer)
    f.layer_count = 2;
    f.layer[0].job = sky;
    f.layer[0].gl_texture = 7;
    f.layer[0].width = 342;
    f.layer[1].job = logo;
    f.layer[1].gl_texture = 0;  // (asked for, not drawn yet)
    CHECK(find_layer(f, sky) == 0);
    CHECK(find_layer(f, logo) == -1);
    f.layer[1].gl_texture = 9;
    f.layer[1].width = 256;
    CHECK(find_layer(f, logo) == 1);
    LayerJob other = logo;
    other.no_bitmap = true;
    CHECK(find_layer(f, other) == -1);
    int w = 0;
    CHECK(find_layer_pixels(f, logo, &w) == nullptr);
    uint32_t px[4] = {};
    f.layer[1].pixels = px;
    f.layer[1].pixels_width = 256;
    CHECK(find_layer_pixels(f, logo, &w) == px && w == 256);
}

static void test_registers() {
    Frame f;
    // Engine B: BG1 (priority 1) and BG3 (priority 3) on: the backdrop is BG3.
    f.dispcnt[1] = (1u << 9) | (1u << 11);
    f.bgcnt[1][1] = 1;
    f.bgcnt[1][3] = 3;
    CHECK(backdrop_bg(f, 1) == 3);
    // The same priority: the higher background is drawn under (the DS's order).
    f.bgcnt[1][1] = 3;
    CHECK(backdrop_bg(f, 1) == 3);
    f.dispcnt[1] = 0;
    CHECK(backdrop_bg(f, 1) == -1);
    // Engine A with its 3D on BG0: the 3D is not a backdrop.
    f.dispcnt[0] = 8u | (1u << 8) | (1u << 10);
    f.bgcnt[0][0] = 3;
    f.bgcnt[0][2] = 2;
    CHECK(engine_has_3d(f, 0));
    CHECK(!engine_has_3d(f, 1));
    CHECK(backdrop_bg(f, 0) == 2);
    // A letter's photo: one background alone, not 3 (Spirit Tracks' registers); a menu page, a plain letter: no.
    Frame l;
    l.dispcnt[0] = 0x00210218u, l.bgcnt[0][1] = 0x2F01;
    CHECK(lone_picture(l, 0) && !lone_picture(l, 1));
    l.dispcnt[0] = 0x00211C18u, l.bgcnt[0][1] = 0xAB01, l.bgcnt[0][2] = 0x2E02, l.bgcnt[0][3] = 0x2F03;
    CHECK(!lone_picture(l, 0));
    l.dispcnt[0] = 0x00210818u;
    CHECK(!lone_picture(l, 0));  // (the wallpaper alone)
    // The screen each engine is on.
    CHECK(engine_of_screen(1, 1) == 0 && engine_of_screen(0, 1) == 1);
    CHECK(engine_of_screen(0, 0) == 0 && engine_of_screen(1, 0) == 1);
    // A fade: MASTER_BRIGHT mode 2 (down) at 8 of 16 is half.
    bool white = true;
    f.master_bright[0] = uint16_t((2 << 14) | 8);
    CHECK(master_fade(f, 0, &white) > 0.49f && master_fade(f, 0, &white) < 0.51f && !white);
    f.master_bright[0] = uint16_t((1 << 14) | 31);  // (up, past 16: all the way)
    CHECK(master_fade(f, 0, &white) == 0.0f && white);
    CHECK(master_fade(f, 1) == 1.0f);
    // (engine A faded: that is the touch screen's fade while engine A is on it, the top's while it is there)
    f.wide_layer = 1;
    CHECK(screen_fade(f, 1, &white) == 0.0f && white && screen_fade(f, 0) == 1.0f);
    CHECK(mini_hints_light(f, true) == 0.0f && mini_hints_light(f, false) == 0.0f);
    f.wide_layer = 0;
    CHECK(mini_hints_light(f, true) == 0.0f && mini_hints_light(f, false) == 1.0f);  // (the minimap alone dark: only what stands beside it)
    CHECK(screen_fade(f, 0) == 0.0f && screen_fade(f, 1) == 1.0f);
}

static void test_title() {
    // A 1x picture, 256 wide: a logo-sized block opaque.
    std::vector<uint32_t> px(256 * 192, 0);
    CHECK(opaque_share(px.data(), 256) == 0.0f);
    for (int y = 20; y < 100; y++)
        for (int x = 40; x < 216; x++) px[size_t(y) * 256 + size_t(x)] = 0xFF804020u;
    const float s = opaque_share(px.data(), 256);
    CHECK(s > 0.25f && s < 0.32f);  // (176 x 80 of 256 x 192: 28.6 %)
    CHECK(title_logo_share(s));
    CHECK(!title_logo_share(0.0f) && !title_logo_share(0.95f));  // (no 2D: the opening; a full panel: a menu)
    // A wide picture: only its DS 256 columns count.
    std::vector<uint32_t> wide(342 * 192, 0xFF000000u);
    for (int y = 0; y < 192; y++)
        for (int x = 43; x < 299; x++) wide[size_t(y) * 342 + size_t(x)] = 0;
    CHECK(opaque_share(wide.data(), 342) == 0.0f);
    CHECK(opaque_share(nullptr, 256) == 0.0f && opaque_share(px.data(), 100) == 0.0f);
    // The banner: many sprites on an engine that is not faded out.
    Frame f;
    f.obj_count[1] = 46;
    CHECK(title_banner(f));
    f.master_bright[1] = uint16_t((2 << 14) | 12);  // (fading to black)
    CHECK(!title_banner(f));
    f.master_bright[1] = 0;
    f.obj_count[1] = 6;
    CHECK(!title_banner(f));
    // Recently: on while seen within `hold` frames; frames that cannot tell keep counting.
    Recently r;
    CHECK(!r.on(4));
    r.frame(true);
    CHECK(r.on(4));
    r.skip();
    r.frame(false);
    r.skip();
    CHECK(r.on(4));
    r.frame(false);
    CHECK(!r.on(4));
    r.frame(true);
    r.reset();
    CHECK(!r.on(4));
}

// A message screen: transparent, one light box from (16, y0) to the bottom, dark letters on rows [a, b) and [c, d).
static std::vector<uint32_t> message_screen(int width, int y0, int a, int b, int c, int d, uint32_t around = 0) {
    const int off = (width - 256) / 2;
    std::vector<uint32_t> px(size_t(width) * 192, around);
    for (int y = y0; y < 192; y++)
        for (int x = 16; x < 240; x++) {
            const bool letter = x >= 40 && x < 100 && ((y >= a && y < b) || (y >= c && y < d));
            px[size_t(y * width + off + x)] = letter ? 0xFF202020u : 0xFFF0E8D0u;
        }
    return px;
}

static void test_message_box() {
    // Classifying the other screen: a picture (the map), nothing, a message.
    std::vector<uint32_t> map(256 * 192, 0xFF6A8A4Au);
    CHECK(classify_top(map.data(), 256) == TopKind::Picture);
    std::vector<uint32_t> none(256 * 192, 0);
    CHECK(classify_top(none.data(), 256) == TopKind::Empty);
    std::vector<uint32_t> msg = message_screen(256, 120, 132, 140, 176, 184);
    CHECK(classify_top(msg.data(), 256) == TopKind::Text);
    CHECK(classify_top(nullptr, 256) == TopKind::Picture);
    // (a box high on the screen is not a message: a picture)
    std::vector<uint32_t> high = message_screen(256, 40, 52, 60, 70, 78);
    for (int y = 120; y < 192; y++)
        for (int x = 16; x < 240; x++) high[size_t(y * 256 + x)] = 0;
    CHECK(classify_top(high.data(), 256) == TopKind::Picture);

    // The box: its place, and its lower border made from its top rows (12 rows above the first line, 8 under the last).
    MessageBoxFinder f;
    MessageBoxCut c = f.find(msg.data(), 256);
    CHECK(c.ok && c.x0 == 16 && c.y0 == 120 && c.w == 224 && c.h == 72);
    CHECK(c.extra == 12 - 8);  // (the last line's last row is 183: 8 rows under it)
    // A box whose lines are not in the picture (HD text): the rows given.
    std::vector<uint32_t> blank = message_screen(256, 120, 0, 0, 0, 0);
    c = f.find(blank.data(), 256);
    CHECK(c.ok && c.extra == 0);
    c = f.find(blank.data(), 256, 130, 186);
    CHECK(c.ok && c.extra == (130 - 120) - (191 - 186));
    // Something else on the screen (an opaque black layer): the box alone, grown by its rim.
    std::vector<uint32_t> backed = message_screen(256, 120, 132, 140, 176, 184, 0xFF000000u);
    CHECK(classify_top(backed.data(), 256) == TopKind::Text);
    c = f.find(backed.data(), 256);
    CHECK(c.ok && c.x0 == 14 && c.y0 == 118 && c.w == 228 && c.h == 74);
    // A wide picture (engine A's in widescreen): the DS 256 pixels in the middle.
    std::vector<uint32_t> wide = message_screen(256 + 86, 120, 132, 140, 176, 184);
    CHECK(classify_top(wide.data(), 256 + 86) == TopKind::Text);
    c = f.find(wide.data(), 256 + 86);
    CHECK(c.ok && c.x0 == 16 && c.w == 224 && c.extra == 4);
    // Nothing there.
    CHECK(!f.find(none.data(), 256).ok && !f.find(nullptr, 256).ok);
}

// A message over the map, its letters HD: on with its letters, through a page turn, off with its box.
static void test_message_over_map() {
    struct Box { float x0, y0, x1, y1; };
    const std::vector<Box> none, msg{{8, 136, 248, 176}}, label{{8, 8, 248, 24}}, small{{152, 104, 248, 120}};
    const auto letters = [](const Box& b) {
        HdGlyph g;
        g.box_x0 = b.x0, g.box_y0 = b.y0, g.box_x1 = b.x1, g.box_y1 = b.y1;
        return std::vector<HdGlyph>{g};
    };
    MessageOverMap m;
    CHECK(!m.on() && !m.update(none, {}, true));
    CHECK(!m.update(msg, {}, true));                // (no words yet)
    CHECK(m.update(msg, letters(msg[0]), true));
    for (int i = 0; i < MessageOverMap::kHold - 1; i++) CHECK(m.update(msg, {}, true));  // (between two pages)
    CHECK(m.update(msg, {}, false));                // (a picture between two game frames does not count)
    CHECK(!m.update(msg, {}, true));                // (a box left without words)
    CHECK(m.update(msg, letters(msg[0]), true));
    CHECK(!m.update(none, {}, true));               // (the box gone: off at once)
    CHECK(!m.update(msg, {}, true));
    CHECK(!m.update(label, letters(label[0]), true) && !m.update(small, letters(small[0]), true));
    m.update(msg, letters(msg[0]), true);
    m.reset();
    CHECK(!m.on());
    // The bubble's sprites come before its box and letters, and go after them: on for all of it.
    CHECK(m.update(none, {}, true, true) && m.update(none, {}, true, true));
    CHECK(m.update(msg, {}, true, true) && m.update(msg, letters(msg[0]), true, true));
    CHECK(m.update(none, {}, true, true) && !m.update(none, {}, true, false));
    // (a bubble that never gets words does not keep the map away)
    for (int i = 0; i < MessageOverMap::kHold; i++) CHECK(m.update(none, {}, true, true));
    CHECK(!m.update(none, {}, true, true));
}

static void test_board() {
    // Coverage: every 4th pixel; any alpha, or opaque only; the DS 256 of a wide picture, or the whole of it.
    std::vector<uint32_t> half(256 * 192, 0);
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 128; x++) half[size_t(y * 256 + x)] = 0x80FFFFFFu;
    CHECK(coverage_pct(half.data(), 256, 4) == 50 && coverage_pct(half.data(), 256, 4, false, true) == 0);
    std::vector<uint32_t> wide(342 * 192, 0xFF000000u);
    CHECK(coverage_pct(wide.data(), 342, 4, true, true) == 100 && coverage_pct(nullptr, 256, 4) == 0);
    int x0, y0, x1, y1;
    CHECK(content_box(half.data(), 256, &x0, &y0, &x1, &y1) && x0 == 0 && x1 == 128 && y0 == 0 && y1 == 192);
    std::vector<uint32_t> none(256 * 192, 0);
    CHECK(!content_box(none.data(), 256, &x0, &y0, &x1, &y1));

    // The board: the top screen's upper frame, the touch screen's for the rest; the inside mirrored, the edges kept.
    std::vector<uint32_t> top(256 * 192), bot(256 * 192);
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 256; x++) top[size_t(y * 256 + x)] = 0x00010000u * uint32_t(y) + uint32_t(x), bot[size_t(y * 256 + x)] = 0x00800000u + 0x100u * uint32_t(y) + uint32_t(x);
    std::vector<uint32_t> b;
    const int W = 600, H = 300;
    build_board(top.data(), 256, bot.data(), 256, W, H, b);
    CHECK(b.size() == size_t(W * H));
    const auto at = [&](int X, int Y) { return b[size_t(Y * W + X)]; };
    CHECK(at(0, 0) == (top[0] | 0xFF000000u) && at(10, 35) == (top[35 * 256 + 10] | 0xFF000000u));
    CHECK(at(10, 36) == (bot[36 * 256 + 10] | 0xFF000000u));                       // (the inside: the touch screen's)
    CHECK(at(W - 1, H - 1) == (bot[191 * 256 + 255] | 0xFF000000u));              // (its lower-right corner)
    CHECK(at(24 + 208, 100) == at(24 + 207, 100));                                   // (mirrored at the inside's edge)
    CHECK(at(24 + 416, 100) == at(24, 100));                                         // (two lengths on: as it began)

    // A corner button: a small piece of sprites joined to a bottom corner; a big one is not.
    std::vector<uint32_t> obj(256 * 192, 0);
    for (int y = 160; y < 192; y++)
        for (int x = 220; x < 256; x++) obj[size_t(y * 256 + x)] = 0xFF00FF00u;
    for (int y = 20; y < 60; y++)
        for (int x = 20; x < 60; x++) obj[size_t(y * 256 + x)] = 0xFF0000FFu;  // (elsewhere: not part of it)
    std::vector<uint8_t> mask;
    CornerPiece c = corner_button(obj.data(), 256, true, mask);
    CHECK(c.ok && c.x0 == 220 && c.x1 == 256 && c.y0 == 160 && mask[size_t(170 * 256 + 230)] && !mask[size_t(30 * 256 + 30)]);
    CHECK(!corner_button(obj.data(), 256, false, mask).ok);  // (nothing in the left corner)
    for (int y = 100; y < 192; y++)
        for (int x = 0; x < 120; x++) obj[size_t(y * 256 + x)] = 0xFF00FF00u;
    CHECK(!corner_button(obj.data(), 256, false, mask).ok);  // (too big: a panel, not a button)
    std::vector<uint32_t> ds;
    copy_ds256(wide.data(), 342, ds);
    CHECK(ds.size() == 256 * 192 && ds[0] == 0xFF000000u);
}

static void test_shop_text() {
    // The shop's message box: a box of a reasonable size, cut out with its lower edge completed.
    std::vector<uint32_t> msg = message_screen(256, 120, 132, 140, 176, 184);
    MessageBoxFinder f;
    std::vector<uint32_t> out;
    int w = 0, h = 0;
    CHECK(cut_text_box(msg.data(), 256, f, out, &w, &h) && w == 224 && h == 72 + 4 && out.size() == size_t(w * h));
    CHECK(out[size_t((h - 1) * w)] == msg[size_t(120 * 256 + 16)]);  // (the last row: the box's top row, mirrored)
    std::vector<uint32_t> small(256 * 192, 0);
    for (int y = 100; y < 110; y++)
        for (int x = 0; x < 60; x++) small[size_t(y * 256 + x)] = 0xFFFFFFFFu;
    CHECK(!cut_text_box(small.data(), 256, f, out, &w, &h));  // (too small to be a message box)
    CHECK(std::string(shop_item_name(2)) == "Bombs" && std::string(shop_item_name(1)) == "Sold out" &&
          std::string(shop_item_name(99)) == "?");
}

int main() {
    test_wants();
    test_title();
    test_message_box();
    test_message_over_map();
    test_board();
    test_shop_text();
    test_requester();
    test_find();
    test_registers();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("single_layers: all checks passed\n");
    return 0;
}
