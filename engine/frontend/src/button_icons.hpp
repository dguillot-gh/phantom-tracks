// The buttons and keys as icons (the "Button icons" setting, both games): what "Button names in text", the action
// prompt, the key hints and the menu's footer show in place of a button's name. Off, or for a control with no icon
// here (Page Up, the numpad...), they write the name as before.
//
// An icon is a character of its own (kFirst on, in Unicode's private use area), so it goes wherever a name goes: in a
// string, in the game's rewritten messages. The text drawing (gl_present.cpp, ui_text.cpp, <game>_text.cpp) takes
// these characters from the icon font instead of the text's. The font holds only the icons used, from Kenney's Input
// Prompts pack (CC0), made by engine/tools/make_button_icons.py in the order of the codes here.
//
// Plain data and logic, no SDL (tests/test_button_icons.cpp): pad buttons are ntr::PadButton, keys SDL's scancodes.
#pragma once

#include <cstdint>
#include <string>

struct stbtt_fontinfo;

namespace ntr::icons {

constexpr uint32_t kFirst = 0xF200;
// A family's icons, in this order.
enum PadIcon {
    kFaceA, kFaceB, kFaceX, kFaceY, kShoulderL, kShoulderR, kStart, kSelect, kStickClick, kStick, kDpad, kDpadUp,
    kDpadDown, kDpadLeft, kDpadRight, kPadIcons
};
enum class Family { Xbox, PlayStation, Nintendo };
constexpr uint32_t kKeys = kFirst + 3 * kPadIcons;  // A-Z, 1-9, 0, F1-F12, then button_icons.cpp's kOtherKeys
constexpr uint32_t kLetters = 26, kDigits = 10, kFunctionKeys = 12, kOtherKeyCount = 22;
constexpr uint32_t kLast = kKeys + kLetters + kDigits + kFunctionKeys + kOtherKeyCount - 1;

constexpr bool is_icon(uint32_t codepoint) { return codepoint >= kFirst && codepoint <= kLast; }
// The text is an icon, or begins with one.
bool starts_with_icon(const std::string& s);

// Each gives the icon as text (UTF-8), or "" when there is none: write the name then.
std::string pad_icon(Family family, PadIcon icon);
// A pad button. `face`: for a face button, the letter or shape printed on it (SDL_GamepadButtonLabel: 1 A, 2 B, 3 X,
// 4 Y, 5 Cross, 6 Circle, 7 Square, 8 Triangle; 0 not known).
std::string button_icon(Family family, int pad_button, int face);
// One of the phone's on-screen DS buttons (ntr::DsButton).
std::string ds_button_icon(int ds);
std::string key_icon(int scancode);
// A pad button's name without an icon, the shoulders and triggers as the controller has them (LB, L1, L; LT, L2, ZL).
std::string shoulder_name(Family family, int pad_button);
// The minimap's edit mode, its controls in a line (minimap_draw.hpp): a controller's, given its icons for moving (the
// stick), L, R, A, B and Y as bound ("" for one: its DS name), or with `pad` false the keyboard's keys. `use_icons`:
// the setting.
struct PlaceIcons {
    std::string move, l, r, a, b, y;
};
std::string place_hint(bool pad, bool use_icons, const PlaceIcons& icons = {});
// A key in a short notice: "Minimap on (F6)", its icon without the brackets.
std::string key_note(int scancode, const char* name, bool use_icons);
// The name for the game's messages: a space after each icon. The game steps past a character its font lacks by its
// replacement character's width, too little for an icon; the space is the rest (<game>_text.cpp centres it in both).
std::string spaced(const std::string& name);

// ---- drawing ----

// The icon font (nullptr: it could not be read).
const stbtt_fontinfo* font();
// An icon is this many times as tall as the capitals beside it, its middle at theirs.
constexpr float kTimesCapital = 1.42f;
// How far the text after it begins, in pixels, for capitals `cap` pixels high.
float advance(uint32_t codepoint, float cap);
// Its picture for capitals `cap` pixels high, as stbtt_GetCodepointBitmap gives a letter's (free it the same way):
// `yoff` is its top from the text's baseline.
unsigned char* bitmap(uint32_t codepoint, float cap, int* w, int* h, int* xoff, int* yoff);

// Text in the 8x8 font (GlPresenter::text): a letter is one cell wide, an icon this many.
constexpr float kCells = 1.75f;
float cells(const std::string& s);

}  // namespace ntr::icons
