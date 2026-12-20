#include "stylus.hpp"

#include <cstdio>

namespace {

int fails = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    fails++;
}

}  // namespace

int main() {
    ntr::Rect screen{100.0f, 50.0f, 256.0f, 192.0f};
    ntr::Stylus s;
    float x = 50.0f, y = 50.0f;
    check(!s.update(true, &screen, x, y), "press outside screen does not start drag");
    check(!s.dragging(), "not dragging");

    x = 150.0f, y = 100.0f;
    check(s.update(true, &screen, x, y), "press inside starts drag");
    check(s.dragging(), "dragging");

    x = 500.0f, y = 10.0f;
    check(s.update(true, &screen, x, y), "drag off-edge stays touching");
    check(x <= screen.x + screen.w - 0.5f && y >= screen.y, "coordinates clamped to screen");

    check(!s.update(false, &screen, x, y), "release stops drag");
    check(!s.dragging(), "not dragging after release");

    s.ignore_press();
    x = 150.0f, y = 100.0f;
    check(!s.update(true, &screen, x, y), "ignore_press blocks until release");
    s.update(false, &screen, x, y);
    check(s.update(true, &screen, x, y), "new press after release works");

    ntr::Views v{};
    v.bottom_shown = true;
    v.bottom = screen;
    check(ntr::mouse_frame(ntr::MouseFrame::Free, v, 1.0f, true, true).w == 0, "Free returns empty rect");
    check(ntr::mouse_frame(ntr::MouseFrame::Drag, v, 1.0f, true, false).w == 0, "Drag when not dragging returns empty");
    check(ntr::mouse_frame(ntr::MouseFrame::Drag, v, 1.0f, true, true).w == 256, "Drag when dragging confines");
    check(ntr::mouse_frame(ntr::MouseFrame::Always, v, 1.0f, false, false).w == 0, "menu open frees mouse");
    check(ntr::mouse_frame(ntr::MouseFrame::Always, v, 1.0f, true, false).w == 256, "Always confines during play");
    return fails ? 1 : 0;
}
