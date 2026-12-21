// The Single screen layout: both DS screens made into one picture, scene by scene, as if the game had been made for
// one screen. The touch screen is the main view; the other screen becomes what it is for (a minimap in the field, a
// window beside the map, the other half of a tall view, the other page of a menu).
//
// The design and the scene rules are LinkFarore's (PH-PC-Recomp, docs/single-screen-design.md and
// runtime/src/single.c, GPL-2.0-or-later); this is a re-implementation for Phantom Tracks' presenter, which gets the
// two finished screens (not his per-layer renders), so each scene here is made of whole screens.
//
// No SDL and no GL: the frontend gives the window's size and what the frame is (tests/test_single_screen.cpp). The
// same function lays the scene out for drawing (game thread) and for input (the window's thread), so a click or a
// finger lands on what is seen: `views.bottom` is always where the touch screen is (to_ds maps through it).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "layout.hpp"

namespace ntr {

enum class SingleScene {
    Field,     // the 3D on the touch screen (land, sea, dungeons): it fills the picture, wide; the top screen a minimap
    Map,       // the 3D on the top screen, the touch screen 2D (a map to draw on): the map at full height, the 3D beside
    Panels,    // no game being played (title, file select) or menus: both screens side by side, the touch screen right
    Stitched,  // 3D on both screens (one tall view the game splits between them): the two joined, top above bottom
    Story,     // a picture story (Phantom Hourglass's opening): the picture, its narration under it (see compute_single_views)
    Title,     // the title, its logo on the top screen: that screen alone over the whole window, the prompt lettered under
               // the logo; a tap anywhere is a tap on the (unseen) touch screen
    TitleJoined,  // the title over both screens (Spirit Tracks: the logo in the 3D): stitched, its own banner shown
    Peek,      // the field's map looked at (the Map key hint): the top screen alone, as the Top layout; no touch screen
    Board,     // a two-screen menu in play (the Collection...): one board the size of the window from both screens'
               // backdrops, the top screen's content on its left half, the touch screen's on its right (drawn by the
               // frontend from layer renders: views.top / .bottom are the two panels)
    FileSelect,  // the file select: one board (the touch screen's), the file list at reading size, the logo beside it
    Shop,      // a shop's counter (Phantom Hourglass): a monitor - the shopkeeper and what is said on the left, the wares
               // listed on the right (drawn by the frontend; no screen shown whole, presses go to what is drawn)
    OneCamera,  // 3D on both screens drawn as ONE picture (the "Two-screen scenes: One camera" setting): one screen's
                // view widened to take in both (the seam camera, ntr/seam_camera.h), each screen's 2D where that screen
                // sits in it (views.top / .bottom; drawn by the frontend from layer renders)
};

// What the frame is. `playing`: 1 the game is in play (not the title or file select), 0 not, -1 not known (a
// release whose game-mode address is not known: the screens decide alone).
struct SingleFrame {
    bool train = false;     // Spirit Tracks' train (its touch controls on the right edge: the minimap goes left)
    int title = 0;          // the title is up: 1 its logo on the top screen, 2 over both screens (the frontend's test)
    bool story = false;     // the game shows a picture story (the frontend's story test)
    bool dual_3d = false;   // engine A alternates between the screens (3D on both)
    int playing = -1;
    int wide_layer = 1;     // the screen engine A (the 3D) is on: 0 top, 1 touch
    bool peek = false;      // the player asked to look at the map (Field only)
    bool board = false;     // a two-screen menu was seen (the frontend's test, from layer renders)
    bool file_select = false;  // the file select's board was seen (the same)
    bool shop = false;      // a shop's counter is up (the frontend's game state)
    bool one_camera = false;  // two-screen 3D may be drawn as one picture (the setting, a GL renderer, no scene of its
                              // own: the frontend's test)
};

inline SingleScene single_scene_of(const SingleFrame& f);

inline SingleScene single_scene(const SingleFrame& f) {
    const SingleScene s = single_scene_of(f);
    return s == SingleScene::Field && f.peek ? SingleScene::Peek : s;
}

inline SingleScene single_scene_of(const SingleFrame& f) {
    if (f.title == 1) return SingleScene::Title;
    if (f.title == 2) return SingleScene::TitleJoined;
    if (f.file_select) return SingleScene::FileSelect;
    if (f.shop) return SingleScene::Shop;
    if (f.dual_3d) return f.one_camera ? SingleScene::OneCamera : SingleScene::Stitched;
    if (f.story) return SingleScene::Story;
    if (f.train) return SingleScene::Field;
    if (f.playing == 0) return SingleScene::Panels;
    if (f.board && f.playing == 1) return SingleScene::Board;
    if (f.wide_layer == 1) return SingleScene::Field;
    // (3D on the top screen while playing: the touch screen holds a map. Not known to be playing: the title's 3D
    // is on top too, so it is shown as panels.)
    return f.playing == 1 ? SingleScene::Map : SingleScene::Panels;
}

inline const char* single_scene_name(SingleScene s) {
    switch (s) {
        case SingleScene::Field: return "field";
        case SingleScene::Map: return "map";
        case SingleScene::Panels: return "panels";
        case SingleScene::Stitched: return "stitched";
        case SingleScene::Story: return "story";
        case SingleScene::Title: return "title";
        case SingleScene::TitleJoined: return "title (joined)";
        case SingleScene::Peek: return "map peek";
        case SingleScene::Board: return "menu board";
        case SingleScene::FileSelect: return "file select";
        case SingleScene::Shop: return "shop";
        case SingleScene::OneCamera: return "one camera";
    }
    return "?";
}

// The minimap's part of the top screen: the map without its parchment margin (his single.c: 6, 6, 244 x 170), in
// the DS picture's 0..1 texture coordinates.
constexpr float kSingleMapU0 = 6.0f / 256.0f, kSingleMapV0 = 6.0f / 192.0f;
constexpr float kSingleMapU1 = 250.0f / 256.0f, kSingleMapV1 = 176.0f / 192.0f;
constexpr float kSingleMapAspect = 244.0f / 170.0f;
constexpr float kSingleMapHeight = 0.34f;  // of the picture's height (his "Normal")
// Where the top screen's whole 256 x 192 would be, given the minimap shows its 6, 6, 244 x 170 part at `mini`:
// the screen's HD text is placed on this and clipped to `mini`, for what is left in that picture: a message
// over the map takes the minimap away and is subtitled instead (single_layers.hpp, MessageOverMap), but its
// labels and any other words would else be missing, the DS letters not drawn.
inline Rect single_map_screen_rect(const Rect& mini) {
    const float sx = mini.w / 244.0f, sy = mini.h / 170.0f;
    return {mini.x - 6.0f * sx, mini.y - 6.0f * sy, 256.0f * sx, 192.0f * sy};
}

// The seam camera's framing (ntr/seam_camera.h): the view of screen `k` (0 top, 1 touch) widened `s` times and moved
// `cy` screen heights towards the other screen. LinkFarore's seam camera takes 1.5 and 1 (three quarters of each
// screen, the line between them in the middle); here 2 and 1, both screens whole (the touch screen's HUD is drawn over the
// window at full size, OneCameraHud). Drawn from the touch screen's list, as his union's base: the
// game leaves out of each screen's list what that screen does not show, and Link and the floor are on the touch screen
// (the top screen's list, his seam camera's, had no Link in a boss fight). What only the top screen shows (a boss high
// up) is then missing from the picture: in Phantom Hourglass his union adds it (ntr/seam_union.h); Spirit Tracks, which
// stages a model once per screen, has the touch screen's list alone, as on his.
struct SeamView {
    float s = 2.0f, cy = 1.0f;  // (LinkFarore's union/seam framing: ux=2, uy=2, cy=1; both screens fill the height)
    int k = 1;
    int32_t fixed_s() const { return int32_t(s * 4096.0f + 0.5f); }
    int32_t fixed_cy() const { return int32_t(cy * 4096.0f + 0.5f); }
};
// The framing in use: set once at start (a test may change it: PT_SEAM="s,cy,k" in the PC frontends), read by both
// threads.
inline SeamView& seam_view() {
    static SeamView v;
    return v;
}
// A framing given as text, "s,cy,k" (the PC frontends' PT_SEAM, for trying others in game): false, and `v` untouched,
// unless all three are there and sensible (s 1-4, cy 0-2, k 0 or 1).
inline bool parse_seam_view(const char* text, SeamView& v) {
    if (!text) return false;
    float s = 0, cy = -1;
    int k = -1;
    if (std::sscanf(text, "%f,%f,%d", &s, &cy, &k) != 3) return false;
    if (!(s >= 1.0f && s <= 4.0f && cy >= 0.0f && cy <= 2.0f && (k == 0 || k == 1))) return false;
    v.s = s, v.cy = cy, v.k = k;
    return true;
}
// Where DS screen `screen` (0 top, 1 touch; its whole `width` DS pixels, the wide sides included) is in the seam
// camera's picture `p` (`width` x 192 DS pixels shown at p), if the two screens' views are one camera: the other screen
// continues it 2 clip units (one screen height) further on.
inline Rect seam_screen_rect(const Rect& p, float width, const SeamView& v, int screen) {
    if (width <= 0 || v.s <= 0) return {};
    const float centre = screen == v.k ? 0.0f : (screen == 0 ? 2.0f : -2.0f);  // (in the drawn screen's clip y)
    const float shift = v.k ? v.cy : -v.cy;
    const float y = (centre - shift) / v.s;  // (its middle, in the picture's clip y: 1 the top, -1 the bottom)
    const float px = p.w / width;           // (window pixels per DS pixel)
    const float h = 192.0f / v.s * px, w = width / v.s * px;
    return {p.x + (p.w - w) * 0.5f, p.y + 96.0f * (1.0f - y) * px - h * 0.5f, w, h};
}

struct SingleViews {
    SingleScene scene = SingleScene::Field;
    Views views;          // .bottom: the touch screen; .top: the other screen when shown whole
    Rect picture;         // the main picture (Field: the touch screen; else all the panes together)
    Rect mini;            // Field: the minimap's place (the top screen's map), when mini_shown
    bool mini_shown = false;
    bool framed = false;  // the panes are framed (Map, Panels): the presenter draws a border round each
    bool touch_unseen = false;  // views.bottom is where touches go but is not drawn (Title: under the top screen)
    bool title_words = false;   // the title's prompt and copyright are lettered (Title only), at `words_y`
    float words_y = 0, copyright_y = 0;  // (window pixels: the prompt's top, the copyright line's)
    bool custom = false;  // the frontend draws the screens' pictures itself (Board, FileSelect), at views.top / .bottom
    float board_scale = 0;          // Board: window pixels per DS pixel
    int board_w = 0, board_h = 0;   // ...and the board's size in DS pixels (at most 768 x 400)
    bool side = false;              // FileSelect: the logo beside the list (a wide window), else above it
    Rect hud;                       // OneCamera: the touch screen's HUD (`w` x 192 DS pixels) over the window's height
};

// `wide_extra`: the widescreen's extra DS pixels each side (0: 4:3), `wide_layer` as in Frame (2: both wide).
// `map_allowed`: the minimap may show now (not in dialogue or a cutscene). `at_sea`: Phantom Hourglass's sea, where
// the top-right corner is free and the minimap goes up. `map_left`: Spirit Tracks' train, whose gear lever and whistle
// own the right edge: the minimap sits on the left, under the hearts.
inline SingleViews compute_single_views(float win_w, float win_h, SingleScene scene, int wide_extra, int wide_layer,
                                        bool map_allowed = true, bool at_sea = false, bool map_left = false) {
    SingleViews s;
    s.scene = scene;
    const float top_w = 256.0f + (wide_layer != 1 ? 2.0f * float(wide_extra) : 0.0f);
    const float touch_w = 256.0f + (wide_layer != 0 ? 2.0f * float(wide_extra) : 0.0f);
    switch (scene) {
        case SingleScene::Story:
            // layout.hpp's story view: the picture (the touch screen's 256 pixels) with the narration's band of the
            // top screen under it.
            s.views = compute_story_views(win_w, win_h);
            s.picture = s.views.bottom;
            break;
        case SingleScene::Field: {
            s.views = compute_views(win_w, win_h, Layout::Bottom, false, wide_extra, wide_layer);
            s.picture = s.views.bottom;
            if (s.picture.h > 0) {  // (its place even when it is not shown: the key hints go beside it)
                const Rect& p = s.picture;
                const float h = p.h * kSingleMapHeight, w = h * kSingleMapAspect, m = p.h * 0.025f;
                s.mini = {map_left ? p.x + m : p.x + p.w - w - m, p.y + p.h * (at_sea ? 0.035f : 0.185f), w, h};
                s.mini_shown = map_allowed;
            }
            break;
        }
        case SingleScene::Board: {
            // His layout: the board 544 x 224 DS pixels at least, scaled to the window; the panels at the middle of each
            // half.
            const float sc = std::min(win_w / 544.0f, win_h / 224.0f);
            if (sc <= 0) break;
            const int W = std::min(768, int(win_w / sc + 0.999f)), H = std::min(400, int(win_h / sc + 0.999f));
            const float y0 = (float(H) - 192.0f) * 0.5f, xl = float(W) * 0.25f - 128.0f, xr = float(W) * 0.75f - 128.0f;
            s.board_scale = sc, s.board_w = W, s.board_h = H;
            s.views.top_shown = s.views.bottom_shown = true;
            s.views.top = {xl * sc, y0 * sc, 256.0f * sc, 192.0f * sc};
            s.views.bottom = {xr * sc, y0 * sc, 256.0f * sc, 192.0f * sc};
            s.picture = {0, 0, win_w, win_h};
            s.custom = true;
            break;
        }
        case SingleScene::FileSelect: {
            // The file list at reading size: right of the middle in a wide window (the logo on its left), else at the
            // bottom (the logo above it).
            const float m = win_h * 0.04f;
            s.side = win_w >= win_h * 1.6f;
            const float ts = (s.side ? win_h * 0.80f : win_h * 0.66f) / 192.0f;
            const float tw = 256.0f * ts, th = 192.0f * ts;
            s.views.bottom = {s.side ? win_w - m - tw : (win_w - tw) * 0.5f, s.side ? (win_h - th) * 0.5f : win_h - m - th,
                              tw, th};
            s.views.bottom_shown = true;
            // (where the logo goes: the rest, less a margin)
            s.views.top = s.side ? Rect{m, m, s.views.bottom.x - 2 * m, win_h - 2 * m}
                                 : Rect{m, m, win_w - 2 * m, s.views.bottom.y - 2 * m};
            s.views.top_shown = false;
            s.picture = {0, 0, win_w, win_h};
            s.custom = true;
            break;
        }
        case SingleScene::OneCamera: {
            // LinkFarore's place_one_camera: the one picture (the 3D, `w` x 192, the wide texture: the seam camera fills
            // it, ntr/seam_camera.h ffcc_seam_narrow_x) covering the window, the window's height first, its width if the
            // picture is narrower; each screen where it is in that view. views.bottom takes the touches on the scene: a
            // touch on what is seen lands on its DS point. The touch screen's HUD is over the whole height (his
            // draw_hud: the field's size, its pieces at the wide picture's edges), at `hud` (OneCameraHud).
            const float w = 256.0f + 2.0f * float(wide_extra);
            float sc = std::max(0.0f, win_h / 192.0f);
            if (w * sc < win_w) sc = win_w / w;
            s.picture = {(win_w - w * sc) / 2, (win_h - 192.0f * sc) / 2, w * sc, 192.0f * sc};
            if (sc <= 0) break;
            // (the HUD inside the window: a picture wider than the window, 21:9 on a 20:9 phone, loses a little at its
            // sides, but the hearts, the item, Menu and Items stay whole, at the window's top and bottom corners)
            const float hs = std::min(win_h, win_w * 192.0f / w) / 192.0f;
            s.hud = {(win_w - w * hs) / 2, (win_h - 192.0f * hs) / 2, w * hs, 192.0f * hs};
            const SeamView& sv = seam_view();
            s.views.top = seam_screen_rect(s.picture, w, sv, 0);
            s.views.bottom = seam_screen_rect(s.picture, w, sv, 1);
            s.views.top_shown = s.views.bottom_shown = true;
            s.custom = true;
            break;
        }
        case SingleScene::Shop:  // (nothing shown whole: MovedPieces take the presses)
            s.picture = {0, 0, win_w, win_h};
            s.custom = true;
            break;
        case SingleScene::Peek:
            s.views = compute_views(win_w, win_h, Layout::Top, false, wide_extra, wide_layer);
            s.picture = s.views.top;
            break;
        case SingleScene::Stitched:
        case SingleScene::TitleJoined:
            s.views = compute_views(win_w, win_h, Layout::Both, false, wide_extra, 2);
            s.picture = {s.views.top.x, s.views.top.y, std::max(s.views.top.w, s.views.bottom.w),
                         s.views.top.h + s.views.bottom.h};
            // (TitleJoined letters nothing of its own: both screens are shown whole, so the game's banner --
            // "Touch the screen!" and the copyright, in DS pixels or as HD text -- is already there. Lettering
            // ours over it doubled both. Title, whose touch screen is unseen, still needs its words.)
            break;
        case SingleScene::Title: {
            // The top screen (the logo over its sky; with two-screen 3D its wide picture) covering the window, as
            // LinkFarore's title view does; the touch screen, unseen, covering it the same way, for taps. The prompt
            // under the logo, the copyright line at the bottom (his draw_title_words: 0.735 and 0.885 of the height).
            // (Covering when the shapes are near: a wide picture in a 16:9 window. A 4:3 picture in a wide window would
            // lose a quarter of its height, the logo with it: it is fitted to the height instead.)
            const float w = 256.0f + 2.0f * float(wide_extra);
            const float shape = win_h > 0 ? (win_w / win_h) / (w / 192.0f) : 1.0f;
            const float sc = shape > 1.0f / 1.2f && shape < 1.2f ? std::max(win_w / w, win_h / 192.0f)
                                                               : std::min(win_w / w, win_h / 192.0f);
            Views& v = s.views;
            v.top_shown = v.bottom_shown = true;
            v.top = {(win_w - w * sc) / 2, (win_h - 192.0f * sc) / 2, w * sc, 192.0f * sc};
            v.bottom = v.top;
            s.picture = {0, 0, win_w, win_h};
            s.touch_unseen = true;
            s.title_words = true;
            s.words_y = win_h * 0.735f;
            s.copyright_y = win_h * 0.885f;
            break;
        }
        case SingleScene::Map: {
            // The map at full height on the left (at least a quarter of the width left for the column); the 3D framed
            // in the column to its right, centred.
            const float sc = std::max(0.0f, std::min(win_h / 192.0f, 0.75f * win_w / touch_w));
            const float mw = touch_w * sc, mh = 192.0f * sc;
            Views& v = s.views;
            v.bottom_shown = v.top_shown = true;
            v.bottom = {0, (win_h - mh) / 2, mw, mh};
            const float col = win_w - mw, gap = std::min(col, win_h) * 0.06f;
            const float cs = std::max(0.0f, std::min((col - 2 * gap) / top_w, (win_h - 2 * gap) / 192.0f));
            const float tw = top_w * cs, th = 192.0f * cs;
            v.top = {mw + (col - tw) / 2, (win_h - th) / 2, tw, th};
            s.picture = {0, 0, win_w, win_h};
            s.framed = true;
            break;
        }
        case SingleScene::Panels: {
            // The other screen on the left, the touch screen on the right, each as large as fits, a small gap between.
            const float gap = win_h * 0.03f;
            const float sc = std::max(0.0f, std::min((win_w - 3 * gap) / (top_w + touch_w), (win_h - 2 * gap) / 192.0f));
            const float h = 192.0f * sc, lw = top_w * sc, rw = touch_w * sc;
            const float x = (win_w - lw - rw - gap) / 2, y = (win_h - h) / 2;
            Views& v = s.views;
            v.top_shown = v.bottom_shown = true;
            v.top = {x, y, lw, h};
            v.bottom = {x + lw + gap, y, rw, h};
            s.picture = {x, y, lw + gap + rw, h};
            s.framed = true;
            break;
        }
    }
    return s;
}

// The message box over the field (his single.c): `w` x `h` DS pixels (its mirrored rows included), at the top of the
// picture, a little under reading size (0.8 of the picture's DS scale), at most 62% of its width, centred.
inline Rect place_message_box(const Rect& picture, int w, int h) {
    if (w <= 0 || h <= 0 || picture.h <= 0) return {};
    float s = picture.h / 192.0f * 0.8f;
    if (float(w) * s > picture.w * 0.62f) s = picture.w * 0.62f / float(w);
    return {picture.x + (picture.w - float(w) * s) / 2, picture.y + picture.h * 0.10f, float(w) * s, float(h) * s};
}

// The key hints beside the field's minimap (his single.c, draw_field_hud): "Map" and "Hide" ("Show" when it is off),
// stacked, `h` high, right-aligned just left of the minimap's top-left corner; with the minimap on the left (the train)
// left-aligned to its right. Off, they go into the picture's corner instead. Widths `w_map`, `w_hide`.
struct MiniHintRects {
    Rect map, hide;
};
inline MiniHintRects place_mini_hints(const SingleViews& s, bool mini_on, float w_map, float w_hide, float h) {
    MiniHintRects r;
    const Rect& m = s.mini;
    const Rect& p = s.picture;
    if (m.w <= 0 || p.h <= 0) return r;
    const float gap = h * 0.22f, wmax = std::max(w_map, w_hide), corner = p.h * 0.025f;
    const bool left = m.x + m.w / 2 < p.x + p.w / 2;
    float x;  // (the column's left edge, wmax wide)
    if (left) x = mini_on ? m.x + m.w + gap : p.x + corner;
    else x = mini_on ? m.x - gap - wmax : p.x + p.w - corner - wmax;
    const float a = left ? x : x + wmax - w_map, b = left ? x : x + wmax - w_hide;
    r.map = {a, m.y, w_map, h};
    r.hide = {b, m.y + h + gap, w_hide, h};
    return r;
}

// The key hints a click or a tap can press (his single_click's hit list): drawn by the game thread, read by the
// window's thread before a press goes to the touch screen.
enum class HintAction { None, Map, Hide };
struct HintHits {
    static constexpr int kMax = 8;
    Rect rect[kMax];
    HintAction action[kMax] = {};
    int count = 0;
    void clear() { count = 0; }
    void add(const Rect& r, HintAction a) {
        if (count < kMax && r.w > 0 && r.h > 0) rect[count] = r, action[count] = a, count++;
    }
    HintAction at(float x, float y) const {
        for (int i = count - 1; i >= 0; i--)
            if (rect[i].contains(x, y)) return action[i];
        return HintAction::None;
    }
};

// The Single minimap itself is a Map press: tapping the corner map swaps to it (the map peek), as the other layouts'
// minimap does. Only while it is on and shown this frame (its place is kept in dialogue and cutscenes, but nothing is
// drawn there to tap). Added before the Map / Hide pills, and HintHits::at takes the last added first, so a pill that
// overlaps the minimap still wins.
inline void add_single_map_hit(const SingleViews& s, bool mini_on, HintHits& hits) {
    if (mini_on && s.mini_shown) hits.add(s.mini, HintAction::Map);
}

// One finger's tap on a Map hit (the minimap, the Map pill, the peek's Back pill). The polled press in the frontends
// never sees a vehicle's fingers (the touch zones take them all), so a finger is offered here first, before the zones
// and the stylus. Only Map is claimed: Hide and everywhere else go on as they did. A drag past a fiftieth of the
// window's height is no tap, but the finger stays this one's until it lifts, so the game does not get its second half.
struct HintTap {
    // True: the finger is this tap's (it went down on a Map hit, and no other finger is already held).
    bool down(uint64_t id, float x, float y, const HintHits& hits) {
        if (active_ || hits.at(x, y) != HintAction::Map) return false;
        active_ = true, dragged_ = false, id_ = id, x0_ = x, y0_ = y;
        return true;
    }
    bool holds(uint64_t id) const { return active_ && id == id_; }
    void move(uint64_t id, float x, float y, float win_h) {
        if (holds(id) && std::hypot(x - x0_, y - y0_) > 0.02f * win_h) dragged_ = true;
    }
    // True: it was a tap (the lift counts too: a finger can lift far away with no move in between).
    bool up(uint64_t id, float x, float y, float win_h) {
        if (!holds(id)) return false;
        move(id, x, y, win_h);
        active_ = false;
        return !dragged_;
    }
    void cancel() { active_ = false; }

private:
    uint64_t id_ = 0;
    float x0_ = 0, y0_ = 0;
    bool active_ = false, dragged_ = false;
};

// Pieces of the touch screen drawn somewhere else (the menu board's corner buttons): a press on one is a press on its
// place on the touch screen (his g_moved, single_click).
struct MovedPieces {
    static constexpr int kMax = 12;
    struct Piece {
        int x0, y0, x1, y1;  // on the touch screen (DS pixels)
        Rect where;          // in the window
    };
    Piece piece[kMax] = {};
    int count = 0;
    void clear() { count = 0; }
    void add(int x0, int y0, int x1, int y1, const Rect& where) {
        if (count < kMax && x1 > x0 && y1 > y0 && where.w > 0 && where.h > 0) piece[count++] = {x0, y0, x1, y1, where};
    }
    bool to_ds(float x, float y, int& tx, int& ty) const {
        for (int i = 0; i < count; i++) {
            const Piece& p = piece[i];
            if (!p.where.contains(x, y)) continue;
            tx = std::clamp(p.x0 + int((x - p.where.x) / p.where.w * float(p.x1 - p.x0)), p.x0, p.x1 - 1);
            ty = std::clamp(p.y0 + int((y - p.where.y) / p.where.h * float(p.y1 - p.y0)), p.y0, p.y1 - 1);
            return true;
        }
        return false;
    }
};

// The "Two-screen scenes: One camera" setting is for boss fights: a fight the DS draws over both screens is one picture
// from one camera, whatever the Screen setting (Touch, Top or Single; Both keeps the DS's two screens, and so do two
// displays). Other two-screen scenes (cutscenes, the title) keep the Screen setting's view.
//
// A boss fight's course. Phantom Hourglass (ph_warp.cpp's course names, zeldaret-ph): the boss_ courses, not Crayk's
// lair (boss_pluck: the top screen is Crayk's own eyes, another camera; LinkFarore's single.c leaves it out too).
// Spirit Tracks (st_scenes.cpp, zeldaret-st Course.hpp SceneIndex_): the b_ scenes.
inline bool boss_course_ph(const char* course) {
    if (!course) return false;
    const std::string c = course;
    return c.rfind("boss_", 0) == 0 && c != "boss_pluck";
}
inline bool boss_course_st(const char* course) {
    return course && course[0] == 'b' && course[1] == '_' && course[2] != 0;
}

// Exact widescreen extra columns per side (clamped to 0..96 -> at most 448 px wide) for the window's aspect ratio,
// so OneCamera fills any aspect ratio > 4:3 (16:10, 16:9, 20:9, 21:9) with no black bars and pins the HUD to the
// four corners.
inline int one_camera_wide_extra(int win_w, int win_h) {
    if (win_w <= 0 || win_h <= 0 || int64_t(win_w) * 3 <= int64_t(win_h) * 4) return 0;
    const int extra = int(std::lround((192.0f * float(win_w) / float(win_h) - 256.0f) * 0.5f));
    return std::clamp(extra, 1, 96);
}

// Whether the one camera takes the window this frame. `boss_fight`: the game's test (in play, a boss course), `dual_3d`:
// 3D on both screens, `gpu`: a GPU renderer (layer renders), `both`: the Screen setting is Both, `two_displays`: a
// second display shows one screen, `halves`: the union said the halves are two cameras (UnionLatch), `wide`: the
// display/render aspect ratio is wider than 4:3 (wide_extra > 0 or aspect > 4/3).
inline bool one_camera_on(bool setting, bool boss_fight, bool dual_3d, bool gpu, bool both, bool two_displays,
                          bool halves, bool wide = true) {
    return setting && boss_fight && dual_3d && gpu && !both && !two_displays && !halves && wide;
}

// Phantom Hourglass's union (ntr/seam_union.h): when its fit says a few times in a row that the halves are not one
// camera (`bad`, ffcc_union_bad), the two halves are shown - until the course changes, play begins again (a boss's
// opening cutscene shows him from another camera on the top screen, and once the fight is in play the halves are one
// camera again), or a subsequent good fit (`good`, ffcc_union_good) re-arms it mid-fight. `update` returns true while
// the halves are shown; it sets `bad` back to 0 when it starts over.
struct UnionLatch {
    std::string course;
    bool off = false, was_play = false;
    bool update(const std::string& here, bool play, int good, int& bad) {
        if (here != course) course = here, off = false, bad = 0;
        if (play && !was_play) off = false, bad = 0;
        was_play = play;
        if (off && good > 0) off = false, bad = 0;
        if (bad > 3) off = true;
        return off;
    }
};

// The one-camera scene's HUD (LinkFarore's draw_hud and single_touch): the touch screen's 2D (engine A's, as wide as the
// picture, its HUD's pieces at the edges) drawn at the field's size over the window, `where` (SingleViews::hud). A
// touch on one of its pixels (or a DS pixel or two from one: a finger) is a touch on that piece; anywhere else it is a
// touch on the scene (views.bottom). `moves`: the HUD's pieces moved out to the edges (Frame::hud_move), so a touch on
// one is on its DS place.
struct OneCameraHud {
    Rect where;
    int width = 0;                  // DS pixels (256 + 2 * extra); 0: none
    std::vector<uint8_t> opaque;    // width x 192: 1 where the HUD has a pixel
    std::array<HudMove, 32> moves{};
    int moves_count = 0;
    void clear() { width = 0, moves_count = 0; }
    bool to_ds(float x, float y, int& tx, int& ty) const {
        if (width < 256 || where.w <= 0 || where.h <= 0 || !where.contains(x, y) ||
            opaque.size() < size_t(width) * 192u)
            return false;
        const int X = int((x - where.x) / where.w * float(width)), Y = int((y - where.y) / where.h * 192.0f);
        bool hit = false;
        for (int dy = -2; dy <= 2 && !hit; dy++)
            for (int dx = -2; dx <= 2 && !hit; dx++) {
                const int px = X + dx, py = Y + dy;
                hit = px >= 0 && py >= 0 && px < width && py < 192 && opaque[size_t(py) * size_t(width) + size_t(px)];
            }
        if (!hit) return false;
        ntr::to_ds(where, (width - 256) / 2, x, y, tx, ty, moves.data(), moves_count);
        return true;
    }
};

// The shop monitor's frame (his ledger_geo): designed at 1280 x 720 units, scaled to fit the window and centred.
struct ShopGeo {
    float u = 0, ox = 0, oy = 0;
    Rect at(float x, float y, float w, float h) const { return {ox + x * u, oy + y * u, w * u, h * u}; }
};
inline ShopGeo shop_geo(float win_w, float win_h) {
    ShopGeo g;
    g.u = std::max(0.0f, std::min(win_h / 720.0f, win_w / 1280.0f));
    g.ox = (win_w - 1280.0f * g.u) * 0.5f, g.oy = (win_h - 720.0f * g.u) * 0.5f;
    return g;
}
// The wares' rows: from 132 to 592 units, at most 92 each.
inline float shop_row_height(int wares) { return wares > 0 ? std::min(92.0f, (592.0f - 132.0f) / float(wares)) : 80.0f; }
// A picture `w` x `h` (its own pixels) in `box`: as large as the box allows, kept to its shape, in the middle. None
// when either has no size. The shop's rupee goes in the place its green mark had, so the numbers do not move.
inline Rect fit_picture(const Rect& box, float w, float h) {
    if (box.w <= 0 || box.h <= 0 || w <= 0 || h <= 0) return {};
    const float sc = std::min(box.w / w, box.h / h);
    return {box.x + (box.w - w * sc) * 0.5f, box.y + (box.h - h * sc) * 0.5f, w * sc, h * sc};
}

}  // namespace ntr
