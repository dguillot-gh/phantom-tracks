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
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "layout.hpp"
#include "minimap.hpp"
#include "obj_rect.hpp"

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
    Catch,      // Phantom Hourglass's fishing, a fish held up: the touch screen's view alone over the window (FishView)
    Opening,    // Phantom Hourglass's opening at sea (two shots that do not continue each other): the touch screen's alone
                // over the window, seen from a little further off (single_fixed_view)
    Eye,        // Crayk's fight: the arena (the touch screen) over the window, what he sees (the top screen) in a round
                // glass at the right edge (`mini`)
    EyeIntro,   // ...his entrance, which the top screen's camera shows: that screen alone over the window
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
    bool fish_catch = false;  // Phantom Hourglass's fishing: Link is shown on the deck (FishView)
    bool opening = false;     // Phantom Hourglass's opening at sea, before the title (a GL renderer)
    int eye = 0;              // Crayk's lair: 1 his entrance, 2 the fight (EyeScene), 0 not there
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
    if (f.dual_3d && f.fish_catch) return SingleScene::Catch;
    if (f.dual_3d && f.opening) return SingleScene::Opening;
    if (f.dual_3d && f.eye) return f.eye == 1 ? SingleScene::EyeIntro : SingleScene::Eye;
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
        case SingleScene::Catch: return "catch";
        case SingleScene::OneCamera: return "one camera";
        case SingleScene::Opening: return "opening";
        case SingleScene::Eye: return "eye";
        case SingleScene::EyeIntro: return "eye (entrance)";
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

