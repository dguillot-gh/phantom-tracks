// ItemAim (frontend/src/item_aim.hpp): the item-aware aiming's profiles, and the mouse's place on the touch screen
// (layout.hpp, to_ds_aim) whatever the window's shape, layout and widescreen width.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "item_aim.hpp"
#include "layout.hpp"
#include "single_screen.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {

using ntr::AimCtx;
using ntr::AimOut;
using ntr::AimProfile;
using ntr::AimRaw;
using ntr::AimTuning;
using ntr::ItemAim;
using ntr::TouchPoint;

void test_names_and_speeds() {
    CHECK(std::string(ntr::aim_profile_name(AimProfile::None)) == "none");
    CHECK(std::string(ntr::aim_profile_name(AimProfile::Brush)) == "brush");
    for (int i = 1; i < 5; i++) CHECK(ntr::aim_speed_px(i) > ntr::aim_speed_px(i - 1));
    CHECK(ntr::aim_speed_px(-3) == ntr::aim_speed_px(0) && ntr::aim_speed_px(9) == ntr::aim_speed_px(4));
}

// No item (profile None): nothing at all - the Host keeps the Classic pointer.
void test_none_passes_through() {
    CHECK(!ItemAim::supports(AimProfile::None));
    ItemAim aim;
    AimCtx ctx;  // (None)
    AimRaw raw;
    raw.rt = 1.0f, raw.rx = 1.0f, raw.mouse_valid = true, raw.mouse_left = true, raw.mouse_x = 30, raw.mouse_y = 40;
    for (int i = 0; i < 10; i++) {
        const AimOut out = aim.step(ctx, raw, AimTuning{});
        CHECK(!out.touch.on);
        CHECK(!out.hud.shown);
        CHECK(!out.blow && !out.suppress_move);
    }
    CHECK(aim.profile() == AimProfile::None);
}

// The mouse over the touch screen -> DS pixels, and back (aim_hud.hpp draws with from_ds): exact for any window shape
// (4:3, 16:9, 21:9, a phone held upright), layout (the touch screen alone, both), stretched or not, any widescreen
// width; in a widescreen margin x goes beyond 0..255 so a direction from it is still right.
void test_mouse_mapping_every_aspect() {
    struct Win { float w, h; };
    const Win wins[] = {{1024, 768}, {1280, 720}, {1920, 1080}, {2560, 1080}, {3440, 1440}, {1280, 800},
                        {1080, 2400}, {2400, 1080}, {800, 600}, {500, 1000}};
    const int extras[] = {0, 21, 43, 64, 96};
    const ntr::Layout layouts[] = {ntr::Layout::Bottom, ntr::Layout::Both};
    for (const Win& win : wins)
        for (int extra : extras)
            for (ntr::Layout layout : layouts)
                for (int stretch = 0; stretch < 2; stretch++) {
                    const ntr::Views v = ntr::compute_views(win.w, win.h, layout, stretch != 0, extra, 1);
                    CHECK(v.bottom_shown && v.bottom.w > 0 && v.bottom.h > 0);
                    const float pts[][2] = {{128, 96}, {0, 0}, {255, 191}, {37.5f, 150.25f}, {-float(extra), 10},
                                            {255.0f + float(extra), 180}};
                    for (const auto& p : pts) {
                        float wx = 0, wy = 0, dx = 0, dy = 0;
                        ntr::from_ds(v.bottom, extra, p[0], p[1], wx, wy);
                        ntr::to_ds_aim(v.bottom, extra, wx, wy, dx, dy);
                        CHECK(std::fabs(dx - p[0]) < 0.01f && std::fabs(dy - p[1]) < 0.01f);
                        // (inside the DS's own 256: the same pixel the stylus mapping gives)
                        if (p[0] >= 0 && p[0] < 255 && p[1] < 191) {
                            int sx = 0, sy = 0;
                            ntr::to_ds(v.bottom, extra, wx + 0.01f, wy + 0.01f, sx, sy);
                            CHECK(std::abs(sx - int(std::floor(p[0] + 0.001f))) <= 1);
                            CHECK(std::abs(sy - int(std::floor(p[1] + 0.001f))) <= 1);
                        }
                    }
                    // the screen's middle is the DS's middle whatever the margins
                    float dx = 0, dy = 0;
                    ntr::to_ds_aim(v.bottom, extra, v.bottom.x + v.bottom.w / 2, v.bottom.y + v.bottom.h / 2, dx, dy);
                    CHECK(std::fabs(dx - 128.0f) < 0.01f && std::fabs(dy - 96.0f) < 0.01f);
                }
}

// Beside the picture (its black bars) the mouse aims at the nearest edge, while something is aimed; else not at all.
void test_mouse_in_the_bars() {
    struct Win { float w, h; };
    for (const Win& win : {Win{1920, 1080}, Win{1280, 800}, Win{640, 400}, Win{1080, 2400}})
        for (int extra : {0, 43})
            for (ntr::Layout layout : {ntr::Layout::Bottom, ntr::Layout::Both}) {
                const ntr::Rect r = ntr::compute_views(win.w, win.h, layout, false, extra, 1).bottom;
                const float mid_x = r.x + r.w / 2, mid_y = r.y + r.h / 2, off = 5000;
                const float pts[][4] = {{r.x - off, mid_y, -float(extra), 96}, {r.x + r.w + off, mid_y, 256.0f + float(extra), 96},
                                        {mid_x, r.y - off, 128, 0}, {mid_x, r.y + r.h + off, 128, 192},
                                        {r.x - off, r.y - off, -float(extra), 0}};
                for (const auto& p : pts) {
                    float x = p[0], y = p[1], dx = 0, dy = 0;
                    CHECK(!ntr::aim_at(r, nullptr, false, x, y) && x == p[0] && y == p[1]);
                    CHECK(ntr::aim_at(r, nullptr, true, x, y) && r.contains(x, y));
                    ntr::to_ds_aim(r, extra, x, y, dx, dy);
                    CHECK(std::fabs(dx - p[2]) < 0.5f && std::fabs(dy - p[3]) < 0.5f);
                }
                float x = mid_x, y = mid_y;
                CHECK(ntr::aim_at(r, nullptr, true, x, y) && x == mid_x && y == mid_y);
            }
    // One view over both screens: the nearer of the two.
    const ntr::Rect low{100, 200, 256, 192}, high{100, 8, 256, 192};
    float x = 20, y = 50;
    CHECK(ntr::aim_at(low, &high, true, x, y) && x == 100 && y == 50);
    x = 150, y = 60;
    CHECK(ntr::aim_at(low, &high, false, x, y) && x == 150 && y == 60);
    CHECK(!ntr::aim_at(ntr::Rect{}, nullptr, true, x, y));
}

// A test rig: one context, frames stepped with the input given.
struct Rig {
    ItemAim aim;
    AimCtx ctx;
    AimTuning tune;
    AimOut run(const AimRaw& r) { return aim.step(ctx, r, tune); }
    std::vector<AimOut> run(const AimRaw& r, int frames) {
        std::vector<AimOut> out;
        for (int i = 0; i < frames; i++) out.push_back(run(r));
        return out;
    }
};

AimCtx radial_ctx() {
    AimCtx c;
    c.profile = AimProfile::Radial;
    c.item_out = true;
    c.anchor_x = 128, c.anchor_y = 100, c.anchor_valid = true;
    c.origin_x = 128, c.origin_y = 96;
    c.facing_x = 0, c.facing_y = 1;  // (down the screen)
    c.radius_px = 40, c.range_px = 72;
    return c;
}

// The last frame touched in `f`, and whether the touch was unbroken until then.
int last_on(const std::vector<AimOut>& f) {
    int last = -1;
    for (int i = 0; i < int(f.size()); i++)
        if (f[i].touch.on) last = i;
    return last;
}

// A view joined above the touch screen (AimCtx::sight_y): the pen near Link as ever, the mark and its line on to the
// mouse, or as far as the sight with a stick.
void test_radial_sight() {
    Rig r;
    r.ctx = radial_ctx();
    r.ctx.facing_y = -1;
    CHECK(!r.run(AimRaw{}).hud.far_on);
    r.ctx.sight_y = -104;
    AimOut o = r.run(AimRaw{});
    CHECK(o.hud.far_on && o.hud.far_x == 128 && std::fabs(o.hud.far_y + 104) < 0.01f);
    AimRaw raw;
    raw.mouse_valid = raw.mouse_left = true, raw.mouse_x = 188, raw.mouse_y = -4;
    o = r.run(raw, 12).back();
    CHECK(o.hud.far_x == 188 && o.hud.far_y == -4);
    CHECK(o.touch.on && std::abs(std::hypot(o.touch.x - 128.0f, o.touch.y - 96.0f) - 40) < 1.5f);
    raw.mouse_valid = raw.mouse_left = false, raw.ry = 1.0f;  // (away from the view above: a short line)
    o = r.run(raw);
    CHECK(o.hud.far_on && o.hud.far_y == 96 + 80);
}

