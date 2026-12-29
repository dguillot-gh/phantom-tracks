// The vehicles' own controls (frontend/src/vehicle_binds.cpp): defaults, rebinding, the settings file.
#include <cstdio>

#include "button_map.hpp"
#include "ntr/runtime.hpp"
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
    CHECK(vehicle_action_count(VehicleSet::Train) == 11);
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
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,left:80,right:79,west:44,south:9,north:21,none:26,none:4,none:22,none:7");
    // The ship: its own, Fire on A (the bottom face button) and F, Jump on the left one and Space, the chart on the
    // top one and R.
    const VehicleBinds b = default_vehicle_binds(VehicleSet::Boat);
    CHECK(vehicle_action_count(VehicleSet::Boat) == 11);
    CHECK(look_key(t, VehicleSet::Train, 26) && look_key(b, VehicleSet::Boat, 7) && !look_key(t, VehicleSet::Train, 20));
    CHECK(vehicle_key_bits(b, VehicleSet::Boat, 80) == kVbSteerLeft && vehicle_key_bits(b, VehicleSet::Boat, 79) == kVbSteerRight);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadSouth) == kVbFire);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadEast) == 0);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadWest) == kVbJump);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadNorth) == kVbMap);
    CHECK(vehicle_binds_string(b, VehicleSet::Boat) == "none:82,none:81,west:44,south:9,north:21,none:80,none:79,none:26,none:4,none:22,none:7");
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
    {   // (R3, the blow on foot: an action's as any other button)
        VehicleBinds r = t;
        CHECK(bind_vehicle_pad(r, VehicleSet::Train, 0, kPadRightStick) && vehicle_pad_bits(r, VehicleSet::Train, kPadRightStick) == kVbGearUp);
        const ButtonMap foot = default_button_map(), on = driving_buttons(foot, r, VehicleSet::Train);
        CHECK(on.blow_pad == kPadNone && on.swap_pad == kPadLeftStick && on.pad == foot.pad);
        CHECK(driving_buttons(foot, t, VehicleSet::Train) == foot);
    }
    CHECK(!bind_vehicle_pad(t, VehicleSet::Train, 4, kPadRightTrigger) && !bind_vehicle_pad(t, VehicleSet::Train, 0, kPadLeftTrigger));  // (the lever's)
    CHECK(!bind_vehicle_pad(t, VehicleSet::Train, 11, kPadSouth));      // (no twelfth action)
    CHECK(!bind_vehicle_key(t, VehicleSet::Train, 0, 0));
    CHECK(!bind_vehicle_pad(t, VehicleSet::Boat, 11, kPadSouth));       // (the ship has eleven)
    // The train's and the ship's are apart.
    const VehicleBinds b = default_vehicle_binds(VehicleSet::Boat);
    CHECK(vehicle_pad_bits(b, VehicleSet::Boat, kPadUp) == 0);
}

