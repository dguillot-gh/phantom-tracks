// A pressed while the stick walks Link (Button actions, both games): what the action prompt names is done, not a roll.
//
// On the DS a tap commits Link: he walks to the thing and acts, until the stylus touches again. A stick still pushed is
// that touch, so the game would drop the walk at once. So the stick waits: he stands a moment (a tap at a run is lost,
// and the camera still trails him), the tap is aimed where the thing is then, and the stick has him back when it is let
// go, turned well away, another button is pressed, the thing is done, or after a while whatever happens.
//
// The rule is LinkFarore's (PH-PC-Recomp and ST-PC-Recomp, act_tap); turning away to take him back is ours.
//
// Pure: no game memory (engine/tests/test_act_commit.cpp). Frames are the frontend's.
#pragma once

#include <cmath>
#include <cstdint>

namespace ntr {

class ActCommit {
public:
    static constexpr int kStand = 8;     // frames he stands before the tap, when the stick walked him just before
    static constexpr int kWalked = 6;    // ... in the last frames
    static constexpr int kWait = 90;     // the longest the stick waits after the tap
    static constexpr int kGone = 10;     // Link not the player's for this many frames: a message, a scene
    static constexpr float kAway = -0.17f;  // the stick turned more than 100 degrees from where it was

    // The stick or the D-pad walked Link on this frame.
    void walked(uint64_t frame) { walked_ = frame, has_walked_ = true; }
    // A pressed for something, with the stick this way (screen, y down).
    void begin(uint64_t frame, float x, float y) {
        on_ = true, tapped_ = false, seen_ = frame, x_ = x, y_ = y;
        tap_at_ = frame + (has_walked_ && frame - walked_ <= uint64_t(kWalked) ? uint64_t(kStand) : 0);
    }
    bool on() const { return on_; }  // the stick waits
    bool tap_due(uint64_t frame) const { return on_ && !tapped_ && frame >= tap_at_; }
    void tapped(uint64_t frame) { tapped_ = true, tap_at_ = frame; }
    // Link's own control ran on this frame (it does not in a message or a scene).
    void seen(uint64_t frame) { seen_ = frame; }
    void end() { on_ = false; }
    // Once a frame, with the stick as it is (0 0: let go). `other`: another action's button went down.
    void step(uint64_t frame, float x, float y, bool other) {
        if (!on_) return;
        const float m = std::hypot(x, y), was = std::hypot(x_, y_);
        const bool let_go = m <= 0.2f;
        if (other || frame - seen_ > uint64_t(kGone)) return end();
        if (!let_go && was > 0 && (x * x_ + y * y_) / (m * was) < kAway) return end();
        if (tapped_ && (let_go || frame - tap_at_ > uint64_t(kWait))) end();  // (let go before the tap: it still comes)
    }

private:
    bool on_ = false, tapped_ = false, has_walked_ = false;
    uint64_t walked_ = 0, tap_at_ = 0, seen_ = 0;
    float x_ = 0, y_ = 0;
};

}  // namespace ntr