void test_radial_facing_and_release() {
    CHECK(ItemAim::supports(AimProfile::Radial));
    Rig r;
    r.ctx = radial_ctx();
    AimRaw raw;
    CHECK(!r.run(raw).touch.on);  // (RT not pulled: nothing, the reticle only)
    raw.rt = 1.0f;
    const AimOut o = r.run(raw);
    CHECK(o.touch == (TouchPoint{true, 128, 136}));  // the origin + the facing * the radius
    CHECK(o.suppress_move && o.hud.shown && o.hud.down);
    raw.rt = 0.0f;
    const auto f = r.run(raw, 6);
    CHECK(last_on(f) <= 1);  // (let go: up within the press's 2 frames)
    CHECK(!f.back().touch.on && !f.back().suppress_move);
}

void test_radial_stick_turns_and_is_kept() {
    Rig r;
    r.ctx = radial_ctx();
    AimRaw raw;
    raw.rt = 1.0f, raw.rx = 1.0f;
    CHECK(r.run(raw).touch == (TouchPoint{true, 200, 96}));  // (aimed right before the press, a full push: the reach)
    raw.rx = 0.0f, raw.ry = -1.0f;                           // turned up: the pen goes round, capped
    auto f = r.run(raw, 30);
    for (size_t i = 1; i < f.size(); i++) {
        CHECK(f[i].touch.on);
        CHECK(std::hypot(float(f[i].touch.x - f[i - 1].touch.x), float(f[i].touch.y - f[i - 1].touch.y)) <= 7.5f);
    }
    CHECK(f.back().touch == (TouchPoint{true, 128, 24}));
    raw.ry = 0.0f;  // the stick springs back, RT still held: the aim stays
    f = r.run(raw, 5);
    CHECK(f.back().touch == (TouchPoint{true, 128, 24}));
    raw.rt = 0.0f;  // (held there long enough for the game to see it: up at once - the shot where it was aimed)
    f = r.run(raw, 6);
    CHECK(last_on(f) == -1);
    // the next hold, the stick idle: the facing again
    raw.rt = 1.0f;
    r.run(raw, 2);
    CHECK(r.run(raw).touch == (TouchPoint{true, 128, 136}));
}

// Whether the mouse aims where no mark shows (the Mouse cursor setting keeps the cursor then): a Path before its pen
// is down, and only with the mouse.
void test_mouse_unmarked() {
    AimCtx c;
    c.anchor_x = 128, c.anchor_y = 96, c.anchor_valid = true, c.facing_y = 1, c.range_px = 128;
    AimRaw raw;
    raw.mouse_valid = true, raw.mouse_x = 60, raw.mouse_y = 50;
    for (const AimProfile p : {AimProfile::Radial, AimProfile::Reticle, AimProfile::Brush}) {
        ItemAim other;
        c.profile = p;
        for (int i = 0; i < 4; i++) other.step(c, raw, AimTuning{});
        CHECK(!other.mouse_unmarked());
    }
    c.profile = AimProfile::Path;
    ItemAim aim;
    AimRaw stick;
    stick.rx = 1.0f;
    for (int i = 0; i < 4; i++) aim.step(c, stick, AimTuning{});
    CHECK(!aim.mouse_unmarked());
    for (int i = 0; i < 4; i++) raw.mouse_x += 2, aim.step(c, raw, AimTuning{});
    CHECK(aim.mouse_unmarked());
    raw.mouse_left = true;
    for (int i = 0; i < 4; i++) aim.step(c, raw, AimTuning{});
    CHECK(aim.pen_down() && !aim.mouse_unmarked());
}

void test_radial_mouse_and_a() {
    Rig r;
    r.ctx = radial_ctx();
    AimRaw raw;
    raw.mouse_valid = true, raw.mouse_x = 128 + 30, raw.mouse_y = 96 - 40;  // (3, -4): 5 apart
    CHECK(!r.run(raw).touch.on);
    raw.mouse_left = true;
    CHECK(r.run(raw).touch == (TouchPoint{true, 152, 64}));  // the radius the mouse's way
    raw.mouse_left = false;
    r.run(raw, 6);
    // A as the use button; with the right stick idle, the left one aims (a full push: out to the reach)
    Rig a;
    a.ctx = radial_ctx();
    AimRaw ra;
    ra.a_held = true, ra.lx = -1.0f;
    CHECK(a.run(ra).touch == (TouchPoint{true, 56, 96}));
}

// The pen's distance follows the stick's push - at rest the radius, half pushed halfway out, all the way the
// reach - where a touch player's stylus already goes. (The stick's pen was pinned to the radius ring before,
// however hard it was pushed.)
void test_radial_distance_follows_push() {
    Rig r;
    r.ctx = radial_ctx();  // radius 40, range 72, origin (128,96), facing down
    AimRaw raw;
    raw.rt = 1.0f, raw.rx = 0.6f;  // (half the dead zone's span past it: magnitude 0.5)
    auto f = r.run(raw, 30);
    CHECK(f.back().touch == (TouchPoint{true, 184, 96}));  // 128 + 40 + (72 - 40) * 0.5
    raw.rx = 1.0f;                                        // all the way: the reach
    f = r.run(raw, 30);
    CHECK(f.back().touch == (TouchPoint{true, 200, 96}));
    raw.rx = 0.0f;  // centred again: the push is kept with the turned way (a springing-back stick pulls nothing in)
    f = r.run(raw, 30);
    CHECK(f.back().touch == (TouchPoint{true, 200, 96}));
}

// Bombs with the whole screen as their reach: a full push throws to the edge that way, never bent off it, half a push
// half way there, and the mouse wherever it is.
void test_radial_throws_to_the_edge() {
    const auto thrown = [](float rx, float ry, bool mouse, float mx, float my) {
        Rig r;
        r.ctx = radial_ctx();
        r.ctx.throws = true, r.ctx.radius_px = 24, r.ctx.range_px = AimCtx::kWholeScreen;
        AimRaw raw;
        raw.rx = rx, raw.ry = ry, raw.mouse_valid = mouse, raw.mouse_x = mx, raw.mouse_y = my;
        r.run(raw);
        if (mouse) raw.mouse_x = mx + 1, raw.mouse_left = true;
        else raw.rt = 1.0f;
        auto o = r.run(raw);
        CHECK(o.touch.on && !o.hud.ring);
        return o.touch;
    };
    CHECK(thrown(0, -1.0f, false, 0, 0) == (TouchPoint{true, 128, 0}));   // (from Link, 128,100)
    CHECK(thrown(1.0f, 0, false, 0, 0) == (TouchPoint{true, 255, 100}));
    CHECK(thrown(0, -0.6f, false, 0, 0) == (TouchPoint{true, 128, 38}));  // (24, then half of the 76 left)
    const TouchPoint d = thrown(0.70710678f, 0.70710678f, false, 0, 0);
    CHECK(d.y == 191 && std::abs(d.x - (128 + 91)) <= 1);                 // (still 45 degrees: the lower edge)
    CHECK(thrown(0, 0, true, 40, 20) == (TouchPoint{true, 41, 20}));
}

void test_radial_whirlwind_blows() {
    Rig r;
    r.ctx = radial_ctx();
    r.ctx.needs_mic = true;
    r.tune.blow_frames = 30;
    AimRaw raw;
    raw.rt = 1.0f;
    r.run(raw, 5);
    raw.rt = 0.0f;
    const auto f = r.run(raw, 40);
    int blows = 0, i = 0;
    while (i < int(f.size()) && f[i].blow) {
        CHECK(f[i].touch.on);  // the pen down while it blows
        blows++, i++;
    }
    CHECK(blows == 30);
    CHECK(!f[i + 1].touch.on);
    for (const AimOut& o : f) CHECK(!o.blow || o.touch.on);
}

