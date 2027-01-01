// The Single screen layout (frontend/src/single_screen.hpp): the scene each kind of frame gets, where each screen
// goes in each scene, and that a click lands on the DS point under it (to_ds through views.bottom).
#include <array>
#include <initializer_list>
#include <string_view>
#include <vector>
#include <cmath>
#include <cstdio>

#include "minimap.hpp"
#include "obj_rect.hpp"
#include "hd_text.hpp"
#include "single_screen.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr;

static bool close_to(float a, float b, float eps = 0.6f) { return std::fabs(a - b) <= eps; }
static bool inside(const Rect& r, float w, float h) {
    return r.x >= -0.01f && r.y >= -0.01f && r.x + r.w <= w + 0.01f && r.y + r.h <= h + 0.01f;
}
static bool overlap(const Rect& a, const Rect& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}
constexpr int k169 = 43;  // 16:9's widescreen extra ((192 * 16 / 9 - 256) / 2)

static void test_scenes() {
    SingleFrame f;
    f.playing = 1, f.wide_layer = 1;
    CHECK(single_scene(f) == SingleScene::Field);
    f.wide_layer = 0;
    CHECK(single_scene(f) == SingleScene::Map);
    f.playing = 0;
    CHECK(single_scene(f) == SingleScene::Panels);
    f.wide_layer = 1;
    CHECK(single_scene(f) == SingleScene::Panels);  // (the file select: 2D, whichever screen engine A is on)
    // Not known: the screens decide (3D on the touch screen is the field; on top it may be the title).
    f.playing = -1, f.wide_layer = 1;
    CHECK(single_scene(f) == SingleScene::Field);
    f.wide_layer = 0;
    CHECK(single_scene(f) == SingleScene::Panels);
    // 3D on both screens, whatever else.
    f.dual_3d = true;
    CHECK(single_scene(f) == SingleScene::Stitched);
    f.playing = 1;
    CHECK(single_scene(f) == SingleScene::Stitched);
    // A picture story: its own view (3D on both screens aside).
    f.dual_3d = false, f.story = true;
    CHECK(single_scene(f) == SingleScene::Story);
    f.story = false;
    // Spirit Tracks' train: the field (its touch controls are on the touch screen, the main view), whatever the mode.
    f.train = true, f.playing = -1, f.wide_layer = 0;
    CHECK(single_scene(f) == SingleScene::Field);
    CHECK(std::string_view(single_scene_name(SingleScene::Field)) == "field");
}

static void test_field() {
    const float W = 1920, H = 1080;
    const SingleViews s = compute_single_views(W, H, SingleScene::Field, k169, 1);
    // The touch screen fills the 16:9 window (wide), alone.
    CHECK(s.views.bottom_shown && !s.views.top_shown);
    const Rect& p = s.views.bottom;  // (342 x 192 is a hair wider than 16:9: width-limited by 2 pixels)
    CHECK(p.h > H - 3 && p.h <= H + 0.01f);
    CHECK(close_to(p.w, W) && close_to(p.w / p.h, (256 + 2 * k169) / 192.0f, 0.01f));
    CHECK(inside(s.views.bottom, W, H));
    // The minimap: top-right of the picture, under the item icon, the map's shape, inside the picture.
    CHECK(s.mini_shown);
    CHECK(close_to(s.mini.h, p.h * kSingleMapHeight));
    CHECK(close_to(s.mini.w / s.mini.h, kSingleMapAspect, 0.01f));
    CHECK(s.mini.x > W / 2 && close_to(s.mini.y, p.y + p.h * 0.185f));
    CHECK(inside(s.mini, s.views.bottom.x + s.views.bottom.w, s.views.bottom.y + s.views.bottom.h));
    // At sea it goes up to the top.
    const SingleViews sea = compute_single_views(W, H, SingleScene::Field, k169, 1, true, true);
    CHECK(sea.mini.y < s.mini.y && close_to(sea.mini.y, p.y + p.h * 0.035f));
    // (Phantom Hourglass left-handed has the hearts in that corner, two rows of eight, 31 DS pixels: at the land's place
    // it is clear of them, which is where the frontend then keeps it.)
    CHECK(s.mini.y > p.y + p.h * 31 / 192 && sea.mini.y < p.y + p.h * 31 / 192);
    // The minimap's HD text: placed on the whole top screen, of which the minimap is the 6, 6, 244 x 170 part,
    // so a letter at a DS point lands where that point's pixels are (and one in the margin is clipped away).
    {
        const Rect whole = single_map_screen_rect(s.mini);
        const float sx = s.mini.w / 244.0f, sy = s.mini.h / 170.0f;
        CHECK(close_to(whole.w, 256 * sx) && close_to(whole.h, 192 * sy));
        CHECK(close_to(whole.x + 6 * sx, s.mini.x) && close_to(whole.y + 6 * sy, s.mini.y));
        CHECK(close_to(whole.x + 250 * sx, s.mini.x + s.mini.w));
        CHECK(close_to(whole.y + 176 * sy, s.mini.y + s.mini.h));
        CHECK(close_to(whole.x + 128 * sx, s.mini.x + 122 * sx) && close_to(whole.y + 96 * sy, s.mini.y + 90 * sy));
    }
    // Not allowed (dialogue, a cutscene): not shown.
    CHECK(!compute_single_views(W, H, SingleScene::Field, k169, 1, false).mini_shown);
    // The train: the minimap on the left, under the hearts.
    const SingleViews tr = compute_single_views(W, H, SingleScene::Field, k169, 1, true, false, true);
    CHECK(tr.mini_shown && tr.mini.x < W / 4 && close_to(tr.mini.y, s.mini.y) && close_to(tr.mini.w, s.mini.w));
    // A 4:3 picture (no widescreen) in the 16:9 window: pillarboxed, the minimap still inside the picture.
    const SingleViews n = compute_single_views(W, H, SingleScene::Field, 0, 1);
    CHECK(close_to(n.views.bottom.w, H * 4 / 3) && close_to(n.views.bottom.x, (W - H * 4 / 3) / 2));
    CHECK(n.mini.x + n.mini.w <= n.views.bottom.x + n.views.bottom.w);
    // A click in the middle of the picture is the middle of the DS touch screen; at the wide picture's far left, x 0.
    int x = 0, y = 0;
    to_ds(s.views.bottom, k169, W / 2, H / 2, x, y);
    CHECK(x == 128 && y == 96);
    to_ds(s.views.bottom, k169, 1, H / 2, x, y);
    CHECK(x == 0);
}

static void test_map() {
    const float W = 1920, H = 1080;
    const SingleViews s = compute_single_views(W, H, SingleScene::Map, k169, 0);
    // The map (touch screen, 2D, 4:3) at full height on the left; the 3D (top, wide) in the column beside it.
    CHECK(s.views.bottom_shown && s.views.top_shown && s.framed);
    CHECK(close_to(s.views.bottom.x, 0) && close_to(s.views.bottom.h, H));
    CHECK(close_to(s.views.bottom.w, H * 4 / 3));
    CHECK(s.views.top.x >= s.views.bottom.x + s.views.bottom.w);
    CHECK(inside(s.views.top, W, H) && !overlap(s.views.top, s.views.bottom));
    CHECK(close_to(s.views.top.w / s.views.top.h, 256 / 192.0f, 0.01f));
    // A click on the map's centre: the DS's centre.
    int x = 0, y = 0;
    to_ds(s.views.bottom, 0, s.views.bottom.x + s.views.bottom.w / 2, H / 2, x, y);
    CHECK(x == 128 && y == 96);
    // A 4:3 window: the map leaves a quarter of the width for the 3D.
    const SingleViews q = compute_single_views(1024, 768, SingleScene::Map, 0, 0);
    CHECK(close_to(q.views.bottom.w, 768) && q.views.top.w > 0 && inside(q.views.top, 1024, 768));
}

