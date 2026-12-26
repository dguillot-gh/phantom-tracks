// VSync's rules (vsync.hpp): when the swap waits for the monitor, and how many pictures fit between two game frames.
#include <algorithm>
#include <cstdio>

#include "vsync.hpp"

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

// Ten seconds of the game's pacing: a picture a frame, and those between that fit. Pictures a second, and how far the
// monitor ever fell behind the game (in refreshes).
struct Run {
    double rate, behind;
};
static Run run(double refresh, double wanted) {
    constexpr double kFrame = 1.0 / 59.8261;
    ntr::SwapBudget b;
    b.set_refresh(refresh);
    const double sub = 1.0 / std::min(wanted, b.hz());
    double next_sub = 0, monitor = 0, behind = 0;
    int pictures = 0;
    const auto show = [&](double t) {
        b.shown(t), pictures++;
        monitor = std::max(monitor, t) + 1.0 / refresh;
        behind = std::max(behind, (monitor - t) * refresh - 1.0);
    };
    for (int f = 0; f < 598; f++) {
        const double start = f * kFrame, next = start + kFrame;
        show(start);
        if (next_sub < start) next_sub = start + sub;
        for (; next_sub + sub / 4 < next; next_sub += sub)
            if (b.fits(next_sub, next)) show(next_sub);
    }
    return {pictures / (598 * kFrame), behind};
}

int main() {
    using ntr::vsync_waits;
    CHECK(!vsync_waits(false, false, 60) && !vsync_waits(false, false, 0));  // off is off
    CHECK(vsync_waits(true, false, 60) && vsync_waits(true, false, 59.94) && vsync_waits(true, false, 144));
    CHECK(vsync_waits(true, false, 0));  // (a monitor that does not say)
    CHECK(!vsync_waits(true, true, 60));  // fast-forward, unpaced
    CHECK(!vsync_waits(true, false, 50) && !vsync_waits(true, false, 48) && !vsync_waits(true, false, 59.8));

    for (double refresh : {59.94, 60.0, 75.0, 120.0, 143.9, 144.0, 165.0, 240.0, 360.0})
        for (double wanted : {120.0, 144.0, 165.0, 240.0}) {
            const Run r = run(refresh, wanted);
            CHECK(r.rate <= refresh + 0.1);  // never more pictures than the monitor shows
            CHECK(r.behind < 1.5);           // and the game's own frame never waits for a queue of them
            CHECK(r.rate > 59.7);
        }
    CHECK(run(60, 240).rate < 60.1);                                // 60 Hz: the game's frames alone
    CHECK(run(120, 120).rate > 119 && run(240, 240).rate > 238);  // the full rate where the monitor has it
    CHECK(run(144, 144).rate > 135 && run(165, 165).rate > 155);

    {  // A covered window: every picture waits two refreshes. Given up at once, and back with the player.
        ntr::SwapWatch w;
        constexpr double P = 1 / 60.0;
        double t = 0;
        int waited = 0;
        const auto step = [&](bool want, bool focus, double took) {
            const bool on = w.waits(want, focus, took, P, t += P);
            return waited += on, on;
        };
        for (int i = 0; i < 600; i++) CHECK(step(true, true, 0.016));  // (an ordinary wait: up to a refresh)
        for (int i = 0; i < 600; i++) CHECK(step(true, true, i % 3 ? 0.016 : 0.030));  // (a late one now and then)
        waited = 0;
        for (int i = 0; i < 3600; i++) step(true, false, 0.0312);
        CHECK(waited < 8 && waited > 0);
        CHECK(step(true, true, 0.0005));  // the player is back
        waited = 0;
        for (int i = 0; i < 3600; i++) step(true, true, 0.0312);  // in the window, but it never gets better
        CHECK(waited > 6 && waited <= 6 * 7);
        CHECK(!step(false, true, 0.0312) && step(true, true, 0.0312));  // turned off and on again: from the start
    }

    if (failures) return std::fprintf(stderr, "%d failed\n", failures), 1;
    std::puts("vsync: ok");
    return 0;
}
