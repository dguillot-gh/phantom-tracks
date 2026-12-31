// The adventure menu's drawing (ph_adventure_draw.hpp).
#include "ph_adventure_draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "gl_present.hpp"
#include "hd_art.hpp"
#include "ph_text.hpp"
#include "ph_timer_art.hpp"
#include "quick_wheel_draw.hpp"

namespace ph::adventure {

// ---- drawing -----------------------------------------------------------------------------------------------------------
namespace {

// The HD letters' colours (filled, outlined) for each scheme: the ROM font's own (ph_adventure_art.cpp).
constexpr uint32_t kHdText[kSchemes][2] = {
    {0xFF2E1E0E, 0xFFC8A46A},  // ink on sand
    {0xFF3A240C, 0xFFD2AA66},  // ink on gold
    {0xFFFCF6E4, 0xFF281C10},  // cream, dark edge
    {0xFF121E6E, 0xFFBEE6EC},  // the selected tab's navy
    {0xFF644C2E, 0xFFB89662},  // faded
};

struct Painter {
    ntr::GlPresenter& gl;
    const Art& art;
    Fit f;
    const ntr::MenuKeys& keys;
    bool hd = ph::hd_font_info() != nullptr;  // (the game's HD text font: letters made at the window's own size)

    ntr::Rect win(float x, float y, float w, float h) const {
        return {float(f.x) + x * f.scale, float(f.y) + y * f.scale, w * f.scale, h * f.scale};
    }
    void part(const Art::Piece& p, float sx, float sy, float sw, float sh, float x, float y, float w, float h) const {
        if (p.empty() || sw <= 0 || sh <= 0) return;
        const float aw = float(art.width()), ah = float(art.height());
        // (smooth sampling stays half an enlarged pixel inside the part: no seams between tiles)
        const float in = 0.5f / float(std::max(1, art.hd_scale()));
        gl.ui_image_part(kAtlasSlot, win(x, y, w, h), (float(p.x) + sx + in) / aw, (float(p.y) + sy + in) / ah,
                         (float(p.x) + sx + sw - in) / aw, (float(p.y) + sy + sh - in) / ah);
    }
    // A piece at (x, y) top left, `k` times its size.
    void put(int id, float x, float y, int k = 1) const {
        const Art::Piece& p = art.piece(id);
        part(p, 0, 0, float(p.w), float(p.h), x, y, float(p.w * k), float(p.h * k));
    }
    // ... centred on (cx, cy).
    void center(int id, float cx, float cy, int k = 1) const {
        const Art::Piece& p = art.piece(id);
        put(id, cx - float(p.w * k / 2), cy - float(p.h * k / 2), k);
    }
    // ... fitted into a box `side` pixels across (whole times, or half size when larger).
    void fit_in(int id, float cx, float cy, int side) const {
        const Art::Piece& p = art.piece(id);
        if (p.empty()) return;
        const int big = std::max(p.w, p.h);
        if (big > side) {
            const float s = float(side) / float(big);
            part(p, 0, 0, float(p.w), float(p.h), cx - float(p.w) * s / 2, cy - float(p.h) * s / 2, float(p.w) * s,
                 float(p.h) * s);
        } else {
            center(id, cx, cy, std::max(1, side / big));
        }
    }
    // ... `side` pixels across, whatever its size (the quick wheel's, large).
    void picture(int id, float cx, float cy, float side) const {
        const Art::Piece& p = art.piece(id);
        if (p.empty()) return;
        const float s = side / float(std::max(p.w, p.h)), w = float(p.w) * s, h = float(p.h) * s;
        part(p, 0, 0, float(p.w), float(p.h), cx - w / 2, cy - h / 2, w, h);
    }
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
        const float sx[3] = {0, m, pw - m}, sw[3] = {m, pw - 2 * m, m};
        const float dx[3] = {x, x + m, x + w - m}, dw[3] = {m, w - 2 * m, m};
        const float sy[3] = {0, m, ph - m}, shh[3] = {m, ph - 2 * m, m};
        const float dy[3] = {y, y + m, y + h - m}, dh[3] = {m, h - 2 * m, m};
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) part(p, sx[i], sy[j], sw[i], shh[j], dx[i], dy[j], dw[i], dh[j]);
    }
    // A pill stretched sideways (its ends kept).
    void pill(int id, float x, float y, float w, float m = 14) const {
        const Art::Piece& p = art.piece(id);
        if (p.empty()) return;
        const float pw = float(p.w), ph = float(p.h);
        part(p, 0, 0, m, ph, x, y, m, ph);
        part(p, m, 0, pw - 2 * m, ph, x + m, y, w - 2 * m, ph);
        part(p, pw - m, 0, m, ph, x + w - m, y, m, ph);
    }
    void fill(float x, float y, float w, float h, uint32_t argb) const { gl.fill(win(x, y, w, h), argb); }
    // The HD letters' capital height (window pixels) for `s`: the ROM font's size, smaller when that would be wider
    // than the ROM font's line (the layout is made for its widths).
    float hd_cap(const std::string& s, float* width) const {
        float cap = 9.0f * f.scale;
        const float room = float(art.text_width(s)) * 1.06f * f.scale;
        float w = gl.sharp_label(0, 0, cap, s, 0, 0, 0, false);
        if (w > room && room > 0 && s.size() > 2) {  // (a letter, a key's name, keeps its size: the ROM font's J is narrow)
            cap = std::max(5.0f, cap * room / w);
            w = gl.sharp_label(0, 0, cap, s, 0, 0, 0, false);
        }
        if (width) *width = w / f.scale;
        return cap;
    }
    // Its width on the canvas.
    float width(const std::string& s) const {
        if (!hd) return float(art.text_width(s));
        float w = 0;
        hd_cap(s, &w);
        return w;
    }
    // Text: align 0 left, 1 centre, 2 right; y is the middle of the line.
    float text(float x, float y, const std::string& s, int scheme, int align = 0) const {
        if (hd) {
            float w = 0;
            const float cap = hd_cap(s, &w);
            if (align == 1) x -= w / 2;
            else if (align == 2) x -= w;
            const float edge = std::max(1.0f, std::round(f.scale * 0.75f));
            gl.sharp_label(float(f.x) + x * f.scale, float(f.y) + y * f.scale, cap, s, kHdText[scheme][0],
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
    // The game's green digits, right-aligned to x, bottom at y.
    void digits(float x, float y, int n) const {
        const std::string s = std::to_string(std::max(0, n));
        for (auto it = s.rbegin(); it != s.rend(); ++it) {
            const int id = kPicDigit0 + (*it - '0');
            const Art::Piece& p = art.piece(id);
            x -= float(p.w);
            put(id, x, y - float(p.h));
            x -= 1;
        }
    }
    void icon(int id, float cx, float cy, bool have, int k = 1) const { center(have ? id : kSil0 + id, cx, cy, k); }
    // The game's orange selection corners around a box (each corner at its own size).
    void corners(float x0, float y0, float x1, float y1) const {
        const Art::Piece& p = art.piece(kPicCorners);
        if (p.empty()) return;
        const float hw = float(p.w / 2), hh = float(p.h / 2), rw = float(p.w) - hw, rh = float(p.h) - hh;
        part(p, 0, 0, hw, hh, x0, y0, hw, hh);
        part(p, hw, 0, rw, hh, x1 - rw, y0, rw, hh);
        part(p, 0, hh, hw, rh, x0, y1 - rh, hw, rh);
        part(p, hw, hh, rw, rh, x1 - rw, y1 - rh, rw, rh);
    }
    void corners(const Box& b, float out) const {
        corners(float(b.x) - out, float(b.y) - out, float(b.x + b.w) + out, float(b.y + b.h) + out);
    }
    void sand_frame(float x0, float y0, float x1, float y1) const {
        tile(kPicSand, x0, y0, x1 - x0, y1 - y0);
        static const uint32_t kBand[4] = {0xFF543E24, 0xFF80623C, 0xFF80623C, 0xFF967648};
        for (int i = 0; i < 4; i++) {
            const float t = float(i);
            fill(x0 + t, y0 + t, x1 - x0 - 2 * t, 1, kBand[i]);
            fill(x0 + t, y1 - 1 - t, x1 - x0 - 2 * t, 1, kBand[i]);
            fill(x0 + t, y0 + t, 1, y1 - y0 - 2 * t, kBand[i]);
            fill(x1 - 1 - t, y0 + t, 1, y1 - y0 - 2 * t, kBand[i]);
        }
        for (float x = x0 + 6; x < x1 - 6; x += 4) fill(x, y0 + 5, 1, 1, 0xFF6E5432), fill(x, y1 - 6, 1, 1, 0xFF6E5432);
        for (float y = y0 + 6; y < y1 - 6; y += 4) fill(x0 + 5, y, 1, 1, 0xFF6E5432), fill(x1 - 6, y, 1, 1, 0xFF6E5432);
    }
    void panel(float x0, float y0, float x1, float y1) const { nine(kPicPanel, x0, y0, x1 - x0, y1 - y0, 14); }
    void plank(float x0, float y0, float x1, float y1, const std::string& label = "") const {
        tile(kPicWood, x0, y0, x1 - x0, y1 - y0);
        fill(x0, y0, x1 - x0, 1, 0xFF6E4A22), fill(x0, y1 - 1, x1 - x0, 1, 0xFF6E4A22);
        fill(x0, y0, 1, y1 - y0, 0xFF6E4A22), fill(x1 - 1, y0, 1, y1 - y0, 0xFF6E4A22);
        if (!label.empty()) text((x0 + x1) / 2, (y0 + y1) / 2, label, kInk, 1);
    }
    float key_width(const std::string& ds) const { return std::max(18.0f, width(keys.text(ds)) + 12); }
    // A DS button's name (the player's control for it) on a small teal bubble, centred at (cx, cy); its width.
    float key(float cx, float cy, const std::string& ds) const {
        const std::string k = keys.text(ds);
        const float w = std::max(18.0f, width(k) + 12);
        const Art::Piece& p = art.piece(kPicTabTeal);
        if (!p.empty()) {
            const float m = 8, pw = float(p.w), ph = float(p.h), h = 18;
            part(p, 0, 0, m, ph, cx - w / 2, cy - h / 2, m, h);
            part(p, m, 0, pw - 2 * m, ph, cx - w / 2 + m, cy - h / 2, w - 2 * m, h);
            part(p, pw - m, 0, m, ph, cx + w / 2 - m, cy - h / 2, m, h);
        }
        text(cx, cy - 1, k, kNavy, 1);
        return w;
    }
    void hints(const std::vector<std::pair<std::vector<std::string>, std::string>>& items) const {
        center(kPicBack, 30, 338);
        float total = 8;
        for (const auto& [names, t] : items) {
            for (const std::string& k : names) total += std::max(18.0f, width(keys.text(k)) + 12) + 3;
            total += width(t) + 14;
        }
        const float x0 = float(kCanvasW) - 16 - total;
        plank(x0, 326, float(kCanvasW) - 16, 350);
        float x = x0 + 8;
        for (const auto& [names, t] : items) {
            for (const std::string& k : names) {
                const float w = std::max(18.0f, width(keys.text(k)) + 12);
                key(x + w / 2, 338, k);
                x += w + 3;
            }
            x += text(x + 1, 337, t, kInk) + 13;
        }
    }
};

int item_pic(int item) {
    switch (item) {
        case kBow: return kPicBow;
        case kBoomerang: return kPicBoomerang;
        case kBombs: return kPicBombs;
        case kBombchus: return kPicChus;
        case kHook: return kPicHook;
        case kHammer: return kPicHammer;
        case kShovel: return kPicShovel;
        default: return -1;
    }
}
int potion_pic(int p) { return p == 1 ? kPicRedPotion : p == 2 ? kPicPurplePotion : p == 3 ? kPicYellowPotion : -1; }

void draw_tabs(const Painter& P, const Menu& m) {
    for (int t = 0; t < int(Tab::Count); t++) {
        const Box b = tab_box(t);
        const bool on = t == int(m.tab());
        P.pill(on ? kPicTabTealOn : kPicTabBrown, float(b.x), float(b.y + (on ? 3 : 1)), float(b.w));
        P.text(float(b.x + b.w / 2), float(b.y + (on ? 14 : 12)), tab_name(Tab(t)), on ? kNavy : kInk, 1);
    }
    P.center(kPicPrev, 52, 16);
    P.key(30, 16, "L");
    P.center(kPicNext, 588, 16);
    P.key(610, 16, "R");
}

void draw_items(const Painter& P, const Menu& m, const Inventory& inv, bool at_sea) {
    P.sand_frame(16, 36, 624, 320);
    P.panel(28, 46, 390, 312);
    P.text(42, 62, "Items", kGold);
    P.center(kPicRupee, 318, 62);
    P.text(376, 62, std::to_string(inv.rupees), kGold, 2);
    for (int s = 0; s < kSlots; s++) {
        const Box b = slot_box(s);
        const float cx = float(b.x + 20), cy = float(b.y + 20);
        P.center(kPicSlot, cx, cy);
        if (s < 7) {
            const int item = kItemSlots[size_t(s)];
            const bool have = inv.has(item);
            P.icon(item_pic(item), cx, cy, have, 2);
            if (have && inv.max_ammo(item)) P.digits(cx + 19, cy + 19, inv.ammo[size_t(item)]);
            if (have && item == inv.equipped) P.fill(cx - 17, cy + 15, 6, 4, 0xFFE8821E);  // (in hand: a mark)
        } else if (const int pic = potion_pic(inv.potions[size_t(s - 7)]); pic >= 0) {
            P.center(pic, cx, cy, 2);
        }
        if (s == m.cursor()) P.corners(cx - 23, cy - 23, cx + 23, cy + 23);
    }
    P.text(42, 196, "Potions", kGold);
    P.fill(272, 84, 1, 212, 0xFF96681E);
    // In hand
    P.center(kPicSlot, 330, 140);
    if (const int pic = item_pic(inv.equipped); pic >= 0) P.center(pic, 330, 140, 2);
    P.text(330, 172, "In hand", kGold, 1);
    // Details
    P.sand_frame(400, 46, 612, 312);
    const int c = m.cursor();
    const int item = c < 7 ? kItemSlots[size_t(c)] : -1;
    const bool have = item >= 0 && inv.has(item);
    if (item >= 0) {
        P.icon(item_pic(item), 506, 104, have, 4);
        P.plank(416, 150, 596, 172, have ? item_name(item) : "???");
        if (have) {
            std::string t = item_text(item);
            float y = 194;
            for (size_t p = 0; p <= t.size();) {
                const size_t e = t.find('\n', p);
                P.text(416, y, t.substr(p, e == std::string::npos ? std::string::npos : e - p), kInk);
                y += 16;
                if (e == std::string::npos) break;
                p = e + 1;
            }
            if (const int mx = inv.max_ammo(item)) {
                const int lv = item == kBow ? inv.quiver : item == kBombs ? inv.bomb_bag : inv.chu_bag;
                const int bag = item == kBow ? (lv ? kPicQuiver1 : kPicQuiver0)
                                : item == kBombs ? (lv ? kPicBombBag1 : kPicBombBag0) : (lv ? kPicChuBag1 : kPicChuBag0);
                P.center(bag, 432, 258);
                P.text(452, 258, std::to_string(inv.ammo[size_t(item)]) + " / " + std::to_string(mx), kInk);
            }
            P.text(506, 292, item == inv.equipped ? "In hand" : P.keys.text("A: put in hand"), kInk, 1);
        } else {
            P.text(506, 200, "Not found yet.", kDim, 1);
        }
    } else if (const int pic = potion_pic(inv.potions[size_t(c - 7)]); pic >= 0) {
        P.center(pic, 506, 104, 4);
        static const char* const kNames[4] = {"", "Red Potion", "Purple Potion", "Yellow Potion"};
        P.plank(416, 150, 596, 172, kNames[std::clamp(inv.potions[size_t(c - 7)], 0, 3)]);
        P.text(416, 194, "Drink it when your hearts", kInk);
        P.text(416, 210, "run low.", kInk);
        P.text(506, 292, at_sea ? "On land only" : P.keys.text("A: drink it"), at_sea ? kDim : kInk, 1);
    } else {
        P.plank(416, 150, 596, 172, "Empty bottle");
    }
    // (what A does there: nothing on an item not found or in hand, an empty bottle, or a potion at sea)
    const bool can_take = c < 7 && inv.has(kItemSlots[size_t(c)]) && kItemSlots[size_t(c)] != inv.equipped;
    const bool potion = c >= 7 && !at_sea && inv.potions[size_t(c - 7)] > 0;
    if (can_take || potion) P.hints({{{"A"}, can_take ? "Put in hand" : "Drink"}, {{"L", "R"}, "Tabs"}, {{"B"}, "Close"}});
    else P.hints({{{"L", "R"}, "Tabs"}, {{"B"}, "Close"}});
}

void draw_collection(const Painter& P, const Inventory& inv) {
    P.sand_frame(16, 36, 624, 320);
    // the hourglass and its sand
    P.center(kPicHourglassPanel, 66, 118);
    P.icon(kPicHourglass, 66, 104, inv.has(kHourglass));
    if (inv.has(kHourglass)) {
        const uint32_t s = inv.sand_frames / 60;
        char t[16];
        std::snprintf(t, sizeof t, "%u:%02u", s / 60, s % 60);
        P.text(66, 170, t, kGold, 1);
    }
    P.center(kPicSlot, 132, 76);
    P.icon(inv.has(kPhantomSword) ? kPicPhantomSword : kPicSword, 132, 76, inv.has(kSword) || inv.has(kPhantomSword));
    P.center(kPicSlot, 132, 124);
    P.icon(kPicShield, 132, 124, inv.has(kShield));
    // the pure metals (shown once the Phantom Sword is forged: the game keeps no flag for them that is known here)
    P.center(kPicMetalsPanel, 222, 76);
    const bool forged = inv.has(kPhantomSword);
    P.icon(kPicCrimsonine, 194, 74, forged);
    P.icon(kPicAzurine, 222, 74, forged);
    P.icon(kPicAquanine, 250, 74, forged);
    // the bags
    P.center(kPicSlotWide, 222, 124);
    P.icon(inv.quiver ? kPicQuiver1 : kPicQuiver0, 194, 124, inv.has(kBow));
    P.icon(inv.bomb_bag ? kPicBombBag1 : kPicBombBag0, 222, 124, inv.has(kBombs));
    P.icon(inv.chu_bag ? kPicChuBag1 : kPicChuBag0, 250, 124, inv.has(kBombchus));
    // the spirits, their levels and gems, on the game's own panel
    P.center(kPicSpiritPanel, 140, 222);
    P.icon(kPicSpiritPower, 88, 230, inv.has(kSpiritPower));
    P.icon(kPicSpiritWisdom, 114, 230, inv.has(kSpiritWisdom));
    P.icon(kPicSpiritCourage, 101, 206, inv.has(kSpiritCourage));
    const auto level = [&](int lv1, int lv2) { return inv.has(lv2) ? 2 : inv.has(lv1) ? 1 : 0; };
    if (const int lv = level(kPowerLv1, kPowerLv2)) P.text(86, 250, "Lv" + std::to_string(lv), kGold, 1);
    if (const int lv = level(kWisdomLv1, kWisdomLv2)) P.text(116, 250, "Lv" + std::to_string(lv), kGold, 1);
    if (const int lv = level(kCourageLv1, kCourageLv2)) P.text(101, 188, "Lv" + std::to_string(lv), kGold, 1);
    P.center(kPicGemCourage, 190, 204), P.digits(202, 214, inv.gems[0]);
    P.center(kPicGemPower, 174, 234), P.digits(186, 244, inv.gems[1]);
    P.center(kPicGemWisdom, 206, 234), P.digits(218, 244, inv.gems[2]);
    // keys
    const int keys[3] = {kSunKey, kGhostKey, kKingsKey}, key_pics[3] = {kPicSunKey, kPicGhostKey, kPicKingsKey};
    for (int k = 0; k < 3; k++) {
        P.center(kPicSlot, 270, float(186 + k * 44));
        P.icon(key_pics[k], 270, float(186 + k * 44), inv.has(keys[k]));
    }
    // treasure maps, hearts
    P.center(kPicTreasureMap, 40, 296);
    P.digits(72, 304, inv.treasure_maps());
    P.text(80, 296, "Treasure maps", kInk);
    P.center(kPicHeart, 196, 296);
    char hearts[16];
    std::snprintf(hearts, sizeof hearts, "%d / %d", inv.hearts / 4, inv.max_hearts / 4);
    P.text(208, 296, hearts, kInk);
    // treasure
    P.panel(300, 46, 612, 176);
    P.text(314, 62, "Treasure", kGold);
    for (int k = 0; k < 8; k++) {
        const float x = float(336 + (k % 4) * 72), y = float(96 + (k / 4) * 42);
        const int n = inv.treasure[size_t(k)];
        P.fit_in(n ? kPicTreasure0 + k : kSil0 + kPicTreasure0 + k, x, y, 30);
        if (n) P.text(x + 18, y + 10, "x" + std::to_string(n), kCream);
    }
    // ship parts, on the game's grey
    P.fill(300, 184, 312, 128, 0xFF969CA0);
    P.text(314, 198, "Ship Parts", kInk);
    for (int k = 0; k < 8; k++) {
        const float x = float(338 + (k % 4) * 72), y = float(238 + (k / 4) * 44);
        P.center(kPicPartTile, x, y);
        P.center(kPicPart0 + k, x, y);
        const int n = inv.ship_parts[size_t(k)];
        P.text(x + 20, y + 12, std::to_string(n) + "/9", n ? kCream : kDim);
    }
    // the game's own Collection: a spirit is chosen there
    const Box b = button_box(Tab::Collection, 0);
    P.plank(float(b.x), float(b.y), float(b.x + b.w), float(b.y + b.h), inv.has(kSpiritPower) || inv.has(kSpiritWisdom) || inv.has(kSpiritCourage) ? "Choose a spirit" : "The game's Collection");
    P.corners(b, 4);
    P.hints({{{"A"}, "Open"}, {{"L", "R"}, "Tabs"}, {{"B"}, "Close"}});
}

void draw_map(const Painter& P, const Inventory& inv, const Scene& sc) {
    P.sand_frame(16, 36, 624, 320);
    P.panel(28, 46, 612, 312);
    P.plank(160, 64, 480, 88, sc.place.empty() ? "Somewhere" : sc.place);
    P.text(320, 112, sc.at_sea ? "Link is out at sea." : "Link is here.", kGold, 1);
    P.center(kPicHeart, 248, 150);
    char hearts[32];
    std::snprintf(hearts, sizeof hearts, "Hearts  %d / %d", inv.hearts / 4, inv.max_hearts / 4);
    P.text(262, 150, hearts, kGold);
    P.center(kPicTreasureMap, 248, 180);
    P.text(262, 180, "Treasure maps  " + std::to_string(inv.treasure_maps()) + " / 31", kGold);
    P.text(320, 222, "Notes and routes are drawn on the game's own map.", kInk, 1);
    const Box b = button_box(Tab::Map, 0);
    P.plank(float(b.x), float(b.y), float(b.x + b.w), float(b.y + b.h), sc.at_sea ? "Open the Sea Chart" : "Open the map");
    P.corners(b, 5);
    P.hints({{{"A"}, "Open"}, {{"L", "R"}, "Tabs"}, {{"B"}, "Close"}});
}

void draw_sea(const Painter& P, const Menu& m, const Inventory& inv, const Scene& sc) {
    P.sand_frame(16, 36, 624, 320);
    // the four charts: the game's own chart where Link has it (4:3, as on the DS)
    const float mx = 28, qw = 145, qh = 109, my = 46 + (266 - 2 * qh) / 2;
    for (int q = 0; q < 4; q++) {
        const SeaQuarter& quarter = kSeaPage[size_t(q)];
        const bool has = inv.has(quarter.chart);
        const float x = mx + float(q % 2) * qw, y = my + float(q / 2) * qh;
        if (has) {
            const Art::Piece& c = P.art.piece(kPicChart0 + quarter.sea);
            if (c.empty()) P.tile(kPicSea, x, y, qw, qh);
            else P.part(c, 0, 0, float(c.w), float(c.h), x, y, qw, qh);
        }
        else P.fill(x, y, qw, qh, 0xFFC8B07A);
        P.text(x + 14, y + 12, quarter.name, has ? kCream : kDim, 1);
        if (!has) P.text(x + qw / 2, y + qh / 2, "No chart yet", kDim, 1);
    }
    P.fill(mx, my + qh - 1, qw * 2, 2, 0xFF60201A);
    P.fill(mx + qw - 1, my, 2, qh * 2, 0xFF60201A);
    for (float t = 0; t < 3; t++) {
        P.fill(mx - t, my - t, qw * 2 + 2 * t, 1, 0xFF60201A), P.fill(mx - t, my + qh * 2 + t - 1, qw * 2 + 2 * t, 1, 0xFF60201A);
        P.fill(mx - t, my - t, 1, qh * 2 + 2 * t, 0xFF60201A), P.fill(mx + qw * 2 + t - 1, my - t, 1, qh * 2 + 2 * t, 0xFF60201A);
    }
    // the golden frogs' warps
    P.panel(330, 46, 612, 312);
    P.plank(344, 58, 598, 80, sc.at_sea ? std::string("At sea") : sc.place);
    P.center(kPicSlate, 356, 104);
    P.text(372, 104, inv.has(kCycloneSlate) ? "Cyclone Slate warps" : "Cyclone Slate: not found yet", kGold);
    for (int k = 0; k < kFrogs; k++) {
        const float y = float(128 + k * 20);
        const bool on = inv.adventure_flag(kFrogFlag0 + k);
        P.icon(kPicCyclone, 354, y, on);
        P.text(366, y, on ? frog_place(k) : "???", on ? kGold : kDim);
        if (!on) P.text(594, y, "Not found yet", kDim, 2);
    }
    static const char* const kButtons[4] = {"Sea Chart", "Cyclone Slate", "Salvage", "Fish"};
    for (int b = 0; b < buttons_on(Tab::SeaChart); b++) {
        if (!button_shown(Tab::SeaChart, b, inv, sc.at_sea)) continue;
        const Box bx = button_box(Tab::SeaChart, b);
        const bool usable = b != 1 || (sc.at_sea && inv.has(kCycloneSlate));
        P.plank(float(bx.x), float(bx.y), float(bx.x + bx.w), float(bx.y + bx.h));
        P.text(float(bx.x + bx.w / 2), float(bx.y + bx.h / 2), kButtons[b], usable ? kInk : kDim, 1);
        if (m.cursor() == b) P.corners(bx, 4);
    }
    P.hints({{{"A"}, "Open"}, {{"L", "R"}, "Tabs"}, {{"B"}, "Close"}});
}

// The golden frogs' places by the sea's quarters (fast_travel.hpp): those not found yet have no name.
void draw_travel(const Painter& P, const Menu& m) {
    namespace tr = ntr::travel;
    const tr::View& v = m.travel();
    P.sand_frame(16, 36, 624, 320);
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
        const bool floors = v.marked >= 0;  // (the temple's, no cyclone's)
        if (!floors) P.icon(kPicCyclone, float(b.x + 12), y, d.unlocked);
        P.text(float(b.x + b.w - 6), y, d.note.c_str(), tr::usable(v, i) ? kInk : kDim, 2);
        if (floors && d.id == v.marked) P.text(float(b.x + b.w - (d.note.empty() ? 6 : 44)), y, v.mark, kGold, 2);
        P.text(float(b.x + (floors ? 8 : 24)), y, d.row(), tr::usable(v, i) ? kInk : kDim);
        if (!d.unlocked) P.text(float(b.x + b.w - 6), y, "Not found yet", kDim, 2);
        if (i == m.cursor()) P.corners(Box{b.x, b.y, b.w, b.h}, 1);
    }
    P.text(320, float(tr::kLineY), tr::line(v, m.cursor()), kInk, 1);
    if (tr::usable(v, m.cursor())) P.hints({{{"A"}, v.verb}, {{"L", "R"}, "Tabs"}, {{"B"}, "Close"}});
    else P.hints({{{"L", "R"}, "Tabs"}, {{"B"}, "Close"}});
}

void draw_saves(const Painter& P, int chosen) {
    P.sand_frame(16, 36, 624, 320);
    P.panel(150, 80, 490, 290);
    P.plank(200, 100, 440, 124, "Save your adventure");
    P.text(320, 146, "Saves with the game's own save screen,", kGold, 1);
    P.text(320, 162, "as the Menu bar's Save button does.", kGold, 1);
    for (int i = 0; i < buttons_on(Tab::Saves); i++) {
        const Box b = button_box(Tab::Saves, i);
        P.plank(float(b.x), float(b.y), float(b.x + b.w), float(b.y + b.h), i ? "Quit" : "Save");
    }
    P.corners(button_box(Tab::Saves, chosen), 5);
    P.hints({{{"A"}, chosen ? "Quit" : "Save"}, {{"L", "R"}, "Tabs"}, {{"B"}, "Close"}});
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

// The temple timer's own drawings given to the presenter when they are first shown (and after its context went).
constexpr int kTimerSlot = kAtlasSlot + 1;
bool timer_art_ready(ntr::GlPresenter& gl) {
    if (gl.has_ui_image(kTimerSlot)) return true;
    static bool none = false;
    if (none) return false;
    const timer_art::Picture p = timer_art::build(ntr::hd_art());
    none = !p.ok() || gl.max_texture() < p.w;
    if (!none) gl.set_ui_image(kTimerSlot, p.w, p.h, p.argb.data(), true);
    return !none;
}

// The hourglass with its sand where the time is, in the presenter's kGlassSlot: made again only when it looks different
// (a stream that falls: some times a second; still sand: not at all). False: it cannot be, one of the game's four is shown.
constexpr int kGlassSlot = kAtlasSlot + 2;
bool sand_glass_ready(ntr::GlPresenter& gl, const Art& art, bool hd, const SandMotion::Look& sand, uint64_t frame) {
    static timer_art::Glass own;
    static SandGlass game;
    static bool tried[2] = {};
    if (!tried[hd]) {
        tried[hd] = true;
        if (hd) {
            own.build(timer_art::build(ntr::hd_art()));
        } else {
            const Art::Piece &a = art.piece(kPicTimerGlass0), &b = art.piece(kPicTimerGlass0 + 3);
            if (!a.empty() && a.w == b.w && a.h == b.h)
                game.build(art.picture(kPicTimerGlass0), art.picture(kPicTimerGlass0 + 3), a.w, a.h);
        }
    }
    if (hd ? !own.ok() : !game.ok()) return false;
    struct Shown {
        bool hd = false;
        int level = -1, step = 0;
        bool operator==(const Shown&) const = default;
    };
    static Shown shown;
    const uint64_t step = sand.falls ? frame / (hd ? 4 : 6) % 6000 : 0;
    const Shown now{hd, hd ? int(std::ceil(sand.above * 512.0f)) : game.grains_above(sand.above) * 1024 + game.grains_below(sand.above),
                    sand.falls ? int(step) : -1};
    if (now == shown && gl.has_ui_image(kGlassSlot)) return true;
    shown = now;
    if (hd) {
        gl.set_ui_image(kGlassSlot, own.size(), own.size(), own.picture(float(now.level) / 512.0f, sand.falls, float(step) / 15.0f).data(), true);
    } else {
        const std::vector<uint32_t>& px = game.picture(sand.above, int(step), sand.falls);
        const int k = art.hd_scale();  // (enlarged as the digits beside it are: upload())
        if (k > 1 && !art.hd_pixels().empty())
            gl.set_ui_image(kGlassSlot, game.width() * k, game.height() * k, Art::enlarged(px, game.width(), game.height(), k).data(), true);
        else
            gl.set_ui_image(kGlassSlot, game.width(), game.height(), px.data());
    }
    return true;
}

}  // namespace

void draw(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const Menu& menu, const Inventory& inv,
          const Scene& scene, int w, int h, const ntr::MenuKeys& keys) {
    if (!art.ok() || !menu.is_open()) return;
    upload(gl, art, uploaded);
    gl.fill({0, 0, float(w), float(h)}, 0xB8140C04);  // (the game behind, darkened)
    const Painter P{gl, art, fit(w, h), keys};
    draw_tabs(P, menu);
    switch (menu.tab()) {
        case Tab::Items: draw_items(P, menu, inv, scene.at_sea); break;
        case Tab::Collection: draw_collection(P, inv); break;
        case Tab::Map: draw_map(P, inv, scene); break;
        case Tab::SeaChart: draw_sea(P, menu, inv, scene); break;
        case Tab::Travel: draw_travel(P, menu); break;
        case Tab::Saves: draw_saves(P, menu.cursor()); break;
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
    const Painter P{gl, art, {l.scale, int(std::lround(l.cx)), int(std::lround(l.cy))}, keys};
    const float side = l.icon / l.scale;
    for (int i = 0; i < n; i++) {
        const ntr::QuickWheelSlot& s = slots[size_t(i)];
        const bool on = i == wheel.selected();
        float x, y;
        l.slot_center(i, n, x, y);
        x = (x - l.cx) / l.scale, y = (y - l.cy) / l.scale;
        const int pic = s.is_potion ? potion_pic(s.id) : item_pic(s.id);
        P.nine(kPicSlot, x - side / 2, y - side / 2, side, side, 8);
        P.picture(pic, x, y, side * 0.72f);
        if (s.count >= 0) P.digits(x + side / 2 - 3, y + side / 2 - 3, s.count);
        if (on) P.corners(x - side / 2 - 4, y - side / 2 - 4, x + side / 2 + 4, y + side / 2 + 4);
    }
    const int sel = wheel.selected();
    if (sel < 0 || sel >= n) return;
    const std::string name = slots[size_t(sel)].name;
    const float half = std::max(58.0f, P.width(name) / 2 + 12);
    P.plank(-half, -24, half, 2, name);
    // (A takes, B leaves: under the name)
    const char* const take = slots[size_t(sel)].is_potion ? "Drink" : "Take";
    const float a = P.width(take), b = P.width("Close");
    const float ka = P.key_width("A"), kb = P.key_width("B");
    float x = -(ka + 4 + a + 12 + kb + 4 + b) / 2;
    P.key(x + ka / 2, 18, "A"), x += ka + 4;
    P.text(x, 17, take, kCream), x += a + 12;
    P.key(x + kb / 2, 18, "B"), x += kb + 4;
    P.text(x, 17, "Close", kCream);
}

void draw_timer(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const sand_timer::Timer& timer, const ntr::Rect& picture,
                float px, float alpha, bool hd, const SandMotion::Look* sand, uint64_t frame) {
    if (!timer.shown || !art.ok() || alpha <= 0.0f) return;
    upload(gl, art, uploaded);
    // (the game's own spacing, DS pixels: a digit every 13, 7 for the colon, the hourglass before them)
    constexpr float kTop = 3.0f, kHigh = 26.0f, kGlass = 24.0f, kDigit = 13.0f, kColon = 7.0f;
    const float width = kGlass + 4 * kDigit + kColon;
    float x = picture.x + (picture.w - width * px) / 2;
    const auto put = [&](int id, float cell) {
        const Art::Piece& p = art.piece(id);
        if (!p.empty())
            gl.ui_image_part(kAtlasSlot,
                             {x + (cell - float(p.w)) * px / 2, picture.y + (kTop + (kHigh - float(p.h)) / 2) * px, float(p.w) * px, float(p.h) * px},
                             float(p.x) / float(art.width()), float(p.y) / float(art.height()), float(p.x + p.w) / float(art.width()),
                             float(p.y + p.h) / float(art.height()), alpha);
        x += cell * px;
    };
    hd = hd && timer_art_ready(gl);
    const bool running = sand && sand_glass_ready(gl, art, hd, *sand, frame);
    const float turn = running ? sand->turn * 3.14159265f : 0.0f;
    if (hd) {
        // (the sprites whole, where the game's cropped pictures below have their pixels; all digits on one line)
        const auto own = [&](const timer_art::Cell& c, float dx, float dy, float cell) {
            gl.ui_image_part(kTimerSlot, {x + dx * px, picture.y + (kTop + dy) * px, float(c.w) * px, float(c.h) * px},
                             float(c.x) / float(timer_art::kW), float(c.y) / float(timer_art::kH), float(c.x + c.w) / float(timer_art::kW),
                             float(c.y + c.h) / float(timer_art::kH), alpha);
            x += cell * px;
        };
        const auto digit = [&](int d) { own(timer_art::digit(d, timer.low), d == 10 ? -0.5f : -1.0f, 5.0f, d == 10 ? kColon : kDigit); };
        if (running) {
            gl.ui_image_part(kGlassSlot, {x - 4.5f * px, picture.y + (kTop - 3.0f) * px, 32 * px, 32 * px}, 0, 0, 1, 1, alpha, turn);
            x += kGlass * px;
        } else {
            own(timer_art::glass(timer.glass), -4.5f, -3.0f, kGlass);
        }
        digit(timer.minutes / 10), digit(timer.minutes % 10), digit(10), digit(timer.seconds / 10), digit(timer.seconds % 10);
        return;
    }
    const int zero = timer.low ? kPicTimerLow0 : kPicTimerDigit0;
    if (running) {
        const Art::Piece& p = art.piece(kPicTimerGlass0);
        gl.ui_image_part(kGlassSlot, {x + (kGlass - float(p.w)) * px / 2, picture.y + (kTop + (kHigh - float(p.h)) / 2) * px, float(p.w) * px, float(p.h) * px},
                         0, 0, 1, 1, alpha, turn);
        x += kGlass * px;
    } else {
        put(kPicTimerGlass0 + timer.glass, kGlass);
    }
    put(zero + timer.minutes / 10, kDigit), put(zero + timer.minutes % 10, kDigit), put(zero + 10, kColon);
    put(zero + timer.seconds / 10, kDigit), put(zero + timer.seconds % 10, kDigit);
}

}  // namespace ph::adventure
