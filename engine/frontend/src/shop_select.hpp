// The controller's selector for a shop's wares: a highlight on one of the things for sale (or the shop's buttons: Buy,
// Quit), the D-pad (or the stick) moves it from one to the next, A taps the highlighted one - the game sees a stylus
// tap on it, as if the player had touched it. B taps the shop's Quit button (put it back, or leave): the one marked
// `quit`, else the button furthest right (Phantom Hourglass's Quit; Spirit Tracks puts Quit left of Buy).
// The same in every game; plain logic, no SDL (engine/tests/test_shop_select.cpp).
//
// Each game finds its wares and says when the player is choosing among them (a shop open, nothing picked up yet,
// no answers on screen); this only moves the highlight and taps. Like the choice selector, its keys are neither the
// pointer's nor the game's while it is up (Out::keys: the game's main loop takes them away).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "choice_select.hpp"

namespace ntr {

// A thing for sale, or one of the shop's buttons (Buy, Quit). `box`: where the game takes a touch on it (DS pixels),
// for the highlight and for moving between them. `tap_x`, `tap_y`: where A touches it (DS pixels). `id`: the same
// thing from frame to frame (the game's actor), so the highlight stays on it while the camera moves. `flat`: on the
// 2D picture (a button: the wide HUD's moves move it), not the 3D one. `quit`: the shop's Quit button (B's), where the
// game knows it; unmarked, B's is the button furthest right.
struct ShopWare {
    ChoiceBox box;
    int tap_x = 0, tap_y = 0;
    uint32_t id = 0;
    bool flat = false;
    bool quit = false;
};

class ShopSelect {
public:
    static constexpr uint32_t kMove = KeyUp | KeyDown | KeyLeft | KeyRight;
    static constexpr uint32_t kKeys = kMove | KeyA;  // the selector's keys: neither the pointer nor the game sees them
    static constexpr int kArmFrames = PressGuard::kArmFrames;  // A and B do nothing this long after the wares come
    static constexpr int kTapFrames = 3;   // A's tap: the stylus down this many frames, then up (the game takes it as
                                           // the stylus lifted off the thing)
    static constexpr int kLostFrames = 6;  // the wares gone this long (a frame without them is not the end)
    static constexpr float kStickOn = 0.55f, kStickOff = 0.3f;  // the stick as the D-pad: pushed past, back under

    struct Out {
        bool active = false;  // the selector is up (its highlight drawn, the pointer put aside)
        bool touch = false;   // the touch screen is touched this frame, at x, y (DS pixels)
        int x = 0, y = 0;
        uint32_t keys = 0;    // the keys the pointer and the game must not see this frame
    };

