// The PC minimap's place and mouse (frontend/src/minimap.hpp): placement, keeping it on screen, the side it sits on,
// the settings text, the mouse's click / drag / corner resize, and the edit mode's steps.
#include <cmath>
#include <cstdio>
#include <tuple>

#include "minimap.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr;

static bool close_to(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }
static const float kW = 1920, kH = 1080, kAspect = 256.0f / 192.0f;

static bool on_screen(const Rect& r, float w = kW, float h = kH) {
    return r.x >= -0.01f && r.y >= -0.01f && r.x + r.w <= w + 0.01f && r.y + r.h <= h + 0.01f;
}

static void test_default() {
    const Rect d = minimap::default_rect(kW, kH, kAspect);
    CHECK(close_to(d.h, kH * 0.22f));
    CHECK(close_to(d.w, d.h * kAspect));
    CHECK(close_to(d.x, kH * 0.015f));
    CHECK(close_to(d.y + d.h, kH - kH * 0.015f));
    const MapPlace p;  // (not custom: the default place)
    const Rect r = minimap::rect(p, kW, kH, kAspect);
    CHECK(close_to(r.x, d.x) && close_to(r.y, d.y) && close_to(r.w, d.w) && close_to(r.h, d.h));
    // Widescreen's hidden screen is wider: the rectangle follows its shape.
    const float wide = (256.0f + 2 * 43) / 192.0f;
    CHECK(close_to(minimap::rect(p, kW, kH, wide).w, d.h * wide));
}

// Phantom Hourglass's Menu button in the picture's corner: the default place is just above it, a dragged one stays.
static void test_lift() {
    const auto meet = [](const Rect& a, const Rect& b) {
        return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
    };
    for (const auto& [w, h, extra] : {std::tuple{1920.f, 1080.f, 43}, {2560.f, 1080.f, 96}, {1920.f, 1200.f, 26},
                                      {1280.f, 720.f, 43}, {1024.f, 768.f, 0}, {1024.f, 768.f, 43}, {1280.f, 720.f, 96}}) {
        const Rect p = compute_views(w, h, Layout::Bottom, false, extra, 1).bottom;
        const float ds = p.h / 192;
        const Rect button{p.x, p.y + p.h - 28 * ds, 56 * ds, 28 * ds};
        MapPlace place;
        CHECK(meet(minimap::rect(place, w, h, kAspect), button));
        place.lift = minimap::lift_over(button, w, h, kAspect);
        const Rect r = minimap::rect(place, w, h, kAspect);
        CHECK(!meet(r, button) && on_screen(r, w, h));
        CHECK(close_to(r.y + r.h, button.y - h * 0.015f, 0.5f));
        // A drag starts from where it is shown.
        const Rect s = minimap::rect(minimap::settled(place, w, h, kAspect), w, h, kAspect);
        CHECK(close_to(s.x, r.x, 0.5f) && close_to(s.y, r.y, 0.5f));
        CHECK(minimap::format(place).empty());
        // Dragged onto the button: the player's own choice.
        MapPlace own{-1, 0.2f, 0.85f, 1.0f, true};
        const Rect before = minimap::rect(own, w, h, kAspect);
        own.lift = place.lift;
        CHECK(close_to(minimap::rect(own, w, h, kAspect).y, before.y));
    }
    // 4:3 in a wide window: the corner is in the black bar, nothing to do.
    CHECK(minimap::lift_over({480, 922, 315, 158}, 2400, kH, kAspect) == 0);
    CHECK(minimap::lift_over({}, kW, kH, kAspect) == 0);
}

static void test_custom_place() {
    MapPlace p{1, 0.3f, 0.4f, 1.0f, true};  // right side, centre 0.3 heights in, 0.4 down
    Rect r = minimap::rect(p, kW, kH, kAspect);
    CHECK(close_to(r.x + r.w / 2, kW - 0.3f * kH, 0.5f));
    CHECK(close_to(r.y + r.h / 2, 0.4f * kH, 0.5f));
    // A wider window: still 0.3 heights from the right edge.
    r = minimap::rect(p, 2560, kH, kAspect);
    CHECK(close_to(r.x + r.w / 2, 2560 - 0.3f * kH, 0.5f));
    // Twice the size.
    p.scale = 2;
    CHECK(close_to(minimap::rect(p, kW, kH, kAspect).h, 2 * kH * 0.22f, 0.5f));
}