static void test_panels() {
    const float W = 1920, H = 1080;
    const SingleViews s = compute_single_views(W, H, SingleScene::Panels, 0, 1);
    // Both 4:3, the same height, side by side, the touch screen on the right, centred, in the window.
    CHECK(s.views.top_shown && s.views.bottom_shown);
    CHECK(close_to(s.views.top.h, s.views.bottom.h) && close_to(s.views.top.w, s.views.bottom.w));
    CHECK(s.views.bottom.x > s.views.top.x + s.views.top.w);
    CHECK(inside(s.views.top, W, H) && inside(s.views.bottom, W, H));
    CHECK(close_to(s.views.top.x, W - (s.views.bottom.x + s.views.bottom.w)));
    int x = 0, y = 0;
    to_ds(s.views.bottom, 0, s.views.bottom.x + 0.5f, s.views.bottom.y + 0.5f, x, y);
    CHECK(x == 0 && y == 0);
    // Wide 3D on top (the title's sky): the left pane is wider.
    const SingleViews t = compute_single_views(W, H, SingleScene::Panels, k169, 0);
    CHECK(t.views.top.w > t.views.bottom.w && inside(t.views.top, W, H) && inside(t.views.bottom, W, H));
}

static void test_stitched() {
    const float W = 1920, H = 1080;
    const SingleViews s = compute_single_views(W, H, SingleScene::Stitched, k169, 2);
    CHECK(s.views.top_shown && s.views.bottom_shown);
    CHECK(close_to(s.views.top.y + s.views.top.h, s.views.bottom.y));  // joined
    CHECK(close_to(s.views.top.h + s.views.bottom.h, H));
    CHECK(close_to(s.views.top.w, s.views.bottom.w));
    // The same as the Both layout in two-screen 3D: nothing moves when the scene starts.
    const Views b = compute_views(W, H, Layout::Both, false, k169, 2);
    CHECK(close_to(b.bottom.x, s.views.bottom.x) && close_to(b.bottom.y, s.views.bottom.y));
}

static void test_story() {
    // layout.hpp's story view (the picture, no widescreen sides, the narration's band under it), no minimap.
    const SingleViews s = compute_single_views(1920, 1080, SingleScene::Story, k169, 1);
    const Views st = compute_story_views(1920, 1080);
    CHECK(!s.mini_shown && !s.framed && s.views.bottom_shown == st.bottom_shown && s.views.top_shown == st.top_shown);
    CHECK(close_to(s.views.bottom.x, st.bottom.x) && close_to(s.views.bottom.w, st.bottom.w));
    CHECK(close_to(s.views.top.y, st.top.y) && close_to(s.views.top.h, st.top.h));
    CHECK(std::string_view(single_scene_name(SingleScene::Story)) == "story");
}

static void test_layout_single_is_touch() {
    // Code that asks compute_views for Layout::Single gets the touch screen (the Field's main view).
    const Views a = compute_views(1280, 720, Layout::Single, false, k169, 1);
    const Views b = compute_views(1280, 720, Layout::Bottom, false, k169, 1);
    CHECK(a.bottom_shown && !a.top_shown && close_to(a.bottom.w, b.bottom.w) && close_to(a.bottom.x, b.bottom.x));
    // The phone held sideways (20:9): the picture is still whole, centred.
    const SingleViews p = compute_single_views(2400, 1080, SingleScene::Field, k169, 1);
    CHECK(inside(p.views.bottom, 2400, 1080) && close_to(p.views.bottom.x, (2400 - p.views.bottom.w) / 2));
}

static void test_title() {
    // The title's scene comes first: the logo on the top screen, or over both.
    SingleFrame f;
    f.dual_3d = true, f.playing = 0, f.title = 1;
    CHECK(single_scene(f) == SingleScene::Title);
    f.title = 2;
    CHECK(single_scene(f) == SingleScene::TitleJoined);
    f.title = 0;
    CHECK(single_scene(f) == SingleScene::Stitched);
    // The top screen's wide picture covers a 16:9 window; the touch screen, unseen, the same place (taps anywhere).
    const float W = 1920, H = 1080;
    SingleViews s = compute_single_views(W, H, SingleScene::Title, k169, 2);
    CHECK(s.views.top_shown && s.views.bottom_shown && s.touch_unseen && s.title_words);
    CHECK(s.views.top.w >= W - 0.5f && s.views.top.h >= H - 0.5f);
    CHECK(close_to(s.views.top.x + s.views.top.w / 2, W / 2) && close_to(s.views.top.y + s.views.top.h / 2, H / 2));
    CHECK(s.views.bottom.x == s.views.top.x && s.views.bottom.w == s.views.top.w);
    CHECK(s.words_y > H * 0.6f && s.copyright_y > s.words_y && s.copyright_y < H);
    int x = 0, y = 0;
    to_ds(s.views.bottom, k169, W / 2, H / 2, x, y);
    CHECK(x >= 126 && x <= 130 && y >= 94 && y <= 98);  // (the middle of the window: the middle of the DS screen)
    // A 4:3 picture in a wide window is fitted to the height (the logo kept whole), not cropped.
    s = compute_single_views(W, H, SingleScene::Title, 0, 2);
    CHECK(close_to(s.views.top.h, H) && close_to(s.views.top.w, H * 256 / 192) && inside(s.views.top, W, H));
    // Joined: as stitched, and no words of ours: both screens are whole, so the game's own banner ("Touch the
    // screen!" and the copyright) is in the picture, in DS pixels or as HD text; ours over it doubled both.
    s = compute_single_views(W, H, SingleScene::TitleJoined, k169, 2);
    const SingleViews st = compute_single_views(W, H, SingleScene::Stitched, k169, 2);
    CHECK(s.views.top.y == st.views.top.y && s.views.bottom.h == st.views.bottom.h && !s.touch_unseen);
    CHECK(s.views.top_shown && s.views.bottom_shown && !s.title_words);
    CHECK(std::string_view(single_scene_name(SingleScene::Title)) == "title");
}

static void test_message_place() {
    // The message box over the field: at the top, 0.8 of the picture's DS scale, centred; at most 62% of the width.
    const Rect p{0, 0, 1920, 1080};
    Rect r = place_message_box(p, 224, 77);
    const float s = 1080.0f / 192.0f * 0.8f;
    CHECK(close_to(r.w, 224 * s) && close_to(r.h, 77 * s) && close_to(r.y, 108) && close_to(r.x + r.w / 2, 960));
    r = place_message_box({0, 0, 800, 1080}, 224, 77);  // (a narrow picture: kept to 62% of its width)
    CHECK(close_to(r.w, 800 * 0.62f) && close_to(r.x, 400 - 800 * 0.31f));
    r = place_message_box(p, 0, 10);
    CHECK(r.w == 0 && r.h == 0);
}

