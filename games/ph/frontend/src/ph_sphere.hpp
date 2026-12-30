#pragma once

#include "ph_release.hpp"

// The Phantom Sphere in the last fights (Bellum in the temple, Bellumbeck on the Ghost Ship): with the "Auto hourglass"
// setting on, one button taps its icon and the hourglass is drawn by itself; so it is when the player taps the icon.
// Only the stylus: the game judges the drawing, stops time and plays its sounds itself.
//
// The game's side (overlay 29, loaded for these two fights only; USA addresses, see addresses_for for Europe): one object,
// 0x0217A40C, whose class is told by its first word:
//   +0x40 how long time still stands, in game ticks of 1/30 s (from 180 with Bellumbeck, 210 with Bellum); 0: it runs
//   +0x54 the drawing is open (its corners shown). The icon's tap turns it on and off, as the pen goes up; the fight goes
//         on meanwhile. It stays open while time stands
//   +0x55 the fight has given Link the sphere
//   +0x56 kept shut: Bellumbeck's sword clash (RUB!), which also closes an open drawing
// and gItemManager + 0xBA (u16): the spheres charged.
// The drawing (0x0216DD10) is read every second frame while the pen is down, and taken as soon as it looks like an
// hourglass (0.6 or more), without waiting for the pen: the last 20 points inside x 13..242, y 30..161, over more than
// 16 pixels each way. It only keeps the last 40 points, so a slow stroke (over 80 frames) loses its start and is never
// taken, and one of too few points is not either: measured in the game, 6 to 16 pixels a frame are taken, 5 and 20 not.
// While Link is knocked down no drawing is taken, however good: so it is drawn again.
#include <cmath>
#include <cstdint>
#include <vector>

#include "touch_seq.hpp"

