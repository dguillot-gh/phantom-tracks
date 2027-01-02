// Item aiming "One button" (both games): one of the DS's L and R, either, readies the item, aims it and uses it, as the 3D Zeldas' own
// item buttons do. Tapped: used at once at the target marked in front. Held: the item is out, Link stands, either stick (or
// the direction keys) picks a target or aims, and letting go uses it. RT (or A) uses it too and leaves the button held, so it
// can be used again. B takes a step back, and with none left puts the item away unused. With Item ready on Toggle nothing is
// held: a press aims, the next one uses.
//
// This is what happens before Targets (item_targets.hpp) and ItemAim (item_aim.hpp): it gives them a use button and an aim
// stick made from the one button and both sticks, and keeps R down for the game until the item has gone. L and R are the same
// button here (ItemButtons, below). A finger or the stylus may use the item too: letting go then only puts it away, as after RT.
// The one item button is LinkFarore's idea (NOTICE.md); written anew here. Plain logic (engine/tests/test_item_targets.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "item_aim.hpp"

namespace ntr {

class OneButton {
public:
    // How an item is used: Held - the pen is down while it is aimed and its lifting is the shot (bow, Whirlwind, the
    // boomerang's path); Press - aimed with the pen up, a tap uses it (hammer, hook, whip, shovel, sand);
    // Throw - the same, but aimed by the way the stick points (bombs).
    enum class Way : uint8_t { None, Held, Press, Throw };
    static constexpr Way way_of(AimProfile p, bool throws) {
        switch (p) {
            case AimProfile::Radial: return throws ? Way::Throw : Way::Held;
            case AimProfile::Path: return Way::Held;
            case AimProfile::Reticle:
            case AimProfile::Brush: return Way::Press;
            case AimProfile::None: break;
        }
        return Way::None;
    }

    struct In {
        bool on = false;       // the setting, with Button actions
        bool free = false;     // Link can move
        bool stop = false;     // a conversation, a scene, a vehicle: put away at once
        bool held = false, pressed = false;      // the item button (the DS's L or R, as the player has them)
        bool touch = false;    // a finger or the stylus on the picture
        bool b_held = false, b_pressed = false;
        bool use = false;      // RT, A or the mouse's left button
        bool toggle = false;   // Item ready: Toggle
        bool busy = false;     // the pen is down or a path is being drawn (ItemAim, after its last step)
        bool takes_back = false;  // B has something to take back (TargetAim::takes_back)
        bool by_hand = false;  // aimed by hand, not at a mark (TargetAim::by_hand)
        bool path = false;     // ... and what is held is a path being drawn (the boomerang)
        Way way = Way::None;   // the item in hand
    };
    struct Out {
        bool mine = false;   // the button is not the game's: hidden from it...
        bool ready = false;  // ...and R kept down for the item
        bool eat_b = false;  // B is not the game's
    };

    // Frames, seen in the game: the item is out and hears the pen; a bow drawn long enough to shoot; a tap; until it has gone,
    // counted from the pen's last touch (a boomerang leaves his hand 10 frames after its path is drawn: let go sooner, the
    // game puts it away unthrown).
    static constexpr int kReady = 6, kDraw = 14, kTap = 5, kAfter = 18, kLongest = 300;
    static constexpr int kGone = 20;   // Link not free this long (as ItemHold::kLetGo): put away
    static constexpr int kShown = 12;  // held this long, it is no tap: the line of buttons shows

