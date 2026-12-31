#include "vehicle_binds.hpp"

#include <cstdlib>
#include <iterator>
#include <sstream>

#include "ntr/runtime.hpp"

namespace ntr {

namespace {

// SDL scancodes (USB HID usage ids).
constexpr int kKeyA = 4, kKeyD = 7, kKeyS = 22, kKeyW = 26;
constexpr int kKeyF = 9, kKeyR = 21, kKeySpace = 44, kKeyRight = 79, kKeyLeft = 80, kKeyDown = 81, kKeyUp = 82;

// The train (st_train.hpp): the lever's notches, the next junction, the whistle, the cannon, the rail map.
// (On a controller the triggers move the lever: the D-pad is for menus. The right stick looks around: fixed, not here.)
const VehicleAction kTrain[] = {
    {kVbGearUp, "Speed up", "Fast", kPadNone, kKeyUp},
    {kVbGearDown, "Slow down / reverse", "Slow", kPadNone, kKeyDown},
    {kVbSwitchLeft, "Switch track left", "Sw<", kPadLeft, kKeyLeft},
    {kVbSwitchRight, "Switch track right", "Sw>", kPadRight, kKeyRight},
    {kVbWhistle, "Whistle", "Toot", kPadWest, kKeySpace},
    {kVbFire, "Fire the cannon", "Fire", kPadSouth, kKeyF},
    {kVbMap, "Rail map (route)", "Route", kPadNorth, kKeyR},
    // (the view by keys; on a controller the right stick. New at the end: older settings files have the first seven)
    {kVbLookUp, "Look up", "LkUp", kPadNone, kKeyW},
    {kVbLookLeft, "Look left", "Lk<", kPadNone, kKeyA},
    {kVbLookDown, "Look down", "LkDn", kPadNone, kKeyS},
    {kVbLookRight, "Look right", "Lk>", kPadNone, kKeyD},
};
// The ship (ph_boat.hpp): go, stop, jump, the cannon, the sea chart. (On a controller the triggers go and stop, the right stick
// looks around, the left stick moves the cannon's sight, or steers with free sailing: fixed, not here.) Fire is A, the bottom face button: it
// shoots at the sight (straight ahead without one).
const VehicleAction kBoat[] = {
    {kVbGearUp, "Go", "Go", kPadNone, kKeyUp},
    {kVbGearDown, "Stop", "Stop", kPadNone, kKeyDown},
    {kVbJump, "Jump", "Jump", kPadWest, kKeySpace},
    {kVbFire, "Fire the cannon", "Fire", kPadSouth, kKeyF},
    {kVbMap, "Sea chart (draw a route)", "Chart", kPadNorth, kKeyR},
    // (free sailing, ph_sailing.hpp: the left stick on a controller)
    {kVbSteerLeft, "Steer left (free sailing)", "Left", kPadNone, kKeyLeft},
    {kVbSteerRight, "Steer right (free sailing)", "Right", kPadNone, kKeyRight},
    // (the view by keys; on a controller the right stick. New at the end: older settings files have the first seven)
    {kVbLookUp, "Look up", "LkUp", kPadNone, kKeyW},
    {kVbLookLeft, "Look left", "Lk<", kPadNone, kKeyA},
    {kVbLookDown, "Look down", "LkDn", kPadNone, kKeyS},
    {kVbLookRight, "Look right", "Lk>", kPadNone, kKeyD},
};

// The salvage arm (ph_boat.hpp, Crane): the DS buttons its lever and the game's Back button are on. (On a controller the
// sticks and the triggers move the lever too: fixed, not here.) No defaults: the On foot map's.
const VehicleAction kSalvage[] = {
    {ntr::KeyLeft, "Move left", "Left", kPadNone, 0},
    {ntr::KeyRight, "Move right", "Right", kPadNone, 0},
    {ntr::KeyDown, "Faster", "Fast", kPadNone, 0},
    {ntr::KeyUp, "Slower", "Slow", kPadNone, 0},
    {ntr::KeyB, "Back to the ship", "Back", kPadNone, 0},
};
constexpr int kSalvageDs[] = {kDsLeft, kDsRight, kDsDown, kDsUp, kDsB};

bool action_ok(VehicleSet set, int a) { return a >= 0 && a < vehicle_action_count(set); }

}  // namespace

int vehicle_action_count(VehicleSet set) {
    return set == VehicleSet::Train ? int(std::size(kTrain))
         : set == VehicleSet::Boat  ? int(std::size(kBoat))
                                    : int(std::size(kSalvage));
}

const VehicleAction& vehicle_action(VehicleSet set, int i) {
    if (!action_ok(set, i)) i = 0;
    return set == VehicleSet::Train ? kTrain[i] : set == VehicleSet::Boat ? kBoat[i] : kSalvage[i];
}

const char* vehicle_set_name(VehicleSet set) {
    return set == VehicleSet::Train ? "Train" : set == VehicleSet::Boat ? "Boat" : "Salvage";
}
const char* vehicle_set_game(VehicleSet set) { return set == VehicleSet::Train ? "Spirit Tracks" : "Phantom Hourglass"; }
const char* vehicle_set_key(VehicleSet set) {
    return set == VehicleSet::Train ? "train_map" : set == VehicleSet::Boat ? "boat_map" : "salvage_map";
}

VehicleBinds default_vehicle_binds(VehicleSet set) {
    VehicleBinds b;
    b.pad.fill(kPadNone);
    b.key.fill(0);
    for (int i = 0; i < vehicle_action_count(set); i++) {
        b.pad[size_t(i)] = vehicle_action(set, i).default_pad;
        b.key[size_t(i)] = vehicle_action(set, i).default_key;
    }
    return b;
}

bool bind_vehicle_pad(VehicleBinds& b, VehicleSet set, int action, int pad) {
    if (!action_ok(set, action) || pad < 0 || pad >= kPadCount || pad_reserved(pad) || pad_is_trigger(pad)) return false;
    const int old = b.pad[size_t(action)];
    for (int i = 0; i < vehicle_action_count(set); i++)
        if (i != action && b.pad[size_t(i)] == pad) b.pad[size_t(i)] = old;
    b.pad[size_t(action)] = pad;
    return true;
}

bool bind_vehicle_key(VehicleBinds& b, VehicleSet set, int action, int scancode) {
    if (!action_ok(set, action) || !is_valid_key_code(scancode)) return false;
    const int old = b.key[size_t(action)];
    for (int i = 0; i < vehicle_action_count(set); i++)
        if (i != action && b.key[size_t(i)] == scancode) b.key[size_t(i)] = old;
    b.key[size_t(action)] = scancode;
    return true;
}

int vehicle_action_of_pad(const VehicleBinds& b, VehicleSet set, int pad) {
    if (pad < 0) return -1;
    for (int i = 0; i < vehicle_action_count(set); i++)
        if (b.pad[size_t(i)] == pad) return i;
    return -1;
}

uint32_t vehicle_pad_bits(const VehicleBinds& b, VehicleSet set, int pad) {
    const int a = vehicle_action_of_pad(b, set, pad);
    return a >= 0 ? vehicle_action(set, a).bit : 0;
}

uint32_t vehicle_key_bits(const VehicleBinds& b, VehicleSet set, int scancode) {
    if (!is_valid_key_code(scancode)) return 0;
    uint32_t bits = 0;
    for (int i = 0; i < vehicle_action_count(set); i++)
        if (b.key[size_t(i)] == scancode) bits |= vehicle_action(set, i).bit;
    return bits;
}

VehicleBinds salvage_binds(const VehicleBinds& b, const ButtonMap& foot) {
    VehicleBinds now = b;
    const VehicleBinds none = default_vehicle_binds(VehicleSet::Salvage);
    for (size_t i = 0; i < std::size(kSalvageDs); i++) {
        const int pad = foot.pad[size_t(kSalvageDs[i])];
        if (b.pad == none.pad) now.pad[i] = pad_is_trigger(pad) ? int(kPadNone) : pad;  // (a trigger is the lever's there)
        if (b.key == none.key) now.key[i] = foot.key[size_t(kSalvageDs[i])];
    }
    return now;
}

ButtonMap salvage_buttons(const VehicleBinds& b, const ButtonMap& foot) {
    const VehicleBinds none = default_vehicle_binds(VehicleSet::Salvage);
    ButtonMap m = foot;
    if (b.pad != none.pad) {
        for (int slot = 0; slot < kPadSlots; slot++)
            if (vehicle_action_of_pad(b, VehicleSet::Salvage, slot_pad(m, slot)) >= 0) bind_pad(m, slot, kPadNone);
        for (size_t i = 0; i < std::size(kSalvageDs); i++) m.pad[size_t(kSalvageDs[i])] = b.pad[i];
    }
    if (b.key != none.key) {
        for (int& key : m.key)
            if (vehicle_key_bits(b, VehicleSet::Salvage, key)) key = 0;
        for (int* key : {&m.select_key2, &m.blow_key, &m.lid_key, &m.zelda_key, &m.cursor_key, &m.center_key})
            if (vehicle_key_bits(b, VehicleSet::Salvage, *key)) *key = 0;
        for (size_t i = 0; i < std::size(kSalvageDs); i++) m.key[size_t(kSalvageDs[i])] = b.key[i];
    }
    return m;
}

ButtonMap driving_buttons(const ButtonMap& foot, const VehicleBinds& b, VehicleSet set) {
    ButtonMap m = foot;
    for (int* pad : {&m.swap_pad, &m.blow_pad, &m.cursor_pad, &m.save_pad, &m.load_pad, &m.lid_pad, &m.shout_pad, &m.center_pad})
        if (vehicle_action_of_pad(b, set, *pad) >= 0) *pad = kPadNone;
    return m;
}

std::string vehicle_pad_text(const VehicleBinds& b, VehicleSet set, int action) {
    if (!action_ok(set, action)) return "";
    const uint32_t bit = set == VehicleSet::Salvage ? 0 : vehicle_action(set, action).bit;
    const int pad = b.pad[size_t(action)];
    const std::string trigger = bit == kVbGearUp ? "RT" : bit == kVbGearDown ? "LT" : "";
    if (trigger.empty()) return pad_short(pad);
    return pad < 0 ? trigger : trigger + " or " + pad_short(pad);
}

std::string vehicle_binds_string(const VehicleBinds& b, VehicleSet set) {
    std::string s;
    for (int i = 0; i < vehicle_action_count(set); i++) {
        if (i) s += ',';
        s += pad_id(b.pad[size_t(i)]);
        s += ':';
        s += std::to_string(b.key[size_t(i)] > 0 ? b.key[size_t(i)] : 0);
    }
    return s;
}

void parse_vehicle_binds(const std::string& s, VehicleSet set, VehicleBinds& b) {
    b = default_vehicle_binds(set);
    VehicleBinds parsed = b;
    std::array<bool, std::tuple_size_v<decltype(b.pad)>> on_trigger{};
    std::stringstream in(s);
    std::string item;
    int parsed_count = 0;
    for (int i = 0; i < vehicle_action_count(set) && std::getline(in, item, ','); i++) {
        parsed_count = i + 1;
        while (!item.empty() && (item.back() == ' ' || item.back() == '\r')) item.pop_back();
        while (!item.empty() && item.front() == ' ') item.erase(0, 1);
        const size_t colon = item.find(':');
        if (colon == std::string::npos) continue;  // (an older "train_map" of DS buttons: the default)
        const std::string pad = item.substr(0, colon), key = item.substr(colon + 1);
        if (pad == "none") parsed.pad[size_t(i)] = kPadNone;
        else if (const int p = pad_from_id(pad); pad_is_trigger(p)) on_trigger[size_t(i)] = true, parsed.pad[size_t(i)] = kPadNone;
        else if (p >= 0 && !pad_reserved(p)) parsed.pad[size_t(i)] = p;
        char* end = nullptr;
        const long k = std::strtol(key.c_str(), &end, 10);
        if (end && *end == 0 && !key.empty() && (k == 0 || is_valid_key_code(int(k)))) parsed.key[size_t(i)] = int(k);
    }
    // (the D-pad's Up and Down, the first defaults of the lever: the triggers' now)
    if (set != VehicleSet::Salvage && parsed.pad[0] == kPadUp && parsed.pad[1] == kPadDown) parsed.pad[0] = parsed.pad[1] = kPadNone;
    // (a trigger, which an older launcher took though it is the lever's and never worked: the default, if still free)
    for (int i = 0; i < vehicle_action_count(set); i++)
        if (const int d = vehicle_action(set, i).default_pad; on_trigger[size_t(i)] && vehicle_action_of_pad(parsed, set, d) < 0)
            parsed.pad[size_t(i)] = d;
    // A map saved before the last actions were added (a five-entry train_map): the player's own entries stay. A new
    // action whose default button or key one of them has swaps with it, as a rebind does: the whistle on A gives Fire
    // the whistle's X. (None, if that one is in use too.)
    const auto pad_free = [&](int pad) { return pad >= 0 && vehicle_action_of_pad(parsed, set, pad) < 0; };
    for (int i = 0; i < parsed_count; i++) {
        const VehicleAction& old = vehicle_action(set, i);
        for (int j = parsed_count; j < vehicle_action_count(set); j++) {
            int &pad = parsed.pad[size_t(j)], &key = parsed.key[size_t(j)];
            if (pad >= 0 && pad == parsed.pad[size_t(i)]) pad = pad_free(old.default_pad) ? old.default_pad : kPadNone;
            if (key > 0 && key == parsed.key[size_t(i)])
                key = vehicle_key_bits(parsed, set, old.default_key) ? 0 : old.default_key;
        }
    }
    // (one button or key on two actions: the file was edited by hand; keep the default)
    for (int i = 0; i < vehicle_action_count(set); i++)
        for (int j = i + 1; j < vehicle_action_count(set); j++)
            if ((parsed.pad[size_t(i)] >= 0 && parsed.pad[size_t(i)] == parsed.pad[size_t(j)]) ||
                (parsed.key[size_t(i)] > 0 && parsed.key[size_t(i)] == parsed.key[size_t(j)]))
                return;
    b = parsed;
}

}  // namespace ntr
