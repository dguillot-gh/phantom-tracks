// Phantom Tracks - the Single layout's pieces drawn from layer renders (single_layers.hpp): the message box cut out of
// the other screen and put over the field (LinkFarore's single.c, message_box and its placing; PH-PC-Recomp 4797c2a,
// GPL-2.0-or-later; rewritten for the GPU: drawn from the layer's texture, not copied).
#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "choice_select.hpp"
#include "menu_keys.hpp"
#include "gl_present.hpp"
#include "rom_art.hpp"
#include "single_layers.hpp"
#include "single_screen.hpp"
#include "vehicle_hints.hpp"
#include "aim_hint.hpp"
#include "notice.hpp"

namespace ntr {

// The rows of the first and last HD line on `layer` (DS pixels; -1 when none): where a message's lines are when the
// game's own letters are not drawn.
inline void hd_text_rows(int layer, int* first, int* last) {
    static thread_local std::vector<HdGlyph> glyphs;
    glyphs.clear();
    game::hd_text_draw_list(layer, glyphs);
    *first = *last = -1;
    for (const HdGlyph& g : glyphs) {
        if (g.ds_drawn) continue;  // (in the picture, so the finder sees its rows there)
        const int top = int(g.ds_y) + 2, bottom = int(g.ds_y + g.baseline);
        *first = *first < 0 ? top : std::min(*first, top);
        *last = std::max(*last, bottom);
    }
}

// The Single layout's message box, kept by the game thread: the job it reads, the box found in its last picture.
struct SingleMessage {
    LayerJob job;
    MessageBoxFinder finder;
    MessageBoxCut cut;
    bool shown = false;
    bool empty = false;  // that screen shows nothing (a boss's lair before the fight): no map
    // Once a game frame, in the Field scene: asks for the other screen's picture (2D, no backdrop, read back) and looks
    // for a message in the one this frame brought. Outside Field (or software renderer) none.
    void update(LayerWants& wants, const Frame& frame, bool field, bool count_game_frame) {
        if (!field || !frame.gl_texture) {
            shown = empty = false;
            return;
        }
        job = LayerJob{engine_of_screen(0, frame.wide_layer), LayerJob::ALL, false, false, true};
        wants.add(job);
        if (!count_game_frame) return;
        int width = 0;
        const uint32_t* px = find_layer_pixels(frame, job, &width);
        shown = false;
        const TopKind kind = px ? classify_top(px, width) : TopKind::Picture;
        if (px) empty = kind == TopKind::Empty;
        if (px && kind == TopKind::Text) {
            int first = -1, last = -1;
            hd_text_rows(0, &first, &last);
            cut = finder.find(px, width, first, last);
            shown = cut.ok;
        }
    }
    Rect place(const Rect& picture) const { return place_message_box(picture, cut.w, cut.h + cut.extra); }
};

// Draws the box `cut` of the screen-0 layer picture `job` at `where` (place_message_box), its mirrored rows under it,
// and the screen's HD letters placed with it, kept to the box. `top_extra`: the widescreen extra of that screen's
// picture (0 unless engine A is on it). False when the frame has no such picture (nothing drawn).
inline bool draw_message_box(GlPresenter& gl, const Frame& frame, const LayerJob& job, const MessageBoxCut& cut,
                             const Rect& where, bool smooth, int top_extra) {
    const int index = find_layer(frame, job);
    if (index < 0 || !cut.ok || where.w <= 0) return false;
    const float s = where.w / float(cut.w);
    const float u0 = float(cut.x0) / 256.0f, u1 = float(cut.x0 + cut.w) / 256.0f;
    const float v0 = float(cut.y0) / 192.0f, v1 = float(cut.y0 + cut.h) / 192.0f;
    const Rect box{where.x, where.y, where.w, float(cut.h) * s};
    if (!gl.layer(frame, index, box, smooth, false, u0, v0, u1, v1, 0.98f)) return false;
    if (cut.extra > 0)  // (the top rows upside down: the lower border)
        gl.layer(frame, index, {where.x, box.y + box.h, where.w, float(cut.extra) * s}, smooth, false, u0,
                 float(cut.y0 + cut.extra) / 192.0f, u1, v0, 0.98f);
    const float e = float(top_extra);
    const Rect whole{where.x - (float(cut.x0) + e) * s, where.y - float(cut.y0) * s, (256.0f + 2 * e) * s, 192.0f * s};
    gl.draw_hd_text(0, whole, top_extra, nullptr, 0, &box);
    return true;
}

// Top text on touch: the top screen without its sprites (its backgrounds and backdrop), asked for while the
// setting is on. The white speech bubble and the text canvas are sprites, so drawing this picture over a
// dialogue box's place leaves what the box was covering, and nothing else on the screen changes.
inline LayerJob top_without_sprites(const Frame& frame) {
    return LayerJob{engine_of_screen(0, frame.wide_layer), uint8_t(LayerJob::ALL & ~LayerJob::OBJ), true, false,
                    false};
}

// The top screen's dialogue boxes taken out of a picture of it already drawn at `whole` (where its whole
// 256 x 192 is, widescreen sides not counted), kept to `clip` when given: their words are the subtitles on the
// touch screen, so the now-empty white box does not stay on the minimap (a warning at sea, a talk on the train).
// Only boxes dialogue_boxes() names, and only with that layer picture in hand (the software renderer, or the
// first frame: false, and the caller letters the box instead of leaving it empty). True: a box was taken out,
// so the caller does not letter that screen's text there either. (relocated_boxes: those boxes, and the layer picture
// without them, -1 for none.)
inline int relocated_boxes(const Frame& frame, std::vector<DialogueBox>& boxes) {
    // The canvases, not the letters: a bubble is drawn before its first letters and stands empty between
    // pages, and finding it by its glyphs let it show for those frames.
    static thread_local std::vector<TextBox> canvases;
    canvases.clear();
    game::text_boxes(0, canvases);
    // (and the bubble's own sprites: it fades in before its canvas is made, and goes a frame after it)
    TextBox b;
    boxes = covered_boxes(canvases, game::top_speech_bubble(b) ? &b : nullptr);
    const int index = boxes.empty() ? -1 : find_layer(frame, top_without_sprites(frame));
    // (a layer picture is made before the screen's fade: in a fade it would stand out, so the box is lettered)
    return master_fade(frame, engine_of_screen(0, frame.wide_layer)) < 1.0f ? -1 : index;
}
inline bool hide_relocated_boxes(GlPresenter& gl, const Frame& frame, const Rect& whole, bool smooth,
                                 const Rect* clip = nullptr) {
    std::vector<DialogueBox> boxes;
    const int index = relocated_boxes(frame, boxes);
    if (index < 0 || whole.w <= 0 || whole.h <= 0) return false;
    if (clip) gl.clip(clip);
    const GlPresenter::BentOver bent(gl, clip ? *clip : whole);
    for (const DialogueBox& b : boxes) {
        const Rect r{whole.x + b.x0 / 256.0f * whole.w, whole.y + b.y0 / 192.0f * whole.h,
                     (b.x1 - b.x0) / 256.0f * whole.w, (b.y1 - b.y0) / 192.0f * whole.h};
        gl.layer(frame, index, r, smooth, false, b.x0 / 256.0f, b.y0 / 192.0f, b.x1 / 256.0f, b.y1 / 192.0f);
    }
    if (clip) gl.clip(nullptr);
    return true;
}

// The Single layout's minimap: the top screen's map (without its parchment margin), framed, at `r`, with that
// screen's HD text placed on the whole screen and kept to the part shown (single_map_screen_rect). `subtitles`:
// its dialogue is on the touch screen, so its white box is left out of the minimap (relocated_boxes) and not lettered
// there; without that picture the box is lettered rather than left empty. (Its place is drawn from the other picture
// in the first place: the minimap is a little see-through, and a patch over it was a brighter band across the map.)
// `unit`: the window's height; `alpha`: see MiniMapFade. `left_out`: the game drew that screen without the message in
// the first place, so there is no box to take out.
inline void draw_single_minimap(GlPresenter& gl, const Frame& frame, const Rect& r, bool subtitles, float unit,
                                float alpha, bool left_out = false, float labels = 0.5f) {
    const Rect whole = single_map_screen_rect(r);
    std::vector<DialogueBox> boxes;
    const int index = subtitles && !left_out ? relocated_boxes(frame, boxes) : -1;
    Rect inside;
    if (index >= 0) {  // (more than one: the place of them all)
        DialogueBox b = boxes[0];
        for (const DialogueBox& o : boxes)
            b = {std::min(b.x0, o.x0), std::min(b.y0, o.y0), std::max(b.x1, o.x1), std::max(b.y1, o.y1)};
        inside = {whole.x + b.x0 / 256.0f * whole.w, whole.y + b.y0 / 192.0f * whole.h, (b.x1 - b.x0) / 256.0f * whole.w,
                  (b.y1 - b.y0) / 192.0f * whole.h};
    }
    gl.framed_screen(frame, 0, r, unit, alpha, false, false, kSingleMapV0, kSingleMapV1, kSingleMapU0, kSingleMapU1,
                     index >= 0 ? &inside : nullptr, index);
    if (alpha < labels) return;  // (its labels are not faded: fainter than this it has none)
    if (index < 0 && !left_out) gl.draw_hd_text(0, whole, 0, nullptr, 0, &r);
}

// A key hint: the small messages' box (notice.hpp) in the game's colours, `h` high, with the control's keycap (`key`; none when empty: a tap on it)
// and what it does; a button's icon (button_icons.hpp) is drawn as it is, without the keycap. Returns the width (with
// `draw` false, only that).
// `key2`: a second keycap after the word.
inline float hint_pill(GlPresenter& gl, float x, float y, float h, const std::string& key, const std::string& word,
                       float alpha = 1.0f, bool draw = true, const std::string& key2 = {}) {
    const float pad = h * 0.2f, cap = h * 0.36f, kcap = h * 0.30f, kh = h * 0.70f;
    const bool icon = icons::starts_with_icon(key);
    const float icap = kh / icons::kTimesCapital;  // (the icon as tall as the keycap)
    const float kw = key.empty() ? 0.0f
                     : icon      ? gl.label(0, 0, icap, key, 0, 0, 0, 0, 1, false)
                                 : gl.label(0, 0, kcap, key, 0, 0, 0, 0, 1, false) + h * 0.36f;
    const float ww = gl.label(0, 0, cap, word, 0, 0, 0, 0, 1, false);
    const float kw2 = key2.empty() ? 0.0f : gl.label(0, 0, kcap, key2, 0, 0, 0, 0, 1, false) + h * 0.36f;
    const float w = pad + (kw > 0 ? kw + pad : 0.0f) + ww + pad + (kw2 > 0 ? kw2 + pad : 0.0f);
    if (!draw || ww <= 0) return ww > 0 ? w : 0.0f;
    const auto a = [&](uint32_t argb) { return (uint32_t(float(argb >> 24) * alpha) << 24) | (argb & 0xFFFFFFu); };
    const notice::Look& look = notice::hint_look();
    notice::plate(gl, x, y, w, h, look, alpha);
    const auto keycap = [&](float at, float width, const std::string& name) {
        const float ky = y + (h - kh) / 2;
        gl.round_box({at, ky + kh * 0.08f, width, kh}, kh * 0.22f, a(0xBE15130Fu));
        gl.round_box({at, ky, width, kh * 0.92f}, kh * 0.22f, a(0xFFEDE6D2u));
        gl.label(at + h * 0.18f, ky + (kh * 0.92f - kcap) / 2, kcap, name, 0xFF2A241Au, 0, 0, 0, alpha);
    };
    float cx = x + pad;
    if (kw > 0 && icon) {
        gl.label(cx, y + (h - icap) / 2, icap, key, look.ink, 0, 0, 0, alpha);
        cx += kw + pad;
    } else if (kw > 0) {
        keycap(cx, kw, key);
        cx += kw + pad;
    }
    gl.label(cx, y + (h - cap) / 2, cap, word, look.ink, 0, 0, 0, alpha);
    if (kw2 > 0) keycap(cx + ww + pad, kw2, key2);
    return w;
}

// What the buttons do while an item is aimed (aim_hint.hpp): a row of these key hints, as high as the minimap's.
inline void draw_aim_hint(GlPresenter& gl, const Rect& picture, const std::vector<AimHintPart>& parts, const Rect& keep_off) {
    if (parts.empty()) return;
    float h = std::min(picture.h, picture.w * 0.75f) * 0.062f;  // (a phone held upright: by its width)
    const auto wide = [&](float high) {
        float w = -high * 0.25f;
        for (const AimHintPart& p : parts) {
            const float one = hint_pill(gl, 0, 0, high, p.key, p.word, 1, false);
            if (one <= 0) return 0.0f;  // (no HD font)
            w += one + high * 0.25f;
        }
        return w;
    };
    float w = wide(h);
    if (w <= 0) return;
    if (const float most = picture.w * 0.92f; w > most) h *= most / w, w = wide(h);
    const Rect r = aim_hint_rect(picture, w, h, keep_off);
    if (r.w <= 0) return;
    float x = r.x;
    for (const AimHintPart& p : parts) x += hint_pill(gl, x, r.y, h, p.key, p.word, 0.9f) + h * 0.25f;
}

// The controls the key hints name (the window's thread works them out, as the title's Start): "" for none (touch:
// the hint is tapped). `act`: the A button's name with Button actions (the action prompt's "Space Read"). `zelda`:
// Spirit Tracks' Phantom Zelda key, with a controller its LT too ("R/LT"). With Button icons each is its icon.
struct HintKeys {
    std::string map, hide, act, back, zelda;
    std::string call, call_word;  // Spirit Tracks: how Zelda is called, "LT" and "+ Down: call" ("" when it cannot be)
    std::string stay, stay_word;  // ...and told to stay, "LT" and "+ Up: stay"
    std::string place;  // (not the Single layout's: the minimap's edit mode, its whole line, minimap_draw.hpp)
    std::string floors;  // Phantom Hourglass: what opens the temple hall's floors ("" on a phone without a controller:
                         // arrows to tap)
    MenuKeys menu;           // (nor these: the Adventure menu's and the quick wheel's, menu_keys.hpp)
    VehicleHintKeys vehicle; // (nor these: the ship's and the train's, vehicle_hints.hpp)
    AimHintKeys aim;         // (nor these: a boomerang aimed at several targets, aim_hint.hpp)
    bool hide_hold = false;  // `hide` is held, not pressed (a controller's L3: a tap is the map, a hold the minimap)
    bool operator==(const HintKeys&) const = default;
};

// The field's key hints beside its minimap: "Map" (look at the map) and "Hide" / "Show" (the minimap), their places
// added to `hits`, and the minimap's own (a tap on it swaps to the map). `mini_on`: the player's minimap setting.
// `shown`, 0..1: less while they step aside for the game's words (text_over_map). `pills`: the Minimap hints setting;
// off, the minimap itself is still tapped. `item`: the equipped item as shown, kept clear (place_mini_hints).
// `aside`: the minimap is out of the way (MiniMapFade::aside), so not there to tap, nor are its pills, which go with it.
inline void draw_mini_hints(GlPresenter& gl, const SingleViews& s, bool mini_on, const HintKeys& keys, HintHits& hits,
                            float shown = 1.0f, bool pills = true, const Rect& item = {}, bool aside = false) {
    const float h = s.picture.h * 0.062f;
    if (h <= 0 || s.mini.w <= 0 || shown < 0.02f) return;
    add_single_map_hit(s, mini_on, hits, aside);  // (before the font is needed, and before the pills: a pill on top wins)
    if (!pills) return;
    const char* word = keys.hide_hold ? (mini_on ? "Hold: Hide" : "Hold: Show") : mini_on ? "Hide" : "Show";
    const float wm = hint_pill(gl, 0, 0, h, keys.map, "Map", 1, false);
    const float wh = hint_pill(gl, 0, 0, h, keys.hide, word, 1, false);
    if (wm <= 0) return;  // (no HD font)
    const MiniHintRects r = place_mini_hints(s, mini_on && s.mini_shown, wm, wh, h, item);
    const float alpha = (mini_on && s.mini_shown ? 0.9f : 0.75f) * shown;
    hint_pill(gl, r.map.x, r.map.y, h, keys.map, "Map", alpha);
    hint_pill(gl, r.hide.x, r.hide.y, h, keys.hide, word, alpha);
    if (aside && s.mini_shown) return;
    hits.add(r.map, HintAction::Map);
    hits.add(r.hide, HintAction::Hide);
}

// The menu board and the file select (his single.c: the two-screen menu and file select scenes; rewritten). The game
// thread asks for their layer renders, judges the pictures the frame brought, keeps them, and draws the scene.
class SingleBoards {
public:
    // `menu_possible`: in play, engine A on the top screen, not two-screen 3D. `fs_possible`: the file select's mode.
    // `ph`: Phantom Hourglass (its file select board is the touch screen's BG2; Spirit Tracks' its BG3).
    void want(LayerWants& wants, const Frame& f, bool menu_possible, bool fs_possible, bool ph) {
        menu_ok_ = fs_ok_ = false;
        ph_ = ph;
        if (menu_possible) {
            a2d_ = LayerJob{0, LayerJob::BG1 | LayerJob::BG2 | LayerJob::BG3 | LayerJob::OBJ, false, false, true};
            menu_ok_ = true;
            for (int k = 0; k < 2; k++) {
                const int e = engine_of_screen(k, f.wide_layer), bg = backdrop_bg(f, e);
                if (bg < 0) {
                    menu_ok_ = false;
                    break;
                }
                uint8_t content = uint8_t(LayerJob::ALL & ~(1 << bg));
                if (engine_has_3d(f, e)) content = uint8_t(content & ~LayerJob::BG0);
                mb_[k] = LayerJob{e, uint8_t(1 << bg), false, false, true};
                mc_[k] = LayerJob{e, content, false, false, true};
            }
            mobj_ = LayerJob{engine_of_screen(1, f.wide_layer), LayerJob::OBJ, false, false, true};
            photo_ = !ph && menu_ok_ && lone_picture(f, mb_[0].engine);
            if (menu_ok_)
                for (const LayerJob& j : {a2d_, mb_[0], mb_[1], mc_[0], mc_[1], mobj_}) wants.add(j);
        }
        if (fs_possible) {
            const int te = engine_of_screen(1, f.wide_layer), oe = engine_of_screen(0, f.wide_layer);
            const int board = ph ? LayerJob::BG2 : LayerJob::BG3;
            fsbg_ = LayerJob{te, uint8_t(board), false, false, true};
            // (Spirit Tracks' frieze is two backgrounds, 1 and 2, the second carrying the part that has scrolled in)
            fstop_ = LayerJob{oe, uint8_t(LayerJob::BG0 | LayerJob::BG1 | LayerJob::BG3 | LayerJob::OBJ |
                                          (ph ? 0 : LayerJob::BG2)), false, false, true};
            fstouch_ = LayerJob{te, uint8_t(LayerJob::ALL & ~board & ~(ph ? 0 : LayerJob::BG2)), false, false, false};
            fs_ok_ = true;
            for (const LayerJob& j : {fsbg_, fstop_, fstouch_}) wants.add(j);
        }
    }