static void test_clamp() {
    // Off the right edge and below the bottom: the whole rectangle comes back on screen.
    MapPlace p{1, -0.5f, 1.4f, 1.0f, true};
    CHECK(on_screen(minimap::rect(p, kW, kH, kAspect)));
    // Size limits.
    p = MapPlace{-1, 0.5f, 0.5f, 9.0f, true};
    CHECK(close_to(minimap::clamp(p, kW, kH, kAspect).scale, minimap::kMaxScale));
    p.scale = 0.1f;
    CHECK(close_to(minimap::clamp(p, kW, kH, kAspect).scale, minimap::kMinScale));
    // A small, wide-short window: never larger than the window.
    p = MapPlace{-1, 0.5f, 0.5f, 2.5f, true};
    const Rect r = minimap::rect(p, 400, 150, kAspect);
    CHECK(r.h <= 150.01f && r.w <= 400.01f);
    CHECK(on_screen(r, 400, 150));
    // Shrinking the window keeps it on screen.
    p = MapPlace{1, 0.2f, 0.8f, 2.0f, true};
    CHECK(on_screen(minimap::rect(p, 800, 600, kAspect), 800, 600));
}

static void test_moved_side() {
    MapPlace p;  // the default, left
    p = minimap::moved(p, 50, -100, kW, kH, kAspect);
    CHECK(p.custom && p.side == -1);
    const Rect d = minimap::default_rect(kW, kH, kAspect);
    const Rect r = minimap::rect(p, kW, kH, kAspect);
    CHECK(close_to(r.x, d.x + 50, 0.5f) && close_to(r.y, d.y - 100, 0.5f));
    // Across the middle: the right edge is nearer now.
    p = minimap::moved(p, kW * 0.6f, 0, kW, kH, kAspect);
    CHECK(p.side == 1);
    const Rect r2 = minimap::rect(p, kW, kH, kAspect);
    CHECK(close_to(r2.x, r.x + kW * 0.6f, 0.5f));
    // Far past the edge: stops there.
    p = minimap::moved(p, 5000, 5000, kW, kH, kAspect);
    const Rect r3 = minimap::rect(p, kW, kH, kAspect);
    CHECK(close_to(r3.x + r3.w, kW, 0.5f) && close_to(r3.y + r3.h, kH, 0.5f));
}

static void test_scaled() {
    MapPlace p{-1, 0.5f, 0.5f, 1.0f, true};
    const Rect a = minimap::rect(p, kW, kH, kAspect);
    p = minimap::scaled(p, 1.5f, kW, kH, kAspect);
    const Rect b = minimap::rect(p, kW, kH, kAspect);
    CHECK(close_to(p.scale, 1.5f));
    CHECK(close_to(a.x + a.w / 2, b.x + b.w / 2, 0.5f) && close_to(a.y + a.h / 2, b.y + b.h / 2, 0.5f));  // about its centre
    p = minimap::scaled(p, 100.0f, kW, kH, kAspect);
    CHECK(close_to(p.scale, minimap::kMaxScale));
    // From the default place.
    MapPlace q;
    q = minimap::scaled(q, 0.75f, kW, kH, kAspect);
    CHECK(q.custom && close_to(q.scale, 0.75f));
}

static void test_parse_format() {
    MapPlace p{1, 0.25f, 0.6f, 1.75f, true};
    MapPlace q;
    CHECK(minimap::parse(minimap::format(p), q));
    CHECK(q.custom && q.side == 1 && close_to(q.mx, 0.25f, 1e-3f) && close_to(q.my, 0.6f, 1e-3f) && close_to(q.scale, 1.75f, 1e-3f));
    CHECK(minimap::parse("-1,0.1,0.9,1", q) && q.side == -1);
    // The phone's lay_land_map allowed 3.0: kept to this range.
    CHECK(minimap::parse("1,0.1,0.9,3", q) && close_to(q.scale, minimap::kMaxScale));
    MapPlace keep{1, 0.2f, 0.3f, 1.0f, true};
    CHECK(!minimap::parse("", keep));
    CHECK(!minimap::parse("0,0.1,0.1,1", keep));
    CHECK(!minimap::parse("1,0.1,0.1", keep));
    CHECK(!minimap::parse("1,0.1,0.1,1,5", keep));
    CHECK(!minimap::parse("1,0.1,0.1,-1", keep));
    CHECK(!minimap::parse("1,nan,0.1,1", keep));
    CHECK(keep.side == 1 && close_to(keep.mx, 0.2f));
    CHECK(minimap::format(MapPlace{}).empty());  // (the default: nothing saved)
}