    // One frame. `wares`: the things for sale now (empty: none, or the player not choosing). The player's DS buttons;
    // the stick (-1..1, y down). `list`: the wares are shown as a list, left to right on the counter from the top down
    // (the Single layout's shop page): up and down go through it, and the buttons, which it does not highlight, are
    // never moved to (the leftmost is A's when there is nothing else: Buy).
    Out step(const std::vector<ShopWare>& wares, uint32_t held, uint32_t pressed, float stick_x = 0,
             float stick_y = 0, bool list = false) {
        Out o;
        if (!wares.empty()) {
            bool shared = false;  // (any of them already up: the same set, moved or one gone)
            for (const ShopWare& w : wares) shared |= find(wares_, w.id) >= 0;
            if (wares_.empty() || !shared) {  // (wares come - or a new set, the buttons after a pick: the leftmost
                                              // one but a marked Quit, A not yet)
                guard_.new_choice();
                swallow_ |= held & kKeys;  // (a key already held is not a press here)
                id_ = leftmost(wares);
            } else if (find(wares, id_) < 0) {  // (the highlighted one gone: the nearest to where it was)
                id_ = nearest(wares, last_x_, last_y_);
            }
            wares_ = wares, lost_ = 0;
        } else if (!wares_.empty() && tap_ == 0 && ++lost_ > kLostFrames) {
            wares_.clear();
        }
        const bool ready = guard_.frame(held | pressed);
        swallow_ &= held;  // (a key the selector took stays away from the game until it is let go)
        if (tap_ > 0) {  // (the tap goes on, wherever the wares went)
            tap_--;
            o.touch = tap_ > 0, o.x = tap_x_, o.y = tap_y_;
            o.active = !wares_.empty() || tap_ > 0;
            o.keys = swallow_ | (held & kKeys) | (pressed & kKeys);
            swallow_ = o.keys & held;
            return o;
        }
        if (wares_.empty()) {
            stick_dir_ = 0;
            swallow_ &= ~kMove;  // (a direction held as the shop closes walks Link at once; A waits to be let go)
            o.keys = swallow_;
            return o;
        }
        o.active = true;
        // The stick as one of the four directions (the one it is pushed most), once per push.
        uint32_t dir = pressed & kMove;
        const float ax = std::fabs(stick_x), ay = std::fabs(stick_y);
        if (stick_dir_ == 0 && std::max(ax, ay) > kStickOn) {
            stick_dir_ = ax >= ay ? (stick_x > 0 ? KeyRight : KeyLeft) : (stick_y > 0 ? KeyDown : KeyUp);
            dir |= stick_dir_;
        } else if (std::max(ax, ay) < kStickOff) {
            stick_dir_ = 0;
        }
        int i = std::max(0, find(wares_, id_));
        if (list) {
            i = in_list(wares_, i, (dir & (KeyDown | KeyRight) ? 1 : 0) - (dir & (KeyUp | KeyLeft) ? 1 : 0));
        } else {
            if (dir & KeyLeft) i = next(wares_, i, -1, 0);
            if (dir & KeyRight) i = next(wares_, i, 1, 0);
            if (dir & KeyUp) i = next(wares_, i, 0, -1);
            if (dir & KeyDown) i = next(wares_, i, 0, 1);
        }
        const ShopWare& w = wares_[size_t(i)];
        id_ = w.id, last_x_ = w.box.cx(), last_y_ = w.box.cy();
        if ((pressed & KeyA) && ready) {
            tap_x_ = std::clamp(w.tap_x, 0, 255), tap_y_ = std::clamp(w.tap_y, 0, 191);
            tap_ = kTapFrames;
            o.touch = true, o.x = tap_x_, o.y = tap_y_;
        }
        o.keys = swallow_ | (held & kKeys) | (pressed & kKeys);
        if (const int q = quit(wares_); q >= 0) {  // (B: the button furthest right; no button, B is not the selector's)
            o.keys |= (held | pressed) & KeyB;
            if ((pressed & KeyB) && ready && tap_ == 0) {
                tap_x_ = std::clamp(wares_[size_t(q)].tap_x, 0, 255), tap_y_ = std::clamp(wares_[size_t(q)].tap_y, 0, 191);
                tap_ = kTapFrames;
                o.touch = true, o.x = tap_x_, o.y = tap_y_;
            }
        }
        swallow_ = o.keys & held;
        return o;
    }

    void reset() { *this = ShopSelect{}; }
    bool active() const { return !wares_.empty() || tap_ > 0; }
    // The highlighted thing's box (only while wares are known).
    bool highlighted(ChoiceBox& out) const {
        const int i = find(wares_, id_);
        if (i < 0) return false;
        out = wares_[size_t(i)].box;
        return true;
    }
    uint32_t highlighted_id() const { return wares_.empty() ? 0 : id_; }
    bool highlighted_flat() const {
        const int i = find(wares_, id_);
        return i >= 0 && wares_[size_t(i)].flat;
    }
    int count() const { return int(wares_.size()); }

