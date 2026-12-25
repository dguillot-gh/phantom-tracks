// Select + Start on a controller opens or closes the port's menu, and the game gets neither. Whichever goes down first waits
// here until the other can no longer be coming, or the game would open its own menu under ours.
// (No SDL: engine/tests/test_menu_chord.cpp.)
#pragma once

#include <cstdint>

namespace ntr {

// Select waits until it is let go (a tap then), or until the D-pad is used with it (the game's Select + D-pad).
// Start waits until it is let go (a tap then), or for kStartWait ms.
class MenuChord {
public:
    static constexpr uint32_t kSelect = 1u << 2, kStart = 1u << 3, kBoth = kSelect | kStart, kDpad = 0xF0;  // (the DS's bits)
    static constexpr uint64_t kStartWait = 250;  // milliseconds
    struct Out {
        uint32_t held = 0;     // of the two, what the game has held now
        uint32_t pressed = 0;  // ...and what it has pressed: once a press
    };
    // A button going down (an event): one let go again before the next update() still counts, a direction with Select too.
    void press(uint32_t bits) { latch_ |= bits & (kBoth | kDpad); }
    // Once a frame, `now` in milliseconds.
    // `pad`: the controllers' buttons held; `taken`: those that are the menu's; `start_now`: Start does not wait here
    // (StartHold, start_hold.hpp, has its own wait for it).
    Out update(uint32_t pad, uint32_t taken, bool start_now, uint64_t now) {
        Out out;
        const uint32_t down = pad & kBoth, seen = down | (latch_ & kBoth), fresh = seen & ~was_;
        const bool dpad = ((pad | latch_) & kDpad) != 0;
        latch_ = 0, was_ = down;
        if (fresh & kStart) since_ = now;
        wait_ |= fresh;
        if (seen == kBoth) wait_ = 0, passed_ = 0;  // the two together: neither, until pressed anew
        wait_ &= ~taken, passed_ &= ~taken;
        if ((wait_ & kSelect) && dpad) pass(kSelect), out.held = kSelect;  // (let go already: held this once, no tap)
        out.pressed = wait_ & ~down;  // let go alone: a tap
        wait_ &= down;
        if ((wait_ & kStart) && (start_now || now - since_ >= kStartWait)) pass(kStart), out.pressed |= kStart;
        passed_ &= down;
        out.held |= passed_;
        return out;
    }

private:
    void pass(uint32_t bit) { wait_ &= ~bit, passed_ |= bit; }
    uint32_t latch_ = 0, was_ = 0, wait_ = 0, passed_ = 0;
    uint64_t since_ = 0;
};

}  // namespace ntr