    // Once a game frame: whether the pictures this frame brought are a menu board / the file select (his tests). A frame
    // that brought none (the GPU is behind) changes nothing.
    void judge(const Frame& f, bool count_game_frame) {
        if (!count_game_frame) return;
        if (!menu_ok_) {
            board_seen_.reset();
        } else {
            int w[6] = {};
            const uint32_t* px[6];
            const LayerJob jobs[6] = {a2d_, mb_[0], mb_[1], mc_[0], mc_[1], mobj_};
            bool all = true, fresh = false;
            for (int i = 0; i < 6; i++) {
                const Frame::LayerPicture* p = find_layer_read(f, jobs[i]);
                px[i] = p ? p->pixels : nullptr;
                w[i] = p ? p->pixels_width : 0;
                all = p && all;
                fresh = (p && p->pixels_new) || fresh;
            }
            if (!all) {
                board_seen_.skip();
            } else if (fresh) {
                const bool seen = coverage_pct(px[0], w[0], 2) > 70 && coverage_pct(px[1], w[1], 4) >= 95 &&
                                  coverage_pct(px[2], w[2], 4) >= 95;
                board_seen_.frame(seen);
                if (seen) {
                    copy_ds256(px[2], w[2], mb_px_[1]), copy_ds256(px[4], w[4], mc_px_[1]);
                    // (a letter's photo is no wallpaper: whole in the top screen's place, on the board as it was)
                    copy_ds256(px[photo_ ? 1 : 3], w[photo_ ? 1 : 3], mc_px_[0]);
                    if (!photo_) copy_ds256(px[1], w[1], mb_px_[0]);
                    else if (mb_px_[0].empty()) mb_px_[0] = mb_px_[1];
                    copy_ds256(px[5], w[5], obj_px_);
                    board_dirty_ = true;
                }
            }
        }
        if (!fs_ok_) {
            fs_seen_.reset();
        } else {
            int tw = 0;
            const Frame::LayerPicture* bg = find_layer_read(f, fsbg_);
            const uint32_t* top = find_layer_pixels(f, fstop_, &tw);
            if (!bg) {
                fs_seen_.skip();
            } else if (bg->pixels_new) {
                // (his: 15/16 of it opaque; Spirit Tracks' board is the DS's 256 pixels, whatever the picture's width)
                fs_seen_.frame(coverage_pct(bg->pixels, bg->pixels_width, 4, ph_, true) >= 94);
            }
            if (top) logo_ok_ = content_box(top, tw, &logo_[0], &logo_[1], &logo_[2], &logo_[3]);
        }
    }

