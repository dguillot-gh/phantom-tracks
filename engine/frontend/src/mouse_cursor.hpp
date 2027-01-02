// The system's mouse cursor over the game (the Mouse cursor setting, PC and Linux): always shown, or hidden while the
// buttons play - a gyro that acts as a mouse (a Steam Deck) makes it dance over the picture all the time it aims. It is
// never away where the mouse has to point: a menu, a map, a conversation, a screen only the stylus works. The aiming
// marks the game draws stay either way. Plain logic, no SDL (engine/tests/test_mouse_cursor.cpp).
#pragma once

#include <cstdint>

#include "input_mode.hpp"

namespace ntr {

// Whether the game can be played without seeing the cursor now. `aiming`: an item or the cannon, whose own mark shows
// where; `points`: something of this moment takes the mouse as the stylus (a symbol drawn, the ship's wheel, an answer,
// Link himself with the buttons off).
inline bool cursor_not_needed(InputMode mode, bool aiming, bool points) {
    if (aiming) return true;
    return !points && (mode == InputMode::Field || mode == InputMode::Vehicle || mode == InputMode::Cutscene);
}

// Where the "Recenter mouse" button puts the pointer: the middle of the touch screen's picture where it is shown (Single:
// the whole scene), else the window's.
struct MousePoint {
    float x = 0, y = 0;
};
inline MousePoint mouse_middle(bool shown, float x, float y, float w, float h, float win_w, float win_h) {
    if (shown && w > 0 && h > 0) return {x + w * 0.5f, y + h * 0.5f};
    return {win_w * 0.5f, win_h * 0.5f};
}

class MouseCursor {
public:
    static constexpr uint64_t kPressMs = 3000;  // a press of the stylus brings it back for this long after it is let go
    static constexpr uint64_t kShowMs = 300;    // a screen that needs it has to last this long (Link is not free for a
                                                // moment in many a move)
    static constexpr uint64_t kStaleMs = 1500;  // no word from the game for this long (it waits, loads or hangs): shown
    struct Input {
        bool hide = false;        // the setting
        bool playing = false;     // the game has the keyboard and the mouse is over it, no menu open
        bool not_needed = false;  // cursor_not_needed, as the game last said...
        uint64_t said_ms = 0;     // ...and when
        bool press = false;       // a mouse button held that is the stylus's
        bool aiming = false;      // ...unless it went down while the mouse aims: a shot
        uint64_t now_ms = 0;
    };
    // One look: whether the cursor is hidden now.
    bool step(const Input& in) {
        if (!in.press) press_ = false;
        else if (!pressed_) press_ = !in.aiming;
        pressed_ = in.press;
        if (press_) shown_until_ = in.now_ms + kPressMs;
        if (!in.hide || !in.playing || in.now_ms > in.said_ms + kStaleMs || in.now_ms < shown_until_) return hidden_ = false;
        if (in.not_needed) free_ms_ = in.now_ms, hidden_ = true;
        else if (in.now_ms > free_ms_ + kShowMs) hidden_ = false;
        return hidden_;
    }
    bool hidden() const { return hidden_; }

private:
    bool hidden_ = false, pressed_ = false, press_ = false;
    uint64_t shown_until_ = 0, free_ms_ = 0;
};

}  // namespace ntr
