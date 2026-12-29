// 3D at the display's rate on Android, in step with the panel: the game's frame lasts a whole number of its refreshes
// (within 1.5% of the DS's), all the frame's pictures are drawn at once, each stamped with the refresh it is for, and
// Android shows them then. What the emulation takes, more in some frames than in others, does not show, and a picture
// is not left out because the game was still at work at its moment.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ntr {

// The panel's refresh, as Java's Choreographer measures it (NtrGameActivity): when an even one came (ns,
// CLOCK_MONOTONIC), and the time from one to the next (s). 0: not known.
struct PanelRefresh {
    int64_t at = 0;
    double every = 0;
};

// On a 60 Hz panel two of the game's frames are two refreshes, which not every phone keeps to: a Galaxy S10+ showed one
// picture in eight late. At 120 Hz they are four, and a Moto G that wants a picture 12 ms ahead left out one in seven. So
// the wait begins there and grows, by a refresh at a time and two at the most, on a phone whose pictures do come late
// (second::window_shown).
class PanelLead {
public:
    static constexpr int kMost = 2;
    int extra() const { return extra_; }
    bool settled() const { return extra_ >= kMost; }
    // The display's times cannot be had: the wait that is long enough for all.
    void unknown() { extra_ = kMost; }
    // `pictures` more were shown, `late` of them after their refresh. True: the wait has grown. A second with a hitch (an
    // area that loads) is not enough for it, late ones second after second are.
    bool shown(int pictures, int late) {
        if (settled()) return false;
        pictures_ += pictures, late_ += late;
        if (pictures_ < 60) return false;
        score_ = std::max(0, score_ + (late_ ? std::min(late_, 3) : -1));
        pictures_ = late_ = 0;
        if (score_ < 8) return false;
        score_ = 0;
        extra_++;
        return true;
    }

private:
    int extra_ = 0, pictures_ = 0, late_ = 0, score_ = 0;
};

struct PanelPlan {
    // From the start of a frame's emulation to its first picture, in the game's frames: one to emulate it in, however
    // long it takes, and one for the GPU and for Android, which wants a picture a refresh or so before it shows it.
    // Counted in refreshes it was twice as long on a 60 Hz panel, and a button press showed that much later. Less than
    // this at 120 Hz (3 refreshes, or 2) made a third of the pictures on an AYN Thor uneven.
    static constexpr int kLead = 2;
    bool locked = false;  // false: the panel's rate does not suit (or is not known): paced by the clock alone
    double frame = 0;     // how long the game's frame lasts (s)
    double phase = 0;     // how late the frame began for its refresh (s): taken back little by little
    int pictures = 1;     // in the frame
    int refreshes = 1;    // in the frame
    int64_t shift = 0;    // ns: the frame begins this much later (one refresh, to begin at an even one)
    double first = 0;     // the first picture's refresh, counted from PanelRefresh::at

    // The moment to stamp picture `k` with (half a refresh early: shown at the refresh after it).
    int64_t at(const PanelRefresh& panel, int k) const {
        return panel.at + int64_t((first + double(k * refreshes) / pictures - 0.5) * panel.every * 1e9);
    }
};

// `start`: when the frame began (ns, the panel's clock); `hz`: the pictures a second asked for; `ds_frame`: the DS's
// frame (s); `extra`: PanelLead's, in refreshes.
inline PanelPlan plan_panel(const PanelRefresh& panel, int64_t start, double hz, double ds_frame, int extra = 0) {
    PanelPlan r;
    r.frame = ds_frame;
    if (panel.every <= 0 || hz <= 0) return r;
    const int n = int(std::lround(ds_frame / panel.every));
    if (n < 1 || std::fabs(n * panel.every / ds_frame - 1) >= 0.015) return r;
    r.locked = true;
    r.frame = n * panel.every;
    r.refreshes = n;
    r.pictures = std::clamp(int(std::lround(hz * ds_frame)), 1, n);
    const double s = double(start - panel.at) / 1e9 / panel.every;
    double at = std::floor(s + 0.5);
    r.phase = (s - at) * panel.every;
    // (A second display of 60 Hz takes a picture for every two refreshes: always beginning at an even one.)
    if (n % 2 == 0 && (int64_t(at) & 1)) at += 1, r.shift = int64_t(panel.every * 1e9);
    r.first = at + PanelPlan::kLead * n + extra;
    return r;
}

}  // namespace ntr
