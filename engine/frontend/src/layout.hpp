// Where the DS screens go in the window: the shown screen(s) as large as fits at the DS's aspect ratio, centred, with
// black bars (never cropped), or stretched over the whole window. Used to draw them and to map the mouse or a finger
// onto the touch screen.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace ntr {

// the touch screen, the top screen, both stacked, Single (both made into one picture scene by scene), or
// Auto (chosen dynamically from what the game shows, AutoView).
enum class Layout { Bottom, Top, Both, Single, Auto };

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

struct Views {
    bool top_shown = false, bottom_shown = false;
    Rect top, bottom;  // in window pixels
    int small_layer = -1;  // Layout::Auto, a big screen and a small one: the small one's layer (0 top, 1 bottom)
};

// Layout::Auto: what the game shows, decided on the game thread and read by the main thread to map touches the same way.
struct AutoView {
    enum Mode { Single, Stacked, BigSmall, Split } mode = BigSmall;
    int main = 1;  // the big (or only) screen's layer: 0 top, 1 bottom
};

// AutoView::Split: both screens alike, one over the other, with `gap` between them.
inline Views split_views(float win_w, float win_h, float gap) {
    constexpr float kW = 256, kH = 192;
    const float k = std::max(0.0f, std::min(win_w / kW, (win_h - gap) / (2 * kH))), w = kW * k, h = kH * k;
    const float x = (win_w - w) / 2, y = (win_h - (2 * h + gap)) / 2;
    Views v;
    v.top_shown = v.bottom_shown = true;
    v.top = {x, y, w, h}, v.bottom = {x, y + h + gap, w, h};
    return v;
}

// `stretch`: fill the whole window instead (the DS's shape is lost; Both splits the window between the two screens).
// Widescreen: `wide_extra` DS pixels more on each side of the screen in layer `wide_layer` (0 top, 1 bottom, 2 both: the
// game's 3D on both screens, main.cpp: Spirit Tracks). With both, the two screens are shown joined, top above bottom, whatever the
// layout: such a scene is one tall view the game splits between them (the Tower of Spirits' rooms).
inline Views compute_views(float win_w, float win_h, Layout layout, bool stretch = false, int wide_extra = 0,
                           int wide_layer = 1) {
    constexpr float kW = 256, kH = 192;
    Views v;
    if (layout == Layout::Single) layout = Layout::Bottom;
    if (wide_layer == 2) layout = Layout::Both;
    if (stretch) {
        v.top_shown = layout != Layout::Bottom;
        v.bottom_shown = layout != Layout::Top;
        if (layout == Layout::Both) {
            v.top = {0, 0, win_w, win_h / 2};
            v.bottom = {0, win_h / 2, win_w, win_h / 2};
        } else {
            v.top = v.bottom = {0, 0, win_w, win_h};
        }
        return v;
    }
    const float content_h = layout == Layout::Both ? kH * 2 : kH;
    const float top_w = kW + (wide_layer != 1 ? 2.0f * float(wide_extra) : 0.0f);
    const float bottom_w = kW + (wide_layer != 0 ? 2.0f * float(wide_extra) : 0.0f);
    const float content_w = layout == Layout::Both ? std::max(top_w, bottom_w) : layout == Layout::Top ? top_w : bottom_w;
    const float scale = std::max(0.0f, std::min(win_w / content_w, win_h / content_h));
    const float h = kH * scale, tw = top_w * scale, bw = bottom_w * scale;
    // (A tall window -- the phone held upright -- has the picture at the top, a small margin under the camera, and the
    // on-screen controls under it; DsPad.java follows this.)
    const bool tall = win_h > win_w * 1.25f;
    const float tx = (win_w - tw) / 2, bx = (win_w - bw) / 2;
    const float y = tall ? std::max(0.0f, std::min((win_h - content_h * scale) / 2, win_h * 0.035f))
                         : (win_h - content_h * scale) / 2;
    if (layout == Layout::Both) {
        v.top_shown = v.bottom_shown = true;
        v.top = {tx, y, tw, h};
        v.bottom = {bx, y + h, bw, h};
    } else if (layout == Layout::Top) {
        v.top_shown = true;
        v.top = {tx, y, tw, h};
    } else {
        v.bottom_shown = true;
        v.bottom = {bx, y, bw, h};
    }
    return v;
}

