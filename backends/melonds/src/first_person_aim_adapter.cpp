// SPDX-License-Identifier: GPL-3.0-or-later
#include "first_person_aim_adapter.hpp"

#include <utility>

namespace backend::melonds {

namespace {

// PH ItemFlag values matching games/ph/frontend/src/ph_aim.hpp.
constexpr int kPhBoomerang = 2;
constexpr int kPhBow = 5;
constexpr int kPhGrapplingHook = 6;

// ST ItemFlag values matching games/st/frontend/src/st_aim.hpp.
constexpr int kStWhirlwind = 0;
constexpr int kStBoomerang = 1;
constexpr int kStWhip = 2;
constexpr int kStBow = 3;

}  // namespace

remaster::camera::AimGadgetClass MapEquippedItemToAimGadget(
    AimGameId game,
    int item_id,
    bool dual_stake_mode) noexcept {
    using remaster::camera::AimGadgetClass;
    if (game == AimGameId::PhantomHourglass) {
        switch (item_id) {
            case kPhBow:
                return AimGadgetClass::DirectProjectile;
            case kPhGrapplingHook:
                return dual_stake_mode ? AimGadgetClass::DualStakeTether : AimGadgetClass::PointAnchorTether;
            case kPhBoomerang:
                return AimGadgetClass::MultiWaypointPath;
            default:
                return AimGadgetClass::None;
        }
    }
    switch (item_id) {
        case kStBow:
            return AimGadgetClass::DirectProjectile;
        case kStWhirlwind:
            return AimGadgetClass::DirectionalStream;
        case kStWhip:
            return AimGadgetClass::PointAnchorTether;
        case kStBoomerang:
            return AimGadgetClass::MultiWaypointPath;
        default:
            return AimGadgetClass::None;
    }
}

void CandidateTargetListProvider::SetCandidates(std::vector<remaster::camera::AimTargetCandidate> candidates) {
    candidates_ = std::move(candidates);
}

void CandidateTargetListProvider::Clear() noexcept {
    candidates_.clear();
}

void CandidateTargetListProvider::GatherCandidates(
    std::vector<remaster::camera::AimTargetCandidate>& out_candidates) const {
    out_candidates = candidates_;
}

FirstPersonAimAdapter::FirstPersonAimAdapter(const remaster::camera::FirstPersonAimConfig& config)
    : controller_(config) {}

void FirstPersonAimAdapter::SetConfig(const remaster::camera::FirstPersonAimConfig& config) {
    controller_.SetConfig(config);
}

void FirstPersonAimAdapter::Reset() {
    controller_.Reset();
    target_provider_.Clear();
}

void FirstPersonAimAdapter::SetTargetCandidates(std::vector<remaster::camera::AimTargetCandidate> candidates) {
    target_provider_.SetCandidates(std::move(candidates));
}

void FirstPersonAimAdapter::ClearTargetCandidates() noexcept {
    target_provider_.Clear();
}

remaster::camera::FirstPersonAimOutput FirstPersonAimAdapter::UpdateForEquippedItem(
    AimGameId game,
    int item_id,
    bool dual_stake_mode,
    remaster::camera::FirstPersonAimInput input,
    const remaster::camera::IAimRayProvider* ray_provider) {
    input.active_gadget = MapEquippedItemToAimGadget(game, item_id, dual_stake_mode);
    return controller_.Update(input, &target_provider_, ray_provider);
}

remaster::camera::FirstPersonAimHudGeometry FirstPersonAimAdapter::BuildHud(
    const remaster::camera::FirstPersonAimOutput& output,
    float viewport_aspect) const {
    return remaster::camera::BuildFirstPersonAimHudGeometry(output, viewport_aspect);
}

}  // namespace backend::melonds
