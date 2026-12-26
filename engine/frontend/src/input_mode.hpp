// What the player is doing this frame (InputMode), and when the controller's pointer (pointer.hpp) may come up for it:
// the Virtual stylus setting. One decision for both games. Plain logic, no SDL (engine/tests/test_input_mode.cpp).
//
// Only the controller's pointer follows the setting. A finger is always the stylus, and so is the mouse, but where the
// item aiming (item_aim.hpp) or the vehicle's cannon (cannon_aim.hpp) takes it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

namespace ntr {

enum class InputMode : uint8_t {
    Field,        // on foot, Link free (or holding a block, or aiming an item its own way)
    Dialogue,     // a conversation, or its choices, played with the buttons
    Shop,         // the shop selector is up
    MenuBar,      // a menu bar is open that the selector plays
    OverlayMenu,  // the port's own menu over the game (the adventure menu)
    SaveScreen,   // the port's own save question, while it is up
    MapChart,     // the sea chart, the rail map, a land map: drawn on
    Vehicle,      // the ship or the train driven with its own buttons
    Minigame,     // the temple's floor picker, the salvage arm
    SpiritFlute,  // ST: the pipes, slid and blown with the pointer up
    Cutscene,     // a scene: nothing to touch
    Unmapped      // any other screen: only the stylus works it
};

enum class VirtualStylusMode : uint8_t {
    Off = 0,       // the controller's pointer never comes up
    Fallback = 1,  // only where the controller has no other way to do it
    Always = 2,    // as before the setting: also wherever the right stick asks for it
};

inline const char* input_mode_name(InputMode m) {
    switch (m) {
        case InputMode::Field: return "Field";
        case InputMode::Dialogue: return "Dialogue";
        case InputMode::Shop: return "Shop";
        case InputMode::MenuBar: return "MenuBar";
        case InputMode::OverlayMenu: return "OverlayMenu";
        case InputMode::SaveScreen: return "SaveScreen";
        case InputMode::MapChart: return "MapChart";
        case InputMode::Vehicle: return "Vehicle";
        case InputMode::Minigame: return "Minigame";
        case InputMode::SpiritFlute: return "SpiritFlute";
        case InputMode::Cutscene: return "Cutscene";
        case InputMode::Unmapped: return "Unmapped";
    }
    return "Unmapped";
}

inline VirtualStylusMode virtual_stylus_mode(int v) { return VirtualStylusMode(std::clamp(v, 0, 2)); }

inline const char* virtual_stylus_mode_name(VirtualStylusMode v) {
    switch (v) {
        case VirtualStylusMode::Off: return "Off";
        case VirtualStylusMode::Fallback: return "Fallback";
        case VirtualStylusMode::Always: return "Always";
    }
    return "Fallback";
}

// Whether buttons play what the game wants touched: a conversation's answers, a shop's wares, the menu bars, a held
// block. `controls`: the Input mode setting (0 Auto, 1 Controller, 2 Touch). In Auto a keyboard's do as well as a
// controller's; without either (a phone) the screen is touched.
inline bool buttons_play(int controls, bool pad, bool keyboard) {
    return controls == 1 || (controls == 0 && (pad || keyboard));
}

// What the game's host sees this frame.
struct InputModeSignals {
    bool main_menu = false;      // the title or the file select: whatever else seems on, the touch screen is played
    bool overlay_menu = false;
    bool save_screen = false;
    bool cutscene = false;
    bool spirit_flute = false;
    bool minigame = false;
    bool shop = false;
    bool dialogue = false;       // (only when the buttons play it: Choices with D-pad on)
    bool menu_bar = false;
    bool map_chart = false;
    bool vehicle = false;        // (only when its buttons and cannon work: not on a release that cannot be read)
    bool link_free = false;
    bool at_block = false;       // holding a block or a lever, worked by the stick
    bool item_aiming = false;    // an item held ready, aimed its own way
    bool item_unmapped = false;  // an item held ready that only the stylus aims
};

inline InputMode classify_input_mode(const InputModeSignals& s) {
    if (s.overlay_menu) return InputMode::OverlayMenu;
    if (s.save_screen) return InputMode::SaveScreen;
    if (s.main_menu) return InputMode::Unmapped;
    if (s.cutscene) return InputMode::Cutscene;
    if (s.spirit_flute) return InputMode::SpiritFlute;
    if (s.minigame) return InputMode::Minigame;
    if (s.shop) return InputMode::Shop;
    if (s.dialogue) return InputMode::Dialogue;
    if (s.menu_bar) return InputMode::MenuBar;
    if (s.map_chart) return InputMode::MapChart;
    if (s.vehicle) return InputMode::Vehicle;
    if (s.item_unmapped) return InputMode::Unmapped;
    if (s.link_free || s.at_block || s.item_aiming) return InputMode::Field;
    return InputMode::Unmapped;
}

struct PointerPolicy {
    bool allow_auto = false;    // the pointer may come up by itself
    bool allow_summon = false;  // the right stick may bring it up
};

// `field_needs_stylus`: on foot, something is still out of the buttons' reach (field_needs_stylus below).
inline PointerPolicy pointer_policy(InputMode mode, VirtualStylusMode setting, bool field_needs_stylus = false) {
    if (setting == VirtualStylusMode::Off) return {false, false};
    if (setting == VirtualStylusMode::Always) return {true, true};
    switch (mode) {
        case InputMode::Unmapped:
        case InputMode::MapChart:     // (the route and the notes are drawn)
        case InputMode::Minigame:
        case InputMode::SpiritFlute:
            return {true, true};
        case InputMode::Field:
        case InputMode::Shop:         // (its menu bar, beside the counter)
        case InputMode::MenuBar:      // (the right stick takes the bar from the selector: MenuYield)
            return {false, field_needs_stylus};
        default:
            return {false, false};
    }
}

// On foot the buttons do it all only with Button actions on (off, or on a patched ROM, Link's items and the like may
// need a touch) and Choices with D-pad on, whose selector plays the menu bars.
inline bool field_needs_stylus(bool button_actions, bool choices_with_dpad) {
    return !button_actions || !choices_with_dpad;
}

// The controller's pointer this frame: Pointer::Input's needed and can_summon (pointer.hpp).
struct PointerGate {
    bool pointer_on = false;    // the Controls setting and a controller: the pointer in use at all
    bool scene = false;         // a cutscene, or a conversation the buttons play
    bool settled = false;       // Link held a moment with no scene
    bool live = false;          // the player's own input (not a script's)
    bool right_stick_taken = false;  // the right stick is the item's or the vehicle's camera
    bool field_needs_stylus = false;
};

struct PointerWant {
    bool needed = false, can_summon = false;
    bool back_only = false;  // the setting keeps it away from a screen that needs it: B still taps the back arrow
};

inline PointerWant pointer_want(const InputModeSignals& s, const PointerGate& g, VirtualStylusMode setting) {
    const PointerPolicy p = pointer_policy(classify_input_mode(s), setting, g.field_needs_stylus);
    const bool held = !s.link_free && !s.at_block && !s.vehicle && !s.menu_bar && g.settled;
    PointerWant w;
    w.needed = g.pointer_on && p.allow_auto && (s.main_menu || (!g.scene && (held || s.item_unmapped)));
    w.can_summon = g.pointer_on && p.allow_summon && g.live && !g.right_stick_taken;
    if (setting == VirtualStylusMode::Off && !s.main_menu && !s.item_unmapped)  // (no arrow there)
        w.back_only = pointer_want(s, g, VirtualStylusMode::Fallback).needed;
    return w;
}

// The same with no controller (the pointer not in use): the keyboard alone. On the Collection's pages, which only a touch
// works, and at Game Over, the pointer waits for the keyboard too - it is drawn once a direction is pressed (Pointer::visible), so a mouse
// player never sees it - unless Virtual stylus is Off. Elsewhere B alone taps the back arrow.
// `buttons`: they play here (buttons_play: not on a phone, nor with Input mode Touch); `arrow`: the screen has a back arrow; `collection`: it is one of
// the Collection's, or Game Over.
inline PointerWant keyboard_want(PointerWant w, bool pointer_on, bool buttons, VirtualStylusMode setting, bool arrow,
                                 bool collection) {
    if (pointer_on) return w;
    if (collection && buttons && setting != VirtualStylusMode::Off) w.needed = true, w.back_only = false;
    else w.back_only = w.back_only || arrow;
    return w;
}

// The log's line for a B or map press while one of the game's own screens fills the touch screen: what it was taken for,
// so that a player's log.txt shows why a controller is stuck there. One line a press, always on.
struct ScreenPress {
    bool b = false, map = false;  // which was pressed
    int screen = 0;               // the game's number for the touch screen's mode
    bool link_free = false, pad = false, pointer = false;  // Link may move; a controller is seen; the pointer is shown
    int controls = 0, stylus = 0;  // the Controls setting (0 Auto, 1 Controller, 2 Touch) and Virtual stylus
    bool finger = false;          // the player's own finger or mouse button is down
    bool tap = false;             // the press became a tap at (x, y)
    int x = 0, y = 0;
};

inline std::string screen_press_line(const ScreenPress& p) {
    std::string s = std::string("screen: ") + (p.b ? "B" : "the map button") + " on touch screen " + std::to_string(p.screen);
    s += p.tap ? ": tap at " + std::to_string(p.x) + "," + std::to_string(p.y)
         : p.finger ? ": not used, a finger or the mouse is down"
                    : ": left to the game";
    s += std::string(" (controller ") + (p.pad ? "seen" : "not seen") + ", Controls " +
         (p.controls == 1 ? "Controller" : p.controls == 2 ? "Touch" : "Auto") + ", Virtual stylus " + std::to_string(p.stylus) +
         ", pointer " + (p.pointer ? "shown" : "hidden") + ", Link " + (p.link_free ? "free" : "held") + ")";
    return s;
}

}  // namespace ntr
