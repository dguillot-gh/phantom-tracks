// A controller's buttons as the button map names them (button_map.hpp's PadButton): SDL has the two triggers as axes, and
// other buttons (Share, the back paddles) at the numbers they have there. Inline: for the programs with SDL.
#pragma once

#include <SDL3/SDL.h>

#include <map>

#include "button_map.hpp"

namespace ntr {

constexpr int kTriggerDown = 16384;  // (half way)

inline bool pad_down(SDL_Gamepad* pad, int button) {
    if (!pad) return false;
    if (button == kPadLeftTrigger) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kTriggerDown;
    if (button == kPadRightTrigger) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kTriggerDown;
    return sdl_of_pad(button) >= 0 && SDL_GetGamepadButton(pad, SDL_GamepadButton(sdl_of_pad(button)));
}

// The controllers' button events with the triggers among them.
class TriggerPresses {
public:
    // A trigger pushed past half way becomes a press of its own button, a back paddle's of the number it has here; a
    // press of an SDL button with no name here none.
    void take(SDL_Event& e) {
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            const int button = pad_of_sdl(e.gbutton.button);
            if (button == kPadNone) e.type = SDL_EVENT_FIRST;
            else e.gbutton.button = Uint8(button);
        }
        if (e.type == SDL_EVENT_GAMEPAD_REMOVED) down_.erase(e.gdevice.which);
        if (e.type != SDL_EVENT_GAMEPAD_AXIS_MOTION) return;
        const bool left = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
        if (!left && e.gaxis.axis != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) return;
        const SDL_JoystickID which = e.gaxis.which;
        const int bit = left ? 1 : 2;
        int& down = down_[which];
        const bool on = e.gaxis.value > kTriggerDown, was = (down & bit) != 0;
        down = on ? down | bit : down & ~bit;
        if (!on || was) return;
        e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        e.gbutton.which = which;
        e.gbutton.button = Uint8(left ? kPadLeftTrigger : kPadRightTrigger);
        e.gbutton.down = true;
    }

private:
    std::map<SDL_JoystickID, int> down_;  // the triggers past half way: 1 LT, 2 RT
};

}  // namespace ntr
