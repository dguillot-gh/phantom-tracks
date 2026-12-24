// A with the stick pushed (act_commit.hpp): when the tap comes, and when the stick has Link back.
#include <cstdio>

#include "act_commit.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using ntr::ActCommit;

// Walking to the right, A at frame 100.
static ActCommit pressed() {
    ActCommit a;
    a.walked(99), a.begin(100, 1, 0);
    return a;
}

int main() {
    // He stands before the tap when he was walking, and not when he was not.
    {
        ActCommit a = pressed();
        CHECK(a.on() && !a.tap_due(100) && !a.tap_due(107) && a.tap_due(108));
        ActCommit still;
        still.begin(3, 1, 0);
        CHECK(still.tap_due(3));
        still.walked(10), still.begin(17, 1, 0);
        CHECK(still.tap_due(17));
        a.tapped(108);
        CHECK(a.on() && !a.tap_due(109));
    }
    // The stick waits while it is held, and for no longer than kWait.
    {
        ActCommit a = pressed();
        a.tapped(108);
        for (uint64_t f = 109; f <= 108 + ActCommit::kWait; f++) a.seen(f), a.step(f, 1, 0, false);
        CHECK(a.on());
        a.seen(199), a.step(199, 1, 0, false);
        CHECK(!a.on());
    }
    // Let go: after the tap it is over; before it the tap still comes.
    {
        ActCommit a = pressed();
        a.step(103, 0, 0, false);
        CHECK(a.on() && a.tap_due(108));
        a.tapped(108), a.step(109, 0, 0, false);
        CHECK(!a.on());
    }
    // Turned a little he goes on, turned back he does not; nor with another button, nor once Link is not the player's.
    {
        ActCommit a = pressed();
        a.step(101, 0, 1, false);
        CHECK(a.on());
        a.step(102, -1, 0.2f, false);
        CHECK(!a.on());
        a = pressed(), a.step(101, 1, 0, true);
        CHECK(!a.on());
        a = pressed(), a.step(110, 1, 0, false);
        CHECK(a.on());
        a.step(111, 1, 0, false);
        CHECK(!a.on());
    }
    if (failures) std::fprintf(stderr, "test_act_commit: %d failures\n", failures);
    else std::printf("test_act_commit: all passed\n");
    return failures ? 1 : 0;
}