// The salvage arm: the On foot map's buttons until it has its own.
static void test_salvage() {
    constexpr VehicleSet S = VehicleSet::Salvage;
    ButtonMap foot = default_button_map();
    VehicleBinds b = default_vehicle_binds(S);
    CHECK(vehicle_action_count(S) == 5);
    CHECK(vehicle_binds_string(b, S) == "none:0,none:0,none:0,none:0,none:0");
    CHECK(salvage_buttons(b, foot) == foot);
    CHECK(vehicle_binds_string(salvage_binds(b, foot), S) == "left:80,right:79,down:81,up:82,east:29");
    bind_pad(foot, kDsB, kPadNorth);  // (followed)
    CHECK(vehicle_pad_text(salvage_binds(b, foot), S, 4) == "Top");
    foot = default_button_map();
    // Back on A's button and on Space: B is there while the arm is down, and A is nowhere.
    b = salvage_binds(b, foot);
    CHECK(bind_vehicle_pad(b, S, 4, kPadSouth) && bind_vehicle_key(b, S, 4, kSpace));
    ButtonMap m = salvage_buttons(b, foot);
    CHECK(pad_bits(m, kPadSouth) == ntr::KeyB && pad_bits(m, kPadEast) == 0 && m.pad[kDsA] == kPadNone);
    CHECK(key_bits(m, kSpace) == ntr::KeyB && key_bits(m, 29) == 0 && key_bits(m, 27) == ntr::KeyA);
    CHECK(pad_bits(m, kPadLeft) == ntr::KeyLeft && key_bits(m, 82) == ntr::KeyUp && pad_bits(m, kPadStart) == ntr::KeyStart);
    {  // Buttons alone (as the phone's menu saves them): the keys still follow. Keys alone: the buttons do.
        VehicleBinds half;
        parse_vehicle_binds("lb:0,rb:0,down:0,up:0,south:0", S, half);
        const ButtonMap h = salvage_buttons(half, foot);
        CHECK(h.key == foot.key && pad_bits(h, kPadSouth) == ntr::KeyB && pad_bits(h, kPadLeftShoulder) == ntr::KeyLeft);
        CHECK(vehicle_binds_string(salvage_binds(half, foot), S) == "lb:80,rb:79,down:81,up:82,south:29");
        parse_vehicle_binds("none:4,none:7,none:22,none:26,none:44", S, half);
        CHECK(salvage_buttons(half, foot).pad == foot.pad && key_bits(salvage_buttons(half, foot), 4) == ntr::KeyLeft);
        ButtonMap trig = foot;  // (B on a trigger stays there while nothing of the arm's is changed)
        bind_pad(trig, kDsB, kPadLeftTrigger);
        CHECK(salvage_buttons(default_vehicle_binds(S), trig) == trig);
    }
    // Left on LB and Right on RB, Faster on L3, Slower on the blow key.
    CHECK(bind_vehicle_pad(b, S, 0, kPadLeftShoulder) && bind_vehicle_pad(b, S, 1, kPadRightShoulder));
    CHECK(bind_vehicle_pad(b, S, 2, kPadLeftStick) && bind_vehicle_key(b, S, 3, foot.blow_key));
    m = salvage_buttons(b, foot);
    CHECK(pad_bits(m, kPadLeftShoulder) == ntr::KeyLeft && pad_bits(m, kPadRightShoulder) == ntr::KeyRight);
    CHECK(pad_bits(m, kPadLeft) == 0 && m.swap_pad == kPadNone && m.blow_pad == kPadRightStick && m.blow_key == 0);
    CHECK(!bind_vehicle_pad(b, S, 0, kPadLeftTrigger) && !bind_vehicle_pad(b, S, 5, kPadSouth));  // (the lever's; five actions)
    VehicleBinds back;
    parse_vehicle_binds(vehicle_binds_string(b, S), S, back);
    CHECK(back == b);
    // Up and Down on the first two stay (the train's old default is not the arm's).
    parse_vehicle_binds("up:80,down:79,left:81,right:82,east:29", S, back);
    CHECK(back.pad[0] == kPadUp && back.pad[1] == kPadDown);
}

