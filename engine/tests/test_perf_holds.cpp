// HoldCounter / format_holds (frontend/src/perf_log.hpp): Android refresh-hold counting from presentation timestamps.
#include <cstdint>
#include <cstdio>
#include <string>

#include "perf_log.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

int main() {
    using ntr::perf::HoldCounter;
    using ntr::perf::PresentHolds;
    using ntr::perf::format_holds;

    constexpr int64_t k60 = 16'666'667;   // 60 Hz refresh period (ns)
    constexpr int64_t k120 = 8'333'333;   // 120 Hz refresh period (ns)

    // 1. Pictures shown for 1, 2, and 3+ refreshes (including realistic sub-ms jitter and 4-refresh hold).
    {
        HoldCounter c;
        int64_t t = 1'000'000'000;
        c.record(t, k60);                     // baseline (picture 0)
        t += k60 + 200'000;                   // +1 refresh (+0.2 ms jitter)
        c.record(t, k60);
        t += k60 - 250'000;                   // +1 refresh (-0.25 ms jitter)
        c.record(t, k60);
        t += 2 * k60 + 100'000;               // +2 refreshes
        c.record(t, k60);
        t += 3 * k60 - 150'000;               // +3 refreshes
        c.record(t, k60);
        t += 4 * k60;                         // +4 refreshes (counts in 3+)
        c.record(t, k60);

        const PresentHolds h = c.counts();
        CHECK(h.one == 2);
        CHECK(h.two == 1);
        CHECK(h.three_plus == 2);
        CHECK(h.total() == 5);
        CHECK(format_holds(h) == "holds 1x:2 2x:1 3+:2");
    }

    // 2. 120 Hz refresh period: 1, 2, and 3 refreshes.
    {
        HoldCounter c;
        int64_t t = 2'000'000'000;
        c.record(t, k120);
        t += k120;
        c.record(t, k120);
        t += 2 * k120;
        c.record(t, k120);
        t += 3 * k120;
        c.record(t, k120);

        const PresentHolds h = c.take();
        CHECK(h.one == 1 && h.two == 1 && h.three_plus == 1);
        // take() clears buckets, but preserves last_ns_ across the second boundary.
        CHECK(c.counts().total() == 0);
        t += k120;
        c.record(t, k120);
        CHECK(c.counts().one == 1);
    }

    // 3. Explicit gap (missing/invalid timestamp or surface reset): span across gap is NOT counted.
    {
        HoldCounter c;
        int64_t t = 3'000'000'000;
        c.record(t, k60);
        t += k60;
        c.record(t, k60);                     // 1x
        c.gap();                              // missing timestamp / surface reset
        t += 5 * k60;                         // would look like 3+ if gap were ignored
        c.record(t, k60);                     // fresh baseline, not counted
        t += 2 * k60;
        c.record(t, k60);                     // 2x

        const PresentHolds h = c.counts();
        CHECK(h.one == 1);
        CHECK(h.two == 1);
        CHECK(h.three_plus == 0);
    }

    // 4. Large pause gap (> 500 ms without explicit gap()) is treated as a gap, not a 3+ hold.
    {
        HoldCounter c;
        int64_t t = 4'000'000'000;
        c.record(t, k60);
        t += 2'000'000'000;                   // 2 second pause
        c.record(t, k60);
        t += k60;
        c.record(t, k60);                     // 1x after pause

        const PresentHolds h = c.counts();
        CHECK(h.one == 1 && h.two == 0 && h.three_plus == 0);
    }

    // 5. No numbers at all when the phone cannot give them (no timestamps, invalid timestamps, or zero refresh).
    {
        HoldCounter c;
        CHECK(c.counts().total() == 0);
        CHECK(format_holds(c.counts()).empty());

        c.record(-1, k60);                    // EGL_TIMESTAMP_INVALID_ANDROID
        c.record(0, k60);
        c.record(5'000'000'000, 0);           // missing refresh interval
        c.record(5'000'000'000, -1);
        CHECK(c.counts().total() == 0);
        CHECK(format_holds(c.counts()).empty());
    }

    // 6. Non-monotonic timestamp does not count as a hold.
    {
        HoldCounter c;
        c.record(6'000'000'000, k60);
        c.record(5'999'000'000, k60);
        CHECK(c.counts().total() == 0);
    }

    // 7. perf::present_time is a no-op when Performance log is disabled.
    {
        ntr::perf::set_enabled(false);
        ntr::perf::present_time(7'000'000'000, k60);
        ntr::perf::present_time(7'000'000'000 + k60, k60);
        ntr::perf::present_gap();
    }

    if (failures == 0) std::printf("perf_holds: all passed\n");
    return failures ? 1 : 0;
}
