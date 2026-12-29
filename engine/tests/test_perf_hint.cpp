// FrameWork (frontend/src/perf_hint.hpp): ADPF work-duration arithmetic for 60/120+ Hz, VSync on/off, and pauses.
#include <cstdint>
#include <cstdio>

#include "perf_hint.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

int main() {
    using ntr::FrameWork;
    constexpr int64_t kMs = 1'000'000;

    // 1. With a blocked VSync swap: swap time is subtracted from reported work.
    {
        FrameWork fw;
        fw.begin_frame(16 * kMs, /*vsync=*/true, /*swap_ns=*/10 * kMs);
        CHECK(fw.finish() == 6 * kMs);
    }

    // 2. Without VSync (unblocked swap): swap time is NOT subtracted.
    {
        FrameWork fw;
        fw.begin_frame(16 * kMs, /*vsync=*/false, /*swap_ns=*/10 * kMs);
        CHECK(fw.finish() == 16 * kMs);
    }

    // 3. Three pictures in between (e.g. 240 Hz), VSync off: sum of main + 3 between draws (sleeps excluded).
    {
        FrameWork fw;
        fw.begin_frame(5 * kMs, /*vsync=*/false, 1 * kMs);
        fw.add_between(2 * kMs, /*vsync=*/false, 500'000);
        fw.add_between(1'500'000, /*vsync=*/false, 400'000);
        fw.add_between(2'500'000, /*vsync=*/false, 600'000);
        CHECK(fw.finish() == 11 * kMs);
    }

    // 4. Three pictures in between with VSync on: blocked swaps stripped on main and each between picture.
    {
        FrameWork fw;
        fw.begin_frame(10 * kMs, /*vsync=*/true, 6 * kMs);         // 4.0 ms
        fw.add_between(4 * kMs, /*vsync=*/true, 2'500'000);        // 1.5 ms
        fw.add_between(4 * kMs, /*vsync=*/true, 3 * kMs);          // 1.0 ms
        fw.add_between(4 * kMs, /*vsync=*/true, 2 * kMs);          // 2.0 ms
        CHECK(fw.finish() == 8'500'000);
    }

    // 5. After a pause / menu hold / fast-forward: first frame after is not reported; next frame reports normally.
    {
        FrameWork fw;
        fw.skip_next(1);
        fw.begin_frame(50 * kMs, false, 0);
        fw.add_between(3 * kMs, false, 0);
        CHECK(fw.finish() == 0);
        // Second frame after resumes normally (no leaked work from the skipped frame).
        fw.begin_frame(7 * kMs, false, 0);
        CHECK(fw.finish() == 7 * kMs);
    }

    // 6. Mid-frame background pause (skip_next(2)): skips both the paused frame and the first frame after resuming.
    {
        FrameWork fw;
        fw.skip_next(2);
        fw.begin_frame(2000 * kMs, false, 0);
        CHECK(fw.finish() == 0);
        fw.begin_frame(20 * kMs, true, 5 * kMs);
        CHECK(fw.finish() == 0);
        fw.begin_frame(8 * kMs, true, 3 * kMs);
        CHECK(fw.finish() == 5 * kMs);
    }

    // 7. Never negative and never less than 1 ms floor.
    {
        FrameWork fw;
        // Swap longer than elapsed time (clock jitter or heavy VSync block).
        fw.begin_frame(5 * kMs, /*vsync=*/true, /*swap_ns=*/12 * kMs);
        CHECK(fw.finish() == FrameWork::kMinWorkNs);

        // Negative elapsed time.
        fw.begin_frame(-3 * kMs, /*vsync=*/false, 0);
        CHECK(fw.finish() == FrameWork::kMinWorkNs);

        // Very short work (< 1 ms) clamps to 1 ms.
        fw.begin_frame(300'000, /*vsync=*/false, 0);
        CHECK(fw.finish() == FrameWork::kMinWorkNs);

        // A between-picture with swap > draw clamps to 0 and never subtracts from main work.
        fw.begin_frame(6 * kMs, /*vsync=*/true, 2 * kMs);          // 4.0 ms
        fw.add_between(2 * kMs, /*vsync=*/true, 5 * kMs);          // clamped to 0, not -3 ms
        CHECK(fw.finish() == 4 * kMs);

        // Inactive frame returns 0 (no report).
        CHECK(fw.finish() == 0);
    }

    // 8. ms_to_ns helper.
    CHECK(FrameWork::ms_to_ns(0.0) == 0);
    CHECK(FrameWork::ms_to_ns(-2.5) == 0);
    CHECK(FrameWork::ms_to_ns(1.5) == 1'500'000);

    if (failures == 0) std::printf("perf_hint: all passed\n");
    return failures ? 1 : 0;
}