    bool board() const { return board_seen_.on(3) && !mb_px_[0].empty(); }
    bool file_select() const { return fs_seen_.on(3); }
    // Where the file select's last picture has the top screen: `screen` its whole 256 x 192, `shown` the part drawn. Its
    // HD text ("Enter a name.", "Choose a mode to play.") goes there. False: nothing of it was drawn.
    bool top_screen(Rect& screen, Rect& shown) const {
        screen = fs_top_.screen, shown = fs_top_.shown;
        return shown.w > 0 && shown.h > 0;
    }

    // Draws the scene's pictures (Board, FileSelect) under the screens' HD text, which the frontend draws at
    // s.views.top / .bottom as usual. The menu board's corner buttons go to `moved`.
    void draw(GlPresenter& gl, const Frame& f, const SingleViews& s, bool smooth, MovedPieces& moved) {
        moved.clear();
        if (s.scene == SingleScene::Board) draw_board(gl, s, smooth, moved);
        else if (s.scene == SingleScene::FileSelect) draw_file_select(gl, f, s, smooth);
    }

private:
    void draw_board(GlPresenter& gl, const SingleViews& s, bool smooth, MovedPieces& moved) {
        const float sc = s.board_scale;
        if (sc <= 0 || mb_px_[0].empty()) return;
        const int W = s.board_w, H = s.board_h;
        const bool rebuild = board_dirty_ || W != built_w_ || H != built_h_;
        if (rebuild) {
            build_board(mb_px_[0].data(), 256, mb_px_[1].data(), 256, W, H, board_px_);
            // The touch screen's corner buttons (Back, Exit) go to the board's corners, out of its panel.
            panel_ = mc_px_[1];
            for (int side = 0; side < 2; side++) {
                corner_[side] = corner_button(obj_px_.data(), 256, side == 1, mask_);
                if (!corner_[side].ok) continue;
                const CornerPiece& c = corner_[side];
                const int w = c.x1 - c.x0, h = 192 - c.y0;
                button_px_[side].assign(size_t(w) * size_t(h), 0);
                for (int y = c.y0; y < 192; y++)
                    for (int x = c.x0; x < c.x1; x++)
                        if (mask_[size_t(y * 256 + x)]) {
                            button_px_[side][size_t((y - c.y0) * w + (x - c.x0))] = obj_px_[size_t(y * 256 + x)];
                            panel_[size_t(y * 256 + x)] = 0;
                        }
            }
            // (Spirit Tracks: what the DS cut at its screens' edges, the page tabs, fades out as if under the board)
            if (!ph_)
                for (int y = 0; y < 192; y++)
                    for (int k = 0; k < 10; k++)
                        for (int side = 0; side < 2; side++) {
                            uint32_t& p = panel_[size_t(y * 256 + (side ? 255 - k : k))];
                            const uint32_t a = p >> 24;
                            if (a) p = (p & 0xFFFFFFu) | std::max(1u, a * uint32_t(k + 1) / 11u) << 24;
                        }
        }
        gl.image(0, rebuild ? board_px_.data() : nullptr, W, H, {0, 0, float(W) * sc, float(H) * sc}, smooth);
        gl.image(1, rebuild ? mc_px_[0].data() : nullptr, 256, 192, s.views.top, smooth);
        gl.image(2, rebuild ? panel_.data() : nullptr, 256, 192, s.views.bottom, smooth);
        const float m = s.picture.h * 0.035f;
        for (int side = 0; side < 2; side++) {
            if (!corner_[side].ok) continue;
            const CornerPiece& c = corner_[side];
            const int w = c.x1 - c.x0, h = 192 - c.y0;
            const Rect r{side ? s.picture.w - m - float(w) * sc : m, s.picture.h - m - float(h) * sc, float(w) * sc,
                         float(h) * sc};
            gl.image(3 + side, rebuild ? button_px_[side].data() : nullptr, w, h, r, smooth);
            moved.add(c.x0, c.y0, c.x1, 192, r);
        }
        board_dirty_ = false, built_w_ = W, built_h_ = H;
    }

