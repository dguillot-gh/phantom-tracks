// Where the DS screens go in the window: the shown screen(s) as large as fits at the DS's aspect ratio, centred, with
// black bars (never cropped), or stretched over the whole window. Used to draw them and to map the mouse or a finger
// onto the touch screen.
#pragma once

#include <algorithm>
#include <cmath>

namespace ntr {

// Console models drawn around both screens when Surround::Ds is active (console_shader.hpp).
namespace console {
struct Model {
    float w, h;
    float x;
    float top, bottom;
};
constexpr Model kModels[] = {{620, 556, 182, 38, 304},   // DS
                             {554, 518, 149, 28, 292},   // DS Lite
                             {532, 518, 138, 28, 292},   // DSi
                             {484, 496, 114, 24, 274}};  // DSi XL
constexpr int kModelCount = int(sizeof kModels / sizeof kModels[0]);
constexpr float kMargin = 16;
}  // namespace console

// Frame surround around the DS screens: None (default), Simple (double border), or Ds (console shader).
enum class Surround { None, Simple, Ds };

// the touch screen, the top screen, both stacked, or Single: both made into one picture scene by scene
// (single_screen.hpp; to compute_views it is the touch screen, the Single layout's field view)
enum class Layout { Bottom, Top, Both, Single };

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

struct Views {
    bool top_shown = false, bottom_shown = false;
    Rect top, bottom;  // in window pixels
    int console = -1;  // console model index when Surround::Ds fits
    Rect body;         // console outer rectangle in window pixels
};

// Places both DS screens inside the chosen console model if it fits at >= 1x DS scale.
inline Views console_views(float win_w, float win_h, int model) {
    Views v;
    const int idx = std::clamp(model, 0, console::kModelCount - 1);
    const console::Model& c = console::kModels[idx];
    const float m = std::max(8.0f, win_h * 0.015f);
    const float k = std::min((win_w - 2 * m) / c.w, (win_h - 2 * m) / c.h);
    if (k < 1.0f) return v;
    const float x = std::floor((win_w - c.w * k) / 2), y = std::floor((win_h - c.h * k) / 2);
    v.console = idx;
    v.top_shown = v.bottom_shown = true;
    v.body = {x, y, c.w * k, c.h * k};
    v.top = {x + c.x * k, y + c.top * k, 256 * k, 192 * k};
    v.bottom = {x + c.x * k, y + c.bottom * k, 256 * k, 192 * k};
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

// The other way: a DS pixel (`dx` in `[-extra, 255 + extra]` with `extra` wide pixels each side, `dy` 0-191) to the
// window point in a shown screen `r` (its top-left corner; add half a pixel's size for its centre). For drawing on
// top of the game: a pointer, the vehicle HUD.
inline void from_ds(const Rect& r, int extra, float dx, float dy, float& px, float& py) {
    const float total = 256.0f + 2.0f * float(extra);
    px = r.x + (dx + float(extra)) * r.w / total;
    py = r.y + dy * r.h / 192.0f;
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
