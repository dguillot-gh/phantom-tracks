// The vehicles' own controls (frontend/src/vehicle_binds.cpp): defaults, rebinding, the settings file.
#include <cstdio>

#include "button_map.hpp"
#include "pad_triggers.hpp"
#include "vehicle_binds.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr;
constexpr int kSpace = 44, kUp = 82, kKeyY = 28;

static void test_defaults() {
    const VehicleBinds t = default_vehicle_binds(VehicleSet::Train);
    // The train: the triggers the lever (no button: the D-pad is for menus), the D-pad's Left / Right the switch, the
    // left face button (X on Xbox) the whistle, bottom face (A) / F fire, top face (Y) / R rail map; arrows and Space
    // on the keyboard.
    CHECK(vehicle_action_count(VehicleSet::Train) == 7);
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadUp) == 0 && vehicle_pad_bits(t, VehicleSet::Train, kPadDown) == 0);
    CHECK(vehicle_pad_text(t, VehicleSet::Train, 0) == "RT" && vehicle_pad_text(t, VehicleSet::Train, 1) == "LT");
    CHECK(vehicle_pad_text(t, VehicleSet::Train, 2) == "D-Left");
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadLeft) == kVbSwitchLeft);
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadRight) == kVbSwitchRight);
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadWest) == kVbWhistle);
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadSouth) == kVbFire);
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadNorth) == kVbMap);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, kUp) == kVbGearUp);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, kSpace) == kVbWhistle);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, 9) == kVbFire);   // F
    CHECK(vehicle_key_bits(t, VehicleSet::Train, 21) == kVbMap);   // R
    CHECK(vehicle_key_bits(t, VehicleSet::Train, 0) == 0);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,left:80,right:79,west:44,south:9,north:21");
    // The ship: its own, Fire on A (the bottom face button) and F, Jump on the left one and Space, the chart on the
    // top one and R.
    const VehicleBinds b = default_vehicle_binds(VehicleSet::Boat);
    CHECK(vehicle_action_count(VehicleSet::Boat) == 7);
    CHECK(vehicle_key_bits(b, VehicleSet::Boat, 80) == kVbSteerLeft && vehicle_key_bits(b, VehicleSet::Boat, 79) == kVbSteerRight);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadSouth) == kVbFire);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadEast) == 0);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadWest) == kVbJump);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadNorth) == kVbMap);
    CHECK(vehicle_binds_string(b, VehicleSet::Boat) == "none:82,none:81,west:44,south:9,north:21,none:80,none:79");
    CHECK(vehicle_action_of_pad(t, VehicleSet::Train, kPadWest) == 4);
    CHECK(vehicle_action_of_pad(t, VehicleSet::Train, kPadSouth) == 5);
    CHECK(vehicle_action_of_pad(t, VehicleSet::Train, kPadNorth) == 6);
    CHECK(vehicle_action_of_pad(t, VehicleSet::Train, kPadNone) == -1);
}

static void test_bind() {
    VehicleBinds t = default_vehicle_binds(VehicleSet::Train);
    // The whistle swaps with Route (top face button); the left one holds Route now.
    CHECK(bind_vehicle_pad(t, VehicleSet::Train, 4, kPadNorth));
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadNorth) == kVbWhistle);
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadWest) == kVbMap);
    // Put Route back on north and whistle on west via swap on action 4.
    CHECK(bind_vehicle_pad(t, VehicleSet::Train, 4, kPadWest));
    // The whistle on D-pad Up: the button it had is free again.
    CHECK(bind_vehicle_pad(t, VehicleSet::Train, 4, kPadUp));
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadUp) == kVbWhistle);
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadWest) == 0);
    // Speed up on it: a swap, the whistle has none (Speed up had the trigger alone).
    CHECK(bind_vehicle_pad(t, VehicleSet::Train, 0, kPadUp));
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadUp) == kVbGearUp && t.pad[4] == kPadNone);
    CHECK(vehicle_pad_text(t, VehicleSet::Train, 0) == "RT or D-Up");
    CHECK(bind_vehicle_pad(t, VehicleSet::Train, 4, kPadUp));
    // Keys swap too.
    CHECK(bind_vehicle_key(t, VehicleSet::Train, 0, kSpace));
    CHECK(vehicle_key_bits(t, VehicleSet::Train, kSpace) == kVbGearUp);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, kUp) == kVbWhistle);
    CHECK(!bind_vehicle_pad(t, VehicleSet::Train, 0, kPadGuide));      // (reserved)
    CHECK(!bind_vehicle_pad(t, VehicleSet::Train, 0, kPadRightStick));  // (reserved: R3 blows)
    CHECK(!bind_vehicle_pad(t, VehicleSet::Train, 4, kPadRightTrigger) && !bind_vehicle_pad(t, VehicleSet::Train, 0, kPadLeftTrigger));  // (the lever's)
    CHECK(!bind_vehicle_pad(t, VehicleSet::Train, 7, kPadSouth));       // (no eighth action)
    CHECK(!bind_vehicle_key(t, VehicleSet::Train, 0, 0));
    CHECK(!bind_vehicle_pad(t, VehicleSet::Boat, 7, kPadSouth));        // (the ship has seven)
    // The train's and the ship's are apart.
    const VehicleBinds b = default_vehicle_binds(VehicleSet::Boat);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadUp) == 0);
}

