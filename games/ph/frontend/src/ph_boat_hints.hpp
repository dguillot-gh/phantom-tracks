// Where the buttons' names go on the ship (vehicle_hints.hpp): beside the lever's Go and Stop, Menu, Jump and Route, as
// far as each is on the touch screen. DS pixels, measured on pictures of the USA release.
#pragma once

#include "ph_boat.hpp"
#include "vehicle_hints.hpp"

namespace ph::boat {

// `lever`: it is up (`left`: at the left edge, the game's Hand Setting); `bottom`: what stands along the bottom;
// `wheel`: the ship's wheel is in Jump's place (the fog before the Ghost Ship).
inline ntr::VehicleHintSpots hint_spots(const ntr::VehicleHintKeys& k, bool lever, bool left, Bottom bottom, bool wheel = false) {
    ntr::VehicleHintSpots s;
    if (lever) {
        const int x = left ? kLeverLeftX : kLeverX, edge = left ? 41 : 214, side = left ? 1 : -1;
        s.add(k.up, x, kLeverGoY, edge, side), s.add(k.down, x, kLeverStopY, edge, side);
    }
    const bool whole = bottom == Bottom::Buttons;
    if (whole || bottom == Bottom::NoRoute) s.add(k.menu, 28, kJumpY, 58, 1);
    if (bottom != Bottom::Bar && !wheel) s.add(k.act, kJumpX, kJumpY, 96, -1);
    if (whole) s.add(k.map, kRouteX, kRouteY, 205, -1);
    return s;
}

}  // namespace ph::boat
