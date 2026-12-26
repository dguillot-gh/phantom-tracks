// Spirit Tracks's shops, for the controller's shop selector (engine/frontend/src/shop_select.hpp; main.cpp's
// shop_wares): the wares on the counter and where each one is on the touch screen, the shop's buttons along the bottom,
// and when the shopkeeper's words wait for a page turn. Plain logic on the game's memory and the screens' sprites (no
// hooks): games/st/tests/test_st_shop.cpp.
//
// From LinkFarore's ST-PC-Recomp (runtime/src/assist_st.c: shop_wares_track, shop_wares, shop_btn_st,
// shop_page_waiting; v0.9.4-v0.9.5), where they were checked by buttons in Castle Town's, Whittleton's and Papuchia's
// shops:
// - Each ware on the counter is an actor of profile SHIT (the actor table *0x027E0CE4; the actor's +0x90 -> +0x20 the
//   profile; +0xE4 the item, the game's ItemId), shown while +0x58 & 3 == 3. Its position is the actor's +4..+12 (q12).
// - The counter has 3D on both screens: the game draws the touch screen's close-up and the shopkeeper's view on
//   alternate frames, with their own cameras. The close-up's looks down on the counter, the same in every shop; the
//   shopkeeper's looks across it (close_up below). A ware is where it projects on the close-up's frames, and the game
//   takes a touch on it within about 20 px of that point (measured: the red potion at 128, 59).
// - The counter is the game's touch-screen UI 16: *(*0x0204A068) (USA; +0 the current UI, an index into the game's
//   table of touch-screen overlays). The wares' actors are already shown while Link walks in the shop, so this, not
//   the wares, says the player is at the counter.
// - The buttons are sprites along the bottom of the touch screen: Quit alone while choosing, Quit (left) and Buy
//   (right) once a ware is picked up. Tapping another ware then picks that one instead, as on the DS.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "obj_rect.hpp"
#include "st_prompt.hpp"