// Link turns to the pen over some frames: the gust waits until he faces the aim (turn_frames at most), and the direction
// keys keep the pen down while they aim.
void test_radial_whirlwind_turns_first() {
    for (const int turned : {10, 1000}) {
        Rig r;
        r.ctx = radial_ctx();
        r.ctx.needs_mic = true;
        r.ctx.facing_x = 0, r.ctx.facing_y = -1;
        AimRaw raw;
        raw.kx = 1;
        CHECK(r.run(raw, 60).back().touch.on);
        raw.kx = 0;
        CHECK(!r.run(raw, 10).back().touch.on);
        raw.rt = 1.0f;
        r.run(raw, 5);
        raw.rt = 0.0f;
        int first = -1, blows = 0;
        for (int i = 0; i < 120; i++) {
            if (i == turned) r.ctx.facing_x = 1, r.ctx.facing_y = 0;
            const AimOut o = r.run(raw, 1).back();
            CHECK(!o.blow || o.touch.on);
            if (o.blow && first < 0) first = i;
            blows += o.blow;
        }
        CHECK(first == std::min(turned, r.tune.turn_frames) && blows == r.tune.blow_frames);
    }
}

// The player's own blow, still going on as the button is let go: where the game turned the camera, the gust's comes some time
// after it and not joined to it, also if Link faces the aim at once; the longest wait is as ever. Elsewhere as without it.
void test_radial_whirlwind_after_own_blow() {
    for (const int way : {0, 1, 2, 3})
        for (const int own : {0, 5, 100}) {
            const bool faces = way & 1, turned = way & 2;
            Rig r;
            r.ctx = radial_ctx();
            r.ctx.needs_mic = true, r.ctx.camera_turned = turned;
            r.ctx.facing_x = faces ? 1.0f : 0.0f, r.ctx.facing_y = faces ? 0.0f : -1.0f;
            AimRaw raw;
            raw.rx = 1, raw.rt = 1.0f;
            r.ctx.blowing = own > 0;
            r.run(raw, 30);
            raw.rt = 0.0f;
            int first = -1, blows = 0;
            for (int i = 0; i < 120; i++) {
                if (i == 3) r.ctx.facing_x = 1, r.ctx.facing_y = 0;
                r.ctx.blowing = i < own;
                const AimOut o = r.run(raw, 1).back();
                if (o.blow && first < 0) first = i;
                blows += o.blow;
            }
            const int want = !turned || own == 0 ? (faces ? 0 : 3) : std::min(own - 1 + r.tune.blow_gap, r.tune.turn_frames);
            CHECK(first == want && blows == r.tune.blow_frames);
        }
}

// The blow's pen used to stay down for thirty frames past the release, parked on the aim point: the guest's
// own aim camera is pen-driven, so the view sat on that point all the while, and the tornado could not be
// steered after the blow. The default blow is now the port's short tap (stroke.hpp's kTap: long enough for
// the guest, reading at 30 Hz, not to miss it), and the pen follows the stick through it.
void test_radial_whirlwind_lifts_after_the_blow() {
    Rig r;
    r.ctx = radial_ctx();
    r.ctx.needs_mic = true;
    CHECK(r.tune.blow_frames == 4);  // (the default is the short tap now, not thirty)
    AimRaw raw;
    raw.rt = 1.0f;
    r.run(raw, 5);
    raw.rt = 0.0f;
    const auto f = r.run(raw, 12);
    int blows = 0, i = 0;
    while (i < int(f.size()) && f[i].blow) {
        CHECK(f[i].touch.on);  // the pen down while it blows
        blows++, i++;
    }
    CHECK(blows == r.tune.blow_frames);
    CHECK(!f[i + 1].touch.on);  // (and up again at once: no thirty-frame park past the release)
}

void test_radial_whirlwind_steers_during_the_blow() {
    Rig r;
    r.ctx = radial_ctx();
    r.ctx.needs_mic = true;
    r.ctx.facing_x = 1, r.ctx.facing_y = 0;
    AimRaw raw;
    raw.rt = 1.0f, raw.rx = 1.0f;
    CHECK(r.run(raw, 3).back().touch == (TouchPoint{true, 200, 96}));
    raw.rt = 0.0f, raw.rx = 0.0f;  // let go, the stick centred for the blow's first frame
    const AimOut first = r.run(raw);
    CHECK(first.blow && first.touch == (TouchPoint{true, 200, 96}));
    raw.ry = 1.0f;  // steer down through the rest of the blow: the pen sets off after the stick
    const auto f = r.run(raw, 8);
    int blows = 0, px = 200, py = 96;
    for (const AimOut& o : f) {
        if (!o.blow) break;
        CHECK(o.touch.on);
        CHECK(o.touch.x < px || o.touch.y > py);  // (travelling toward the steered point, not parked at the old one)
        px = o.touch.x, py = o.touch.y;
        blows++;
    }
    CHECK(1 + blows == r.tune.blow_frames);
}

void test_radial_bombs_throw_and_drop() {
    Rig r;
    r.ctx = radial_ctx();
    r.ctx.throws = true;
    r.ctx.anchor_x = 100, r.ctx.anchor_y = 100;
    AimRaw raw;
    raw.rt = 1.0f, raw.rx = 1.0f;  // all the way: the reach
    auto f = r.run(raw, 12);
    for (int i = 0; i < ntr::StrokeEmitter::kTap; i++) CHECK(f[i].touch == (TouchPoint{true, 172, 100}));
    for (int i = ntr::StrokeEmitter::kTap; i < 12; i++) CHECK(!f[i].touch.on);  // (one tap a pull)
    CHECK(f[0].hud.ring && f[0].hud.ring_r == 72.0f);
    raw.rt = 0.0f, raw.rx = 0.0f, raw.lt = 1.0f;  // LT: a drop at his feet
    f = r.run(raw, 8);
    int on = 0;
    for (const AimOut& o : f)
        if (o.touch.on) {
            CHECK(o.touch == (TouchPoint{true, 100, 104}));
            on++;
        }
    CHECK(on == ntr::StrokeEmitter::kTap);
}

void test_radial_b_cancels() {
    Rig r;
    r.ctx = radial_ctx();
    AimRaw raw;
    raw.rt = 1.0f;
    r.run(raw, 4);
    raw.b_pressed = true;
    r.run(raw);
    raw.b_pressed = false;
    const auto f = r.run(raw, 8);  // RT still held: nothing until it is let go
    CHECK(last_on(f) <= 1);
    CHECK(!f.back().touch.on);
    raw.rt = 0.0f;
    r.run(raw, 3);
    raw.rt = 1.0f;
    CHECK(r.run(raw).touch.on);
}

// Phantom Hourglass's bow: Link stands while it is out, whoever aims (the game shoots on a walk).
void test_radial_stands() {
    Rig r;
    r.ctx = radial_ctx();
    CHECK(!r.run(AimRaw{}).suppress_move);
    r.ctx.stand = true;
    CHECK(r.run(AimRaw{}).suppress_move);
}

AimCtx path_ctx() {
    AimCtx c;
    c.profile = AimProfile::Path;
    c.item_out = true;
    c.anchor_x = 100, c.anchor_y = 120, c.anchor_valid = true;
    return c;
}

// Every touch of a stroke: on, unbroken, no step past the cap (and rounding).
void check_unbroken(const std::vector<AimOut>& f, int from, int to, float cap) {
    for (int i = from; i <= to; i++) {
        CHECK(f[i].touch.on);
        if (i > from)
            CHECK(std::hypot(float(f[i].touch.x - f[i - 1].touch.x), float(f[i].touch.y - f[i - 1].touch.y)) <=
                  cap + 1.5f);
    }
}

void test_path_draws_from_link() {
    CHECK(ItemAim::supports(AimProfile::Path));
    Rig r;
    r.ctx = path_ctx();
    r.tune.trace_speed = 4.0f;
    AimRaw raw;
    CHECK(r.run(raw).hud.x == 100.0f);  // (the reticle on Link: where the pen goes down)
    raw.rt = 1.0f, raw.rx = 1.0f;
    auto f = r.run(raw, 12);
    const TouchPoint end = f[11].touch;
    CHECK(f[0].touch == (TouchPoint{true, 100, 120}));  // down on Link...
    CHECK(f[1].touch == (TouchPoint{true, 100, 120}));  // ...held there
    CHECK(f[11].touch.on && f[11].touch.y == 120 && f[11].touch.x > 120);
    for (int i = 3; i < 12; i++) CHECK(f[i].touch.x - f[i - 1].touch.x <= 6);
    CHECK(f[11].hud.trail >= 4);
    // LT held: half as fast
    Rig s;
    s.ctx = path_ctx();
    s.tune.trace_speed = 4.0f;
    AimRaw slow = raw;
    slow.lt = 1.0f;
    const auto g = s.run(slow, 12);
    CHECK(g[11].touch.x - 100 < f[11].touch.x - 100);
    // let go: it ends where it was drawn, held, then lifts
    raw.rt = 0.0f, raw.rx = 0.0f;
    f = r.run(raw, 20);
    const int l = last_on(f);
    CHECK(l >= 0 && f[l].touch == end);  // (the end shown its second frame, then up)
    check_unbroken(f, 0, l, 6.0f);
    CHECK(!f.back().touch.on && !f.back().suppress_move);
}

