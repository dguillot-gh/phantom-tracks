// The stylus and its frame. The DS's touch screen has a frame round it: the stylus stops there and goes on touching.
// A mouse has none -- past the picture's edge the touch ended and Link stopped -- so it is given one: the mouse kept
// on the touch screen (the system stops it at the edge, as the frame would), and a touch that began on the screen
// stays on it, at the nearest edge, until it is let go.
// Stylus clamps a press onto the touch screen; mouse_frame() says where the system should keep the mouse.
// (Ported from Vizpok/phantom-hourglass-recomp pc-improvements.)
#pragma once

#include <algorithm>
#include <cmath>

#include "layout.hpp"

namespace ntr {

// Where the mouse may go during play (an open menu frees it): anywhere; anywhere, but not off the touch screen while
// it draws on it; only on the touch screen.
enum class MouseFrame { Free, Drag, Always };

// What is done of `wanted` with this pointer. One that the system cannot stop at an edge (`absolute`: a pen, a finger
// that a compositor sends as a mouse) is not kept on the touch screen while up: SDL moves its presses beside the screen
// onto its edge, and they would touch there.
inline MouseFrame mouse_mode(MouseFrame wanted, bool absolute) {
    return wanted == MouseFrame::Always && absolute ? MouseFrame::Drag : wanted;
}

// The touch screen where it can be touched; null: not shown, or the small one of Layout::Auto (a click there swaps
// the screens back).
inline const Rect* touch_screen(const Views& v) {
    return v.bottom_shown && v.bottom.w > 0 && v.bottom.h > 0 ? &v.bottom : nullptr;
}

// A mouse press as a touch: one that began on the touch screen stays on it (clamped to its edge) until let go.
class Stylus {
public:
    // The press under way is no touch, until it is let go: it did something else (swapped the screens, closed the
    // menu).
    void ignore_press() { ignored_ = true; }
    // Pressed (`down`) at window pixel (x, y): whether it touches `screen`, and where (x, y moved onto it).
    bool update(bool down, const Rect* screen, float& x, float& y) {
        if (!down) ignored_ = false;
        if (!down || ignored_ || !screen) return dragging_ = false;
        if (!dragging_ && !screen->contains(x, y)) return false;
        dragging_ = true;
        x = std::clamp(x, screen->x, std::max(screen->x, screen->x + screen->w - 0.5f));
        y = std::clamp(y, screen->y, std::max(screen->y, screen->y + screen->h - 0.5f));
        return true;
    }
    bool dragging() const { return dragging_; }

private:
    bool dragging_ = false;  // the press began on the screen
    bool ignored_ = false;
};

// A rectangle in window points (whole numbers, as the system's mouse confinement takes it).
struct PointRect {
    int x = 0, y = 0, w = 0, h = 0;
    bool operator==(const PointRect& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

// The window points (`density` pixels each) on `screen`, all of them: where the mouse may go when it is kept there.
// Empty (w 0) when there is none.
inline PointRect mouse_area(const Rect& screen, float density) {
    if (!(density > 0)) return {};
    const int x0 = int(std::ceil(screen.x / density)), y0 = int(std::ceil(screen.y / density));
    const int x1 = int(std::ceil((screen.x + screen.w) / density)), y1 = int(std::ceil((screen.y + screen.h) / density));
    if (x1 <= x0 || y1 <= y0) return {};
    return {x0, y0, x1 - x0, y1 - y0};
}

// Where the mouse must stay now (empty: anywhere). `playing`: the game runs, no menu over it. `dragging`: the mouse
// draws on the touch screen.
inline PointRect mouse_frame(MouseFrame mode, const Views& v, float density, bool playing, bool dragging) {
    const Rect* screen = touch_screen(v);
    if (!screen || !playing || mode == MouseFrame::Free || (mode == MouseFrame::Drag && !dragging)) return {};
    return mouse_area(*screen, density);
}

}  // namespace ntr
