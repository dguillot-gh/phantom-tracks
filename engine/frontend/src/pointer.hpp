// The controller's pointer on the touch screen: a stylus for controller players, the same in every game (each game's
// actions::Pointer is this one). Plain logic, no SDL (games/<game>/tests/test_actions.cpp).
//
// It comes up by itself where the touch screen must be played and Link cannot move (the game's screens, a
// conversation's choices, the map; an item held ready), on any ROM, clean or patched, with or without Button actions.
// The right stick also brings it up anywhere (it goes again after a while unused, with B, or as the left stick walks
// Link), so anything on the touch screen can be tapped. The stick, the right stick or the D-pad moves it; A touches there (held: drags, e.g.
// drawing on the map); B touches the screen's back arrow. While it is up the game does not also see those buttons
// (kKeys: the game's main loop takes them away), so a tap is never an A press too.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ntr/runtime.hpp"

namespace ntr {

class Pointer {
public:
    struct Touch {
        bool on = false;     // the touch screen is touched this frame
        bool is_ds = false;  // coordinates are already DS pixels (else wide-view pixels: -wide_extra..255+wide_extra)
        int x = 0, y = 0;
    };
    static constexpr int kBackX = 16, kBackY = 180;  // the back arrow, in the bottom left corner of the game's screens
    // One frame's input.
    struct Input {
        bool needed = false;        // the touch screen must be played now (Link cannot move, or an item is held)
        bool back_only = false;     // it would be needed, but the player has it off (Virtual stylus Off): it stays away,
                                    // and B still taps the back arrow, so a controller always leaves a screen
        bool can_summon = true;     // the right stick may bring it up now (not in a cutscene, nor where it is the
                                    // vehicle's camera)
        uint32_t held = 0, pressed = 0;     // the player's DS buttons
        float stick_x = 0, stick_y = 0;     // the stick, -1..1 (y down; 0 if none)
        float right_x = 0, right_y = 0;     // the right stick (0 where it is not the pointer's)
        bool walks = false;         // the stick walks Link now: brought up on demand, the pointer goes as it is pushed
        bool item = false;          // an item is held: B is the item's then, not the back arrow
        bool draw = false;          // a page drawn or written on: A is the pen, and draws only once it was let go since
                                    // the page took the pen (the A that opened the page would leave a dot there)
        bool draw_ready = true;     // ... it takes the pen now (false: still coming up)
        bool no_back = false;       // the page has no back arrow: B touches nothing
        bool unseen = false;        // the title and its film: not drawn until a direction is pushed (A touches all the same)
        int back_x = kBackX, back_y = kBackY;  // where B touches, if not on that arrow
        int wide_extra = 0;         // widescreen pixels each side of the touch screen (the pointer may go there)
    };

    static constexpr uint32_t kDpad = KeyUp | KeyDown | KeyLeft | KeyRight;
    static constexpr uint32_t kKeys = kDpad | KeyA | KeyB;  // the pointer's buttons: the game must not see them too
    static constexpr int kBackFrames = 4;            // how long B touches it
    static constexpr int kSummonIdleFrames = 150;    // brought up by the right stick: gone after 2.5 s unused
    static constexpr float kDead = 0.2f;              // a stick pushed less than this is at rest
    static constexpr float kWalk = 0.3f;              // Link's stick pushed this far puts a pointer on demand away

    // The Pointer speed setting: 0 Slow, 1 Normal, 2 Fast.
    void set_speed(int speed) { speed_ = std::clamp(speed, 0, 2); }
    int speed() const { return speed_; }