namespace ph::sphere {

constexpr int kBellum = 49, kBellumbeck = 51;  // the courses (ph_warp.hpp)

struct Addresses {
    uint32_t ui = 0, ui_class = 0;
};
constexpr Addresses addresses_for(Release release) {
    if (release == Release::Usa) return {0x0217A40Cu, 0x021797C8u};
    if (release == Release::Europe) return {0x0217A4ACu, 0x02179868u};
    if (release == Release::Korea) return {0x0217B9ACu, 0x0217AD68u};
    return {};
}
constexpr uint32_t kItemManager = 0x027E0FB4u;  // (DTCM, the same in every release)

struct View {
    bool here = false;     // in one of the two fights, its overlay loaded
    bool open = false;     // the drawing is up
    bool given = false, shut = false;
    int charges = 0;
    int stopped = 0;       // ticks time still stands
    bool ready() const { return here && given && !shut && charges > 0 && stopped <= 0; }
};

template <class Peek>
View read(const Peek& peek, int course, const Addresses& r) {
    View v;
    if (!r.ui || (course != kBellum && course != kBellumbeck) || peek(r.ui) != r.ui_class) return v;
    v.here = true;
    v.stopped = int(peek(r.ui + 0x40));
    const uint32_t flags = peek(r.ui + 0x54);
    v.open = (flags & 0xFF) != 0, v.given = (flags >> 8 & 0xFF) != 0, v.shut = (flags >> 16 & 0xFF) != 0;
    const uint32_t items = peek(kItemManager);
    if (items >= 0x02000000u && items < 0x02400000u - 0x100u && !(items & 3)) v.charges = int(peek(items + 0xB8) >> 16);
    return v;
}

constexpr int kIconX = 128, kIconY = 176;  // the icon, at the bottom in the middle (DS pixels)
constexpr int kStep = 11;                  // pixels a frame

// The hourglass, a point a frame: across the top, down to the left, across the bottom and back up.
inline std::vector<ntr::TouchPoint> stroke() {
    constexpr int kAt[5][2] = {{83, 46}, {173, 46}, {83, 146}, {173, 146}, {83, 46}};
    std::vector<ntr::TouchPoint> path(2, ntr::TouchPoint{true, kAt[0][0], kAt[0][1]});
    for (int i = 1; i < 5; i++) {
        const int x0 = kAt[i - 1][0], y0 = kAt[i - 1][1], dx = kAt[i][0] - x0, dy = kAt[i][1] - y0;
        const int n = int(std::ceil(std::hypot(double(dx), double(dy)) / kStep));
        for (int k = 1; k <= n; k++)
            path.push_back({true, x0 + int(std::lround(double(dx) * k / n)), y0 + int(std::lround(double(dy) * k / n))});
    }
    path.insert(path.end(), 2, path.back());
    return path;
}

// LT as the drawing's button: true on the one frame it counts. Pulled, it counts at once; with Lock-on on (`tap`) LT held is
// Lock-on's, so only a short pull counts, as it is let go. Not while an item is held ready at any time of it (LT is its
// quick action), and only once LT was seen let go: a controller just connected gives a trigger nobody touched as half
// pulled until it first moves.
class LtPress {
public:
    static constexpr int kTap = 20;  // frames: a longer hold is no tap (as the swap to Gongoron, companion_control.hpp)
    static constexpr float kDown = 0.6f, kUp = 0.3f;
    bool step(float lt, bool mine, bool tap) {
        if (lt < kUp) {
            const bool tapped = frames_ > 0 && frames_ <= kTap && tap && tap_ && mine && clean_;
            rested_ = true, frames_ = 0;
            return tapped;
        }
        if (frames_ == 0) {
            if (!rested_ || lt < kDown) return false;
            frames_ = 1, clean_ = mine, tap_ = tap;
            return mine && !tap;
        }
        if (frames_ <= kTap) frames_++;
        clean_ = clean_ && mine;
        return false;
    }

private:
    bool rested_ = false, clean_ = false, tap_ = false;
    int frames_ = 0;  // down this long
};

class AutoDraw {
public:
    static constexpr int kTapFrames = 4, kOpenFrames = 30, kLiftFrames = 4, kJudgeFrames = 8, kTries = 3;
    struct In {
        View view;
        bool on = false;     // the setting
        bool press = false;  // the button went down
        bool busy = false;   // something else plays the stylus (a touch sequence): nothing begins
        bool paused = false; // the pause screen or a message is up: the stylus is the player's, the drawing begins again after
    };
    // The stylus while busy(): nothing else may touch the screen, a finger neither.
    ntr::TouchPoint step(const In& in) {
        const View& v = in.view;
        if (!in.on || !v.here || v.shut) return reset(), ntr::TouchPoint{};
        if (in.paused) return go(Step::Idle), ntr::TouchPoint{};
        if (!v.open) gave_up_ = false;
        if (v.stopped > 0) {  // (taken: the drawing stays open until time runs again)
            go(Step::Idle), gave_up_ = v.open;
            return {};
        }
        switch (step_) {
            case Step::Idle:
                if (in.busy) return {};
                if (v.open && (!gave_up_ || in.press)) return tries_ = 0, go(Step::Lift), lift();
                if (v.open || !in.press || !v.ready()) return {};
                go(Step::Tap);
                [[fallthrough]];
            case Step::Tap:
                if (at_++ < kTapFrames) return {true, kIconX, kIconY};
                go(Step::Open);
                [[fallthrough]];
            case Step::Open:  // (Link struck or a scene begun as it was tapped: the game may not open it)
                if (v.open) return tries_ = 0, go(Step::Lift), lift();
                if (++at_ > kOpenFrames) go(Step::Idle);
                return {};
            default: break;
        }
        if (!v.open) {  // (closed by the fight: a blow, the clash)
            go(Step::Idle);
            return {};
        }
        if (step_ == Step::Lift) return lift();
        if (step_ == Step::Draw) {
            if (at_ < int(path_.size())) return path_[size_t(at_++)];
            go(Step::Judge);
        }
        if (++at_ > kJudgeFrames) {
            if (++tries_ < kTries) go(Step::Lift);
            else go(Step::Idle), gave_up_ = true;  // (left open, for the player's own hand; the button tries again)
        }
        return {};
    }
    bool busy() const { return step_ != Step::Idle; }
    bool drawing() const { return step_ == Step::Draw; }
    // Whether the hourglass is the player's to draw, so the controller's pointer may come up for it: with the setting off,
    // or once the tries are used up.
    bool by_hand(bool on) const { return !on || (!busy() && gave_up_); }
    void reset() { go(Step::Idle), gave_up_ = false, tries_ = 0; }

private:
    enum class Step { Idle, Tap, Open, Lift, Draw, Judge };
    void go(Step s) { step_ = s, at_ = 0; }
    // The pen up first, whatever touched the icon: the drawing never begins on it.
    ntr::TouchPoint lift() {
        if (++at_ >= kLiftFrames) go(Step::Draw);
        return {};
    }
    Step step_ = Step::Idle;
    int at_ = 0, tries_ = 0;
    bool gave_up_ = false;
    std::vector<ntr::TouchPoint> path_ = stroke();
};

}  // namespace ph::sphere
