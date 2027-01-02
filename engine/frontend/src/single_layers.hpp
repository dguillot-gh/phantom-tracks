// The Single screen layout's layer renders (ntr::LayerJob): which pictures of chosen 2D layers it asks the runtime to
// make with the next frame, and finding them in the frame that has them.
//
// Each frame the layout decides what it will want next (LayerWants), from the frame it just laid out: the pictures come
// with the next frame, as LinkFarore's single.c asks for its layer jobs one frame ahead (request_jobs; PH-PC-Recomp,
// GPL-2.0-or-later). A scene draws a piece from a picture only when the frame has it (find_layer): with the software
// renderer, or on the first frame of a scene, there is none and the scene falls back to whole screens.
//
// No GL and no SDL (tests/test_single_layers.cpp).
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "hd_text.hpp"
#include "obj_rect.hpp"
#include "ntr/runtime.hpp"

namespace ntr {

// The engine shown on a screen: `wide_layer` (Frame::wide_layer, the screen engine A is on: 0 top, 1 touch).
inline int engine_of_screen(int screen, int wide_layer) { return screen == wide_layer ? 0 : 1; }

// The 2D engines' registers (Frame::dispcnt, bgcnt) as a scene reads them.
inline bool engine_has_3d(const Frame& f, int engine) { return engine == 0 && (f.dispcnt[0] & 8u) != 0; }
inline bool bg_on(const Frame& f, int engine, int bg) { return (f.dispcnt[engine & 1] >> (8 + bg)) & 1u; }
inline int bg_priority(const Frame& f, int engine, int bg) { return f.bgcnt[engine & 1][bg & 3] & 3; }
// The backdrop of a 2D screen: its lowest-priority background that is on (the DS draws it under everything, a menu's
// parchment or wood); -1 if none. (The 3D of engine A is not a background here.) His single.c `bg_layer`.
inline int backdrop_bg(const Frame& f, int engine) {
    int best = -1, prio = -1;
    for (int bg = 0; bg < 4; bg++) {
        if (!bg_on(f, engine, bg) || (bg == 0 && engine_has_3d(f, engine))) continue;
        if (bg_priority(f, engine, bg) >= prio) {
            prio = bg_priority(f, engine, bg);
            best = bg;
        }
    }
    return best;
}
// Spirit Tracks: a screen that is one picture and no menu page (the photo that comes with a letter): a single background,
// and not 3, where every menu page has its wallpaper.
inline bool lone_picture(const Frame& f, int engine) {
    int on = 0;
    for (int bg = 0; bg < 4; bg++) on += bg_on(f, engine, bg) && !(bg == 0 && engine_has_3d(f, engine));
    return on == 1 && backdrop_bg(f, engine) != 3;
}

// MASTER_BRIGHT as a colour factor (the layer jobs are made before the screens' fade): 1 none, 0 faded out. `white`
// says which way (brightness up fades to white).
inline float master_fade(const Frame& f, int engine, bool* white = nullptr) {
    const uint16_t mb = f.master_bright[engine & 1];
    const int mode = mb >> 14, k = std::min(16, int(mb & 31));
    if (white) *white = mode == 1;
    return (mode == 1 || mode == 2) ? 1.0f - float(k) / 16.0f : 1.0f;
}
// The same of a screen (0 top, 1 touch), whichever engine it is on. A picture of 3D on both screens takes its view's
// screen's: engine A is on the other one every second frame, and a game that fades one screen alone (Phantom Hourglass
// as Cubus's fight begins) made the picture flash between dark and light.
inline float screen_fade(const Frame& f, int screen, bool* white = nullptr) {
    return master_fade(f, engine_of_screen(screen, f.wide_layer), white);
}

// How light the field's key hints are: they go dark with the picture and with the minimap beside them, on the way to
// another screen (the Collection).
inline float mini_hints_light(const Frame& f, bool mini_shown) {
    return mini_shown ? std::min(screen_fade(f, 1), screen_fade(f, 0)) : screen_fade(f, 1);
}

// ---- what a picture shows (LayerJob::cpu pixels, 1x, `width` x 192) ----

// The share (0..1) of the DS's 256 columns (the middle of a wide picture) that the picture's not see-through pixels
// cover, every other pixel sampled. (LinkFarore's a_2d_coverage.)
inline float opaque_share(const uint32_t* px, int width) {
    if (!px || width < 256) return 0.0f;
    const int x0 = (width - 256) / 2;
    int n = 0;
    for (int y = 0; y < 192; y += 2)
        for (int x = 0; x < 256; x += 2) n += (px[size_t(y) * size_t(width) + size_t(x0 + x)] >> 24) != 0;
    return float(n) / float(128 * 96);
}

// The title, its logo on the top screen over the sky (Phantom Hourglass): engine A's 2D there, without its 3D, covers
// part of the screen (3-70 %); the opening at sea before the title, the same two-screen 3D, has none.
inline bool title_logo_share(float share) { return share >= 0.03f && share <= 0.70f; }
// The title's banner (Spirit Tracks: "Touch the screen" and the copyright line are about 46 sprites, the opening
// flight before it has few), shown on an engine not faded out. (LinkFarore's single.c, place_one_camera: 20 or more.)
inline bool title_banner(const Frame& f) {
    for (int e = 0; e < 2; e++)
        if (f.obj_count[e] >= 20 && master_fade(f, e) >= 0.75f) return true;
    return false;
}

// Something seen in some frames (a picture drawn every other frame, a test only possible on alternate ones): on until
// `hold` frames have passed without it.
class Recently {
public:
    void frame(bool seen) { since_ = seen ? 0 : std::min(since_ + 1, 1 << 20); }
    void skip() { since_ = std::min(since_ + 1, 1 << 20); }  // (a frame that could not tell)
    bool on(int hold) const { return since_ < hold; }
    void reset() { since_ = 1 << 20; }

private:
    int since_ = 1 << 20;
};

// The jobs wanted for the next frame, each once, at most kMaxLayerJobs (more are dropped).
class LayerWants {
public:
    void clear() { n_ = 0; }
    // Adds `job` (nothing if it is already there or the list is full); false if it could not be added.
    bool add(const LayerJob& job) {
        for (int i = 0; i < n_; i++)
            if (jobs_[i] == job) return true;
        if (n_ >= kMaxLayerJobs) return false;
        jobs_[n_++] = job;
        return true;
    }
    int count() const { return n_; }
    const LayerJob* jobs() const { return jobs_; }
    bool operator==(const LayerWants& o) const {
        if (n_ != o.n_) return false;
        for (int i = 0; i < n_; i++)
            if (jobs_[i] != o.jobs_[i]) return false;
        return true;
    }
    bool operator!=(const LayerWants& o) const { return !(*this == o); }

private:
    LayerJob jobs_[kMaxLayerJobs]{};
    int n_ = 0;
};

// The index of the frame's picture of `job` (Frame::layer), drawn this frame; -1 if it has none.
inline int find_layer(const Frame& f, const LayerJob& job) {
    for (int i = 0; i < f.layer_count && i < kMaxLayerJobs; i++)
        if (f.layer[i].job == job && f.layer[i].gl_texture && f.layer[i].width > 0) return i;
    return -1;
}
// Its picture with pixels at 1x (LayerJob::cpu) and the frame they are of (LayerPicture::from, the frame before or an
// older one); null if none yet.
inline const Frame::LayerPicture* find_layer_read(const Frame& f, const LayerJob& job) {
    for (int i = 0; i < f.layer_count && i < kMaxLayerJobs; i++)
        if (f.layer[i].job == job && f.layer[i].pixels) return &f.layer[i];
    return nullptr;
}
// Its pixels alone, and their width; null if none yet.
inline const uint32_t* find_layer_pixels(const Frame& f, const LayerJob& job, int* width) {
    const Frame::LayerPicture* p = find_layer_read(f, job);
    if (p && width) *width = p->pixels_width;
    return p ? p->pixels : nullptr;
}

// ---- The message box (LinkFarore's single.c: classify_top, message_box; PH-PC-Recomp 4797c2a, GPL-2.0-or-later;
// rewritten). The field's other screen (the map) shows a message instead: the screen goes dark but for one light box low
// on it. The layout cuts the box out and puts it over the field. `px`: a layer picture of that screen's engine without
// its backdrop (transparent counts as dark), `width` its width (a wide one's DS 256 pixels are in the middle).

enum class TopKind { Picture, Empty, Text };

inline int luma3(uint32_t c) { return int((c >> 16) & 0xFF) + int((c >> 8) & 0xFF) + int(c & 0xFF); }

inline TopKind classify_top(const uint32_t* px, int width) {
    if (!px || width < 256) return TopKind::Picture;
    const int off = (width - 256) / 2;
    int dark = 0, x0 = 256, y0 = 192, x1 = 0;
    for (int y = 0; y < 192; y += 2)
        for (int x = 0; x < 256; x += 2) {
            const uint32_t c = px[y * width + off + x];
            if (!(c >> 24) || luma3(c) < 60) {
                dark++;
                continue;
            }
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y);
        }
    const int total = 128 * 96;
    if (dark > total * 97 / 100) return TopKind::Empty;
    if (dark > total * 55 / 100 && y0 > 60 && x1 - x0 > 120) return TopKind::Text;  // (mostly dark, one wide box low)
    return TopKind::Picture;
}

