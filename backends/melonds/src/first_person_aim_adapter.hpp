// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

#include "first_person_aim.hpp"
#include "first_person_aim_hud.hpp"

namespace backend::melonds {

// Identifies which game's item ID table to map into remaster::camera::AimGadgetClass.
enum class AimGameId : uint8_t {
    PhantomHourglass = 0,
    SpiritTracks = 1,
};

// Maps PH/ST equipped item IDs to the game-agnostic AimGadgetClass.
// PH ItemFlag values (games/ph/frontend/src/ph_aim.hpp):
//   2 = Boomerang, 5 = Bow, 6 = Grappling Hook (dual-stake when dual_stake_mode is true).
// ST ItemFlag values (games/st/frontend/src/st_aim.hpp):
//   0 = Whirlwind, 1 = Boomerang, 2 = Whip, 3 = Bow.
[[nodiscard]] remaster::camera::AimGadgetClass MapEquippedItemToAimGadget(
    AimGameId game,
    int item_id,
    bool dual_stake_mode = false) noexcept;

// Lightweight target provider backed by a caller-populated candidate list.
class CandidateTargetListProvider final : public remaster::camera::IAimTargetProvider {
public:
    void SetCandidates(std::vector<remaster::camera::AimTargetCandidate> candidates);
    void Clear() noexcept;
    void GatherCandidates(std::vector<remaster::camera::AimTargetCandidate>& out_candidates) const override;

private:
    std::vector<remaster::camera::AimTargetCandidate> candidates_;
};

// Backend adapter pairing FirstPersonAimController with PH/ST item IDs,
// candidate targets, and optional raycasting.
class FirstPersonAimAdapter {
public:
    FirstPersonAimAdapter() = default;
    explicit FirstPersonAimAdapter(const remaster::camera::FirstPersonAimConfig& config);

    void SetConfig(const remaster::camera::FirstPersonAimConfig& config);
    [[nodiscard]] const remaster::camera::FirstPersonAimConfig& GetConfig() const noexcept {
        return controller_.GetConfig();
    }

    void Reset();

    void SetTargetCandidates(std::vector<remaster::camera::AimTargetCandidate> candidates);
    void ClearTargetCandidates() noexcept;

    [[nodiscard]] remaster::camera::FirstPersonAimOutput UpdateForEquippedItem(
        AimGameId game,
        int item_id,
        bool dual_stake_mode,
        remaster::camera::FirstPersonAimInput input,
        const remaster::camera::IAimRayProvider* ray_provider = nullptr);

    [[nodiscard]] remaster::camera::FirstPersonAimHudGeometry BuildHud(
        const remaster::camera::FirstPersonAimOutput& output,
        float viewport_aspect) const;

private:
    remaster::camera::FirstPersonAimController controller_;
    CandidateTargetListProvider target_provider_;
};

}  // namespace backend::melonds
