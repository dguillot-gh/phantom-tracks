// The seam camera (runtime/include/ntr/seam_camera.h; frontend/src/single_screen.hpp, single_layers.hpp): the clip
// matrix's move to the one wide view, which 3D renders are made, and that a touch on the one picture lands on the DS
// point drawn under it (the screens' places in the view, to_ds through views.bottom). The union (ntr/seam_union.h,
// Phantom Hourglass): the fitted map from the top screen's list to the touch screen's, when the halves count as one
// camera, and which of the top list's polygons are added.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <array>
#include <utility>
#include <vector>

#include "ntr/seam_camera.h"
#include "ntr/seam_union.h"
#include "single_layers.hpp"
#include "single_screen.hpp"

// (melonDS defines these, GPU3D.cpp; the test has no melonDS)
extern "C" {
int ffcc_seam_k = -1;
int32_t ffcc_seam_s = 0x1000, ffcc_seam_cy = 0;
}

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr;

static bool near(float a, float b, float eps) { return std::fabs(a - b) <= eps; }

// A vertex (20.12) through a clip matrix in melonDS's layout (GPU3D.cpp: out[c] = sum v[r] * m[r * 4 + c] >> 12).
static void transform(const int32_t m[16], const int64_t v[4], int64_t out[4]) {
    for (int c = 0; c < 4; c++) out[c] = (v[0] * m[c] + v[1] * m[4 + c] + v[2] * m[8 + c] + v[3] * m[12 + c]) >> 12;
}

static void identity(int32_t m[16]) {
    std::memset(m, 0, 16 * sizeof(int32_t));
    m[0] = m[5] = m[10] = m[15] = 0x1000;
}

static void test_clip() {
    // The identity (clip = vertex, w 1): x' = x / s, y' = (y -/+ cy) / s, z and w as they were.
    for (int k = 0; k < 2; k++) {
        int32_t m[16];
        identity(m);
        ffcc_seam_clip(m, 0x2000, 0x1000, k);  // (s 2, cy 1)
        const int64_t v[4] = {0x800, -0x1000, 0x300, 0x1000};  // (0.5, -1, 0.1875, 1)
        int64_t o[4];
        transform(m, v, o);
        CHECK(o[0] == 0x400);                             // 0.5 / 2
        CHECK(o[1] == (k ? -0x1000 : 0));                 // (-1 - 1) / 2 drawn from the touch screen, (-1 + 1) / 2 from the top
        CHECK(o[2] == 0x300 && o[3] == 0x1000);
    }
    // A perspective matrix: the move is in units of w, so a point keeps its place on the screen at any depth.
    {
        int32_t m[16] = {};
        m[0] = 0x1800, m[5] = 0x2000, m[10] = -0x1100, m[11] = -0x1000, m[14] = -0x200;  // (w = -z)
        ffcc_seam_clip(m, 0x1800, 0x1000, 1);  // (s 1.5, cy 1, the touch screen's view moved up)
        for (int64_t z : {-0x1000, -0x4000, -0x10000}) {
            const int64_t v[4] = {-z / 4, -z / 4, z, 0x1000};  // (on a line through the eye: one screen point)
            int64_t o[4];
            transform(m, v, o);
            const float x = float(o[0]) / float(o[3]), y = float(o[1]) / float(o[3]);
            // Unmoved: x = 1.5 * 0.25 = 0.375, y = 2 * 0.25 = 0.5. Moved: x / 1.5, (y - 1) / 1.5.
            CHECK(near(x, 0.375f / 1.5f, 0.002f));
            CHECK(near(y, (0.5f - 1.0f) / 1.5f, 0.002f));
        }
    }
    // A scale under a quarter is held at a quarter (never a division by zero).
    {
        int32_t m[16];
        identity(m);
        ffcc_seam_clip(m, 0, 0, 0);
        CHECK(m[0] == 0x4000);
    }
}

// Which renders are made: the screen engine A shows a render on is the one it is on in the next frame.
static void test_render_choice() {
    // Off: every render.
    {
        FfccSeamSkip st = {0, -1, 0};
        for (int n = 0; n < 10; n++) CHECK(ffcc_seam_render(&st, -1, n & 1, n & 1) == 1);
    }
    // Engine A on the top screen (swap 1) in even frames. `late`: at the render the game has not yet set the next
    // frame's swap (POWCNT1 still this frame's), so the first guesses are wrong and are turned round.
    for (int late = 0; late < 2; late++)
        for (int k = 0; k < 2; k++) {
            FfccSeamSkip st = {0, -1, 0};
            const auto a_screen = [](int frame) { return frame & 1; };  // (0 top in even frames)
            int wrong = 0;
            for (int n = 0; n < 40; n++) {
                const int next = a_screen(n + 1), now = a_screen(n);
                const int swap_now = (late ? now : next) == 0 ? 1 : 0;
                const int swap_drawn = now == 0 ? 1 : 0;
                const int made = ffcc_seam_render(&st, k, swap_now, swap_drawn);
                if (n >= 10) {
                    CHECK(made == (next == k));  // (only the renders that will be on screen k)
                    wrong += made != (next == k);
                }
            }
            CHECK(wrong == 0);
            CHECK(st.flip == late);
        }
}

// The picture's pixel (DS pixels of the wide picture, `width` x 192) a point of DS screen `screen` at (X, Y) is drawn
// at, through the real clip transform: screen k's own clip space, the other screen continuing it 2 units further on.
static void project(const SeamView& v, float width, int screen, float X, float Y, float& px, float& py) {
    const float e = (width - 256.0f) / 2;
    float x = (X + e) / (width / 2) - 1, y = 1 - Y / 96;
    if (screen != v.k) y += screen == 0 ? 2.0f : -2.0f;
    int32_t m[16];
    identity(m);
    ffcc_seam_clip(m, v.fixed_s(), v.fixed_cy(), v.k);
    const int64_t in[4] = {int64_t(std::lround(x * 4096)), int64_t(std::lround(y * 4096)), 0, 0x1000};
    int64_t o[4];
    transform(m, in, o);
    px = (float(o[0]) / 4096 + 1) * width / 2;
    py = (1 - float(o[1]) / 4096) * 96;
}