    // The next one from `from` in a direction on the screen: (dx, 0) the nearest across that way (the next to the
    // right or left, however high), (0, dy) the nearest up or down that way, a step across counting half as much.
    // Across goes from ware to ware and passes the buttons by: Quit stands right under the middle ware of the back row,
    // and would be taken for it every time (Down goes to Quit). From a button: another button first, else a ware.
    // None that way: `from`.
    static int next(const std::vector<ShopWare>& wares, int from, int dx, int dy) {
        constexpr float kSame = 2.0f;  // (closer than this along the way asked: not that way)
        const ChoiceBox& a = wares[size_t(from)].box;
        int best = from;
        float best_score = 1e30f;
        bool best_alike = false;  // (across: a ware from a ware, a button from a button)
        for (size_t j = 0; j < wares.size(); j++) {
            if (int(j) == from) continue;
            const float ox = wares[j].box.cx() - a.cx(), oy = wares[j].box.cy() - a.cy();
            const float along = dx != 0 ? ox * float(dx) : oy * float(dy);
            const float across = dx != 0 ? std::fabs(oy) : std::fabs(ox);
            if (along < kSame) continue;
            const bool alike = dx == 0 || wares[j].flat == wares[size_t(from)].flat;
            if (!alike && (best_alike || !wares[size_t(from)].flat)) continue;
            // (across: the next one over that way, whatever its height; up / down: the nearest that way)
            const float score = dx != 0 ? along + across * 0.01f : along + across * 0.5f;
            if (score < best_score || (alike && !best_alike)) best_score = score, best = int(j), best_alike = alike;
        }
        return best;
    }

    // The one `by` places from `from` in the list (its ends: no further): the wares by their left edge, as the page
    // has them. `from` a button: the first ware. Only buttons: the leftmost.
    static int in_list(const std::vector<ShopWare>& wares, int from, int by) {
        std::vector<int> order;
        for (size_t j = 0; j < wares.size(); j++)
            if (!wares[j].flat) order.push_back(int(j));
        const bool buttons = order.empty();
        if (buttons)
            for (size_t j = 0; j < wares.size(); j++) order.push_back(int(j));
        if (order.empty()) return from;
        std::stable_sort(order.begin(), order.end(),
                         [&](int a, int b) { return wares[size_t(a)].box.x0 < wares[size_t(b)].box.x0; });
        const auto at = std::find(order.begin(), order.end(), from);
        if (buttons || at == order.end()) return order.front();
        return order[size_t(std::clamp(int(at - order.begin()) + by, 0, int(order.size()) - 1))];
    }

private:
    static int find(const std::vector<ShopWare>& wares, uint32_t id) {
        for (size_t i = 0; i < wares.size(); i++)
            if (wares[i].id == id) return int(i);
        return -1;
    }
    static int quit(const std::vector<ShopWare>& wares) {
        for (size_t i = 0; i < wares.size(); i++)
            if (wares[i].quit) return int(i);
        int best = -1;
        for (size_t i = 0; i < wares.size(); i++)
            if (wares[i].flat && (best < 0 || wares[i].box.cx() > wares[size_t(best)].box.cx())) best = int(i);
        return best;
    }
    static uint32_t leftmost(const std::vector<ShopWare>& wares) {  // (not a marked Quit, if anything else is there)
        size_t best = 0;
        for (size_t i = 1; i < wares.size(); i++)
            if (wares[best].quit != wares[i].quit ? wares[best].quit : wares[i].box.cx() < wares[best].box.cx())
                best = i;
        return wares[best].id;
    }
    static uint32_t nearest(const std::vector<ShopWare>& wares, float x, float y) {
        size_t best = 0;
        float d = 1e30f;
        for (size_t i = 0; i < wares.size(); i++) {
            const float e = std::hypot(wares[i].box.cx() - x, wares[i].box.cy() - y);
            if (e < d) d = e, best = i;
        }
        return wares[best].id;
    }
    std::vector<ShopWare> wares_;
    uint32_t id_ = 0;
    float last_x_ = 128, last_y_ = 96;
    PressGuard guard_;
    int lost_ = 0;
    int tap_ = 0;  // A's tap: frames left down after this one (0 after them: the stylus up)
    int tap_x_ = 0, tap_y_ = 0;
    uint32_t stick_dir_ = 0;  // the stick pushed as a direction (a D-pad key), until it comes back
    uint32_t swallow_ = 0;
};

// The order of the Single layout's list of wares (single_draw.hpp): left to right on the counter, as they stood at rest.
// A ware held up is off its place, and by where it is now it could change places in the list (the ship parts of PH's
// Beedle went to the end). Rows: anything with an id and a box.
class WareOrder {
public:
    // `rest`: the player is choosing, none held up. A ware not seen at rest: all by where they are now.
    template <class Row>
    void sort(std::vector<Row>& rows, bool rest) {
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.box.x0 < b.box.x0; });
        if (rest) {
            ids_.clear();
            for (const Row& r : rows) ids_.push_back(r.id);
            return;
        }
        const auto place = [this](const Row& r) { return std::find(ids_.begin(), ids_.end(), r.id); };
        for (const Row& r : rows)
            if (place(r) == ids_.end()) return;
        std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) { return place(a) < place(b); });
    }
    void reset() { ids_.clear(); }

