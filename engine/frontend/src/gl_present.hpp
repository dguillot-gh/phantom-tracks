// The display: OpenGL on the game's thread (OpenGL ES on the phone). Shows the DS screens from either renderer (the software one's pictures,
// uploaded, or the GPU renderer's texture at 2x-8x), plus filled boxes and 8x8 text for the menu and the FPS counter.
// Every call is made on the thread that called init() (the game thread: the runtime's GPU renderer needs the context
// current there).
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "button_icons.hpp"
#include "hd_text.hpp"
#include "layout.hpp"
#include "ntr/runtime.hpp"
#include "rom_sprites.hpp"
#include "screen_bend.hpp"
#include "screen_filter.hpp"
#include "upscaler.hpp"

namespace ntr {

class GlPresenter {
public:
#ifdef NTR_METAL
    GlPresenter();
    ~GlPresenter();
#endif
    // Creates the window's OpenGL context (4.3 core, else 3.3 core) on the calling thread and loads its functions.
    bool init(SDL_Window* window, std::string& error);
    void shutdown();
    // The OpenGL version in use, e.g. "4.6.0 NVIDIA ...".
    std::string version() const { return version_; }
    // The runtime's GPU renderer can run on this context (on a phone: OpenGL ES 3.2, see gles_compat.hpp).
    bool gpu_ok() const { return gpu_ok_; }
    // The phone in the background: its window's surface goes, so the context is let go meanwhile.
    void release();
    bool acquire();
    // Rebuild the presenter after Android replaces or loses its EGL context.
    bool recover(std::string& error);
    // The context is gone (a GPU reset, or Android took it): every GL call does nothing and every swap fails, so nothing
    // is shown until recover(). Noticed by a failed swap, a frame texture that is none, and a look now and then.
    bool lost() const { return lost_; }
    // Testing (Android): the context as a GPU reset leaves it, let go behind SDL's back; `hang`: a real reset, by work the
    // GPU never ends.
    void lose_for_test(bool hang);
    // The swap waits for the monitor's refresh (vsync.hpp), from the next picture on; a new context starts without. On
    // this thread, with the context current. vsync(): it does wait (the driver took it).
    void set_vsync(bool on);
    bool vsync() const { return vsync_; }
    bool can_display(const ntr::Frame& frame) const;

    // One displayed frame: begin, draw, end (shows it).
    void begin(int width, int height);  // window pixels
    // `flat`: this frame's scene is not drawn by screen() (the Single layout's own boards), so no filter bends it.
    void set_screen_filter(ScreenFilter filter, float strength, bool flat = false) {
        flat_ = flat;
        screen_filter_ = filter;
        filter_strength_ = strength < 0.0f ? 0.0f : (strength > 1.0f ? 1.0f : strength);
    }
    void set_upscaler(Upscaler mode, int sharpness_percent) { upscaler_.set(mode, sharpness_percent); }
    // How much the filter bends the screens (screen_bend.hpp): its strength with CRT Plus, else 0. Touches go through it.
    float screen_bend();
    // While one lives, fill(), text and pictures drawn on the screen shown at `screen` go where the bent screen shows
    // their place. (Not round_rect, soft_shadow and triangle: move their box, unbend_box.)
    class BentOver {
    public:
        BentOver(GlPresenter& gl, const Rect& screen) : gl_(gl) { gl.over_ = screen, gl.over_bend_ = gl.screen_bend(); }
        ~BentOver() { gl_.over_bend_ = 0; }
        BentOver(const BentOver&) = delete;
        BentOver& operator=(const BentOver&) = delete;