static void test_touch() {
    constexpr int kExtra = 43;  // (16:9)
    const float width = 256.0f + 2 * kExtra;
    const SeamView saved = seam_view();
    for (const SeamView v : {SeamView{2.0f, 1.0f, 0}, SeamView{2.0f, 1.0f, 1}, SeamView{1.75f, 1.25f, 0}}) {
        seam_view() = v;
        for (const auto& win : {std::pair<float, float>{1920, 1080}, {1280, 800}, {2400, 1080}}) {
            const SingleViews s = compute_single_views(win.first, win.second, SingleScene::OneCamera, kExtra, 2);
            CHECK(s.custom && s.views.top_shown && s.views.bottom_shown && !s.touch_unseen);
            CHECK(s.picture.w > 0 && near(s.picture.w / s.picture.h, width / 192.0f, 0.01f));
            const float scale = s.picture.h / 192.0f;
            for (int screen = 0; screen < 2; screen++)
                for (const auto& p : {std::pair<float, float>{10, 12}, {128, 96}, {250, 180}, {-20, 40}}) {
                    float px = 0, py = 0;
                    project(v, width, screen, p.first, p.second, px, py);
                    const float wx = s.picture.x + px * scale, wy = s.picture.y + py * scale;
                    const Rect& r = screen == 0 ? s.views.top : s.views.bottom;
                    // (where the screen is drawn: the point is in its place there)
                    const float tx = (wx - r.x) / r.w * width - kExtra, ty = (wy - r.y) / r.h * 192.0f;
                    CHECK(near(tx, p.first, 0.6f) && near(ty, p.second, 0.6f));
                    if (screen == 1 && wy < s.picture.y + s.picture.h && p.first >= 0) {
                        // (a touch there, as the window's thread maps it)
                        int dx = 0, dy = 0;
                        to_ds(s.views.bottom, kExtra, wx, wy, dx, dy);
                        CHECK(std::abs(dx - int(p.first)) <= 1 && std::abs(dy - int(p.second)) <= 1);
                    }
                }
        }
    }
    // Both screens just whole (s 2, cy 1): the top screen the upper half of the picture, the touch screen the lower.
    seam_view() = SeamView{2.0f, 1.0f, 1};
    const SingleViews s = compute_single_views(1920, 1080, SingleScene::OneCamera, kExtra, 2);
    CHECK(near(s.views.top.y, s.picture.y, 0.5f) && near(s.views.top.h, s.picture.h / 2, 0.5f));
    CHECK(near(s.views.bottom.y, s.picture.y + s.picture.h / 2, 0.5f));
    CHECK(near(s.views.bottom.y + s.views.bottom.h, s.picture.y + s.picture.h, 0.5f));
    CHECK(near(s.views.bottom.w, s.picture.w / 2, 0.5f));
    CHECK(near(s.views.bottom.x + s.views.bottom.w / 2, 960, 0.5f));
    // The framing in use (2.0, 1): LinkFarore's union/seam framing, both screens filling the picture height.
    seam_view() = SeamView{};
    const SingleViews d = compute_single_views(1920, 1080, SingleScene::OneCamera, kExtra, 2);
    CHECK(near(d.views.bottom.y, d.picture.y + d.picture.h / 2, 0.5f));
    CHECK(near(d.views.bottom.h, d.picture.h / 2.0f, 0.5f) && near(d.views.top.h, d.picture.h / 2.0f, 0.5f));
    CHECK(near(d.views.top.y, d.picture.y, 0.5f) && near(d.views.bottom.y + d.views.bottom.h, d.picture.y + d.picture.h, 0.5f));
    // His seam framing (1.5, 1): the line between the screens in the middle, a quarter of each screen out of view.
    seam_view() = SeamView{1.5f, 1.0f, 0};
    const SingleViews h = compute_single_views(1920, 1080, SingleScene::OneCamera, kExtra, 2);
    CHECK(near(h.views.bottom.y, h.picture.y + h.picture.h / 2, 0.5f));
    CHECK(near(h.views.bottom.h, h.picture.h / 1.5f, 0.5f));
    seam_view() = saved;
}

static void test_scene_and_text() {
    SingleFrame f;
    f.playing = 1, f.dual_3d = true;
    CHECK(single_scene(f) == SingleScene::Stitched);
    f.one_camera = true;
    CHECK(single_scene(f) == SingleScene::OneCamera);
    f.shop = true;
    CHECK(single_scene(f) == SingleScene::Shop);  // (the shop's counter keeps its own scene)
    f.shop = false, f.title = 2;
    CHECK(single_scene(f) == SingleScene::TitleJoined);
    f.title = 0, f.dual_3d = false;
    CHECK(single_scene(f) == SingleScene::Field);  // (the setting alone: no two-screen 3D, no one camera)
    CHECK(std::strcmp(single_scene_name(SingleScene::OneCamera), "one camera") == 0);

    SeamView v;
    CHECK(parse_seam_view("1.5,1,1", v) && v.s == 1.5f && v.cy == 1.0f && v.k == 1);
    CHECK(!parse_seam_view("0.5,1,0", v) && v.s == 1.5f);  // (too close: left as it was)
    CHECK(!parse_seam_view("2,1,3", v) && !parse_seam_view("2,1", v) && !parse_seam_view(nullptr, v));
    CHECK(SeamView{}.fixed_s() == 0x2000 && SeamView{}.fixed_cy() == 0x1000 && SeamView{}.k == 1);
}

// Phantom Hourglass's fishing: the two screens joined fill the window; at the catch the touch screen alone does.
static void test_fishing() {
    SingleFrame f;
    f.playing = 1, f.dual_3d = true;
    CHECK(single_scene(f) == SingleScene::Stitched);
    f.fish_catch = true;
    CHECK(single_scene(f) == SingleScene::Catch);
    f.dual_3d = false;
    CHECK(single_scene(f) == SingleScene::Field);
    CHECK(fishing_wide_extra(1280, 720, true) == 213 && fishing_wide_extra(1152, 720, true) == 179);
    CHECK(fishing_wide_extra(960, 720, true) == 128 && fishing_wide_extra(1280, 720, false) == 128);
    CHECK(fishing_wide_extra(1080, 2400, true) == 0 && fishing_wide_extra(5000, 720, true) == 352);
    CHECK(fishing_wide_extra(0, 0, true) == 0);
    // One screen alone over the window (the salvage dive): no strip left at the sides, 21:9 and wider included.
    CHECK(touch_wide_extra(1280, 720) == 43 && touch_wide_extra(960, 720) == 0 && touch_wide_extra(1280, 540) == 100);
    CHECK(touch_wide_extra(1080, 2400) == 0 && touch_wide_extra(0, 0) == 0 && touch_wide_extra(9000, 720) == 176);
    // The gauge beside the phone's buttons: 195 of 2280 pixels at 810 across; none shown, or bars wider than they reach: 0.
    CHECK(gauge_inset(195, Rect{0, 540, 2280, 540}, 277) == 70 && gauge_inset(0, Rect{0, 540, 2280, 540}, 277) == 0);
    CHECK(gauge_inset(195, Rect{420, 540, 1440, 540}, 128) == 0 && gauge_inset(2000, Rect{0, 540, 2280, 540}, 277) == 100);
    for (const auto& win : {std::pair{960.0f, 720.0f}, {1152.0f, 720.0f}, {1280.0f, 720.0f}, {2560.0f, 1080.0f}, {3440.0f, 1440.0f}}) {
        const int extra = fishing_wide_extra(int(win.first), int(win.second), true);
        const SingleViews s = compute_single_views(win.first, win.second, SingleScene::Stitched, extra, 2);
        CHECK(near(s.picture.w, win.first, 4.0f) && near(s.picture.h, win.second, 4.0f));
        CHECK(s.views.top_shown && s.views.bottom_shown && near(s.views.top.y + s.views.top.h, s.views.bottom.y, 0.5f));
        const SingleViews c = compute_single_views(win.first, win.second, SingleScene::Catch, extra, 2);
        CHECK(!c.views.top_shown && c.views.bottom_shown && near(c.views.bottom.h, win.second, 0.5f));
        CHECK(c.views.bottom.x <= 0.5f && c.views.bottom.x + c.views.bottom.w >= win.first - 0.5f);
    }
    const SingleViews p = compute_single_views(1080, 2400, SingleScene::Catch, 0, 2);  // (a phone upright)
    CHECK(near(p.views.bottom.w, 1080, 0.5f) && p.views.bottom.y > 0);
    FishView v;
    CHECK(!v.frame(false, true));
    CHECK(!v.frame(true, true) && !v.frame(true, true) && v.frame(true, true));
    CHECK(v.frame(false, true) && v.frame(true, true));  // (a frame of the other: not yet)
    v.reset();
    CHECK(!v.frame(false, true));
}