private:
    std::vector<uint32_t> ids_;
};

// The wares' pictures (the Single layout's shop page, single_draw.hpp): when to keep a picture of the counter, and where
// each ware is in it. The counter is kept at rest - the player choosing, none held up - and the wares' pictures are cut
// from that one: while a ware is held up to look at, or the camera moves, the same places on the screen show it, not them.
class ShopPictures {
public:
    static constexpr int kSettle = 8;          // the wares the same this many frames: the picture has them there too
    static constexpr int kAgain = 10;          // kept again this often at rest: the shop fades in with the wares in place
    static constexpr float kTall = 1.4f;       // a picture is this much higher than the touch box: the wares stand out of it
    static constexpr float kShape = 1.25f;     // ... and up to this much wider than high (the page's tiles)
    struct Ware {
        uint32_t id = 0;  // the game's actor
        int item = -1;
        ChoiceBox box;    // where the game takes a touch on it (DS pixels), widescreen or not: the wide sides are added
                          // by the renderer, and the picture kept is the DS's own middle
    };

    // One game frame. `resting`: the counter is at rest, `wares` as they are on it; `have`: the kept picture is there.
    // True: keep the screen as it is now (once they are still, then every kAgain frames: the fade over, one sold).
    bool frame(bool resting, const std::vector<Ware>& wares, bool have) {
        if (!resting || wares.empty()) {
            still_ = 0;
            return false;
        }
        still_ = same(wares, last_) ? still_ + 1 : 1;
        last_ = wares;
        if (still_ < kSettle || (have && same(wares, kept_) && (still_ - kSettle) % kAgain != 0)) return false;
        kept_ = wares;
        crops_.clear();
        for (size_t i = 0; i < wares.size(); i++) crops_.push_back(crop(wares, i));
        return true;
    }
    // Where ware `id` is in the kept picture; null when it is not there as `item` (sold since).
    const ChoiceBox* find(uint32_t id, int item) const {
        for (size_t i = 0; i < kept_.size(); i++)
            if (kept_[i].id == id && kept_[i].item == item) return &crops_[i];
        return nullptr;
    }
    void reset() { *this = ShopPictures{}; }

private:
    static bool same(const std::vector<Ware>& a, const std::vector<Ware>& b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Ware& x, const Ware& y) {
            return x.id == y.id && x.item == y.item && x.box.x0 == y.box.x0 && x.box.y0 == y.box.y0 &&
                   x.box.x1 == y.box.x1 && x.box.y1 == y.box.y1;
        });
    }
    // The touch box is smaller than the ware: made higher, then widened to the tile's shape, but no further than halfway
    // to the next ware beside it.
    static ChoiceBox crop(const std::vector<Ware>& wares, size_t i) {
        ChoiceBox b = wares[i].box;
        const float tall = b.h() * kTall;
        float half = tall * kShape * 0.5f;
        for (size_t j = 0; j < wares.size(); j++) {
            const ChoiceBox& o = wares[j].box;
            if (j != i && o.y0 < b.y1 && o.y1 > b.y0) half = std::min(half, std::fabs(o.cx() - b.cx()) * 0.5f);
        }
        const float cx = b.cx(), cy = b.cy();
        b.y0 = std::max(0.0f, cy - tall * 0.5f), b.y1 = std::min(192.0f, cy + tall * 0.5f);
        b.x0 = std::max(0.0f, std::min(b.x0, cx - half)), b.x1 = std::min(256.0f, std::max(b.x1, cx + half));
        return b;
    }
    std::vector<Ware> last_, kept_;
    std::vector<ChoiceBox> crops_;
    int still_ = 0;
};

}  // namespace ntr
