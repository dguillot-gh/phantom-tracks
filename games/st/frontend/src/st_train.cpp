#include "st_train.hpp"

#include <algorithm>
#include <cmath>

namespace st::train {

Addresses addresses_for(const std::string& game_code, int revision) {
    (void)revision;
    // USA: 0x0213F558 (in the train overlay's data) points to the train's object, its controller at +0x80 (also
    // pointed to from DTCM, 0x027E04D8); on foot the overlay's place holds other code, which the checks in read()
    // turn away. Europe: not measured yet (no ROM to hand), so nothing is read there and the controls keep their own
    // count.
    if (game_code == "BKIE") return {0x0213F558, 0x80};
    return {};
}

namespace {
Addresses g_release;
}  // namespace

void set_release(const std::string& game_code, int revision) { g_release = addresses_for(game_code, revision); }
const Addresses& release_addresses() { return g_release; }

Speeds speeds(bool play, Boost boost, int setting) {
    constexpr Speeds kTuned = {-215, 72, 115, 50, 289, 30, 18};         // without a boost
    constexpr Speeds kBoost = {-572, 100, 772, 80, 772, 80, 18};        // 4 times the game's 2nd gear and reverse
    constexpr Speeds kBoost8 = {-572, 100, 772, 80, 1544, 160, 18};     // 8 times
    if (play && boost != Boost::None) return boost == Boost::Both ? kBoost8 : kBoost;
    Speeds v = play ? kTuned : kGameSpeeds;
    const int half = setting == 2 ? 4 : setting == 1 ? 3 : 2;  // (in halves)
    for (int32_t* x : {&v.reverse, &v.reverse_acc, &v.fast, &v.fast_acc}) *x = *x * half / 2;
    for (int32_t* x : {&v.decel, &v.emergency}) *x = *x * half * half / 4;
    v.slow = std::min(v.slow * half / 2, kSignLimit);
    return v;
}

Readback read(const Addresses& a, const std::function<uint32_t(uint32_t)>& peek) {
    Readback r;
    if (!a.train_ptr || !peek) return r;
    const uint32_t t = peek(a.train_ptr);
    if (t - 0x02000000u >= 0x400000u || (t & 3)) return r;
    const uint32_t c = t + a.ctrl_offset;
    if (peek(c + 0x0C) != c + 0x10) return r;  // (the controller's own signature: its constructor sets it)
    const uint32_t gear = peek(c + 0x1FC);
    if (gear > kFast) return r;
    r.valid = true;
    r.gear = int(gear);
    r.switch_shown = (peek(c + 0x354) & 0xFF) == 1;  // (the handle up: a fork ahead)
    r.whistling = int32_t(peek(c + 0x338)) > 0;  // (its frames so far; -1: over, the cord not yet let go. +0x33C: the pull, 0..8)
    return r;
}

namespace {
// How much of the lever's band the sprites cover at each edge.
void lever_area(const std::vector<ntr::ObjRect>& objs, float& left, float& right) {
    left = right = 0;
    for (const auto& o : objs) {
        const float y0 = std::max(o.y0, 64.0f), y1 = std::min(o.y1, 160.0f);
        if (y1 <= y0) continue;
        if (o.x1 <= 64) left += (o.x1 - o.x0) * (y1 - y0);
        else if (o.x0 >= 192) right += (o.x1 - o.x0) * (y1 - y0);
    }
}
}  // namespace

int controls_side(const std::vector<ntr::ObjRect>& objs) {
    float left = 0, right = 0;
    lever_area(objs, left, right);
    if (left > 400 && left > right * 2) return -1;
    if (right > 400 && right > left * 2) return 1;
    return 0;
}

bool lever_shown(const std::vector<ntr::ObjRect>& objs, bool left_handed) {
    for (const ntr::ObjRect& o : objs)
        if (o.w() == 32 && o.h() == 64 && o.y0 == 64 && std::fabs(o.x0 - (left_handed ? -4.0f : 229.0f)) <= 6) return true;
    return false;
}

bool rabbit_clock_shown(const std::vector<ntr::ObjRect>& objs) {
    bool left = false, right = false;
    for (const ntr::ObjRect& o : objs) {
        if (o.w() != 32 || o.h() != 32 || o.y0 != 154) continue;
        left = left || o.x0 == 80, right = right || o.x0 == 144;
    }
    return left && right;
}

namespace {
// The measured right-handed touch points, mirrored for a left-handed save (measured in play, 2026-12-16: the
// unmirrored cord turned the camera, Route tapped Menu, and the lever and Menu were dead).
int mx(bool left, int x) { return left ? 255 - x : x; }
}  // namespace

bool control_at(int x, int y, bool left_handed, bool switch_shown) {
    if (x < 0 || x > 255) return false;  // (a widescreen margin)
    if (switch_shown && y >= 148 && y < 182 && x >= 84 && x < 168) return true;
    x = mx(left_handed, x);
    // Route and Menu, in the corners: between them is the view, where the game fires (tapped, 2026-12-25). With the menu's
    // bar open the train is not driven.
    if (y >= kBottomY) return x < kRouteEnd || x >= kMenuFrom;
    // The lever's box and the cord, where the game takes hold of them (x 209..255 and 222..246, tried on the game):
    // a press beside them is the cannon's, not a grab at either.
    return (x >= 209 && y >= 72 && y < 160) || (x >= 222 && x < 247 && y < 72);
}

void Train::reset() {
    gear_ = target_ = kStop;
    want_ = false, attempts_ = 0;
    stop_frames_ = kDetentFrames;
    cue_frames_ = 0;
    queued_ = 0;
    whistle_ = looking_ = readback_ = pending_whistle_ = pending_route_ = pending_menu_ = touch_down_ = played_ = false;
    lifted_ = kLiftFrames + 1;
    look_frames_ = look_held_ = whistle_frames_ = 0;
}

void Train::start(ntr::TouchSeq& seq) {
    // One pen, explicit ownership: any touch down (the view's, a real finger, the pointer, the gesture before) lifts
    // first, so a gesture is a fresh grab, never one continuous touch jumping across the screen.
    if (lifted_ < kLiftFrames) seq.wait(kLiftFrames - lifted_);
    looking_ = false, lifted_ = kLiftFrames;
}

void Train::step(const ntr::VehicleIntent& in, const Readback& rb, ntr::TouchSeq& seq, ntr::TouchPoint& look) {
    look = {};
    readback_ = rb.valid;
    touch_down_ = in.touch_down;
    lifted_ = played_ || looking_ || touch_down_ ? 0 : std::min(lifted_ + 1, kLiftFrames + 1);
    if (rb.valid) gear_ = rb.gear;
    if (in.whistle_pressed) pending_whistle_ = true;
    if (in.map_pressed) pending_route_ = true;
    if (in.menu_pressed) pending_menu_ = true;

    // The gear: one step a press, from the gear asked for so far (two quick presses are two steps).
    const int base = want_ ? target_ : gear_;
    if (base == kStop) stop_frames_ = std::min(stop_frames_ + 1, kDetentFrames);
    else stop_frames_ = 0, cue_frames_ = 0;
    if (cue_frames_ > 0) cue_frames_--;
    int next = base;
    if (in.throttle >= kReverse && in.throttle <= kFast) next = in.throttle;
    else if (in.gear_step > 0) next = std::min(base + 1, int(kFast));
    else if (in.gear_step < 0) {
        if (base > kStop) next = base - 1;
        else if (base == kStop && (!options_.reverse_detent || stop_frames_ >= kDetentFrames)) next = kReverse;
    }
    if (next != base) {
        target_ = next, want_ = true, attempts_ = 0;
        if (next == kStop && in.gear_step < 0) stop_frames_ = 0, cue_frames_ = kDetentCueFrames;
        if (next == kReverse) cue_frames_ = 0;
    }
    // Priority on the one stylus, explicit: gear, switch, fire and Route/Menu preempt a held whistle (the cord
    // is let go and re-pulled after while still held), so a long whistle never starves driving. A gesture that
    // is not the whistle is never broken.
    if (whistle_ && seq.busy() &&
        ((want_ && gear_ != target_) ||
         ((in.switch_dir || queued_) && (!options_.queued_switches || !rb.valid || rb.switch_shown)) ||
         (in.fire_pressed && in.aim_valid) ||
         pending_route_ || pending_menu_)) {
        seq.cancel();
        whistle_ = false;
    }
    const bool idle = !seq.busy();
    if (want_ && idle) {
        if (gear_ == target_) {
            want_ = false;
        } else if (rb.valid && attempts_ >= 2) {
            want_ = false, target_ = gear_;  // (the lever did not move: leave it to the player)
        } else {
            start(seq);
            seq.drag(mx(options_.left_handed, kLeverX), kNotchY[gear_], mx(options_.left_handed, kLeverX), kNotchDragY[target_], kDragFrames);
            seq.press(mx(options_.left_handed, kLeverX), kNotchDragY[target_], kHoldFrames);
            attempts_++;
            if (!rb.valid) gear_ = target_, want_ = false;  // (nothing to read back: taken as made)
        }
    }

    // The rail switch: asked for any time, slid when its handle is up (read back), else at once. The drag starts on
    // the far side, so it moves the handle wherever it is (already that way: it does nothing).
    if (in.switch_dir) queued_ = (in.switch_dir == queued_) ? 0 : in.switch_dir;  // (the same way again: cancelled)
    const bool slide_now = !options_.queued_switches || !rb.valid || rb.switch_shown;
    if (queued_ && slide_now && !seq.busy()) {
        start(seq);
        if (queued_ > 0) seq.drag(kSwitchLeftX, kSwitchY, kSwitchRightX, kSwitchY, kDragFrames);
        else seq.drag(kSwitchRightX, kSwitchY, kSwitchLeftX, kSwitchY, kDragFrames);
        seq.press(queued_ > 0 ? kSwitchRightX : kSwitchLeftX, kSwitchY, kHoldFrames);
        queued_ = 0;
    }

    // A tap on the view (the touch zones, touch_zones.hpp): tapped there for the game - the cannon fires at it, the
    // game's own buttons take it. After what is queued, lifted first (a gesture is never broken, and two touches in a
    // row are two); a cord held down is let go for it and pulled again after while the whistle is still held.
    if (in.fire_pressed && in.aim_valid) {
        if (seq.busy()) seq.wait(kLiftFrames);
        else start(seq);
        seq.tap(int(in.aim_x), int(in.aim_y));
        whistle_ = false;
    }

    // Route and Menu: taps on the game's own buttons, latched until the stylus is free.
    if ((pending_route_ || pending_menu_) && !seq.busy()) {
        start(seq);
        if (pending_route_) seq.tap(mx(options_.left_handed, kRouteX), kRouteY), pending_route_ = false;
        else seq.tap(mx(options_.left_handed, kMenuX), kMenuY), pending_menu_ = false;
    }

    // The whistle: the cord pulled while the button is held (at least a short toot); held through a gear's drag or a
    // tap, it is pulled when they end.
    if (!in.whistle && !pending_whistle_) whistle_ = false;
    if (whistle_ && ++whistle_frames_ >= kBlowFrames) {  // (the game is about to end it: a new one)
        seq.cancel();
        whistle_ = false;
    }
    if ((in.whistle || pending_whistle_) && !whistle_ && !seq.busy()) {
        pending_whistle_ = false;
        start(seq);
        seq.press(mx(options_.left_handed, kCordX), kCordTopY, kCordTopFrames);
        seq.drag(mx(options_.left_handed, kCordX), kCordTopY, mx(options_.left_handed, kCordX), kCordPulledY, kCordFrames);
        seq.press(mx(options_.left_handed, kCordX), kCordPulledY, kTootFrames);
        whistle_ = true, whistle_frames_ = 0;
    } else if (whistle_ && in.whistle && seq.frames_left() <= 2) {
        seq.press(mx(options_.left_handed, kCordX), kCordPulledY, 4);  // (held on: the sequence is the cord's alone meanwhile)
    }

    // The view: a touch held at the screen's edge the stick (or the mouse) points to, the stronger way.
    if (!seq.busy()) {
        const float dx = in.cam_dx, dy = in.cam_dy;
        // (a stick flicked past the edge and let go at once must not touch the view: a touch let go at once is the
        // game's tap, a shot at the screen's edge, and one held turns the view on its own. So the stick must ask a
        // few frames running, and once down the touch is held long enough to read as the view's drag, never a tap.
        // The ship's guard, ph_boat.cpp, the same numbers.)
        const bool ask_look = std::max(std::fabs(dx), std::fabs(dy)) > 0.5f;
        look_frames_ = ask_look ? std::min(look_frames_ + 1, kLookStart) : 0;
        // (its touch is this frame's, a gesture's the next one's: so one more frame up)
        const bool free = looking_ || lifted_ > kLiftFrames;
        if ((ask_look && look_frames_ >= kLookStart && free) || (looking_ && look_held_ < kLookMinHold)) {
            const int* p = !ask_look && looking_ ? last_look_
                           : std::fabs(dx) >= std::fabs(dy) ? (dx < 0 ? kLookLeft : kLookRight)
                                                            : (dy < 0 ? kLookUp : kLookDown);
            look = {true, p[0], p[1]};
            last_look_ = p;
        }
    }
    look_held_ = look.on ? look_held_ + 1 : 0;
    looking_ = look.on;
    played_ = seq.busy();
}

ntr::VehicleHud Train::hud() const {
    ntr::VehicleHud h;
    const int g = want_ ? target_ : gear_;
    h.valid = true;
    h.gear = gear_ - 1;  // (-1 reverse, 0 stop, 1 slow, 2 fast), as last known, never the wish
    h.target_gear = g - 1;
    // (shown a while after a step down stopped there, not all the time the train stands)
    h.reverse_armed = options_.reverse_detent && g == kStop && stop_frames_ >= kDetentFrames && cue_frames_ > 0;
    h.queued_switch = queued_;
    return h;
}

}  // namespace st::train