// Where the box is in the DS screen (x0, y0, w, h) and how many rows complete it below: the game puts the box at the
// bottom of the screen with its lower edge in the gap between the screens; over the field it needs that edge, so its
// own top rows (the border and the padding above the first line) are mirrored below the last line (`extra` rows).
struct MessageBoxCut {
    bool ok = false;
    int x0 = 0, y0 = 0, w = 0, h = 0, extra = 0;
};

class MessageBoxFinder {
public:
    // `text_first`, `text_last`: the rows of the box's first and last line when known otherwise (HD text drawn where
    // the game's own letters are not), -1: found in the picture (pixels much darker than the box).
    MessageBoxCut find(const uint32_t* px, int width, int text_first = -1, int text_last = -1) {
        MessageBoxCut cut;
        if (!px || width < 256) return cut;
        const int off = (width - 256) / 2;
        const auto at = [&](int x, int y) { return px[y * width + off + x]; };
        int x0 = 256, y0 = 192, x1 = -1, y1 = -1;
        for (int y = 0; y < 192; y++)
            for (int x = 0; x < 256; x++)
                if (at(x, y) >> 24) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        if (x1 < 0) return cut;
        // The box is the biggest lit, connected patch: anything else still on the screen (a black backdrop layer, a
        // chart's markers) stays out.
        const auto lit = [&](int i) {
            const uint32_t c = px[(i >> 8) * width + off + (i & 255)];
            return (c >> 24) && luma3(c) >= 120;
        };
        lab_.assign(256 * 192, 0);
        stack_.resize(256 * 192);
        int bn = 0, bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
        uint16_t nl = 0;
        for (int i = 0; i < 256 * 192; i++) {
            if (lab_[size_t(i)] || !lit(i)) continue;
            int sp = 0, n = 0, cx0 = 256, cy0 = 192, cx1 = -1, cy1 = -1;
            nl = uint16_t(nl + 1);
            lab_[size_t(i)] = nl;
            stack_[size_t(sp++)] = i;
            while (sp) {
                const int k = stack_[size_t(--sp)], x = k & 255, y = k >> 8;
                n++;
                cx0 = std::min(cx0, x), cx1 = std::max(cx1, x), cy0 = std::min(cy0, y), cy1 = std::max(cy1, y);
                static constexpr int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
                for (int d = 0; d < 4; d++) {
                    const int xx = x + dx[d], yy = y + dy[d];
                    if (xx < 0 || xx >= 256 || yy < 0 || yy >= 192) continue;
                    const int j = yy * 256 + xx;
                    if (lab_[size_t(j)] || !lit(j)) continue;
                    lab_[size_t(j)] = nl;
                    stack_[size_t(sp++)] = j;
                }
            }
            if (n > bn) bn = n, bx0 = cx0, by0 = cy0, bx1 = cx1, by1 = cy1;
        }
        if (bn >= 2000 && (bx0 - x0 > 6 || x1 - bx1 > 6 || by0 - y0 > 6 || y1 - by1 > 6)) {
            // (only when something else was there; grown by the box's dark rim, a pixel or two)
            x0 = std::max(0, bx0 - 2), y0 = std::max(0, by0 - 2), x1 = std::min(255, bx1 + 2), y1 = std::min(191, by1 + 2);
        }
        x1++, y1++;
        const int w = x1 - x0, h = y1 - y0;
        int first = -1, last = -1;
        {
            const int lref = luma3(at(std::min(255, x0 + 3), (y0 + y1) / 2));
            for (int y = y0; y < y1; y++)
                for (int x = x0 + 4; x < x1 - 4; x++) {
                    const uint32_t c = at(x, y);
                    if ((c >> 24) && luma3(c) < lref - 200) {
                        if (first < 0) first = y;
                        last = y;
                        break;
                    }
                }
        }
        if (first < 0 && text_first >= y0 && text_last >= text_first && text_last < y1) first = text_first, last = text_last;
        int extra = 0;
        if (y1 >= 190 && first >= 0) {
            extra = std::max(0, (first - y0) - (y1 - 1 - last));
            extra = std::min(extra, std::max(0, 256 - h));
        }
        cut.ok = w > 0 && h > 0;
        cut.x0 = x0, cut.y0 = y0, cut.w = w, cut.h = h, cut.extra = std::min(extra, h);
        return cut;
    }

private:
    std::vector<uint16_t> lab_;
    std::vector<int> stack_;
};