static void test_held_2d() {
    HeldScreens2D held;
    std::vector<uint32_t> a(342 * 192, 0xFF112233u), b(256 * 192, 0x80445566u);
    held.keep(0, 1, a.data(), 342);  // (engine A on the touch screen then)
    held.keep(1, 1, b.data(), 256);  // (so engine B on the top one)
    CHECK(held.at(1, 0).width == 342 && held.at(1, 0).dirty && held.at(1, 0).px[5] == 0xFF112233u);
    CHECK(held.at(0, 1).width == 256 && held.at(0, 1).px.size() == 256u * 192u);
    CHECK(held.at(0, 0).width == 0 && held.at(1, 1).width == 0);
    held.keep(0, 0, b.data(), 256);  // (the next frame: engine A on top)
    CHECK(held.at(0, 0).width == 256 && held.at(1, 0).width == 342);  // (the touch screen's kept)
    held.keep(0, -1, a.data(), 342);  // (not known where: nothing)
    held.keep(0, 0, nullptr, 256);
    CHECK(held.at(0, 0).width == 256);
    held.clear();
    CHECK(held.at(1, 0).width == 0 && held.at(1, 0).px.empty());
}

// The one camera: a sprite that marks a place on the floor goes from the HUD's picture to one of its own (Spirit Tracks'
// fight with Byrne: the swirl at Zelda's feet was drawn, and pressed, far above her).
static void test_field_sprites() {
    constexpr int kW = 342, kOff = (kW - 256) / 2;
    const auto sprite = [](float x, float y, uint16_t tile) {
        ObjRect o;
        o.x0 = x, o.y0 = y, o.x1 = x + 16, o.y1 = y + 16, o.a2 = tile;
        return o;
    };
    const auto mark = [](const ObjRect& o) { return o.a2 == 0x199; };
    std::vector<uint32_t> hud(kW * 192, 0), field;
    const auto at = [&](std::vector<uint32_t>& v, int x, int y) -> uint32_t& { return v[size_t(y * kW + x + kOff)]; };
    const auto fill = [&](const ObjRect& o, uint32_t c) {
        for (int y = int(o.y0); y < int(o.y1); y++)
            for (int x = int(o.x0); x < int(o.x1); x++) at(hud, x, y) = c;
    };
    const ObjRect swirl = sprite(134, 100, 0x199), heart = sprite(1, 10, 0x100), over = sprite(142, 92, 0x58);
    FieldSprites f;
    f.frame({swirl, heart}, mark);
    fill(swirl, 0xFF00FF00u), fill(heart, 0xFFFF0000u);
    f.lift(hud, kW, field);
    CHECK(field.size() == hud.size() && at(field, 142, 108) == 0xFF00FF00u && at(hud, 142, 108) == 0);
    CHECK(at(hud, 5, 15) == 0xFFFF0000u && at(field, 5, 15) == 0);
    // (the pixels of a frame or two ago; the other screen's sprites every second frame)
    fill(swirl, 0xFF00FF00u);
    f.frame({}, mark), f.frame({sprite(140, 100, 0x199)}, mark);
    f.lift(hud, kW, field);
    CHECK(at(hud, 134, 108) == 0 && at(field, 134, 108) == 0xFF00FF00u);
    // (a HUD piece over it stays whole)
    FieldSprites g;
    g.frame({over, swirl}, mark);
    fill(swirl, 0xFF00FF00u), fill(over, 0xFF0000FFu);
    g.lift(hud, kW, field);
    CHECK(at(hud, 145, 102) == 0xFF0000FFu && at(field, 145, 102) == 0 && at(field, 135, 102) == 0xFF00FF00u);
    f.clear();
    fill(swirl, 0xFF00FF00u), f.lift(hud, kW, field);
    CHECK(at(hud, 135, 102) == 0xFF00FF00u);
    // Where it is drawn: over the DS pixel a press there gives, in every window shape.
    for (const auto& win : {std::pair<float, float>{1280, 720}, {1024, 768}, {1280, 800}, {1720, 720}}) {
        const int extra = std::max(0, int(192.0f * win.first / win.second - 256.0f + 1) / 2);
        const SingleViews s = compute_single_views(win.first, win.second, SingleScene::OneCamera, extra, 1, false, false, false);
        const float width = 256.0f + 2.0f * float(extra);
        const Rect& b = s.views.bottom;
        int x = 0, y = 0;
        to_ds(b, extra, b.x + (142.5f + float(extra)) * b.w / width, b.y + 108.5f * b.h / 192.0f, x, y, nullptr, 0);
        CHECK(std::abs(x - 142) <= 1 && std::abs(y - 108) <= 1);
        CHECK(b.h < s.hud.h * 0.75f);  // (the HUD's place for it is another)
    }
}

// The union's lists: polygons by key, their vertices' clip positions kept in `store` (reserved: the pointers stay).
struct UnionLists {
    std::vector<std::array<int32_t, 4>> store;
    std::vector<FfccUPoly> top, touch;
    uint32_t seed = 12345;
    UnionLists() { store.reserve(4096); }
    double rnd() {  // (0..1)
        seed = seed * 1664525u + 1013904223u;
        return double(seed >> 8) / double(1u << 24);
    }
    FfccUPoly poly(uint64_t key, const std::array<int32_t, 4>* pos, int n) {
        FfccUPoly p{};
        p.key = key, p.nv = n;
        for (int k = 0; k < n; k++) {
            store.push_back(pos[k]);
            p.pos[k] = store.back().data();
        }
        return p;
    }
    // A triangle somewhere in the view (w 0x8000..0x40000).
    void triangle(std::array<int32_t, 4>* v) {
        for (int k = 0; k < 3; k++) {
            const double w = 0x8000 + rnd() * 0x38000;
            v[k] = {int32_t((rnd() * 1.8 - 0.9) * w), int32_t((rnd() * 1.8 - 0.9) * w), int32_t((rnd() * 1.6 - 0.8) * w),
                    int32_t(w)};
        }
    }
};

static bool map_near(const double a[4][4], const double b[4][4], double eps) {
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            if (std::fabs(a[i][j] - b[i][j]) > eps) return false;
    return true;
}

