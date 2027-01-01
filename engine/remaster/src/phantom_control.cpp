// Direct control of a possessed Phantom (phantom_control.hpp).
#include "phantom_control.hpp"

#include <algorithm>
#include <cmath>

namespace ntr::remaster {

namespace {
float dist2(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dz = a.z - b.z;
    return dx * dx + dz * dz;
}
constexpr float kBeside = 3.0f;      // units: a switch her attack strikes
constexpr float kSendAhead = 6.0f;   // units: a send with nothing in the cone
constexpr float kPenSpeed = 0.12f;   // units a frame at full tilt (about 7 a second)
constexpr float kDragPixels = 8.0f;  // a right button moved less than this is a click
constexpr float kPickPixels = 16.0f;
constexpr float kLeaves = 1.2f;  // units: a drag begun on her adds nothing until it is this far from her
}  // namespace

const char* phantom_form_name(PhantomForm f) {
    switch (f) {
        case PhantomForm::Normal: return "Phantom";
        case PhantomForm::Torch: return "Torch Phantom";
        case PhantomForm::Warp: return "Warp Phantom";
        case PhantomForm::Wrecker: return "Wrecker Phantom";
        case PhantomForm::Herself: return "herself";
        default: return "";
    }
}

const char* phantom_state_name(PhantomState s) {
    switch (s) {
        case PhantomState::LinkActive: return "LinkActive";
        case PhantomState::ZeldaDirect: return "ZeldaDirect";
        case PhantomState::ZeldaTacticalPath: return "ZeldaTacticalPath";
        default: return "Off";
    }
}

CompanionContext companion_of(const PhantomContext& c, int eyes) {
    CompanionContext o;
    switch (c.form) {
        case PhantomForm::Normal: o.kind = CompanionKind::StPhantomNormal; break;
        case PhantomForm::Torch: o.kind = CompanionKind::StPhantomTorch; break;
        case PhantomForm::Warp: o.kind = CompanionKind::StPhantomWarp; break;
        case PhantomForm::Wrecker: o.kind = CompanionKind::StPhantomWrecker; break;
        case PhantomForm::Herself: o.kind = CompanionKind::StZelda; break;
        default: break;
    }
    o.can_control_now = can_control_phantom_now(c) && o.kind != CompanionKind::None;
    o.is_companion_active = c.view_on_her;
    o.is_link_mounted = c.link_riding;
    o.is_busy_or_locked = c.busy || c.link_hurt;
    o.available_warp_eyes = c.form == PhantomForm::Warp ? eyes : 0;
    return o;
}

CompanionContext IPhantomControlAdapter::companion() {
    const PhantomContext c = context();
    int eyes = 0;
    if (can_control_phantom_now(c) && c.form == PhantomForm::Warp) {
        std::vector<PhantomTarget> t;
        targets(c, t);
        for (const PhantomTarget& e : t) eyes += e.kind == PhantomTargetKind::Eye;
    }
    return companion_of(c, eyes);
}

PhantomGate phantom_gate(const PhantomContext& c) {
    if (!c.build_ok) return PhantomGate::Build;
    if (c.cutscene) return PhantomGate::Cutscene;
    if (c.loading) return PhantomGate::Loading;
    if (!c.on_foot) return PhantomGate::Scene;
    if (!c.ui_free) return PhantomGate::Interface;
    if (!c.zelda) return PhantomGate::NoZelda;
    if (!c.possessing || c.form == PhantomForm::None) return PhantomGate::NotInPhantom;
    return PhantomGate::Open;
}

const PhantomTarget* eye_towards(const std::vector<PhantomTarget>& eyes, const PhantomTarget& from, float dx, float dz) {
    const PhantomTarget* best = nullptr;
    float best_score = 1e9f;
    for (const PhantomTarget& t : eyes) {
        if (t.id == from.id) continue;
        const float vx = t.pos.x - from.pos.x, vz = t.pos.z - from.pos.z, d = std::sqrt(vx * vx + vz * vz);
        if (d < 1e-3f) continue;
        const float along = (vx * dx + vz * dz) / d;
        if (along < 0.35f) continue;
        const float score = d * (2.0f - along);
        if (score < best_score) best_score = score, best = &t;
    }
    return best;
}

const PhantomTarget* target_in_cone(const std::vector<PhantomTarget>& targets, const Vec3& at, float dx, float dz,
                                    float reach, float cos_half) {
    const PhantomTarget* best = nullptr;
    float best_score = 1e9f;
    for (const PhantomTarget& t : targets) {
        const float vx = t.pos.x - at.x, vz = t.pos.z - at.z, d = std::sqrt(vx * vx + vz * vz);
        if (d > reach || std::fabs(t.pos.y - at.y) > 4.0f) continue;
        const float along = d < 0.5f ? 1.0f : (vx * dx + vz * dz) / d;
        if (along < cos_half) continue;
        const float score = d * (2.0f - along);
        if (score < best_score) best_score = score, best = &t;
    }
    return best;
}

const PhantomTarget* PhantomControlController::nearest_pixel(float px, float py, float within) const {
    const PhantomTarget* best = nullptr;
    float best_d = within * within;
    for (const PhantomTarget& t : targets_) {
        const float dx = t.sx - px, dy = t.sy - py, d = dx * dx + dy * dy;
        if (t.projected && d <= best_d) best_d = d, best = &t;
    }
    return best;
}

void PhantomControlController::leave(IPhantomControlAdapter& a) {
    if (rolling_) a.roll(false);
    if (shield_) a.shield(false);
    if (steering_ || state_ == PhantomState::ZeldaTacticalPath) a.stop();
    steering_ = rolling_ = shield_ = false;
    eye_mode_ = false, mouse_path_ = false, mouse_down_ = false;
    path_.clear();
}

void PhantomControlController::give_to(IPhantomControlAdapter& a, PhantomState s, PhantomOutput& out) {
    if (s == state_) return;
    leave(a);
    state_ = s;
    out.swapped = true;
    a.focus(s == PhantomState::ZeldaDirect);
}

void PhantomControlController::extend_path(Vec3 to) {
    if (path_.empty()) return;
    while (path_.size() < kMaxPoints) {
        const Vec3 from = path_.back();
        const float d = std::sqrt(dist2(from, to));
        if (d < kPointGap) return;
        const float k = kPointGap / d;
        path_.push_back({from.x + (to.x - from.x) * k, to.y, from.z + (to.z - from.z) * k});
    }
}

void PhantomControlController::end_path(Vec3 to) {
    extend_path(to);
    if (!path_.empty() && path_.size() < kMaxPoints && dist2(path_.back(), to) > 0.01f) path_.push_back(to);
}

void PhantomControlController::send(IPhantomControlAdapter& a, const PhantomContext& c, float dx, float dz) {
    if (const PhantomTarget* t = target_in_cone(targets_, c.link, dx, dz)) {
        if (t->kind == PhantomTargetKind::Eye) a.warp_to(*t);
        else a.act_on(*t);
        return;
    }
    path_.assign(1, c.her);
    extend_path({c.link.x + dx * kSendAhead, c.her.y, c.link.z + dz * kSendAhead});
    if (path_.size() > 1) a.walk_path(path_);
    path_.clear();
}

// The right button: a click on a thing uses it, on the ground sends her there; a drag draws her path.
bool PhantomControlController::mouse(IPhantomControlAdapter& a, const PhantomInput& in, const PhantomContext& c,
                                     PhantomOutput& out) {
    const bool down = in.mouse && in.right_button, was = mouse_down_;
    if (down && !was) {
        if (prev_.right_button) return false;  // (pressed outside the picture)
        mouse_down_ = true, mouse_path_ = false, down_x_ = in.mx, down_y_ = in.my;
        return false;
    }
    if (!was) return false;
    Vec3 g;
    if (in.right_button) {
        if (!in.mouse) return mouse_path_;
        if (!mouse_path_ && std::hypot(in.mx - down_x_, in.my - down_y_) >= kDragPixels) {
            mouse_path_ = true, pen_ = c.her, pen_down_ = false, path_.assign(1, c.her);
        }
        if (!mouse_path_) return false;
        if (c.form == PhantomForm::Herself) {
            if (a.ground_at(in.mx, in.my, g)) pen_.x = g.x, pen_.z = g.z;
            a.follow_pen(pen_, !pen_down_), pen_down_ = true;
            if (path_.size() > 1 || dist2(pen_, c.her) > kLeaves * kLeaves) extend_path(pen_), drag_end_ = pen_;
        } else if (a.ground_at(in.mx, in.my, g) && (path_.size() > 1 || dist2(g, c.her) > kLeaves * kLeaves)) extend_path(g), drag_end_ = g;
        a.draw_path(path_);
        out.state = PhantomState::ZeldaTacticalPath;
        return true;
    }
    mouse_down_ = false;
    if (mouse_path_) {
        mouse_path_ = false;
        const PhantomTarget* t = nearest_pixel(prev_.mx, prev_.my, kPickPixels);
        if (path_.size() > 1) end_path(drag_end_), a.walk_path(path_);
        else if (t) a.act_on(*t);
        else a.stop();
        path_.clear();
        return true;
    }
    if (const PhantomTarget* t = nearest_pixel(down_x_, down_y_, kPickPixels)) {
        if (t->kind == PhantomTargetKind::Eye) a.warp_to(*t);
        else a.act_on(*t);
    } else if (a.ground_at(down_x_, down_y_, g)) {
        path_.assign(1, c.her);
        end_path(g);
        if (path_.size() > 1) a.walk_path(path_);
        path_.clear();
    }
    return true;
}

void PhantomControlController::link_active(IPhantomControlAdapter& a, const PhantomInput& in, const PhantomContext& c,
                                           PhantomOutput& out) {
    const float mag = std::hypot(in.lx, in.ly);
    if (c.view_on_her && !in.swap && (mag > kDead || (in.attack && !prev_.attack))) a.focus(false);  // (Link moves: back to him)
    if (mouse(a, in, c, out)) return;
    if (in.swap && mag > kDead && !c.busy) {  // held and steered: the stick is the pen
        used_ = true;
        state_ = PhantomState::ZeldaTacticalPath, back_ = PhantomState::LinkActive;
        path_.assign(1, c.her);
        return;
    }
    const bool held = in.hold_call && in.swap && !used_ && held_ == kTap;
    if (held) used_ = true;
    const bool call = (in.call && !prev_.call) || held, stay = in.stay && !prev_.stay, go = in.go && !prev_.go;
    if (in.call || in.stay || in.go) used_ = used_ || in.swap;
    out.takes_dpad = in.swap;
    if (c.busy) return;
    if (stay) a.stop();
    else if (call) a.call();
    else if (go) {
        float dx = c.link_dx, dz = c.link_dz;
        if (const float r = std::hypot(in.rx, in.ry); r > kDead) a.ground_dir(in.rx / r, in.ry / r, dx, dz);
        send(a, c, dx, dz);
    }
    if (in.swap) {  // (what a send would use)
        if (const PhantomTarget* t = target_in_cone(targets_, c.link, c.link_dx, c.link_dz)) out.has_marker = true, out.marker = *t;
    }
}

void PhantomControlController::choose_eye(IPhantomControlAdapter& a, const PhantomInput& in, const PhantomContext& c,
                                          PhantomOutput& out) {
    std::vector<PhantomTarget> eyes;
    for (const PhantomTarget& t : targets_)
        if (t.kind == PhantomTargetKind::Eye) eyes.push_back(t);
    const auto now = std::find_if(eyes.begin(), eyes.end(), [&](const PhantomTarget& t) { return t.id == eye_; });
    if (eyes.empty() || (in.attack && !prev_.attack)) {
        eye_mode_ = false;
        return;
    }
    size_t at = size_t(now - eyes.begin());
    if (now == eyes.end())  // the nearest to her first
        at = size_t(std::min_element(eyes.begin(), eyes.end(), [&](const PhantomTarget& p, const PhantomTarget& q) {
                        return dist2(p.pos, c.her) < dist2(q.pos, c.her);
                    }) - eyes.begin());
    else if (in.eyes && !prev_.eyes) at = (at + 1) % eyes.size();
    const float r = std::hypot(in.rx, in.ry);
    if (r > 0.6f && !eye_flick_) {
        eye_flick_ = true;
        float dx = 0, dz = 1;
        a.ground_dir(in.rx / r, in.ry / r, dx, dz);
        if (const PhantomTarget* t = eye_towards(eyes, eyes[at], dx, dz)) at = size_t(t - eyes.data());
    } else if (r < 0.35f) {
        eye_flick_ = false;
    }
    eye_ = eyes[at].id;
    out.aiming_eye = out.takes_camera = true;
    out.has_marker = true, out.marker = eyes[at];
    if (in.action && !prev_.action) {
        a.warp_to(eyes[at]);
        eye_mode_ = false;
    }
}

// A crystal switch at her side, which her swing alone does not trigger (the game has her strike one she is sent to).
// None with an enemy as near: then she swings.
const PhantomTarget* PhantomControlController::beside(IPhantomControlAdapter& a, const PhantomInput& in,
                                                      const PhantomContext& c) const {
    const float mag = std::hypot(in.lx, in.ly);
    float dx = 0, dz = 0;
    if (mag > kDead) a.ground_dir(in.lx / mag, in.ly / mag, dx, dz);
    const PhantomTarget* best = nullptr;
    float best_d = kBeside;
    for (const PhantomTarget& t : targets_) {
        const float vx = t.pos.x - c.her.x, vz = t.pos.z - c.her.z, d = std::hypot(vx, vz);
        if (d > kBeside || std::fabs(t.pos.y - c.her.y) > 2.0f) continue;
        if (t.kind == PhantomTargetKind::Enemy || t.kind == PhantomTargetKind::Phantom) return nullptr;
        if (t.kind != PhantomTargetKind::Switch || d > best_d) continue;
        if (mag > kDead && d > 0.5f && vx * dx + vz * dz < 0) continue;  // (behind her)
        best = &t, best_d = d;
    }
    return best;
}

void PhantomControlController::zelda_direct(IPhantomControlAdapter& a, const PhantomInput& in, const PhantomContext& c,
                                            PhantomOutput& out) {
    out.takes_stick = out.takes_attack = true;
    out.takes_eyes = c.form == PhantomForm::Warp;
    const float mag = std::hypot(in.lx, in.ly);
    if (mouse(a, in, c, out)) {
        steering_ = false;
        return;
    }
    if (c.busy) {  // (she cannot be told anything: what was held is let go, and taken up again after)
        if (rolling_) a.roll(false);
        if (shield_) a.shield(false);
        steering_ = rolling_ = shield_ = false;
        return;
    }
    const bool herself = c.form == PhantomForm::Herself;  // (no sword, no shield)
    // The shield: she stands behind it, facing as she did.
    const bool shield = !herself && (in.shield || (in.swap && in.swap_is_shield && held_ >= kShieldAfter));
    if (shield != shield_) a.shield(shield);
    shield_ = shield;
    if (shield && in.swap) used_ = true;
    if (shield) {
        steering_ = false;
        return;
    }
    // A Warp Phantom's eyes.
    if (c.form == PhantomForm::Warp && in.eyes && !prev_.eyes && !eye_mode_) {
        eye_mode_ = true, eye_ = 0, eye_flick_ = false;
        prev_.action = in.action;
        if (steering_) a.stop();
        steering_ = false;
    }
    if (eye_mode_) {
        choose_eye(a, in, c, out);
        if (eye_mode_ || out.has_marker) return;  // (B leaves the choice without a swing)
        if (in.attack) return;
    }
    // Her attack: a Wrecker rolls as long as it is held.
    if (c.form == PhantomForm::Wrecker) {
        if (in.attack != rolling_) a.roll(in.attack);
        rolling_ = in.attack;
    } else if (in.attack && !prev_.attack && !herself) {
        if (const PhantomTarget* t = beside(a, in, c)) a.act_on(*t);
        else a.attack();
        steering_ = false;
        return;
    }
    // Aboard: A with the stick pushed is Link's jump off.
    if (c.link_riding && in.action && !prev_.action && mag > kDead) {
        steering_ = false;
        a.hop_off(in.lx / mag, in.ly / mag);
        return;
    }
    // The thing A uses: the way the stick points, else the nearest to her. (Aboard, A is only the jump.)
    float dx = 0, dz = 0;
    if (mag > kDead) a.ground_dir(in.lx / mag, in.ly / mag, dx, dz);
    if (const PhantomTarget* t = c.link_riding ? nullptr : target_in_cone(targets_, c.her, dx, dz, 14.0f, mag > kDead ? 0.5f : -2.0f);
        t && t->kind != PhantomTargetKind::Eye) {
        out.has_marker = true, out.marker = *t;
        if (in.action && !prev_.action) {
            a.act_on(*t);
            steering_ = false;
            return;
        }
    }
    if (mag > kDead) {
        steering_ = true;
        // (She moves: the view is hers, as it is Link's when he does. The game may have taken it back since the swap, and
        // she walked off the picture. Aboard it stays Link's: they are in one place.)
        if (!c.view_on_her && !c.link_riding) a.focus(true);
        a.steer(dx, dz, std::min(mag, 1.0f));
    } else if (steering_) {
        steering_ = false;
        a.stop();
    }
}

PhantomOutput PhantomControlController::step(IPhantomControlAdapter& a, const PhantomInput& in, bool enabled) {
    PhantomOutput out;
    const auto finish = [&]() {
        prev_ = in;
        if (out.state == PhantomState::Off) out.state = state_;
        return out;
    };
    if (!enabled) {
        if (state_ != PhantomState::Off) leave(a), state_ = PhantomState::Off, out.swapped = true;
        held_ = 0;
        return finish();
    }
    const PhantomContext c = a.context();
    const bool moved = scene_ >= 0 && (c.scene != scene_ || c.room != room_);
    scene_ = c.scene, room_ = c.room;
    if (const PhantomGate g = phantom_gate(c); g != PhantomGate::Open || moved) {
        // A message or a menu over the field only pauses her; anything else gives the stick back to Link.
        if (g == PhantomGate::Interface && !moved && state_ == PhantomState::ZeldaDirect) {
            leave(a);
            PhantomOutput idle;
            idle.state = PhantomState::ZeldaDirect;
            prev_ = in, held_ = 0, used_ = true;
            return idle;
        }
        if (state_ != PhantomState::Off) {
            leave(a);
            if (state_ != PhantomState::LinkActive) out.swapped = true, a.focus(false);
        }
        state_ = PhantomState::Off;
        riding_ = false, held_ = 0, used_ = true;  // (a key held across the change is not a tap)
        prev_ = in;
        return out;
    }
    if (state_ == PhantomState::Off) state_ = PhantomState::LinkActive;
    out.form = c.form;
    targets_.clear();
    a.targets(c, targets_);

    if (c.link_hurt && !c.link_riding && state_ != PhantomState::LinkActive) give_to(a, PhantomState::LinkActive, out);
    if (c.link_riding && !riding_) give_to(a, PhantomState::ZeldaDirect, out);
    if (!c.link_riding && riding_) give_to(a, PhantomState::LinkActive, out);
    riding_ = c.link_riding;

    const bool released = !in.swap && prev_.swap;
    if (in.swap) {
        if (!prev_.swap) held_ = 0, used_ = false;
        held_++;
    }
    if (state_ == PhantomState::ZeldaTacticalPath) {  // the pen is down
        out.takes_stick = true;
        const float mag = std::hypot(in.lx, in.ly);
        if (in.swap) {
            if (mag > kDead && !path_.empty() && (c.form != PhantomForm::Herself || path_.size() < kMaxPoints)) {
                float dx = 0, dz = 1;
                a.ground_dir(in.lx / mag, in.ly / mag, dx, dz);
                const float t = (std::min(mag, 1.0f) - kDead) / (1.0f - kDead), s = 0.25f * kPenSpeed + 0.75f * kPenSpeed * t * t;
                pen_.x += dx * s, pen_.z += dz * s;
                if (c.form != PhantomForm::Herself) extend_path(pen_);
            }
            if (c.form == PhantomForm::Herself) a.follow_pen(pen_, !pen_down_), pen_down_ = true, extend_path(pen_);
            a.draw_path(path_);
            for (const PhantomTarget& t : targets_)
                if (dist2(t.pos, pen_) < 1.2f * 1.2f) out.has_marker = true, out.marker = t;
            return finish();
        }
        const PhantomTarget* end = nullptr;
        for (const PhantomTarget& t : targets_)
            if (dist2(t.pos, pen_) < 1.2f * 1.2f) end = &t;
        if (end && end->kind == PhantomTargetKind::Eye) a.warp_to(*end);
        else if (end) a.act_on(*end);
        else if (path_.size() > 1) a.walk_path(path_);
        else a.stop();
        path_.clear();
        state_ = back_;
        held_ = 0;
        return finish();
    }
    if (released && !used_ && held_ < kTap && !c.link_riding) {
        give_to(a, state_ == PhantomState::ZeldaDirect ? PhantomState::LinkActive : PhantomState::ZeldaDirect, out);
        held_ = 0;
        out.takes_stick = true;
        return finish();
    }
    if (!in.swap) held_ = 0;
    if (state_ == PhantomState::ZeldaDirect) zelda_direct(a, in, c, out);
    else link_active(a, in, c, out);
    if (state_ == PhantomState::ZeldaTacticalPath) pen_ = c.her, pen_down_ = false, out.takes_stick = true;
    return finish();
}

}  // namespace ntr::remaster