    Out step(const In& in) {
        Out out;
        back_ = drop_ = false;
        if (!in.b_held) eat_b_ = false;
        if (!in.on) {
            *this = OneButton();
            return out;
        }
        if (state_ == State::LetGo) {  // (put away with the button still down: nothing until it is up)
            if (in.held) return out.mine = true, out.eat_b = eat_b_, out;
            state_ = State::Idle;
        }
        if (state_ == State::Idle) {
            if (!in.pressed || !in.free || in.stop || in.way == Way::None) return out.eat_b = eat_b_, out;
            begin(in);
        }
        not_free_ = in.free ? 0 : not_free_ + 1;
        way_ = in.way;
        const bool rt = in.use && !rt_wait_;
        if (!in.use) rt_wait_ = false;
        if (!in.touch) touch_wait_ = false;
        else if (!touch_wait_ && state_ == State::Aim) drop_ = !by_finger_, spent_ = by_finger_ = true, shoot_ = false;  // (drawn or tapped by hand: used)
        if (in.stop || not_free_ > kGone || way_ == Way::None) return away(in);
        if (in.b_pressed && state_ != State::After) {
            eat_b_ = true;
            if (!in.takes_back) return away(in);
            back_ = true;
            // (from the free aim back to the marks: a path drawn is taken back, and begun anew at the mark. A drawn bow only
            // turns there: its pen lifted would be the shot)
            if (in.by_hand && in.path && way_ == Way::Held) frames_ = kReady - kRedraw, shoot_ = false;
        }
        by_hand_ = in.by_hand && !back_;
        if (!in.free && state_ != State::After) return out.mine = out.ready = true, out.eat_b = eat_b_, out;  // (a moment: it waits)
        frames_++, shown_++;
        switch (state_) {
            case State::Aim: aim(in, rt); break;
            case State::Fire: fire(); break;
            default: break;
        }
        if (state_ == State::After) {
            after_++;
            quiet_ = in.busy || use_ ? 0 : quiet_ + 1;
            use_ = spent_ && rt && in.busy && after_ < kLongest;  // (RT still down: its own shot ends first)
            if (use_) after_ = std::min(after_, 1), quiet_ = 0;
            if (in.pressed && after_ > 1) again_ = true;
            if (quiet_ >= kAfter || after_ >= kLongest) {
                if (!again_) return away(in);
                begin(in);  // (pressed again meanwhile: the next one)
            }
        }
        out.mine = out.ready = true, out.eat_b = eat_b_;
        return out;
    }

    bool active() const { return state_ != State::Idle && state_ != State::LetGo; }
    bool busy() const { return state_ != State::Idle; }  // (or put away, its button not up yet)
    bool use() const { return active() && use_; }
    // This frame a finger took the item over: what the button was aiming is to be forgotten (ItemAim's and TargetAim's reset),
    // or the button's own use ending here would be read as a throw.
    bool drop() const { return drop_; }
    bool stands() const { return active() && (state_ != State::After || use_); }
    // The line of buttons: held to aim, not a tap.
    bool aiming() const { return state_ == State::Aim && shown_ >= kShown && !by_finger_; }
    void reset() { *this = OneButton(); }

    // The player's input as Targets and ItemAim are to see it: the use button above, B only when it takes something back,
    // and one aim stick out of the two. A stick or a key down since before the button (Link was running) is not aiming
    // until it has been let go. A flick counts once it is out, not on its way there, so its direction is the one meant.
    void shape(AimRaw& r) {
        const auto len = [](float x, float y) { return std::hypot(x, y); };
        if (fresh_) fresh_ = false, left_wait_ = len(r.lx, r.ly) > kRest, right_wait_ = len(r.rx, r.ry) > kRest, keys_wait_ = r.kx != 0 || r.ky != 0;
        if (len(r.lx, r.ly) <= kRest) left_wait_ = false;
        if (len(r.rx, r.ry) <= kRest) right_wait_ = false;
        if (r.kx == 0 && r.ky == 0) keys_wait_ = false;
        const float lx = left_wait_ ? 0 : r.lx, ly = left_wait_ ? 0 : r.ly, rx = right_wait_ ? 0 : r.rx, ry = right_wait_ ? 0 : r.ry;
        const bool right = len(rx, ry) >= len(lx, ly);
        float x = right ? rx : lx, y = right ? ry : ly;
        const float m = len(x, y);
        if (m <= kRest) out_ = 0, x = y = 0;
        else if (out_ < kSettle && m < kFull) out_++, x = y = 0;
        else out_ = kSettle;
        // A throw aimed by hand keeps its way with the stick at rest again, as it was before it sprang back.
        if (way_ != Way::Throw || !by_hand_) keep_x_ = keep_y_ = 0;
        if (way_ == Way::Throw && m > kRest && std::fabs(m - last_) < kSteady) keep_x_ = x, keep_y_ = y;
        else if (way_ == Way::Throw && by_hand_ && m <= kRest) x = keep_x_, y = keep_y_;
        last_ = m;
        r.rx = x, r.ry = y, r.lx = r.ly = 0;
        if (keys_wait_) r.kx = r.ky = 0;
        r.rt = use() ? 1.0f : 0.0f, r.a_held = false, r.b_pressed = back_;
        r.mouse_left = false;
    }

private:
    enum class State : uint8_t { Idle, Aim, Fire, After, LetGo };
    static constexpr float kRest = 0.30f, kFull = 0.80f;
    static constexpr float kSteady = 0.08f;  // a stick held, not on its way back: less than this a frame
    static constexpr int kSettle = 4, kRedraw = 4;

