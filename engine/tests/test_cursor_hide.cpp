// Hiding the mouse cursor while a gamepad is used (engine/frontend/src/cursor_hide.hpp).
// Ported from Vizpok/phantom-hourglass-recomp (pc-improvements: tests/test_controls.cpp, test_cursor).
#include <cstdio>
#include <cstdlib>

#include "cursor_hide.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {

void test_cursor() {
    using ntr::CursorHide;
    CursorHide c;
    uint64_t t = 10000;
    CHECK(!c.frame(false, 100, 100, t) && !c.frame(false, 100, 100, t += 5000));  // (at rest, with no gamepad: there)
    CHECK(c.frame(true, 100, 100, t += 16) && c.frame(false, 100, 100, t += 60000));
    CHECK(c.frame(false, 103, 102, t += 16) && c.frame(false, 100, 100, t += 16));  // (shaken)
    CHECK(!c.frame(true, 110, 100, t += 16));  // (moved: there, though a stick is pushed)
    CHECK(!c.frame(true, 110, 100, t += 1000));
    CHECK(!c.frame(true, 111, 100, t += 400) && !c.frame(true, 111, 100, t += 1400));  // (moved still)
    CHECK(c.frame(true, 111, 100, t += 200));
}

}  // namespace

int main() {
    test_cursor();
    std::printf("test_cursor_hide: OK\n");
    return 0;
}