// Views for Layout::Auto from `av`. BigSmall places the secondary screen beside the main one in a side strip.
inline Views auto_views(float win_w, float win_h, AutoView av, bool stretch = false, int wide_extra = 0,
                        int wide_layer = 1) {
    const Layout single = av.main == 0 ? Layout::Top : Layout::Bottom;
    if (av.mode == AutoView::Single) return compute_views(win_w, win_h, single, stretch, wide_extra, wide_layer);
    if (av.mode == AutoView::Stacked) return compute_views(win_w, win_h, Layout::Both, stretch, wide_extra, wide_layer);
    if (av.mode == AutoView::Split) {
        return stretch ? compute_views(win_w, win_h, Layout::Both, true, wide_extra, wide_layer)
                       : split_views(win_w, win_h, std::max(6.0f, win_h * 0.01f));
    }
    constexpr float kW = 256, kH = 192;
    const int small = 1 - av.main;
    const float main_w = kW + (av.main == wide_layer || wide_layer == 2 ? 2.0f * float(wide_extra) : 0.0f);
    const float small_w = kW + (small == wide_layer || wide_layer == 2 ? 2.0f * float(wide_extra) : 0.0f);
    Views v = compute_views(win_w, win_h, single, false, wide_extra, wide_layer);
    const float gap = std::max(6.0f, win_h * 0.01f);
    constexpr float kMinSmall = 0.3f, kMaxSmall = 0.5f;  // the small screen's width, of the big one's
    float scale = std::min(win_h / kH, (win_w - 3 * gap) / (main_w * (1 + kMinSmall)));
    scale = std::max(scale, 0.0f);
    Rect big{0, (win_h - kH * scale) / 2, main_w * scale, kH * scale}, little;
    const float sw = std::min(win_w - big.w - 3 * gap, big.w * kMaxSmall), sh = sw * kH / small_w;
    big.x = (win_w - (big.w + gap + sw)) / 2;
    little = {big.x + big.w + gap, big.y, sw, sh};
    v.top_shown = v.bottom_shown = true;
    (av.main == 0 ? v.top : v.bottom) = big;
    (av.main == 0 ? v.bottom : v.top) = little;
    v.small_layer = small;
    return v;
}

// Two displays (second_display.hpp): the window shows one screen and the second display the other (`second_layer`:
// 0 top, 1 bottom), each as large as fits on its own display. `views` is the window's; `second` the second display's
// rectangle, in its pixels. In two-screen 3D (`wide_layer` 2) both screens are wide, as compute_views has them.
struct DualViews {
    Views views;
    Rect second;
    int second_layer = 1;
};

inline DualViews compute_views_dual(float win_w, float win_h, float second_w, float second_h, int second_layer,
                                    bool stretch = false, int wide_extra = 0, int wide_layer = 1) {
    DualViews d;
    d.second_layer = second_layer == 0 ? 0 : 1;
    const int main_layer = 1 - d.second_layer;
    // (Each display shows a single screen: its widescreen width as compute_views gives it alone.)
    const auto one = [&](int layer) { return wide_layer == 2 ? layer : wide_layer; };
    d.views = compute_views(win_w, win_h, main_layer == 0 ? Layout::Top : Layout::Bottom, stretch, wide_extra, one(main_layer));
    const Views s = compute_views(second_w, second_h, d.second_layer == 0 ? Layout::Top : Layout::Bottom, stretch, wide_extra,
                                  one(d.second_layer));
    d.second = d.second_layer == 0 ? s.top : s.bottom;
    return d;
}

// A HUD cluster the renderer moved out to the wide picture's edge: its DS pixels before the move, and how far.
struct HudMove {
    int x0, y0, x1, y1, dx;
};

// Maps a widescreen DS X coordinate (`wx`, in `[-extra, 255 + extra]`) back to the underlying DS pixel if it landed
// on a HUD cluster that was moved out by `dx`.
inline int unmove_hud_x(int wx, int y, const HudMove* moves = nullptr, int count = 0) {
    for (int i = 0; i < count; i++) {
        const HudMove& m = moves[i];
        if (y >= m.y0 && y < m.y1 && wx - m.dx >= m.x0 && wx - m.dx < m.x1) return wx - m.dx;
    }
    return wx;
}

// The same for an exact point (to_ds_aim's): how far it is into its pixel is kept.
inline float unmove_hud_exact(float x, float y, const HudMove* moves = nullptr, int count = 0) {
    const int wx = int(std::floor(x));
    return x + float(unmove_hud_x(wx, int(std::floor(y)), moves, count) - wx);
}

