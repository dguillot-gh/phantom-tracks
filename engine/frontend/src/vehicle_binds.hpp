// The vehicles' own controls (the launcher's Controller Mapping page, its Train and Boat pages): the controller
// button and the key each of a vehicle's actions is while the player drives it - Spirit Tracks's train, Phantom
// Hourglass's ship. Their own, apart from the On foot map (button_map.hpp, the DS's buttons, one for both games):
// while the vehicle runs, a button or key it has is its action and not the DS button the On foot map makes it. Kept in
// the game's settings.ini ("train_map" in Spirit Tracks's, "boat_map" in Phantom Hourglass's). Plain data and logic,
// no SDL (tests/test_vehicle_binds.cpp): pad buttons are button_map.hpp's PadButton (SDL's values), keys scancodes.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "button_map.hpp"
#include "vehicle_input.hpp"

namespace ntr {

// Salvage: the ship's salvage arm. Until one of its actions is given a button of its own it has none here, and the On
// foot map's Left, Right, Up, Down and B work it; its keys the same.
enum class VehicleSet : uint8_t { Train, Boat, Salvage };
constexpr int kVehicleSets = 3;

// One action of a vehicle: its VehicleButton bit, its name as shown (and short, on the controller drawing), its
// default controller button and key.
struct VehicleAction {
    uint32_t bit;
    const char* label;
    const char* short_label;
    int default_pad;  // a PadButton
    int default_key;  // a scancode
};

constexpr int kMaxVehicleActions = 12;
int vehicle_action_count(VehicleSet set);
const VehicleAction& vehicle_action(VehicleSet set, int i);
const char* vehicle_set_name(VehicleSet set);  // "Train", "Boat", "Salvage"
const char* vehicle_set_game(VehicleSet set);  // "Spirit Tracks", "Phantom Hourglass"
const char* vehicle_set_key(VehicleSet set);   // "train_map", "boat_map", "salvage_map"

// Each action's controller button (kPadNone: none) and key (0: none), in vehicle_action order.
struct VehicleBinds {
    std::array<int, kMaxVehicleActions> pad{};
    std::array<int, kMaxVehicleActions> key{};
    bool operator==(const VehicleBinds&) const = default;
};
VehicleBinds default_vehicle_binds(VehicleSet set);
// Binds an action's controller button / key; another action that had it gets this one's old one (a swap). False (no
// change) for an action out of range, a reserved pad button (Home: button_map.hpp), a trigger or no key.
bool bind_vehicle_pad(VehicleBinds& b, VehicleSet set, int action, int pad);
bool bind_vehicle_key(VehicleBinds& b, VehicleSet set, int action, int scancode);
// The action a controller button is (-1: none).
int vehicle_action_of_pad(const VehicleBinds& b, VehicleSet set, int pad);
// The VehicleButton bits a controller button / a key presses (0: none).
uint32_t vehicle_pad_bits(const VehicleBinds& b, VehicleSet set, int pad);
uint32_t vehicle_key_bits(const VehicleBinds& b, VehicleSet set, int scancode);
// Whether a key turns the view (kVbLook) there. (Not for the salvage arm, whose bits are the DS's.)
inline bool look_key(const VehicleBinds& b, VehicleSet set, int scancode) {
    return set != VehicleSet::Salvage && (vehicle_key_bits(b, set, scancode) & kVbLook) != 0;
}

// The salvage arm. Its buttons and keys as they are now (the On foot map's while it has none of its own): what the
// pages show, and what a rebind starts from. And the DS buttons while the arm is down, with its own in their places: a
// button or key that is one of the arm's does nothing else.
VehicleBinds salvage_binds(const VehicleBinds& b, const ButtonMap& foot);
ButtonMap salvage_buttons(const VehicleBinds& b, const ButtonMap& foot);

// The On foot map while a vehicle is driven: the screen swap's and the blow's buttons are not theirs where an action has
// them. (The DS buttons' are told apart by vehicle_pad_bits.)
ButtonMap driving_buttons(const ButtonMap& foot, const VehicleBinds& b, VehicleSet set);

// An action's controller button in words: the lever's are the triggers, always, with any button put on them.
std::string vehicle_pad_text(const VehicleBinds& b, VehicleSet set, int action);

// settings.ini: "train_map=up:82,down:81,left:80,right:79,west:44" (each action's controller button, as pad_map names
// them, and key, in action order; "none" / 0 unbound). Parsing starts from the default, so a missing or bad entry
// keeps the default for that action.
std::string vehicle_binds_string(const VehicleBinds& b, VehicleSet set);
void parse_vehicle_binds(const std::string& s, VehicleSet set, VehicleBinds& b);

// Whether the vehicle's buttons and keys are its own now: not while the Adventure menu or the game's own menu bar is up
// (they are the menu's: A chooses, the D-pad moves), nor after it until a face button held as it closed is let go (the A that chose does not fire).
class VehicleOwnButtons {
public:
    bool update(bool driving, bool menu_up, uint32_t held) {  // held: the DS buttons down
        constexpr uint32_t kFace = 0x0C03;  // A, B, X, Y
        if (menu_up) wait_ = true;
        else if (!(held & kFace)) wait_ = false;
        return driving && !wait_;
    }

private:
    bool wait_ = false;
};

}  // namespace ntr
