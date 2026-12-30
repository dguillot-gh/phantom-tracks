#include "cannon_aim.hpp"

#include <algorithm>
#include <cmath>

#include "item_aim.hpp"
#include "vehicle_input.hpp"

namespace ntr {

void CannonAim::reset() {
    active_ = false;
    x_ = 128.0f;
    y_ = 80.0f;
    source_ = CannonSource::None;
    has_last_mouse_ = false;
    last_mouse_x_ = 0.0f;
    last_mouse_y_ = 0.0f;
    last_mouse_left_ = false;
    last_fire_held_ = false;
    mouse_firing_ = false;
    held_frames_ = 0;
}

CannonOut CannonAim::step(const CannonRaw& raw) {
    CannonOut out;
    if (!raw.active) {
        reset();
        return out;
    }

    const float margin = float(std::max(0, raw.wide_extra));
    const auto clamp_pos = [margin](float& x, float& y) {
        x = std::clamp(x, -margin, 255.0f + margin);
        y = std::clamp(y, 0.0f, 191.0f);
    };

    if (!active_) {
        active_ = true;
        x_ = raw.ahead_x;
        y_ = raw.ahead_y;
        clamp_pos(x_, y_);
        source_ = CannonSource::None;
    }

    const float speed = aim_speed_px(raw.aim_speed);

    // Right-drag orbits/turns the camera and never aims or fires.
    if (raw.mouse_right) {
        out.mouse_right_drag = true;
        out.look_dx = raw.mouse_dx;
        out.look_dy = raw.mouse_dy;
    }

    const bool mouse_left_edge = raw.mouse_left && !last_mouse_left_ && raw.mouse_valid && !raw.mouse_right;
    const bool fire_btn_edge = raw.fire_pressed || (raw.fire_held && !last_fire_held_);
    const bool mouse_moved = raw.mouse_valid && has_last_mouse_ &&
                             std::hypot(raw.mouse_x - last_mouse_x_, raw.mouse_y - last_mouse_y_) > kMouseMoveEps;

    // 1. Touch viewport tap directly sets aim and fires.
    if (raw.touch_tap) {
        x_ = raw.touch_x;
        y_ = raw.touch_y;
        source_ = CannonSource::Touch;
        out.fire_pressed = true;
    }

    // 2. Mouse left-click directly aims and fires without dragging.
    if (mouse_left_edge) {
        x_ = raw.mouse_x;
        y_ = raw.mouse_y;
        source_ = CannonSource::Mouse;
        out.fire_pressed = true;
        mouse_firing_ = true;
    }
    if (!raw.mouse_left) mouse_firing_ = false;

    // 3. Gamepad stick: L-stick on ST train and PH route mode, R-stick when PH Free Sailing sets use_right_stick.
    float sx = raw.use_right_stick ? raw.rx : raw.lx;
    float sy = raw.use_right_stick ? raw.ry : raw.ly;
    radial_dead_zone(sx, sy, kDeadZone);
    const bool stick_moved = sx != 0.0f || sy != 0.0f;
    if (stick_moved) {
        const float v = raw.targets && over(raw) ? speed * kOverSpeed : speed;
        x_ += sx * v;
        y_ += sy * v;
        source_ = CannonSource::Stick;
    }

    // 4. Optional keyboard aim offset keys.
    float kx = raw.kb_dx, ky = raw.kb_dy;
    const float km = std::hypot(kx, ky);
    const bool kb_moved = km > 0.0f;
    if (kb_moved) {
        if (km > 1.0f) kx /= km, ky /= km;
        x_ += kx * speed;
        y_ += ky * speed;
        source_ = CannonSource::Keyboard;
    }

    // 5. Mouse hover: snaps immediately on first hover (source == None) or after actual cursor movement, so a
    // stationary cursor resting over the window never steals the reticle back from the stick.
    if (raw.mouse_valid && !raw.mouse_right && !raw.touch_tap && !stick_moved && !kb_moved &&
        (mouse_moved || source_ == CannonSource::None)) {
        x_ = raw.mouse_x;
        y_ = raw.mouse_y;
        source_ = CannonSource::Mouse;
    }

    const CannonTarget* target = raw.targets && source_ == CannonSource::Stick ? over(raw) : nullptr;
    if (target) {
        if (const float tilt = std::hypot(sx, sy); tilt < kRestTilt) {
            const float pull = stick_moved ? kSettleTilt : kSettleRest;
            x_ += (target->x - x_) * pull;
            y_ += (target->y - y_) * pull;
        }
    }
    over_id_ = target ? target->id : 0;
    clamp_pos(x_, y_);

    if (fire_btn_edge) out.fire_pressed = true;
    out.fire_held = raw.fire_held || (mouse_firing_ && !raw.mouse_right);
    // (held: again and again, as the ship's Fire key always did)
    held_frames_ = out.fire_held && !out.fire_pressed ? held_frames_ + 1 : 0;
    if (held_frames_ >= kRepeat) held_frames_ = 0, out.fire_pressed = true;

    out.active = true;
    out.x = x_;
    out.y = y_;
    out.aim_valid = true;
    out.on_target = target != nullptr;
    edge_safe_touch(raw.origin_x, raw.origin_y, target ? target->tap_x : x_, target ? target->tap_y : y_, out.tap_x, out.tap_y);
    out.source = source_;
    out.shown = raw.show_idle || source_ == CannonSource::Stick || source_ == CannonSource::Keyboard ||
                (source_ == CannonSource::Mouse && raw.mouse_valid);

    // (measured from where it last moved, so that a slow hand adds up to a move too)
    if (raw.mouse_valid && (mouse_moved || raw.mouse_right || !has_last_mouse_)) {
        last_mouse_x_ = raw.mouse_x;
        last_mouse_y_ = raw.mouse_y;
        has_last_mouse_ = true;
    }
    last_mouse_left_ = raw.mouse_left;
    last_fire_held_ = raw.fire_held;
    return out;
}

const CannonTarget* CannonAim::over(const CannonRaw& raw) const {
    const CannonTarget* best = nullptr;
    float least = kCatch * kCatch;
    for (const CannonTarget& t : *raw.targets) {
        const float dx = t.x - x_, dy = std::min(std::fabs(t.y - y_), std::fabs(t.tap_y - y_));
        const float d = dx * dx + dy * dy;
        if (d > kCatch * kCatch) continue;
        const float s = t.id == over_id_ ? d - 40.0f : d;
        if (s <= least) least = s, best = &t;
    }
    return best;
}

void shot_clear_of(float ox, float oy, const CannonControls& control, int& tx, int& ty) {
    if (!control || !control(tx, ty)) return;
    constexpr int x0 = kSafeEdge, x1 = 255 - kSafeEdge, y0 = kSafeTop, y1 = 191;
    ox = std::clamp(ox, float(x0), float(x1)), oy = std::clamp(oy, float(y0), float(y1));
    const float dx = ox - float(tx), dy = oy - float(ty);
    const int steps = int(std::ceil(std::max(std::fabs(dx), std::fabs(dy))));
    for (int i = 1; i <= steps; i++) {
        const float t = float(i) / float(steps);
        const int x = int(std::lround(float(tx) + dx * t)), y = int(std::lround(float(ty) + dy * t));
        if (!control(x, y)) return void((tx = x, ty = y));
    }
    int bx = tx, by = ty, best = 1 << 30;  // (the cannon itself behind a control)
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            const int d = (x - tx) * (x - tx) + (y - ty) * (y - ty);
            if (d < best && !control(x, y)) best = d, bx = x, by = y;
        }
    tx = bx, ty = by;
}

CannonOut cannon_frame(CannonAim& aim, CannonRaw raw, VehicleRaw& v, const CannonControls& control) {
    raw.lx = v.lx, raw.ly = v.ly, raw.rx = v.rx, raw.ry = v.ry;
    raw.mouse_right = v.mouse_right, raw.mouse_dx = v.mouse_dx, raw.mouse_dy = v.mouse_dy;
    raw.touch_tap = v.aim_valid && (v.touch_pressed & kVbFire);
    raw.touch_x = v.aim_x, raw.touch_y = v.aim_y;
    raw.fire_held = raw.fire_held || (v.buttons & kVbFire) != 0;
    const CannonOut out = aim.step(raw);
    if (!out.active || !(out.fire_pressed || out.fire_held)) return out;
    int tx = out.tap_x, ty = out.tap_y;
    if (!raw.touch_tap || !control || !control(int(raw.touch_x), int(raw.touch_y)))
        shot_clear_of(raw.origin_x, raw.origin_y, control, tx, ty);
    v.buttons |= kVbFire;
    if (out.fire_pressed) v.touch_pressed |= kVbFire;
    v.aim_valid = true, v.aim_x = float(tx), v.aim_y = float(ty);
    return out;
}

}  // namespace ntr