// A message over the other screen's map, the map still drawn behind it (Linebeck's "Enemy sighted!" at sea: the game
// goes on, and classify_top sees a picture, not a message). With HD text its letters are not in that screen's picture:
// the corner map would show an empty box, so it goes away meanwhile and the words are shown as subtitles. A message's
// box is wide and low on the screen. On from the moment its bubble appears (its sprites: the bubble fades in before the
// box and its letters are there), or else its first letters, until both are gone; a box without letters, as it opens
// and between its pages, is waited out (kHold game frames, then a box left without words no longer counts).
class MessageOverMap {
public:
    static constexpr int kHold = 30;
    static bool message_shape(float x0, float y0, float x1) { return x1 - x0 >= 120.0f && y0 > 60.0f; }
    // Each picture drawn: that screen's text boxes (the games' TextBox) and HD letters, and whether its speech bubble's
    // sprites are shown (obj_rect.hpp, speech_bubble).
    template <class Box>
    bool update(const std::vector<Box>& boxes, const std::vector<HdGlyph>& letters, bool count_game_frame,
                bool bubble = false) {
        bool box = bubble, words = bubble && !bubble_;  // (a bubble just opened: its words are to come)
        bubble_ = bubble;
        for (const Box& b : boxes) box |= message_shape(b.x0, b.y0, b.x1);
        for (const HdGlyph& g : letters) words |= message_shape(g.box_x0, g.box_y0, g.box_x1);
        if (!box) words_.reset();
        else if (words) words_.frame(true);
        else if (count_game_frame) words_.frame(false);
        return on_ = box && words_.on(kHold);
    }
    void reset() { words_.reset(), on_ = bubble_ = false; }
    bool on() const { return on_; }

private:
    Recently words_;
    bool on_ = false;
    bool bubble_ = false;  // the bubble was there at the last picture
};

