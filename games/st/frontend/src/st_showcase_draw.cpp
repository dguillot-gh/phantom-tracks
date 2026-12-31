// Spirit Tracks Adventure Menu Showcase / Collection panel renderer (st_showcase_draw.hpp).
#include "st_showcase_draw.hpp"

#include <algorithm>
#include <iterator>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>

#include "gl_present.hpp"
#include "quick_wheel_draw.hpp"
#include "tr.hpp"
#include "st_text.hpp"

namespace st::showcase {

namespace {

// Warm wood-and-parchment palette matching PH's Adventure Menu screenshots.
constexpr uint32_t kBackdrop = 0xAA000000u;
constexpr uint32_t kWoodDark = 0xFF4B321Cu;
constexpr uint32_t kWood = 0xFF734F2Eu;
constexpr uint32_t kParchment = 0xFFD8B880u;
constexpr uint32_t kParchmentIn = 0xFFC5A164u;
constexpr uint32_t kBorder = 0xFF8C6234u;
constexpr uint32_t kTabTeal = 0xFFBEE6ECu;
constexpr uint32_t kTabTealEdge = 0xFF5FA8B4u;
constexpr uint32_t kTabBrown = 0xFFAD8248u;
constexpr uint32_t kGoldFrame = 0xFFE3B954u;
constexpr uint32_t kGoldFill = 0xFFB8882Cu;
constexpr uint32_t kSlotEmpty = 0xFF9C763Du;
constexpr uint32_t kSlotSelected = 0xFFFF8C24u;
constexpr uint32_t kPlainInk = 0xFF2E1E0Eu;
constexpr uint32_t kInkDim = 0xFF6B5233u;
constexpr uint32_t kNavy = 0xFF121E6Eu;
constexpr uint32_t kPlainCream = 0xFFFCF6E4u;
constexpr uint32_t kRedBack = 0xFFB83A2Au;
constexpr uint32_t kHeartRed = 0xFFD63838u;
constexpr uint32_t kRupeeGreen = 0xFF2E9E4Cu;
constexpr uint32_t kBanner = 0xFFE9C97Au;
constexpr uint32_t kFooter = 0xFF5B3D22u;
constexpr uint32_t kRowBg = 0xFFB48C50u;
constexpr uint32_t kRowOn = 0xFFE8C87Cu;
constexpr uint32_t kSongOff = 0xFF8B6C40u;
constexpr uint32_t kSongOn = 0xFF2C7F68u;

// The Collection tab's list: a row's name, and the two lines under it (what A does there).
const char* list_name(int row, bool have) { return row == kGameRow ? "The game's Collection" : !have ? "???" : row == kFluteRow ? "Spirit Flute" : song_name(row - kSongRow); }
const char* list_note(int row, const Inventory& inv, int line) {
    static const char* const kNotes[6][2] = {{"No flute on the train:", "get off to play it."},
                                             {"A: take it out,", "to play what you like."},
                                             {"A: take the flute out", "and play this song."},
                                             {"Not found yet.", ""},
                                             {"Not learned yet.", ""},
                                             {"A: open it, for the", "letters and stamps."}};
    const bool flute = row == kFluteRow;
    const int n = row == kGameRow ? 5 : inv.on_train ? 0 : flute ? (inv.has_flute() ? 1 : 3) : inv.has_song(row - kSongRow) ? 2 : 4;
    return kNotes[n][line];
}
// Whether a row is Link's, and whether A does it here (the train has no flute).
bool row_there(int row, const Inventory& inv) { return row == kGameRow || (row == kFluteRow ? inv.has_flute() : inv.has_song(row - kSongRow)); }
bool row_works(int row, const Inventory& inv) { return row == kGameRow || !inv.on_train; }
constexpr uint32_t kBtnBg = 0xFF3E6F94u;
constexpr uint32_t kBtnOff = 0xFF7D6B52u;

struct Painter {
    ntr::GlPresenter& gl;
    Fit f;