// A flicker of the use input mid-draw (a trigger chattering at its hysteresis edge): a drop of a
// frame or two must not lift the pen or restart the stroke at the anchor - that cycle, repeated,
// capped the boomerang's draw at a stub around Link. A let-go that lasts ends it, as before.
void test_path_use_flicker_survives() {
    Rig r;
    r.ctx = path_ctx();
    r.tune.trace_speed = 4.0f;
    AimRaw raw;
    raw.rt = 1.0f, raw.rx = 1.0f;
    const auto f = r.run(raw, 10);
    CHECK(f.back().touch.on && f.back().touch.x > 110);  // (drawn well away from Link)
    const TouchPoint at_dip = f.back().touch;
    raw.rt = 0.0f;  // one frame dropped
    const AimOut dip = r.run(raw);
    CHECK(dip.touch == at_dip);  // (the pen down, where it was: no lift, no move)
    raw.rt = 1.0f;
    const auto g = r.run(raw, 10);
    for (const AimOut& o : g) CHECK(o.touch.on);
    CHECK(g.back().touch.x > at_dip.x + 20);  // (it drew on from where it was, not back at the anchor)
    raw.rt = 0.0f;                            // a drop just inside the window: still the same stroke
    const auto d2 = r.run(raw, ItemAim::kDipFrames - 1);
    for (const AimOut& o : d2) CHECK(o.touch.on);
    raw.rt = 1.0f;
    const AimOut back = r.run(raw);
    CHECK(back.touch.on);
    const TouchPoint end = back.touch;
    raw.rt = 0.0f, raw.rx = 0.0f;  // a genuine let-go: ends where it was drawn, held, then up
    const auto h = r.run(raw, 24);
    const int l = last_on(h);
    CHECK(l >= 0 && h[l].touch == end);
    CHECK(!h.back().touch.on && !h.back().suppress_move);
    // and a fresh press starts a fresh stroke at the anchor, as ever (neutral: seeded, the pen
    // up; the deflection puts it down on Link)
    raw.rt = 1.0f;
    CHECK(!r.run(raw).touch.on && r.aim.seeded());
    raw.rx = 1.0f;
    CHECK(r.run(raw).touch == (TouchPoint{true, 100, 120}));
}

// A neutral press must draw nothing. The seed is sampled under the camera of the press; the
// draw view then eases, and once a path grows the guest camera pans to frame it, carrying
// Link's image (the anchor) with it. A pen latched at the press denotes another world point
// once the camera settles and the guest's path runs off to it; a pen riding the anchor trails
// Link's image by the emitter's lag, on the side the path is growing, and the guest extends
// the path toward it - either way the neutral press drew the full diagonal to the corner
// (both flown, Dec 20). So while the stroke is only its seed the pen stays UP: no touch, no
// path, no pan. The first deflection puts the pen down on Link, and from there the stroke is
// the player's. Letting go, or B, while still seeded throws nothing - nothing was drawn.
void test_path_seed_pen_up_until_drawn() {
    Rig r;
    r.ctx = path_ctx();  // (the anchor at 100,120)
    r.tune.trace_speed = 4.0f;
    AimRaw raw;
    raw.rt = 1.0f;  // (a press, the stick neutral)
    const AimOut press = r.run(raw);
    CHECK(!press.touch.on && r.aim.seeded());       // seeded: no touch delivered
    CHECK(press.hud.x == 100.0f && press.hud.y == 120.0f);  // (the seed point shows on Link)
    CHECK(press.suppress_move);                     // (Link stands, as he does while it draws)
    // The camera eases: Link's image glides a pixel a frame for a dozen frames. No touch the
    // whole way, and want_ keeps to the anchor, ready for the deflection.
    for (int i = 1; i <= 12; i++) {
        r.ctx.anchor_x = 100.0f + float(i), r.ctx.anchor_y = 120.0f + float(i);
        const AimOut o = r.run(raw);
        CHECK(!o.touch.on && r.aim.seeded());
        CHECK(r.aim.want_x() == r.ctx.anchor_x && r.aim.want_y() == r.ctx.anchor_y);
    }
    // a flicker mid-seed costs nothing (within the dip debounce's span): still seeded, still up
    raw.rt = 0.0f;
    CHECK(!r.run(raw).touch.on);
    raw.rt = 1.0f;
    r.ctx.anchor_x = 114.0f, r.ctx.anchor_y = 134.0f;
    for (const AimOut& o : r.run(raw, 30)) CHECK(!o.touch.on);  // (a long neutral hold: no path)
    CHECK(r.aim.seeded() && r.aim.want_x() == 114.0f && r.aim.want_y() == 134.0f);
    // the first deflection puts the pen down on Link, then draws from there
    raw.rx = 1.0f;
    CHECK(r.run(raw).touch == (TouchPoint{true, 114, 134}));
    CHECK(!r.aim.seeded());
    const auto f = r.run(raw, 10);
    CHECK(f.back().touch.on && f.back().touch.x > 134 && f.back().touch.y == 134);
    const TouchPoint drawn = f.back().touch;
    // the anchor wandering now (the pan framing the path) must not drag the stroke
    r.ctx.anchor_x = 200.0f, r.ctx.anchor_y = 60.0f;
    const auto g = r.run(raw, 5);
    CHECK(g.back().touch.y == 134 && g.back().touch.x > drawn.x);
    // and a return to neutral mid-stroke does not snap back to the anchor
    raw.rx = 0.0f;
    const TouchPoint rest = g.back().touch;
    for (const AimOut& o : r.run(raw, 5)) CHECK(o.touch == rest);
    // let go: it ends where it was drawn, as ever
    raw.rt = 0.0f;
    const auto h = r.run(raw, 24);
    const int l = last_on(h);
    CHECK(l >= 0 && h[l].touch == rest);
    CHECK(!h.back().touch.on && !h.back().suppress_move);

    // Release from neutral: no touch ever, no throw, and the next press is a fresh seed.
    Rig n;
    n.ctx = path_ctx();
    AimRaw nr;
    nr.rt = 1.0f;
    for (const AimOut& o : n.run(nr, 30)) CHECK(!o.touch.on);
    nr.rt = 0.0f;
    const auto rel = n.run(nr, 10);
    for (const AimOut& o : rel) CHECK(!o.touch.on);
    CHECK(!rel.back().suppress_move);  // (Link free again once the dip debounce has run out)
    CHECK(!n.aim.seeded());
    nr.rt = 1.0f, nr.rx = 1.0f;  // (a direction already held: down on Link at the press)
    CHECK(n.run(nr).touch == (TouchPoint{true, 100, 120}));

    // B while seeded: no walk-back touch at the start point, and RT held draws nothing after.
    Rig b;
    b.ctx = path_ctx();
    AimRaw br;
    br.rt = 1.0f;
    b.run(br, 5);
    br.b_pressed = true;
    CHECK(!b.run(br).touch.on);
    br.b_pressed = false;
    for (const AimOut& o : b.run(br, 10)) CHECK(!o.touch.on);
    CHECK(!b.aim.seeded());
    br.rt = 0.0f;
    b.run(br, 5);
    br.rt = 1.0f, br.ry = -1.0f;
    CHECK(b.run(br).touch == (TouchPoint{true, 100, 120}));  // (the next stroke, as ever)

    // The mouse hovering (still) keeps the pen up; moving it draws, down at the mouse.
    Rig m;
    m.ctx = path_ctx();
    AimRaw mr;
    mr.mouse_valid = true, mr.mouse_x = 150, mr.mouse_y = 80;
    m.run(mr, 3);  // (the hover settles)
    mr.rt = 1.0f;
    for (const AimOut& o : m.run(mr, 10)) CHECK(!o.touch.on);
    CHECK(m.aim.seeded());
    mr.mouse_x = 160;
    CHECK(m.run(mr).touch == (TouchPoint{true, 160, 80}));
    CHECK(!m.aim.seeded());
}