// ---- The menu board and the file select (LinkFarore's single.c: coverage, a_2d_coverage, build_board,
// corner_button, content_box; PH-PC-Recomp 4797c2a, GPL-2.0-or-later; rewritten). Pictures as above: `width` wide, the
// DS 256 pixels in the middle (`whole`: all of it).

// The share (0..100) of a picture its pixels cover (any alpha; `opaque`: alpha 255 only), sampled every `step` pixels.
inline int coverage_pct(const uint32_t* px, int width, int step, bool whole = false, bool opaque = false) {
    if (!px || width < 256 || step <= 0) return 0;
    const int off = whole ? 0 : (width - 256) / 2, w = whole ? width : 256;
    int n = 0, total = 0;
    for (int y = 0; y < 192; y += step)
        for (int x = 0; x < w; x += step, total++) {
            const uint32_t a = px[y * width + off + x] >> 24;
            n += opaque ? a == 0xFF : a != 0;
        }
    return total ? n * 100 / total : 0;
}

// The bounding box of a picture's visible pixels (its DS 256): false when empty.
inline bool content_box(const uint32_t* px, int width, int* x0, int* y0, int* x1, int* y1) {
    if (!px || width < 256) return false;
    const int off = (width - 256) / 2;
    int a = 256, b = 192, c = -1, d = -1;
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 256; x++)
            if (px[y * width + off + x] >> 24) a = std::min(a, x), c = std::max(c, x), b = std::min(b, y), d = std::max(d, y);
    if (c < 0) return false;
    *x0 = a, *y0 = b, *x1 = c + 1, *y1 = d + 1;
    return true;
}