    ntr::Rect r(float x, float y, float w, float h) const {
        return {float(f.x) + x * f.scale, float(f.y) + y * f.scale, w * f.scale, h * f.scale};
    }
    void fill(float x, float y, float w, float h, uint32_t c) const { gl.fill(r(x, y, w, h), c); }
    void round(float x, float y, float w, float h, float rad, uint32_t c, float border = 0) const {
        gl.round_rect(r(x, y, w, h), rad * f.scale, c, border * f.scale);
    }
    // Text: align 0 left, 1 center, 2 right; cy is vertical center in canvas coordinates.
    float text(float x, float cy, float px, const std::string& s, uint32_t c, int align = 0) const {
        return gl.ui_text(float(f.x) + x * f.scale, float(f.y) + cy * f.scale, std::max(8.0f, px * f.scale), s, c,
                          align);
    }
};

void draw_chrome(const Painter& p, const Menu& menu, int w, int h) {
    // Dim the paused game behind the panel.
    p.gl.fill({0, 0, float(w), float(h)}, kBackdrop);

    // Outer wooden frame and stitched parchment body.
    p.round(14, 34, kCanvasW - 28, kCanvasH - 76, 8, kWoodDark);
    p.round(18, 38, kCanvasW - 36, kCanvasH - 84, 6, kParchment);
    p.round(24, 44, kCanvasW - 48, kCanvasH - 96, 4, kBorder, 1.5f);

    // Tab bar (Items | Collection | Map | Rail Map | Fast Travel | Save).
    p.text(44, 18, 12, "[L]", kPlainCream, 1);
    for (int t = 0; t < int(Tab::Count); t++) {
        const Box b = tab_box(t);
        const bool active = t == int(menu.tab());
        p.round(float(b.x), float(b.y), float(b.w), float(b.h), 6, active ? kTabTeal : kTabBrown);
        p.round(float(b.x), float(b.y), float(b.w), float(b.h), 6, active ? kTabTealEdge : kWoodDark, 1.5f);
        p.text(float(b.x + b.w / 2), float(b.y + b.h / 2), 11, tab_name(Tab(t)), active ? kNavy : kPlainCream, 1);
    }
    p.text(kCanvasW - 44, 18, 12, "[R]", kPlainCream, 1);

    // Red back arrow (bottom left).
    const Box back = back_box();
    p.round(float(back.x), float(back.y), float(back.w), float(back.h), 5, kRedBack);
    p.round(float(back.x), float(back.y), float(back.w), float(back.h), 5, kWoodDark, 1.5f);
    p.text(float(back.x + back.w / 2), float(back.y + back.h / 2), 13, "<", kPlainCream, 1);

    // Footer hint bar.
    p.round(352, 324, 274, 26, 4, kFooter);
    p.round(352, 324, 274, 26, 4, kGoldFrame, 1.2f);
    const char* hint = menu.tab() == Tab::Items        ? "A Equip  L/R Tabs  B Close"
                       : menu.tab() == Tab::Collection ? (menu.cursor() == kGameRow ? "A Open  L/R Tabs  B Close" : menu.cursor() == kFluteRow ? "A Take Out  L/R Tabs  B Close" : "A Play Song  L/R Tabs  B Close")
                       : menu.tab() == Tab::Travel     ? "A Travel  L/R Tabs  B Close"
                                                       : "A Open  L/R Tabs  B Close";
    p.text(489, 337, 10, hint, kPlainCream, 1);
}

void draw_items(const Painter& p, const Menu& menu, const Inventory& inv) {
    // Left panel: field items + potions.
    p.round(34, 54, 240, 244, 5, kParchmentIn);
    p.round(34, 54, 240, 244, 5, kBorder, 1.5f);
    p.text(46, 70, 12, "Items", kPlainInk, 0);

    char rupee_buf[32];
    std::snprintf(rupee_buf, sizeof rupee_buf, "%d", inv.rupees);
    p.round(202, 59, 60, 20, 4, kWoodDark);
    p.text(210, 69, 10, "R", kRupeeGreen, 0);
    p.text(254, 69, 10, rupee_buf, kPlainCream, 2);

    p.text(46, 198, 12, "Potions", kPlainInk, 0);

    for (int s = 0; s < kSlots; s++) {
        const Box b = slot_box(s);
        const bool sel = menu.cursor() == s;
        const bool is_item = s < kItemCount;
        const bool owned = is_item ? inv.has_item(kItemSlots[size_t(s)]) : inv.potions[size_t(s - kItemCount)] != 0;
        const bool eq = is_item && owned && inv.equipped == kItemSlots[size_t(s)];

        p.round(float(b.x), float(b.y), float(b.w), float(b.h), 5, owned ? kGoldFill : kSlotEmpty);
        p.round(float(b.x), float(b.y), float(b.w), float(b.h), 5, sel ? kSlotSelected : kGoldFrame, sel ? 2.5f : 1.5f);

        const char* tag = "";
        if (is_item) {
            static const char* const kShort[kItemCount] = {"WH", "BM", "WP", "BW", "BB", "SW"};
            tag = kShort[s];
        } else {
            tag = owned ? "P" : "-";
        }
        p.text(float(b.x + b.w / 2), float(b.y + b.h / 2 - (eq ? 5 : 0)), 11, tag, owned ? kPlainCream : kInkDim, 1);
        if (eq) p.text(float(b.x + b.w / 2), float(b.y + b.h - 8), 8, "EQ", kGoldFrame, 1);
    }

    // Right panel: selected item details.
    p.round(290, 54, 316, 244, 5, kParchmentIn);
    p.round(290, 54, 316, 244, 5, kBorder, 1.5f);

    const int cur = menu.cursor();
    if (cur < kItemCount) {
        const int id = kItemSlots[size_t(cur)];
        const bool owned = inv.has_item(id);
        p.round(316, 114, 264, 28, 4, kBanner);
        p.round(316, 114, 264, 28, 4, kBorder, 1.2f);
        p.text(448, 128, 13, owned ? item_name(id) : "???", kPlainInk, 1);

        if (owned) {
            const std::string desc = item_text(id);
            const size_t nl = desc.find('\n');
            if (nl == std::string::npos) {
                p.text(448, 174, 11, desc, kPlainInk, 1);
            } else {
                p.text(448, 166, 11, desc.substr(0, nl), kPlainInk, 1);
                p.text(448, 184, 11, desc.substr(nl + 1), kPlainInk, 1);
            }
            if (id == kBow || id == kBombs) {
                char ammo_buf[32];
                std::snprintf(ammo_buf, sizeof ammo_buf, id == kBow ? "Arrows: %d" : "Bombs: %d",
                              id == kBow ? inv.arrows : inv.bombs);
                p.text(448, 224, 11, ammo_buf, kNavy, 1);
            }
            p.text(448, 266, 10, inv.equipped == id ? "Currently equipped" : "Press A or tap again to equip",
                   kInkDim, 1);
        } else {
            p.text(448, 176, 11, "Not found yet.", kInkDim, 1);
        }
    } else {
        const int pidx = cur - kItemCount;
        const int pot = inv.potions[size_t(pidx)];
        p.round(316, 114, 264, 28, 4, kBanner);
        p.round(316, 114, 264, 28, 4, kBorder, 1.2f);
        p.text(448, 128, 13, pot ? "Potion" : "Empty Bottle", kPlainInk, 1);
        p.text(448, 176, 11, pot ? "Restores health when used." : "No potion stored.", kInkDim, 1);
    }
}

void draw_collection(const Painter& p, const Menu& menu, const Inventory& inv, const Scene& scene) {
    // Left panel: verified ST progress showcase.
    p.round(34, 54, 300, 244, 5, kParchmentIn);
    p.round(34, 54, 300, 244, 5, kBorder, 1.5f);
    p.text(48, 72, 12, "Collection", kPlainInk, 0);
    if (!scene.place.empty()) p.text(320, 72, 9, scene.place, kInkDim, 2);

    char buf[64];
    std::snprintf(buf, sizeof buf, "Heart Containers: %d / %d", inv.heart_containers(), kTotalHeartContainers);
    p.text(48, 102, 11, buf, kHeartRed, 0);

    std::snprintf(buf, sizeof buf, "Rupees: %d", inv.rupees);
    p.text(200, 102, 11, buf, kRupeeGreen, 0);

    std::snprintf(buf, sizeof buf, "Stamps: %d / %d", inv.stamp_count(), kTotalStamps);
    p.text(48, 130, 11, buf, kPlainInk, 0);

    std::snprintf(buf, sizeof buf, "Tears of Light: %d", inv.tears);
    p.text(200, 130, 11, buf, kPlainInk, 0);

    std::snprintf(buf, sizeof buf, "Small Keys: %d", inv.small_keys);
    p.text(48, 158, 11, buf, kPlainInk, 0);

    std::snprintf(buf, sizeof buf, "Letters: %d", inv.letter_count());
    p.text(200, 158, 11, buf, kPlainInk, 0);

    std::snprintf(buf, sizeof buf, "Rabbits: %d / %d", inv.rabbit_count(), kTotalRabbits);
    p.text(48, 186, 11, buf, kPlainInk, 0);

    std::snprintf(buf, sizeof buf, "Force Gems: %d / %d", inv.force_gem_count(), kTotalForceGems);
    p.text(200, 186, 11, buf, kPlainInk, 0);

    // Pending verified ST offsets (drop in once confirmed via dev flag diff).
    p.round(46, 210, 276, 74, 4, kRowBg);
    p.round(46, 210, 276, 74, 4, kBorder, 1.0f);
    std::snprintf(buf, sizeof buf, "Treasures:   %s",
                  inv.treasures_verified ? std::to_string(inv.treasures_found).c_str() : "pending offset");
    p.text(58, 228, 10, buf, inv.treasures_verified ? kPlainInk : kInkDim, 0);
    std::snprintf(buf, sizeof buf, "Train Parts: %s",
                  inv.train_parts_verified ? std::to_string(inv.train_parts_found).c_str() : "pending offset");
    p.text(58, 248, 10, buf, inv.train_parts_verified ? kPlainInk : kInkDim, 0);

    // Right panel: the Spirit Flute and its songs (A / double-tap takes it out, a song queued as PendingSong).
    p.round(344, 54, 262, 244, 5, kParchmentIn);
    p.round(344, 54, 262, 244, 5, kBorder, 1.5f);
    std::snprintf(buf, sizeof buf, "Spirit Flute (%d/%d)", inv.song_count(), kTotalSongs);
    p.text(358, 72, 12, buf, kPlainInk, 0);

    for (int i = 0; i < kCollectionRows; i++) {
        const Box b = list_box(i);
        const bool sel = menu.cursor() == i;
        const bool learned = row_there(i, inv);
        p.round(float(b.x), float(b.y), float(b.w), float(b.h), 4, sel ? kRowOn : kRowBg);
        p.round(float(b.x), float(b.y), float(b.w), float(b.h), 4, sel ? kSlotSelected : kBorder, sel ? 2.0f : 1.0f);
        p.round(float(b.x + 6), float(b.y + 6), 12, 12, 6, learned ? kSongOn : kSongOff);
        p.text(float(b.x + 24), float(b.y + b.h / 2), 10, list_name(i, learned), learned && row_works(i, inv) ? kPlainInk : kInkDim,
               0);
    }

    p.text(475, 270, 9, list_note(menu.cursor(), inv, 0), kInkDim, 1);
    p.text(475, 284, 9, list_note(menu.cursor(), inv, 1), kInkDim, 1);
}

// The Warp Gates by realm (fast_travel.hpp): those not opened yet have no name.
void draw_travel(const Painter& p, const Menu& m) {
    namespace tr = ntr::travel;
    const tr::View& v = m.travel();
    for (int i = 0; i < tr::kPanels; i++) {
        const tr::Box b = tr::panel_box(v, i);
        if (!b.w) continue;
        p.round(float(b.x), float(b.y), float(b.w), float(b.h), 6, kParchmentIn);
        p.round(float(b.x), float(b.y), float(b.w), float(b.h), 6, kBorder, 1.5f);
        p.text(float(b.x + 14), float(b.y + tr::kTitleY), 12, tr::panel_title(v, i), kPlainInk);
    }
    for (int i = 0; i < int(v.places.size()); i++) {
        const tr::Box b = tr::row_box(v, i);
        const ntr::FastTravelDestination& d = v.places[size_t(i)];
        if (i == m.cursor()) p.round(float(b.x), float(b.y), float(b.w), float(b.h), 4, kRowOn);
        p.text(float(b.x + 8), float(b.y + b.h / 2), 10, d.row(), tr::usable(v, i) ? kPlainInk : kInkDim);
        if (!d.unlocked) p.text(float(b.x + b.w - 8), float(b.y + b.h / 2), 9, v.locked, kInkDim, 2);
    }
    p.text(320, float(tr::kLineY), 11, tr::line(v, m.cursor()), kPlainInk, 1);
}

void draw_action_tab(const Painter& p, Tab tab, const char* title, const char* subtitle, const char* btn_label,
                     bool enabled) {
    p.round(80, 74, 480, 210, 6, kParchmentIn);
    p.round(80, 74, 480, 210, 6, kBorder, 1.5f);
    p.text(320, 122, 16, title, kPlainInk, 1);
    p.text(320, 158, 11, subtitle, kInkDim, 1);
    const Box b = button_box(tab, 0);
    p.round(float(b.x), float(b.y), float(b.w), float(b.h), 5, enabled ? kBtnBg : kBtnOff);
    p.round(float(b.x), float(b.y), float(b.w), float(b.h), 5, kWoodDark, 1.5f);
    p.text(float(b.x + b.w / 2), float(b.y + b.h / 2), 11, btn_label, kPlainCream, 1);
}

}  // namespace

// (without the ROM's pictures: the panel in plain shapes)
void draw_plain(ntr::GlPresenter& gl, const Menu& menu, const Inventory& inv, const Scene& scene, int w, int h) {
    if (!menu.is_open() || w <= 0 || h <= 0) return;
    const Painter p{gl, fit(w, h)};
    draw_chrome(p, menu, w, h);
    switch (menu.tab()) {
        case Tab::Items: draw_items(p, menu, inv); break;
        case Tab::Collection: draw_collection(p, menu, inv, scene); break;
        case Tab::Travel: draw_travel(p, menu); break;
        case Tab::Map:
            draw_action_tab(p, Tab::Map, "Map", "Open the game's floor map.", "Open Map", true);
            break;
        case Tab::RailMap:
            draw_action_tab(p, Tab::RailMap, "Rail Map", "Open the Spirit Tracks rail map.", "Open Rail Map", true);
            break;
        case Tab::Saves:
            draw_action_tab(p, Tab::Saves, "Save", "Open the game's save prompt.", "Save", true);
            {
                const Box b = button_box(Tab::Saves, 1), on = button_box(Tab::Saves, menu.cursor());
                p.round(float(b.x), float(b.y), float(b.w), float(b.h), 5, kBtnBg);
                p.round(float(b.x), float(b.y), float(b.w), float(b.h), 5, kWoodDark, 1.5f);
                p.text(float(b.x + b.w / 2), float(b.y + b.h / 2), 11, "Quit", kPlainCream, 1);
                p.round(float(on.x - 2), float(on.y - 2), float(on.w + 4), float(on.h + 4), 6, kPlainInk, 2.0f);
            }
            break;
        default: break;
    }
}

// ---- with the game's pictures (st_showcase_art.hpp), laid out as Phantom Hourglass's menu ------------------------------
namespace {

// The HD letters' colours (filled, outlined) for each scheme: the ROM font's own (st_showcase_art.cpp).
constexpr uint32_t kHdText[kSchemes][2] = {
    {0xFFF6EAD0, 0xFF1E120A},  // cream on the dark panels
    {0xFFF4C860, 0xFF24160A},  // gold
    {0xFF3A2410, 0xFFD8BC8C},  // ink on parchment
    {0xFF9C8466, 0xFF24180E},  // faded
    {0xFFB6E85A, 0xFF0E200A},  // the game's green
};

// A place's name for the panel: the game's internal names ("b_deago") are not shown.
std::string shown_place(const std::string& place) { return place.find('_') == std::string::npos ? place : ""; }

constexpr float kDetailsWidth = 168;  // the Items page's words about an item (canvas pixels, from 424 to 592)

struct ArtPainter {
    ntr::GlPresenter& gl;
    const Art& art;
    Fit f;
    const ntr::MenuKeys& keys;
    // (the game's HD text font: letters made at the window's own size. In Korean always: the ROM font has no Hangul here)
    bool hd = st::hd_font_info() != nullptr || ntr::ui_korean();

