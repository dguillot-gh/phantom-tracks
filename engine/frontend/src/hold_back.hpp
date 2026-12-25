#pragma once
// The buttons down as a menu closes, kept from the game until they are let go: the press that closed the menu is the
// menu's alone. The window's loop marks a press first and its button as held a moment later, so a menu that closes in
// between leaves neither held yet: such a button is waited for a few frames before it counts as let go. (It used to
// count at once, and the press came back as a new one: Enter closed the Adventure menu and opened it again.)

#include <cstdint>

namespace ntr {

class HoldBack {
public:
    static constexpr int kWait = 6;  // frames a button may take to read as held

    void add(uint32_t buttons) { mask_ |= buttons, seen_ &= ~buttons, wait_ = kWait; }
    void set(uint32_t buttons) { mask_ = 0, add(buttons); }

    // Once a frame: takes them out of the game's buttons, and forgets the ones let go.
    void step(uint32_t& held, uint32_t& pressed) {
        seen_ |= held & mask_;
        if (wait_ > 0) wait_--;
        const uint32_t now = mask_;
        mask_ &= held | (wait_ > 0 ? ~seen_ : 0u);
        held &= ~now, pressed &= ~now;
    }
    uint32_t mask() const { return mask_; }

private:
    uint32_t mask_ = 0, seen_ = 0;
    int wait_ = 0;
};

}  // namespace ntr