// The scenes with a view of their own (LinkFarore's single.c): the opening, the title, Crayk's fight.
static void test_own_views() {
    SingleFrame f;
    f.playing = 0, f.dual_3d = true, f.opening = true;
    CHECK(single_scene(f) == SingleScene::Opening);
    f.title = 1;
    CHECK(single_scene(f) == SingleScene::Title);
    f = SingleFrame{};
    f.playing = 1, f.dual_3d = true, f.eye = 1;
    CHECK(single_scene(f) == SingleScene::EyeIntro);
    f.eye = 2;
    CHECK(single_scene(f) == SingleScene::Eye);
    f.dual_3d = false;
    CHECK(single_scene(f) == SingleScene::Field);
    SeamView v;
    CHECK(single_fixed_view(SingleScene::Opening, v) && v.k == 1 && v.s > 1 && v.cy == 0);
    CHECK(single_fixed_view(SingleScene::Title, v) && v.k == 1 && v.s > 1 && v.cy == 1);
    CHECK(!single_fixed_view(SingleScene::OneCamera, v) && !single_fixed_view(SingleScene::Field, v));
    // Each covers the window at any shape; the glass stays inside it.
    for (const auto& win : {std::pair<float, float>{1920, 1080}, {1280, 960}, {2560, 1080}, {2400, 1080}}) {
        const float W = win.first, H = win.second;
        for (SingleScene sc : {SingleScene::Opening, SingleScene::Eye, SingleScene::EyeIntro}) {
            const int extra = single_wide_extra(sc, int(W), int(H), true);
            const SingleViews s = compute_single_views(W, H, sc, extra, 2);
            CHECK(s.picture.x < 4 && s.picture.y < 4 && s.picture.w > W - 8 && s.picture.h > H - 8);
            CHECK(s.views.bottom_shown && s.touch_unseen == (sc == SingleScene::EyeIntro));
            if (sc == SingleScene::Eye)
                CHECK(s.mini.x > W / 2 && s.mini.x + s.mini.w < W && s.mini.y + s.mini.h < H && close_to(s.mini.w, s.mini.h));
        }
    }
    // Crayk: his entrance until his eye's camera or the player has Link, then through short losses of control.
    EyeScene e;
    CHECK(e.frame(3, false, 19.0f) == 1);
    CHECK(e.frame(3, true, 19.0f) == 2);
    for (int i = 0; i < 200; i++) CHECK(e.frame(3, false, 19.0f) == 2);
    for (int i = 0; i < 60; i++) e.frame(3, false, 19.0f);
    CHECK(e.now() == 1);
    CHECK(e.frame(3, false, 1.6f) == 2);
    e.frame(3, true, 19.0f);
    CHECK(e.frame(4, false, 19.0f) == 1);  // (a new visit)
}

// The corner map makes room: eased, never stepping; and how it tells what is under it.
static void test_mini_fade() {
    MiniMapFade m;
    CHECK(close_to(m.now(), MiniMapFade::kFull));
    float last = m.now();
    for (int i = 0; i < 60; i++) {
        const float a = m.frame(MiniMapFade::Under);
        CHECK(a <= last && last - a < 0.2f);
        last = a;
    }
    CHECK(close_to(last, MiniMapFade::kUnder * MiniMapFade::kFull));
    CHECK(!m.aside());  // (faint over Link: still the map's to tap)
    m.frame(MiniMapFade::Aside);
    CHECK(m.aside() && m.now() > 0);  // (from the first frame on, not only once it has faded out)
    for (int i = 0; i < 60; i++) m.frame(MiniMapFade::Aside);
    CHECK(m.now() == 0);
    for (int i = 0; i < 60; i++) m.frame(MiniMapFade::Clear);
    CHECK(!m.aside());
    CHECK(close_to(m.now(), MiniMapFade::kFull));
    const Rect r{1400, 200, 500, 350};
    CHECK(MiniMapFade::hides(r, 1080, 1600, 300, 1, 1) && MiniMapFade::hides(r, 1080, 1380, 300, 1, 1));
    CHECK(!MiniMapFade::hides(r, 1080, 1000, 300, 1, 1) && !MiniMapFade::hides(r, 1080, 1600, 700, 1, 1));
}

// The corner map steps aside for a name or an answer that reaches it or its key hints, not for a button's number.
static void test_text_over_map() {
    struct B { float x0, y0, x1, y1; };
    SingleViews s;
    s.picture = {0, 0, 1280, 720};
    s.mini = {907, 170, 347, 205}, s.mini_shown = true;
    const Rect touch{0, 0, 1280, 720};
    const auto over = [&](B b) { return text_over_map(s, touch, 43.0f, std::vector<B>{b}); };
    CHECK(over({64, 40, 192, 56}));    // (a temple's name: its ribbon is under the hints)
    CHECK(!over({64, 150, 192, 180})); // (a message at the bottom)
    CHECK(!over({20, 40, 90, 56}));    // (on the other side)
    CHECK(!over({200, 50, 220, 60}));  // (a number)
    s.mini_shown = false;
    CHECK(!over({64, 40, 192, 56}));
}

// The title covers a square and a tall window, further off once the logo would not fit; a wide one is left as it was.
static void test_cover_title() {
    SingleViews s = compute_single_views(1280, 720, SingleScene::Title, 43, 2);
    const Rect was = s.views.top;
    CHECK(cover_title(s, 1280, 720) == 1.0f && close_to(s.views.top.w, was.w));
    s = compute_single_views(720, 720, SingleScene::Title, 0, 2);
    CHECK(cover_title(s, 720, 720) == 1.0f && close_to(s.views.top.h, 720) && close_to(s.views.top.x, -120));
    s = compute_single_views(540, 960, SingleScene::Title, 0, 2);
    const float far = cover_title(s, 540, 960);
    CHECK(far > 1.4f && far < 1.6f && close_to(s.views.bottom.h, 960));
}

// The renderer's width in Single: the window's shape for every scene, a dragged window's when it has come to rest.
static void test_width() {
    CHECK(single_wide_extra(SingleScene::Field, 1920, 1080, true) == 43);
    CHECK(single_wide_extra(SingleScene::OneCamera, 1920, 1080, true) == 43);
    CHECK(single_wide_extra(SingleScene::Stitched, 1920, 1080, true) == 213);
    CHECK(single_wide_extra(SingleScene::Field, 1920, 1080, false) == 0);
    CHECK(single_wide_extra(SingleScene::OneCamera, 1920, 1080, false) == 43);
    CHECK(single_wide_extra(SingleScene::Field, 1024, 768, true) == 0);
    CHECK(single_wide_extra(SingleScene::Field, 1080, 2400, true) == 0);
    CHECK(single_wide_extra(SingleScene::Field, 9000, 1080, true) == kOneViewMaxExtra);
    CHECK(single_wide_extra(SingleScene::Field, 0, 0, true) == 0);
    SceneWidth w;
    CHECK(w.frame(SingleScene::Field, 1920, 1080, true) == 43);
    for (int i = 0; i < SceneWidth::kStill; i++) CHECK(w.frame(SingleScene::Field, 1920 + 40 * i, 1080, true) == 43);
    int now = 43;
    for (int i = 0; i < SceneWidth::kStill + 1; i++) now = w.frame(SingleScene::Field, 2560, 1080, true);
    CHECK(now == single_wide_extra(SingleScene::Field, 2560, 1080, true) && now > 43);
    CHECK(w.frame(SingleScene::Stitched, 2560, 1080, true) == single_wide_extra(SingleScene::Stitched, 2560, 1080, true));
}

