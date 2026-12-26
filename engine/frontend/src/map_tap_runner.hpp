// A puzzle solved by tapping a few places on the touch screen (a map's torches), tapped for the player: one place after
// the other, each a clean touch with the stylus up before and after, until the game has them all. What the puzzle is,
// where its places are and which the game already has come from the game's own profile each frame (Phantom Hourglass:
// ph_torch_map.hpp); nothing here knows a game. Plain logic (engine/tests/test_map_tap_runner.cpp). Game thread only.
#pragma once

#include <cstddef>
#include <cstdint>

#include "touch_seq.hpp"

namespace ntr {

struct MapTapTarget {
    int x = 0, y = 0;     // the middle of the place, DS pixels
    bool done = false;    // the game has it
};

struct MapTapPuzzle {
    static constexpr size_t kMax = 8;
    bool open = false;    // the game takes taps on it now
    bool text = false;    // its words are up instead, before the taps or after them: a tap turns the page
    MapTapTarget targets[kMax];
    size_t count = 0;     // of them
    int taken = 0;        // taps the game has counted, wrong ones too: at `count` it judges them, and takes no more
};

// Frames (the DS's 60 a second; both games' logic runs every second one).
struct MapTapTiming {
    int settle = 40;  // the open puzzle left in peace first
    int hold = 6;     // the stylus down
    int gap = 26;     // and up after a tap: the mark and its chime
    int read = 150;   // its words left up this long, to be read; and again before each further tap
    int page_x = 128, page_y = 163;  // where the page is turned: on the words' box
};

class MapTapRunner {
public:
    explicit MapTapRunner(MapTapTiming t = {}) : t_(t) {}

    // Once a frame. `allowed` false (the setting off, or a finger or the mouse on it): the stylus goes up at once, and it
    // starts again from the settling when allowed. A tap the game did not take is tapped again.
    TouchPoint step(const MapTapPuzzle& p, bool allowed) {
        if (allowed && p.text) {
            frame_ = -t_.settle;
            if (++text_ > t_.read + t_.hold) text_ = 0;
            return text_ > t_.read ? TouchPoint{true, t_.page_x, t_.page_y} : TouchPoint{};
        }
        text_ = 0;
        if (!p.open || !allowed) return reset(), TouchPoint{};
        if (frame_ < 0) return frame_++, TouchPoint{};
        if (frame_ == 0) {  // the next place
            if (p.taken >= int(p.count)) return {};
            size_t i = 0;
            while (i < p.count && p.targets[i].done) i++;
            if (i == p.count) return {};
            x_ = p.targets[i].x, y_ = p.targets[i].y;
        }
        const bool down = frame_ < t_.hold;
        if (++frame_ >= t_.hold + t_.gap) frame_ = 0;
        return down ? TouchPoint{true, x_, y_} : TouchPoint{};
    }
    void reset() { frame_ = -t_.settle, text_ = 0; }

private:
    MapTapTiming t_;
    int frame_ = -t_.settle;  // below 0: settling; else of this tap
    int x_ = 0, y_ = 0;
    int text_ = 0;            // frames the words have been up
};

}  // namespace ntr
