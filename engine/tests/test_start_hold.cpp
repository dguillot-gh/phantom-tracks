// Unit tests for engine/frontend/src/start_hold.hpp (Start tap vs 1.5 s hold for menu, no SDL needed).
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "start_hold.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

int main() {
    using ntr::StartHold;
    StartHold s;
    uint64_t now = 5000;
    const auto run = [&](bool held, bool mine, uint64_t ms) {
        std::pair<int, int> out{0, 0};
        for (const uint64_t end = now + ms; now < end; now += 4) {
            const StartHold::Out o = s.update(held, mine, now);
            out.first += o.start;
            out.second += o.menu;
        }
        return out;
    };

    CHECK(run(false, true, 200) == std::pair(0, 0));
    // Pressed: the game's when it is let go, long enough for it to hear.
    CHECK(run(true, true, 80) == std::pair(0, 0));
    std::pair<int, int> got = run(false, true, 400);
    CHECK(got.second == 0 && got.first * 4 >= int(StartHold::kTap) - 8 && got.first * 4 <= int(StartHold::kTap) + 8);
    // Held: the menu, once, and not the game's; nor when it is let go.
    got = run(true, true, StartHold::kHold + 1500);
    CHECK(got == std::pair(0, 1));
    CHECK(run(false, true, 400) == std::pair(0, 0));
    // Almost: the game's.
    CHECK(run(true, true, StartHold::kHold - 100) == std::pair(0, 0));
    CHECK(run(false, true, 400).first > 0);
    // The menu opens by something else while it is held: nothing of it afterwards.
    run(true, true, 300);
    CHECK(run(true, false, 3000) == std::pair(0, 0) && run(true, true, 3000) == std::pair(0, 0) &&
          run(false, true, 300) == std::pair(0, 0));
    // Pressed under the menu, let go after: not the game's. And then as ever.
    run(true, false, 100);
    CHECK(run(false, true, 300) == std::pair(0, 0));
    run(true, true, 60);
    CHECK(run(false, true, 300).first > 0);

    std::printf("start_hold: all tests passed\n");
    return 0;
}