static void test_hints() {
    // The map peek: Field only; the map 80% of the height, in the middle, over the scene.
    SingleFrame f;
    f.playing = 1, f.wide_layer = 1, f.peek = true;
    CHECK(single_scene(f) == SingleScene::Peek);
    f.playing = 0;
    CHECK(single_scene(f) == SingleScene::Panels);
    f.playing = 1, f.dual_3d = true;
    CHECK(single_scene(f) == SingleScene::Stitched);
    const float W = 1920, H = 1080;
    SingleViews p = compute_single_views(W, H, SingleScene::Peek, k169, 1);
    CHECK(!p.views.top_shown && p.views.bottom_shown && p.mini_shown && close_to(p.mini.h, H * 0.8f));
    CHECK(close_to(p.mini.x + p.mini.w / 2, W / 2) && close_to(p.mini.y + p.mini.h / 2, H / 2));
    p = compute_single_views(1080, 2400, SingleScene::Peek, 0, 1);  // (a phone upright: its width)
    CHECK(p.mini.y >= p.picture.y && p.mini.y + p.mini.h <= p.picture.y + p.picture.h);  // (not over the phone's buttons)
    // Back: clear of the phone's FPS counter where that starts (its middle at 0.9, 0.06 of the window).
    const Rect up = peek_back_rect(p.mini, 1080, 2400, 120, 50, 16);
    CHECK(up.y > 2400 * 0.06f + 100 && up.y + up.h < p.mini.y + p.mini.h && up.x + up.w < p.mini.x + p.mini.w);
    CHECK(close_to(peek_back_rect({100, 50, 800, 600}, 1920, 1080, 120, 50, 16).y, 66));
    CHECK(p.mini.x > 0 && p.mini.w < 1080 && close_to(p.mini.w / p.mini.h, kSingleMapAspect));
    // The minimap's place is kept when it is not shown (the hints go beside it).
    SingleViews s = compute_single_views(W, H, SingleScene::Field, k169, 1, false);
    CHECK(!s.mini_shown && s.mini.w > 0);
    // Hints right-aligned left of the minimap, stacked; off: in the corner.
    const float h = 0.062f * H;
    MiniHintRects r = place_mini_hints(s, true, 200, 150, h);
    CHECK(close_to(r.map.x + r.map.w, s.mini.x - h * 0.22f) && close_to(r.hide.x + r.hide.w, r.map.x + r.map.w));
    CHECK(close_to(r.map.y, s.mini.y) && r.hide.y > r.map.y + h);
    r = place_mini_hints(s, false, 200, 150, h);
    CHECK(close_to(r.map.x + r.map.w, s.picture.x + s.picture.w - H * 0.025f));
    // The train's minimap on the left: the hints to its right, left-aligned.
    const SingleViews t = compute_single_views(W, H, SingleScene::Field, k169, 1, true, false, true);
    r = place_mini_hints(t, true, 200, 150, h);
    CHECK(close_to(r.map.x, t.mini.x + t.mini.w + h * 0.22f) && close_to(r.hide.x, r.map.x));
    // Hits: the last added on top; outside, none.
    HintHits hits;
    hits.add(r.map, HintAction::Map);
    hits.add(r.hide, HintAction::Hide);
    hits.add({0, 0, 0, 10}, HintAction::Map);  // (empty: not added)
    CHECK(hits.count == 2);
    CHECK(hits.at(r.map.x + 1, r.map.y + 1) == HintAction::Map && hits.at(r.hide.x + 1, r.hide.y + 1) == HintAction::Hide);
    CHECK(hits.at(W - 1, H - 1) == HintAction::None);
    CHECK(std::string_view(single_scene_name(SingleScene::Peek)) == "map peek");
}

// A minimap the player dragged and sized: there in the field, on foot and on a vehicle; the big map (the peek) and every
// other scene as without it.
static void test_dragged_minimap() {
    struct Shape { float w, h; int extra; };
    const Shape shapes[] = {{960, 720, 0}, {1280, 800, 26}, {1280, 720, k169}, {1680, 720, 96}, {1280, 720, 96},
                            {1080, 2400, 0}, {2400, 1080, 96}};
    for (const Shape& w : shapes)
        for (const int side : {-1, 1})
            for (const float scale : {0.5f, 1.0f, 2.0f})
                for (const int vehicle : {0, 1, 2}) {
                    MapPlace place;
                    place.custom = true, place.side = side, place.mx = 0.2f, place.my = 0.7f, place.scale = scale;
                    const auto views = [&](SingleScene scene) {
                        return compute_single_views(w.w, w.h, scene, w.extra, 1, true, vehicle == 1, vehicle == 2);
                    };
                    SingleViews s = views(SingleScene::Field);
                    place_single_minimap(s, place, w.w, w.h);
                    const Rect at = PlacedMap::rect(place, s.mini, w.w, w.h, kSingleMapAspect);
                    CHECK(close_to(s.mini.x, at.x) && close_to(s.mini.y, at.y) && close_to(s.mini.h, at.h));
                    for (const SingleScene scene : {SingleScene::Peek, SingleScene::Eye, SingleScene::Board}) {
                        const SingleViews was = views(scene);
                        SingleViews p = was;
                        place_single_minimap(p, place, w.w, w.h);
                        CHECK(p.mini.x == was.mini.x && p.mini.y == was.mini.y && p.mini.w == was.mini.w && p.mini.h == was.mini.h);
                    }
                    SingleViews back = views(SingleScene::Field);  // (the big map closed: where it was)
                    place_single_minimap(back, place, w.w, w.h);
                    CHECK(back.mini.x == s.mini.x && back.mini.y == s.mini.y && back.mini.h == s.mini.h);
                    SingleViews none = views(SingleScene::Field);
                    const Rect own = none.mini;
                    place_single_minimap(none, MapPlace{}, w.w, w.h);  // (never dragged: the scene's own place)
                    CHECK(none.mini.x == own.x && none.mini.y == own.y && none.mini.h == own.h);
                }
}

// The equipped item's sprites in the top right corner, as read in the games: x, y, w, h.
static std::vector<ObjRect> sprites(std::initializer_list<std::array<int, 4>> boxes) {
    std::vector<ObjRect> out;
    for (const auto& b : boxes) {
        ObjRect o;
        o.x0 = float(b[0]), o.y0 = float(b[1]), o.x1 = float(b[0] + b[2]), o.y1 = float(b[1] + b[3]);
        out.push_back(o);
    }
    return out;
}