// A touch aimed at the scene where a moved HUD piece would be on the DS: the game still has its button there, out of
// sight and a little bigger than its picture, so the touch goes beside it. False where it was clear already.
inline bool clear_of_moved_hud(int& x, int& y, const HudMove* moves = nullptr, int count = 0) {
    for (int i = 0; i < count; i++) {
        constexpr int kAround = 12;
        HudMove m = moves[i];
        m.x0 -= kAround, m.y0 -= kAround, m.x1 += kAround, m.y1 += kAround;
        if (m.dx == 0 || x < m.x0 || x >= m.x1 || y < m.y0 || y >= m.y1) continue;
        const int to[4][2] = {{m.x0 - 1, y}, {m.x1, y}, {x, m.y0 - 1}, {x, m.y1}};
        int best = -1, far = 1 << 20;
        for (int k = 0; k < 4; k++) {
            if (to[k][0] < 0 || to[k][0] > 255 || to[k][1] < 0 || to[k][1] > 191) continue;
            const int d = std::abs(to[k][0] - x) + std::abs(to[k][1] - y);
            if (d < far) best = k, far = d;
        }
        if (best >= 0) return x = to[best][0], y = to[best][1], true;
    }
    return false;
}

// For an item's aim: the hearts, in the top left corner, are no button in either game. A touch there goes to the scene, and
// moved aside it would only miss what it is aimed at.
inline bool clear_of_moved_buttons(int& x, int& y, const HudMove* moves = nullptr, int count = 0) {
    HudMove buttons[32];
    int n = 0;
    for (int i = 0; i < count && n < 32; i++)
        if (moves[i].x0 >= 64 || moves[i].y0 >= 40) buttons[n++] = moves[i];
    return clear_of_moved_hud(x, y, buttons, n);
}

// Whether (x, y) is where a moved HUD piece would be on the DS (its button a little bigger than its picture, as above):
// in the widescreen picture there is nothing there but the scene.
inline bool moved_hud_was_at(int x, int y, const HudMove* moves = nullptr, int count = 0) {
    return clear_of_moved_hud(x, y, moves, count);
}
// Whether the widescreen picture shows one of the game's controls at its pixel (wx, y); `at(x, y)`: the game has one at
// that DS pixel. One that was moved out is where it is drawn, and no longer where it was.
template <class At>
bool control_shown_at(int wx, int y, const HudMove* moves, int count, At at) {
    const int x = unmove_hud_x(wx, y, moves, count);
    return !(x == wx && moved_hud_was_at(wx, y, moves, count)) && at(x, y);
}

// The moves of the HUD pieces on the touch screen's picture as shown (`Move`: x0, y0, x1, y1, dx, the frame's hud_move).
// A frame's moves are engine A's. In two-screen 3D engine A draws the two screens in turn, and the touch screen's last
// picture stays while the top one's is drawn: so do its moves.
struct TouchHudMoves {
    std::array<HudMove, 32> moves{};
    int count = 0;
    template <class Move>
    void frame(bool dual, int wide_layer, int extra, const Move* m, int n) {
        const bool was_touch = touch_;
        touch_ = wide_layer == 1 || (dual && was_touch);
        if (extra <= 0) { count = 0; return; }
        if (dual && wide_layer != 1) {
            if (!was_touch) count = 0;  // (no picture of the touch screen yet)
            return;
        }
        count = std::clamp(n, 0, int(moves.size()));
        for (int i = 0; i < count; i++) moves[size_t(i)] = {m[i].x0, m[i].y0, m[i].x1, m[i].y1, m[i].dx};
    }

private:
    bool touch_ = false;
};
// Whether a point on the touch screen's picture (to_ds) is to be mapped back by those moves: engine A has it (1), or
// both screens in turn (2) - but the one-camera scene's HUD is over the window, with its own places (OneCameraHud).
inline bool touch_hud_moved(int wide_layer, int extra, bool one_camera) {
    return extra > 0 && (wide_layer == 1 || (wide_layer == 2 && !one_camera));
}

// The other way: where the widescreen picture has the DS's pixel (x, y) - moved with the HUD cluster that covers it.
inline int move_hud_x(int x, int y, const HudMove* moves = nullptr, int count = 0) {
    for (int i = 0; i < count; i++) {
        const HudMove& m = moves[i];
        if (y >= m.y0 && y < m.y1 && x >= m.x0 && x < m.x1) return x + m.dx;
    }
    return x;
}

