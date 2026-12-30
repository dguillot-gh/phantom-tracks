// Whose a click is with the port's own panels up (overlay_tap.hpp): the in-game menu's when it is open over them.
#include <cstdio>

#include "overlay_tap.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

int main() {
    using ntr::panel_takes_tap;
    CHECK(!panel_takes_tap(false, false, false));  // the game's
    CHECK(panel_takes_tap(true, false, false));    // the Adventure menu's
    CHECK(panel_takes_tap(false, true, false));    // its Save question's
    CHECK(!panel_takes_tap(true, false, true));    // the in-game menu's, opened over the Adventure menu
    CHECK(!panel_takes_tap(false, true, true));    // ...or over the Save question
    CHECK(!panel_takes_tap(false, false, true));
    if (failures) return 1;
    std::printf("overlay_tap: ok\n");
    return 0;
}
