// The pictures in step with the panel (panel_clock.hpp): each refresh gets one, whenever the game's frames begin.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "panel_clock.hpp"

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

constexpr double kFrame = 560190.0 / 33513982.0;

// Ten seconds of the game's pacing on a panel of `hz`: every refresh once settled has its picture, at an even step.
static void run(double hz, double wanted, int per_frame, int64_t offset) {
    const ntr::PanelRefresh panel{1000000000, 1.0 / hz};
    int64_t next = panel.at + offset;
    long long last = -1;
    int off = 0;
    for (int f = 0; f < 600; f++) {
        const ntr::PanelPlan p = ntr::plan_panel(panel, next, wanted, kFrame);
        CHECK(p.locked && p.pictures == per_frame);
        if (!p.locked) return;
        next += p.shift;
        for (int k = 0; k < p.pictures; k++) {
            const int64_t at = p.at(panel, k);
            CHECK(at > next);  // (still to come when the frame begins)
            // A frame's first picture is two of the game's frames after it began, whatever the panel's rate.
            if (k == 0 && f > 200) CHECK(std::fabs(double(at - next) / 1e9 + 0.5 / hz - 2 * p.frame) < 0.001);
            const long long refresh = std::llround(double(at - panel.at) / 1e9 * hz + 0.5);
            if (k == 0 && p.refreshes % 2 == 0) CHECK(refresh % 2 == 0);
            if (last >= 0 && refresh - last != p.refreshes / p.pictures) off++;
            last = refresh;
        }
        next += int64_t(p.frame * 1e9) - int64_t(std::clamp(p.phase * 0.05, -0.0002, 0.0002) * 1e9);
    }
    CHECK(off <= 1);
}

// The wait on a 60 Hz panel: how many seconds until it has grown to `extra`, with one picture in `every` late (0: never).
static int grows(int extra, int every, int seconds) {
    ntr::PanelLead lead;
    int n = 0;
    for (int s = 1; s <= seconds; s++)
        for (int i = 0; i < 60; i++) {
            n++;
            lead.shown(1, every && n % every == 0);
            if (lead.extra() >= extra) return s;
        }
    return -1;
}

int main() {
    CHECK(grows(1, 0, 600) == -1);                         // none late: it stays short
    CHECK(grows(1, 8, 600) > 0 && grows(1, 8, 600) <= 4);  // one in eight: within seconds
    CHECK(grows(1, 25, 600) > 0 && grows(1, 25, 600) <= 6);
    CHECK(grows(2, 60, 60) > 0);                           // one a second is seen too
    CHECK(grows(1, 200, 600) == -1);                       // one now and then is not worth a longer wait
    {
        ntr::PanelLead lead;
        for (int s = 0; s < 100; s++) lead.shown(60, s % 10 ? 0 : 20);  // a hitch every ten seconds
        CHECK(lead.extra() == 0);
        lead.unknown();
        CHECK(lead.settled() && lead.extra() == 2 && !lead.shown(60, 60));
        const ntr::PanelRefresh at60{1000000000, 1.0 / 60}, at120{1000000000, 1.0 / 120};
        CHECK(ntr::plan_panel(at60, 5000000000, 120, kFrame, 2).first - ntr::plan_panel(at60, 5000000000, 120, kFrame).first == 2);
        CHECK(ntr::plan_panel(at120, 5000000000, 120, kFrame, 1).first - ntr::plan_panel(at120, 5000000000, 120, kFrame).first == 1);
    }
    for (const int64_t offset : {0ll, 1000000ll, 4166000ll, 8000000ll, 12500000ll}) {
        run(120.0, 120, 2, offset), run(119.9, 120, 2, offset), run(120.3, 120, 2, offset);
        run(60.0, 120, 1, offset), run(240.0, 120, 2, offset), run(240.0, 240, 4, offset);
    }
    // Not a whole number of refreshes a frame, or not known: by the clock.
    for (const double hz : {90.0, 144.0, 165.0, 50.0}) CHECK(!ntr::plan_panel({1, 1.0 / hz}, 5, 120, kFrame).locked);
    CHECK(!ntr::plan_panel({}, 5, 120, kFrame).locked);
    CHECK(!ntr::plan_panel({1, 1.0 / 120}, 5, 0, kFrame).locked);
    if (failures) return std::fprintf(stderr, "%d failed\n", failures), 1;
    std::puts("panel clock: ok");
}