// A part of a DS screen (`w` x `h` DS pixels from x0, y0) drawn at x, y, `scale` window pixels to a DS pixel: where the
// whole 256 x 192 would be, for its HD text, and the part drawn, which the text is kept to.
struct CutScreen {
    Rect screen, shown;
};
inline CutScreen cut_screen_place(float x, float y, float scale, int x0, int y0, int w, int h) {
    return {{x - float(x0) * scale, y - float(y0) * scale, 256.0f * scale, 192.0f * scale},
            {x, y, float(w) * scale, float(h) * scale}};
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
// The framing fitted to the scene (LinkFarore's single.c, single_compose, "fitted to the scene"; the Single layout,
// Phantom Hourglass): from the touch screen's bottom edge up to how high the top screen's picture reaches in this camera
// (ntr/seam_union.h, ffcc_union_ytop), the highest of the last two seconds, so the view does not pump with a boss that
// comes and goes; it widens within a second and closes in slowly. Set by the game thread, read by both (a press on the
// scene goes through the framing it was drawn with, or a frame's easing from it).
inline std::atomic<uint64_t>& seam_fitted() {
    static std::atomic<uint64_t> v{0};  // (s and cy as 20.12, the high and the low half; 0: none)
    return v;
}
inline SeamView seam_view_now() {
    SeamView v = seam_view();
    if (const uint64_t f = seam_fitted().load(std::memory_order_relaxed)) {
        v.s = float(uint32_t(f >> 32)) / 4096.0f;
        v.cy = float(uint32_t(f)) / 4096.0f;
    }
    return v;
}
class SeamFit {
public:
    void frame(float reach) {
        reach_[at_++ % kFrames] = reach;
        float top = 0;
        for (int i = 0; i < kFrames && i < at_; i++) top = std::max(top, reach_[i]);
        top = std::clamp(top + 0.10f, 1.6f, 6.0f);
        const float s = (top + 1) * 0.5f, cy = (top - 1) * 0.5f, k = s > s_ ? 0.06f : 0.015f;
        s_ += (s - s_) * k, cy_ += (cy - cy_) * k;
        seam_fitted() = uint64_t(uint32_t(s_ * 4096.0f + 0.5f)) << 32 | uint32_t(cy_ * 4096.0f + 0.5f);
    }
    void reset() {
        if (at_ == 0) return;
        at_ = 0, s_ = SeamView{}.s, cy_ = SeamView{}.cy;
        seam_fitted() = 0;
    }

private:
    static constexpr int kFrames = 120;
    float reach_[kFrames] = {};
    int at_ = 0;
    float s_ = SeamView{}.s, cy_ = SeamView{}.cy;
};
// The scenes shown from one screen's camera alone, a little further off so that a window that is wide does not cut what
// the DS screen showed (LinkFarore's single.c, g_3d_zoom): the opening at sea 1.35 times. The title: the same camera, twice
// as wide and moved up to the join of the two screens (as his Spirit Tracks' title), so Link on the bow and the sky over
// him, the logo in it, are one picture. False: `scene` is not one of them.
inline bool single_fixed_view(SingleScene scene, SeamView& v) {
    if (scene == SingleScene::Opening) return v.s = 1.35f, v.cy = 0.0f, v.k = 1, true;
    if (scene == SingleScene::Title) return v.s = 2.0f, v.cy = 1.0f, v.k = 1, true;
    return false;
}
// Spirit Tracks' opening and title (its logo is in the 3D): the upper screen's camera, further off and lower, so that the
// lower screen's scene is in the picture too (LinkFarore's seam camera there: 1.5 times, one half screen down).
constexpr SeamView kTitleViewST{1.5f, 1.0f, 0};
// ...and once the logo is up, that camera's own middle from further off (his: 2.2 times).
constexpr SeamView kTitleLogoViewST{2.2f, 0.0f, 0};
// From the opening's view to the title's once its logo is up, eased (his: 6 % of the way a frame).
struct TitleEase {
    TitleEase(const SeamView& opening, const SeamView& title) : from_(opening), to_(title) {}
    void frame(bool logo) {
        k_ += ((logo ? 1.0f : 0.0f) - k_) * 0.06f;
        if (k_ < 0.002f) k_ = 0;
        if (k_ > 0.998f) k_ = 1;
    }
    void reset() { k_ = 0; }
    // (`far`: the title that many times further off still, cover_title)
    SeamView view(float far = 1.0f) const {
        SeamView v = from_;
        v.s += (to_.s * far - v.s) * k_, v.cy += (to_.cy - v.cy) * k_;
        return v;
    }

private:
    SeamView from_, to_;
    float k_ = 0;
};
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

// The scenes drawn as the DS's own 256 across, in widescreen too (the menu board, the file select): what goes on the
// screens there - words, the pointer - and the touches on them have no wide sides, and nothing is moved out to them.
constexpr bool plain_screens(SingleScene s) { return s == SingleScene::Board || s == SingleScene::FileSelect; }

struct SingleViews {
    SingleScene scene = SingleScene::Field;
    Views views;          // .bottom: the touch screen; .top: the other screen when shown whole
    Rect picture;         // the main picture (Field: the touch screen; else all the panes together)
    Rect mini;            // Field: the minimap's place (the top screen's map), when mini_shown
    Rect mini_home;       // ...and the scene's own place for it, also when the player put it elsewhere
    bool mini_shown = false;
    bool mini_under_item = false;  // ...it is under the equipped item (UnderItem): its key hints may go beside the item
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
                                        bool map_allowed = true, bool at_sea = false, bool map_left = false,
                                        bool stretch = false) {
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
            s.views = compute_views(win_w, win_h, Layout::Bottom, stretch, wide_extra, wide_layer);
            s.picture = s.views.bottom;
            if (s.picture.h > 0) {  // (its place even when it is not shown: the key hints go beside it)
                const Rect& p = s.picture;
                const float h = p.h * kSingleMapHeight, w = h * kSingleMapAspect, m = p.h * 0.025f;
                s.mini = {map_left ? p.x + m : p.x + p.w - w - m, p.y + p.h * (at_sea ? 0.035f : 0.185f), w, h};
                s.mini_home = s.mini;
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
            // (never wider than the window: a phone held upright)
            const float ts = std::min((s.side ? win_h * 0.80f : win_h * 0.66f) / 192.0f, win_w / 256.0f);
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
            const SeamView sv = seam_view_now();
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
        case SingleScene::Peek: {
            // (his big map, single.c minimap(big): 80% of the height, in the middle, over the darkened scene, which
            // goes on under it)
            s.views = compute_views(win_w, win_h, Layout::Bottom, stretch, wide_extra, wide_layer);
            s.picture = s.views.bottom;
            const float h = std::max(0.0f, std::min(win_h * 0.80f, win_w * 0.94f / kSingleMapAspect));
            const float w = h * kSingleMapAspect;
            // (a phone held upright: over the picture, which is at the window's top with the phone's buttons under it)
            const bool tall = win_h > win_w * 1.25f;  // (as compute_views)
            const float y = tall ? s.picture.y + s.picture.h * 0.5f : win_h * 0.5f;
            s.mini = {(win_w - w) * 0.5f, std::max(0.0f, y - h * 0.5f), w, h};
            s.mini_shown = true;
            break;
        }
        case SingleScene::Catch: {
            // (the window's height, the sides beyond it cut off; never the middle 256 pixels)
            const float w = 256.0f + 2.0f * float(wide_extra);
            const float sc = std::max(0.0f, std::min(win_h / 192.0f, win_w / 256.0f));
            s.views.bottom_shown = true;
            s.views.bottom = {(win_w - w * sc) / 2, (win_h - 192.0f * sc) / 2, w * sc, 192.0f * sc};
            s.picture = s.views.bottom;
            break;
        }
        case SingleScene::Opening:
        case SingleScene::Eye:
        case SingleScene::EyeIntro: {
            // (one screen's wide picture covering the window; in the fight the touch screen's whole height, its HUD in it)
            const float w = 256.0f + 2.0f * float(wide_extra);
            const float fit = win_h / 192.0f, cover = std::max(fit, win_w / w);
            const float sc = std::max(0.0f, scene == SingleScene::Eye ? std::min(fit, win_w / 256.0f) : cover);
            const Rect r{(win_w - w * sc) / 2, (win_h - 192.0f * sc) / 2, w * sc, 192.0f * sc};
            s.views.bottom = r, s.views.bottom_shown = true;
            if (scene == SingleScene::EyeIntro) s.views.top = r, s.views.top_shown = true, s.touch_unseen = true;
            s.picture = r;
            if (scene == SingleScene::Eye) {  // (under the item icon and its "Put Away": his single.c)
                const float d = win_h * 0.40f;
                s.mini = {std::min(win_w, r.x + r.w) - d - win_h * 0.035f, win_h * 0.36f, d, d};
            }
            break;
        }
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
            // in the column to its right, near the top (his single.c: 0.025 of the height at its sides, 0.04 over it).
            const float sc = std::max(0.0f, std::min(win_h / 192.0f, 0.75f * win_w / touch_w));
            const float mw = touch_w * sc, mh = 192.0f * sc;
            Views& v = s.views;
            v.bottom_shown = v.top_shown = true;
            v.bottom = {0, (win_h - mh) / 2, mw, mh};
            const float col = win_w - mw, gap = std::min(col * 0.06f, win_h * 0.025f);
            const float cs = std::max(0.0f, std::min((col - 2 * gap) / 256.0f, (win_h - 2 * gap) / 192.0f));
            const float tw = 256.0f * cs, th = 192.0f * cs;  // (the DS's own 256 pixels, so it is as tall as it can be)
            v.top = {mw + (col - tw) / 2, std::min(win_h * 0.04f, (win_h - th) / 2), tw, th};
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

// How strongly the corner map shows (his single.c, single_compose: g_mini_fade): it lets Link be seen when he is under it
// (or what the action prompt points at), and is out of the way while the player aims or answers over it; each eased.
class MiniMapFade {
public:
    enum Over { Clear, Under, Aside };
    static constexpr float kFull = 235.0f / 256.0f, kUnder = 0.18f, kEase = 0.18f;
    float frame(Over over) {
        const float k = frame(over == Aside ? 0.0f : over == Under ? kUnder : 1.0f);
        aside_ = over == Aside;
        return k;
    }
    float frame(float want) {  // (0..1: as strongly as this; a faint map is still the map's to press)
        aside_ = false;
        now_ += (want - now_) * kEase;
        if (std::abs(want - now_) < 0.01f) now_ = want;
        return now_ * kFull;
    }
    float now() const { return now_ * kFull; }
    float shown() const { return now_; }  // (0..1, for what goes with the map: its key hints)
    bool aside() const { return aside_; }  // out of the way: a press where it was is the aim's or the answer's, not the map's
    // Whether the window point (x, y), a thing on the scene, is hidden by the map at `mini` (`unit` the window's height;
    // `above`, `below`: how far over and under the map it still counts, in its own reach).
    static bool hides(const Rect& mini, float unit, float x, float y, float above, float below) {
        const float m = unit * 0.06f;
        return x > mini.x - m && x < mini.x + mini.w + m && y > mini.y - m * above && y < mini.y + mini.h + m * below;
    }

private:
    float now_ = 1.0f;
    bool aside_ = false;
};

// Whether a text box the game shows on the touch screen (a place's or a boss's name, an answer; `boxes` in DS pixels,
// `picture` that screen's place in the window, `extra` its widescreen DS pixels a side) reaches the corner map or its
// key hints: they step aside for the words. Narrow boxes (a number on a button) are left alone.
template <class Box>
inline bool text_over_map(const SingleViews& s, const Rect& picture, float extra, const std::vector<Box>& boxes) {
    if (!s.mini_shown || s.mini.w <= 0 || picture.w <= 0 || picture.h <= 0) return false;
    const float px = picture.w / (256.0f + 2.0f * extra), py = picture.h / 192.0f;
    const float hints = s.picture.h * 0.20f, rim = 12.0f;  // (the hints' column beside the map; the name's ribbon past its text)
    const bool left = s.mini.x + s.mini.w / 2 < s.picture.x + s.picture.w / 2;
    const float x0 = s.mini.x - (left ? 0 : hints), x1 = s.mini.x + s.mini.w + (left ? hints : 0);
    for (const Box& b : boxes) {
        if (b.x1 - b.x0 < 40.0f) continue;
        const float bx0 = picture.x + (b.x0 - rim + extra) * px, bx1 = picture.x + (b.x1 + rim + extra) * px;
        const float by0 = picture.y + b.y0 * py, by1 = picture.y + b.y1 * py;
        if (bx1 > x0 && bx0 < x1 && by1 > s.mini.y && by0 < s.mini.y + s.mini.h) return true;
    }
    return false;
}

// The title from one camera (single_fixed_view) in a window narrower than 4:3, square or tall: its picture covers the
// window's height too, with no black over and under it, and is seen from further off where the logo would not fit the
// width any more. Returns how many times further (TitleEase::view); 1, and nothing changed, in a wider window.
inline float cover_title(SingleViews& s, float win_w, float win_h) {
    if (s.scene != SingleScene::Title || win_w <= 0 || win_h <= 0) return 1.0f;
    const float zoom = (win_h / 192.0f) / (win_w / 256.0f);  // (covering, against fitting the width)
    if (zoom <= 1.0f) return 1.0f;
    const float w = 256.0f * win_h / 192.0f;
    s.views.top = s.views.bottom = {(win_w - w) / 2, 0, w, win_h};
    return std::max(1.0f, zoom / 1.6f);
}

// The message box over the field (his single.c): `w` x `h` DS pixels (its mirrored rows included), at the top of the
// picture, a little under reading size (0.8 of the picture's DS scale), at most 62% of its width, centred.
inline Rect place_message_box(const Rect& picture, int w, int h) {
    if (w <= 0 || h <= 0 || picture.h <= 0) return {};
    float s = picture.h / 192.0f * 0.8f;
    if (float(w) * s > picture.w * 0.62f) s = picture.w * 0.62f / float(w);
    return {picture.x + (picture.w - float(w) * s) / 2, picture.y + picture.h * 0.10f, float(w) * s, float(h) * s};
}

// The place and size the player gave the minimap (minimap.hpp, PlacedMap), the field's only: the map peek's big map and
// the round view of Crayk's fight are in `mini` too, and stay where their scene has them.
inline void place_single_minimap(SingleViews& s, const MapPlace& place, float win_w, float win_h) {
    if (s.scene == SingleScene::Field) s.mini = PlacedMap::rect(place, s.mini, win_w, win_h, kSingleMapAspect);
}

// The key hints beside the field's minimap (his single.c, draw_field_hud): "Map" and "Hide" ("Show" when it is off),
// stacked, `h` high, right-aligned just left of the minimap's top-left corner; with the minimap on the left (the train)
// left-aligned to its right. Off, they go into the picture's corner instead. Widths `w_map`, `w_hide`.
// Off, they are in the corner of the minimap's own place, wherever it was dragged to: that corner is clear of the ship's
// and the train's levers.
// `item`: the equipped item in the top right corner as shown (CornerItem), empty with none there. Off, the hints are
// just under it; beside a shown minimap they go under it only if they would be on it.
struct MiniHintRects {
    Rect map, hide;
};

struct CornerBox {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
// The equipped item in the touch screen's top right corner on foot, both games, from the screen's sprites: its icon in its
// frame, the ammunition's number, and while the item is out the bigger icon with "Put Away" under it. They are the
// sprites that touch one another from the top edge down, in the corner; other sprites there are not of it.
inline bool corner_item_box(const std::vector<ObjRect>& objs, CornerBox& out) {
    constexpr float kLeft = 192.0f, kDown = 90.0f, kGap = 4.0f, kLeast = 24.0f;  // (kLeast: a row of hearts is lower)
    std::vector<const ObjRect*> left;
    for (const ObjRect& o : objs)
        if (o.mode == 0 && o.x0 >= kLeft && o.y1 <= kDown && o.w() <= 32 && o.h() <= 32) left.push_back(&o);
    bool any = false;
    CornerBox b{};
    for (bool grew = true; grew;) {
        grew = false;
        for (const ObjRect*& o : left) {
            if (!o) continue;
            if (any ? o->x0 > b.x1 + kGap || o->x1 < b.x0 - kGap || o->y0 > b.y1 + kGap || o->y1 < b.y0 - kGap
                    : o->y0 > 4.0f || o->x1 < 240.0f)
                continue;
            if (any) b = {std::min(b.x0, o->x0), std::min(b.y0, o->y0), std::max(b.x1, o->x1), std::max(b.y1, o->y1)};
            else b = {o->x0, o->y0, o->x1, o->y1};
            any = grew = true, o = nullptr;
        }
    }
    if (!any || b.y1 < kLeast) return false;
    out = {b.x0, std::max(b.y0, 0.0f), std::min(b.x1, 256.0f), b.y1};
    return true;
}

// ... held steady for what is placed under it: it grows at once, and is smaller or gone only after kHold game frames
// (the icon bobs while the item is out). DS pixels.
class CornerItem {
public:
    static constexpr int kHold = 30;
    void reset() { *this = {}; }
    void frame(const std::vector<ObjRect>& objs) {
        CornerBox b{};
        const bool now = corner_item_box(objs, b);
        if (now && (!on_ || b.y1 >= box_.y1)) {
            box_ = b, on_ = true, count_ = 0, next_on_ = false;
            return;
        }
        if (!on_) return;
        if (now && (!next_on_ || b.y1 > next_.y1)) next_ = b, next_on_ = true;
        if (++count_ < kHold) return;
        box_ = next_, on_ = next_on_, count_ = 0, next_on_ = false;
    }
    bool on() const { return on_; }
    // Where it is in the window: `screen` the touch screen's place, `extra` its widescreen DS pixels a side, `moves` the
    // HUD pieces moved out to the edges. Empty: no item.
    Rect rect(const Rect& screen, int extra, const HudMove* moves = nullptr, int count = 0) const {
        if (!on_ || screen.w <= 0) return {};
        const float px = screen.w / (256.0f + 2.0f * float(extra)), py = screen.h / 192.0f;
        const int cx = int((box_.x0 + box_.x1) / 2), cy = int((box_.y0 + box_.y1) / 2);
        const float dx = float(move_hud_x(cx, cy, moves, count) - cx + extra);
        return {screen.x + (box_.x0 + dx) * px, screen.y + box_.y0 * py, (box_.x1 - box_.x0) * px, (box_.y1 - box_.y0) * py};
    }

private:
    CornerBox box_{}, next_{};
    bool on_ = false, next_on_ = false;
    int count_ = 0;
};

// Spirit Tracks: the minimap's own place in the field is moved down just under the equipped item's picture, its count and
// "Put Away" (`item`, from CornerItem; empty: the place stays), and slides there as the item is taken out or put away.
// `pads`: the phone's own buttons as shown (window pixels). Where they would be on it down there it goes to the left of the
// item instead, clear of them, if there is room. Not for a minimap the player put elsewhere.
class UnderItem {
public:
    static constexpr float kEase = 0.35f;  // (of the way, a game frame)
    void reset() { *this = {}; }
    void place(SingleViews& s, const Rect& item, const std::vector<Rect>& pads, bool game_frame) {
        const Rect& p = s.picture;
        if (s.scene != SingleScene::Field || s.mini.w <= 0 || p.h <= 0) return reset();
        bool under = false;
        const Rect to = target(s, item, pads, under);
        const float dx = (to.x - s.mini.x) / p.h, dy = (to.y - s.mini.y) / p.h;
        if (!s.mini_shown || !seen_) dx_ = dx, dy_ = dy;  // (not seen to slide when it comes back)
        else if (game_frame) dx_ = ease(dx_, dx), dy_ = ease(dy_, dy);
        seen_ = s.mini_shown;
        s.mini.x += dx_ * p.h, s.mini.y += dy_ * p.h;
        s.mini_under_item = under;
    }

private:
    static float ease(float from, float to) { return std::abs(to - from) < 0.002f ? to : from + (to - from) * kEase; }
    static bool meet(const Rect& a, const Rect& b) {
        return a.w > 0 && b.w > 0 && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
    }
    static Rect target(const SingleViews& s, const Rect& item, const std::vector<Rect>& pads, bool& under) {
        const Rect &own = s.mini, &p = s.picture;
        const float gap = p.h * 0.015f;
        if (item.w <= 0 || !meet(own, {item.x, item.y, item.w, item.h + gap})) return own;
        Rect down = own;
        down.y = std::min(item.y + item.h + gap, p.y + p.h - own.h - gap);
        const auto on_pad = [&](const Rect& r) -> const Rect* {
            for (const Rect& b : pads)
                if (meet(r, b)) return &b;
            return nullptr;
        };
        if (on_pad(down)) {
            Rect beside = own;
            beside.x = item.x - gap - own.w;
            for (size_t i = 0; i <= pads.size(); i++) {
                const Rect* const b = on_pad(beside);
                if (!b && beside.x + beside.w / 2 > p.x + p.w / 2) return beside;
                if (!b) break;
                beside.x = b->x - gap - own.w;
            }
        }
        under = true;
        return down;
    }

    float dx_ = 0, dy_ = 0;
    bool seen_ = false;
};

inline MiniHintRects place_mini_hints(const SingleViews& s, bool mini_on, float w_map, float w_hide, float h,
                                      const Rect& item = {}) {
    MiniHintRects r;
    const Rect& m = mini_on || s.mini_home.w <= 0 ? s.mini : s.mini_home;
    const Rect& p = s.picture;
    if (m.w <= 0 || p.h <= 0) return r;
    const float gap = h * 0.22f, wmax = std::max(w_map, w_hide), corner = p.h * 0.025f;
    const bool left = m.x + m.w / 2 < p.x + p.w / 2;
    float x;  // (the column's left edge, wmax wide)
    if (left) x = mini_on ? m.x + m.w + gap : p.x + corner;
    else x = mini_on ? m.x - gap - wmax : p.x + p.w - corner - wmax;
    // (Moved down under the item: over the minimap, beside the item, once there is room; before that left of it, as high as
    // without an item. Lower they are on Link in a 4:3 window.)
    float y = mini_on && !left && s.mini_under_item ? s.mini_home.y : m.y;
    const float over = m.y - 2 * (h + gap);
    const bool beside_item = mini_on && !left && s.mini_under_item && item.w > 0 && over >= s.mini_home.y;
    if (beside_item) x = item.x - gap - wmax, y = over;
    const float a = left ? x : x + wmax - w_map, b = left ? x : x + wmax - w_hide;
    if (!beside_item && item.w > 0 && item.h > 0) {
        const bool on_it = x < item.x + item.w && item.x < x + wmax && y < item.y + item.h && item.y < y + 2 * h + gap;
        if (on_it || (!mini_on && !left)) y = item.y + item.h + gap;
    }
    r.map = {a, y, w_map, h};
    r.hide = {b, y + h + gap, w_hide, h};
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

// A hint with a choice at each end ("< 1F stairs lead to B4 >", the temple hall's floors), any layout: a press on its
// left half is the one before (-1), on its right half the next (1), elsewhere none (0). A finger's room above and below.
inline int choice_pill_at(const Rect& pill, float x, float y) {
    if (pill.w <= 0 || pill.h <= 0) return 0;
    const float room = pill.h * 0.4f;
    if (!Rect{pill.x, pill.y - room, pill.w, pill.h + 2 * room}.contains(x, y)) return 0;
    return x < pill.x + pill.w / 2 ? -1 : 1;
}

// Whether a round button of the phone's (its middle and reach, window pixels) lies over the game's own list there.
inline bool button_over(const Rect& list, float x, float y, float reach) {
    if (list.w <= 0 || list.h <= 0) return false;
    const float dx = x - std::clamp(x, list.x, list.x + list.w), dy = y - std::clamp(y, list.y, list.y + list.h);
    return dx * dx + dy * dy < reach * reach;
}

// The Single minimap itself is a Map press: tapping the corner map swaps to it (the map peek), as the other layouts'
// minimap does. Only while it is on and shown this frame (its place is kept in dialogue and cutscenes, but nothing
// is drawn there to tap), nor while it is `aside` (MiniMapFade: the tap is the aim's or the answer's). Added before
// the Map / Hide pills, and HintHits::at takes the last added first, so a pill that overlaps the minimap still wins.
inline void add_single_map_hit(const SingleViews& s, bool mini_on, HintHits& hits, bool aside = false) {
    if (mini_on && s.mini_shown && !aside) hits.add(s.mini, HintAction::Map);
}

// The big map's "Back" (`bw` x `bh`), in its top right corner; on a phone held upright in its bottom right one: the
// phone's FPS counter (FpsBadge.java, which takes the finger) starts over the top one there.
inline Rect peek_back_rect(const Rect& map, float win_w, float win_h, float bw, float bh, float margin) {
    const bool tall = win_h > win_w * 1.25f;  // (as compute_views)
    return {map.x + map.w - bw - margin, tall ? map.y + map.h - bh - margin : map.y + margin, bw, bh};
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
// displays). Other two-screen scenes (cutscenes, the title) keep the Screen setting's view - but in the Single layout,
// where every two-screen scene in play whose halves are one camera is one picture, as LinkFarore's (`single_scene`).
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

// Phantom Hourglass's fishing in the Single layout: the game draws one view over both screens (the sea, the fish and
// the gauge on the top one, the rod, Link and the deck on the touch screen), so the two joined, each drawn wider, are
// one picture of the window's shape. The columns to add at each side for that (`wide`: the Widescreen setting; without
// it 4:3 at most).
inline int fishing_wide_extra(int win_w, int win_h, bool wide) {
    if (win_w <= 0 || win_h <= 0) return 0;
    const int extra = int(std::lround((384.0f * float(win_w) / float(win_h) - 256.0f) * 0.5f));
    return std::clamp(extra, 0, wide ? 352 : 128);
}
// The columns to add at each side in the Single layout for `scene` to fill the window at any shape (LinkFarore's
// single.c, single_compose: the 3D's width wanted for each scene, g_3d_ext_override): the two halves joined are drawn
// wider than a one-view scene, whose height is one screen's. The same width for every one-view scene, so going from one
// to another (the field to a boss fight in one camera) changes nothing in the renderer. `wide`: the Widescreen setting;
// without it 4:3 at most, but for the one camera, which fills the window as in the other layouts.
constexpr int kOneViewMaxExtra = 213;  // (32:9)
inline int single_wide_extra(SingleScene scene, int win_w, int win_h, bool wide) {
    if (win_w <= 0 || win_h <= 0) return 0;
    if (scene == SingleScene::Stitched || scene == SingleScene::TitleJoined)
        return fishing_wide_extra(win_w, win_h, wide);
    if (!wide && scene != SingleScene::OneCamera) return 0;
    const int extra = int(std::lround((192.0f * float(win_w) / float(win_h) - 256.0f) * 0.5f));
    return std::clamp(extra, 0, kOneViewMaxExtra);
}
// The width asked of the renderer: a scene's own at once; a window being dragged to another size only when it has
// stayed there a few frames (each change makes the renderer's textures again).
class SceneWidth {
public:
    static constexpr int kStill = 8;
    int frame(SingleScene scene, int win_w, int win_h, bool wide) {
        still_ = win_w == w_ && win_h == h_ ? std::min(still_ + 1, 1000) : 0;
        w_ = win_w, h_ = win_h;
        if (have_ && scene == scene_ && wide == wide_ && still_ < kStill) return extra_;
        have_ = true, scene_ = scene, wide_ = wide;
        return extra_ = single_wide_extra(scene, win_w, win_h, wide);
    }
    void reset() { have_ = false; }

private:
    bool have_ = false, wide_ = false;
    SingleScene scene_ = SingleScene::Field;
    int w_ = 0, h_ = 0, still_ = 0, extra_ = 0;
};
// ...and for a scene of one screen shown alone (SingleScene::Catch): the columns that make it the window's shape.
inline int touch_wide_extra(int win_w, int win_h) {
    if (win_w <= 0 || win_h <= 0) return 0;
    return std::clamp(int(std::ceil((192.0f * float(win_w) / float(win_h) - 256.0f) * 0.5f)), 0, 176);
}
// How far in from the picture's left edge the gauge goes (DS pixels) to be clear of the phone's buttons, which reach
// `clear` window pixels in (ntr::pad::left_clear); `deck` the touch screen as shown, `extra` its wide pixels each side.
inline int gauge_inset(int clear, const Rect& deck, int extra) {
    if (clear <= 0 || deck.w <= 0) return 0;
    const float in = (float(clear) - deck.x) * (256.0f + 2.0f * float(extra)) / deck.w;
    return std::clamp(int(std::ceil(in)), 0, 100);
}
// At the catch the two are not one view (the top one is bare sky): the touch screen's alone, Link holding the fish up,
// as LinkFarore's place_fish_view does (PH-PC-Recomp single.c, GPL-2.0-or-later). He tells the catch by the sky's
// colour; here by the game: a message or a scene is up. A few frames either way before it changes.
class FishView {
public:
    static constexpr int kFrames = 3;
    // Once a frame while fishing (`deck`: a message or a scene is up) -> SingleFrame::fish_catch.
    bool frame(bool deck, bool count) {
        if (count) run_ = deck != now_ ? run_ + 1 : 0;
        if (run_ >= kFrames) now_ = deck, run_ = 0;
        return now_;
    }
    void reset() { now_ = false, run_ = 0; }

private:
    bool now_ = false;
    int run_ = 0;
};

// Crayk's lair (LinkFarore's single.c, single_compose's "two views"): his entrance is told by the top screen, whole; the
// fight begins when that screen's camera comes down to his eye, or Link is the player's, and lasts through short losses
// of control.
class EyeScene {
public:
    // Once a game frame in his lair -> SingleFrame::eye. `room`: a new visit starts over; `control`: the player has
    // Link; `eye_height`: the top screen's camera, in world units over the floor.
    int frame(int room, bool control, float eye_height) {
        if (room != room_) room_ = room, since_ = kLong;
        since_ = control ? 0 : std::min(since_ + 1, kLong);
        return now_ = eye_height < 5.0f || since_ < 240 ? 2 : 1;
    }
    int now() const { return now_; }
    void reset() { room_ = -1, since_ = kLong, now_ = 1; }

private:
    static constexpr int kLong = 1 << 20;
    int room_ = -1, since_ = kLong, now_ = 1;
};

// Whether the one camera takes the window this frame. `boss_fight`: the game's test (in play, a boss course), `dual_3d`:
// 3D on both screens, `gpu`: a GPU renderer (layer renders), `both`: the Screen setting is Both, `two_displays`: a
// second display shows one screen, `halves`: the union said the halves are two cameras (UnionLatch), `wide`: the
// display/render aspect ratio is wider than 4:3 (wide_extra > 0 or aspect > 4/3).
inline bool one_camera_on(bool setting, bool boss_fight, bool dual_3d, bool gpu, bool both, bool two_displays,
                          bool halves, bool wide = true) {
    return setting && boss_fight && dual_3d && gpu && !both && !two_displays && !halves && wide;
}
// Two displays, 'Boss fights on two displays' = One picture: when a qualifying two-screen 3D scene is in play,
// the main display shows both halves joined and wide (SingleScene::Stitched, unchanged halves — never enabling
// ffcc_seam_k, which skips the other screen's 3D and would lose the touch screen's own picture on the second display)
// while the second display is natively overridden to the touch screen (layer 1).
inline bool dual_boss_on(bool setting, bool scene_in_play, bool dual_3d, bool gpu, bool two_displays) {
    return setting && scene_in_play && dual_3d && gpu && two_displays;
}
// Which DS screen (0 top, 1 touch) the second display shows: `setting_layer` normally, overridden to touch (1)
// during a dual-boss scene without modifying the player's second_shows preference.
inline int dual_second_layer(int setting_layer, bool dual_boss_active) {
    return dual_boss_active ? 1 : (setting_layer == 0 ? 0 : 1);
}
// Phantom Hourglass's two-screen scenes in play that are one camera's in the Single layout: all but the ones with a view
// of their own (LinkFarore's single.c: Crayk's lair, whose top screen is Crayk's own eyes; fishing; the salvage arm)
// and a shop's counter.
inline bool single_one_camera_ph(const char* course, bool in_shop) {
    const std::string c = course ? course : "";
    return !in_shop && c != "boss_pluck" && c != "sea_fishing" && c != "sea_salvage" && c != "demo_title";
}

// Spirit Tracks': all but Malladus's last fight, whose top screen's picture leaves the one camera's top black
// (LinkFarore's st_halves_scene, which also keeps Stagnox and Malladus's beast in halves: the seam camera he draws them
// with has one screen's list; the union here has both, so they are whole).
inline bool single_one_camera_st(const char* course) {
    const std::string c = course ? course : "";
    return c != "b_last23";
}

// Two-screen 3D shown as its two halves, joined: whether the touch screen's picture waits for the top one's, so both are
// of one tick (GlPresenter::hold_wide). The games draw the touch screen first. Spirit Tracks: everywhere (measured in every
// scene it shows on both screens: the join is mended or as it was, never worse) but the Whip Race (f_forest3), which
// gains nothing and is played by quick strokes on the touch screen's half. Phantom Hourglass: Cyclok's fight and
// fishing. It moves some effects between the two pictures: Cubus's beams and the first Bellum's tentacles would then be broken at the
// join on every frame, not on every second one, so those fights, and the scenes where it made no difference, stay.
inline bool halves_wait_st(const char* course) { return course && std::string(course) != "f_forest3"; }
inline bool halves_wait_ph(const char* course) {
    const std::string c = course ? course : "";
    return c == "boss_wind" || c == "sea_fishing";
}

// Phantom Hourglass's union (ntr/seam_union.h): when its fit says a few times in a row that the halves are not one
// camera (`bad`, ffcc_union_bad), the two halves are shown - until the course changes, play begins again (a boss's
// opening cutscene shows him from another camera on the top screen, and once the fight is in play the halves are one
// camera again), or a subsequent good fit (`good`, ffcc_union_good) re-arms it mid-fight. `update` returns true while
// the halves are shown; it sets `bad` back to 0 when it starts over.
struct UnionLatch {
    std::string course;
    bool off = false, was_play = false;
    // `stay`: a scene that fitted once stays one camera (the Single layout's cutscenes, LinkFarore's rule: a cut to
    // another pair of shots and back does not change the layout under the player).
    bool update(const std::string& here, bool play, int good, int& bad, bool stay = false) {
        if (here != course) course = here, off = false, bad = 0;
        if (play && !was_play) off = false, bad = 0;
        was_play = play;
        if (off && good > 0) off = false, bad = 0;
        if (stay && !off) bad = 0;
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
