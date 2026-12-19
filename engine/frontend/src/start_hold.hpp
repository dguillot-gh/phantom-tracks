// Start: pressed, it is the game's; held, it opens the port's menu. The game has it when it is let go, then, not when it goes
// down (or its own pause would have opened already). (No SDL: engine/tests/test_start_hold.cpp.)
#pragma once

#include <cstdint>

namespace ntr {

// Splits the Start action in two: a tap passed on to the game (late, for kTap ms), or a hold of kHold ms for the menu.
class StartHold {
public:
    static constexpr uint64_t kHold = 1500, kTap = 110;  // milliseconds: held so long; pressed for the game so long
    struct Out {
        bool start = false;  // the game's Start is held now
        bool menu = false;   // the menu is to open
        float part = 0;      // of the time to hold it, gone
    };
    // Once a frame, `now` in milliseconds.
    // `held`: the button; `mine`: it is the game's (no menu is open).
    Out update(bool held, bool mine, uint64_t now) {
        Out out;
        if (!mine) armed_ = false, tap_ = 0;
        else if (held && !was_) armed_ = true, since_ = now;
        if (armed_ && held && now - since_ >= kHold) armed_ = false, out.menu = true;
        if (armed_ && !held) armed_ = false, tap_ = now + kTap;
        if (armed_) out.part = float(now - since_) / float(kHold);
        was_ = held;
        out.start = now < tap_;
        return out;
    }

private:
    bool was_ = false, armed_ = false;
    uint64_t since_ = 0, tap_ = 0;
};

}  // namespace ntr
