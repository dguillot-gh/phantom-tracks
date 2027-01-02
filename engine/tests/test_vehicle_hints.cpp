// Where the buttons' names go beside the ship's and the train's controls (vehicle_hints.hpp).
#include <cstdio>

#include "vehicle_hints.hpp"

static int fails = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAIL line %d: %s\n", __LINE__, #x), fails++; } while (0)

using namespace ntr;

int main() {
    CHECK(vehicle_hints_lit(1.0f) && vehicle_hints_lit(0.8f) && !vehicle_hints_lit(0.5f) && !vehicle_hints_lit(0.0f));  // (a picture going dark)
    const std::string y = "Y", none;
    VehicleHintSpots s;
    s.add(y, 240, 183, 205, -1), s.add(none, 28, 183, 58, 1), s.add(y, 28, 183, 58, 1);
    CHECK(s.count == 2);  // (a control nothing is bound to has no name)

    CHECK(!s.at[0].word && !s.at[1].word);  // (a name alone, where the game's own control says what it does)

    const Rect screen{0, 0, 1024, 768};  // 4 window pixels a DS pixel
    Rect r = vehicle_hint_rect(s.at[0], 60, screen, 0, nullptr, 0);
    CHECK(r.x + r.w == 205 * 4 && r.h == kVehicleHintHeight * 4 && r.y + r.h / 2 == 183 * 4);  // ends left of Route
    r = vehicle_hint_rect(s.at[1], 60, screen, 0, nullptr, 0);
    CHECK(r.x == 58 * 4);  // begins right of Menu

    // Widescreen: 85 pixels more each side, Route moved out with its cluster; the name goes with it.
    const HudMove moves[1] = {{208, 168, 256, 192, 85}};
    const Rect wide{0, 0, (256 + 170) * 4.0f, 768};
    r = vehicle_hint_rect(s.at[0], 60, wide, 85, moves, 1);
    CHECK(r.x + r.w == (205 + 85 + 85) * 4);
    r = vehicle_hint_rect(s.at[1], 60, wide, 85, moves, 1);  // (Menu not in a moved cluster: where it was)
    CHECK(r.x == (58 + 85) * 4);

    // Never off the screen, whatever the name's width.
    VehicleHintSpot edge{&y, 2, 190, 4, -1};
    r = vehicle_hint_rect(edge, 100, screen, 0, nullptr, 0);
    CHECK(r.x == 0 && r.y + r.h <= 768);

    CHECK(vehicle_hint_hits({0, 0, 10, 10}, {5, 5, 10, 10}) && !vehicle_hint_hits({0, 0, 10, 10}, {10, 0, 5, 5}));
    CHECK(!vehicle_hint_hits({0, 0, 10, 10}, {}) && !vehicle_hint_hits({}, {}));
    std::printf(fails ? "vehicle hints: %d failures\n" : "vehicle hints: ok\n", fails);
    return fails != 0;
}