// The two screens' menu backdrops were one tall panel on the DS (the top screen with its upper frame, the touch screen
// its lower one). Put together and stretched by repeating their inside, mirrored so nothing seams (a 9-slice), they
// make one board `W` x `H` DS pixels: the upper frame from the top screen, the rest from the touch screen's (the two
// panels' inner edges do not match). Opaque 0xAARRGGBB rows into `out`.
constexpr int kBoardFrameX = 24, kBoardFrameY = 36;
inline void build_board(const uint32_t* top, int top_width, const uint32_t* bot, int bot_width, int W, int H,
                        std::vector<uint32_t>& out) {
    out.assign(size_t(std::max(0, W)) * size_t(std::max(0, H)), 0xFF000000u);
    if (!top || !bot || W <= 0 || H <= 0 || top_width < 256 || bot_width < 256) return;
    const int BX = kBoardFrameX, BY = kBoardFrameY, nx = 256 - 2 * BX, ny = 192 - 2 * BY;
    const int toff = (top_width - 256) / 2, boff = (bot_width - 256) / 2;
    const auto mirror = [](int t, int n) { t %= 2 * n; return t < n ? t : 2 * n - 1 - t; };
    for (int Y = 0; Y < H; Y++) {
        int ys;
        if (Y < BY) ys = Y;
        else if (Y >= H - BY) ys = std::max(0, 192 - (H - Y));
        else ys = BY + mirror(Y - BY, ny);
        const uint32_t* row = Y < BY ? top + ys * top_width + toff : bot + ys * bot_width + boff;
        for (int X = 0; X < W; X++) {
            int xs;
            if (X < BX) xs = X;
            else if (X >= W - BX) xs = std::max(0, 256 - (W - X));
            else xs = BX + mirror(X - BX, nx);
            out[size_t(Y) * size_t(W) + size_t(X)] = row[xs] | 0xFF000000u;
        }
    }
}

