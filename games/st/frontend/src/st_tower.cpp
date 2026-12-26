// The Tower of Spirits on the Fast Travel tab (st_tower.hpp).
#include "st_tower.hpp"

#include <cstdio>

#include "st_showcase.hpp"
#include "st_warp.hpp"

namespace st::tower {

namespace {
constexpr const char* kNames[kLandings] = {"Floor 1", "Floor 4", "Floor 8", "Floor 13", "Floor 18"};
}

uint32_t lifts(const std::function<uint32_t(uint32_t)>& peek32) {
    const uint32_t player = peek32(st::showcase::kPlayerStatePtr);
    const uint32_t tracks = player ? peek32(player + st::showcase::kPsTracks) : 0;
    return tracks ? peek32(tracks + kTrackLifts) : 0;
}

ntr::travel::View travel_view(uint32_t lifts, int scene) {
    ntr::travel::View v;
    bool higher = false;
    for (int k = 1; k <= kLandings; k++) {
        v.places.push_back({k, kNames[k - 1], "Tower of Spirits", reached(lifts, k)});
        higher |= k > 1 && reached(lifts, k);
    }
    v.can = higher && by_the_stairs(scene);
    v.why = higher ? "From the Tower's stairs or its entrance." : "No higher floor reached yet.";
    v.locked_hint = "Reach this floor by the stairs first.";
    v.locked = "Not reached yet";
    v.go = "To the door of ";
    return v;
}

bool go(uint32_t lifts, int scene, int landing) {
    if (!by_the_stairs(scene) || !reached(lifts, landing) || !travel_view(lifts, scene).can) return false;
    std::fprintf(stderr, "fast travel: to the Tower's landing %d, %s\n", landing, kNames[landing - 1]);
    st::warp::go(kStairwell, 0, landing);
    return true;
}

}  // namespace st::tower