static void test_hints_under_item() {
    const auto ph = sprites({{234, 6, 16, 16}, {241, 13, 16, 16}, {227, 13, 16, 16}, {241, -1, 16, 16}, {227, -1, 16, 16}});
    const auto ph_out = sprites({{218, 6, 32, 32}, {218, 44, 32, 16}, {226, 39, 16, 8}, {234, 38, 16, 8}, {234, 22, 16, 16},
                                 {210, 22, 8, 16}, {218, 38, 16, 8}, {250, 22, 8, 16}, {234, -2, 16, 8}, {210, 6, 8, 16},
                                 {218, -2, 16, 8}, {250, 6, 8, 16}});  // (its circle, "Put Away" under it)
    const auto st = sprites({{237, 24, 8, 16}, {244, 24, 8, 16}, {223, 8, 16, 16}, {226, 11, 32, 32}, {226, -3, 32, 32},
                             {212, 11, 32, 32}, {212, -3, 32, 32}});
    const auto st_out = sprites({{213, 9, 32, 32}, {212, 57, 32, 8}, {244, 65, 8, 8}, {244, 57, 8, 8}, {227, 47, 8, 8},
                                 {238, 33, 16, 16}, {206, 33, 16, 16}, {238, 1, 16, 16}, {206, 1, 16, 16}, {238, 17, 16, 8}});
    CornerBox b;
    CHECK(corner_item_box(ph, b) && close_to(b.x0, 227) && close_to(b.x1, 256) && close_to(b.y0, 0) && close_to(b.y1, 29));
    CHECK(corner_item_box(ph_out, b) && close_to(b.x0, 210) && close_to(b.y1, 60));
    CHECK(corner_item_box(st, b) && close_to(b.x0, 212) && close_to(b.y1, 43));
    CHECK(corner_item_box(st_out, b) && close_to(b.x0, 206) && close_to(b.y1, 73));
    // Not an item: nothing, a row of hearts, the Items button, a mark over the scene, a screen of mist.
    for (const auto& none : {sprites({}), sprites({{200, 1, 16, 16}, {213, 1, 16, 16}, {226, 1, 16, 16}, {239, 1, 16, 16}}),
                             sprites({{204, 166, 32, 16}}), sprites({{230, 40, 16, 16}}), sprites({{192, 0, 64, 64}})})
        CHECK(!corner_item_box(none, b));
    // A mark elsewhere in the corner does not make it taller.
    auto marked = ph;
    marked.push_back(sprites({{230, 60, 16, 16}})[0]);
    CHECK(corner_item_box(marked, b) && close_to(b.y1, 29));

    // Steady: it grows at once, and is smaller, or gone, only after a while.
    CornerItem c;
    CHECK(!c.on() && c.rect({0, 0, 1024, 768}, 0).w == 0);
    c.frame(ph), c.frame(ph_out);
    const float big = c.rect({0, 0, 1024, 768}, 0).h;
    CHECK(c.on() && close_to(big, 240));
    for (int i = 0; i < CornerItem::kHold - 1; i++) c.frame(ph);
    CHECK(close_to(c.rect({0, 0, 1024, 768}, 0).h, big));
    c.frame(ph);
    CHECK(close_to(c.rect({0, 0, 1024, 768}, 0).h, 116));
    for (int i = 0; i < CornerItem::kHold; i++) c.frame({});
    CHECK(!c.on());

    // The hints, in every shape of window, with the minimap anywhere at any size: never on the item, inside the picture,
    // just under it with the minimap off.
    struct Shape { float w, h; int extra; };
    const Shape shapes[] = {{960, 720, 0}, {1280, 800, 26}, {1920, 1080, k169}, {1680, 720, 96}, {900, 900, k169},
                            {1280, 720, 96}, {1080, 2400, 0}, {2400, 1080, 0}};
    for (const Shape& w : shapes)
        for (const auto* objs : {&ph, &ph_out, &st, &st_out})
            for (const float wide : {0.10f, 0.20f})
                for (int at = 0; at < 60; at++) {
                    CornerItem item;
                    item.frame(*objs);
                    const HudMove move{200, 0, 256, 80, w.extra};
                    SingleViews s = compute_single_views(w.w, w.h, SingleScene::Field, w.extra, 1);
                    const Rect r = item.rect(s.views.bottom, w.extra, &move, 1);
                    CHECK(close_to(r.x + r.w, s.picture.x + s.picture.w, s.picture.w * 0.02f));  // (at the picture's edge)
                    if (at) {  // (dragged: down the right side, small to large)
                        MapPlace place;
                        place.custom = true, place.side = 1, place.mx = 0.05f + 0.1f * float(at % 3);
                        place.my = 0.05f * float(at / 3), place.scale = 0.5f + 0.5f * float(at % 4);
                        s.mini = PlacedMap::rect(place, s.mini, w.w, w.h, kSingleMapAspect);
                    }
                    const float h = s.picture.h * 0.062f, gap = h * 0.22f, wm = s.picture.h * wide * 0.8f, wh = s.picture.h * wide;
                    for (const bool on : {false, true}) {
                        const MiniHintRects m = place_mini_hints(s, on, wm, wh, h, r), was = place_mini_hints(s, on, wm, wh, h);
                        CHECK(!overlap(m.map, r) && !overlap(m.hide, r) && !overlap(m.map, m.hide));
                        CHECK(close_to(m.map.x, was.map.x) && close_to(m.hide.x, was.hide.x));
                        if (s.mini.x + s.mini.w / 2 < s.picture.x + s.picture.w / 2) continue;
                        if (!on) {
                            CHECK(close_to(m.map.y, r.y + r.h + gap) && m.hide.y + h <= s.picture.y + s.picture.h);
                        } else if (!overlap({std::min(was.map.x, was.hide.x), was.map.y, std::max(wm, wh), 2 * h + gap}, r)) {
                            CHECK(close_to(m.map.y, was.map.y));  // (beside a shown minimap: as without the item)
                        }
                        // A click where the hint is drawn is the hint's.
                        HintHits hits;
                        hits.add(m.map, HintAction::Map), hits.add(m.hide, HintAction::Hide);
                        CHECK(hits.at(m.map.x + 1, m.map.y + 1) == HintAction::Map && hits.at(m.hide.x + 1, m.hide.y + 1) == HintAction::Hide);
                    }
                }
    // No item, and the train's side: the place it was.
    const SingleViews t = compute_single_views(1920, 1080, SingleScene::Field, k169, 1, false, false, true);
    CHECK(close_to(place_mini_hints(t, false, 200, 150, 67, {1700, 0, 200, 200}).map.y, t.mini.y));
    CHECK(close_to(place_mini_hints(t, false, 200, 150, 67, Rect{}).map.y, t.mini.y));
}