static void test_mouse() {
    MapPlace place;
    const Rect r = minimap::rect(place, kW, kH, kAspect);
    MapMouse m;
    // Outside: not the minimap's.
    CHECK(!m.down(r.x + r.w + 10, r.y + 10, r, place, kW, kH, kAspect));
    CHECK(!m.active());
    // A click: swap.
    CHECK(m.down(r.x + r.w / 2, r.y + r.h / 2, r, place, kW, kH, kAspect));
    CHECK(m.mode() == MapMouse::Mode::Press);
    CHECK(m.move(r.x + r.w / 2 + 3, r.y + r.h / 2, place, kW, kH, kAspect) == MapAction::None);  // (under the threshold)
    CHECK(m.up() == MapAction::Swap);
    CHECK(!place.custom);
    // A drag: moved by as much as the pointer, then committed.
    const float x0 = r.x + r.w / 2, y0 = r.y + r.h / 2;
    CHECK(m.down(x0, y0, r, place, kW, kH, kAspect));
    CHECK(m.move(x0 + 200, y0 - 300, place, kW, kH, kAspect) == MapAction::Changed);
    CHECK(m.mode() == MapMouse::Mode::Drag);
    const Rect moved = minimap::rect(place, kW, kH, kAspect);
    CHECK(close_to(moved.x, r.x + 200, 0.5f) && close_to(moved.y, r.y - 300, 0.5f));
    CHECK(m.up() == MapAction::Commit);
    // A corner: resize about the centre.
    MapPlace p{-1, 0.5f, 0.5f, 1.0f, true};
    const Rect s = minimap::rect(p, kW, kH, kAspect);
    const float cx = s.x + s.w / 2, cy = s.y + s.h / 2;
    CHECK(m.down(s.x + s.w - 2, s.y + s.h - 2, s, p, kW, kH, kAspect));
    CHECK(m.mode() == MapMouse::Mode::Resize);
    const float dx = (s.x + s.w - 2) - cx, dy = (s.y + s.h - 2) - cy;
    CHECK(m.move(cx + dx * 1.5f, cy + dy * 1.5f, p, kW, kH, kAspect) == MapAction::Changed);
    CHECK(close_to(p.scale, 1.5f, 0.01f));
    const Rect s2 = minimap::rect(p, kW, kH, kAspect);
    CHECK(close_to(s2.x + s2.w / 2, cx, 0.5f) && close_to(s2.y + s2.h / 2, cy, 0.5f));
    CHECK(m.up() == MapAction::Commit);
    // Shown higher than its place (a text box under it): pressed where it is drawn, moved from its place.
    Rect shown = r;
    shown.y -= 100;
    MapPlace d;
    CHECK(m.down(shown.x + shown.w / 2, shown.y + shown.h / 2, shown, d, kW, kH, kAspect));
    CHECK(m.move(shown.x + shown.w / 2 + 40, shown.y + shown.h / 2, d, kW, kH, kAspect) == MapAction::Changed);
    CHECK(close_to(minimap::rect(d, kW, kH, kAspect).y, r.y, 0.5f));
    // Cancelled mid-drag: back where it was.
    m.cancel(d);
    CHECK(!d.custom && !m.active());
    CHECK(m.up() == MapAction::None);
}