// A button alone in a bottom corner of the touch screen's sprites (Back, Exit): the sprite pixels joined to that
// corner (gaps of a pixel join), when they make a small piece of their own. `mask` (256 x 192) marks its pixels.
struct CornerPiece {
    bool ok = false;
    int x0 = 0, x1 = 0, y0 = 0;  // (to the bottom of the screen)
};
inline CornerPiece corner_button(const uint32_t* px, int width, bool right, std::vector<uint8_t>& mask) {
    CornerPiece c;
    mask.assign(256 * 192, 0);
    if (!px || width < 256) return c;
    const int off = (width - 256) / 2;
    const auto on = [&](int i) { return (px[(i >> 8) * width + off + (i & 255)] >> 24) != 0; };
    std::vector<int> stack;
    for (int y = 164; y < 192; y++)
        for (int k = 0; k < 6; k++) {
            const int i = y * 256 + (right ? 255 - k : k);
            if (on(i) && !mask[size_t(i)]) mask[size_t(i)] = 1, stack.push_back(i);
        }
    int count = 0, lo = 256, hi = -1, top = 192;
    while (!stack.empty()) {
        const int i = stack.back(), x = i & 255, y = i >> 8;
        stack.pop_back();
        if (++count > 4000) {  // (too big to be a button)
            mask.assign(256 * 192, 0);
            return c;
        }
        lo = std::min(lo, x), hi = std::max(hi, x), top = std::min(top, y);
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -2; dx <= 2; dx++) {
                const int X = x + dx, Y = y + dy;
                if (X < 0 || X > 255 || Y < 0 || Y > 191) continue;
                const int j = Y * 256 + X;
                if (!mask[size_t(j)] && on(j)) mask[size_t(j)] = 1, stack.push_back(j);
            }
    }
    if (hi < 0 || hi - lo > 48 || top < 140) {
        mask.assign(256 * 192, 0);
        return c;
    }
    c.ok = true, c.x0 = lo, c.x1 = hi + 1, c.y0 = top;
    return c;
}

// The DS 256 pixels of a picture, copied (256 x 192).
inline void copy_ds256(const uint32_t* px, int width, std::vector<uint32_t>& out) {
    out.resize(256 * 192);
    if (!px || width < 256) return;
    const int off = (width - 256) / 2;
    for (int y = 0; y < 192; y++)
        std::copy(px + y * width + off, px + y * width + off + 256, out.begin() + y * 256);
}

// The one-camera scene's 2D (SingleScene::OneCamera): with 3D on both screens each 2D engine is on one screen one frame
// and on the other the next, so each screen's 2D is kept from the last frame each engine was there (read back a frame
// late: `wide_layer_then`, where engine A was in the frame the pixels are from). `dirty` says a picture changed since
// it was last drawn (uploaded).
class HeldScreens2D {
public:
    struct Picture {
        std::vector<uint32_t> px;
        int width = 0;
        bool dirty = false;
    };
    void clear() {
        for (auto& screen : held_)
            for (Picture& p : screen) p.px.clear(), p.width = 0, p.dirty = false;
    }
    // Engine `engine`'s 2D (`width` x 192 pixels) from the frame in which engine A was on screen `wide_layer_then`.
    void keep(int engine, int wide_layer_then, const uint32_t* px, int width) {
        if (!px || width <= 0 || wide_layer_then < 0 || wide_layer_then > 1) return;
        const int screen = engine == 0 ? wide_layer_then : 1 - wide_layer_then;
        Picture& p = held_[screen][engine & 1];
        p.px.assign(px, px + size_t(width) * 192u);
        p.width = width;
        p.dirty = true;
    }
    Picture& at(int screen, int engine) { return held_[screen & 1][engine & 1]; }
    const Picture& at(int screen, int engine) const { return held_[screen & 1][engine & 1]; }

private:
    Picture held_[2][2];  // [screen][engine]
};

// The one-camera scene: the touch screen's sprites that mark a place on the floor (Spirit Tracks: the swirl at Zelda's
// feet) are no HUD. The HUD is drawn over the whole window, the floor is further off: there they would be far from what
// they mark. Their pixels are taken out of the HUD's picture into one of their own, drawn where the touch screen is in
// the view; a press there is then a press on the scene, as the DS has it.
class FieldSprites {
public:
    void clear() {
        for (Seen& s : seen_) s.field.clear(), s.hud.clear();
    }
    // Once a game frame: the touch screen's sprites. The last few frames' count: the pixels come a frame or two late.
    template <class OnField>
    void frame(const std::vector<ObjRect>& objs, OnField&& on_field) {
        Seen& s = seen_[at_++ % kFrames];
        s.field.clear(), s.hud.clear();
        for (const ObjRect& o : objs) (on_field(o) ? s.field : s.hud).push_back(o);
    }
    // Moves those pixels from `hud` (`width` x 192) to `field`, as large. What another sprite may have drawn stays.
    void lift(std::vector<uint32_t>& hud, int width, std::vector<uint32_t>& field) const {
        field.assign(hud.size(), 0);
        const int off = (width - 256) / 2;
        if (off < 0 || hud.size() < size_t(width) * 192u) return;
        for (const Seen& s : seen_)
            for (const ObjRect& o : s.field)
                for (int y = std::max(0, int(o.y0)); y < std::min(192, int(o.y1)); y++)
                    for (int x = std::max(0, int(o.x0)); x < std::min(256, int(o.x1)); x++) {
                        if (std::any_of(s.hud.begin(), s.hud.end(), [&](const ObjRect& h) {
                                return float(x) >= h.x0 && float(x) < h.x1 && float(y) >= h.y0 && float(y) < h.y1;
                            }))
                            continue;
                        uint32_t& p = hud[size_t(y) * size_t(width) + size_t(x + off)];
                        if (p) field[size_t(y) * size_t(width) + size_t(x + off)] = p, p = 0;
                    }
    }

private:
    static constexpr int kFrames = 4;
    struct Seen {
        std::vector<ObjRect> field, hud;
    };
    Seen seen_[kFrames];
    int at_ = 0;
};

