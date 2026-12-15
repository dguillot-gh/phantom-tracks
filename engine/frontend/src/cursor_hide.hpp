// The mouse's cursor, away while a gamepad is played with: from its first button or stick, till the mouse is moved.
// Ported from Vizpok/phantom-hourglass-recomp (pc-improvements: frontend/src/cursor_hide.hpp).
// Header only, standard library only (engine/tests/test_cursor_hide.cpp).
#pragma once

#include <cmath>
#include <cstdint>

namespace ntr {

// Decides, frame by frame, whether the mouse cursor should be hidden; the caller shows or hides it.
class CursorHide {
public:
    static constexpr float kMoved = 6;        // so far it is moved, and not just shaken by the table
    static constexpr uint64_t kStays = 1500;  // ms it stays then, whatever the gamepad does

    // Whether a gamepad is used now, and where the mouse is. True: the cursor is hidden.
    // (x, y: screen pixels; `now`: ms. It hides only once the mouse has been still kStays ms, and shows again when moved
    // more than kMoved.)
    bool frame(bool pad, float x, float y, uint64_t now) {
        if (hidden_ && std::hypot(x - x_, y - y_) > kMoved) hidden_ = false, moved_ = now;
        if (!hidden_) {
            if (x != x_ || y != y_) moved_ = now;
            x_ = x, y_ = y;
            if (pad && now - moved_ >= kStays) hidden_ = true;
        }
        return hidden_;
    }

private:
    bool hidden_ = false;
    float x_ = 0, y_ = 0;
    uint64_t moved_ = 0;
};

}  // namespace ntr