    Touch step(const Input& in) {
        Touch t;
        const bool right = std::hypot(in.right_x, in.right_y) > kDead + 0.1f;
        if (in.unseen != unseen_was_) unmoved_ = unseen_was_ = in.unseen;
        if (((in.held | in.pressed) & kDpad) || right || std::hypot(in.stick_x, in.stick_y) > kDead) unmoved_ = false;
        // Link's stick is pushed: the pointer brought up on demand (the right stick touched by accident) is not in his
        // way, and does not come up while he walks. Not while A is held: that is a line being drawn, the stick helps.
        const bool walk = in.walks && !in.needed && !(in.held & KeyA) && std::hypot(in.stick_x, in.stick_y) > kWalk;
        if (!in.can_summon || walk) summoned_ = false;
        else if (right && !in.needed && !summoned_) summoned_ = true, idle_ = 0;
        if (!in.draw || !draw_was_ || !in.draw_ready) pen_free_ = !in.draw;
        if (in.draw && in.draw_ready && !((in.held | in.pressed) & KeyA)) pen_free_ = true;
        if (in.draw && !draw_was_) back_frames_ = 0;  // (nor B's touch on the screen before)
        draw_was_ = in.draw;
        if (!in.needed && !summoned_) {
            shown_ = false, used_ = false, dpad_frames_ = 0;
            if (!in.back_only) back_frames_ = 0;
            else if ((in.pressed & KeyB) && !in.item) back(in);
            if (back_frames_ > 0) back_frames_--, t.on = true, t.is_ds = true, t.x = back_x_, t.y = back_y_;
            return t;
        }
        shown_ = true;
        const float sx = in.stick_x + in.right_x, sy = in.stick_y + in.right_y;
        const float m = std::hypot(sx, sy);
        const bool stick = m > kDead;
        // (a press counts too: a quick tap is down and up within one frame)
        const bool input = ((in.held | in.pressed) & (kDpad | KeyA)) || (in.pressed & KeyB) || stick;
        if (input) used_ = true, idle_ = 0;
        else idle_++;
        // On demand (the right stick brought it up where it is not needed): B puts it away, as does a while unused.
        if (summoned_ && !in.needed) {
            if ((in.pressed & KeyB) || idle_ >= kSummonIdleFrames) {
                summoned_ = false, shown_ = false, used_ = false, dpad_frames_ = 0, back_frames_ = 0;
                return t;
            }
        }
        if (in.needed) summoned_ = false;  // (now it is up by itself: it stays as long as it is needed)
        // The D-pad: 1.5 pixels a frame, up to 4 when held a while; the stick: as far as it is pushed, up to 5.
        // (Slow: 60 %, Fast: 160 %.)
        const float mult = speed_ == 0 ? 0.6f : speed_ == 2 ? 1.6f : 1.0f;
        float dx = 0, dy = 0;
        if ((in.held & kDpad) && !stick) {  // (a stick pushed may also read as the D-pad: it alone moves it then)
            const float speed = std::min(4.0f, 1.5f + float(dpad_frames_++) * 0.08f) * mult;
            if (in.held & KeyLeft) dx -= speed;
            if (in.held & KeyRight) dx += speed;
            if (in.held & KeyUp) dy -= speed;
            if (in.held & KeyDown) dy += speed;
        } else {
            dpad_frames_ = 0;
        }
        if (stick) {
            const float mm = std::min(m, 1.0f);
            const float speed = 5.0f * (mm - kDead) / (1.0f - kDead) * mult;
            dx += sx / m * speed, dy += sy / m * speed;
        }
        const float margin = float(std::max(0, in.wide_extra));
        x_ = std::clamp(x_ + dx, -margin, 255.0f + margin), y_ = std::clamp(y_ + dy, 0.0f, 191.0f);
        if ((in.pressed & KeyB) && !in.item && in.needed && !in.no_back) back(in);
        if ((in.held & KeyA) && pen_free_) {
            t.on = true, t.is_ds = false, t.x = int(std::lround(x_)), t.y = int(std::lround(y_));
        } else if (back_frames_ > 0) {
            back_frames_--;
            t.on = true, t.is_ds = true, t.x = back_x_, t.y = back_y_;
        }
        return t;
    }

    // The pointer up only while `active` (no right stick, no Pointer speed): the plain form, as before.
    Touch step(bool active, uint32_t held, uint32_t pressed, float stick_x, float stick_y, bool item = false,
               int wide_extra = 0) {
        Input in;
        in.needed = active, in.can_summon = false, in.held = held, in.pressed = pressed;
        in.stick_x = stick_x, in.stick_y = stick_y, in.item = item, in.wide_extra = wide_extra;
        return step(in);
    }

    void place(float x, float y) { x_ = std::clamp(x, 0.0f, 255.0f), y_ = std::clamp(y, 0.0f, 191.0f); }
    // Taken there by a button (a map's next station): as placed, and drawn as if moved there by hand.
    void jump(float x, float y) { place(x, y), used_ = true, idle_ = 0; }
    bool shown() const { return shown_; }        // up: it takes kKeys and touches with A
    bool summoned() const { return summoned_; }  // up on demand (the right stick), not by itself
    // Drawn (and the touch screen brought up for it): a controller is connected, or the pointer's keys were used since
    // it came up (the keyboard, the phone's on-screen buttons). Touch and mouse players never see it otherwise.
    bool visible(bool controller) const { return shown_ && !unmoved_ && (controller || used_); }
    float x() const { return x_; }
    float y() const { return y_; }

private:
    void back(const Input& in) { back_frames_ = kBackFrames, back_x_ = in.back_x, back_y_ = in.back_y; }

    bool shown_ = false;
    bool used_ = false;      // moved, touched or B since it came up
    bool unseen_was_ = false, unmoved_ = false;  // Input::unseen last frame; no direction pushed since it began
    bool summoned_ = false;  // brought up by the right stick
    int idle_ = 0;           // frames without the pointer's input
    int speed_ = 1;
    float x_ = 128.0f, y_ = 96.0f;
    int dpad_frames_ = 0;  // frames the D-pad has been held (the pointer speeds up)
    bool draw_was_ = false;  // a page to draw on last frame
    bool pen_free_ = true;   // A may touch (always, but on such a page: see Input::draw)
    int back_frames_ = 0;  // frames left of B's touch on the back arrow
    int back_x_ = kBackX, back_y_ = kBackY;  // ... and where it is (as B went down: the button may go with the touch)
};

}  // namespace ntr