    private:
        GlPresenter& gl_;
    };
    // Layer 0 top, 1 bottom. `wide`: a widescreen picture's wide screen is shown whole (else its middle 256 pixels).
    // `held`: that screen's picture kept by hold_wide() instead (whole), not this frame's.
    // `v0`, `v1`: vertical UV crop bounds (0..1); `c0`, `c1` the same across, of the picture shown (its 256 pixels, or
    // the wide picture when that is shown whole).
    void screen(const ntr::Frame& frame, int layer, const Rect& where, bool smooth, bool wide = false, bool held = false,
                float v0 = 0.0f, float v1 = 1.0f, float c0 = 0.0f, float c1 = 1.0f);
    // The next screen() as see-through as this (0..1, its corners just rounded), until called again with 0.
    void fade_next(float alpha) { round_ = {alpha > 0.0f ? 1.0f : 0.0f, alpha}; }
    // The same picture as a framed panel (LinkFarore's single.c, framed): rounded corners, a dark rim, a soft shadow, at
    // `alpha`; `unit` the window's height, which the rim and the corners are sized by. No screen filter on it.
    // `inside`: a part of the window (whole pixels) shown from the layer picture `inside_layer` of that screen instead,
    // drawn in place of the screen's and not over it, so that both are as see-through (null: none).
    void framed_screen(const ntr::Frame& frame, int layer, const Rect& where, float unit, float alpha, bool wide = false,
                       bool held = false, float v0 = 0.0f, float v1 = 1.0f, float c0 = 0.0f, float c1 = 1.0f,
                       const Rect* inside = nullptr, int inside_layer = -1);
    // The same picture's middle in a round glass of `where`'s height (his single.c: Crayk's eye), rim and shadow with it.
    void round_glass(const ntr::Frame& frame, int layer, const Rect& where, float unit, bool wide, bool held);
    // The same picture out of focus and darkened to `light` (0..1), over all of `where`, behind a panel (his
    // backdrop_blur: 32 x 24 samples spread out). Black with the software renderer.
    void backdrop(const ntr::Frame& frame, int layer, const Rect& where, float light, bool wide = false, bool held = false);
    // Over a wide picture just drawn by screen() (`held` as there): a scene the game builds only `half` DS pixels each side
    // of the middle leaves the bare backdrop beyond it. There the scene's own edge is carried on, toward `deep`; whatever
    // else is drawn there (the HUD) stays.
    void continue_sides(const ntr::Frame& frame, int layer, const Rect& where, bool held, int half, uint32_t deep);
    // A layer job's picture (frame.layer[index], Runtime::set_layer_jobs) over what is drawn, its alpha kept, times
    // `alpha`. `wide`: the whole of a wide picture (engine A's in widescreen), else its DS 256 pixels. u0..u1, v0..v1:
    // the part shown, of that (0..1). False (nothing drawn) when the frame has no such picture (the software renderer,
    // or not drawn yet).
    bool layer(const ntr::Frame& frame, int index, const Rect& where, bool smooth, bool wide = false, float u0 = 0.0f,
               float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f, float alpha = 1.0f);
    // A picture made on the CPU (0xAARRGGBB rows, `w` x `h`), its alpha kept, uploaded to texture `slot` (0..5: one per
    // picture drawn in a frame) and drawn at `where` (u0..v1: the part shown). The Single layout's boards. `argb` null:
    // the slot's picture as last uploaded (the same size), not uploaded again.
    void image(int slot, const uint32_t* argb, int w, int h, const Rect& where, bool smooth, float alpha = 1.0f,
               float u0 = 0.0f, float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f);
    static constexpr int kImageSlots = 6;
    // Widescreen, the GPU renderer: keeps a copy of this frame's wide screen (layer frame.wide_layer, engine A's
    // picture), for screen(..., held) on later frames. Call before begin().
    // `pair`: the two screens are shown joined as one picture. The games draw a tick's touch screen first and its top
    // screen a frame later: the touch screen's new picture then waits for the top one's (waiting(): screen(..., held)
    // still has the one before), so the picture never has halves of two ticks.
    // `tick` (a game frame's number, 1 or more; 0: off): when the picture's width changes, the renderer's first pictures
    // are partly the old ones. The last whole pair then stays until both screens have a new picture: changing(), both
    // screens `held`, held_extra() columns at each side. Any width, 0 too.
    void hold_wide(const ntr::Frame& frame, bool pair = false, uint64_t tick = 0);
    bool waiting() const { return waiting_; }
    bool changing() const { return changing_; }
    int held_extra() const { return held_extra_; }
    // Two-screen 3D at the display's rate (Runtime::render_dual): keeps that screen of `frame` for the next frame's
    // picture `slot`, when the game draws the other one; hold_ahead() makes it the one screen(..., held) shows. False when
    // there is none (each is shown once).
    static constexpr int kAhead = 4;
    void keep_ahead(const ntr::Frame& frame, int slot);
    bool hold_ahead(int layer, int slot);
    void forget_ahead(int layer) {
        for (bool& have : ahead_have_[layer]) have = false;
    }
    // The GPU renderer: keeps a copy of a screen's DS 256 x 192 (`held` as screen()'s), until the next one; false if it
    // could not. Call before begin(). kept_screen() draws a part of it (0..1); false with none kept.
    bool keep_screen(const ntr::Frame& frame, int layer, bool held);
    bool has_kept_screen() const { return kept_tex_ != 0; }
    bool kept_screen(const Rect& where, bool smooth, float u0, float v0, float u1, float v1);
    // Optional HD vector text overlay for layer (0 top, 1 bottom), aligned to `where` (and any widescreen HUD moves).
    // `clip`: drawn only there (a screen shown in part, e.g. ST's flute view); else the whole of `where`.
    void draw_hd_text(int layer, const Rect& where, int wide_extra, const HudMove* hud = nullptr, int hud_count = 0,
                      const Rect* clip = nullptr);
    // The top screen hidden: its HD dialogue drawn as subtitles over the bottom screen.
    // `box` not 0: dark letters in a pale box, its foot at that share of `where`'s height (negative: its top).
    void draw_top_subtitles_on_bottom(const Rect& where, int wide_extra, float ui, float box = 0);
    void fill(const Rect& where, uint32_t argb);
    // A soft drop shadow around `box`, fading out over `reach` pixels.
    void soft_shadow(const Rect& box, float reach, uint32_t argb);
    // The game's own sprites (rom_sprites.hpp): the atlas uploaded once, then one drawn into `dst` in its colours (at
    // `alpha`), or as a silhouette in `silhouette_argb` (not obtained yet). Turned by `angle` (radians, clockwise) about its middle.
    void set_sprite_atlas(const SpriteAtlas& atlas);
    // One of its sprites has changed: `rgba` (0xAABBGGRR, r.w x r.h).
    void update_sprite(const SpriteRect& r, const uint32_t* rgba);
    void sprite(const SpriteRect& src, const Rect& dst, bool silhouette, uint32_t silhouette_argb, float alpha = 1.0f,
                float angle = 0);
    // The game's own font (rom_sprites.hpp): text at `scale` pixels a font pixel, its box's top left at (x, y); returns
    // the width. Without the font, the 8x8 characters at about that size.
    void set_rom_font(const RomFont& font);
    float rom_text(float x, float y, float scale, const std::string& s, uint32_t argb);
    float rom_text_width(float scale, const std::string& s) const;
    // Lettering (the Single layout's title prompt, key hints, shop lists): the HD font with its capitals `cap`
    // pixels high, the top of the capitals at `y`; filled `fill` (the upper half `fill_top`, two-tone as
    // LinkFarore's title lettering), outlined `outline_px` thick in `outline` (0: none), times `alpha`. UTF-8.
    // Returns the width (with `draw` false, only that). Nothing without an HD font.
    float label(float x, float y, float cap, const std::string& utf8, uint32_t fill, uint32_t fill_top = 0,
                uint32_t outline = 0, float outline_px = 0.0f, float alpha = 1.0f, bool draw = true);
    // The same for small words (the action prompt's): the letters made at just this size, fitted to the pixels
    // (crisp_bitmap(), ui_text.hpp; `cap`: crisp_cap()), so they are sharp where label()'s are scaled. `cy`: the
    // middle of the capitals; `outline_px` is rounded too.
    float sharp_label(float x, float cy, float cap, const std::string& utf8, uint32_t fill, uint32_t outline = 0,
                      float outline_px = 0.0f, bool draw = true);
    // A filled box with rounded corners (`radius` pixels; the key hints' pills).
    void round_box(const Rect& where, float radius, uint32_t argb);
    // 8x8 characters at `size` pixels each (a button's icon wider: icons::cells); returns the width drawn.
    float text(float x, float y, float size, const std::string& s, uint32_t argb);