// The wares' names (zeldaret-ph's ShopItem enum, in words).
inline const char* shop_item_name(int item) {
    static const char* const kNames[] = {"?", "Sold out", "Bombs", "Arrows", "Bombchus", "Heart Container", "Bomb Bag",
                                         "Quiver", "Bombchu Bag", "Ship part", "Treasure", "Courage Gem", "Power Gem",
                                         "Wisdom Gem", "Shield", "Red Potion", "Purple Potion", "Yellow Potion",
                                         "Big Bomb Bag", "Big Quiver", "Big Bombchu Bag", "Ship", "Ship"};
    return item >= 0 && item < int(sizeof kNames / sizeof kNames[0]) ? kNames[item] : "?";
}

// The other screen's message box, cut out on the CPU (his text_box_of + message_box): a box of a reasonable size,
// its lower edge completed. `out` gets w x h pixels; false when there is none.
// `text_first`, `text_last`: the rows of its HD letters, not in the picture (-1: none); `where`: the cut's place.
inline bool cut_text_box(const uint32_t* px, int width, MessageBoxFinder& finder, std::vector<uint32_t>& out, int* w,
                         int* h, int text_first = -1, int text_last = -1, MessageBoxCut* where = nullptr) {
    if (!px || width < 256) return false;
    const int off = (width - 256) / 2;
    int x0 = 256, y0 = 192, x1 = -1, y1 = -1;
    for (int y = 0; y < 192; y += 2)
        for (int x = 0; x < 256; x += 2)
            if (px[y * width + off + x] >> 24) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    if (x1 < 0 || x1 - x0 < 120 || y1 - y0 < 24 || y1 - y0 > 110) return false;
    const MessageBoxCut c = finder.find(px, width, text_first, text_last);
    if (!c.ok) return false;
    if (where) *where = c;
    const int H = c.h + c.extra;
    out.assign(size_t(c.w) * size_t(H), 0);
    for (int y = 0; y < H; y++) {
        const int sy = y < c.h ? c.y0 + y : c.y0 + (H - 1 - y);  // (the mirrored top rows)
        std::copy(px + sy * width + off + c.x0, px + sy * width + off + c.x0 + c.w, out.begin() + size_t(y) * size_t(c.w));
    }
    *w = c.w, *h = H;
    return true;
}

// Sends the wants to the runtime when they change (asking is cheap, but the runtime resets its reads on a change).
class LayerRequester {
public:
    template <class Runtime>
    void send(Runtime& rt, const LayerWants& w) {
        if (sent_ && w == last_) return;
        rt.set_layer_jobs(w.jobs(), w.count());
        last_ = w;
        sent_ = true;
    }
    template <class Runtime>
    void stop(Runtime& rt) {
        if (sent_ && last_.count() == 0) return;
        last_.clear();
        rt.set_layer_jobs(nullptr, 0);
        sent_ = true;
    }

private:
    LayerWants last_;
    bool sent_ = false;
};

}  // namespace ntr