namespace st::shop {

using Peek = std::function<uint32_t(uint32_t)>;

constexpr uint32_t kActors = 0x027E0CE4;  // -> the actor table (begin, end)
constexpr uint32_t kUi = 0x0204A068;      // -> the touch screen's UI (+0 its number; USA)
constexpr int kCounterUi = 16;            // the shop's counter
constexpr uint32_t kTableMax = 1024;
constexpr uint32_t kWare = 0x53484954;    // 'SHIT'
constexpr int kMaxWares = 8;
constexpr float kHalf = 20;               // a ware's box: 40 px, as the game takes touches on it

struct Ware {
    uint32_t actor = 0;
    int item = -1;  // its ItemId (+0xE4)
    float x = 0, y = 0, z = 0;
};

inline bool in_ram(uint32_t a) { return a >= 0x02000000 && a < 0x02400000; }
inline float q12(uint32_t v) { return float(int32_t(v)) / 4096.0f; }

// The release these addresses are measured in: the USA one (the clean dump and the D-pad patches, one recompiled game).
inline bool usable(const char* game_code, int revision) {
    return game_code && std::string(game_code) == "BKIE" && revision == 0;
}
// The touch screen's UI now (-1: none known); kCounterUi at a shop's counter.
inline int ui(const Peek& peek) {
    const uint32_t u = peek(kUi);
    return in_ram(u) ? int(peek(u)) : -1;
}

// The wares on the counter now, in the actor table's order (none: not at a shop's counter).
inline void counter_wares(const Peek& peek, std::vector<Ware>& out) {
    out.clear();
    const uint32_t mgr = peek(kActors);
    if (!in_ram(mgr)) return;
    const uint32_t t = peek(mgr), e = peek(mgr + 4);
    for (uint32_t q = t; in_ram(q) && q < e && q < t + 4 * kTableMax && int(out.size()) < kMaxWares; q += 4) {
        const uint32_t a = peek(q), pr = in_ram(a) ? peek(a + 0x90) : 0;
        if (!in_ram(pr) || peek(pr + 0x20) != kWare || (peek(a + 0x58) & 3) != 3) continue;
        out.push_back({a, int(peek(a + 0xE4)), q12(peek(a + 4)), q12(peek(a + 8)), q12(peek(a + 12))});
    }
}

// A ware is held up (picked, or turned down and not yet put back): the game lifts it off the counter, above the
// others (0.05 or more; ST-PC-Recomp's shop_picked_ware). The wares all rest at one height. `rest`, if known, is that
// height as seen before (Rest below), so the last ware left on the counter is told held up too.
inline bool ware_raised(const std::vector<Ware>& wares, float rest = std::numeric_limits<float>::quiet_NaN()) {
    if (wares.empty() || (wares.size() < 2 && std::isnan(rest))) return false;
    float lo = wares[0].y, hi = wares[0].y;
    for (const Ware& w : wares) lo = std::min(lo, w.y), hi = std::max(hi, w.y);
    if (!std::isnan(rest)) lo = std::min(lo, rest);
    return hi - lo >= 0.05f;
}

// The counter's resting height: the lowest a ware has been since the player came to the counter (none: NaN).
class Rest {
public:
    float frame(const std::vector<Ware>& wares) {
        if (wares.empty()) return y_ = std::numeric_limits<float>::quiet_NaN();
        for (const Ware& w : wares) y_ = std::isnan(y_) ? w.y : std::min(y_, w.y);
        return y_;
    }
    void reset() { y_ = std::numeric_limits<float>::quiet_NaN(); }

private:
    float y_ = std::numeric_limits<float>::quiet_NaN();
};

// A purchase turned down: a ware held up with Quit alone below it. As a ware is lifted the Quit of the choosing is still
// there for a moment, then no button, then Quit and Buy: that first Quit is not one of a refusal. `buttons`: how many
// are up (ButtonHold).
class TurnedDown {
public:
    bool frame(bool raised, int buttons) {
        if (!raised) return changed_ = false;
        if (buttons != 1) changed_ = true;
        return changed_ && buttons == 1;
    }
    void reset() { changed_ = false; }

private:
    bool changed_ = false;  // the buttons have changed since the ware was lifted
};

// The counter's close-up, not the shopkeeper's view: its camera looks steeply down (the world's up is mostly towards
// the camera). Measured in Castle Town's, Whittleton's, Papuchia's, the Goron Village's and Beedle's shops: 0.96 for
// the close-up in all five, -0.29..0.26 for the other. That the wares all fit on the screen does not tell them apart: in
// the Goron Village they fit in both.
inline bool close_up(const prompt::Matrices& cam) { return cam.c[5] > 0.7f; }

// Where each ware is on the touch screen: taken on a frame of the close-up's that has every ware on the screen, and
// kept until the next such frame; forgotten when no such frame has come for kStale frames (the counter's camera gone).
class Places {
public:
    static constexpr int kStale = 6;
    struct Place {
        uint32_t actor = 0;
        float x = 0, y = 0;
    };
    // One frame: the wares now, and the camera the game drew with (null: none known).
    void frame(const std::vector<Ware>& wares, const prompt::Matrices* cam) {
        age_++;
        if (wares.empty()) {
            places_.clear();
            return;
        }
        if (!cam || !close_up(*cam)) return;
        std::vector<Place> now;
        for (const Ware& w : wares) {
            float sx, sy;
            if (!prompt::project(*cam, w.x, w.y, w.z, sx, sy) || sx < 4 || sx > 252 || sy < 4 || sy > 188) return;
            now.push_back({w.actor, sx, sy});
        }
        places_ = std::move(now), age_ = 0;
    }
    bool fresh() const { return !places_.empty() && age_ <= kStale; }
    const std::vector<Place>& places() const { return places_; }
    void reset() { places_.clear(), age_ = 1 << 20; }

private:
    std::vector<Place> places_;
    int age_ = 1 << 20;
};

// The shop's buttons along the bottom of the touch screen (its sprites: those starting below y 140, joined where they
// touch, each button at least 40 px wide): Quit alone while the player chooses, or Quit (left) and Buy (right) once a
// ware is picked up. Returns how many (0..2); out[0] is Quit, out[1] Buy.
struct Button {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
inline int buttons(const std::vector<ntr::ObjRect>& objs, Button out[2]) {
    std::vector<Button> b;
    for (const ntr::ObjRect& o : objs)
        if (o.y0 >= 140 && o.y0 < 192 && o.w() > 0 && o.h() > 0) b.push_back({o.x0, o.y0, o.x1, o.y1});
    // (join the sprites of one button: those touching or overlapping, until nothing more joins)
    for (bool joined = true; joined;) {
        joined = false;
        for (size_t i = 0; i < b.size() && !joined; i++)
            for (size_t j = i + 1; j < b.size(); j++)
                if (b[i].x0 <= b[j].x1 + 1 && b[j].x0 <= b[i].x1 + 1 && b[i].y0 <= b[j].y1 + 1 &&
                    b[j].y0 <= b[i].y1 + 1) {
                    b[i] = {std::min(b[i].x0, b[j].x0), std::min(b[i].y0, b[j].y0), std::max(b[i].x1, b[j].x1),
                            std::max(b[i].y1, b[j].y1)};
                    b.erase(b.begin() + std::ptrdiff_t(j));
                    joined = true;
                    break;
                }
    }
    int n = 0;
    for (const Button& x : b)
        if (x.x1 - x.x0 >= 40 && x.x1 - x.x0 <= 160 && x.y1 - x.y0 >= 12) {
            if (n == 2) return 0;  // (more than two: not the shop's)
            out[n++] = x;
        }
    if (n == 2 && out[0].x0 > out[1].x0) std::swap(out[0], out[1]);
    return n;
}

// The shopkeeper's words wait for a page turn: the box's page arrow (palette 13, 16 x 16) in its bottom right corner
// (x 220..250, y 160..188). Its tile differs from shop to shop (Castle Town 552, Whittleton 553), so it is known by its
// palette and place; with 3D on both screens it is in one engine's sprites every other frame, so both are looked at
// and it is held a few frames (PageWait).
inline bool page_arrow(const std::vector<ntr::ObjRect>& objs, Button* where = nullptr) {
    for (const ntr::ObjRect& o : objs)
        if (o.palette == 13 && o.w() == 16 && o.h() == 16 && o.x0 >= 220 && o.x1 <= 250 + 16 && o.y0 >= 160 &&
            o.y0 <= 188) {
            if (where) *where = {o.x0, o.y0, o.x1, o.y1};
            return true;
        }
    return false;
}
// The buttons, held a few frames: with 3D on both screens their sprites are in one engine's list every other frame.
class ButtonHold {
public:
    static constexpr int kHold = 3;
    int frame(int n, const Button* now) {
        if (n > 0) {
            n_ = n, left_ = kHold;
            for (int i = 0; i < n; i++) b_[i] = now[i];
        } else if (left_ > 0 && --left_ == 0) {
            n_ = 0;
        }
        return n_;
    }
    const Button& operator[](int i) const { return b_[i]; }
    void reset() { n_ = 0, left_ = 0; }

private:
    Button b_[2];
    int n_ = 0, left_ = 0;
};

class PageWait {
public:
    static constexpr int kHold = 3;
    bool frame(bool seen) {
        left_ = seen ? kHold : std::max(0, left_ - 1);
        return left_ > 0;
    }
    void reset() { left_ = 0; }

private:
    int left_ = 0;
};

}  // namespace st::shop