// A point in a shown screen `r` to the DS's pixel: with `extra` wide pixels on each side, the DS's 256 are the
// middle ones (a point beside them goes to the nearest edge). A point on a moved HUD cluster goes to the pixel the
// cluster covers on the DS, where the game looks for the touch.
inline void to_ds(const Rect& r, int extra, float px, float py, int& x, int& y, const HudMove* moves = nullptr,
                  int count = 0) {
    const float total = 256.0f + 2.0f * float(extra);
    int wx = int((px - r.x) / r.w * total) - extra;
    y = std::clamp(int((py - r.y) / r.h * 192.0f), 0, 191);
    x = std::clamp(unmove_hud_x(wx, y, moves, count), 0, 255);
}

// As to_ds, for aiming (item_aim.hpp): the exact point, not kept to the DS's 256 - in a widescreen margin x goes
// beyond 0..255 (-extra..255 + extra), so a direction taken from it still points where the player points. The same
// for any window shape or layout: `r` is the touch screen as shown.
inline void to_ds_aim(const Rect& r, int extra, float px, float py, float& x, float& y) {
    const float total = 256.0f + 2.0f * float(extra);
    x = (px - r.x) / r.w * total - float(extra);
    y = (py - r.y) / r.h * 192.0f;
}

// Whether the mouse at (x, y) aims on `screen`, the touch screen as shown (or on `joined`, the top one as one view with
// it; null: not so). `bars`: a mouse beside the picture counts as at its nearest edge, and x, y are moved there - else
// the black bars would stop the aim dead.
inline bool aim_at(const Rect& screen, const Rect* joined, bool bars, float& x, float& y) {
    if (screen.w <= 0 || screen.h <= 0) return false;
    if (screen.contains(x, y) || (joined && joined->contains(x, y))) return true;
    if (!bars) return false;
    float best = -1, bx = x, by = y;
    for (const Rect* r : {&screen, joined}) {
        if (!r || r->w <= 0 || r->h <= 0) continue;
        const float inx = r->w / 1024.0f, iny = r->h / 1024.0f;  // (just inside: a rect's right and bottom are not its own)
        const float nx = std::clamp(x, r->x, r->x + r->w - inx), ny = std::clamp(y, r->y, r->y + r->h - iny);
        const float d = (nx - x) * (nx - x) + (ny - y) * (ny - y);
        if (best < 0 || d < best) best = d, bx = nx, by = ny;
    }
    x = bx, y = by;
    return true;
}

// The other way: a DS pixel (`dx` in `[-extra, 255 + extra]` with `extra` wide pixels each side, `dy` 0-191) to the
// window point in a shown screen `r` (its top-left corner; add half a pixel's size for its centre). For drawing on
// top of the game: a pointer, the vehicle HUD.
inline void from_ds(const Rect& r, int extra, float dx, float dy, float& px, float& py) {
    const float total = 256.0f + 2.0f * float(extra);
    px = r.x + (dx + float(extra)) * r.w / total;
    py = r.y + dy * r.h / 192.0f;
}

// Moves the middle (cx, cy) of a mark reaching `r` window pixels each way so that all of it is inside the shown screen
// `s`. For drawing alone: the pointer may touch the screen's very edge, where half its mark would be off the picture.
inline void keep_inside(const Rect& s, float r, float& cx, float& cy) {
    if (s.w >= 2 * r) cx = std::clamp(cx, s.x + r, s.x + s.w - r);
    if (s.h >= 2 * r) cy = std::clamp(cy, s.y + r, s.y + s.h - r);
}

// Single-screen Spirit Flute / Duet view: full top screen stacked above the lower 88 DS pixels of the bottom screen
// (covering the flute pipes and the bottom-left back arrow at (16, 180)).
constexpr int kFluteCropY = 104;
constexpr float kFluteCropV0 = float(kFluteCropY) / 192.0f;