    ntr::Rect win(float x, float y, float w, float h) const {
        return {float(f.x) + x * f.scale, float(f.y) + y * f.scale, w * f.scale, h * f.scale};
    }
    void part(const Art::Piece& p, float sx, float sy, float sw, float sh, float x, float y, float w, float h) const {
        if (p.empty() || sw <= 0 || sh <= 0) return;
        const float aw = float(art.width()), ah = float(art.height());
        const float in = 0.5f / float(std::max(1, art.hd_scale()));
        gl.ui_image_part(kAtlasSlot, win(x, y, w, h), (float(p.x) + sx + in) / aw, (float(p.y) + sy + in) / ah,
                         (float(p.x) + sx + sw - in) / aw, (float(p.y) + sy + sh - in) / ah);
    }
    void put(int id, float x, float y, float k = 1) const {
        const Art::Piece& p = art.piece(id);
        part(p, 0, 0, float(p.w), float(p.h), x, y, float(p.w) * k, float(p.h) * k);
    }
    void center(int id, float cx, float cy, float k = 1) const {
        const Art::Piece& p = art.piece(id);
        put(id, cx - float(p.w) * k / 2, cy - float(p.h) * k / 2, k);
    }
    // ... fitted into a box `side` pixels across.
    void fit_in(int id, float cx, float cy, float side) const {
        const Art::Piece& p = art.piece(id);
        if (p.empty()) return;
        center(id, cx, cy, side / float(std::max(p.w, p.h)));
    }
    void icon(int id, float cx, float cy, bool have, float side) const { fit_in(have ? id : kSil0 + id, cx, cy, side); }
    void tile(int id, float x, float y, float w, float h) const {
        const Art::Piece& p = art.piece(id);
        if (p.empty()) return;
        for (float ty = 0; ty < h; ty += float(p.h))
            for (float tx = 0; tx < w; tx += float(p.w)) {
                const float cw = std::min(float(p.w), w - tx), ch = std::min(float(p.h), h - ty);
                part(p, 0, 0, cw, ch, x + tx, y + ty, cw, ch);
            }
    }
    // 9-slice: corners kept, edges and middle stretched.
    void nine(int id, float x, float y, float w, float h, float m) const {
        const Art::Piece& p = art.piece(id);
        if (p.empty()) return;
        const float pw = float(p.w), ph = float(p.h);
        const float mx = std::min(m, w / 2), my = std::min(m, h / 2);
        const float sx[3] = {0, m, pw - m}, sw[3] = {m, pw - 2 * m, m};
        const float dx[3] = {x, x + mx, x + w - mx}, dw[3] = {mx, w - 2 * mx, mx};
        const float sy[3] = {0, m, ph - m}, shh[3] = {m, ph - 2 * m, m};
        const float dy[3] = {y, y + my, y + h - my}, dh[3] = {my, h - 2 * my, my};
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) part(p, sx[i], sy[j], sw[i], shh[j], dx[i], dy[j], dw[i], dh[j]);
    }
    void fill(float x, float y, float w, float h, uint32_t argb) const { gl.fill(win(x, y, w, h), argb); }
    // (`s` as written: a translation has the room of the English, and a little more when that is very short.)
    float hd_cap(const std::string& s, float* width, float korean_width = kDetailsWidth) const {
        const std::string said = ntr::say(s);
        float cap = 9.0f * f.scale;
        // (A line that comes in Korean already, an item's words: the ROM font can't measure it, so `korean_width`.)
        const bool korean = said == s && std::any_of(s.begin(), s.end(), [](char ch) { return uint8_t(ch) >= 0xEA && uint8_t(ch) <= 0xED; });
        const float room = (korean      ? korean_width
                            : said == s ? float(art.text_width(s)) * 1.06f
                                        : std::max(float(art.text_width(s)) * 1.06f, 40.0f)) * f.scale;
        float w = gl.sharp_label(0, 0, cap, said, 0, 0, 0, false);
        if (w > room && room > 0 && s.size() > 2) {  // (a letter, a key's name, keeps its size: the ROM font's J is narrow)
            cap = std::max(5.0f, cap * room / w);
            w = gl.sharp_label(0, 0, cap, said, 0, 0, 0, false);
        }
        if (width) *width = w / f.scale;
        return cap;
    }
    float width(const std::string& s) const {
        if (!hd) return float(art.text_width(s));
        float w = 0;
        hd_cap(s, &w);
        return w;
    }
    // Text: align 0 left, 1 centre, 2 right; y is the middle of the line.
    float text(float x, float y, const std::string& s, int scheme, int align = 0, float korean_width = kDetailsWidth) const {
        if (hd) {
            float w = 0;
            const float cap = hd_cap(s, &w, korean_width);
            if (align == 1) x -= w / 2;
            else if (align == 2) x -= w;
            const float edge = std::max(1.0f, std::round(f.scale * 0.75f));
            gl.sharp_label(float(f.x) + x * f.scale, float(f.y) + y * f.scale, cap, ntr::say(s), kHdText[scheme][0],
                           kHdText[scheme][1], edge);
            return w;
        }
        const float w = float(art.text_width(s));
        if (align == 1) x -= std::floor(w / 2);
        else if (align == 2) x -= w;
        const float top = y - float(art.line_height() / 2);
        for (const char c : s) {
            const Art::Glyph* g = art.glyph(scheme, uint8_t(c));
            if (!g) g = art.glyph(scheme, '?');
            if (!g) continue;
            part(g->at, 0, 0, float(g->at.w), float(g->at.h), x + float(g->left), top, float(g->at.w), float(g->at.h));
            x += float(g->advance + 1);
        }
        return w;
    }
    // The game's selection corners around a box: the tips of its corner marks (the piece is drawn round a whole
    // screen, larger than a slot).
    void corners(float x0, float y0, float x1, float y1) const {
        const Art::Piece& p = art.piece(kPicCorners);
        if (p.empty()) return;
        const float c = std::min(8.0f, float(std::min(p.w, p.h) / 2)), pw = float(p.w), ph = float(p.h);
        part(p, 0, 0, c, c, x0, y0, c, c);
        part(p, pw - c, 0, c, c, x1 - c, y0, c, c);
        part(p, 0, ph - c, c, c, x0, y1 - c, c, c);
        part(p, pw - c, ph - c, c, c, x1 - c, y1 - c, c, c);
    }
    void corners(const Box& b, float out) const {
        corners(float(b.x) - out, float(b.y) - out, float(b.x + b.w) + out, float(b.y + b.h) + out);
    }
    // The Collection screen's dark panel with its gold rim.
    void panel(float x0, float y0, float x1, float y1) const { nine(kPicPanel, x0, y0, x1 - x0, y1 - y0, 12); }
    // The list's parchment (its rolled ends kept).
    void parchment(float x0, float y0, float x1, float y1) const { nine(kPicParchment, x0, y0, x1 - x0, y1 - y0, 26); }
    // A gold-rimmed name plate with its label.
    void banner(float x0, float y0, float x1, float y1, const std::string& label = "", int scheme = kCream) const {
        nine(kPicBanner, x0, y0, x1 - x0, y1 - y0, 10);
        if (!label.empty()) text((x0 + x1) / 2, (y0 + y1) / 2, label, scheme, 1);
    }
    void slot(float cx, float cy, float side, bool on = false) const {
        nine(on ? kPicSlotOn : kPicSlot, cx - side / 2, cy - side / 2, side, side, 8);
    }
    // The cloth the Collection screen is made of, with its fringe at the bottom and a dark edge.
    void cloth(float x0, float y0, float x1, float y1) const {
        tile(kPicCloth, x0, y0, x1 - x0, y1 - y0);
        tile(kPicFringe, x0, y1 - 28, x1 - x0, 28);
        static const uint32_t kBand[3] = {0xFF2A160C, 0xFF4A2A16, 0xFF6E4424};
        for (int i = 0; i < 3; i++) {
            const float t = float(i);
            fill(x0 + t, y0 + t, x1 - x0 - 2 * t, 1, kBand[i]), fill(x0 + t, y1 - 1 - t, x1 - x0 - 2 * t, 1, kBand[i]);
            fill(x0 + t, y0 + t, 1, y1 - y0 - 2 * t, kBand[i]), fill(x1 - 1 - t, y0 + t, 1, y1 - y0 - 2 * t, kBand[i]);
        }
    }
    // A DS button's name in the game's green, then what it does; its width.
    float hint(float x, float y, const std::string& ds, const std::string& what) const {
        const float a = text(x, y, keys.text(ds), kGreen);
        return a + 5 + text(x + a + 5, y, what, kCream);
    }
    void hints(const std::vector<std::pair<std::string, std::string>>& items) const {
        const Box b = back_box();
        center(kPicBack, float(b.x + b.w / 2), float(b.y + b.h / 2));
        float total = 16;
        for (const auto& [k, t] : items) total += width(keys.text(k)) + 5 + width(t) + 16;
        const float x0 = float(kCanvasW) - 16 - total;
        banner(x0, 324, float(kCanvasW) - 16, 352);
        float x = x0 + 12;
        for (const auto& [k, t] : items) x += hint(x, 337, k, t) + 16;
    }
};

int potion_pic(int p) { return p == 1 ? kPicRedPotion : p == 2 ? kPicPurplePotion : p == 3 ? kPicYellowPotion : -1; }

void art_tabs(const ArtPainter& P, const Menu& m) {
    for (int t = 0; t < int(Tab::Count); t++) {
        const Box b = tab_box(t);
        const bool on = t == int(m.tab());
        P.banner(float(b.x), float(b.y + (on ? 0 : 3)), float(b.x + b.w), float(b.y + b.h + (on ? 2 : 0)));
        if (on) P.fill(float(b.x + 6), float(b.y + 5), float(b.w - 12), float(b.h - 8), 0x5AF4C860);
        P.text(float(b.x + b.w / 2), float(b.y + b.h / 2 + (on ? 1 : 2)), tab_name(Tab(t)), on ? kGold : kDim, 1);
    }
    P.banner(18, 6, 62, 32, P.keys.text("L"), kGreen);
    P.banner(578, 6, 622, 32, P.keys.text("R"), kGreen);
}

void art_items(const ArtPainter& P, const Menu& m, const Inventory& inv) {
    P.cloth(16, 36, 624, 320);
    P.panel(28, 46, 390, 312);
    P.text(42, 64, "Items", kGold);
    P.center(kPicRupee, 312, 64);
    P.text(376, 64, std::to_string(inv.rupees), kCream, 2);
    for (int s = 0; s < kSlots; s++) {
        const Box b = slot_box(s);
        const float cx = float(b.x + b.w / 2), cy = float(b.y + b.h / 2);
        const bool is_item = s < kItemCount;
        const int item = is_item ? kItemSlots[size_t(s)] : -1;
        const bool have = is_item ? inv.has_item(item) : inv.potions[size_t(s - kItemCount)] != 0;
        P.slot(cx, cy, 44, have && is_item && item == inv.equipped);
        if (is_item) P.icon(kPicItem0 + item, cx, cy, have, 34);
        else if (const int pic = potion_pic(inv.potions[size_t(s - kItemCount)]); pic >= 0) P.fit_in(pic, cx, cy, 30);
        if (s == m.cursor()) P.corners(cx - 25, cy - 25, cx + 25, cy + 25);
    }
    P.text(42, 204, "Potions", kGold);
    P.fill(272, 84, 1, 212, 0xFF8C6A3C);
    // In hand
    P.slot(330, 140, 52, true);
    if (inv.equipped >= 0 && inv.equipped < kItemCount) P.fit_in(kPicItem0 + inv.equipped, 330, 140, 42);
    P.text(330, 178, "In hand", kGold, 1);
    // Details, on the list's parchment
    P.parchment(398, 46, 614, 312);
    const int c = m.cursor();
    if (c < kItemCount) {
        const int item = kItemSlots[size_t(c)];
        const bool have = inv.has_item(item);
        P.icon(kPicItem0 + item, 506, 106, have, 64);
        P.banner(420, 150, 592, 176, have ? item_name(item) : "???", have ? kCream : kDim);
        if (have) {
            const std::string t = ntr::say(item_text(item));
            float y = 196;
            for (size_t p = 0; p <= t.size();) {
                const size_t e = t.find('\n', p);
                P.text(424, y, t.substr(p, e == std::string::npos ? std::string::npos : e - p), kInk);
                y += 16;
                if (e == std::string::npos) break;
                p = e + 1;
            }
            if (item == kBow || item == kBombs)
                P.text(424, 244, std::string(item == kBow ? "Arrows  " : "Bombs  ") +
                                     std::to_string(item == kBow ? inv.arrows : inv.bombs), kInk);
            P.text(506, 284, item == inv.equipped ? "In hand" : P.keys.text("A: put in hand"), kInk, 1);
        } else {
            P.text(506, 204, "Not found yet.", kInk, 1);
        }
    } else {
        const int pot = inv.potions[size_t(c - kItemCount)];
        static const char* const kNames[4] = {"Empty bottle", "Red Potion", "Purple Potion", "Yellow Potion"};
        if (const int pic = potion_pic(pot); pic >= 0) P.fit_in(pic, 506, 106, 56);
        P.banner(420, 150, 592, 176, kNames[std::clamp(pot, 0, 3)]);
        if (pot) {
            P.text(424, 196, "Drink it when your hearts", kInk);
            // (in Korean before it is measured: as large as the line above, not as narrow as "run low.")
            P.text(424, 212, ntr::say("run low."), kInk);
            P.text(506, 284, inv.on_train ? "Not on the train" : P.keys.text("A: drink it"), kInk, 1);
        }
    }
    // (what A does there: nothing on an item not found or in hand, an empty bottle, or a potion on the train)
    const bool item = c < kItemCount && inv.has_item(kItemSlots[size_t(c)]) && kItemSlots[size_t(c)] != inv.equipped;
    const bool potion = c >= kItemCount && !inv.on_train && inv.potions[size_t(c - kItemCount)] > 0;
    if (item || potion) P.hints({{"A", item ? "Put in hand" : "Drink"}, {"L R", "Tabs"}, {"B", "Close"}});
    else P.hints({{"L R", "Tabs"}, {"B", "Close"}});
}

void art_collection(const ArtPainter& P, const Menu& m, const Inventory& inv, const Scene& sc) {
    P.cloth(16, 36, 624, 320);
    P.panel(28, 46, 334, 312);
    P.text(42, 64, "Collection", kGold);
    if (!shown_place(sc.place).empty()) P.text(320, 64, shown_place(sc.place), kDim, 2);
    // the Spirit Flute, on its own slot, with the realms' Lokomo marks beneath
    P.slot(81, 132, 78);
    P.icon(kPicFlute, 81, 130, inv.has_flute(), 62);
    P.text(81, 186, list_name(kFluteRow, inv.has_flute()), kCream, 1);
    for (int r = 0; r < 5; r++) P.fit_in(kPicRealm0 + r, float(49 + r * 16), 210, 14);
    // what Link carries, each with the game's own picture
    struct Row {
        int pic;
        std::string label;
    };
    const auto of = [](int found, int total) { return std::to_string(found) + " / " + std::to_string(total); };
    const Row rows[] = {
        {kPicHeart, "Heart Containers  " + of(inv.heart_containers(), kTotalHeartContainers)},
        {kPicRabbit, "Rabbits  " + of(inv.rabbit_count(), kTotalRabbits)},
        {kPicStampBook, "Stamps  " + of(inv.stamp_count(), kTotalStamps)},
        {kPicForceGem, "Force Gems  " + of(inv.force_gem_count(), kTotalForceGems)},
        {kPicRupee, "Rupees  " + std::to_string(inv.rupees)},
        {kPicLetter, "Letters  " + std::to_string(inv.letter_count())},
        {kPicTear, "Tears of Light  " + std::to_string(inv.tears)},
        {kPicKey, "Small Keys  " + std::to_string(inv.small_keys)},
    };
    for (int i = 0; i < int(std::size(rows)); i++) {
        const float y = float(90 + i * 29);
        P.slot(138, y, 26);
        P.fit_in(rows[i].pic, 138, y, 20);
        P.text(156, y, rows[i].label, kCream);
    }
    // the Spirit Flute's songs, on the list's parchment
    P.parchment(342, 46, 614, 312);
    P.text(478, 72, "Songs  " + std::to_string(inv.song_count()) + " / " + std::to_string(kTotalSongs), kInk, 1);
    for (int i = 0; i < kCollectionRows; i++) {
        const Box b = list_box(i);
        const bool have = row_there(i, inv);
        P.banner(float(b.x), float(b.y), float(b.x + b.w), float(b.y + b.h));
        P.icon(i == kGameRow ? kPicStampBook : i == kFluteRow ? kPicFlute : kPicNote0 + i - kSongRow, float(b.x + 16), float(b.y + b.h / 2), have, 20);
        P.text(float(b.x + 32), float(b.y + b.h / 2), list_name(i, have), have && row_works(i, inv) ? kCream : kDim);
        if (m.cursor() == i) P.corners(b, 3);
    }
    P.text(478, 270, P.keys.text(list_note(m.cursor(), inv, 0)), kInk, 1);
    P.text(478, 285, list_note(m.cursor(), inv, 1), kInk, 1);
    if (row_there(m.cursor(), inv) && row_works(m.cursor(), inv)) P.hints({{"A", m.cursor() == kGameRow ? "Open" : m.cursor() == kFluteRow ? "Take out" : "Play song"}, {"L R", "Tabs"}, {"B", "Close"}});
    else P.hints({{"L R", "Tabs"}, {"B", "Close"}});
}

// The Warp Gates by realm (fast_travel.hpp): those not opened yet have no name.
void art_travel(const ArtPainter& P, const Menu& m) {
    namespace tr = ntr::travel;
    const tr::View& v = m.travel();
    P.cloth(16, 36, 624, 320);
    for (int p = 0; p < tr::kPanels; p++) {
        const tr::Box b = tr::panel_box(v, p);
        if (!b.w) continue;
        P.panel(float(b.x), float(b.y), float(b.x + b.w), float(b.y + b.h));
        P.text(float(b.x + 14), float(b.y + tr::kTitleY), tr::panel_title(v, p), kGold);
    }
    for (int i = 0; i < int(v.places.size()); i++) {
        const tr::Box b = tr::row_box(v, i);
        const ntr::FastTravelDestination& d = v.places[size_t(i)];
        const float y = float(b.y + b.h / 2);
        P.text(float(b.x + 10), y, d.row(), tr::usable(v, i) ? kCream : kDim);
        if (!d.unlocked) P.text(float(b.x + b.w - 8), y, v.locked, kDim, 2);
        if (i == m.cursor()) P.corners(Box{b.x, b.y, b.w, b.h}, 1);
    }
    P.text(320, float(tr::kLineY), tr::line(v, m.cursor()), kCream, 1, 580);
    if (tr::usable(v, m.cursor())) P.hints({{"A", v.verb}, {"L R", "Tabs"}, {"B", "Close"}});
    else P.hints({{"L R", "Tabs"}, {"B", "Close"}});
}

void art_page(const ArtPainter& P, Tab tab, int pic, const std::string& title, const std::string& line,
              const std::string& button, bool usable, const Scene& sc, int chosen = 0) {
    P.cloth(16, 36, 624, 320);
    P.panel(28, 46, 612, 312);
    P.banner(200, 58, 440, 86, shown_place(sc.place).empty() ? title : shown_place(sc.place), kGold);
    const Art::Piece& p = P.art.piece(pic);
    const bool saves = tab == Tab::Saves;  // (two buttons: Save and Quit)
    if (!p.empty()) P.center(pic, 320, saves ? 132 : 160, std::min(2.0f, (saves ? 80.0f : 120.0f) / float(std::max(p.w, p.h))));
    P.text(320, saves ? 190 : 236, line, kCream, 1);
    for (int i = 0; i < buttons_on(tab); i++) {
        const Box b = button_box(tab, i);
        P.banner(float(b.x), float(b.y), float(b.x + b.w), float(b.y + b.h), i ? "Quit" : button, usable ? kCream : kDim);
    }
    P.corners(button_box(tab, chosen), 4);
    P.hints({{"A", !saves ? "Open" : chosen ? "Quit" : "Save"}, {"L R", "Tabs"}, {"B", "Close"}});
}

// The atlas given to the presenter, the first time and again after its context went.
void upload(ntr::GlPresenter& gl, const Art& art, bool& uploaded) {
    if (uploaded && gl.has_ui_image(kAtlasSlot)) return;
    // (the xBR-enlarged atlas, smooth at any size, when the GPU takes a picture that large)
    const int k = art.hd_scale(), mt = gl.max_texture();
    if (k > 1 && !art.hd_pixels().empty() && mt >= art.width() * k && mt >= art.height() * k)
        gl.set_ui_image(kAtlasSlot, art.width() * k, art.height() * k, art.hd_pixels().data(), true);
    else
        gl.set_ui_image(kAtlasSlot, art.width(), art.height(), art.pixels().data());
    uploaded = true;
}

}  // namespace