    void begin(const In& in) {
        const bool eat = eat_b_;
        *this = OneButton();
        state_ = State::Aim, eat_b_ = eat, rt_wait_ = in.use, touch_wait_ = in.touch;
    }
    Out away(const In& in) {
        const bool eat = eat_b_;
        *this = OneButton();
        eat_b_ = eat;
        if (in.held) state_ = State::LetGo;
        Out out;
        out.mine = in.held, out.eat_b = eat;
        return out;
    }
    void aim(const In& in, bool rt) {
        if (rt && !spent_) {
            spent_ = true;
            if (way_ == Way::Held) shoot_ = true, rt_wait_ = true;  // (what is aimed goes now; RT's next press aims anew)
        }
        if (shoot_) {
            use_ = draws();
            if (!use_) shoot_ = false;
        } else {
            use_ = spent_ ? rt && !rt_wait_ && frames_ > kReady : draws();
        }
        const bool let_go = in.toggle ? in.pressed && frames_ > 1 : !in.held;
        if (!let_go) return;
        if (spent_ && !shoot_) state_ = State::After, after_ = 0;
        else state_ = State::Fire, fired_ = 0, fire();
    }
    // Held: down from the moment the item is out. (Once down, long enough for a bow to be drawn, let go or not.)
    bool draws() {
        if (way_ != Way::Held || frames_ < kReady) return false;
        const bool wanted = state_ == State::Aim && !shoot_;
        return wanted || frames_ < kReady + kDraw;
    }
    void fire() {
        if (way_ == Way::Held) {
            use_ = frames_ < kReady || draws();
            if (frames_ < kReady) use_ = false;
            else if (!use_) state_ = State::After, after_ = 0;
        } else if (frames_ >= kReady) {
            use_ = fired_++ < kTap;
            if (!use_) state_ = State::After, after_ = 0;
        }
    }

    State state_ = State::Idle;
    Way way_ = Way::None;
    int frames_ = 0, shown_ = 0, fired_ = 0, after_ = 0, quiet_ = 0, not_free_ = 0;
    bool use_ = false, spent_ = false, shoot_ = false, again_ = false, back_ = false, eat_b_ = false;
    bool rt_wait_ = false;  // RT down since before: not a press until it is up
    bool touch_wait_ = false, by_finger_ = false, drop_ = false;  // (the same of a finger; one has used the item)
    bool fresh_ = true, left_wait_ = false, right_wait_ = false, keys_wait_ = false;
    bool by_hand_ = false;
    float keep_x_ = 0, keep_y_ = 0, last_ = 0;
    int out_ = 0;  // frames the stick has been on its way out
};

// L and R as the one button. The one pressed first owns the throw until it is up again; the other does nothing meanwhile, and
// nothing after it either until it has been let go. With no item to aim (a flute, a menu, a vehicle) neither is touched.
class ItemButtons {
public:
    explicit ItemButtons(uint32_t left, uint32_t right) : left_(left), right_(right) {}
    // Before OneButton::step: the button's state for it. `busy`: OneButton::busy, after its last step.
    void take(uint32_t held, uint32_t pressed, bool busy, bool& down, bool& press) {
        const uint32_t p = pressed & (left_ | right_) & ~hushed_;
        if (p && !(busy && (last_ & owner_))) owner_ = p & right_ ? right_ : left_;
        last_ = held;
        down = (held & owner_) != 0, press = (p & owner_) != 0;
    }
    // After it: what the game is not to see of them.
    void hide(bool mine, bool busy, uint32_t& held, uint32_t& pressed) {
        const uint32_t both = left_ | right_;
        hushed_ = mine || busy ? held & both : hushed_ & held;
        const uint32_t gone = mine ? both : hushed_;
        held &= ~gone, pressed &= ~gone;
    }
    bool left() const { return owner_ == left_; }
    void reset() { owner_ = last_ = hushed_ = 0; }

private:
    uint32_t left_, right_, owner_ = 0, last_ = 0;
    uint32_t hushed_ = 0;  // down since an item was aimed: not the game's until up
};

}  // namespace ntr
