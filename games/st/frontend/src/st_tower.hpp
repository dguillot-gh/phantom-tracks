// The Tower of Spirits on the Fast Travel tab: the doors of its stairwell.
//
// The stairwell (d_main_w) has a landing for each part of the Tower, with the door to that part's first floor and one of
// the game's own lifts, which is there once Link may use that landing. The game keeps those in the rail maps' object
// (*(*0x027E0CE0 + 0x34)): +0x40, bit k: the lift of landing k + 1. The first landing is always open. Only these are
// offered, so no floor is reached before the story allows it; Link comes out before the door, on the stairs, as if he
// had walked up, and goes in himself. The last part has no lift, and is not in the list.
#pragma once

#include <cstdint>
#include <functional>

#include "fast_travel.hpp"

namespace st::tower {

constexpr int kFloors = 19, kEntrance = 20, kStairwell = 23;  // (d_main, d_main_f, d_main_w: st_scenes.hpp)
constexpr int kLandings = 5;
constexpr uint32_t kTrackLifts = 0x40;  // (kTrackFlags0, the rail maps: bit k once Link has the one at the end of section k)

constexpr bool inside(int scene) { return scene >= kFloors && scene <= kStairwell; }
constexpr bool by_the_stairs(int scene) { return scene == kEntrance || scene == kStairwell; }
constexpr bool reached(uint32_t lifts, int landing) {
    return landing == 1 || (landing > 1 && landing <= kLandings && (lifts >> (landing - 1) & 1));
}
uint32_t lifts(const std::function<uint32_t(uint32_t)>& peek32);
uint32_t rail_maps(const std::function<uint32_t(uint32_t)>& peek32);
// The landings, by the floor their door leads to (a place's id is its landing); the section's floors and its rail map
// too once Link has it.
ntr::travel::View travel_view(uint32_t lifts, int scene, uint32_t maps = 0);
// To the landing, by the game's own change of scene. False, and nothing done, if Link may not.
bool go(uint32_t lifts, int scene, int landing);

}  // namespace st::tower