static void test_settings() {
    VehicleBinds t;
    // Legacy 5-entry train_map where action 0 used north: keeps north on action 0 and clears colliding new default.
    parse_vehicle_binds("north:28, down:81,none:0,rb:79,west:44", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "north:28,down:81,none:0,rb:79,west:44,south:9,none:21,none:26,none:4,none:22,none:7");
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadLeft) == 0);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, kKeyY) == kVbGearUp);
    CHECK(vehicle_pad_bits(t, VehicleSet::Train, kPadSouth) == kVbFire);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, 21) == kVbMap);
    // A trigger, from a launcher that took it: the action's own button, or none once that is another's; the rest stays.
    parse_vehicle_binds("rt:82,none:81,left:80,right:79,west:44,rt:9,back:21", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,left:80,right:79,west:44,south:9,back:21,none:26,none:4,none:22,none:7");
    parse_vehicle_binds("none:82,none:81,left:80,right:79,south:44,lt:9,north:21", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,left:80,right:79,south:44,none:9,north:21,none:26,none:4,none:22,none:7");
    // The whistle on A (or on F): it keeps it, and Fire gets the button (the key) the whistle left.
    parse_vehicle_binds("none:82,none:81,left:80,right:79,south:9", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,left:80,right:79,south:9,west:44,north:21,none:26,none:4,none:22,none:7");
    // ...none, when that one is taken as well.
    parse_vehicle_binds("none:82,none:81,west:80,right:79,south:44", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "none:82,none:81,west:80,right:79,south:44,none:9,north:21,none:26,none:4,none:22,none:7");
    // Saved again and read back: the same.
    {
        VehicleBinds u;
        parse_vehicle_binds(vehicle_binds_string(t, VehicleSet::Train), VehicleSet::Train, u);
        CHECK(u == t);
    }
    // Legacy 5-entry default train_map upgrades seamlessly with Fire and Route defaults appended.
    parse_vehicle_binds("none:82,none:81,left:80,right:79,west:44", VehicleSet::Train, t);
    CHECK(t == default_vehicle_binds(VehicleSet::Train));
    // Seven entries, from before the look keys: W, A, S and D look. A player who drives with W and S keeps them; Look up
    // and down get the arrows those left.
    parse_vehicle_binds("none:26,none:22,left:80,right:79,west:44,south:9,north:21", VehicleSet::Train, t);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, 26) == kVbGearUp && vehicle_key_bits(t, VehicleSet::Train, 22) == kVbGearDown);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, 82) == kVbLookUp && vehicle_key_bits(t, VehicleSet::Train, 81) == kVbLookDown);
    CHECK(vehicle_key_bits(t, VehicleSet::Train, 4) == kVbLookLeft && vehicle_key_bits(t, VehicleSet::Train, 7) == kVbLookRight);
    // Missing, bad and old (DS button) entries keep the default.
    parse_vehicle_binds("start:40,bogus,x", VehicleSet::Train, t);
    CHECK(vehicle_binds_string(t, VehicleSet::Train) == "start:40,none:81,left:80,right:79,west:44,south:9,north:21,none:26,none:4,none:22,none:7");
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

static void test_mouse_buttons() {
    VehicleBinds t = default_vehicle_binds(VehicleSet::Train);
    // Bind & swap mouse buttons on train
    CHECK(bind_vehicle_key(t, VehicleSet::Train, 4, kKeyMouseMiddle));
    CHECK(vehicle_key_bits(t, VehicleSet::Train, kKeyMouseMiddle) == kVbWhistle);
    CHECK(bind_vehicle_key(t, VehicleSet::Train, 5, kKeyMouseMiddle));  // swaps with whistle
    CHECK(vehicle_key_bits(t, VehicleSet::Train, kKeyMouseMiddle) == kVbFire);
    CHECK(t.key[4] == 9);  // old Fire key F
    // Unknown numbers ignored
    CHECK(!bind_vehicle_key(t, VehicleSet::Train, 4, 999));
    CHECK(!bind_vehicle_key(t, VehicleSet::Train, 4, 515));
    CHECK(!bind_vehicle_key(t, VehicleSet::Train, 4, -1));
    CHECK(vehicle_key_bits(t, VehicleSet::Train, 999) == 0);
    // Round-trip through settings string
    VehicleBinds back;
    parse_vehicle_binds(vehicle_binds_string(t, VehicleSet::Train), VehicleSet::Train, back);
    CHECK(back == t);
    // Boat & salvage accept mouse buttons too
    VehicleBinds b = default_vehicle_binds(VehicleSet::Boat);
    CHECK(bind_vehicle_key(b, VehicleSet::Boat, 3, kKeyMouseX1));
    CHECK(vehicle_key_bits(b, VehicleSet::Boat, kKeyMouseX1) == kVbFire);
    VehicleBinds sv = default_vehicle_binds(VehicleSet::Salvage);
    CHECK(bind_vehicle_key(sv, VehicleSet::Salvage, 0, kKeyMouseX2));
    CHECK(vehicle_key_bits(sv, VehicleSet::Salvage, kKeyMouseX2) == ntr::KeyLeft);
}

int main() {
    test_menu_over_vehicle();
    test_button_triggers();
    test_defaults();
    test_bind();
    test_salvage();
    test_settings();
    test_mouse_buttons();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("vehicle_binds: ok");
    return 0;
}