static void test_union() {
    // The two screens' views as one camera: the touch screen's clip y one screen (w) below the top's, with a slight
    // tilt and stretch (a camera the fit must find, not only a shift).
    const double truth[4][4] = {{1.01, 0, 0, 0}, {0, 1, 0, 0}, {0, 0.01, 1, 0}, {0, -1.0, 0, 1}};
    const double ident[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    {
        UnionLists L;
        for (int i = 0; i < 120; i++) {  // in both lists (a scene: many still polygons)
            std::array<int32_t, 4> v[3], m[3];
            L.triangle(v);
            for (int k = 0; k < 3; k++) ffcc_union_map(truth, v[k].data(), m[k].data());
            L.top.push_back(L.poly(1000 + i * 2, v, 3));
            L.touch.push_back(L.poly(1000 + i * 2, m, 3));
        }
        for (int i = 0; i < 6; i++) {  // the top list's alone (a boss high up)
            std::array<int32_t, 4> v[3];
            L.triangle(v);
            L.top.push_back(L.poly(5001 + i * 2, v, 3));
        }
        for (int i = 0; i < 9; i++) {  // the touch screen's alone (Link)
            std::array<int32_t, 4> v[3];
            L.triangle(v);
            L.touch.push_back(L.poly(7001 + i * 2, v, 3));
        }
        // Two shared polygons moved between the two frames (20 pixels): left out of the fit, still one camera.
        for (int i = 0; i < 2; i++) {
            FfccUPoly& p = L.touch[size_t(i)];
            for (int k = 0; k < 3; k++) {
                std::array<int32_t, 4> q = {p.pos[k][0] + p.pos[k][3] / 6, p.pos[k][1], p.pos[k][2], p.pos[k][3]};
                L.store.push_back(q);
                p.pos[k] = L.store.back().data();
            }
        }
        double m[4][4];
        std::memcpy(m, ident, sizeof m);
        std::vector<unsigned char> only(L.top.size());
        CHECK(ffcc_union_merge(L.touch.data(), int(L.touch.size()), L.top.data(), int(L.top.size()), m, only.data()) == 1);
        CHECK(map_near(m, truth, 1e-3));
        for (size_t i = 0; i < L.top.size(); i++) CHECK(only[i] == (i >= 120 ? 1 : 0));
        // A mapped top-only vertex lands where the true camera puts it (within a pixel).
        int32_t a[4], b[4];
        ffcc_union_map(m, L.top[120].pos[0], a);
        ffcc_union_map(truth, L.top[120].pos[0], b);
        double ax, ay, bx, by;
        ffcc_union_screen(a, &ax, &ay);
        ffcc_union_screen(b, &bx, &by);
        CHECK(std::fabs(ax - bx) < 1 && std::fabs(ay - by) < 1);
    }
    {   // A turning camera: a third of the shared polygons (the sky's pieces, the boss) are elsewhere on the other list,
        // all pulled one way; the fit still finds the camera of the rest.
        UnionLists L;
        for (int i = 0; i < 90; i++) {
            std::array<int32_t, 4> v[3], m[3];
            L.triangle(v);
            for (int k = 0; k < 3; k++) {
                ffcc_union_map(truth, v[k].data(), m[k].data());
                if (i % 3 == 0) m[k][0] += m[k][3] / 8;
            }
            L.top.push_back(L.poly(2000 + i * 2, v, 3));
            L.touch.push_back(L.poly(2000 + i * 2, m, 3));
        }
        double m[4][4];
        std::memcpy(m, ident, sizeof m);
        std::vector<unsigned char> only(L.top.size());
        CHECK(ffcc_union_merge(L.touch.data(), int(L.touch.size()), L.top.data(), int(L.top.size()), m, only.data()) == 1);
        CHECK(map_near(m, truth, 1e-2));
    }
    {   // Two different shots (the touch screen's polygons nowhere near the fit): not one camera.
        UnionLists L;
        for (int i = 0; i < 30; i++) {
            std::array<int32_t, 4> v[3], u[3];
            L.triangle(v);
            L.triangle(u);
            L.top.push_back(L.poly(100 + i * 2, v, 3));
            L.touch.push_back(L.poly(100 + i * 2, u, 3));
        }
        double m[4][4];
        std::memcpy(m, ident, sizeof m);
        std::vector<unsigned char> only(L.top.size());
        CHECK(ffcc_union_merge(L.touch.data(), int(L.touch.size()), L.top.data(), int(L.top.size()), m, only.data()) == 0);
        for (unsigned char o : only) CHECK(o == 0);  // (all shared: nothing to add)
    }
    {   // Too few shared polygons to fit (and cut ones, a key the touch list has twice): the last map kept, not one
        // camera; the cut and the doubled are still not added.
        UnionLists L;
        for (int i = 0; i < 5; i++) {
            std::array<int32_t, 4> v[3], m[3];
            L.triangle(v);
            for (int k = 0; k < 3; k++) ffcc_union_map(truth, v[k].data(), m[k].data());
            L.top.push_back(L.poly(300 + i * 2, v, 3));
            L.touch.push_back(L.poly(300 + i * 2, m, 3));
        }
        std::array<int32_t, 4> v[3];
        L.triangle(v);
        L.top.push_back(L.poly(901, v, 3));
        L.top.back().clipped = 1;
        L.touch.push_back(L.poly(901, v, 3));
        L.top.push_back(L.poly(903, v, 3));
        L.touch.push_back(L.poly(903, v, 3));
        L.touch.push_back(L.poly(903, v, 3));
        double m[4][4];
        std::memcpy(m, ident, sizeof m);
        std::vector<unsigned char> only(L.top.size());
        CHECK(ffcc_union_merge(L.touch.data(), int(L.touch.size()), L.top.data(), int(L.top.size()), m, only.data()) == 0);
        CHECK(map_near(m, ident, 0));
        for (unsigned char o : only) CHECK(o == 0);
    }
    // The key: the polygon itself, never 0; another texture coordinate, another key.
    uint64_t k1 = ffcc_union_key_begin(0x1F00C0, 0x1234, 7, 3), k2 = k1;
    k1 = ffcc_union_key_end(ffcc_union_key_mix(k1, 0x00100020));
    k2 = ffcc_union_key_end(ffcc_union_key_mix(k2, 0x00100021));
    CHECK(k1 != 0 && k2 != 0 && k1 != k2);
    // Which screen's way a list's view is moved: with the union the list being filled, else the drawn screen's.
    CHECK(ffcc_seam_half(1, 1, 0) == 0 && ffcc_seam_half(1, 1, 1) == 1 && ffcc_seam_half(1, 1, -1) == 1);
    CHECK(ffcc_seam_half(1, 0, 0) == 1 && ffcc_seam_half(0, 0, 1) == 0);
}

// Widescreen: the seam camera's picture fills the wide texture without stretching (ffcc_seam_narrow_x), covers the
// window (his place_one_camera), and the touch screen's HUD is over the window's height, touched where it has pixels.
// The seam's shift (ffcc_union_shift_fit): the halves one camera, y moved by b w, a room's polygons all on one plane
// (its floor: the 4x4 fit has no hold off it), a boss above it on the top list only.
// The Shooting Range's targets: copies of one model, one of them in the touch screen's list, are told apart by place.
static void test_union_copies() {
    const double ident[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    std::vector<std::array<int32_t, 4>> store;
    store.reserve(64);
    const auto target = [&](double x, double y, int clipped = 0, bool facing = false) {  // (its middle, in pixels)
        FfccUPoly p{};
        p.key = 77, p.nv = 4, p.clipped = clipped;
        for (int k = 0; k < 4; k++) {
            const double px = x + (k == 1 || k == 2 ? 5 : -5), py = y + (k >= 2 ? 5 : -5);
            const int32_t w = facing || k < 2 ? 4096 : 4500;  // (leaning, as all but a picture turned to the camera is)
            store.push_back({int32_t((px / 128 - 1) * w), int32_t((1 - py / 96) * w), 0, w});
            p.pos[k] = store.back().data();
        }
        return p;
    };
    const auto added = [&](std::vector<FfccUPoly> touch, std::vector<FfccUPoly> top) {
        std::vector<unsigned char> only(top.size(), 0);
        ffcc_union_copies(touch.data(), int(touch.size()), top.data(), int(top.size()), ident, only.data());
        return only;
    };
    using V = std::vector<unsigned char>;
    CHECK((added({target(60, 90)}, {target(62, 90)}) == V{0}));                    // one, moved on a little: not twice
    CHECK((added({target(60, 90)}, {target(100, 60)}) == V{1}));                   // another one, higher up
    CHECK((added({target(60, 90)}, {target(60, 75)}) == V{1}));                    // ...in the next row, right above
    CHECK((added({target(60, 90)}, {target(61, 90), target(100, 60)}) == V{0, 1}));
    CHECK((added({target(60, 90)}, {target(60, 90), target(63, 90)}) == V{0, 1}));  // two on one: it stands for one only
    CHECK((added({target(60, 90, 1)}, {target(100, 60)}) == V{0}));                // cut by the view: as before
    CHECK((added({target(60, 90)}, {target(100, 60, 1)}) == V{0}));
    CHECK((added({target(60, 90, 0, true)}, {target(100, 60, 0, true)}) == V{0}));  // the fairy, always turned to the camera
}

// Spirit Tracks: the same model under another polygon ID in each list is not added again; others are.
static void test_union_doubles() {
    const double ident[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    struct P { double x, y; uint64_t key; };
    const auto added = [&](const std::vector<P>& touch, const std::vector<P>& top) {
        std::vector<std::array<int32_t, 4>> store;
        store.reserve((touch.size() + top.size()) * 4);
        const auto make = [&](const std::vector<P>& in, std::vector<FfccUPoly>& out, std::vector<uint64_t>& keys) {
            for (const P& q : in) {
                FfccUPoly p{};
                p.key = 1000 + store.size(), p.nv = 4, p.clipped = q.key == 0;
                for (int k = 0; k < 4; k++) {
                    const double px = q.x + (k == 1 || k == 2 ? 5 : -5), py = q.y + (k >= 2 ? 5 : -5);
                    store.push_back({int32_t((px / 128 - 1) * 4096), int32_t((1 - py / 96) * 4096), 0, 4096});
                    p.pos[k] = store.back().data();
                }
                out.push_back(p), keys.push_back(q.key);
            }
        };
        std::vector<FfccUPoly> b, u;
        std::vector<uint64_t> kb, ku;
        make(touch, b, kb), make(top, u, ku);
        std::vector<unsigned char> only(u.size(), 1);
        ffcc_union_doubles(b.data(), int(b.size()), kb.data(), u.data(), int(u.size()), ku.data(), ident, only.data());
        return only;
    };
    using V = std::vector<unsigned char>;
    CHECK((added({{60, 90, 7}}, {{60, 90, 7}}) == V{0}));                    // the boss, standing still
    CHECK((added({{60, 90, 7}}, {{62, 80, 7}}) == V{0}));                    // the spit, a frame on
    CHECK((added({{60, 90, 7}}, {{60, 50, 7}}) == V{1}));                    // another one, higher up: kept
    CHECK((added({{60, 90, 7}}, {{60, 90, 9}}) == V{1}));                    // another model there: kept
    CHECK((added({{60, 90, 7}}, {{60, 90, 7}, {63, 90, 7}}) == V{0, 1}));    // two on one: it stands for one only
    CHECK((added({{60, 90, 7}, {70, 90, 7}}, {{69, 90, 7}, {61, 90, 7}}) == V{0, 0}));  // each its own
    CHECK((added({{60, 90, 7}}, {{60, 82, 7}, {60, 90, 7}}) == V{1, 0}));    // a piece above it, looking alike: kept
    CHECK((added({{60, 90, 0}}, {{60, 90, 7}}) == V{1}));                    // cut by the view: as before
    CHECK((added({{60, 90, 7}}, {{60, 90, 0}}) == V{1}));
}

static void test_union_shift() {
    const double b = -0.9;
    const double truth[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, b, 0, 1}};
    UnionLists L;
    for (int i = 0; i < 150; i++) {  // (the floor: y = 0.3 w at each vertex, a plane through the camera's view)
        std::array<int32_t, 4> v[3], m[3];
        L.triangle(v);
        for (int k = 0; k < 3; k++) {
            v[k][1] = int32_t(0.3 * v[k][3]);
            ffcc_union_map(truth, v[k].data(), m[k].data());
        }
        L.top.push_back(L.poly(2000 + i * 2, v, 3));
        L.touch.push_back(L.poly(2000 + i * 2, m, 3));
    }
    for (int i = 0; i < 10; i++) {  // (repeated tiles: a key the top list has, the touch list another instance of)
        std::array<int32_t, 4> v[3], u[3];
        L.triangle(v);
        L.triangle(u);
        L.top.push_back(L.poly(9000 + i * 2, v, 3));
        L.touch.push_back(L.poly(9000 + i * 2, u, 3));
    }
    std::array<int32_t, 4> boss[3];
    L.triangle(boss);
    L.top.push_back(L.poly(77777, boss, 3));
    double m[4][4];
    int matched = 0, inliers = 0;
    CHECK(ffcc_union_shift_fit(L.touch.data(), int(L.touch.size()), L.top.data(), int(L.top.size()), m, &matched,
                               &inliers) == 1);
    CHECK(matched == 160 && inliers >= 150);
    CHECK(map_near(m, truth, 1e-3));
    int32_t a[4], e[4];
    ffcc_union_map(m, boss[0].data(), a);
    ffcc_union_map(truth, boss[0].data(), e);
    CHECK(std::abs(a[0] - e[0]) <= 2 && std::abs(a[1] - e[1]) <= 2 && a[3] == e[3]);
    // Two cameras (a cutscene: unrelated places): no shift fits.
    UnionLists K;
    for (int i = 0; i < 100; i++) {
        std::array<int32_t, 4> v[3], u[3];
        K.triangle(v);
        K.triangle(u);
        K.top.push_back(K.poly(100 + i * 2, v, 3));
        K.touch.push_back(K.poly(100 + i * 2, u, 3));
    }
    CHECK(ffcc_union_shift_fit(K.touch.data(), int(K.touch.size()), K.top.data(), int(K.top.size()), m, &matched,
                               &inliers) == 0);
    CHECK(matched == 100 && inliers < 60);
    // Too few polygons both lists have: none.
    UnionLists F;
    CHECK(ffcc_union_shift_fit(F.touch.data(), 0, F.top.data(), 0, m, &matched, &inliers) == 0);
}

static void test_wide() {
    // A point at clip x (4:3, 256 pixels over -1..1) lands on the same DS pixel in the wide viewport after the narrowing.
    for (const int extra : {0, 43, 90}) {
        const float W = 256.0f + 2 * extra;
        int32_t m[16];
        identity(m);
        ffcc_seam_clip(m, 0x2000, 0x1000, 1);
        int32_t n[16];
        std::memcpy(n, m, sizeof m);
        ffcc_seam_narrow_x(n, extra);
        for (const float x : {-0.9f, -0.25f, 0.0f, 0.6f}) {
            const int64_t in[4] = {int64_t(std::lround(x * 4096)), 0, 0, 0x1000};
            int64_t a[4], b[4];
            transform(m, in, a);  // (the 4:3 viewport: 256 pixels)
            transform(n, in, b);  // (the wide one: W pixels, the DS's 256 in the middle)
            const float pa = (float(a[0]) / 4096 + 1) * 128 + extra, pb = (float(b[0]) / 4096 + 1) * W / 2;
            CHECK(near(pa, pb, 0.2f));
        }
        CHECK(n[4] == m[4] && n[5] == m[5]);  // (y untouched)
    }
    // Covering: the window's height at least, its width at least, centred; the HUD over the height.
    constexpr int kExtra = 90;
    const float width = 256.0f + 2 * kExtra;
    for (const auto& win : {std::pair<float, float>{2712, 1220}, {1920, 1080}, {1024, 768}}) {
        const SingleViews s = compute_single_views(win.first, win.second, SingleScene::OneCamera, kExtra, 2);
        CHECK(s.picture.x <= 0.5f && s.picture.y <= 0.5f);
        CHECK(s.picture.x + s.picture.w >= win.first - 0.5f && s.picture.y + s.picture.h >= win.second - 0.5f);
        CHECK(near(s.picture.x + s.picture.w / 2, win.first / 2, 0.5f) && near(s.picture.y + s.picture.h / 2, win.second / 2, 0.5f));
        CHECK(near(s.picture.w / s.picture.h, width / 192.0f, 0.01f));
        // (the HUD inside the window, its corners at the window's: as tall as the window, or as wide when the picture
        // is wider than the window - 2712 x 1220 with 436 DS pixels)
        CHECK(s.hud.x >= -0.5f && s.hud.y >= -0.5f && s.hud.x + s.hud.w <= win.first + 0.5f &&
              s.hud.y + s.hud.h <= win.second + 0.5f);
        CHECK(near(s.hud.h, win.second, 0.01f) || near(s.hud.w, win.first, 0.5f));
        CHECK(near(s.hud.w / s.hud.h, width / 192.0f, 0.01f));
        CHECK(near(s.hud.x + s.hud.w / 2, win.first / 2, 0.5f) && near(s.hud.y + s.hud.h / 2, win.second / 2, 0.5f));
    }
    // The HUD: a heart at the top left (DS 4..20, 2..12, moved out 90 to the wide edge) and Items at the bottom right.
    OneCameraHud hud;
    hud.width = int(width);
    hud.where = {0, 0, width * 4, 192 * 4};
    hud.opaque.assign(size_t(hud.width) * 192u, 0);
    auto paint = [&](int x0, int y0, int x1, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) hud.opaque[size_t(y) * size_t(hud.width) + size_t(x)] = 1;
    };
    paint(4, 2, 20, 12);                           // (the heart, at wide x 4..20: DS x 4..20 moved by -90)
    paint(hud.width - 40, 170, hud.width - 2, 190);  // (Items, at the right edge)
    hud.moves[0] = {4, 2, 20, 12, -kExtra};
    hud.moves[1] = {216, 170, 254, 190, kExtra};
    hud.moves_count = 2;
    int tx = 0, ty = 0;
    CHECK(hud.to_ds(10 * 4 + 2, 6 * 4 + 2, tx, ty) && std::abs(tx - 10) <= 1 && std::abs(ty - 6) <= 1);
    CHECK(hud.to_ds((hud.width - 20) * 4 + 2, 180 * 4 + 2, tx, ty) && std::abs(tx - 236) <= 1 && std::abs(ty - 180) <= 1);
    CHECK(hud.to_ds(21 * 4 + 1, 6 * 4, tx, ty));        // (a finger a pixel off still has it)
    CHECK(!hud.to_ds(128 * 4, 96 * 4, tx, ty));         // (the scene: not the HUD)
    CHECK(!hud.to_ds(-5, 10, tx, ty));
    hud.clear();
    CHECK(!hud.to_ds(10 * 4, 6 * 4, tx, ty));
}

// The joined halves of two-screen 3D, wide: a press lands on the HUD piece drawn there (Menu, the item, the hearts at the
// picture's edges), whichever screen engine A drew last, and beside them on the scene under it.
void joined_hud_touch() {
    const HudMove menu{216, 172, 255, 191, 85}, menu_left{1, 172, 40, 191, -85}, item{220, 2, 254, 30, 85}, top{100, 10, 120, 20, 50};
    const struct { float w, h; int extra; } shapes[] = {{1280, 720, 85}, {1920, 1080, 85}, {1720, 720, 144}, {1280, 720, 0}, {2400, 1080, 171}};
    for (const auto& s : shapes)
        for (const HudMove& m : {menu, menu_left, item}) {
            const int dx = m.dx < 0 ? -s.extra : s.extra;
            const HudMove own{m.x0, m.y0, m.x1, m.y1, dx};
            const Views v = compute_views(s.w, s.h, Layout::Bottom, false, s.extra, 2);
            TouchHudMoves hud;
            hud.frame(true, 0, s.extra, &top, 1);
            CHECK(hud.count == 0);  // (no picture of the touch screen yet: not the top one's moves)
            for (int layer : {1, 0, 1, 0, 0}) {
                hud.frame(true, layer, s.extra, layer == 1 ? &own : &top, 1);
                CHECK(hud.count == (s.extra ? 1 : 0));
                const bool moved = touch_hud_moved(2, s.extra, false);
                const auto press = [&](int wx, int y, int& x, int& ty) {  // (a pixel of the wide picture as shown)
                    const float px = v.bottom.x + (float(wx + s.extra) + 0.5f) * v.bottom.w / float(256 + 2 * s.extra);
                    to_ds(v.bottom, s.extra, px, v.bottom.y + (float(y) + 0.5f) * v.bottom.h / 192.0f, x, ty,
                          moved ? hud.moves.data() : nullptr, moved ? hud.count : 0);
                };
                int x = 0, y = 0;
                const int cx = (m.x0 + m.x1) / 2, cy = (m.y0 + m.y1) / 2;
                press(cx + (s.extra ? dx : 0), cy, x, y);
                CHECK(std::abs(x - cx) <= 1 && std::abs(y - cy) <= 1);
                press(128, 96, x, y);
                CHECK(std::abs(x - 128) <= 1 && std::abs(y - 96) <= 1);
            }
        }
    CHECK(touch_hud_moved(1, 85, false) && touch_hud_moved(1, 85, true) && touch_hud_moved(2, 85, false));
    CHECK(!touch_hud_moved(2, 85, true) && !touch_hud_moved(0, 85, false) && !touch_hud_moved(1, 0, false));
    TouchHudMoves one;  // (one screen of 3D: each frame's own, and none without the wide picture)
    one.frame(false, 1, 85, &menu, 1);
    CHECK(one.count == 1 && one.moves[0].dx == 85);
    one.frame(true, 0, 85, &top, 1);
    CHECK(one.count == 1 && one.moves[0].dx == 85);
    one.frame(false, 1, 0, &menu, 1);
    CHECK(one.count == 0);
}

// The one camera is for boss fights, in any Screen setting but Both; the union's fallback to the halves lasts until play
// begins again (after a boss's opening cutscene) or the course changes.
static void test_boss_fights() {
    // (the boss courses: Phantom Hourglass's boss_ ones but Crayk's lair; Spirit Tracks' b_ scenes)
    for (const char* c : {"boss_wind", "boss_flame", "boss_water", "boss_power", "boss_wisdom", "boss_ghost",
                          "boss_last1", "boss_last2", "boss_last3"})
        CHECK(boss_course_ph(c));
    for (const char* c : {"boss_pluck", "sea", "isle_main", "wind_dngn", "bossLast1", "", "boss"})
        CHECK(!boss_course_ph(c));
    CHECK(!boss_course_ph(nullptr));
    for (const char* c : {"b_forest", "b_snow", "b_water", "b_flame", "b_sand", "b_deago", "b_last1", "b_last23"})
        CHECK(boss_course_st(c));
    for (const char* c : {"d_main", "battle01", "t_area0", "e3_boss", "b_", "f_hyral"}) CHECK(!boss_course_st(c));
    CHECK(!boss_course_st(nullptr));
    // The halves wait for each other where that mends the join.
    for (const char* c : {"b_last1", "b_last22", "b_last23", "b_sand", "d_main_w", "d_main_s", "d_main_a", "f_ajito2"})
        CHECK(ntr::halves_wait_st(c));
    CHECK(!ntr::halves_wait_st("f_forest3"));
    CHECK(ntr::halves_wait_ph("boss_wind") && ntr::halves_wait_ph("sea_fishing"));
    for (const char* c : {"boss_ghost", "boss_last1", "boss_flame", "boss_water", ""}) CHECK(!ntr::halves_wait_ph(c));
    CHECK(!ntr::halves_wait_st(nullptr) && !ntr::halves_wait_ph(nullptr));

    // (setting, boss fight, dual 3D, GPU, Both, two displays, halves, wide > 4:3)
    CHECK(one_camera_on(true, true, true, true, false, false, false, true));   // Touch, Top or Single alike when > 4:3
    CHECK(!one_camera_on(true, true, true, true, false, false, false, false)); // 4:3 stays on the Screen setting
    CHECK(!one_camera_on(false, true, true, true, false, false, false, true));
    CHECK(!one_camera_on(true, false, true, true, false, false, false, true));  // not a boss fight: the Screen setting
    CHECK(!one_camera_on(true, true, false, true, false, false, false, true));  // one screen's 3D: the Screen setting
    CHECK(!one_camera_on(true, true, true, false, false, false, false, true));  // the software renderer
    CHECK(!one_camera_on(true, true, true, true, true, false, false, true));    // Both
    CHECK(!one_camera_on(true, true, true, true, false, true, false, true));    // two displays
    CHECK(!one_camera_on(true, true, true, true, false, false, true, true));    // the union's halves

    // Part 2 (two displays, 'Boss fights on two displays'): Separate stays off; One picture joins halves on main
    // display and natively forces the second display to touch (layer 1) while a two-screen 3D scene is in play.
    CHECK(!ntr::dual_boss_on(false, true, true, true, true));   // Separate
    CHECK(ntr::dual_boss_on(true, true, true, true, true));     // One picture, in play, boss/two-screen, GPU, two displays
    CHECK(!ntr::dual_boss_on(true, false, true, true, true));   // not in play (cutscene/pause/map) or not a qualifying scene
    CHECK(!ntr::dual_boss_on(true, true, false, true, true));   // not dual 3D
    CHECK(!ntr::dual_boss_on(true, true, true, false, true));   // software renderer
    CHECK(!ntr::dual_boss_on(true, true, true, true, false));   // single display
    // Second display screen selection: both values of second_shows (0 top, 1 touch), in and out of scene.
    CHECK(ntr::dual_second_layer(1, false) == 1);
    CHECK(ntr::dual_second_layer(0, false) == 0);
    CHECK(ntr::dual_second_layer(1, true) == 1);
    CHECK(ntr::dual_second_layer(0, true) == 1);
    // Touch mapping on BOTH displays during a dual-boss scene (1920x1080 main Stitched + 1240x1080 second touch).
    for (const bool stretch : {false, true}) {
        const int extra = 42;
        const float total = 256.0f + 2.0f * float(extra);
        const ntr::SingleViews sv = ntr::compute_single_views(1920, 1080, ntr::SingleScene::Stitched, extra, 2, false, false, false, stretch);
        const ntr::DualViews dv = ntr::compute_views_dual(1920, 1080, 1240, 1080, ntr::dual_second_layer(0, true), stretch, extra, 2);
        CHECK(sv.views.top_shown && sv.views.bottom_shown && dv.second_layer == 1);
        if (stretch) CHECK(dv.second.x == 0 && dv.second.y == 0 && dv.second.w == 1240 && dv.second.h == 1080);
        auto check_touch = [&](const ntr::Rect& r) {
            int dx = -1, dy = -1;
            ntr::to_ds(r, extra, r.x + (float(extra) + 0.5f) / total * r.w, r.y + 0.5f / 192.0f * r.h, dx, dy);
            CHECK(dx == 0 && dy == 0);
            ntr::to_ds(r, extra, r.x + (float(extra) + 255.5f) / total * r.w, r.y + 191.5f / 192.0f * r.h, dx, dy);
            CHECK(dx == 255 && dy == 191);
            ntr::to_ds(r, extra, r.x + 0.5f * r.w, r.y + 0.5f * r.h, dx, dy);
            CHECK(dx == 128 && dy == 96);
        };
        check_touch(sv.views.bottom);  // main display lower joined half
        check_touch(dv.second);        // second display touch screen
    }

    // The Gleeok fight: its opening cutscene (two cameras: bad fits) leaves the one camera; play brings it back.
    UnionLatch l;
    int bad = 0;
    CHECK(!l.update("boss_water", false, 0, bad));
    for (int i = 0; i < 3; i++) {
        bad++;
        CHECK(!l.update("boss_water", false, 0, bad));
    }
    CHECK(bad == 3);
    bad++;
    CHECK(l.update("boss_water", false, 0, bad));  // (more than 3 in a row: the halves)
    CHECK(l.update("boss_water", false, 0, bad));
    CHECK(!l.update("boss_water", true, 0, bad));  // the fight in play: the one camera again, counting from 0
    CHECK(bad == 0);
    for (int i = 0; i < 20; i++) CHECK(!l.update("boss_water", true, 1, bad));  // good fits: stays
    // In play, a few bad fits in a row: the halves, until a good fit re-arms it, play begins again, or the course changes.
    for (int i = 0; i < 4; i++) bad++, l.update("boss_water", true, 0, bad);
    CHECK(l.update("boss_water", true, 0, bad));
    CHECK(l.update("boss_water", true, 0, bad));
    CHECK(!l.update("boss_water", true, 1, bad));  // a subsequent good fit re-arms One Camera mid-fight
    CHECK(bad == 0);
    for (int i = 0; i < 4; i++) bad++, l.update("boss_water", true, 0, bad);
    CHECK(l.update("boss_water", true, 0, bad));
    CHECK(l.update("boss_water", false, 0, bad));  // (a cutscene in the fight)
    CHECK(!l.update("boss_water", true, 0, bad));  // play again
    for (int i = 0; i < 5; i++) bad++, l.update("boss_water", true, 0, bad);
    CHECK(l.update("boss_water", true, 0, bad));
    CHECK(!l.update("boss_wind", true, 0, bad));  // a new course
    CHECK(bad == 0);
    // (a bad fit or two between good ones: the count starts over at each good fit, ffcc_union_bad)
    bad = 3;
    CHECK(!l.update("boss_wind", true, 0, bad));
    // A boss fight in play keeps the last good fit's map when a fit is weak (low data: few polygons both lists have);
    // elsewhere, before any good fit, or when many shared polygons actively contradict one camera (e.g. Gleeok Phase 2:
    // matched >= 50, inliers 0-1), nothing is added and the fit counts as bad so UnionLatch trips.
    double fit[4][4] = {{2, 0, 0, 0}, {0, 2, 0, 0}, {0, 0, 2, 0}, {0, 0, 0, 2}}, last[4][4] = {{0}};
    int have = 0;
    CHECK(ffcc_union_pick(0, 1, 4, 0, &have, fit, last) == nullptr);  // (no good fit yet)
    CHECK(ffcc_union_pick(1, 0, 100, 100, &have, fit, last) == (const double(*)[4])fit);
    CHECK(have == 1 && last[0][0] == 2 && last[3][3] == 2);
    fit[0][0] = 9;  // (a weak low-data fit's own map: not used, last good kept)
    CHECK(ffcc_union_pick(0, 1, 4, 0, &have, fit, last) == (const double(*)[4])last);
    CHECK(ffcc_union_pick(0, 1, 64, 4, &have, fit, last) == (const double(*)[4])last);  // (fast motion in Cyclok: kept)
    CHECK(last[0][0] == 2);
    CHECK(ffcc_union_pick(0, 0, 4, 0, &have, fit, last) == nullptr);  // (not in a boss fight in play: the halves' rule)
    // Contradicting fit: high matched count with near-zero inliers rejects keep and trips UnionLatch.
    CHECK(ffcc_union_pick(0, 1, 50, 0, &have, fit, last) == nullptr);
    CHECK(ffcc_union_pick(0, 1, 672, 1, &have, fit, last) == nullptr);
    UnionLatch g2;
    int g2_bad = 0;
    CHECK(!g2.update("boss_water", true, 1, g2_bad));  // (Phase 1: single camera in play)
    for (int i = 0; i < 4; i++) {
        const double(*u)[4] = ffcc_union_pick(0, 1, 672, 1, &have, fit, last);
        CHECK(u == nullptr);
        g2_bad = u ? 0 : g2_bad + 1;
        CHECK(g2.update("boss_water", true, 0, g2_bad) == (i == 3));
    }
    // Returning to a single split camera mid-fight produces a good fit and re-arms UnionLatch.
    CHECK(ffcc_union_pick(1, 1, 120, 115, &have, fit, last) == (const double(*)[4])fit);
    g2_bad = 0;
    CHECK(!g2.update("boss_water", true, 1, g2_bad));
    CHECK(g2_bad == 0);
    // Spirit Tracks boss scenes (b_*): same Option A fallback, mid-fight re-arm, and course-change reset.
    UnionLatch st_l;
    int st_bad = 0;
    CHECK(!st_l.update("b_forest", true, 1, st_bad));
    for (int i = 0; i < 4; i++) {
        const double(*u)[4] = ffcc_union_pick(0, 1, 180, 0, &have, fit, last);
        CHECK(u == nullptr);
        st_bad = u ? 0 : st_bad + 1;
        CHECK(st_l.update("b_forest", true, 0, st_bad) == (i == 3));
    }
    CHECK(!st_l.update("b_forest", true, 1, st_bad));  // re-arms on good fit
    CHECK(st_bad == 0);
    CHECK(!st_l.update("b_last2", true, 1, st_bad));
    for (int i = 0; i < 4; i++) st_bad++, st_l.update("b_last2", true, 0, st_bad);
    CHECK(st_l.update("b_last2", true, 0, st_bad));
    CHECK(!st_l.update("b_snow", true, 0, st_bad));    // new b_* scene resets latch
    CHECK(st_bad == 0);
    // one_camera_wide_extra: exact per-side wide columns for any window aspect > 4:3 (16:10, 16:9, 20:9, 21:9).
    CHECK(one_camera_wide_extra(1024, 768) == 0);
    CHECK(one_camera_wide_extra(1920, 1200) == 26);
    CHECK(one_camera_wide_extra(1920, 1080) == 43);
    CHECK(one_camera_wide_extra(2712, 1220) == 85);
    CHECK(one_camera_wide_extra(2560, 1080) == 96);
    // SeamView (s = 2.0, cy = 1, k = 1) + OneCameraHud framing on 16:9 (1920x1080, extra 43) and 20:9 (2712x1220, extra 85).
    const SeamView saved_sv = seam_view();
    seam_view() = SeamView{};
    {
        const SingleViews f16 = compute_single_views(1920, 1080, SingleScene::OneCamera, 43, 2);
        CHECK(near(f16.picture.h, 1080.0f, 0.5f) && near(f16.picture.w, 342.0f * (1080.0f / 192.0f), 0.5f));
        CHECK(near(f16.picture.y + f16.picture.h / 2, 540.0f, 0.5f));
        CHECK(near(f16.views.top.y, f16.picture.y, 0.5f) && near(f16.views.top.h, f16.picture.h / 2.0f, 0.5f));
        CHECK(near(f16.views.bottom.y, 540.0f, 0.5f) && near(f16.views.bottom.h, f16.picture.h / 2.0f, 0.5f));
        CHECK(near(f16.hud.w, 1920.0f, 0.5f) && f16.hud.x >= -0.5f && f16.hud.y >= 0.0f &&
              f16.hud.x + f16.hud.w <= 1920.5f && f16.hud.y + f16.hud.h <= 1080.5f);
        const SingleViews f20 = compute_single_views(2712, 1220, SingleScene::OneCamera, 85, 2);
        CHECK(near(f20.picture.h, 1220.0f, 3.0f) && near(f20.picture.w, 2712.0f, 0.5f));
        CHECK(near(f20.views.top.y, f20.picture.y, 0.5f) && near(f20.views.top.h, f20.picture.h / 2.0f, 0.5f));
        CHECK(near(f20.views.bottom.y, 610.0f, 0.5f) && near(f20.views.bottom.h, f20.picture.h / 2.0f, 0.5f));
        CHECK(near(f20.hud.h, 1220.0f, 0.5f) && near(f20.hud.w, 2712.0f, 6.0f) &&
              f20.hud.x >= 0.0f && f20.hud.y >= -0.5f &&
              f20.hud.x + f20.hud.w <= 2712.5f && f20.hud.y + f20.hud.h <= 1220.5f);
    }
    seam_view() = saved_sv;
    have = 0;  // (a new course)
    CHECK(ffcc_union_pick(0, 1, 4, 0, &have, fit, last) == nullptr);
}

// Single's framing (SeamFit) follows how high the top screen's picture reaches; ffcc_union_reach finds that.
static void test_fit() {
    const SeamView saved = seam_view();
    seam_view() = SeamView{};
    SeamFit fit;
    CHECK(near(seam_view_now().s, 2.0f, 0.001f));
    for (int i = 0; i < 400; i++) fit.frame(4.0f);  // (a tall boss: from -1 to 4.1)
    CHECK(near(seam_view_now().s, 2.55f, 0.02f) && near(seam_view_now().cy, 1.55f, 0.02f));
    fit.frame(1.0f);
    CHECK(near(seam_view_now().s, 2.55f, 0.02f));  // (held: he is out of sight for a moment)
    for (int i = 0; i < 1500; i++) fit.frame(0.5f);
    CHECK(near(seam_view_now().s, 1.3f, 0.02f) && near(seam_view_now().cy, 0.3f, 0.02f));
    for (int i = 0; i < 1500; i++) fit.frame(50.0f);
    CHECK(near(seam_view_now().s, 3.5f, 0.02f));
    // (the touch screen's bottom edge stays at the picture's bottom in every framing)
    CHECK(near((-1.0f - seam_view_now().cy) / seam_view_now().s, -1.0f, 0.01f));
    fit.reset();
    CHECK(near(seam_view_now().s, 2.0f, 0.001f));
    seam_view() = saved;

    static int32_t at[8][3][4];
    double id[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    for (int i = 0; i < 8; i++) {
        for (int k = 0; k < 3; k++) at[i][k][1] = i * 0x200, at[i][k][3] = 0x1000;
    }
    FfccUPoly list[8] = {};
    for (int i = 0; i < 8; i++) {
        list[i].nv = 3;
        for (int k = 0; k < 3; k++) list[i].pos[k] = at[i][k];
    }
    float reach = 9.0f;
    CHECK(!ffcc_union_reach(list, 2, id, 1.0, 0.0, &reach) && reach == 9.0f);  // (too few to tell)
    CHECK(ffcc_union_reach(list, 8, id, 1.0, 0.0, &reach) && near(reach, 0.875f, 0.001f));
    id[1][1] = 1000.0;  // (a cut's frame, its halves from two shots: no height to frame)
    CHECK(!ffcc_union_reach(list, 8, id, 1.0, 0.0, &reach) && near(reach, 0.875f, 0.001f));
}

// A cutscene that fitted once stays one camera through cuts that do not fit.
static void test_latch_stay() {
    UnionLatch l;
    int bad = 0;
    CHECK(!l.update("boss_wind", false, 1, bad, true));
    bad = 9;
    CHECK(!l.update("boss_wind", false, 0, bad, true) && bad == 0);
    bad = 9;
    CHECK(l.update("boss_wind", false, 0, bad, false));
    CHECK(single_one_camera_ph("boss_wind", false) && single_one_camera_ph("isle_main", false));
    CHECK(!single_one_camera_ph("isle_main", true) && !single_one_camera_ph("boss_pluck", false));
    CHECK(!single_one_camera_ph("sea_fishing", false) && !single_one_camera_ph("demo_title", false));
}

int main() {
    test_union_copies();
    test_union_doubles();
    test_fit();
    test_latch_stay();
    test_clip();
    test_render_choice();
    test_touch();
    test_scene_and_text();
    test_fishing();
    test_held_2d();
    test_field_sprites();
    test_union();
    test_union_shift();
    test_wide();
    test_boss_fights();
    joined_hud_touch();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("seam_camera: ok");
    return 0;
}
