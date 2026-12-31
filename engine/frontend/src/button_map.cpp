#include "button_map.hpp"

#include <cstdlib>
#include <iterator>
#include <sstream>

#include "ntr/runtime.hpp"

namespace ntr {

const char* const kDsButtonNames[kDsButtons] = {"A", "B", "X", "Y", "L", "R", "Start", "Select", "Up", "Down", "Left",
                                                "Right"};
const char* const kPadSlotNames[kPadSlots] = {"A", "B", "X", "Y", "L", "R", "Start", "Select", "Up", "Down", "Left",
                                              "Right", "Swap screens", "Blow", "Mouse cursor", "Save state",
                                              "Load state (hold)", "Close the lid", "Shout", "Recenter mouse"};

uint32_t ds_bit(int ds) {
    static const uint32_t kBits[kDsButtons] = {ntr::KeyA, ntr::KeyB, ntr::KeyX, ntr::KeyY, ntr::KeyL, ntr::KeyR,
                                               ntr::KeyStart, ntr::KeySelect, ntr::KeyUp, ntr::KeyDown, ntr::KeyLeft,
                                               ntr::KeyRight};
    return ds >= 0 && ds < kDsButtons ? kBits[ds] : 0;
}

namespace {

struct PadName {
    const char* id;
    const char* label;
};
const PadName kPadNames[kPadCount] = {
    {"south", "Bottom face (A on Xbox, B on Nintendo)"},
    {"east", "Right face (B on Xbox, A on Nintendo)"},
    {"west", "Left face (X on Xbox, Y on Nintendo)"},
    {"north", "Top face (Y on Xbox, X on Nintendo)"},
    {"back", "Select / Back / View"},
    {"guide", "Guide / Home"},
    {"start", "Start / Menu"},
    {"leftstick", "Left stick click (L3)"},
    {"rightstick", "Right stick click (R3)"},
    {"lb", "LB / L1"},
    {"rb", "RB / R1"},
    {"up", "D-pad up"},
    {"down", "D-pad down"},
    {"left", "D-pad left"},
    {"right", "D-pad right"},
    {"lt", "Left Trigger (LT / L2)"},
    {"rt", "Right Trigger (RT / R2)"},
    {"paddle1", "Back paddle, right (upper)"},
    {"paddle2", "Back paddle, left (upper)"},
    {"paddle3", "Back paddle, right (lower)"},
    {"paddle4", "Back paddle, left (lower)"},
};

// SDL scancodes (USB HID usage ids) of the default keys.
constexpr int kKeyR = 21;  // (the Phantom Zelda key, free in both layouts)
constexpr int kKeyA = 4, kKeyC = 6, kKeyD = 7, kKeyE = 8, kKeyI = 12, kKeyJ = 13, kKeyK = 14, kKeyM = 16,
              kKeyQ = 20, kKeyS = 22, kKeyU = 24, kKeyW = 26, kKeyX = 27, kKeyZ = 29, kKeyReturn = 40,
              kKeyBackspace = 42, kKeyRight = 79, kKeyLeft = 80, kKeyDown = 81, kKeyUp = 82, kKeyRShift = 229;

constexpr std::array<int, kDsButtons> kDefaultKeys = {kKeyX, kKeyZ, kKeyS, kKeyA, kKeyQ, kKeyW,
                                                      kKeyReturn, kKeyRShift, kKeyUp, kKeyDown, kKeyLeft, kKeyRight};
constexpr std::array<int, kDsButtons> kWasdKeys = {kKeyK, kKeyJ, kKeyI, kKeyU, kKeyQ, kKeyE,
                                                   kKeyReturn, kKeyBackspace, kKeyW, kKeyS, kKeyA, kKeyD};

bool ds_ok(int ds) { return ds >= 0 && ds < kDsButtons; }

constexpr int ButtonMap::* kPortPads[kPadSlots - kDsButtons] = {
    &ButtonMap::swap_pad, &ButtonMap::blow_pad, &ButtonMap::cursor_pad, &ButtonMap::save_pad,
    &ButtonMap::load_pad, &ButtonMap::lid_pad,  &ButtonMap::shout_pad,
    &ButtonMap::center_pad};

int* slot_of(ButtonMap& m, int slot) {
    if (ds_ok(slot)) return &m.pad[size_t(slot)];
    return slot >= kDsButtons && slot < kPadSlots ? &(m.*kPortPads[slot - kDsButtons]) : nullptr;
}
bool slot_takes(int slot, int pad) {
    return pad == kPadNone || (pad >= 0 && pad < kPadCount && !pad_reserved(pad) && (ds_ok(slot) || !pad_is_trigger(pad)));
}

}  // namespace

bool pad_reserved(int pad) { return pad == kPadGuide; }

const char* pad_id(int pad) { return pad >= 0 && pad < kPadCount ? kPadNames[pad].id : "none"; }

int pad_from_id(const std::string& id) {
    for (int i = 0; i < kPadCount; i++)
        if (id == kPadNames[i].id) return i;
    return kPadNone;
}

const char* pad_label(int pad) { return pad >= 0 && pad < kPadCount ? kPadNames[pad].label : "(none)"; }

const char* pad_short(int pad) {
    static const char* const kShort[kPadCount] = {"Bottom", "Right", "Left", "Top", "Select", "Guide", "Start", "L3",
                                                  "R3", "LB", "RB", "D-Up", "D-Down", "D-Left", "D-Right", "LT", "RT",
                                                  "Paddle R1", "Paddle L1", "Paddle R2", "Paddle L2"};
    return pad >= 0 && pad < kPadCount ? kShort[pad] : "-";
}

ButtonMap default_button_map() {  // (the Xbox layout: most controllers on PC and phones are labelled that way)
    ButtonMap m;
    m.pad = {kPadSouth, kPadEast, kPadWest, kPadNorth, kPadLeftShoulder, kPadRightShoulder,
             kPadStart, kPadBack, kPadUp, kPadDown, kPadLeft, kPadRight};
    m.key = kDefaultKeys;
    m.select_key2 = kKeyBackspace;
    m.blow_key = kKeyM;
    m.lid_key = kKeyC;
    m.zelda_key = kKeyR;
    return m;
}

ButtonMap xbox_button_map() { return default_button_map(); }

ButtonMap nintendo_button_map() {
    ButtonMap m = default_button_map();
    m.pad[kDsA] = kPadEast;
    m.pad[kDsB] = kPadSouth;
    m.pad[kDsX] = kPadNorth;
    m.pad[kDsY] = kPadWest;
    return m;
}

PadLayout pad_layout(const ButtonMap& m) {
    if (m.swap_pad != kPadLeftStick || m.blow_pad != kPadRightStick) return PadLayout::Custom;
    if (m.pad == nintendo_button_map().pad) return PadLayout::Nintendo;
    if (m.pad == xbox_button_map().pad) return PadLayout::Xbox;
    return PadLayout::Custom;
}

void apply_pad_layout(ButtonMap& m, PadLayout layout) {
    if (layout == PadLayout::Custom) return;
    m.pad = (layout == PadLayout::Nintendo ? nintendo_button_map() : xbox_button_map()).pad;
    m.swap_pad = kPadLeftStick;
    m.blow_pad = kPadRightStick;
    for (int slot = kSlotCursor; slot < kPadSlots; slot++)
        if (int* pad = slot_of(m, slot); !pad_is_paddle(*pad)) *pad = kPadNone;  // (its button is the layout's again)
}

KeyLayout key_layout(const ButtonMap& m) {
    if (m.key == kDefaultKeys) return KeyLayout::Default;
    if (m.key == kWasdKeys) return KeyLayout::Wasd;
    return KeyLayout::Custom;
}

void apply_default_keys(ButtonMap& m) {
    m.key = kDefaultKeys;
    m.select_key2 = kKeyBackspace;
    m.blow_key = kKeyM;
    m.lid_key = kKeyC;
    m.zelda_key = kKeyR;
    m.cursor_key = 0;
    m.center_key = 0;
    m.item_key.fill(0);
}

void apply_wasd_keys(ButtonMap& m) {
    m.key = kWasdKeys;
    m.select_key2 = 0;
    m.blow_key = kKeyM;
    m.lid_key = kKeyC;
    m.zelda_key = kKeyR;
    m.cursor_key = 0;
    m.center_key = 0;
    m.item_key.fill(0);
}

bool bind_pad(ButtonMap& m, int slot, int pad) {
    int* mine = slot_of(m, slot);
    if (!mine || !slot_takes(slot, pad)) return false;
    if (slot_optional(slot) && pad == *mine) return *mine = kPadNone, true;
    if (const int ds = ds_of_pad(m, pad); slot_optional(slot) && *mine == kPadNone &&
                                          (ds == kDsA || ds == kDsB || ds == kDsStart || (ds >= kDsUp && ds <= kDsRight)))
        return false;
    if (pad != kPadNone)
        for (int i = 0; i < kPadSlots; i++)
            if (int* other = slot_of(m, i); i != slot && *other == pad) *other = slot_takes(i, *mine) ? *mine : kPadNone;
    *mine = pad;
    return true;
}

int slot_pad(const ButtonMap& m, int slot) {
    if (ds_ok(slot)) return m.pad[size_t(slot)];
    return slot >= kDsButtons && slot < kPadSlots ? m.*kPortPads[slot - kDsButtons] : int(kPadNone);
}

bool bind_key(ButtonMap& m, int ds, int scancode) {
    if (!ds_ok(ds) || (scancode != 0 && !is_valid_key_code(scancode))) return false;
    if (scancode != 0) {
        const int prev = m.key[size_t(ds)];
        for (int i = 0; i < kDsButtons; i++)
            if (i != ds && m.key[size_t(i)] == scancode) m.key[size_t(i)] = prev;
        if (m.blow_key == scancode) m.blow_key = prev;
        if (m.lid_key == scancode) m.lid_key = prev;
        if (m.zelda_key == scancode) m.zelda_key = prev;
        if (m.cursor_key == scancode) m.cursor_key = prev;
        if (m.center_key == scancode) m.center_key = prev;
        for (int& ik : m.item_key)
            if (ik == scancode) ik = prev;
        if (m.select_key2 == scancode) m.select_key2 = 0;
    }
    m.key[size_t(ds)] = scancode;
    if (ds == kDsSelect) m.select_key2 = 0;
    return true;
}

bool bind_extra_key(int& slot, ButtonMap& m, int scancode) {
    if (scancode != 0 && !is_valid_key_code(scancode)) return false;
    if ((&slot == &m.cursor_key || &slot == &m.center_key) && slot == scancode) return slot = 0, true;
    if (scancode != 0) {
        const int prev = slot;
        for (int i = 0; i < kDsButtons; i++)
            if (m.key[size_t(i)] == scancode) m.key[size_t(i)] = prev;
        if (&slot != &m.blow_key && m.blow_key == scancode) m.blow_key = prev;
        if (&slot != &m.lid_key && m.lid_key == scancode) m.lid_key = prev;
        if (&slot != &m.zelda_key && m.zelda_key == scancode) m.zelda_key = prev;
        if (&slot != &m.cursor_key && m.cursor_key == scancode) m.cursor_key = prev;
        if (&slot != &m.center_key && m.center_key == scancode) m.center_key = prev;
        for (int& ik : m.item_key)
            if (&slot != &ik && ik == scancode) ik = prev;
        if (m.select_key2 == scancode) m.select_key2 = 0;
    }
    slot = scancode;
    return true;
}

uint32_t pad_bits(const ButtonMap& m, int pad) {
    if (pad < 0) return 0;
    uint32_t b = 0;
    for (int i = 0; i < kDsButtons; i++)
        if (m.pad[size_t(i)] == pad) b |= ds_bit(i);
    return b;
}

uint32_t key_bits(const ButtonMap& m, int scancode) {
    if (!is_valid_key_code(scancode)) return 0;
    uint32_t b = 0;
    for (int i = 0; i < kDsButtons; i++)
        if (m.key[size_t(i)] == scancode) b |= ds_bit(i);
    if (m.select_key2 == scancode) b |= ds_bit(kDsSelect);
    return b;
}

int ds_of_pad(const ButtonMap& m, int pad) {
    if (pad < 0) return -1;
    for (int i = 0; i < kDsButtons; i++)
        if (m.pad[size_t(i)] == pad) return i;
    return -1;
}

int slot_of_pad(const ButtonMap& m, int pad) {
    if (pad < 0) return -1;
    for (int i = 0; i < kPadSlots; i++)
        if (slot_pad(m, i) == pad) return i;
    return -1;
}

std::string pad_map_string(const ButtonMap& m) {
    std::string s;
    const int n = m.swap_pad == kPadLeftStick && m.blow_pad == kPadRightStick ? int(kDsButtons) : int(kSlotCursor);
    for (int i = 0; i < n; i++) s += std::string(i ? "," : "") + pad_id(slot_pad(m, i));
    return s;
}

std::string key_map_string(const ButtonMap& m) {
    std::string s;
    for (int i = 0; i < kDsButtons; i++) s += std::string(i ? "," : "") + std::to_string(m.key[size_t(i)]);
    if (m.select_key2) s += "+" + std::to_string(m.select_key2);
    return s;
}

void parse_pad_map(const std::string& s, ButtonMap& m) {
    std::istringstream in(s);
    std::string item;
    m.swap_pad = kPadLeftStick, m.blow_pad = kPadRightStick;  // (not in the text: theirs)
    for (int i = 0; i < kSlotCursor && std::getline(in, item, ','); i++) {
        const int pad = item == "none" ? kPadNone : pad_from_id(item);
        if (item == "none" || (pad != kPadNone && slot_takes(i, pad))) *slot_of(m, i) = pad;
    }
    // (Two on one pad button: a hand-edited file. Keep the first, unbind the others.)
    for (int i = 0; i < kPadSlots; i++)
        for (int j = i + 1; j < kPadSlots; j++)
            if (slot_pad(m, j) != kPadNone && slot_pad(m, j) == slot_pad(m, i)) *slot_of(m, j) = kPadNone;
}

void parse_key_map(const std::string& s, ButtonMap& m) {
    std::string main = s, second;
    if (const size_t plus = s.find('+'); plus != std::string::npos) main = s.substr(0, plus), second = s.substr(plus + 1);
    std::istringstream in(main);
    std::string item;
    for (int i = 0; i < kDsButtons && std::getline(in, item, ','); i++) {
        char* end = nullptr;
        const long v = std::strtol(item.c_str(), &end, 10);
        if (end != item.c_str() && (v == 0 || is_valid_key_code(int(v)))) m.key[size_t(i)] = int(v);
    }
    m.select_key2 = 0;
    if (!second.empty()) {
        const long v = std::strtol(second.c_str(), nullptr, 10);
        if (is_valid_key_code(int(v))) m.select_key2 = int(v);
    }
}

const char* optional_pad_id(int slot) {
    static const char* const kIds[] = {"cursor_pad", "save_pad", "load_pad", "lid_pad", "shout_pad", "center_pad"};
    static_assert(std::size(kIds) == kPadSlots - kSlotCursor);
    return slot_optional(slot) ? kIds[slot - kSlotCursor] : "";
}

int optional_slot(const std::string& id) {
    for (int slot = kSlotCursor; slot < kPadSlots; slot++)
        if (id == optional_pad_id(slot)) return slot;
    return -1;
}

void parse_optional_pad(int slot, const std::string& s, ButtonMap& m) {
    if (!slot_optional(slot)) return;
    const int pad = pad_from_id(s);
    *slot_of(m, slot) = kPadNone;
    if (pad != kPadNone && slot_takes(slot, pad) && slot_of_pad(m, pad) < 0) *slot_of(m, slot) = pad;
}

void parse_cursor_key(const std::string& s, ButtonMap& m) {
    const int sc = std::atoi(s.c_str());
    m.cursor_key = is_valid_key_code(sc) && !key_bits(m, sc) ? sc : 0;
}

void parse_center_key(const std::string& s, ButtonMap& m) {
    const int sc = std::atoi(s.c_str());
    m.center_key = is_valid_key_code(sc) && !key_bits(m, sc) && m.cursor_key != sc ? sc : 0;
}

std::string item_keys_string(const ButtonMap& m) {
    std::string s;
    for (int i = 0; i < kMaxItemKeys; i++) s += std::string(i ? "," : "") + std::to_string(m.item_key[size_t(i)]);
    return s;
}

void parse_item_keys(const std::string& s, ButtonMap& m) {
    m.item_key.fill(0);
    std::istringstream in(s);
    std::string item;
    for (int i = 0; i < kMaxItemKeys && std::getline(in, item, ','); i++) {
        char* end = nullptr;
        const long v = std::strtol(item.c_str(), &end, 10);
        if (end != item.c_str() && is_valid_key_code(int(v))) {
            const int code = int(v);
            if (!key_bits(m, code) && m.blow_key != code && m.lid_key != code && m.zelda_key != code &&
                m.cursor_key != code && m.center_key != code && !has_item_key(m, code))
                m.item_key[size_t(i)] = code;
        }
    }
}

bool has_item_key(const ButtonMap& m, int scancode) {
    if (!is_valid_key_code(scancode)) return false;
    for (const int ik : m.item_key)
        if (ik == scancode) return true;
    return false;
}

const char* bind_item_key(ButtonMap& m, int item, int scancode) {
    if (item < 0 || item >= kMaxItemKeys || !is_valid_key_code(scancode)) return "Not that key";
    int& mine = m.item_key[size_t(item)];
    if (mine == scancode) return mine = 0, nullptr;
    // Escape, Tab, ` and F1 to F12: the menu, the screens, the states and the rest; N shouts
    if (scancode == 41 || scancode == 43 || scancode == 53 || (scancode >= 58 && scancode <= 69) || scancode == 17)
        return "The game uses that key";
    if (key_bits(m, scancode) || m.blow_key == scancode || m.lid_key == scancode || m.zelda_key == scancode ||
        m.cursor_key == scancode || m.center_key == scancode)
        return "A button has that key";
    for (int& other : m.item_key)
        if (other == scancode) other = mine;
    mine = scancode;
    return nullptr;
}

}  // namespace ntr
