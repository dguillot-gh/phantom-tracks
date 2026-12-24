// The A tap in front of Link (st_pad.cpp): where it lands, as a pure function so the tests can hold it
// (test_pad_front.cpp). Phantom Hourglass computes the same point the same way (ph_pad_hooks.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace st {

// 30 touch-screen pixels the way Link faces on the screen, from his screen angle (his heading and the
// camera's yaw added; 0 down the screen, 0x4000 right): exactly that way, sin and cos. The angle is
// wrapped here: the sum is two 16-bit angles, and the D-pad patch's octant compared it unwrapped, so its
// buckets were wrong whenever the sum ran past a full turn - and even in range the octant snapped any
// facing to the nearest cardinal or diagonal, up to 22.5 degrees off, about 12 pixels sideways at this
// distance: enough for the tap to miss the pot in front of him.
inline void front_tap_offset(uint32_t screen_angle, int& dx, int& dy) {
    const double r = double(screen_angle & 0xFFFFu) * (6.283185307179586 / 65536.0);
    dx = int(std::lround(std::sin(r) * 30.0));
    dy = int(std::lround(std::cos(r) * 30.0));
}

// Where a throw of what Link carries taps: the farther the tap from him, the farther it goes, up to the game's own limit
// (LinkFarore, ST-PC-Recomp, throw_tap, measured on a rock: 1.22 units for 48 pixels sideways, 1.50 from 64 on). So 80
// pixels from him (lx, ly) that way (ux, uy: a unit long, y down), stepped back while that is off the touch screen or in
// one of its corners, where the game's buttons are.
inline void throw_tap_point(int lx, int ly, float ux, float uy, int& tx, int& ty) {
    const auto clear = [](int x, int y) {
        if (x < 8 || x > 247 || y < 8 || y > 183) return false;
        return !((x < 44 || x > 211) && (y < 40 || y > 163));
    };
    for (int d = 80;; d -= 8) {
        tx = lx + int(std::lround(ux * float(d))), ty = ly + int(std::lround(uy * float(d)));
        if (clear(tx, ty)) return;
        if (d <= 24) return void((tx = std::clamp(tx, 0, 255), ty = std::clamp(ty, 0, 191)));
    }
}

}  // namespace st