void test_path_mouse_whip_unbroken() {
    Rig r;
    r.ctx = path_ctx();
    AimRaw raw;
    raw.mouse_valid = true, raw.mouse_x = 100, raw.mouse_y = 120;
    r.run(raw);
    raw.mouse_left = true;
    std::vector<AimOut> f;
    // the mouse whipped across the screen and back at full speed
    const float xs[] = {250, 5, 250, 5, 128};
    for (float x : xs) {
        raw.mouse_x = x, raw.mouse_y = x * 0.5f;
        for (const AimOut& o : r.run(raw, 3)) f.push_back(o);
    }
    raw.mouse_left = false;
    for (const AimOut& o : r.run(raw, 120)) f.push_back(o);
    const int l = last_on(f);
    check_unbroken(f, 0, l, ntr::StrokeEmitter::kDefaultStep);
    CHECK(f[l].touch == (TouchPoint{true, 128, 64}));  // the release waited for the last point
}

void test_path_b_walks_back() {
    Rig r;
    r.ctx = path_ctx();
    AimRaw raw;
    raw.rt = 1.0f, raw.ry = -1.0f;
    r.run(raw, 15);
    raw.ry = 0.0f, raw.b_pressed = true;
    std::vector<AimOut> f = r.run(raw, 1);
    raw.b_pressed = false;  // (RT still held: no new stroke)
    for (const AimOut& o : r.run(raw, 30)) f.push_back(o);
    const int l = last_on(f);
    check_unbroken(f, 0, l, 6.0f);
    CHECK(f[l].touch == (TouchPoint{true, 100, 120}));  // back on Link, then up
    CHECK(!f.back().touch.on);
}

void test_path_snaps_to_target() {
    Rig r;
    r.ctx = path_ctx();
    r.ctx.target_count = 1, r.ctx.target_x[0] = 140, r.ctx.target_y[0] = 118;
    r.tune.trace_speed = 4.0f;
    AimRaw raw;
    raw.rt = 1.0f, raw.rx = 1.0f;
    const auto f = r.run(raw, 30);
    // drawn right along y 120: lined up through the target's middle, slower there - and on past it
    int near = 0, lowest = 999;
    for (const AimOut& o : f) {
        if (std::hypot(float(o.touch.x - 140), float(o.touch.y - 118)) <= 3.0f) near++;
        lowest = std::min(lowest, o.touch.y);
    }
    CHECK(near >= 2);
    CHECK(lowest <= 119);
    CHECK(f.back().touch.x > 150);  // (never held on it)
    Rig n;  // (no target: straight through)
    n.ctx = path_ctx();
    n.tune.trace_speed = 4.0f;
    const auto g = n.run(raw, 30);
    CHECK(g.back().touch.x > f.back().touch.x);
}

AimCtx reticle_ctx() {
    AimCtx c;
    c.profile = AimProfile::Reticle;
    c.item_out = true;
    c.anchor_x = 120, c.anchor_y = 100, c.anchor_valid = true;
    c.facing_x = 1, c.facing_y = 0;  // (right)
    c.range_px = 64;
    return c;
}

void test_reticle_follows_link_and_roams_free() {
    CHECK(ItemAim::supports(AimProfile::Reticle));
    Rig r;
    r.ctx = reticle_ctx();
    r.tune.reticle_speed = 4.0f;
    AimRaw raw;
    AimOut o = r.run(raw);
    CHECK(o.hud.x == 144.0f && o.hud.y == 100.0f);  // in front of Link
    CHECK(o.hud.ring && o.hud.ring_r == 64.0f && !o.touch.on);
    r.ctx.anchor_x = 100, r.ctx.anchor_y = 80;  // Link walks: the reticle with him
    o = r.run(raw);
    CHECK(o.hud.x == 124.0f && o.hud.y == 80.0f);
    raw.rx = 1.0f;  // pushed right for long: past the reach (164), to the screen's edge - the ring only a guide now
    for (int i = 0; i < 40; i++) o = r.run(raw);
    CHECK(o.hud.x == 255.0f && o.hud.y == 80.0f);
    CHECK(o.hud.ring && o.hud.ring_r == 64.0f);  // (still drawn, at the reach, while the reticle is beyond it)
    CHECK(!o.touch.on && !o.suppress_move);      // (Link may walk while it aims)
    raw.rx = -1.0f;  // and it comes back off the edge at once, no unwinding of a runaway offset
    for (int i = 0; i < 3; i++) o = r.run(raw);
    CHECK(o.hud.x == 243.0f && o.hud.y == 80.0f);
}

// The stick's reticle goes anywhere the mouse's goes (the reach fenced the stick only): the same point both
// ways, and a tap lands there.
void test_reticle_stick_reaches_mouse_points() {
    Rig m;
    m.ctx = reticle_ctx();
    AimRaw mr;
    mr.mouse_valid = true, mr.mouse_x = 224, mr.mouse_y = 100;
    CHECK(m.run(mr).hud.x == 224.0f);
    Rig r;
    r.ctx = reticle_ctx();
    r.tune.reticle_speed = 4.0f;
    AimRaw raw;
    raw.rx = 1.0f;  // (from 24 in front of Link, 20 frames at 4 a frame: 104 from him, past the 64 reach)
    AimOut o;
    for (int i = 0; i < 20; i++) o = r.run(raw);
    CHECK(o.hud.x == 224.0f && o.hud.y == 100.0f);
    raw.rx = 0.0f, raw.rt = 1.0f;
    std::vector<AimOut> f = r.run(raw, 1);  // pulled and let go: a tap there
    raw.rt = 0.0f;
    for (const AimOut& oo : r.run(raw, 8)) f.push_back(oo);
    int on = 0;
    for (const AimOut& oo : f)
        if (oo.touch.on) {
            CHECK(oo.touch == (TouchPoint{true, 224, 100}));
            on++;
        }
    CHECK(on == ntr::StrokeEmitter::kTap);
}

void test_reticle_quick_tap() {
    Rig r;
    r.ctx = reticle_ctx();
    AimRaw raw;
    raw.rt = 1.0f;
    std::vector<AimOut> f = r.run(raw, 1);  // pulled and let go at once
    raw.rt = 0.0f;
    for (const AimOut& o : r.run(raw, 8)) f.push_back(o);
    int on = 0;
    for (const AimOut& o : f)
        if (o.touch.on) {
            CHECK(o.touch == (TouchPoint{true, 144, 100}));
            on++;
        }
    CHECK(on == ntr::StrokeEmitter::kTap);
    CHECK(last_on(f) == on - 1);  // (one tap, unbroken)
}

void test_reticle_tightrope_drag() {
    Rig r;
    r.ctx = reticle_ctx();
    r.tune.reticle_speed = 4.0f;
    AimRaw raw;
    raw.rt = 1.0f;
    std::vector<AimOut> f = r.run(raw, 3);  // down on the first peg (144,100)
    raw.ry = 1.0f;                          // drawn down to the next
    for (const AimOut& o : r.run(raw, 10)) f.push_back(o);
    raw.ry = 0.0f, raw.rt = 0.0f;
    for (const AimOut& o : r.run(raw, 20)) f.push_back(o);
    CHECK(f[0].touch == (TouchPoint{true, 144, 100}));
    const int l = last_on(f);
    check_unbroken(f, 0, l, 6.0f);
    CHECK(f[l].touch.x == 144 && f[l].touch.y >= 130);  // let go where it was drawn to
    bool marked = false;
    for (const AimOut& o : f)
        if (o.hud.mark) marked = o.hud.mark_x == 144.0f && o.hud.mark_y == 100.0f;
    CHECK(marked);  // the first peg shown while drawing
    const AimOut after = r.run(raw);
    CHECK(after.hud.x == 144.0f && after.hud.y == float(f[l].touch.y));  // (the reticle stays at the end)
}

void test_reticle_hammer_holds_still() {
    Rig r;
    r.ctx = reticle_ctx();
    r.ctx.hold_charges = true;
    AimRaw raw;
    raw.rt = 1.0f;
    r.run(raw, 2);
    raw.rx = -1.0f;  // (the stick does not drag a charge)
    for (const AimOut& o : r.run(raw, 20)) CHECK(o.touch == (TouchPoint{true, 144, 100}));
}