// Spirit Tracks' minimap under the equipped item: the item's picture, its count and "Put Away" are whole, in every shape of
// window, the item put away or out; the map, its hints and the item are clear of one another, of the Items and Menu buttons
// at the bottom, and of a phone's buttons.
static void test_minimap_under_item() {
    const auto away = sprites({{237, 24, 8, 16}, {244, 24, 8, 16}, {223, 8, 16, 16}, {226, 11, 32, 32}, {226, -3, 32, 32},
                               {212, 11, 32, 32}, {212, -3, 32, 32}});
    const auto out = sprites({{213, 9, 32, 32}, {212, 57, 32, 8}, {244, 65, 8, 8}, {244, 57, 8, 8}, {227, 47, 8, 8},
                              {238, 33, 16, 16}, {206, 33, 16, 16}, {238, 1, 16, 16}, {206, 1, 16, 16}, {238, 17, 16, 8}});
    struct Shape { float w, h; int extra; };
    const Shape shapes[] = {{960, 720, 0}, {1280, 800, 26}, {1920, 1080, k169}, {1680, 720, 96}, {2560, 1080, 96}, {900, 900, k169},
                            {1111, 733, k169}, {3840, 2160, k169}, {640, 360, k169}, {1080, 2400, 0}, {2400, 1080, 0}, {2400, 1080, 96}};
    for (const Shape& w : shapes) {
        const HudMove move{200, 0, 256, 80, w.extra};
        const auto views = [&](bool shown) { return compute_single_views(w.w, w.h, SingleScene::Field, w.extra, 1, shown); };
        const SingleViews own = views(true);
        const float ph = own.picture.h, gap = ph * 0.015f;
        const auto box = [&](const std::vector<ObjRect>& objs) {
            CornerItem item;
            item.frame(objs);
            return item.rect(own.views.bottom, w.extra, &move, 1);
        };
        const Rect r_away = box(away), r_out = box(out);
        // No item: its own place, untouched.
        UnderItem u;
        SingleViews s = own;
        u.place(s, {}, {}, true);
        CHECK(s.mini.x == own.mini.x && s.mini.y == own.mini.y && !s.mini_under_item);
        float y_away = 0;
        for (const Rect* r : {&r_away, &r_out}) {
            float last = s.mini.y;
            for (int i = 0; i < 40; i++) {  // (it slides down, never back up on the way)
                s = own, u.place(s, *r, {}, true);
                CHECK(s.mini.y >= last - 0.01f);
                last = s.mini.y;
            }
            CHECK(close_to(s.mini.x, own.mini.x) && close_to(s.mini.h, own.mini.h) && !overlap(s.mini, *r));
            CHECK(close_to(s.mini.y, r->y + r->h + gap));  // (just enough)
            CHECK(s.mini.y + s.mini.h < s.picture.y + ph * 160 / 192);  // (above the buttons at the bottom)
            (r == &r_away ? y_away : last) = s.mini.y;
            const float h = ph * 0.062f, wm = ph * 0.13f, wh = ph * 0.2f;
            const MiniHintRects m = place_mini_hints(s, true, wm, wh, h, *r);
            for (const Rect& hint : {m.map, m.hide}) {
                CHECK(!overlap(hint, *r) && !overlap(hint, s.mini) && hint.y >= own.mini.y - 0.01f && hint.x > s.picture.x);
                // (not on Link, in the middle)
                CHECK(hint.x > s.picture.x + s.picture.w / 2 + ph * 0.1f || hint.y + h < s.picture.y + ph * 0.33f);
            }
            CHECK(!overlap(m.map, m.hide));
            // Hidden: the hints where they were before.
            SingleViews off = views(false), plain = off;
            UnderItem().place(off, *r, {}, true);
            const MiniHintRects a = place_mini_hints(off, false, wm, wh, h, *r), b = place_mini_hints(plain, false, wm, wh, h, *r);
            CHECK(a.map.x == b.map.x && a.map.y == b.map.y && a.hide.x == b.hide.x && a.hide.y == b.hide.y);
        }
        CHECK(s.mini.y > y_away);
        // Put away again: back up; a picture drawn twice does not move it; and there at once when it was not shown.
        const float low = s.mini.y;
        s = own, u.place(s, r_away, {}, false);
        CHECK(close_to(s.mini.y, low));
        for (int i = 0; i < 40; i++) s = own, u.place(s, r_away, {}, true);
        CHECK(close_to(s.mini.y, y_away));
        s = views(false), u.place(s, {}, {}, true);
        s = own, u.place(s, r_out, {}, true);
        CHECK(close_to(s.mini.y, r_out.y + r_out.h + gap));
    }
    // A phone's A B X Y (DsPad's places; `cross`: the D-pad there, for the left hand): beside the item, off all of them.
    for (const float W1 : {2400.0f, 2280.0f, 1920.0f})
        for (const bool cross : {false, true}) {
            const float H1 = 1080;
            std::vector<Rect> pads;
            const auto pad = [&](float x, float y, float r) { pads.push_back({W1 - (x + r) * H1, (y - r) * H1, 2 * r * H1, 2 * r * H1}); };
            if (cross) pad(0.24f, 0.62f, 0.17f);
            else pad(0.10f, 0.62f, 0.065f), pad(0.24f, 0.76f, 0.065f), pad(0.24f, 0.48f, 0.065f), pad(0.38f, 0.62f, 0.065f);
            pad(0.24f, 0.92f, 0.045f);
            const int extra = std::min(96, int((W1 / H1 * 192 - 256) / 2));
            for (const auto* objs : {&away, &out}) {
                SingleViews s = compute_single_views(W1, H1, SingleScene::Field, extra, 1);
                CornerItem item;
                item.frame(*objs);
                const HudMove move{200, 0, 256, 80, extra};
                const Rect r = item.rect(s.views.bottom, extra, &move, 1);
                UnderItem().place(s, r, pads, true);
                CHECK(!overlap(s.mini, r) && !s.mini_under_item && s.mini.x + s.mini.w / 2 > W1 / 2);
                for (const Rect& b : pads) CHECK(!overlap(s.mini, b));
            }
        }
}

// The minimap dragged anywhere and then hidden, on the ship and the train: its hints stay in the corner of its own place,
// never on the lever, Route or Menu (their places on the touch screen, moved out to the picture's edges).
static void test_hidden_hints_on_vehicles() {
    struct Shape { float w, h; int extra; };
    const Shape shapes[] = {{960, 720, 0}, {1280, 800, 26}, {1280, 720, k169}, {1680, 720, 96}, {1280, 720, 96},
                            {900, 900, k169}, {2280, 1080, 96}, {2400, 1080, 0}};
    for (const Shape& w : shapes)
        for (const bool train : {false, true})
            for (const int side : {-1, 1})
                for (const float my : {0.1f, 0.3f, 0.5f, 0.7f, 0.9f})
                    for (const float scale : {0.5f, 1.0f, 2.0f}) {
                        SingleViews s = compute_single_views(w.w, w.h, SingleScene::Field, w.extra, 1, true, !train, train);
                        const float h = s.picture.h * 0.062f, wm = h * 2.2f, wh = h * 4.0f, k = s.picture.h / 192.0f;
                        const MiniHintRects own = place_mini_hints(s, false, wm, wh, h);
                        MapPlace place;
                        place.custom = true, place.side = side, place.mx = 0.3f, place.my = my, place.scale = scale;
                        place_single_minimap(s, place, w.w, w.h);
                        const MiniHintRects m = place_mini_hints(s, false, wm, wh, h);
                        CHECK(m.map.x == own.map.x && m.map.y == own.map.y && m.hide.x == own.hide.x && m.hide.y == own.hide.y);
                        const float right = s.picture.x + s.picture.w, bottom = s.picture.y + s.picture.h;
                        const Rect lever{right - 45 * k, s.picture.y + 64 * k, 45 * k, 76 * k};
                        const Rect corner_r{right - 60 * k, bottom - 30 * k, 60 * k, 30 * k};
                        const Rect corner_l{s.picture.x, bottom - 30 * k, 60 * k, 30 * k};
                        for (const Rect& r : {m.map, m.hide})
                            CHECK(r.w > 0 && !overlap(r, lever) && !overlap(r, corner_r) && !overlap(r, corner_l));
                        // (shown, they go beside it as before)
                        CHECK(close_to(place_mini_hints(s, true, wm, wh, h).map.y, s.mini.y));
                    }
}