static void test_settings() {
    VehicleBinds t;
    // Legacy 5-entry train_map where action 0 used north: keeps north on action 0 and clears colliding new default.
    parse_vehicle_binds("north:28, down:81,none:0,rb:79,west:44", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "north:28,down:81,none:0,rb:79,west:44,south:9,none:21");
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadLeft) == 0);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, kKeyY) == kVbGearUp);
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadSouth) == kVbFire);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, 21) == kVbMap);
    // A trigger, from a launcher that took it: the action's own button, or none once that is another's; the rest stays.
    parse_vehicle_binds("rt:82,none:81,left:80,right:79,west:44,rt:9,back:21", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,left:80,right:79,west:44,south:9,back:21");
    parse_vehicle_binds("none:82,none:81,left:80,right:79,south:44,lt:9,north:21", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,left:80,right:79,south:44,none:9,north:21");
    // The whistle on A (or on F): it keeps it, and Fire gets the button (the key) the whistle left.
    parse_vehicle_binds("none:82,none:81,left:80,right:79,south:9", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,left:80,right:79,south:9,west:44,north:21");
    // ...none, when that one is taken as well.
    parse_vehicle_binds("none:82,none:81,west:80,right:79,south:44", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,west:80,right:79,south:44,none:9,north:21");
    // Saved again and read back: the same.
    {
        VehicleBinds u;
        parse_vehicle_binds(vehicle_binds_string(t, VehicleSet::Train), VehicleSet::Train, u);
        CHECK(u == t);
    }
    // Legacy 5-entry default train_map upgrades seamlessly with Fire and Route defaults appended.
    parse_vehicle_binds("none:82,none:81,left:80,right:79,west:44", VehicleSet::Train, t);
    CHECK(t == default_vehicle_binds(VehicleSet::Train));
    // Missing, bad and old (DS button) entries keep the default.
    parse_vehicle_binds("start:40,bogus,x", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "start:40,none:81,left:80,right:79,west:44,south:9,north:21");
    parse_vehicle_binds("up,down,left,right,x", VehicleSet::Train, t);
    CHECK(t == default_vehicle_binds(VehicleSet::Train));
    // The first defaults (Up and Down the lever), as saved by an older version: the triggers' now. Up alone is the player's.
    parse_vehicle_binds("up:82,down:81,left:80,right:79,west:44", VehicleSet::Train, t);
    CHECK(t == default_vehicle_binds(VehicleSet::Train));
    parse_vehicle_binds("up:82,none:81,left:80,right:79,west:44", VehicleSet::Train, t);
    CHECK(t.pad[0] == kPadUp);
    // A reserved button: that action keeps its default button.
    parse_vehicle_binds("guide:82", VehicleSet::Train, t);
    CHECK(t == default_vehicle_binds(VehicleSet::Train));
    // One button twice (edited by hand): all the default.
    parse_vehicle_binds("west:82,west:81", VehicleSet::Train, t);
    CHECK(t == default_vehicle_binds(VehicleSet::Train));
    parse_vehicle_binds("", VehicleSet::Boat, t);
    CHECK(t == default_vehicle_binds(VehicleSet::Boat));
}

// Android controllers with plain buttons for L2 / R2: their mapping gains the triggers that drive
static void test_button_triggers() {
    using ntr::with_button_triggers;
    CHECK(with_button_triggers("0500,Small Pad,a:b0,leftx:a0,platform:Android,") ==
          "0500,Small Pad,a:b0,leftx:a0,platform:Android,lefttrigger:b15,righttrigger:b16,");
    CHECK(with_button_triggers("0500,Pad,a:b0") == "0500,Pad,a:b0,lefttrigger:b15,righttrigger:b16,");
    const char* axes = "0500,Pad,a:b0,lefttrigger:a4,righttrigger:a5,";
    CHECK(with_button_triggers(axes) == axes);
    const char* pro = "0500,Pro,a:b0,lefttrigger:b15,righttrigger:b16,";
    CHECK(with_button_triggers(pro) == pro);
    const char* joycon = "0500,Joy-Con (L),leftx:a1,paddle4:b15,";  // (sideways: b15 is a paddle)
    CHECK(with_button_triggers(joycon) == joycon);
    CHECK(with_button_triggers("").empty());
}

// The Adventure menu up over the ship or the train: their buttons are the menu's until it closes and A is let go
static void test_menu_over_vehicle() {
    constexpr uint32_t kA = 1;  // (the DS button A)
    ntr::VehicleOwnButtons own;
    CHECK(own.update(true, false, 0));
    CHECK(own.update(true, false, kA));   // (driving: A fires)
    CHECK(!own.update(true, true, 0));           // the menu opens
    CHECK(!own.update(true, true, kA));   // A chooses
    CHECK(!own.update(true, false, kA));  // it closes, A still down: no shot
    CHECK(own.update(true, false, 0));
    CHECK(own.update(true, false, kA));
    CHECK(!own.update(false, false, 0));         // (on foot)
}

int main() {
    test_menu_over_vehicle();
    test_button_triggers();
    test_defaults();
    test_bind();
    test_settings();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("vehicle_binds: ok");
    return 0;
}
