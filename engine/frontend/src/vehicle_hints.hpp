// The buttons' and keys' names beside the game's own controls on Phantom Hourglass's ship and Spirit Tracks' train
// ("Ship and train hints", on by default): at sea nothing else says that Route is Y. Each game says which of its controls
// are up and where (ph_boat.hpp, st_train.hpp); here is where a name goes beside one, and what it must keep off. Plain
// logic (engine/tests/test_vehicle_hints.cpp); drawn by draw_vehicle_hints (vehicle_hints_draw.hpp).
#pragma once

#include <algorithm>
#include <string>

#include "layout.hpp"

namespace ntr {

// The controls as the player has them (their icons with Button icons), "" for none: with touch alone, all of them.
struct VehicleHintKeys {
    std::string up, down, act, map, menu, left, right;  // the lever; jump or whistle; Route; Menu; the rail switch
    std::string boost, boost_word;  // Spirit Tracks: what boosts the train, and the word for it
    std::string net;  // Spirit Tracks, catching a rabbit from the train: what throws the net
    bool operator==(const VehicleHintKeys&) const = default;
};

// One of the game's controls: a DS pixel on it (it moves with the widescreen's HUD), and the DS pixel its name's near end
// stands at, to the left (-1) or right (+1) of there.
struct VehicleHintSpot {
    const std::string* key = nullptr;
    int x = 0, y = 0;
    int edge = 0, side = -1;
    const std::string* word = nullptr;  // what it does, beside the name (the boost: nothing on the picture says it)
};
struct VehicleHintSpots {
    VehicleHintSpot at[8];
    int count = 0;
    void add(const std::string& key, int x, int y, int edge, int side) {
        if (!key.empty() && count < 8) at[count++] = {&key, x, y, edge, side};
    }
};

constexpr float kVehicleHintHeight = 11.0f;  // DS pixels

// Whether the names show with the touch screen faded to `fade` (1 none, 0 black or white; single_layers.hpp): a control
// on its way out to another screen does nothing any more.
constexpr bool vehicle_hints_lit(float fade) { return fade >= 0.75f; }

// Where a name `w` window pixels wide goes on the touch screen shown in `screen` (`extra` wide pixels each side).
inline Rect vehicle_hint_rect(const VehicleHintSpot& s, float w, const Rect& screen, int extra, const HudMove* moves, int moves_count) {
    const float px = screen.h / 192.0f, h = kVehicleHintHeight * px;
    const int moved = move_hud_x(s.x, s.y, moves, moves_count) - s.x;
    float x = 0, y = 0;
    from_ds(screen, extra, float(s.edge + moved), float(s.y), x, y);
    if (s.side < 0) x -= w;
    return {std::clamp(x, screen.x, std::max(screen.x, screen.x + screen.w - w)),
            std::clamp(y - h / 2, screen.y, std::max(screen.y, screen.y + screen.h - h)), w, h};
}

// Whether two things on the picture touch (an empty one never does).
inline bool vehicle_hint_hits(const Rect& a, const Rect& b) {
    return a.w > 0 && a.h > 0 && b.w > 0 && b.h > 0 && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

}  // namespace ntr