void test_reticle_lt_and_b() {
    Rig r;
    r.ctx = reticle_ctx();
    AimRaw raw;
    raw.lt = 1.0f;  // no targets: a tap just in front of Link
    auto f = r.run(raw, 8);
    int on = 0;
    for (const AimOut& o : f)
        if (o.touch.on) {
            CHECK(o.touch == (TouchPoint{true, 136, 100}));
            on++;
        }
    CHECK(on == ntr::StrokeEmitter::kTap);
    raw.lt = 0.0f;
    r.run(raw, 3);
    r.ctx.target_count = 2;  // targets: the reticle to the nearest
    r.ctx.target_x[0] = 30, r.ctx.target_y[0] = 30, r.ctx.target_x[1] = 160, r.ctx.target_y[1] = 110;
    raw.lt = 1.0f;
    f = r.run(raw, 2);
    CHECK(!f[0].touch.on && f[1].hud.x == 160.0f && f[1].hud.y == 110.0f);
    // B while dragging: back to where it went down, then up
    Rig b;
    b.ctx = reticle_ctx();
    AimRaw rb;
    rb.rt = 1.0f;
    b.run(rb, 3);
    rb.ry = -1.0f;
    b.run(rb, 8);
    rb.ry = 0.0f, rb.b_pressed = true;
    std::vector<AimOut> g = b.run(rb, 1);
    rb.b_pressed = false;
    for (const AimOut& o : b.run(rb, 20)) g.push_back(o);
    const int l = last_on(g);
    CHECK(l >= 0 && g[l].touch == (TouchPoint{true, 144, 100}));
}

void test_reticle_mouse_click() {
    Rig r;
    r.ctx = reticle_ctx();
    AimRaw raw;
    raw.mouse_valid = true, raw.mouse_x = 200, raw.mouse_y = 40;  // (anywhere on the screen: beyond the reach too)
    CHECK(r.run(raw).hud.x == 200.0f);
    raw.mouse_left = true;
    std::vector<AimOut> f = r.run(raw, 1);
    raw.mouse_left = false;
    for (const AimOut& o : r.run(raw, 8)) f.push_back(o);
    int on = 0;
    for (const AimOut& o : f)
        if (o.touch.on) {
            CHECK(o.touch == (TouchPoint{true, 200, 40}));
            on++;
        }
    CHECK(on == ntr::StrokeEmitter::kTap);
}

AimCtx brush_ctx() {
    AimCtx c = reticle_ctx();
    c.profile = AimProfile::Brush;
    return c;
}

void test_brush_stick_roams_free() {
    Rig r;
    r.ctx = brush_ctx();  // (the Sand Wand: the same 64 reach as the Whip's)
    r.tune.reticle_speed = 4.0f;
    AimRaw raw;
    raw.rx = 1.0f;
    AimOut o;
    for (int i = 0; i < 20; i++) o = r.run(raw);
    CHECK(o.hud.x == 224.0f && o.hud.y == 100.0f);  // (past the reach, as the mouse paints)
    CHECK(o.hud.ring && o.hud.ring_r == 64.0f);
}

void test_brush_paints_and_lifts() {
    CHECK(ItemAim::supports(AimProfile::Brush));
    Rig r;
    r.ctx = brush_ctx();
    r.tune.reticle_speed = 4.0f;
    AimRaw raw;
    raw.rt = 1.0f;
    std::vector<AimOut> f = r.run(raw, 2);
    CHECK(f[0].touch == (TouchPoint{true, 144, 100}) && f[0].suppress_move);  // (Link stands while it paints)
    raw.rx = -1.0f;  // painted left, under Link and past him
    for (const AimOut& o : r.run(raw, 15)) f.push_back(o);
    CHECK(f.back().hud.trail >= 5);
    raw.rx = 0.0f, raw.rt = 0.0f;
    for (const AimOut& o : r.run(raw, 10)) f.push_back(o);
    const int l = last_on(f);
    check_unbroken(f, 0, l, 6.0f);
    CHECK(f[l].touch.x <= 144 - 50 && f[l].touch.y == 100);
    CHECK(!f.back().touch.on && f.back().hud.trail == 0);
    // with move_while_down the stick still walks him
    Rig w;
    w.ctx = brush_ctx();
    w.ctx.move_while_down = true;
    AimRaw rw;
    rw.rt = 1.0f;
    CHECK(w.run(rw).touch.on && !w.run(rw).suppress_move);
}

void test_brush_self_lift_and_b() {
    Rig r;
    r.ctx = brush_ctx();
    AimRaw raw;
    raw.lt = 1.0f;  // Self-Lift: just under his feet
    auto f = r.run(raw, 8);
    int on = 0;
    for (const AimOut& o : f)
        if (o.touch.on) {
            CHECK(o.touch == (TouchPoint{true, 120, 106}));
            on++;
        }
    CHECK(on == ntr::StrokeEmitter::kTap);
    raw.lt = 0.0f;
    r.run(raw, 3);
    raw.rt = 1.0f, raw.ry = 1.0f;
    r.run(raw, 10);
    raw.b_pressed = true;  // B: up where it is (RT still held: no new stroke)
    f = r.run(raw, 1);
    raw.b_pressed = false;
    for (const AimOut& o : r.run(raw, 10)) f.push_back(o);
    CHECK(last_on(f) <= ntr::StrokeEmitter::kEndHold);
    CHECK(!f.back().touch.on);
}

// The Item hold setting's Toggle (ItemHold): a press latches L or R for the game, the next press lets it go, and so
// does Link not moving for a while; Hold changes nothing.
void test_item_hold_toggle() {
    constexpr uint32_t kL = 1u << 9, kR = 1u << 8, kA = 1u << 0, kItem = kL | kR;
    ntr::ItemHold h;
    uint32_t held = kL, pressed = kL;
    h.step(false, true, kItem, held, pressed);  // Hold: as the buttons are
    CHECK(held == kL && pressed == kL && !h.latched());
    h.step(true, true, kItem, held = kR, pressed = kR);  // Toggle: R pressed...
    CHECK(held == kR && pressed == kR && h.latched());   // (the game sees its press once)
    h.step(true, true, kItem, held = kA, pressed = kA);  // ...and let go: still held for the game
    CHECK(held == (kA | kR) && pressed == kA);
    for (int i = 0; i < 5; i++) h.step(true, true, kItem, held = 0, pressed = 0);
    CHECK(held == kR);
    h.step(true, true, kItem, held = kR, pressed = kR);  // pressed again: let go (no second press for the game)
    CHECK(!h.latched() && held == kR && pressed == 0);
    h.step(true, true, kItem, held = 0, pressed = 0);
    CHECK(held == 0);
    // Link not free a moment (the item's own action): kept; long (a screen, a talk): let go
    h.step(true, true, kItem, held = kL, pressed = kL);
    for (int i = 0; i < ntr::ItemHold::kLetGo; i++) h.step(true, false, kItem, held = 0, pressed = 0);
    CHECK(h.latched() && held == kL);
    h.step(true, false, kItem, held = 0, pressed = 0);
    CHECK(!h.latched() && held == 0);
    // (a press while he cannot move latches nothing)
    h.step(true, false, kItem, held = kL, pressed = kL);
    CHECK(!h.latched());
    // thrown (a boomerang at its targets): kept until the game has thrown it, then let go; a press meanwhile keeps it ready
    h.step(true, true, kItem, held = kL, pressed = kL);
    h.let_go();
    for (int i = 1; i < ntr::ItemHold::kThrown; i++) h.step(true, true, kItem, held = 0, pressed = 0);
    CHECK(h.latched() && held == kL);
    h.step(true, true, kItem, held = 0, pressed = 0);
    CHECK(!h.latched() && held == 0);
    h.step(true, true, kItem, held = kL, pressed = kL);
    h.let_go();
    h.step(true, true, kItem, held = kL, pressed = kL);
    for (int i = 0; i < 40; i++) h.step(true, true, kItem, held = 0, pressed = 0);
    CHECK(h.latched() && held == kL);
    // the setting back to Hold: let go at once
    h.step(true, true, kItem, held = kL, pressed = kL);
    h.step(false, true, kItem, held = 0, pressed = 0);
    CHECK(!h.latched() && held == 0);
}