// Fingers (a touch PC): a tap, a drag at once, a pinch and the drag that goes on after it.
static void test_fingers() {
    MapPlace place;
    const Rect r = minimap::rect(place, kW, kH, kAspect);
    const float x0 = r.x + r.w / 2, y0 = r.y + r.h / 2;
    MapFingers f;
    // Beside it: the stylus, not the minimap's.
    CHECK(!f.down(7, r.x + r.w + 10, y0, r, place, kW, kH, kAspect));
    CHECK(!f.active() && !f.holds(7));
    // A tap, not quite still: swap, nothing moved.
    CHECK(f.down(7, x0, y0, r, place, kW, kH, kAspect));
    CHECK(f.move(7, x0 + 8, y0, place, kW, kH, kAspect) == MapAction::None);
    CHECK(f.up(7, place, kW, kH, kAspect) == MapAction::Swap);
    CHECK(!place.custom && !f.active());
    // A drag: at once, by as much as the finger. Another finger's moves do nothing to it.
    CHECK(f.down(7, x0, y0, r, place, kW, kH, kAspect));
    CHECK(f.move(7, x0 + 500, y0 - 400, place, kW, kH, kAspect) == MapAction::Changed);
    CHECK(f.move(9, 5, 5, place, kW, kH, kAspect) == MapAction::None);
    Rect at = minimap::rect(place, kW, kH, kAspect);
    CHECK(close_to(at.x, r.x + 500, 0.5f) && close_to(at.y, r.y - 400, 0.5f));
    // A second finger anywhere: twice as far apart, twice the size, about the centre. A third is taken and ignored.
    CHECK(f.down(8, x0 + 600, y0 - 400, r, place, kW, kH, kAspect));
    CHECK(f.down(9, 5, 5, r, place, kW, kH, kAspect) && !f.holds(9));
    CHECK(f.move(8, x0 + 700, y0 - 400, place, kW, kH, kAspect) == MapAction::Changed);
    CHECK(close_to(place.scale, 2.0f, 0.01f));
    const Rect big = minimap::rect(place, kW, kH, kAspect);
    CHECK(close_to(big.x + big.w / 2, at.x + at.w / 2, 0.5f) && close_to(big.y + big.h / 2, at.y + at.h / 2, 0.5f));
    // The first finger up: the second goes on dragging, without a jump.
    CHECK(f.up(7, place, kW, kH, kAspect) == MapAction::None);
    CHECK(f.move(8, x0 + 730, y0 - 400, place, kW, kH, kAspect) == MapAction::Changed);
    CHECK(close_to(minimap::rect(place, kW, kH, kAspect).x, big.x + 30, 0.5f) && close_to(place.scale, 2.0f, 0.01f));
    CHECK(f.up(8, place, kW, kH, kAspect) == MapAction::Commit);
    // Cancelled mid-drag: back where it was.
    const MapPlace before = place;
    at = minimap::rect(place, kW, kH, kAspect);
    CHECK(f.down(7, at.x + 5, at.y + 5, at, place, kW, kH, kAspect));
    CHECK(f.move(7, at.x + 300, at.y + 5, place, kW, kH, kAspect) == MapAction::Changed);
    f.cancel(place);
    CHECK(place == before && !f.active());
    CHECK(f.up(7, place, kW, kH, kAspect) == MapAction::None);
}

static void test_nudged() {
    MapPlace p{-1, 0.5f, 0.5f, 1.0f, true};
    const Rect a = minimap::rect(p, kW, kH, kAspect);
    // Half a second, the stick fully right: 0.3 window heights.
    MapPlace q = minimap::nudged(p, 1, 0, 0, 0.5f, kW, kH, kAspect);
    CHECK(close_to(minimap::rect(q, kW, kH, kAspect).x, a.x + 0.3f * kH, 0.5f));
    // One second, growing: x1.8.
    q = minimap::nudged(p, 0, 0, 1, 1.0f, kW, kH, kAspect);
    CHECK(close_to(q.scale, 1.8f, 0.01f));
    q = minimap::nudged(p, 0, 0, -1, 1.0f, kW, kH, kAspect);
    CHECK(close_to(q.scale, 1.0f / 1.8f, 0.01f));
    // Nothing pushed: unchanged.
    CHECK(minimap::nudged(p, 0, 0, 0, 1.0f, kW, kH, kAspect) == p);
}

// The story view (layout.hpp, compute_story_views): the picture at 4:3 above the narration band, the band at a
// whole-number scale of the DS's rows, both on screen and not overlapping, in a wide, a tall and a tiny window.
static void test_story_views() {
    const float sizes[][2] = {{1920, 1080}, {1280, 720}, {2400, 1080}, {1080, 2400}, {200, 150}};
    for (const auto& s : sizes) {
        const Views v = compute_story_views(s[0], s[1]);
        CHECK(v.top_shown && v.bottom_shown);
        CHECK(on_screen(v.top, s[0], s[1]) && on_screen(v.bottom, s[0], s[1]));
        CHECK(close_to(v.bottom.w * 192.0f, v.bottom.h * 256.0f, 1.0f));  // the picture keeps the DS's shape
        CHECK(v.top.y >= v.bottom.y + v.bottom.h - 0.01f);                // the band under it
        CHECK(close_to(v.top.w * float(kStoryBandY1 - kStoryBandY0), v.top.h * 256.0f, 1.0f));
        if (s[0] >= 256) CHECK(close_to(v.top.w / 256.0f, std::round(v.top.w / 256.0f)));  // whole-number scale
    }
    // 1080p: the band 3x (80 rows: 240 pixels), the picture the rest.
    const Views v = compute_story_views(1920, 1080);
    CHECK(close_to(v.top.h, 240.0f) && close_to(v.top.w, 768.0f));
    CHECK(v.bottom.h > 700.0f);
    CHECK(!compute_story_views(0, 0).top_shown);
}

