#include "ph_minigames.hpp"

#include <algorithm>
#include <cmath>

namespace ph::minigames {

FishingHud read_fishing(const std::vector<ntr::ObjRect>& objs) {
    FishingHud h;
    for (const ntr::ObjRect& o : objs) {
        if (o.affine || o.w() != 16 || o.h() != 16) continue;
        const int tile = o.a2 & 0x3FF;
        if (tile == 0x020 && (o.palette == 10 || o.palette == 11) && (o.x0 == 7 || o.x0 == 233)) h.gauge = true, h.marker = int(o.y0);
        if (tile == 0x050 && o.palette == 7) h.distance = true;  // (the arrow under the number)
    }
    return h;
}

// With a fish on the line: "LET GO!" lifts the stylus, a tense line is pulled until it is safe, and else it reels.
void Fishing::assist(FishingIn& in) {
    if (in.hud.gauge) hud_ = in.hud, hud_age_ = 0;
    else hud_age_ = hud_age_ < 1000 ? hud_age_ + 1 : hud_age_;
    if (hud_age_ > kGaugeGone) {
        tense_ = false;
        return;
    }
    if (hud_.marker >= kTense) tense_ = true;
    if (hud_.marker <= kSafe) tense_ = false;
    if (!in.assist || !in.reel || std::hypot(in.x, in.y) > kPushed) return;
    if (!hud_.distance && hud_.marker < kRed) in.reel = false;
    else if (tense_) in.x = 0.0f, in.y = 1.0f;
}

ntr::TouchPoint Fishing::step(const FishingIn& given) {
    FishingIn in = given;
    if (!in.active) {
        pen_.reset();
        pull_ = Pull::None, reeling_ = false;
        hud_age_ = 1000, tense_ = false;
        return {};
    }
    assist(in);
    constexpr float kHalfPi = 1.5707963f, kTwoPi = 6.2831853f;
    float x = pen_.pen_x(), y = pen_.pen_y();
    const float mag = std::hypot(in.x, in.y);
    if (mag > kPushed) {  // (over the reeling: "PULL!" comes while A is held)
        reeling_ = false;
        if (pull_ == Pull::None) pull_ = Pull::Start, nx_ = in.x / mag, ny_ = in.y / mag;
        // The stroke starts on the far side, so it has its whole length whatever the pen was doing.
        const float sx = kCenterX - nx_ * kPull, sy = kCenterY - ny_ * kPull;
        if (pull_ == Pull::Start && pen_.pen_down() && std::hypot(pen_.pen_x() - sx, pen_.pen_y() - sy) < 1.0f)
            pull_ = Pull::Stroke;
        if (pull_ == Pull::Stroke) nx_ = in.x / mag, ny_ = in.y / mag;  // (held: the rod follows the stick)
        x = pull_ == Pull::Start ? sx : kCenterX + nx_ * kPull;
        y = pull_ == Pull::Start ? sy : kCenterY + ny_ * kPull;
        return pen_.step(true, x, y);
    }
    pull_ = Pull::None;
    if (in.reel) {
        if (!reeling_) reeling_ = true, angle_ = kHalfPi;  // (from the bottom, where a stroke down ends)
        else angle_ = std::fmod(angle_ + kReelTurn, kTwoPi);
        return pen_.step(true, kCenterX + std::cos(angle_) * kReel, kCenterY + std::sin(angle_) * kReel);
    }
    reeling_ = false;
    if (in.leave_pressed) pen_.tap(kBackX, kBackY);
    if (pen_.pen_down()) pen_.cancel();  // ("LET GO!": lifted where it is)
    return pen_.step(false, x, y);
}

bool at_wheel(uint32_t camera_controller, const std::vector<ntr::ObjRect>& touch_objs) {
    if (camera_controller != kWheelCamera) return false;
    for (const ntr::ObjRect& o : touch_objs)  // (the Jump button, bottom centre)
        if (!o.affine && o.y0 >= 160.0f && o.x0 >= 90.0f && o.x0 <= 150.0f) return false;
    return true;
}

ntr::TouchPoint Wheel::step(const WheelIn& in) {
    if (!in.active) return {};
    float off = 0.0f;
    if (in.mouse) {
        off = std::clamp(in.mouse_x - kCenterX, -kReach, kReach);
    } else {
        const float push = std::min(std::fabs(in.x), 1.0f);
        if (push <= kDeadZone) return {};
        off = std::copysign(kLeast + (kReach - kLeast) * (push - kDeadZone) / (1.0f - kDeadZone), in.x);
    }
    return {true, int(std::lround(kCenterX + off)), kY};
}

}  // namespace ph::minigames