// A path through targets that walk (AimCtx::route): it goes on to the next and ends, however they move.
void test_route_walking() {
    for (const float speed : {0.0f, 0.7f, 1.5f, 2.5f, 4.0f}) {
        Rig r;
        r.ctx = path_ctx();
        r.run(AimRaw{}, 8);
        r.ctx.route = 3;
        bool down = false, up = false;
        for (int f = 0; f < 60 && !up; f++) {
            for (int i = 0; i < 3; i++) r.ctx.route_x[i] = 60.0f + 50.0f * float(i) + speed * float(f % 40), r.ctx.route_y[i] = 40.0f;
            const AimOut o = r.run(AimRaw{});
            if (down && !o.touch.on) up = true;
            down = down || o.touch.on;
        }
        CHECK(down && up);
    }
}

// The keyboard's direction keys aim every kind of item, the pen up or down, and do not walk Link while they do.
void test_keys_aim() {
    for (const auto& ctx : {radial_ctx(), path_ctx(), reticle_ctx(), brush_ctx()}) {
        Rig r;
        r.ctx = ctx;
        AimOut o = r.run(AimRaw{});
        CHECK(!r.aim.by_keys() && !o.suppress_move);
        AimRaw raw;
        raw.kx = 1.0f;
        o = r.run(raw);
        CHECK(r.aim.by_keys() && o.suppress_move && !o.touch.on);
        raw.a_held = true;
        o = r.run(raw, 30).back();
        CHECK(o.touch.on && o.touch.x > int(ctx.anchor_x) + 10);
        raw.kx = 0;  // (a key let go for a moment: still aiming, Link still stands)
        o = r.run(raw);
        CHECK(r.aim.by_keys() && o.suppress_move);
        raw.a_held = false, raw.lx = 1.0f;  // (the left stick walks Link again)
        o = r.run(raw, 40).back();
        CHECK(!r.aim.by_keys() && !o.suppress_move);
        raw.lx = 0, raw.ky = 1.0f;
        r.run(raw);
        raw.ky = 0, raw.mouse_valid = true, raw.mouse_x = 60, raw.mouse_y = 60;
        o = r.run(raw);  // (the mouse takes it, and the keys walk again)
        CHECK(!r.aim.by_keys() && !o.suppress_move);
        r.aim.reset();
        CHECK(!r.aim.by_keys());
    }
    // Radial: the keys turn the aim a little a frame, so an angle between the eight directions can be had.
    Rig r;
    r.ctx = radial_ctx();
    r.ctx.facing_x = 0, r.ctx.facing_y = -1;
    AimRaw raw;
    raw.kx = 1.0f;
    AimOut o = r.run(raw, 5).back();
    const float a5 = std::atan2(o.hud.x - r.ctx.origin_x, r.ctx.origin_y - o.hud.y);
    CHECK(std::fabs(a5 - 5 * r.tune.key_turn) < 0.02f);
    raw.kx = 0;
    o = r.run(raw, 10).back();  // (kept where it was left)
    CHECK(std::fabs(std::atan2(o.hud.x - r.ctx.origin_x, r.ctx.origin_y - o.hud.y) - a5) < 0.02f);
    raw.kx = 1.0f;
    o = r.run(raw, 40).back();  // (and no further than the key's own way)
    CHECK(std::fabs(o.hud.y - r.ctx.origin_y) < 0.5f && o.hud.x > r.ctx.origin_x);
    raw.kx = -1.0f;
    o = r.run(raw, 60).back();  // (straight behind: it gets there)
    CHECK(std::fabs(o.hud.y - r.ctx.origin_y) < 0.5f && o.hud.x < r.ctx.origin_x);
}

// Who aims: the keys, unless the mouse is in use.
void test_keys_or_mouse() {
    ntr::KeyAim k;
    k.step(false, 1, 0, false, 10);
    CHECK(k.x() == 0);  // (no item out: they walk)
    k.step(true, 1, 0, false, 20);
    CHECK(k.x() == 1);  // (the mouse never touched)
    k.step(true, 0, 0, false, 30), k.step(true, 0, -1, false, 40);
    CHECK(k.x() == 0 && k.y() == -1);
    k.step(true, 0, -1, true, 50);
    CHECK(k.y() == 0);  // (the mouse moved: it aims, they walk)
    k.step(true, 0, -1, false, 60);
    CHECK(k.y() == 0);
    k.step(false, 0, 0, false, 70), k.step(true, 1, 0, false, 1000);
    CHECK(k.x() == 0);  // (a new hold, the mouse used a moment ago: still its)
    k.step(true, 1, 0, false, 50 + ntr::KeyAim::kMouseRestMs);
    CHECK(k.x() == 1);  // (at rest long enough)

    // The item button on a mouse's middle or side button (SDL's masks 2, 8, 16), held all the while: the keys still aim.
    for (const uint32_t b : {2u, 8u, 16u}) {
        ntr::KeyAim m;
        for (uint64_t t = 0; t < 100; t += 16) m.step(true, t >= 48 ? -1 : 0, 0, ntr::KeyAim::mouse_aims(b, 0.0f), t);
        CHECK(m.x() == -1);
    }
    CHECK(ntr::KeyAim::mouse_aims(1, 0) && ntr::KeyAim::mouse_aims(4, 0) && ntr::KeyAim::mouse_aims(8 | 1, 0));
    CHECK(ntr::KeyAim::mouse_aims(0, 2.0f) && ntr::KeyAim::mouse_aims(16, 2.0f) && !ntr::KeyAim::mouse_aims(0, 0));
}

// Locked on to something: every item starts aimed there, and is the player's as soon as they aim.
void test_locked_on() {
    const AimTuning tune;
    AimCtx c;
    c.item_out = true, c.anchor_valid = true, c.anchor_x = 128, c.anchor_y = 96, c.facing_x = 0, c.facing_y = 1;
    c.lock = true, c.lock_x = 188, c.lock_y = 96;
    AimRaw raw;
    // Path: a quick press draws from Link to it, then lets go.
    c.profile = AimProfile::Path, c.range_px = 128;
    {
        ItemAim aim;
        for (int i = 0; i < 5; i++) CHECK(!aim.step(c, raw, tune).touch.on);
        int first = -1, last = -1, y0 = 0, y1 = 0;
        bool ended = false;
        for (int i = 0; i < 200; i++) {
            raw.rt = i < 6 ? 1.0f : 0.0f;
            const AimOut o = aim.step(c, raw, tune);
            if (o.touch.on) {
                CHECK(!ended);
                if (first < 0) first = o.touch.x, y0 = o.touch.y;
                last = o.touch.x, y1 = o.touch.y;
            } else if (first >= 0) ended = true;
        }
        CHECK(std::abs(first - 128) <= 1 && std::abs(y0 - 96) <= 1);
        CHECK(std::abs(last - 188) <= 2 && std::abs(y1 - 96) <= 2 && ended);
    }
    // ... the stick draws its own way
    {
        ItemAim aim;
        int last_x = 0, last_y = 0;
        aim.step(c, raw = AimRaw{}, tune);
        for (int i = 0; i < 40; i++) {
            raw.rt = 1.0f, raw.ry = 1.0f;
            const AimOut o = aim.step(c, raw, tune);
            if (o.touch.on) last_x = o.touch.x, last_y = o.touch.y;
        }
        CHECK(std::abs(last_x - 128) <= 2 && last_y > 120);
    }
    // Reticle: on it, and with it when it moves; the stick takes it from there.
    c.profile = AimProfile::Reticle, c.range_px = 96;
    {
        ItemAim aim;
        raw = AimRaw{};
        AimOut o;
        for (int i = 0; i < 5; i++) o = aim.step(c, raw, tune);
        CHECK(std::abs(o.hud.x - 188) < 2 && std::abs(o.hud.y - 96) < 2);
        c.lock_x = 168;
        for (int i = 0; i < 5; i++) o = aim.step(c, raw, tune);
        CHECK(std::abs(o.hud.x - 168) < 2);
        raw.ry = 1.0f;
        for (int i = 0; i < 10; i++) o = aim.step(c, raw, tune);
        raw.ry = 0, c.lock_x = 200;
        for (int i = 0; i < 5; i++) o = aim.step(c, raw, tune);
        CHECK(std::abs(o.hud.x - 168) < 3 && o.hud.y > 100);
    }
    // Radial: that way, whichever way Link looks.
    c.profile = AimProfile::Radial, c.radius_px = 48, c.range_px = 96;
    {
        ItemAim aim;
        raw = AimRaw{};
        AimOut o;
        for (int i = 0; i < 12; i++) raw.rt = i > 2 ? 1.0f : 0.0f, o = aim.step(c, raw, tune);
        CHECK(o.touch.on && o.touch.x > 160 && std::abs(o.touch.y - 96) <= 2);
    }
}