    // The menu's drawing (menu.cpp). A box with rounded corners (`border` > 0: only its outline, that thick); a
    // triangle (corners in window pixels).
    void round_rect(const Rect& where, float radius, uint32_t argb, float border = 0);
    void triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t argb);
    // UTF-8 text in the game's HD font (Inter Bold; the 8x8 font without it), `px` its size (ui_text.hpp): `x` is its
    // left (align 0), middle (1) or right (2); `cy` the middle of its capitals. Returns the width drawn.
    float ui_text(float x, float cy, float px, const std::string& s, uint32_t argb, int align = 0);
    // Drawing only inside `where` until clip(nullptr).
    void clip(const Rect* where);
    // The menu's pictures (the ROM's art, rom_art.hpp): `slot` 0-8, 0xAARRGGBB rows (w = 0: none). Drawn with sharp
    // pixels, `alpha` over the picture's own.
    // `smooth`: an already enlarged picture (the adventure menu's xBR atlas), drawn smooth at any size (with smaller
    // copies for drawing it smaller). max_texture(): the largest picture the GPU takes (0 before begin()).
    // `look`: kPixels, its own pixels sharp at any size, a whole number of times larger or not; kDrawing, a smooth one
    // whose edges keep their colour (one of our drawings).
    enum class UiImageLook { kPlain, kPixels, kDrawing };
    void set_ui_image(int slot, int w, int h, const uint32_t* argb, bool smooth = false, UiImageLook look = UiImageLook::kPlain);
    int max_texture() const { return max_texture_; }
    void ui_image(int slot, const Rect& where, float alpha = 1.0f);
    bool has_ui_image(int slot) const { return slot >= 0 && slot < kUiImages && ui_image_tex_[slot]; }
    // A part of one (u0, v0)-(u1, v1), 0-1 across it: a cell of a picture of many (the trophy icons).
    // Turned by `angle` (radians, clockwise) about its middle.
    void ui_image_part(int slot, const Rect& where, float u0, float v0, float u1, float v1, float alpha = 1.0f, float angle = 0);
    // All that is drawn from here on `alpha` as strong and `dy` pixels lower, until it is called again (1, 0: as it is;
    // begin() sets that). The menu fading in.
    void ui_layer(float alpha, float dy);
    void end();
    void flush();  // (what is drawn, to the GPU: end() comes later)
    // What is drawn so far this picture, the whole window (before end(): a scripted run's picture of a menu drawn
    // over the game). 0xAARRGGBB rows, top to bottom.
    bool read_window(std::vector<uint32_t>& out, int& width, int& height);
    // How long the last end()'s swap took (ms): long when the GPU is behind (the frame timing log, perf_log.hpp).
    double last_swap_ms() const { return swap_ms_; }