    void draw_file_select(GlPresenter& gl, const Frame& f, const SingleViews& s, bool smooth) {
        const float cw = s.picture.w, ch = s.picture.h;
        fs_top_ = {};
        const int bi = find_layer(f, fsbg_);
        if (bi >= 0 && f.layer[bi].width > 0) {
            const int bw = f.layer[bi].width;
            if (ph_) {  // (the wood, scaled to cover the window: a tiled one would repeat its grain)
                const float bs = std::max(ch / 192.0f, cw / float(bw));
                gl.layer(f, bi, {(cw - float(bw) * bs) * 0.5f, (ch - 192.0f * bs) * 0.5f, float(bw) * bs, 192.0f * bs},
                         smooth, true);
            } else {
                // (Spirit Tracks' triangles repeat within 16 pixels: one period from the middle, tiled across at full
                // height so the zigzags stay the board's top and bottom edges; its ends darkened as the DS panel's)
                const float bs = ch / 192.0f, tw = 16.0f * bs;
                const float u0 = (float(bw) * 0.5f - 8.0f) / float(bw), u1 = (float(bw) * 0.5f + 8.0f) / float(bw);
                float x = cw * 0.5f - tw * 0.5f;
                while (x > 0) x -= tw;
                for (; x < cw; x += tw) gl.layer(f, bi, {x, 0, tw, ch}, smooth, true, u0, 0, u1, 1);
                const float ew = cw * 0.10f;
                constexpr int kBands = 16;
                for (int k = 0; k < kBands; k++) {
                    const float t = 1.0f - (float(k) + 0.5f) / kBands, a = 0.25f * t * t;
                    const uint32_t c = (uint32_t(a * 255.0f) << 24) | 0x0E2A10u;
                    gl.fill({ew * float(k) / kBands, 0, ew / kBands + 0.5f, ch}, c);
                    gl.fill({cw - ew * float(k + 1) / kBands - 0.5f, 0, ew / kBands + 0.5f, ch}, c);
                }
            }
        }
        if (const int ti = find_layer(f, fstouch_); ti >= 0) gl.layer(f, ti, s.views.bottom, smooth);
        // The top screen's picture (Phantom Hourglass's logo, Spirit Tracks' frieze), cut to what it shows, beside or
        // above the list, no bigger than a little over the list's scale.
        const int oi = find_layer(f, fstop_);
        if (oi < 0 || !logo_ok_) return;
        const int x0 = logo_[0], y0 = logo_[1], w = logo_[2] - logo_[0], h = logo_[3] - logo_[1];
        if (w <= 0 || h <= 0) return;
        const Rect& a = s.views.top;
        const float ts = s.views.bottom.w / 256.0f;
        const float ls = std::min({a.w / float(w), a.h / float(h), ts * 1.15f});
        if (ls <= 0) return;
        const float lx = s.side ? a.x + (a.w - float(w) * ls) * 0.5f : (cw - float(w) * ls) * 0.5f;
        const float ly = s.side ? (ch - float(h) * ls) * 0.46f : a.y + (a.h - float(h) * ls) * 0.5f;
        if (!ph_) {  // (the frieze's window: a dark wooden frame with a shadow, like the file panels)
            const float fr = ls * 4.0f, r = ls * 3.0f;
            gl.round_box({lx - fr + ls * 3, ly - fr + ls * 4, float(w) * ls + 2 * fr, float(h) * ls + 2 * fr}, r,
                         0x5A0A1A08u);
            gl.round_box({lx - fr, ly - fr, float(w) * ls + 2 * fr, float(h) * ls + 2 * fr}, r, 0xFF4A2A12u);
        }
        gl.layer(f, oi, {lx, ly, float(w) * ls, float(h) * ls}, smooth, false, float(x0) / 256.0f, float(y0) / 192.0f,
                 float(x0 + w) / 256.0f, float(y0 + h) / 192.0f);
        fs_top_ = cut_screen_place(lx, ly, ls, x0, y0, w, h);
    }

