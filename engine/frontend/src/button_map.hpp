// The player's button map (the pad editor): which gamepad button and which key each of the DS's 12 buttons is.
// Kept in settings.ini (pad_map, key_map); the same map drives the gamepad on PC and Android (both read it through
// SDL), the keyboard on PC. Plain data and logic, no SDL calls (tests/test_button_map.cpp): pad buttons are SDL's
// SDL_GamepadButton values, keys SDL's scancodes (main.cpp checks the numbers match SDL's).
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace ntr {

constexpr int kDsButtons = 12;
// The DS's buttons in the map's order, their names and their bits (ntr::Key).
enum DsButton { kDsA, kDsB, kDsX, kDsY, kDsL, kDsR, kDsStart, kDsSelect, kDsUp, kDsDown, kDsLeft, kDsRight };
extern const char* const kDsButtonNames[kDsButtons];
uint32_t ds_bit(int ds);

// Gamepad buttons, by position (SDL_GamepadButton's values, but for the two triggers and the back paddles after them).
enum PadButton {
    kPadNone = -1, kPadSouth = 0, kPadEast = 1, kPadWest = 2, kPadNorth = 3, kPadBack = 4, kPadGuide = 5,
    kPadStart = 6, kPadLeftStick = 7, kPadRightStick = 8, kPadLeftShoulder = 9, kPadRightShoulder = 10,
    kPadUp = 11, kPadDown = 12, kPadLeft = 13, kPadRight = 14, kPadLeftTrigger = 15, kPadRightTrigger = 16,
    kPadPaddle1 = 17, kPadPaddle2 = 18, kPadPaddle3 = 19, kPadPaddle4 = 20,  // (right 1, left 1, right 2, left 2)
    kPadCount = 21
};
// LT and RT have no SDL button: 15 is Share there, 16 to 19 are the back paddles. An SDL_GamepadButton as a PadButton
// (Share and the ones after the paddles: none), and back (-1: none).
constexpr int pad_of_sdl(int button) {
    return button >= 0 && button <= kPadRight ? button : button >= 16 && button <= 19 ? button + 1 : kPadNone;
}
constexpr int sdl_of_pad(int pad) {
    return pad >= 0 && pad <= kPadRight ? pad : pad >= kPadPaddle1 && pad <= kPadPaddle4 ? pad - 1 : -1;
}
constexpr bool pad_is_paddle(int pad) { return pad >= kPadPaddle1 && pad <= kPadPaddle4; }
constexpr bool pad_is_trigger(int pad) { return pad == kPadLeftTrigger || pad == kPadRightTrigger; }
// Kept for another use, never bound: the guide button (the system's).
bool pad_reserved(int pad);
// A pad button's name in the settings file ("south", "lb", "up"...) and as shown to the player ("Bottom (A on Xbox)").
const char* pad_id(int pad);
int pad_from_id(const std::string& id);
const char* pad_label(int pad);
const char* pad_short(int pad);  // ("Right", "LB", "D-Up": the menu's list of bindings)

// The controller's buttons in the pad editor: the DS's 12, then the port's own.
enum PadSlot { kSlotSwap = kDsButtons, kSlotBlow, kSlotCursor, kPadSlots };
extern const char* const kPadSlotNames[kPadSlots];

struct ButtonMap {
    std::array<int, kDsButtons> pad{};   // a PadButton, or kPadNone
    int swap_pad = kPadLeftStick;        // swaps the screen shown (held: the minimap); never a trigger
    int blow_pad = kPadRightStick;       // blows (with the one above: a shout); never a trigger
    int cursor_pad = kPadNone;           // shows or hides the mouse cursor (mouse_cursor.hpp; PC); never a trigger
    std::array<int, kDsButtons> key{};   // a scancode, or 0
    int select_key2 = 0;                 // a second key for Select (Backspace by default), dropped when Select is rebound
    int blow_key = 16;                   // mic blow key (SDL_SCANCODE_M by default)
    int lid_key = 6;                     // DS lid close key (SDL_SCANCODE_C by default)
    int cursor_key = 0;                  // shows or hides the mouse cursor (none by default)
    int zelda_key = 21;                  // Spirit Tracks: the Phantom Zelda key (SDL_SCANCODE_R by default; st_zelda.hpp)

    bool operator==(const ButtonMap&) const = default;
};

// The default: by position, as on a Nintendo pad (the DS's A is the right face button). Keyboard: arrows, X = A,
// Z = B, S = X, A = Y, Q = L, W = R, Enter = Start, Right Shift or Backspace = Select.
ButtonMap default_button_map();
// By label, as printed on an Xbox-style pad (the DS's A is the bottom face button); the keyboard as the default.
ButtonMap xbox_button_map();      // = the default
ButtonMap nintendo_button_map();  // by position, as on a Nintendo pad (the DS's A is the right face button)
enum class PadLayout { Nintendo, Xbox, Custom };
PadLayout pad_layout(const ButtonMap& m);
void apply_pad_layout(ButtonMap& m, PadLayout layout);  // (the controller's buttons alone; Custom changes nothing)
enum class KeyLayout { Default, Wasd, Custom };
KeyLayout key_layout(const ButtonMap& m);
void apply_default_keys(ButtonMap& m);
void apply_wasd_keys(ButtonMap& m);

// Binds a DS button (bind_pad: any PadSlot); another one that had it gets this one's old pad button or key (a swap), so
// nothing is lost - but for a trigger, which the port's own cannot be: that one is left with none. False (no
// change) for a reserved pad button, a trigger for one of those, or an out-of-range button; and for the mouse cursor's,
// while it has none to give back, a button the menus need (A, B, Start, the D-pad). The mouse cursor's own button or key
// given again takes it away (it has none at first).
bool bind_pad(ButtonMap& m, int slot, int pad);
int slot_pad(const ButtonMap& m, int slot);  // (the PadButton a PadSlot is)
bool bind_key(ButtonMap& m, int ds, int scancode);
bool bind_extra_key(int& slot, ButtonMap& m, int scancode);

// The DS buttons a pad button / a key presses (0: none).
uint32_t pad_bits(const ButtonMap& m, int pad);
uint32_t key_bits(const ButtonMap& m, int scancode);
// The DS button a pad button is (-1: none): the menu follows the map (the DS's A chooses, B goes back).
int ds_of_pad(const ButtonMap& m, int pad);
int slot_of_pad(const ButtonMap& m, int pad);  // (the PadSlot, -1: none)

// settings.ini: "pad_map=east,south,north,west,lb,rb,start,back,up,down,left,right" (DS A, B, X, Y, L, R, Start,
// Select, Up, Down, Left, Right; "none" unbound; then the screen swap and the blow, written when they are not L3 and
// R3; the mouse cursor's has a line of its own, cursor_pad), "key_map=27,29,..." (scancodes, a second Select key after a +).
// Parsing starts from the default, so a missing or bad entry keeps the default for that button.
std::string pad_map_string(const ButtonMap& m);
std::string key_map_string(const ButtonMap& m);
void parse_pad_map(const std::string& s, ButtonMap& m);
void parse_key_map(const std::string& s, ButtonMap& m);
// "cursor_pad=paddle1", "cursor_key=59": the mouse cursor's, read after the maps (one a DS button has is not taken).
void parse_cursor_pad(const std::string& s, ButtonMap& m);
void parse_cursor_key(const std::string& s, ButtonMap& m);

}  // namespace ntr