    // Save state pictures: both screens (256 x 384, 0xAARRGGBB, top then bottom) of slot 0-11, kept in a texture;
    // thumbnail() draws one screen of one (layer 0 top, 1 bottom).
    void set_thumbnail(int slot, const uint32_t* pixels);
    void thumbnail(int slot, int layer, const Rect& where);

    // Both screens of `frame`, stacked (top then bottom), at the renderer's resolution, as 0xAARRGGBB rows.
    bool read_screens(const ntr::Frame& frame, std::vector<uint32_t>& out, int& width, int& height);
    // One screen of `frame` for the launcher continue picture (continue_capture.hpp): the renderer picture already
    // in hand, composited offscreen with its vector HD text (which the renderer picture does not contain: HD text
    // on skips the DS bitmap letters), on a canvas of at least 4x and never below the renderer's own resolution.
    // Nothing is reconfigured, no emulated frame runs, and the window is not touched. A widescreen picture is whole
    // only when this screen is the wide one, else its middle 256 DS pixels. False: no picture (the caller falls
    // back), never a failed save.
    bool read_continue_screen(const ntr::Frame& frame, int layer, std::vector<uint32_t>& out, int& width, int& height);

private:
    struct FilterProgram {
        unsigned program = 0;
        int u_view = -1, u_shift = -1, u_tex = -1, u_layer = -1, u_swap = -1, u_fade = -1;
        int u_src = -1, u_grid = -1, u_dst = -1, u_opts = -1, u_crop = -1, u_tex_info = -1;
        bool tried = false;
    };
    const FilterProgram* ensure_filter_program(ScreenFilter filter);
    bool draw_screen_filtered(const Rect& where, float u0, float v0, float u1, float v1, int tex_w, int tex_h,
                              int grid_w, int grid_h, float layer_idx, int swap);
    void begin_to(unsigned framebuffer, int width, int height);  // begin(), into the window (0) or a framebuffer
    struct HdAtlasGlyph {
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
        int w = 0, h = 0, xoff = 0, yoff = 0;
        float advance = 0.0f;
        float pad = 0.0f;  // the empty edge each side of a thickened letter (atlas pixels)
        bool empty = true;
    };
    void quad(const Rect& r, float u0, float v0, float u1, float v1, float angle = 0);
    void reset_hd_atlas(float px_height);
    const HdAtlasGlyph* get_hd_glyph(uint16_t codepoint, bool thin = false);  // (`thin`: the font's own weight)
    const HdAtlasGlyph* ui_glyph(uint32_t codepoint, int px);  // (the menu's atlas: each size its own glyphs)
    static constexpr int kCrisp = 1 << 20;  // (added to `px`, which is then the capitals' height: crisp_bitmap()'s)
    struct LabelGlyph {
        HdAtlasGlyph g;
        float advance = 0;  // at the atlas's size
    };
    const LabelGlyph* get_label_glyph(uint32_t codepoint);