void test_stretch_fit_dual_and_touch() {
    constexpr struct { float w, h; } kWins[] = {
        {1920, 1080}, {1240, 1080}, {1080, 2280}, {2560, 1080},
    };
    auto rect_eq = [](const ntr::Rect& a, const ntr::Rect& b) {
        return std::abs(a.x - b.x) < 0.01f && std::abs(a.y - b.y) < 0.01f &&
               std::abs(a.w - b.w) < 0.01f && std::abs(a.h - b.h) < 0.01f;
    };
    // Fit: default (false) matches explicit Fit across functions, with and without widescreen.
    for (const auto& win : kWins) {
        for (const int extra : {0, 42, 96}) {
            const ntr::Views def_b = ntr::compute_views(win.w, win.h, ntr::Layout::Bottom, false, extra, 1);
            const ntr::Views fit_b = ntr::compute_views(win.w, win.h, ntr::Layout::Bottom);
            if (extra == 0) CHECK(rect_eq(def_b.bottom, fit_b.bottom));
            const ntr::Views def_f = ntr::compute_flute_views(win.w, win.h, false, extra, 1);
            CHECK(def_f.bottom_shown && def_f.bottom.w <= win.w + 0.01f && def_f.bottom.h <= win.h + 0.01f);
            const ntr::SingleViews def_s = ntr::compute_single_views(win.w, win.h, ntr::SingleScene::Field, extra, 1);
            CHECK(rect_eq(def_s.views.bottom, def_b.bottom));
            // Auto BigSmall stays Fit even when stretch=true.
            const ntr::AutoView bs{ntr::AutoView::BigSmall, 1};
            const ntr::Views bs_fit = ntr::auto_views(win.w, win.h, bs, false, extra, 1);
            const ntr::Views bs_str = ntr::auto_views(win.w, win.h, bs, true, extra, 1);
            CHECK(rect_eq(bs_fit.bottom, bs_str.bottom) && rect_eq(bs_fit.top, bs_str.top));
        }
    }
    // Stretch: fills whole window and touch maps corners & center accurately with and without widescreen.
    for (const auto& win : kWins) {
        for (const int extra : {0, 42, 96}) {
            const ntr::Rect full{0, 0, win.w, win.h};
            const ntr::Views vb = ntr::compute_views(win.w, win.h, ntr::Layout::Bottom, true, extra, 1);
            CHECK(vb.bottom_shown && rect_eq(vb.bottom, full));
            const ntr::Views vt = ntr::compute_views(win.w, win.h, ntr::Layout::Top, true, extra, 0);
            CHECK(vt.top_shown && rect_eq(vt.top, full));
            const ntr::Views vboth = ntr::compute_views(win.w, win.h, ntr::Layout::Both, true, extra, 1);
            CHECK(vboth.top_shown && vboth.bottom_shown);
            CHECK(rect_eq(vboth.top, ntr::Rect{0, 0, win.w, win.h / 2}));
            CHECK(rect_eq(vboth.bottom, ntr::Rect{0, win.h / 2, win.w, win.h / 2}));
            const ntr::Views vf = ntr::compute_flute_views(win.w, win.h, true, extra, 1);
            CHECK(vf.top_shown && vf.bottom_shown &&
                  std::abs(vf.top.x) < 0.01f && std::abs(vf.top.y) < 0.01f && std::abs(vf.top.w - win.w) < 0.01f &&
                  std::abs(vf.bottom.x) < 0.01f && std::abs(vf.bottom.w - win.w) < 0.01f &&
                  std::abs(vf.top.h + vf.bottom.h - win.h) < 0.01f);
            // Single: Field and Peek stretch; multi-picture scenes stay Fit.
            const ntr::SingleViews sf = ntr::compute_single_views(win.w, win.h, ntr::SingleScene::Field, extra, 1, true, false, false, true);
            CHECK(rect_eq(sf.views.bottom, full));
            const ntr::SingleViews sp = ntr::compute_single_views(win.w, win.h, ntr::SingleScene::Peek, extra, 1, true, false, false, true);
            CHECK(rect_eq(sp.views.bottom, full));
            const ntr::SingleViews st_fit = ntr::compute_single_views(win.w, win.h, ntr::SingleScene::Stitched, extra, 2, true, false, false, false);
            const ntr::SingleViews st_str = ntr::compute_single_views(win.w, win.h, ntr::SingleScene::Stitched, extra, 2, true, false, false, true);
            CHECK(rect_eq(st_fit.views.bottom, st_str.views.bottom) && rect_eq(st_fit.views.top, st_str.views.top));
            // Touch corners and center on stretched bottom screen.
            const float total = 256.0f + 2.0f * float(extra);
            const float x0 = (float(extra) + 0.5f) / total * win.w;
            const float x1 = (float(extra) + 255.5f) / total * win.w;
            const float xm = 0.5f * win.w;
            const float y0 = 0.5f / 192.0f * win.h, y1 = 191.5f / 192.0f * win.h, ym = 0.5f * win.h;
            int dx = -1, dy = -1;
            ntr::to_ds(vb.bottom, extra, x0, y0, dx, dy); CHECK(dx == 0 && dy == 0);
            ntr::to_ds(vb.bottom, extra, x1, y0, dx, dy); CHECK(dx == 255 && dy == 0);
            ntr::to_ds(vb.bottom, extra, x0, y1, dx, dy); CHECK(dx == 0 && dy == 191);
            ntr::to_ds(vb.bottom, extra, x1, y1, dx, dy); CHECK(dx == 255 && dy == 191);
            ntr::to_ds(vb.bottom, extra, xm, ym, dx, dy); CHECK(dx == 128 && dy == 96);
        }
    }
    // Two displays (e.g. AYN Thor: 1920x1080 main + 1240x1080 second): both filled and second display touch maps.
    for (const int extra : {0, 42}) {
        const ntr::DualViews d = ntr::compute_views_dual(1920, 1080, 1240, 1080, 1, true, extra, 1);
        CHECK(d.views.top_shown && rect_eq(d.views.top, ntr::Rect{0, 0, 1920, 1080}));
        CHECK(d.second_layer == 1 && rect_eq(d.second, ntr::Rect{0, 0, 1240, 1080}));
        const float total = 256.0f + 2.0f * float(extra);
        int dx = -1, dy = -1;
        ntr::to_ds(d.second, extra, (float(extra) + 0.5f) / total * 1240.0f, 0.5f / 192.0f * 1080.0f, dx, dy);
        CHECK(dx == 0 && dy == 0);
        ntr::to_ds(d.second, extra, (float(extra) + 255.5f) / total * 1240.0f, 191.5f / 192.0f * 1080.0f, dx, dy);
        CHECK(dx == 255 && dy == 191);
        ntr::to_ds(d.second, extra, 620.0f, 540.0f, dx, dy);
        CHECK(dx == 128 && dy == 96);
    }
}

}  // namespace

int main() {
    test_locked_on();
    test_names_and_speeds();
    test_none_passes_through();
    test_mouse_mapping_every_aspect();
    test_mouse_in_the_bars();
    test_radial_sight();
    test_radial_facing_and_release();
    test_radial_stick_turns_and_is_kept();
    test_radial_mouse_and_a();
    test_mouse_unmarked();
    test_radial_distance_follows_push();
    test_radial_whirlwind_blows();
    test_radial_whirlwind_turns_first();
    test_radial_whirlwind_after_own_blow();
    test_radial_whirlwind_lifts_after_the_blow();
    test_radial_whirlwind_steers_during_the_blow();
    test_radial_bombs_throw_and_drop();
    test_radial_throws_to_the_edge();
    test_radial_b_cancels();
    test_radial_stands();
    test_path_draws_from_link();
    test_path_use_flicker_survives();
    test_path_seed_pen_up_until_drawn();
    test_path_mouse_whip_unbroken();
    test_path_b_walks_back();
    test_path_snaps_to_target();
    test_reticle_follows_link_and_roams_free();
    test_reticle_stick_reaches_mouse_points();
    test_brush_stick_roams_free();
    test_reticle_quick_tap();
    test_reticle_tightrope_drag();
    test_reticle_hammer_holds_still();
    test_reticle_lt_and_b();
    test_reticle_mouse_click();
    test_brush_paints_and_lifts();
    test_brush_self_lift_and_b();
    test_item_hold_toggle();
    test_route_walking();
    test_keys_aim();
    test_keys_or_mouse();
    test_stretch_fit_dual_and_touch();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("item_aim: all tests passed");
    return 0;
}
