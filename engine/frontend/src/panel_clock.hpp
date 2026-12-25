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

struct PanelPlan {
    static constexpr int kLead = 4;  // refreshes from the start of a frame's emulation to its first picture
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
// frame (s).
inline PanelPlan plan_panel(const PanelRefresh& panel, int64_t start, double hz, double ds_frame) {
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
    r.first = at + PanelPlan::kLead;
    return r;
}

}  // namespace ntr
