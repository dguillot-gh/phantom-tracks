// The pictures in step with the panel (panel_clock.hpp): each refresh gets one, whenever the game's frames begin.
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
            const long long refresh = std::llround(double(at - panel.at) / 1e9 * hz + 0.5);
            if (k == 0 && p.refreshes % 2 == 0) CHECK(refresh % 2 == 0);
            if (last >= 0 && refresh - last != p.refreshes / p.pictures) off++;
            last = refresh;
        }
        next += int64_t(p.frame * 1e9) - int64_t(std::clamp(p.phase * 0.05, -0.0002, 0.0002) * 1e9);
    }
    CHECK(off <= 1);
}

int main() {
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