void draw_counts(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const Counts& counts, const ntr::Rect& picture,
                 float px, float alpha) {
    if (!counts.any() || !art.ok() || alpha <= 0.0f) return;
    upload(gl, art, uploaded);
    constexpr float kSide = 11.0f, kStep = 11.5f, kGap = 4.0f;  // (DS pixels)
    float x = picture.x + 4.0f * px;
    const float y = picture.y + (6.0f + 11.0f * float(counts.heart_rows)) * px;
    const auto row = [&](int id, int n) {
        const Art::Piece& p = art.piece(id);
        if (p.empty()) return;
        const float s = kSide * px / float(std::max(p.w, p.h)), w = float(p.w) * s, h = float(p.h) * s;
        for (int i = 0; i < n; i++, x += kStep * px)
            gl.ui_image_part(kAtlasSlot, {x + (kSide * px - w) / 2, y + (kSide * px - h) / 2, w, h}, float(p.x) / float(art.width()),
                             float(p.y) / float(art.height()), float(p.x + p.w) / float(art.width()),
                             float(p.y + p.h) / float(art.height()), alpha);
        if (n > 0) x += kGap * px;
    };
    row(kPicTear, counts.tears), row(kPicKey, counts.keys);
}

void draw(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const Menu& menu, const Inventory& inv,
          const Scene& scene, int w, int h, const ntr::MenuKeys& keys) {
    if (!menu.is_open() || w <= 0 || h <= 0) return;
    if (!art.ok()) {
        draw_plain(gl, menu, inv, scene, w, h);
        return;
    }
    upload(gl, art, uploaded);
    gl.fill({0, 0, float(w), float(h)}, 0xB8140C04);  // (the game behind, darkened)
    const ArtPainter P{gl, art, fit(w, h), keys};
    art_tabs(P, menu);
    switch (menu.tab()) {
        case Tab::Items: art_items(P, menu, inv); break;
        case Tab::Collection: art_collection(P, menu, inv, scene); break;
        case Tab::Travel: art_travel(P, menu); break;
        case Tab::Map:
            art_page(P, Tab::Map, kPicTabMap, "Map", "The game's own map of where Link is.", "Open the map", true,
                     scene);
            break;
        case Tab::RailMap:
            art_page(P, Tab::RailMap, kPicRealms, "Rail Map", "The Spirit Tracks of every realm.", "Open the Rail Map",
                     true, scene);
            break;
        case Tab::Saves:
            art_page(P, Tab::Saves, kPicTabSave, "Save", "Saves with the game's own save screen.", "Save", true,
                     scene, menu.cursor());
            break;
        default: break;
    }
}