    bool ph_ = true, menu_ok_ = false, fs_ok_ = false;
    LayerJob a2d_, mb_[2], mc_[2], mobj_, fsbg_, fstop_, fstouch_;
    Recently board_seen_, fs_seen_;
    std::vector<uint32_t> mb_px_[2], mc_px_[2], obj_px_, board_px_, panel_, button_px_[2];
    std::vector<uint8_t> mask_;
    CornerPiece corner_[2];
    bool board_dirty_ = false, logo_ok_ = false;
    bool photo_ = false;  // the top screen is a letter's photo (lone_picture)
    int built_w_ = 0, built_h_ = 0, logo_[4] = {};
    CutScreen fs_top_;
};

// ---- The shop monitor (his ledger: place_ledger; PH-PC-Recomp 4797c2a, GPL-2.0-or-later; rewritten). The frontend
// gives what the game shows (the wares, their places on the touch screen, the wallet); this lays it out and draws it.

// A thing for sale: its item (ShopItem, zeldaret-ph ActorShopItemBase::mShopItemId), its place on the touch screen.
struct ShopRow {
    uint32_t id = 0;       // whose it is (the game's actor)
    int item = -1;
    int price = -1;        // rupees (-1 not known: none shown)
    ChoiceBox box;         // where the game takes a touch on it (DS pixels)
    int tap_x = 0, tap_y = 0;
    bool focus = false;    // the controller's selector is on it
    bool kept = false;     // `picture`: its place in the kept picture of the counter (ShopPictures, shop_select.hpp)
    ChoiceBox picture;
};
struct ShopState {
    std::vector<ShopRow> wares;  // left to right on the counter
    bool picked = false;         // one is held up: Buy, Put back
    bool resting = false;        // the counter is as the boxes have it: none held up, the camera still
    int buy_x = -1, buy_y = 0, back_x = -1, back_y = 0;  // the game's buttons (DS pixels; -1 none)
    int rupees = -1;             // the wallet (-1 not known)
    bool talking = false;        // a message is up: a press turns its page
};

constexpr int kShopRupeeSlot = 8;  // (the presenter's UI image: the menu's pictures, the prompt's bubble and the trophy
                                   // icons are the others)
// The game's green rupee in `box`, kept to its shape, given to the presenter the first time the shop is drawn (so PC
// and the phones draw it alike, from this one place). Without it (a ROM it was not read from), the green mark that was
// there before, so a price is never a number on its own.
inline void draw_shop_rupee(GlPresenter& gl, const RomPicture& rupee, const Rect& box, float radius, float alpha = 1.0f) {
    if (!rupee.empty()) {
        if (!gl.has_ui_image(kShopRupeeSlot)) gl.set_ui_image(kShopRupeeSlot, rupee.w, rupee.h, rupee.argb.data());
        if (gl.has_ui_image(kShopRupeeSlot)) {
            gl.ui_image(kShopRupeeSlot, fit_picture(box, float(rupee.w), float(rupee.h)), alpha);
            return;
        }
    }
    gl.round_box(box, radius, (uint32_t(255 * alpha) << 24) | 0x2E9E44u);
}

// Draws the monitor. The shopkeeper: the top screen's middle (his crop, 51, 0, 154 x 140), `held_top` / `held_touch`
// as GlPresenter::screen's `held` (two-screen 3D). `box`: the message box picture (w x h, or none). The presses it
// takes go to `moved` (each at a point of the touch screen). `rupee`: the game's own, from the player's ROM
// (rom_art.hpp; empty: a green mark).
inline void draw_shop(GlPresenter& gl, const Frame& f, const SingleViews& s, const ShopState& st, const HintKeys& keys,
                      const uint32_t* box, int box_w, int box_h, bool box_new, bool smooth, bool held_top,
                      bool held_touch, const RomPicture& rupee, MovedPieces& moved) {
    moved.clear();
    const ShopGeo G = shop_geo(s.picture.w, s.picture.h);
    const float u = G.u;
    if (u <= 0) return;
    // The board: a leather rim around parchment.
    gl.round_box(G.at(70, 54, 1140, 640), 34 * u, 0x6E000000u);
    gl.round_box(G.at(70, 40, 1140, 640), 30 * u, 0xFF5A3C22u);
    gl.round_box(G.at(84, 54, 1112, 612), 22 * u, 0xFFF1E3C0u);
    // The shopkeeper, framed: the picture's middle, as wide as the frame's shape allows.
    const float lw = 380;
    gl.round_box(G.at(112, 82, lw, 290), 18 * u, 0xFF8A6A3Au);
    gl.round_box(G.at(117, 87, lw - 10, 280), 13 * u, 0xFFD9C79Au);
    {
        const float cw = 154, chh = 140, fw = lw - 10, fh = 280;
        float w = cw, h = cw * fh / fw;
        if (h > chh) h = chh, w = chh * fw / fh;
        const float x0 = 51 + (cw - w) / 2;
        gl.screen(f, 0, G.at(117, 87, fw, fh), smooth, false, held_top, 0, h / 192.0f, x0 / 256.0f, (x0 + w) / 256.0f);
    }
    // What is said: the game's own message box under the picture, at the frame's width.
    if (box && box_w > 0) {
        const float bs = lw * u / float(box_w);
        gl.image(5, box_new ? box : nullptr, box_w, box_h, {G.ox + 112 * u, G.oy + 390 * u, lw * u, float(box_h) * bs},
                 true);
    }
    // The wallet.
    if (st.rupees >= 0) {
        const float rh = 36 * u;
        draw_shop_rupee(gl, rupee, G.at(116, 606 + 4, 18, 28), 6 * u);
        float x = G.ox + 146 * u;
        x += gl.label(x, G.oy + 606 * u + rh * 0.18f, rh * 0.62f, std::to_string(st.rupees), 0xFF2E2416u) + 12 * u;
        gl.label(x, G.oy + 606 * u + rh * 0.30f, rh * 0.40f, "in your wallet", 0xFF7A6648u);
    }
    // The wares.
    const float rx = 520, rw = 1168 - rx, rowh = shop_row_height(int(st.wares.size()));
    gl.label(G.ox + (rx + 4) * u, G.oy + 76 * u, 24 * u, "Wares", 0xFF5A3C22u);
    for (size_t i = 0; i < st.wares.size(); i++) {
        const ShopRow& w = st.wares[i];
        const float y = 132 + float(i) * rowh, h = rowh - 10;
        const bool sold = w.item <= 1, focus = w.focus;
        const float a = sold ? 0.6f : st.picked && !focus ? 0.75f : 1.0f;
        if (focus) {
            gl.round_box(G.at(rx - 6, y - 6, rw + 12, h + 12), 20 * u, 0x46FFC23Cu);
            gl.round_box(G.at(rx, y, rw, h), 16 * u, 0xFFFFC23Cu);
            gl.round_box(G.at(rx + 4, y + 4, rw - 8, h - 8), 12 * u, 0xFFFFF8E2u);
        }
        const float ich = rowh - 22, icw = ich * 1.25f;
        const uint32_t tile = focus ? 0xFFF3E6C2u : 0xFFE6D5ABu;
        gl.round_box(G.at(rx + 8, y + 6, icw, ich), 12 * u, (uint32_t(float(tile >> 24) * a) << 24) | (tile & 0xFFFFFFu));
        // (its picture, kept to its shape in the tile: from the counter at rest. Not from the screen as it is now while
        // a ware is held up or the camera moves: something else is there then.)
        const auto tile_at = [&](const ChoiceBox& b) {
            const float bw = b.w(), bh = b.h(), sc = std::min(icw / bw, ich / bh) * 0.9f;
            return G.at(rx + 8 + (icw - bw * sc) / 2, y + 6 + (ich - bh * sc) / 2, bw * sc, bh * sc);
        };
        const ChoiceBox &p = w.picture, &b = w.box;
        const bool drawn = w.kept && p.w() > 0 && p.h() > 0 &&
                           gl.kept_screen(tile_at(p), smooth, p.x0 / 256.0f, p.y0 / 192.0f, p.x1 / 256.0f, p.y1 / 192.0f);
        if (!drawn && st.resting && b.w() > 0 && b.h() > 0)
            gl.screen(f, 1, tile_at(b), smooth, false, held_touch, b.y0 / 192.0f, b.y1 / 192.0f, b.x0 / 256.0f,
                      b.x1 / 256.0f);
        const float cap = (h > 60 ? 27.0f : h * 0.45f) * 0.72f * u;
        if (w.price > 0 && !sold) {  // (its price at the row's right: a rupee, the number)
            const std::string num = std::to_string(w.price);
            const float nw = gl.label(0, 0, cap, num, 0, 0, 0, 0, 1, false), gw = cap * 0.55f;
            const float px = G.ox + (rx + rw - 24) * u - nw, py = G.oy + y * u + (h * u - cap) * 0.5f;
            draw_shop_rupee(gl, rupee, {px - gw - 10 * u, py + cap * 0.08f, gw, cap * 0.84f}, gw * 0.3f, a);
            gl.label(px, py, cap, num, 0xFF2E7D32u, 0, 0, 0, a);
        }
        gl.label(G.ox + (rx + 8 + icw + 20) * u, G.oy + y * u + (h * u - cap) * 0.5f, cap, shop_item_name(w.item),
                 0xFF2E2416u, 0, 0, 0, a);
        if (!st.picked && !sold) moved.add(w.tap_x, w.tap_y, w.tap_x + 1, w.tap_y + 1, G.at(rx, y, rw, h));
    }
    // The buttons: what A and B (or a press on them) do now.
    const float bth = 52 * u, by = G.oy + 612 * u, gap = 16 * u, right = G.ox + 1168 * u;
    struct Btn {
        std::string key, word;
        int x, y;
    };
    std::vector<Btn> btns;
    // (a message stays up under the game's own buttons: once they are there, they are what goes on, not a page turned)
    if (st.talking && st.back_x < 0) {
        btns.push_back({keys.act, "Continue", 128, 96});
    } else if (st.picked) {
        if (st.buy_x >= 0) btns.push_back({keys.act, "Buy", st.buy_x, st.buy_y});
        if (st.back_x >= 0) btns.push_back({keys.back, "Put back", st.back_x, st.back_y});
    } else {
        int fx = -1, fy = 0;
        for (const ShopRow& w : st.wares)
            if (w.focus) fx = w.tap_x, fy = w.tap_y;
        if (fx >= 0) btns.push_back({keys.act, "Pick", fx, fy});
        if (st.back_x >= 0) btns.push_back({keys.back, "Leave", st.back_x, st.back_y});
    }
    float x = right;
    for (size_t i = btns.size(); i-- > 0;) {
        const float w = hint_pill(gl, 0, 0, bth, btns[i].key, btns[i].word, 1, false);
        if (w <= 0) continue;
        x -= w;
        hint_pill(gl, x, by, bth, btns[i].key, btns[i].word);
        moved.add(btns[i].x, btns[i].y, btns[i].x + 1, btns[i].y + 1, {x, by, w, bth});
        x -= gap;
    }
}

// The one-camera scene (SingleScene::OneCamera; LinkFarore's seam camera, his single.c place_one_camera): the 3D,
// which the seam camera keeps to one wide view of both screens (ntr/seam_camera.h), covering the window; on it the top
// screen's 2D where that screen is in the view, at the view's scale, and the touch screen's (engine A's: the hearts,
// Menu, Items) at the field's size over the window's height, its pieces at the edges, as his draw_hud (a touch on them:
// OneCameraHud). The 3D is engine A's BG0 alone (its 2D layers are not in it); the 2D comes from the engines without
// their bitmaps (the copies of the other screen's last picture the DS shows meanwhile).
// A one-camera room seen past its own walls (Phantom Hourglass's Shooting Range: the painted sky boards behind its windows
// and the bare edges of its model): what is outside two outlines, from the top down, is covered, and the top screen's
// HUD goes to the picture's edges, its outer quarters each to their side.
struct OneCameraRoom {
    struct Point { float x, y; };  // DS pixels of the picture (192 high), x from its middle
    const Point* left = nullptr;
    int left_count = 0;
    const Point* right = nullptr;
    int right_count = 0;
    float hud = 0;  // the HUD's two sides reach out this far from the middle instead (0: to the picture's edges)
    uint32_t outside = 0xFF000000u;
};

class SingleOneCamera {
public:
    // Once a frame in Single with a GL frame: the layer renders the scene needs from the next frame on (`on`: the
    // scene is up or may come; off forgets what was kept).
    void want(LayerWants& wants, bool on) {
        if (!on) {
            if (on_) held_.clear(), hud_.clear(), field_.clear(), field_px_.clear(), box_[0].shown = box_[1].shown = false;
            on_ = false;
            return;
        }
        on_ = true;
        for (const LayerJob& j : {k3d_, k2d_[0], k2d_[1]}) wants.add(j);
    }
    // Once a game frame: keeps each screen's 2D from the pictures this frame brought (of the frame before or an older
    // one: each says which screen engine A was on then, and the HUD's moves).
    // `objs`: the touch screen's sprites, `on_field`: whether one marks a place on the floor (FieldSprites).
    void judge(const Frame& f, bool count_game_frame, const std::vector<ObjRect>* objs = nullptr,
               bool (*on_field)(const ObjRect&) = nullptr) {
        if (!on_ || !count_game_frame) return;
        if (objs && on_field) field_.frame(*objs, on_field);
        for (int e = 0; e < 2; e++) {
            const Frame::LayerPicture* p = find_layer_read(f, k2d_[e]);
            if (!p || !p->pixels_new || !p->from) continue;
            const int w = p->pixels_width;
            held_.keep(e, p->from->wide_layer, p->pixels, w);
            if ((e == 0 ? p->from->wide_layer : 1 - p->from->wide_layer) == 0) {  // (the top screen's message box)
                int first = -1, last = -1;
                hd_text_rows(0, &first, &last);
                Box& b = box_[e];
                b.shown = cut_text_box(p->pixels, w, b.finder, b.px, &b.w, &b.h, first, last, &b.cut);
                b.dirty = b.shown;
            }
            if (e != 0 || p->from->wide_layer != 1) continue;
            // (the touch screen's HUD: where its pixels are, its moves)
            std::vector<uint32_t>& own = held_.at(1, 0).px;
            field_.lift(own, w, field_px_);
            field_dirty_ = true;
            hud_.opaque.resize(size_t(w) * 192u);
            for (size_t i = 0; i < hud_.opaque.size(); i++) hud_.opaque[i] = (own[i] >> 24) != 0;
            hud_.width = w;
            hud_.moves_count = std::min(p->from->hud_moves, int(hud_.moves.size()));
            for (int i = 0; i < hud_.moves_count; i++) {
                const auto& m = p->from->hud_move[i];
                hud_.moves[size_t(i)] = {m.x0, m.y0, m.x1, m.y1, m.dx};
            }
        }
    }
    // Another scene drawn this frame: the image slots may hold its pictures, so the kept ones are uploaded again.
    void not_drawn() {
        for (int screen = 0; screen < 2; screen++)
            for (int e = 0; e < 2; e++) held_.at(screen, e).dirty = held_.at(screen, e).width > 0;
        for (Box& b : box_) b.dirty = b.shown;
        field_dirty_ = true;
    }
    // The touch screen's own 2D (engine A's: a boss's name) over another screen's picture at `r`, as wide as that is.
    void draw_touch_2d(GlPresenter& gl, const Frame& f, const Rect& r, bool smooth) {
        HeldScreens2D::Picture& p = held_.at(1, 0);
        if (p.width <= 0 || r.w <= 0) return;
        const float width = 256.0f + 2.0f * float(f.wide_extra), side = (width - float(p.width)) * 0.5f / width;
        const float fade = screen_fade(f, 1);
        gl.image(2, p.dirty ? p.px.data() : nullptr, p.width, 192,
                 {r.x + r.w * side, r.y, r.w * float(p.width) / width, r.h}, smooth, std::clamp(fade, 0.0f, 1.0f));
        p.dirty = false;
    }
    // Draws the scene: false when the frame has no 3D picture yet (the frontend then draws the screen the view is of).
    // `hud`: where the touch screen's HUD is this frame, for touches (cleared when it is not drawn).
    // `boxes` (the Single layout; LinkFarore's place_one_camera): of the top screen's 2D its message box alone, at
    // reading size near the window's top, its HD letters with it.
    bool draw(GlPresenter& gl, const Frame& f, const SingleViews& s, bool smooth, OneCameraHud* hud = nullptr,
              bool boxes = false, const OneCameraRoom* room = nullptr) {
        if (hud) hud->clear();
        const int i3d = find_layer(f, k3d_);
        if (i3d < 0 || s.picture.w <= 0) return false;
        gl.fill(s.picture, 0xFF000000u);
        gl.layer(f, i3d, s.picture, smooth, true);
        if (room) {
            cover(gl, s.picture, room->left, room->left_count, s.picture.x, room->outside);
            cover(gl, s.picture, room->right, room->right_count, s.picture.x + s.picture.w, room->outside);
        }
        const float width = 256.0f + 2.0f * float(f.wide_extra);
        for (int screen = 0; screen < 2; screen++) {
            // (the touch screen: engine A's 2D, the HUD, over the window's height; engine B's there is not shown, as on
            // his: in two-screen 3D it is the copy of the last picture's)
            const Rect& r = screen == 0 ? s.views.top : s.hud.w > 0 ? s.hud : s.views.bottom;
            if (boxes && screen == 0) {
                draw_top_box(gl, s.hud, smooth);
                continue;
            }
            for (int e = 1; e >= 0; e--) {  // (engine B's under engine A's)
                HeldScreens2D::Picture& p = held_.at(screen, e);
                if (p.width <= 0 || (screen == 1 && e == 1 && s.hud.w > 0)) continue;
                // (a 256-pixel picture is the screen's DS pixels, the middle of its wide place)
                const float side = (width - float(p.width)) * 0.5f / width;
                const Rect where{r.x + r.w * side, r.y, r.w * float(p.width) / width, r.h};
                if (screen == 1 && e == 0 && s.hud.w > 0 && field_px_.size() == p.px.size()) {
                    // (what marks a place on the floor: under the HUD, where the touch screen is in the view. Image 3 is
                    // free: engine B's picture of this screen is not shown with the HUD)
                    const Rect& b = s.views.bottom;
                    gl.image(3, field_dirty_ ? field_px_.data() : nullptr, p.width, 192,
                             {b.x + b.w * side, b.y, b.w * float(p.width) / width, b.h}, smooth);
                    field_dirty_ = false;
                }
                if (room && screen == 0) {
                    const float q = where.w * 0.25f, mid = s.picture.x + s.picture.w * 0.5f, u = s.picture.h / 192.0f;
                    const float out = room->hud > 0 ? std::min(room->hud * u, s.picture.w * 0.5f) : s.picture.w * 0.5f;
                    const float from = mid - out, end = mid + out;
                    const uint32_t* px = p.dirty ? p.px.data() : nullptr;
                    gl.image(e, px, p.width, 192, {from, where.y, q, where.h}, smooth, 1.0f, 0.0f, 0.0f, 0.25f, 1.0f);
                    gl.image(e, nullptr, p.width, 192, {where.x + q, where.y, 2 * q, where.h}, smooth, 1.0f, 0.25f, 0.0f, 0.75f, 1.0f);
                    gl.image(e, nullptr, p.width, 192, {end - q, where.y, q, where.h}, smooth, 1.0f, 0.75f, 0.0f, 1.0f, 1.0f);
                } else {
                    gl.image(screen * 2 + e, p.dirty ? p.px.data() : nullptr, p.width, 192, where, smooth);
                }
                p.dirty = false;
                if (hud && screen == 1 && e == 0 && s.hud.w > 0 && hud_.width == p.width) {
                    *hud = hud_;
                    hud->where = where;
                }
            }
        }
        // (the layer renders are made before the screens' fade, MASTER_BRIGHT: faded here as the DS screen would be.)
        bool white = false;
        const float fade = screen_fade(f, seam_view().k, &white);
        if (fade < 1.0f)
            gl.fill(s.picture, (uint32_t(std::clamp(1.0f - fade, 0.0f, 1.0f) * 255.0f) << 24) |
                                   (white ? 0xFFFFFFu : 0u));
        return true;
    }

