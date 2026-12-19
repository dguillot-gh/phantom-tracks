// Layout::Auto: which screens to show, and how, from what the game shows; and when to change.
// Ported from Vizpok/phantom-hourglass-recomp (b72356d).
//
//   both screens in 3D, no HUD (intro, title, a shop) -> both stacked, one tall picture;
//   (the software renderer does not know the HUD: taken as without it)
//   both screens in 3D in the field, from two places (cameras.hpp: a boss, and Link) -> both alike, one over the other;
//   the same from one place, with the HUD (a boss too tall for one screen) -> both stacked, one tall picture;
//   the other screen shows nothing (a dialogue over a black top screen) -> only the 3D screen;
//   no HUD for a moment and the 3D on top (intro, title, menus, the map to draw on) -> both stacked, one tall picture;
//   else (the game: the 3D below and the map above) -> the touch screen big, the other small.
// (The 3D below without a HUD, e.g. a talk in the field, stays big/small: no layout change for every talk.)
//
// A change waits for the picture to have held a fifth of a second: the intro's logos and fades are others for up to nine
// frames. When it changes over and over all the same (the layout three times in five seconds, or what is shown six) it
// waits longer, and keeps what it has two seconds: the screens are not to grow and shrink with every flash.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "layout.hpp"

namespace ntr {

// Layout::Auto's state: fed what the game shows once a frame (Seen), it keeps the AutoView in use (now()) and says when
// it changes. All timings are in frames.
class AutoSettle {
public:
    // What the game shows this frame.
    struct Seen {
        bool dual_3d = false;       // both screens in 3D
        bool other_blank = false;   // the one without the 3D shows nothing
        bool engine_a_top = false;  // the 3D is on top
        bool no_hud_known = false;  // (the software renderer)
        int hud_absent = 0;         // frames without the HUD
        bool two_views = false;     // (with both in 3D) each screen from its own place, in the field
    };
    static constexpr int kNoHud = 12;                            // frames without it are without it
    static constexpr int kSettle = 12, kHold = 24;               // frames a picture holds before it counts; and is kept
    static constexpr int kCalmSettle = 45, kCalmHold = 120;      // the same while it changes over and over
    static constexpr int kOften = 3, kFlashes = 6, kWithin = 300;  // so many changes, and of the picture, in so many frames

    // The layout that `s` alone asks for, before any waiting.
    static AutoView candidate(const Seen& s) {
        AutoView c;
        c.main = 1;
        if (s.dual_3d) c.mode = s.two_views ? AutoView::Split : AutoView::Stacked;
        else if (s.other_blank) c.mode = AutoView::Single, c.main = s.engine_a_top ? 0 : 1;
        else if (s.hud_absent >= kNoHud && s.engine_a_top) c.mode = AutoView::Stacked;
        else c.mode = AutoView::BigSmall;
        return c;
    }

    // A frame. True: the layout is `now()` from this one on (it was another).
    bool frame(const Seen& s) {
        frame_++;
        const AutoView c = candidate(s);
        if (c.mode == cand_.mode && c.main == cand_.main) held_ = std::min(held_ + 1, 1000);
        else cand_ = c, held_ = 0, push(flashes_);
        if (hold_ > 0) hold_--;
        if (loaded_ > 0) loaded_--;
        const bool often = frame_ - changes_.back() < kWithin || frame_ - flashes_.back() < kWithin;
        const int settle = loaded_ > 0 ? kLoadedSettle : often ? kCalmSettle : kSettle;
        if (held_ < settle || (hold_ > 0 && loaded_ == 0) || (cand_.mode == now_.mode && cand_.main == now_.main))
            return false;
        now_ = cand_;
        push(changes_);
        hold_ = often || frame_ - changes_.back() < kWithin ? kCalmHold : kHold;
        return true;
    }

    // A save state was loaded: the picture jumped already, and the layout with it.
    void loaded() { loaded_ = kLoaded, hold_ = 0, changes_.fill(-kWithin), flashes_.fill(-kWithin); }
    const AutoView& now() const { return now_; }

private:
    static constexpr int kLoaded = 30, kLoadedSettle = 3;
    AutoView now_{}, cand_{};
    int64_t frame_ = 0;
    int held_ = 0, hold_ = 0, loaded_ = 0;
    // The last ones' frames, the latest first: the layout's changes, and the picture's.
    std::array<int64_t, size_t(kOften)> changes_ = {-kWithin, -kWithin, -kWithin};
    std::array<int64_t, size_t(kFlashes)> flashes_ = {-kWithin, -kWithin, -kWithin, -kWithin, -kWithin, -kWithin};
    template <size_t N>
    void push(std::array<int64_t, N>& at) {
        std::copy_backward(at.begin(), at.end() - 1, at.end());
        at[0] = frame_;
    }
};

}  // namespace ntr