void draw_wheel(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const ntr::QuickWheel& wheel,
                const std::vector<ntr::QuickWheelSlot>& slots, int w, int h,
                const ntr::MenuKeys& keys) {
    if (!wheel.is_open() || slots.empty() || w <= 0 || h <= 0) return;
    if (!art.ok()) {
        ntr::draw_quick_wheel_plain(gl, w, h, wheel, slots);
        return;
    }
    upload(gl, art, uploaded);
    gl.fill({0, 0, float(w), float(h)}, 0x90140C04);  // (the game behind, darkened)
    const int n = int(slots.size());
    const ntr::QuickWheelLayout l = ntr::QuickWheelLayout::at(w, h, n);
    // (its canvas has (0, 0) in the ring's middle)
    const ArtPainter P{gl, art, {l.scale, int(std::lround(l.cx)), int(std::lround(l.cy))}, keys};
    const float side = l.icon / l.scale;
    for (int i = 0; i < n; i++) {
        const ntr::QuickWheelSlot& s = slots[size_t(i)];
        const bool on = i == wheel.selected();
        float x, y;
        l.slot_center(i, n, x, y);
        x = (x - l.cx) / l.scale, y = (y - l.cy) / l.scale;
        const int pic = s.is_potion ? potion_pic(s.id) : s.id == kFluteSlot ? kPicFlute : kPicItem0 + s.id;
        P.slot(x, y, side, on);
        P.fit_in(pic, x, y, side * 0.72f);
        if (s.count >= 0) P.text(x + side / 2 - 5, y + side / 2 - 9, std::to_string(s.count), kGreen, 2);
        if (on) P.corners(x - side / 2 - 4, y - side / 2 - 4, x + side / 2 + 4, y + side / 2 + 4);
    }
    const int sel = wheel.selected();
    if (sel < 0 || sel >= n) return;
    const std::string name = slots[size_t(sel)].name;
    const float half = std::max(58.0f, P.width(name) / 2 + 14);
    P.banner(-half, -26, half, 2, name);
    // (A takes, B leaves: under the name)
    const char* const take = slots[size_t(sel)].is_potion ? "Drink" : "Take";
    const float across = P.width(keys.text("A")) + P.width(take) + P.width(keys.text("B")) + P.width("Close") + 10 + 14;
    P.hint(P.hint(-across / 2, 18, "A", take) - across / 2 + 14, 18, "B", "Close");
}

}  // namespace st::showcase