    // One screen's camera from a little further off (single_fixed_view): its 3D over s.picture (a logo is in the 3D, both
    // games'). False as draw.
    bool draw_view(GlPresenter& gl, const Frame& f, const SingleViews& s, bool smooth) {
        const int i3d = find_layer(f, k3d_);
        const Rect& p = s.views.bottom;
        if (i3d < 0 || p.w <= 0) return false;
        gl.fill(p, 0xFF000000u);
        gl.layer(f, i3d, p, smooth, true);
        bool white = false;
        const float fade = screen_fade(f, seam_view().k, &white);
        if (fade < 1.0f)
            gl.fill(p, (uint32_t(std::clamp(1.0f - fade, 0.0f, 1.0f) * 255.0f) << 24) | (white ? 0xFFFFFFu : 0u));
        return true;
    }

private:
    struct Box {
        MessageBoxFinder finder;
        MessageBoxCut cut;
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        bool shown = false, dirty = false;
    };
    void draw_top_box(GlPresenter& gl, const Rect& picture, bool smooth) {
        for (int e = 0; e < 2; e++) {
            Box& b = box_[e];
            if (!b.shown) continue;
            const Rect r = place_message_box(picture, b.w, b.h);
            gl.image(e, b.dirty ? b.px.data() : nullptr, b.w, b.h, r, smooth, 0.98f);
            b.dirty = false;
            const float k = r.w / float(b.w);
            gl.draw_hd_text(0, {r.x - float(b.cut.x0) * k, r.y - float(b.cut.y0) * k, 256.0f * k, 192.0f * k}, 0, nullptr, 0, &r);
            return;
        }
    }
    // From an outline (its points from the top down) out to the picture's side at `edge`.
    static void cover(GlPresenter& gl, const Rect& p, const OneCameraRoom::Point* line, int n, float edge, uint32_t argb) {
        const float u = p.h / 192.0f, cx = p.x + p.w * 0.5f;
        for (int i = 0; i + 1 < n; i++) {
            const float x0 = cx + line[i].x * u, y0 = p.y + line[i].y * u;
            const float x1 = cx + line[i + 1].x * u, y1 = p.y + line[i + 1].y * u;
            if (y1 <= y0) continue;  // (a step across)
            gl.triangle(edge, y0, x0, y0, x1, y1, argb);
            gl.triangle(edge, y0, x1, y1, edge, y1, argb);
        }
    }
    bool on_ = false;
    Box box_[2];  // (the top screen's message box, on either engine)
    HeldScreens2D held_;
    FieldSprites field_;
    std::vector<uint32_t> field_px_;  // (their pixels, as large as the HUD's picture)
    bool field_dirty_ = false;
    OneCameraHud hud_;  // (the touch screen's HUD as kept: its pixels and moves; `where` set when drawn)
    // The 3D (engine A's BG0, its backdrop where it is clear) and each engine's 2D without bitmaps, read back.
    const LayerJob k3d_{0, LayerJob::BG0, true, false, false};
    const LayerJob k2d_[2] = {
        {0, LayerJob::BG1 | LayerJob::BG2 | LayerJob::BG3 | LayerJob::OBJ, false, true, true},
        {1, LayerJob::ALL, false, true, true},
    };
};

}  // namespace ntr
