#include "companion_control.hpp"

#include <cmath>

namespace ntr::remaster {

const char* companion_kind_name(CompanionKind k) {
    switch (k) {
        case CompanionKind::PhGongoron: return "Gongoron";
        case CompanionKind::StPhantomNormal: return "Phantom";
        case CompanionKind::StPhantomTorch: return "Torch Phantom";
        case CompanionKind::StPhantomWarp: return "Warp Phantom";
        case CompanionKind::StPhantomWrecker: return "Wrecker Phantom";
        case CompanionKind::StZelda: return "Zelda";
        default: return "none";
    }
}

void CompanionControlController::stop(ISwapCompanionAdapter& a) {
    if (strike_ > 0) a.end_strike();
    strike_ = 0, rolled_ = false;
}

CompanionOutput CompanionControlController::step(ISwapCompanionAdapter& a, const CompanionInput& in, bool enabled) {
    CompanionOutput out;
    const CompanionContext c = enabled ? a.companion() : CompanionContext{};
    if (!can_control_companion_now(c)) {
        stop(a);
        reset();
        // (what is held now was meant for something else, and is no press when the gate opens)
        held_ = in.swap ? -1 : 0, prev_ = in;
        return out;
    }
    if (!open_) open_ = true, was_active_ = c.is_companion_active, drop_attack_ = in.attack;
    out.kind = c.kind, out.active = c.is_companion_active;

    if (c.is_companion_active != was_active_) {  // (the game's own portrait swaps too)
        was_active_ = c.is_companion_active;
        out.swapped = true, pending_ = 0, drop_attack_ = in.attack;
        stop(a);
    }

    // The swap, when a short press is let go: LT held is left to others.
    if (in.swap) {
        if (held_ >= 0) held_++;
    } else {
        if (held_ > 0 && held_ <= kTap) pending_ = kPatience;
        held_ = 0;
    }
    if (pending_ > 0) pending_--, a.ask_swap();

    if (!in.attack) drop_attack_ = false;
    if (c.is_companion_active) {
        out.takes_attack = true;
        if (in.attack && !prev_.attack && !drop_attack_) stop(a), strike_ = 1, homing_ = false;
        if (strike_ > 0) {
            rolled_ = rolled_ || c.is_rolling;
            const bool hit = c.is_busy_or_locked || (rolled_ && !c.is_rolling);
            const bool blocked = !rolled_ && strike_ > kWindUp;
            const bool over = strike_ > (homing_ ? kHoming : kStrike) && (homing_ || !in.attack);
            if (hit || blocked || over || pending_ > 0) {
                stop(a);
            } else {
                strike_++, homing_ = a.strike(in.lx, in.ly);
                out.striking = true;
            }
        }
    } else if (drop_attack_) {
        out.takes_attack = true;  // (a B begun as his is not Link's sword)
    }

    const bool pushed = std::hypot(in.rx, in.ry) >= kRest;
    camera_ = (c.is_companion_active && c.is_rolling) || (camera_ && pushed);
    out.takes_camera = camera_;
    prev_ = in;
    return out;
}

}  // namespace ntr::remaster