static void test_hint_tap() {
    const float W = 1920, H = 1080;
    // The minimap itself is a Map hit, only while it is on and shown (its place is kept when it is not).
    const SingleViews s = compute_single_views(W, H, SingleScene::Field, k169, 1, true);
    HintHits hits;
    add_single_map_hit(s, true, hits);
    CHECK(hits.count == 1 && hits.at(s.mini.x + s.mini.w / 2, s.mini.y + s.mini.h / 2) == HintAction::Map);
    HintHits off;
    add_single_map_hit(s, false, off);
    const SingleViews unseen = compute_single_views(W, H, SingleScene::Field, k169, 1, false);
    CHECK(unseen.mini.w > 0 && !unseen.mini_shown);
    add_single_map_hit(unseen, true, off);
    add_single_map_hit(s, true, off, true);  // (out of the way for the aim: the tap is the item's)
    CHECK(off.count == 0);
    // A pill added after it wins where they overlap; the rest of the minimap is still the map's.
    hits.add({s.mini.x, s.mini.y, 80, 40}, HintAction::Hide);
    CHECK(hits.at(s.mini.x + 1, s.mini.y + 1) == HintAction::Hide);
    CHECK(hits.at(s.mini.x + s.mini.w - 1, s.mini.y + s.mini.h - 1) == HintAction::Map);
    // One finger's tap: Map only, a drag is no tap, another finger is not this one's.
    HintHits h;
    h.add({100, 100, 200, 150}, HintAction::Map);
    h.add({400, 100, 100, 40}, HintAction::Hide);
    HintTap t;
    CHECK(!t.down(1, 450, 120, h) && !t.holds(1));  // (Hide: left to the polled press)
    CHECK(!t.down(1, 10, 10, h));
    CHECK(t.down(7, 150, 150, h) && t.holds(7) && !t.holds(8));
    CHECK(!t.down(8, 150, 150, h));  // (a second finger: the zones' or the stylus's, not a second tap)
    t.move(8, 500, 500, 1000);       // (not this finger: no drag)
    t.move(7, 170, 150, 1000);       // (a fiftieth of the height exactly: still a tap)
    CHECK(!t.up(8, 170, 150, 1000) && t.holds(7));
    CHECK(t.up(7, 170, 150, 1000) && !t.holds(7));
    CHECK(t.down(7, 150, 150, h));
    t.move(7, 171, 150, 1000);  // (past it: a drag, even lifted back where it began)
    CHECK(t.holds(7) && !t.up(7, 150, 150, 1000) && !t.holds(7));
    CHECK(t.down(7, 150, 150, h));
    CHECK(!t.up(7, 220, 150, 1000));  // (lifted far away with no move in between)
    CHECK(t.down(7, 150, 150, h));
    t.cancel();
    CHECK(!t.holds(7) && !t.up(7, 150, 150, 1000));
}

static void test_boards() {
    SingleFrame f;
    f.playing = 1, f.wide_layer = 0, f.board = true;
    CHECK(single_scene(f) == SingleScene::Board);
    f.playing = 0;
    CHECK(single_scene(f) == SingleScene::Panels);  // (not in play: not a menu board)
    f.file_select = true;
    CHECK(single_scene(f) == SingleScene::FileSelect);
    const float W = 1920, H = 1080;
    // The board: 544 x 224 DS pixels at least; the panels in the middle of each half, the same height.
    SingleViews s = compute_single_views(W, H, SingleScene::Board, k169, 0);
    const float sc = std::min(W / 544.0f, H / 224.0f);
    CHECK(s.custom && close_to(s.board_scale, sc) && s.board_w >= 544 && s.board_h >= 224);
    CHECK(close_to(s.views.top.w, 256 * sc) && close_to(s.views.top.y, s.views.bottom.y) && s.views.top.x < s.views.bottom.x);
    CHECK(close_to(s.views.top.x + s.views.top.w / 2, s.board_w * 0.25f * sc, 1.0f) && inside(s.views.bottom, W, H));
    // The file select: the list at the right in a wide window, at 80% of the height; else at the bottom.
    s = compute_single_views(W, H, SingleScene::FileSelect, k169, 1);
    CHECK(s.custom && s.side && close_to(s.views.bottom.h, H * 0.80f) && close_to(s.views.bottom.x + s.views.bottom.w, W - H * 0.04f) && !s.views.top_shown);
    CHECK(s.views.top.x + s.views.top.w < s.views.bottom.x);
    s = compute_single_views(1200, 1000, SingleScene::FileSelect, 0, 1);
    CHECK(!s.side && close_to(s.views.bottom.h, 660) && s.views.top.y + s.views.top.h < s.views.bottom.y);
    // (a tall window: the whole list, no wider than the window)
    s = compute_single_views(540, 960, SingleScene::FileSelect, 0, 1);
    CHECK(!s.side && close_to(s.views.bottom.w, 540) && close_to(s.views.bottom.h, 405) && inside(s.views.bottom, 540, 960));
    CHECK(s.views.top.h > 0 && s.views.top.y + s.views.top.h < s.views.bottom.y);
    // A corner button drawn elsewhere: a press on it is on its place on the touch screen.
    MovedPieces m;
    m.add(220, 160, 256, 192, {1800, 960, 72, 64});
    int x = 0, y = 0;
    CHECK(m.to_ds(1800, 960, x, y) && x == 220 && y == 160);
    CHECK(m.to_ds(1871, 1023, x, y) && x == 255 && y == 191);
    CHECK(!m.to_ds(10, 10, x, y));
    CHECK(std::string_view(single_scene_name(SingleScene::Board)) == "menu board");
}

static void test_shop() {
    SingleFrame f;
    f.playing = 1, f.dual_3d = true, f.shop = true;
    CHECK(single_scene(f) == SingleScene::Shop);
    f.shop = false;
    CHECK(single_scene(f) == SingleScene::Stitched);
    const SingleViews s = compute_single_views(1920, 1080, SingleScene::Shop, k169, 2);
    CHECK(s.custom && !s.views.top_shown && !s.views.bottom_shown);  // (presses: the monitor's own)
    // 1280 x 720 units, fitted and centred.
    ShopGeo g = shop_geo(1920, 1080);
    CHECK(close_to(g.u, 1.5f) && close_to(g.ox, 0) && close_to(g.oy, 0));
    g = shop_geo(2560, 1080);
    CHECK(close_to(g.u, 1.5f) && close_to(g.ox, 320) && close_to(g.at(100, 10, 20, 30).x, 470));
    CHECK(close_to(shop_row_height(5), 92) && close_to(shop_row_height(8), 460.0f / 8) && close_to(shop_row_height(0), 80));
    CHECK(std::string_view(single_scene_name(SingleScene::Shop)) == "shop");
    // The rupee in its mark's place: kept to its shape, in the middle, the numbers where they were.
    Rect r = fit_picture({100, 50, 18, 28}, 10, 16);  // (taller than it is wide: the height decides)
    CHECK(close_to(r.h, 28) && close_to(r.w, 17.5f) && close_to(r.x, 100.25f) && close_to(r.y, 50));
    r = fit_picture({100, 50, 18, 28}, 32, 8);  // (wide: the width decides)
    CHECK(close_to(r.w, 18) && close_to(r.h, 4.5f) && close_to(r.x, 100) && close_to(r.y, 61.75f));
    r = fit_picture({100, 50, 18, 28}, 9, 14);  // (the box's own shape: the box)
    CHECK(close_to(r.x, 100) && close_to(r.y, 50) && close_to(r.w, 18) && close_to(r.h, 28));
    CHECK(fit_picture({100, 50, 18, 28}, 0, 16).w == 0 && fit_picture({100, 50, 18, 28}, 10, 0).h == 0);
    CHECK(fit_picture({100, 50, 0, 28}, 10, 16).w == 0 && fit_picture({100, 50, 18, -1}, 10, 16).h == 0);
}