// The Single minimap (PlacedMap): the layout's own larger place until dragged, a tap leaving it there, a drag
// or pinch committing a custom place in the same format, kept on screen.
static void test_placed() {
    const float a = 244.0f / 170.0f;
    const Rect own{1300, 180, 367.2f * a, 367.2f};
    MapPlace p;
    CHECK(close_to(PlacedMap::rect(p, own, kW, kH, a).x, own.x));
    PlacedMap m;
    CHECK(!m.finger_down(1, 10, 10, own, p, kW, kH, a));  // not on it
    CHECK(m.finger_down(1, own.x + 50, own.y + 50, own, p, kW, kH, a));
    CHECK(m.finger_up(1, p, kW, kH, a) == MapAction::Swap);
    CHECK(!p.custom);  // a tap is the peek, not a move: the scene still places it
    CHECK(m.finger_down(1, own.x + 50, own.y + 50, own, p, kW, kH, a));
    CHECK(m.finger_move(1, 400, 700, p, kW, kH, a) == MapAction::Changed);
    CHECK(m.finger_up(1, p, kW, kH, a) == MapAction::Commit);
    const Rect r = PlacedMap::rect(p, own, kW, kH, a);
    CHECK(p.custom && on_screen(r) && close_to(r.h, own.h, 1.0f) && r.x < own.x);
    MapPlace q;  // the same settings text as the other minimap's
    CHECK(minimap::parse(minimap::format(p), q) && q.custom);
    // A pinch sizes it; a cancel puts a drag back.
    const Rect shown = PlacedMap::rect(p, own, kW, kH, a);
    CHECK(m.finger_down(1, shown.x + 40, shown.y + 40, shown, p, kW, kH, a));
    CHECK(m.finger_down(2, shown.x + 140, shown.y + 40, shown, p, kW, kH, a));
    m.finger_move(2, shown.x + 240, shown.y + 40, p, kW, kH, a);
    m.finger_up(2, p, kW, kH, a);
    CHECK(m.finger_up(1, p, kW, kH, a) == MapAction::Commit);
    CHECK(PlacedMap::rect(p, own, kW, kH, a).h > shown.h);
    // The mouse: a click swaps, a drag commits, the wheel sizes from where shown.
    MapPlace c;
    CHECK(m.mouse_down(own.x + 60, own.y + 60, own, c, kW, kH, a));
    CHECK(m.mouse_up(c) == MapAction::Swap && !c.custom);
    CHECK(PlacedMap::rect(PlacedMap::wheeled(own, c, 1.5f, kW, kH, a), own, kW, kH, a).h > own.h);
}

// Over a text box: up at once, down only once the box has had time to close, counted in the game's own frames.
void test_text_lift() {
    TextLift t;
    CHECK(t.frame(0, true) == 0);
    CHECK(t.frame(-50, true) == -50);
    for (int i = 0; i < 20; i++) CHECK(t.frame(0, false) == -50);  // (the same game frame drawn again)
    for (int i = 0; i < TextLift::kHold - 1; i++) CHECK(t.frame(0, true) == -50);
    CHECK(t.frame(0, true) == 0);
    CHECK(t.frame(0, true) == 0);
    CHECK(t.frame(-50, true) == -50 && t.frame(-30, true) == -30);  // (the next box, lower)
    CHECK(t.frame(0, true) == -30);
}

// The other screen black (an open letter): no minimap after a moment, back with the first light.
void test_blank_screen() {
    BlankScreen b;
    CHECK(!b.frame(1, true) && !b.frame(0.5f, true));
    for (int i = 0; i < BlankScreen::kFrames - 1; i++) CHECK(!b.frame(0, true));  // (a scene change's fade)
    CHECK(!b.frame(0, false));  // (the same game frame drawn again)
    CHECK(b.frame(0, true) && b.frame(0, false) && b.frame(0, true));
    CHECK(!b.frame(0.1f, false) && !b.frame(0, true));
}

int main() {
    test_text_lift();
    test_blank_screen();
    test_default();
    test_lift();
    test_story_views();
    test_custom_place();
    test_clamp();
    test_moved_side();
    test_scaled();
    test_parse_format();
    test_mouse();
    test_fingers();
    test_nudged();
    test_placed();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("minimap: all checks passed");
    return 0;
}