inline Views compute_flute_views(float win_w, float win_h, bool stretch = false, int wide_extra = 0,
                                 int wide_layer = 1) {
    constexpr float kW = 256.0f, kTopH = 192.0f, kBotH = float(192 - kFluteCropY);
    constexpr float kContentH = kTopH + kBotH;
    Views v;
    v.top_shown = true;
    v.bottom_shown = true;
    if (stretch) {
        const float top_h = win_h * (kTopH / kContentH);
        v.top = {0, 0, win_w, top_h};
        v.bottom = {0, top_h, win_w, win_h - top_h};
        return v;
    }
    const float top_w = kW + (wide_layer != 1 ? 2.0f * float(wide_extra) : 0.0f);
    const float bottom_w = kW + (wide_layer != 0 ? 2.0f * float(wide_extra) : 0.0f);
    const float content_w = std::max(top_w, bottom_w);
    const float scale = std::max(0.0f, std::min(win_w / content_w, win_h / kContentH));
    const float th = kTopH * scale, bh = kBotH * scale, tw = top_w * scale, bw = bottom_w * scale;
    const bool tall = win_h > win_w * 1.25f;
    const float tx = (win_w - tw) / 2.0f, bx = (win_w - bw) / 2.0f;
    const float y = tall ? std::max(0.0f, std::min((win_h - kContentH * scale) / 2.0f, win_h * 0.035f))
                         : (win_h - kContentH * scale) / 2.0f;
    v.top = {tx, y, tw, th};
    v.bottom = {bx, y + th, bw, bh};
    return v;
}

// A picture story (Phantom Hourglass's opening, Niko's pictures; ready for Spirit Tracks' storybook): on the DS the
// picture is on the touch screen and the narration types out in white on the black top screen, around its middle rows.
// With one screen shown, the narration was off screen (or tiny in the minimap). The story view shows the touch screen's
// picture alone (its 256 DS pixels, never the widescreen sides: there they show the room the picture is set up in),
// framed on black, and under it a band of the top screen, rows kStoryBandY0 up to kStoryBandY1, the words in it at a
// whole-number scale so they stay sharp. `bottom` is the picture, `top` the band (show it with
// v0 = kStoryBandV0, v1 = kStoryBandV1). Ported from LinkFarore's PH-PC-Recomp (runtime/src/single.c, place_story).
constexpr int kStoryBandY0 = 64, kStoryBandY1 = 144;
constexpr float kStoryBandV0 = float(kStoryBandY0) / 192.0f, kStoryBandV1 = float(kStoryBandY1) / 192.0f;

inline Views compute_story_views(float win_w, float win_h) {
    constexpr float kBandRows = float(kStoryBandY1 - kStoryBandY0);
    Views v;
    if (win_w <= 0 || win_h <= 0) return v;
    v.top_shown = v.bottom_shown = true;
    // The band: about a fifth of the window's height, at a whole-number scale (narrower windows: as wide as they are).
    float st = std::max(1.0f, std::round(win_h * 0.22f / kBandRows));
    if (256.0f * st > win_w) st = std::max(1.0f, std::floor(win_w / 256.0f));
    float band_w = 256.0f * st, band_h = kBandRows * st;
    if (band_w > win_w) band_w = win_w, band_h = win_w * kBandRows / 256.0f;
    const float m = win_h * 0.025f;  // the gap between the picture and the band is half of this
    // The picture: the rest of the height, at the DS's 4:3.
    float pic_h = std::max(0.0f, win_h - band_h - 2.5f * m), pic_w = pic_h * 256.0f / 192.0f;
    if (pic_w > win_w) pic_w = win_w, pic_h = win_w * 192.0f / 256.0f;
    const float block_h = pic_h + 0.5f * m + band_h;
    const bool tall = win_h > win_w * 1.25f;  // (as compute_views: the phone held upright keeps it at the top)
    float y = (win_h - block_h) / 2.0f;
    if (tall) y = std::max(0.0f, std::min(y, win_h * 0.035f));
    v.bottom = {(win_w - pic_w) / 2.0f, y, pic_w, pic_h};
    v.top = {std::round((win_w - band_w) / 2.0f), std::round(y + pic_h + 0.5f * m), band_w, band_h};
    return v;
}

inline void to_ds_crop(const Rect& r, int extra, float px, float py, int y_min, int y_max, int& x, int& y,
                       const HudMove* moves = nullptr, int count = 0) {
    const float total = 256.0f + 2.0f * float(extra);
    int wx = int((px - r.x) / r.w * total) - extra;
    const float span = float(y_max - y_min + 1);
    y = std::clamp(y_min + int((py - r.y) / r.h * span), y_min, y_max);
    x = std::clamp(unmove_hud_x(wx, y, moves, count), 0, 255);
}

}  // namespace ntr