// The scenes with no wide sides.
void test_plain_screens() {
    CHECK(ntr::plain_screens(ntr::SingleScene::Board) && ntr::plain_screens(ntr::SingleScene::FileSelect));
    CHECK(!ntr::plain_screens(ntr::SingleScene::Field) && !ntr::plain_screens(ntr::SingleScene::OneCamera));
}

static void test_dialogue_boxes() {
    // Top text on touch: a message canvas is one box grown to the bubble round it, known before any letters
    // are in it (the canvases are the input, not the glyphs: a bubble drawn empty, or standing empty between
    // pages, is still taken out); a map label and a choice are not messages and are left alone.
    std::vector<TextBox> g{{48, 120, 208, 168}, {48, 120, 208, 168}, {100, 10, 164, 26}, {160, 60, 240, 92}};
    const auto boxes = dialogue_boxes(g);
    CHECK(boxes.size() == 1);
    CHECK(boxes[0].x0 == 24 && boxes[0].y0 == 100 && boxes[0].x1 == 232 && boxes[0].y1 == 188);
    // Kept to the screen, and none with no message.
    const auto e = dialogue_boxes({{8, 4, 248, 60}});
    CHECK(e.size() == 1 && e[0].x0 == 0 && e[0].y0 == 0 && e[0].x1 == 256);
    CHECK(dialogue_boxes({}).empty());
    CHECK(dialogue_boxes({{100, 10, 164, 26}}).empty());
}

// What a talk covers: the bubble itself, not the larger guess round its canvas.
static void test_covered_boxes() {
    const std::vector<TextBox> talk = {{24, 144, 232, 184}};
    CHECK(covered_boxes(talk, nullptr) == dialogue_boxes(talk));
    CHECK(dialogue_boxes(talk).size() == 1 && dialogue_boxes(talk)[0].y0 == 124);
    const TextBox bubble{16, 136, 240, 192}, none{0, 0, 0, 0};
    const std::vector<DialogueBox> only = {{16, 136, 240, 192}};
    CHECK(covered_boxes(talk, &bubble) == only);
    CHECK(covered_boxes({}, &bubble) == only);  // (it fades in before its canvas is there)
    CHECK(covered_boxes(talk, &none) == dialogue_boxes(talk));
    CHECK(covered_boxes({{24, 4, 232, 44}, {24, 144, 232, 184}}, &bubble).size() == 2);  // (another box stays)
    CHECK(covered_boxes({}, nullptr).empty());
}

static void test_speech_bubble() {
    // The bubble's sprites as Phantom Hourglass shows them at sea ("Direct hit!"), four frames before its text canvas:
    // eight 64 x 32 see-through ones, overlapping; with the ship's view (one see-through sprite) and a map marker.
    const auto obj = [](float x, float y, float w, float h, int pal, int prio, int mode) {
        ObjRect o;
        o.x0 = x, o.y0 = y, o.x1 = x + w, o.y1 = y + h, o.palette = pal, o.priority = prio, o.mode = mode;
        return o;
    };
    std::vector<ObjRect> v{obj(96, 34, 64, 64, 4, 3, 1), obj(12, 130, 16, 16, 9, 0, 0)};
    float x0 = -1, y0 = -1, x1 = -1, y1 = -1;
    CHECK(!speech_bubble({}, x0, y0, x1, y1) && !speech_bubble(v, x0, y0, x1, y1) && x0 == -1);
    for (const float x : {176.0f, 16.0f, 69.0f, 123.0f})
        for (const float y : {160.0f, 136.0f}) v.push_back(obj(x, y, 64, 32, 14, 0, 1));
    CHECK(speech_bubble(v, x0, y0, x1, y1) && x0 == 16 && y0 == 136 && x1 == 240 && y1 == 192);
    // Not one: a hole in it, sprites that are not see-through, a small one, or one at the top of the screen.
    auto hole = v;
    hole.erase(hole.begin() + 2);
    CHECK(!speech_bubble(hole, x0, y0, x1, y1));
    auto solid = v, top = v;
    for (ObjRect& o : solid) o.mode = 0;
    for (ObjRect& o : top) o.y0 -= 120, o.y1 -= 120;
    CHECK(!speech_bubble(solid, x0, y0, x1, y1) && !speech_bubble(top, x0, y0, x1, y1));
    CHECK(!speech_bubble({obj(20, 130, 64, 32, 14, 0, 1), obj(70, 130, 32, 32, 14, 0, 1)}, x0, y0, x1, y1));
}

// The file select: the part of the top screen drawn beside the list, and where its words go (its whole 256 x 192).
void test_cut_screen() {
    const CutScreen c = cut_screen_place(100, 50, 2.0f, 20, 60, 200, 70);
    CHECK(c.shown.x == 100 && c.shown.y == 50 && c.shown.w == 400 && c.shown.h == 140);
    CHECK(c.screen.x == 60 && c.screen.y == -70 && c.screen.w == 512 && c.screen.h == 384);
    // (the part's first and last DS pixel are at the drawn part's corners)
    CHECK(c.screen.x + 20 * 2 == c.shown.x && c.screen.y + (60 + 70) * 2 == c.shown.y + c.shown.h);
}

// The temple hall's floor picker pressed: its left half the floor before, its right half the next, with a finger's room
// above and below; nothing while it is not drawn.
void test_choice_pill() {
    const ntr::Rect pill{100, 50, 200, 20};
    CHECK(ntr::choice_pill_at(pill, 110, 60) == -1 && ntr::choice_pill_at(pill, 290, 60) == 1);
    CHECK(ntr::choice_pill_at(pill, 110, 43) == -1 && ntr::choice_pill_at(pill, 290, 77) == 1);
    CHECK(!ntr::choice_pill_at(pill, 110, 41) && !ntr::choice_pill_at(pill, 290, 79));
    CHECK(!ntr::choice_pill_at(pill, 99, 60) && !ntr::choice_pill_at(pill, 301, 60));
    CHECK(!ntr::choice_pill_at({}, 0, 0));
}

// The phone's buttons over the game's file list.
void test_file_list() {
    const ntr::SingleViews v = ntr::compute_single_views(2400, 1080, ntr::SingleScene::FileSelect, 43, 1);
    const ntr::Rect& list = v.views.bottom;
    const float h = 1080;
    CHECK(ntr::button_over(list, 2400 - 0.24f * h, 0.76f * h, 0.065f * h));   // (B: on Start)
    CHECK(!ntr::button_over(list, 0.24f * h, 0.62f * h, 0.17f * h));          // (the D-pad, over the logo)
    CHECK(ntr::button_over(list, list.x - 10, list.y + 50, 11) && !ntr::button_over(list, list.x - 10, list.y + 50, 9));
    CHECK(!ntr::button_over({}, 0, 0, 100));
}

int main() {
    test_choice_pill();
    test_dragged_minimap();
    test_file_list();
    test_dialogue_boxes();
    test_plain_screens();
    test_covered_boxes();
    test_speech_bubble();
    test_title();
    test_shop();
    test_boards();
    test_cut_screen();
    test_own_views();
    test_mini_fade();
    test_text_over_map();
    test_cover_title();
    test_width();
    test_hints();
    test_hints_under_item();
    test_minimap_under_item();
    test_hidden_hints_on_vehicles();
    test_hint_tap();
    test_message_place();
    test_scenes();
    test_field();
    test_map();
    test_panels();
    test_stitched();
    test_story();
    test_layout_single_is_touch();
    if (failures) {
        std::fprintf(stderr, "test_single_screen: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("test_single_screen: ok\n");
    return 0;
}
