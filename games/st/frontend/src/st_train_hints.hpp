// Where the buttons' names go on the train (vehicle_hints.hpp): beside the lever's two ends, the whistle's cord, Route
// and Menu, and the rail switch while it is up. DS pixels, measured on pictures of the USA release.
#pragma once

#include "st_train.hpp"
#include "vehicle_hints.hpp"

namespace st::train {

// `left_handed`: the lever, the cord and Menu at the left, Route at the right. `moving`: in a gear, where the boost works.
inline ntr::VehicleHintSpots hint_spots(const ntr::VehicleHintKeys& k, bool left_handed, bool switch_shown, bool moving = false) {
    ntr::VehicleHintSpots s;
    const auto add = [&](const std::string& key, int x, int y, int edge, int side) {
        s.add(key, left_handed ? 255 - x : x, y, left_handed ? 255 - edge : edge, left_handed ? -side : side);
    };
    // (clear of the grip, which stands out to x 210 at the notch it is in)
    add(k.up, kLeverX, kNotchY[kFast], 207, -1), add(k.down, kLeverX, kNotchY[kReverse], 207, -1);
    if (moving && !k.boost.empty()) {  // (between the two, with its word: no control of the game's shows what it does)
        add(k.boost, kLeverX, (kNotchY[kFast] + kNotchY[kReverse]) / 2, 207, -1);
        s.at[s.count - 1].word = &k.boost_word;
    }
    add(k.act, kCordX, kCordTopY, 227, -1);
    add(k.map, kRouteX, kRouteY, 38, 1), add(k.menu, kMenuX, kMenuY, 197, -1);
    if (switch_shown) s.add(k.left, 128, kSwitchY, 86, -1), s.add(k.right, 128, kSwitchY, 170, 1);  // (its arrows: never mirrored)
    return s;
}

}  // namespace st::train
