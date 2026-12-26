// VSync (Graphics, PC only, off by default): the picture's swap waits for the monitor, so no picture is torn. The game
// still paces itself to the DS's 59.83 Hz: these are the rules that keep the monitor's wait from slowing it down.
#pragma once

#include <algorithm>

namespace ntr {

// Whether the swap waits now. Not while the game runs free of the clock (fast-forward, unpaced, a developer speed), and
// not on a monitor slower than the DS (50 Hz, or a laptop's 48): waiting there would slow the game. `refresh`: the
// monitor's rate, 0 when it is not known (then as asked).
inline bool vsync_waits(bool setting, bool runs_free, double refresh) {
#ifdef __ANDROID__
    (void)setting, (void)runs_free, (void)refresh;
    return false;  // (Android shows a picture only between two refreshes whatever we ask)
#else
    constexpr double kSlowest = 59.85;  // (59.94 Hz monitors are fine; the DS is 59.83)
    return setting && !runs_free && (refresh <= 0 || refresh >= kSlowest);
#endif
}

// A window that is covered, minimised or off the screen may be made to wait two refreshes or more for every picture,
// which would drag the game and its sound down with it. Several such waits in a row: no waiting until the player comes
// back to the window, or, in the window all along, for a while.
class SwapWatch {
public:
    static constexpr int kLong = 6;       // waits in a row
    static constexpr double kHold = 10;   // seconds

    // Before each picture: does it wait? `want`: vsync_waits; `last`: how long the last one took to hand over, and
    // `period` the monitor's refresh, in seconds; `focus`: the window has the player's input.
    bool waits(bool want, bool focus, double last, double period, double now) {
        const bool back = focus && !focus_;
        focus_ = focus;
        if (!want) return held_ = waited_ = false, long_ = 0, false;
        if (held_ && (back || (focus && now >= until_))) held_ = waited_ = false, long_ = 0;
        if (held_) return false;
        long_ = waited_ && last > std::max(1.5 * period, 0.012) ? long_ + 1 : 0;
        if (long_ >= kLong) return held_ = true, until_ = now + kHold, false;
        return waited_ = true;
    }

private:
    bool held_ = false, waited_ = false, focus_ = false;
    int long_ = 0;
    double until_ = 0;
};

// The pictures between two game frames (3D frame rate 120 to 240) while the swap waits: a monitor takes only so many,
// and one too many would hold up the game's next frame. Times in seconds, on any one clock.
class SwapBudget {
public:
    void set_refresh(double hz) { period_ = 1.0 / (hz > 0 ? hz : 60.0); }
    double hz() const { return 1.0 / period_; }

    // A picture was handed over at `t`: the monitor is taken until the refresh after it.
    void shown(double t) { free_ = std::min(std::max(free_, t) + period_, t + 3 * period_); }

    // Room for one more at `t`, with the game's next frame due at `next`? It may run a little past it: the rates are
    // not multiples of each other, and the next frame makes it up.
    bool fits(double t, double next) const { return std::max(free_, t) + period_ <= next + 0.75 * period_; }

private:
    double period_ = 1.0 / 60.0;
    double free_ = 0;
};

}  // namespace ntr
