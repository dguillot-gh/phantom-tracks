#include "item_aim.hpp"

#include <algorithm>
#include <cmath>

namespace ntr {

const char* aim_profile_name(AimProfile p) {
    switch (p) {
        case AimProfile::None: return "none";
        case AimProfile::Radial: return "radial";
        case AimProfile::Path: return "path";
        case AimProfile::Reticle: return "reticle";
        case AimProfile::Brush: return "brush";
    }
    return "?";
}

float aim_speed_px(int step) {
    static constexpr float kSpeeds[] = {2.0f, 3.0f, 4.0f, 5.5f, 7.0f};
    return kSpeeds[std::clamp(step, 0, 4)];
}

bool ItemAim::supports(AimProfile p) {
    switch (p) {
        case AimProfile::Radial:
        case AimProfile::Path:
        case AimProfile::Reticle:
        case AimProfile::Brush: return true;
        case AimProfile::None: return false;
    }
    return false;
}

void ItemHold::step(bool toggle, bool link_free, uint32_t item_keys, uint32_t& held, uint32_t& pressed) {
    not_free_ = link_free ? 0 : std::min(not_free_ + 1, 1000);
    if (!toggle || not_free_ > kLetGo) {
        key_ = 0, letting_ = 0;
        return;
    }
    const bool was = key_ != 0;
    if (letting_ > 0 && --letting_ == 0) key_ = 0;
    if (const uint32_t p = pressed & item_keys) {
        if (letting_ > 0) letting_ = 0;             // just thrown: ready again
        else if (key_ & p) key_ = 0;                // pressed again: put away (as it is let go)
        else if (link_free) key_ = p & (~p + 1u);   // (one of them, if both)
    }
    held |= key_;
    if (was) pressed &= ~item_keys;
}

void ItemAim::reset() { *this = ItemAim(); }

ItemAim::In ItemAim::read(const AimCtx& ctx, const AimRaw& raw, const AimTuning& tune) {
    (void)ctx;
    In in;
    rt_on_ = raw.rt >= (rt_on_ ? tune.trigger_off : tune.trigger_on);
    lt_on_ = raw.lt >= (lt_on_ ? tune.trigger_off : tune.trigger_on);
    // The aim stick: the right one; with A as the use button and the right one idle, the left one (Link stands while
    // the pen is down anyway).
    const auto past = [&](float x, float y, float& ax, float& ay, float& am) {
        const float m = std::hypot(x, y);
        if (m <= tune.dead_zone) return false;
        ax = x / m, ay = y / m, am = std::min(1.0f, (m - tune.dead_zone) / (1.0f - tune.dead_zone));
        return true;
    };
    if (!past(raw.rx, raw.ry, in.ax, in.ay, in.am) && raw.a_held && !rt_on_) past(raw.lx, raw.ly, in.ax, in.ay, in.am);
    if (in.am > 0) {
        keys_ = false;
    } else if (raw.kx != 0 || raw.ky != 0) {
        const float m = std::hypot(raw.kx, raw.ky);
        in.ax = raw.kx / m, in.ay = raw.ky / m, in.am = 1.0f, in.keys = true;
    } else if (std::hypot(raw.lx, raw.ly) > tune.dead_zone) {
        keys_ = false;  // (the left stick walks again)
    }
    // The mouse is the aim once it moves over the touch screen or a button of it is down there; a stick pushed takes
    // the aim back.
    bool mouse_moved = false;
    if (!raw.mouse_valid) {
        mouse_src_ = false;
    } else {
        mouse_moved = std::hypot(raw.mouse_x - mouse_last_x_, raw.mouse_y - mouse_last_y_) > 0.5f;
        if (mouse_moved || raw.mouse_left || raw.mouse_right) mouse_src_ = true, keys_ = false;
        mouse_last_x_ = raw.mouse_x, mouse_last_y_ = raw.mouse_y;
    }
    if (in.am > 0) mouse_src_ = false;
    if (in.keys) keys_ = true;
    last_am_ = in.am;
    in.mouse = mouse_src_, in.mx = raw.mouse_x, in.my = raw.mouse_y;
    in.mouse_draw = in.mouse && (mouse_moved || raw.mouse_left || raw.mouse_right);
    in.use = rt_on_ || raw.a_held || (raw.mouse_valid && raw.mouse_left);
    in.quick = lt_on_ || (raw.mouse_valid && raw.mouse_right);
    in.use_pressed = in.use && !use_, in.use_released = !in.use && use_;
    in.quick_pressed = in.quick && !quick_;
    in.slow = lt_on_;
    in.cancel = raw.b_pressed;
    return in;
}

void ItemAim::trail_add(float x, float y) {
    if (trail_n_ > 0) {
        const int last = trail_n_ - 1;
        if (std::hypot(x - trail_x_[last], y - trail_y_[last]) < 5.0f) return;  // (a dot every 5 pixels or so)
    }
    if (trail_n_ == AimHud::kTrail) {  // (full: the oldest goes)
        std::copy(trail_x_ + 1, trail_x_ + AimHud::kTrail, trail_x_);
        std::copy(trail_y_ + 1, trail_y_ + AimHud::kTrail, trail_y_);
        trail_n_--;
    }
    trail_x_[trail_n_] = x, trail_y_[trail_n_] = y, trail_n_++;
}

AimOut ItemAim::step(const AimCtx& ctx, const AimRaw& raw, const AimTuning& tune) {
    AimOut out;
    if (ctx.profile != profile_) {
        reset();
        profile_ = ctx.profile;
    }
    pen_.set_max_step(ctx.max_step > 0 ? ctx.max_step : StrokeEmitter::kDefaultStep);
    const In in = read(ctx, raw, tune);
    switch (profile_) {
        case AimProfile::None: break;
        case AimProfile::Radial: radial(ctx, in, tune, out); break;
        case AimProfile::Path: path(ctx, in, tune, out); break;
        case AimProfile::Reticle: reticle(ctx, in, tune, out); break;
        case AimProfile::Brush: brush(ctx, in, tune, out); break;
    }
    use_ = in.use, quick_ = in.quick;
    // A Path stroke still only its seed has the pen up, but Link stands as he does while it draws.
    // The direction keys aiming: they are not Link's, the pen down or up.
    out.suppress_move = keys_ || ctx.stand || ((!pen_.idle() || (profile_ == AimProfile::Path && drawing_)) && !ctx.move_while_down);
    return out;
}

namespace {
float clamp_x(float x) { return std::clamp(x, 0.0f, 255.0f); }
float clamp_y(float y) { return std::clamp(y, 0.0f, 191.0f); }
// How far the edge of the touch screen is from (x, y) that way (a unit long).
float to_edge(float x, float y, float dx, float dy) {
    float d = 1e9f;
    if (dx > 0.001f) d = std::min(d, (255.0f - x) / dx);
    if (dx < -0.001f) d = std::min(d, -x / dx);
    if (dy > 0.001f) d = std::min(d, (191.0f - y) / dy);
    if (dy < -0.001f) d = std::min(d, -y / dy);
    return std::max(d, 0.0f);
}
}  // namespace

// Radial (the Bow, the Whirlwind; Bombs with `throws`): the aim turns around the origin - the stick's way (kept for
// the rest of a hold once turned, so a stick springing back as the trigger is let go does not swing the shot), the
// mouse's from the origin, else the way Link faces. The pen's distance follows the stick's push, from radius_px out
// to range_px. RT held: the pen down there, following the aim; let go: it lifts
// (the shot). The Whirlwind turns Link only while the pen is down, and not at once: the direction keys hold it down as
// they aim, and let go it stays until he faces the aim (turn_frames at most), then blows blow_frames. Bombs: RT taps where the aim is, as far as
// the stick is pushed (the mouse: where it is, up to the reach); LT drops one at Link's feet.
void ItemAim::radial(const AimCtx& c, const In& in, const AimTuning& t, AimOut& out) {
    const float ox = c.throws ? c.anchor_x : c.origin_x, oy = c.throws ? c.anchor_y : c.origin_y;
    float mouse_d = 0, target_d = 0;
    if (c.target) {  // (the way to it from Link, not from where the stick's directions are measured)
        const float dx = c.lock_x - c.anchor_x, dy = c.lock_y - c.anchor_y;
        target_d = std::hypot(dx, dy);
        if (target_d > 0.5f) dir_x_ = dx / target_d, dir_y_ = dy / target_d;
        dir_kept_ = dist_kept_ = false;
    } else if (in.mouse) {
        const float dx = in.mx - ox, dy = in.my - oy;
        mouse_d = std::hypot(dx, dy);
        if (mouse_d > 2.0f) dir_x_ = dx / mouse_d, dir_y_ = dy / mouse_d, dir_kept_ = true;
    } else if (in.keys) {
        // Keys have only eight directions: they turn the aim that way a little at a time, so that any angle can be had.
        if (!dir_kept_) dir_x_ = c.facing_x, dir_y_ = c.facing_y;
        const float off = std::atan2(dir_x_ * in.ay - dir_y_ * in.ax, dir_x_ * in.ax + dir_y_ * in.ay);
        const float turn = std::clamp(off, -t.key_turn, t.key_turn), cs = std::cos(turn), sn = std::sin(turn);
        const float x = dir_x_ * cs - dir_y_ * sn, y = dir_x_ * sn + dir_y_ * cs;
        dir_x_ = x, dir_y_ = y, dir_kept_ = true;
    } else if (in.am > 0) {
        dir_x_ = in.ax, dir_y_ = in.ay, dir_kept_ = true;
    } else if (!dir_kept_) {
        dir_x_ = c.facing_x, dir_y_ = c.facing_y;
        if (const float lx = c.lock_x - ox, ly = c.lock_y - oy, d = std::hypot(lx, ly); c.lock && d > 2.0f) dir_x_ = lx / d, dir_y_ = ly / d;
    }
    // The pen's distance follows the stick's push, from radius_px out to range_px (as Bombs' throws always did),
    // and is kept with the direction for the rest of the hold, so a stick springing back does not pull the aim
    // in either. The mouse's distance is its own for a throw, and only its direction counts for the rest.
    // (A throw goes no further than the stylus: to the screen's edge that way.)
    const float reach = c.throws ? std::min(c.range_px, to_edge(ox, oy, dir_x_, dir_y_)) : c.range_px;
    float dist = std::min(c.radius_px, reach);
    if (c.throws && c.lock && !dir_kept_) dist = std::clamp(std::hypot(c.lock_x - ox, c.lock_y - oy), 0.0f, reach);
    if (in.mouse) {
        dist_kept_ = false;
        if (c.throws) dist = std::clamp(mouse_d, 0.0f, reach);
    } else if (in.am > 0) {
        dist = dist_ = dist + (reach - dist) * in.am;
        dist_kept_ = true;
    } else if (dist_kept_) {
        dist = std::min(dist_, reach);
    }
    float ax = clamp_x(ox + dir_x_ * dist), ay = clamp_y(oy + dir_y_ * dist);
    if (c.target) {
        // On the target itself; one very near for an aim, or beyond the touch screen's edge: further on, or as far as that, that way.
        const float d = std::min(std::max(target_d, c.throws ? 0.0f : c.needs_mic ? c.radius_px : 24.0f), to_edge(clamp_x(c.anchor_x), clamp_y(c.anchor_y), dir_x_, dir_y_));
        ax = clamp_x(c.anchor_x + dir_x_ * d), ay = clamp_y(c.anchor_y + dir_y_ * d);
    }

    if (in.cancel && (in.use || !pen_.idle())) {  // B: the pen up where it is, the blow stopped
        pen_.cancel();
        blow_left_ = turn_left_ = 0, hold_cancelled_ = in.use;
    }
    if (!in.use) hold_cancelled_ = false;
    bool want = false;
    if (c.throws) {
        if (in.use_pressed && !hold_cancelled_) pen_.tap(int(std::lround(ax)), int(std::lround(ay)));
        if (in.quick_pressed)  // (a drop: just under Link, where he stands)
            pen_.tap(int(std::lround(c.anchor_x)), int(std::lround(clamp_y(c.anchor_y + 4.0f))));
    } else {
        if (c.needs_mic && in.use_released && pen_.pen_down() && !hold_cancelled_) blow_left_ = t.blow_frames, turn_left_ = t.turn_frames;
        // (within about 14 degrees; where the game turned the camera, not right behind the player's own blow either, even if he
        // faces it at once: the two would be one blow, and no gust)
        quiet_left_ = c.blowing ? t.blow_gap : std::max(quiet_left_ - 1, 0);
        turned_ = c.camera_turned || (turned_ && !in.use_pressed);
        if (in.use || (dir_x_ * c.facing_x + dir_y_ * c.facing_y > 0.97f && (!turned_ || quiet_left_ == 0))) turn_left_ = 0;
        want = (in.use && !hold_cancelled_) || blow_left_ > 0 || (c.needs_mic && in.keys);
    }
    out.touch = pen_.step(want, ax, ay);
    out.blow = blow_left_ > 0 && turn_left_ == 0 && out.touch.on;
    if (turn_left_ > 0) turn_left_--;
    else if (blow_left_ > 0) blow_left_--;
    if (!in.use && pen_.idle() && blow_left_ == 0)
        dir_kept_ = in.mouse || keys_, dist_kept_ = false;  // (the next hold starts from the facing, at the radius)

    AimHud& h = out.hud;
    h.shown = true;
    h.down = out.touch.on;
    h.x = h.down ? float(out.touch.x) : ax, h.y = h.down ? float(out.touch.y) : ay;
    h.line = true, h.line_x = c.anchor_x, h.line_y = c.anchor_y;
    if (h.down && std::hypot(pen_.pen_x() - ax, pen_.pen_y() - ay) > 1.5f) h.lag = true, h.lag_x = ax, h.lag_y = ay;
    if (c.sight_y < 0) {
        h.far_on = true;
        if (in.mouse && mouse_d > c.radius_px) h.far_x = in.mx, h.far_y = in.my;
        else {
            const float d = dir_y_ < -0.05f ? std::min((c.sight_y - oy) / dir_y_, 320.0f) : 2.0f * c.radius_px;
            h.far_x = ox + dir_x_ * d, h.far_y = oy + dir_y_ * d;
        }
    }
    if (c.throws && c.range_px < AimCtx::kWholeScreen) h.ring = true, h.ring_x = c.anchor_x, h.ring_y = c.anchor_y, h.ring_r = c.range_px;
}

// The nearest of the context's targets within `radius` of (x, y); false: none.
static bool nearest_target(const AimCtx& c, float x, float y, float radius, float& tx, float& ty) {
    float best = radius;
    bool found = false;
    for (int i = 0; i < c.target_count && i < AimCtx::kMaxTargets; i++) {
        const float d = std::hypot(c.target_x[i] - x, c.target_y[i] - y);
        if (d <= best) best = d, tx = c.target_x[i], ty = c.target_y[i], found = true;
    }
    return found;
}

// A stroke by itself (AimCtx::route): the pen down on Link, through each point in turn, resting on it long enough for the
// game to read it, and lifted at the last. The points are where they are now: the camera moves as the path grows. B: the pen
// up at once. True: the pen is wanted down at want_.
bool ItemAim::route_step(const AimCtx& c, const In& in) {
    if (!routing_) {
        routing_ = true, route_had_ = true, leg_ = leg_hold_ = leg_near_ = leg_still_ = 0, leg_off_ = 1e9f;
        drawing_ = walking_back_ = seeded_ = to_lock_ = false, use_drop_ = 0, trail_n_ = 0;
        want_x_ = clamp_x(c.anchor_x), want_y_ = clamp_y(c.anchor_y);
        return true;
    }
    if (in.cancel) return pen_.cancel(), leg_ = AimCtx::kMaxRoute, false;
    // Faster than a hand's stroke, and a frame's rest is enough: the games were seen to take every corner this way.
    constexpr float kRouteStep = 16.0f;
    constexpr int kRouteHold = 1, kRouteNear = 4;
    pen_.set_max_step(kRouteStep);
    if (leg_ >= c.route) return false;
    // A point off the picture: the pen goes as far as the picture does on the straight way there and waits, for the camera
    // follows it, unless that brings the point no nearer.
    constexpr int kRouteStill = 16;
    float to_x = c.route_x[leg_], to_y = c.route_y[leg_];
    const float off = c.route_waits ? std::max({2.0f - to_x, to_x - 253.0f, 2.0f - to_y, to_y - 189.0f, 0.0f}) : 0.0f;
    if (off > 0) {
        const float from_x = leg_ > 0 ? c.route_x[leg_ - 1] : c.anchor_x, from_y = leg_ > 0 ? c.route_y[leg_ - 1] : c.anchor_y;
        float part = 1.0f;
        const auto within = [&part](float from, float way, float least, float most) {
            if (from + way > most) part = std::min(part, std::max(0.0f, most - from) / way);
            else if (from + way < least) part = std::min(part, std::max(0.0f, from - least) / -way);
        };
        within(from_x, to_x - from_x, 4.0f, 251.0f), within(from_y, to_y - from_y, 4.0f, 187.0f);
        to_x = from_x + (to_x - from_x) * part, to_y = from_y + (to_y - from_y) * part;
    }
    const float dx = clamp_x(to_x) - want_x_, dy = clamp_y(to_y) - want_y_, d = std::hypot(dx, dy);
    const float v = std::min(d, pen_.max_step());
    if (d > 0.01f) want_x_ += dx / d * v, want_y_ += dy / d * v;
    const bool there = d - v < 1.0f && std::hypot(pen_.pen_x() - want_x_, pen_.pen_y() - want_y_) < 1.5f;
    leg_hold_ = there ? leg_hold_ + 1 : 0;
    // (an enemy walking on is never quite reached: the pen stays a pixel or two behind)
    leg_near_ = d - v < 1.0f ? leg_near_ + 1 : 0;
    if (off > 0) {
        leg_still_ = off < leg_off_ - 0.25f || !leg_near_ ? 0 : leg_still_ + 1;
        leg_off_ = std::min(leg_off_, off);
        if (leg_still_ < kRouteStill) return true;
    }
    if (leg_hold_ >= kRouteHold || leg_near_ >= kRouteNear) leg_++, leg_hold_ = leg_near_ = leg_still_ = 0, leg_off_ = 1e9f;
    return leg_ < c.route;
}

// Path (the Boomerang, Bombchus): RT pressed seeds the stroke on Link, but the pen stays UP until the player
// first draws - the stick deflecting, or the mouse - when it goes down on Link and the right stick draws at the
// aim speed (as far as it is pushed; LT held, or near a target, slower - and a target near pulls the pen in), or
// the pen chases the mouse; let go: the pen finishes, holds the end and lifts (thrown), or, still only seeded,
// nothing was ever drawn and nothing is thrown. B: the pen walks back to Link and lifts (still seeded: no touch).
void ItemAim::path(const AimCtx& c, const In& in, const AimTuning& t, AimOut& out) {
    bool want = false;
    if (!c.route) route_had_ = false;
    if (routing_ || (c.route && !route_had_)) {
        want = route_step(c, in);
        out.touch = pen_.step(want, want_x_, want_y_);
        if (!want && pen_.idle()) routing_ = false;
        if (out.touch.on) trail_add(float(out.touch.x), float(out.touch.y));
        AimHud& h = out.hud;
        h.shown = h.down = out.touch.on;
        if (h.down) h.x = float(out.touch.x), h.y = float(out.touch.y);
        h.trail = trail_n_;
        std::copy(trail_x_, trail_x_ + trail_n_, h.trail_x);
        std::copy(trail_y_, trail_y_ + trail_n_, h.trail_y);
        return;
    }
    // Locked on to something, the use button with the aim stick at rest draws the way there; a quick press is enough.
    if (in.cancel || in.am > 0 || in.mouse || !c.lock) to_lock_ = false;
    const bool lock_start = c.lock && drawing_ && seeded_ && in.use && !in.cancel && !(in.am > 0) && !in.mouse;
    if (lock_start) to_lock_ = true, seeded_ = false;
    float goal_x = clamp_x(c.lock_x), goal_y = clamp_y(c.lock_y);
    if (goal_x != c.lock_x || goal_y != c.lock_y) {  // (off the touch screen: that way, to the edge)
        const float ox = clamp_x(c.anchor_x), oy = clamp_y(c.anchor_y), dx = c.lock_x - ox, dy = c.lock_y - oy, d = std::max(1.0f, std::hypot(dx, dy));
        const float far = std::min(d, to_edge(ox, oy, dx / d, dy / d));
        goal_x = clamp_x(ox + dx / d * far), goal_y = clamp_y(oy + dy / d * far);
    }
    const float lock_dx = goal_x - want_x_, lock_dy = goal_y - want_y_, lock_d = std::hypot(lock_dx, lock_dy);
    const bool on_way = to_lock_ && (lock_d > 1.5f || std::hypot(pen_.pen_x() - want_x_, pen_.pen_y() - want_y_) > 1.5f);
    if (drawing_) {
        if (in.cancel) walking_back_ = true;
        if (walking_back_) {
            // One frame wanting the start, then let go: the pen gets there first. Still only seeded, the pen
            // never went down, so there is no walk back to emit - the stroke just ends.
            if (!seeded_) want_x_ = pen_.start_x(), want_y_ = pen_.start_y(), want = true;
            drawing_ = false, walking_back_ = false, use_drop_ = 0, seeded_ = false;
        } else if (to_lock_ && (in.use || on_way)) {
            const float v = lock_start ? 0.0f : std::min(lock_d, t.trace_speed);  // (the pen goes down on Link first)
            if (lock_d > 0.01f) want_x_ += lock_dx / lock_d * v, want_y_ += lock_dy / lock_d * v;
            want = true, use_drop_ = 0;
        } else if (!in.use) {
            // A let-go counts only once it has lasted kDipFrames: a flicker of the use input (a trigger
            // chattering at its hysteresis edge) ending the stroke restarts the pen at the anchor after
            // the emitter's lift-and-press dead time, and a flicker every few frames caps the draw at
            // that cycle's few frames of travel - a stub around Link however long the draw is held.
            // While the drop is young the pen stays where it is: down mid-stroke, up while still seeded.
            if (++use_drop_ >= kDipFrames) drawing_ = false, use_drop_ = 0, seeded_ = false;
            else want = !seeded_;
        } else {
            use_drop_ = 0;
            float vx = 0, vy = 0;
            if (in.mouse) {
                want_x_ = in.mx, want_y_ = in.my;
                if (in.mouse_draw) seeded_ = false;  // (drawing: the point is theirs; a hover keeps the pen up)
            } else if (in.am > 0) {
                const float speed = t.trace_speed * in.am * (in.slow ? t.slow_factor : 1.0f);
                vx = in.ax * speed, vy = in.ay * speed;
                // The first deflection: the pen goes down on Link this frame (want_ is still the anchor it
                // rode, below) and the stick's travel starts next frame, so the stroke's first point is
                // Link himself, not a step away from him.
                if (seeded_) vx = 0, vy = 0;
                seeded_ = false;
            }
            // A target near: slower, and drawn in - sideways only while the stick draws on (the path is lined up
            // through its middle but goes on past it, never held there), straight in while the stick rests.
            float sx = 0, sy = 0;
            if (!in.mouse && nearest_target(c, want_x_, want_y_, t.snap_radius, sx, sy)) {
                const float ox = sx - want_x_, oy = sy - want_y_, v = std::hypot(vx, vy);
                if (v > 0.01f) {
                    const float ux = vx / v, uy = vy / v, along = ox * ux + oy * uy;
                    want_x_ += (ox - along * ux) * 0.25f, want_y_ += (oy - along * uy) * 0.25f;
                    vx *= t.slow_factor, vy *= t.slow_factor;
                } else {
                    want_x_ += ox * 0.25f, want_y_ += oy * 0.25f;
                }
            }
            want_x_ = clamp_x(want_x_ + vx), want_y_ = clamp_y(want_y_ + vy);
            // A stroke not yet drawn is only its seed, and no pen is delivered for it. The anchor is Link's
            // image under the camera of the moment: the draw view eases after the press, and once a path
            // grows the guest camera pans to frame it, carrying Link's image with it. A pen latched at the
            // press denotes another world point once the camera settles, and the guest's path runs off to
            // it; a pen riding the anchor trails Link's image by the emitter's lag, on the side the path
            // is growing, and the guest extends the path toward it - either way a neutral press draws the
            // full diagonal to the corner (both flown, Dec 20). With the pen up there is no path and no
            // pan: want_ keeps to the anchor for the HUD's seed point, and the first deflection puts the
            // pen down on Link under a settled camera.
            if (seeded_ && c.anchor_valid) want_x_ = clamp_x(c.anchor_x), want_y_ = clamp_y(c.anchor_y);
            want = !seeded_;
        }
    } else if (in.use_pressed) {
        drawing_ = true, walking_back_ = false, use_drop_ = 0, to_lock_ = false;
        want_x_ = clamp_x(c.anchor_x), want_y_ = clamp_y(c.anchor_y);
        // A direction already held (or the mouse already drawing) is the player drawing from the press:
        // the pen goes down at once, as it always has. Neutral: seeded, the pen up until they draw.
        seeded_ = !(in.am > 0 || in.mouse_draw);
        if (in.mouse_draw) want_x_ = clamp_x(in.mx), want_y_ = clamp_y(in.my);
        want = !seeded_;
        trail_n_ = 0;
    }
    out.touch = pen_.step(want, want_x_, want_y_);
    if (out.touch.on) trail_add(float(out.touch.x), float(out.touch.y));
    else if (pen_.idle() && !drawing_) trail_n_ = 0;

    AimHud& h = out.hud;
    h.shown = true;
    h.down = out.touch.on;
    if (h.down) h.x = float(out.touch.x), h.y = float(out.touch.y);
    else if (drawing_) h.x = want_x_, h.y = want_y_;
    else h.x = clamp_x(c.anchor_x), h.y = clamp_y(c.anchor_y);  // (where the pen goes down)
    if (h.down && std::hypot(pen_.pen_x() - want_x_, pen_.pen_y() - want_y_) > 1.5f)
        h.lag = true, h.lag_x = want_x_, h.lag_y = want_y_;
    h.trail = trail_n_;
    std::copy(trail_x_, trail_x_ + trail_n_, h.trail_x);
    std::copy(trail_y_, trail_y_ + trail_n_, h.trail_y);
}
// The reticle: placed in front of Link when the item comes out; while the pen is up it is kept from Link (it follows
// him), the screen its only fence; while it is down (`fixed`) it is a point on the screen. The stick
// moves it at the aim speed; the mouse puts it where it is.
void ItemAim::move_reticle(const AimCtx& c, const In& in, const AimTuning& t, bool fixed) {
    if (!ret_set_) {
        const float d = std::min(c.start_px, c.range_px);
        ret_dx_ = c.facing_x * d, ret_dy_ = c.facing_y * d, ret_set_ = true;
    }
    if (fixed) {
        const float bx = want_x_, by = want_y_;
        if (c.target) {  // (the pen stays where it went down, unless it is drawn on to a second target)
            if (c.route) want_x_ = c.route_x[0], want_y_ = c.route_y[0];
        } else if (in.mouse) want_x_ = in.mx, want_y_ = in.my;
        else if (in.am > 0) want_x_ += in.ax * t.reticle_speed * in.am, want_y_ += in.ay * t.reticle_speed * in.am;
        want_x_ = clamp_x(want_x_), want_y_ = clamp_y(want_y_);
        if (std::hypot(want_x_ - bx, want_y_ - by) > 0.25f) held_moved_ = true;
        return;
    }
    if (c.target) {
        ret_kept_ = false, ret_dx_ = c.lock_x - c.anchor_x, ret_dy_ = c.lock_y - c.anchor_y;
        want_x_ = clamp_x(c.lock_x), want_y_ = clamp_y(c.lock_y);
        return;
    }
    if (in.mouse || in.am > 0) ret_kept_ = true;
    else if (c.lock && !ret_kept_) ret_dx_ = c.lock_x - c.anchor_x, ret_dy_ = c.lock_y - c.anchor_y;
    if (in.mouse) ret_dx_ = in.mx - c.anchor_x, ret_dy_ = in.my - c.anchor_y;
    else if (in.am > 0) ret_dx_ += in.ax * t.reticle_speed * in.am, ret_dy_ += in.ay * t.reticle_speed * in.am;
    want_x_ = clamp_x(c.anchor_x + ret_dx_), want_y_ = clamp_y(c.anchor_y + ret_dy_);
    // (the screen is the only fence, for the stick as for the mouse: the reach is the game's own to apply, and
    // the ring drawn for it is a guide. The offset is kept to the point shown, so a reticle rested on the
    // screen's edge answers at once when the stick comes back the other way.)
    ret_dx_ = want_x_ - c.anchor_x, ret_dy_ = want_y_ - c.anchor_y;
}

// Reticle (the Grappling Hook, the Hammer, the Shovel, the Whip): RT tapped is a 4-frame tap at the reticle (a peg,
// a switch, a dig, a crack of the whip). RT held: the pen down there; moved while held, it drags from there to where
// the reticle goes, and lifts there when let go - a tightrope from one peg to the next, the first one marked. The
// Hammer (`hold_charges`): held, the pen stays put whatever the stick does (a charge, never a drag). LT: the reticle
// to the nearest target if the game gives any, else a tap just in front of Link. B: the pen back to where it went
// down, and up.
void ItemAim::reticle(const AimCtx& c, const In& in, const AimTuning& t, AimOut& out) {
    bool want = false;
    if (drawing_) {
        held_frames_++;
        if (in.cancel) walking_back_ = true;
        if (walking_back_) {
            want_x_ = pen_.start_x(), want_y_ = pen_.start_y();
            want = true, drawing_ = false, tap_left_ = 0;
        } else if (!in.use) {
            drawing_ = false;
            if (!held_moved_) tap_left_ = std::max(0, StrokeEmitter::kTap - held_frames_);  // (a quick press: a tap)
            want = tap_left_ > 0;
        } else {
            if (!c.hold_charges) move_reticle(c, in, t, true);
            want = true;
        }
    } else if (tap_left_ > 0) {
        tap_left_--;
        want = tap_left_ > 0;
    } else {
        if (pen_.idle()) {
            if (held_moved_) {  // (a drag over: the reticle stays where it ended, from Link)
                ret_dx_ = want_x_ - c.anchor_x, ret_dy_ = want_y_ - c.anchor_y;
                held_moved_ = false;
            }
            move_reticle(c, in, t, false);
        }
        if (in.use_pressed) {
            drawing_ = true, walking_back_ = false, held_moved_ = false, held_frames_ = 0;
            want = true;
        } else if (in.quick_pressed) {
            float sx = 0, sy = 0;
            if (nearest_target(c, want_x_, want_y_, 1e9f, sx, sy))
                ret_dx_ = sx - c.anchor_x, ret_dy_ = sy - c.anchor_y, want_x_ = sx, want_y_ = sy;
            else
                pen_.tap(int(std::lround(clamp_x(c.anchor_x + c.facing_x * 16.0f))),
                         int(std::lround(clamp_y(c.anchor_y + c.facing_y * 16.0f))));
        }
    }
    out.touch = pen_.step(want, want_x_, want_y_);

    AimHud& h = out.hud;
    h.shown = true;
    h.down = out.touch.on;
    h.x = h.down ? float(out.touch.x) : want_x_, h.y = h.down ? float(out.touch.y) : want_y_;
    if (h.down && pen_.moved()) h.mark = true, h.mark_x = pen_.start_x(), h.mark_y = pen_.start_y();
    if (h.down && std::hypot(pen_.pen_x() - want_x_, pen_.pen_y() - want_y_) > 1.5f)
        h.lag = true, h.lag_x = want_x_, h.lag_y = want_y_;
    if (!h.down) {
        h.line = true, h.line_x = c.anchor_x, h.line_y = c.anchor_y;
        h.ring = true, h.ring_x = c.anchor_x, h.ring_y = c.anchor_y, h.ring_r = c.range_px;
    }
}
// Brush (the Sand Wand): the reticle as Reticle's; RT held paints - the pen down at the reticle, the right stick (or
// the mouse) drawing on, screen fixed - and let go it lifts where it got to. Link walks meanwhile only if the item lets
// him (`move_while_down`). LT: Self-Lift, a tap just under Link's feet. B: the pen up where it is.
void ItemAim::brush(const AimCtx& c, const In& in, const AimTuning& t, AimOut& out) {
    bool want = false;
    if (drawing_) {
        if (in.cancel) pen_.cancel(), drawing_ = false;
        else if (!in.use) drawing_ = false;
        else move_reticle(c, in, t, true), want = true;
    } else {
        if (pen_.idle()) {
            if (held_moved_) {  // (the reticle stays where the painting ended)
                ret_dx_ = want_x_ - c.anchor_x, ret_dy_ = want_y_ - c.anchor_y;
                held_moved_ = false;
            }
            move_reticle(c, in, t, false);
        }
        if (in.use_pressed) {
            drawing_ = true, held_moved_ = false;
            want = true;
            trail_n_ = 0;
        } else if (in.quick_pressed) {
            pen_.tap(int(std::lround(clamp_x(c.anchor_x))), int(std::lround(clamp_y(c.anchor_y + 6.0f))));
        }
    }
    out.touch = pen_.step(want, want_x_, want_y_);
    if (out.touch.on && drawing_) trail_add(float(out.touch.x), float(out.touch.y));
    else if (pen_.idle() && !drawing_) trail_n_ = 0;

    AimHud& h = out.hud;
    h.shown = true;
    h.down = out.touch.on;
    h.x = h.down ? float(out.touch.x) : want_x_, h.y = h.down ? float(out.touch.y) : want_y_;
    if (h.down && std::hypot(pen_.pen_x() - want_x_, pen_.pen_y() - want_y_) > 1.5f)
        h.lag = true, h.lag_x = want_x_, h.lag_y = want_y_;
    if (!h.down) h.ring = true, h.ring_x = c.anchor_x, h.ring_y = c.anchor_y, h.ring_r = c.range_px;
    h.trail = trail_n_;
    std::copy(trail_x_, trail_x_ + trail_n_, h.trail_x);
    std::copy(trail_y_, trail_y_ + trail_n_, h.trail_y);
}

}  // namespace ntr