    SDL_Window* window_ = nullptr;
    SDL_GLContext context_ = nullptr;
    void check_lost() const;
    mutable bool lost_ = false;
    int swaps_ = 0;  // (since the context was last looked at: end)
    std::string version_;
    static constexpr int kThumbLayers = 30;  // (12 slots and 3 autosaves)
    static constexpr int kHdAtlasSize = 1024;
    unsigned program_ = 0, vao_ = 0, vbo_ = 0, soft_tex_ = 0, font_tex_ = 0, hd_font_tex_ = 0, read_fbo_ = 0, thumb_tex_ = 0;
    // hold_wide(): each screen's last wide picture, a one-layer texture each (an Adreno 710 driver copies nothing into
    // a second layer), and a framebuffer to copy with
    unsigned held_tex_[2] = {0, 0}, held_fbo_ = 0;
    unsigned wait_tex_ = 0;  // (the touch screen's, waiting for the top one's: hold_wide's `pair`)
    bool waiting_ = false;
    int held_w_ = 0, held_h_ = 0, held_extra_ = 0;
    uint64_t held_at_[2] = {0, 0};  // (the tick each was kept at)
    // (hold_wide's `tick`: the pair at the new width, until it is whole)
    static constexpr int kNextSkip = 2, kNextMax = 20;
    bool hold_next(const ntr::Frame& frame, int w, int h, uint64_t tick);
    void drop_next();
    int ds_extra(const ntr::Frame& frame, bool from_held) const {
        return std::max(0, from_held && changing_ ? held_extra_ : frame.wide_extra);
    }
    unsigned next_tex_[2] = {0, 0};
    int next_w_ = 0, next_h_ = 0, next_extra_ = 0, next_run_ = 0;
    bool changing_ = false, next_touch_ = false;
    unsigned ahead_tex_[2][kAhead] = {};  // (keep_ahead, all of one size)
    bool ahead_have_[2][kAhead] = {};
    int ahead_w_ = 0, ahead_h_ = 0;
    void drop_ahead(bool delete_them);
    static constexpr int kBlurSteps = 4;
    unsigned blur_tex_[kBlurSteps] = {};  // backdrop()'s, each half the one before
    struct {
        float radius = 0, alpha = 0;
    } round_;  // (framed_screen: the next screen() with rounded corners at this alpha)
    unsigned kept_tex_ = 0;  // keep_screen()'s copy
    int kept_w_ = 0, kept_h_ = 0;
    float hd_atlas_px_ = 0.0f;
    int hd_pen_x_ = 1, hd_pen_y_ = 1, hd_row_h_ = 0;
    std::unordered_map<uint32_t, HdAtlasGlyph> hd_glyphs_;
    // The menu's text atlas (ui_text): glyphs by (size, codepoint), packed as they are first drawn; full, it starts
    // again. Its pictures: a texture each.
    static constexpr int kUiAtlasSize = 1024, kUiImages = 13;  // (the menu's, the prompt's bubble, the trophy icons, the shop's rupee, PH's adventure menu, temple timer and its hourglass, the adventure menus' drawings)
    unsigned ui_font_tex_ = 0;
    int ui_pen_x_ = 1, ui_pen_y_ = 1, ui_row_h_ = 0;
    std::unordered_map<uint64_t, HdAtlasGlyph> ui_glyphs_;
    unsigned ui_image_tex_[kUiImages] = {};
    int ui_image_w_[kUiImages] = {};
    bool ui_image_smooth_[kUiImages] = {};
    UiImageLook ui_image_look_[kUiImages] = {};
    int max_texture_ = 0;
    int u_rect_ = -1, u_radius_ = -1, u_border_ = -1, u_image_ = -1;
    // label(): its own atlas, capitals kLabelPx high, drawn scaled
    static constexpr int kLabelAtlas = 1024;
    static constexpr float kLabelPx = 56.0f;
    unsigned label_tex_ = 0;
    unsigned sprite_tex_ = 0, rom_font_tex_ = 0;
    int sprite_w_ = 0, sprite_h_ = 0;
    RomFont rom_font_;
    unsigned image_tex_[kImageSlots] = {};
    int image_w_[kImageSlots] = {}, image_h_[kImageSlots] = {};
    int label_pen_x_ = 1, label_pen_y_ = 1, label_row_h_ = 0;
    float label_scale_ = 0;  // font units to atlas pixels
    std::unordered_map<uint32_t, LabelGlyph> label_glyphs_;
    std::vector<HdGlyph> hd_scratch_;
    std::vector<float> hd_xs_, hd_adv_, hd_left_;  // (each letter's place; the pale box's laid out again: hd_layout.hpp)
    mutable unsigned checked_frame_texture_ = 0;
    mutable bool checked_frame_texture_valid_ = true;
    int u_view_ = -1, u_mode_ = -1, u_layer_ = -1, u_color_ = -1, u_tex_ = -1, u_font_ = -1;
    int u_swap_ = -1, u_fade_ = -1, u_shift_ = -1;
    float shift_ = 0, fade_ = 1.0f;  // (ui_layer's dy and fade)
    int width_ = 1, height_ = 1;
    bool offscreen_ = false;
    ScreenFilter screen_filter_ = ScreenFilter::None;
    float filter_strength_ = 1.0f;
    bool flat_ = false;
    Rect over_;            // (BentOver)
    float over_bend_ = 0;
    FilterProgram filter_programs_[kScreenFilterCount]{};
    GlUpscaler upscaler_;
    bool gpu_ok_ = false;
    int errors_logged_ = 0;
    bool vsync_asked_ = false, vsync_ = false;
#ifdef __ANDROID__
    static constexpr int kVertices = 6;  // (written again for each quad)
#else
    static constexpr int kVertices = 6 * 4096;
#endif
    int vertex_at_ = 0;  // vertices(): the next free one
    int vertices(const float* v, int count);
    double swap_ms_ = 0;  // the last SDL_GL_SwapWindow (the frame timing log)
#ifdef NTR_METAL
    struct MetalImpl;
    std::unique_ptr<MetalImpl> mtl_;
#endif
};

// The GL context attributes, set before the window is made (Android picks the surface's format then).
void set_gl_attributes();

#ifdef NTR_METAL
void attach_metal_view(SDL_Window* window);
void detach_metal_view(SDL_Window* window);
#else
inline void attach_metal_view(SDL_Window*) {}
inline void detach_metal_view(SDL_Window*) {}
#endif

}  // namespace ntr
