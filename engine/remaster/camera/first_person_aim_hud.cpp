// SPDX-License-Identifier: GPL-3.0-or-later
#include "first_person_aim_hud.hpp"

#include <algorithm>

namespace remaster::camera {

FirstPersonAimHudGeometry BuildFirstPersonAimHudGeometry(
    const FirstPersonAimOutput& aim_output,
    float viewport_aspect) {
    FirstPersonAimHudGeometry hud{};
    const float safe_aspect = std::max(0.1f, viewport_aspect);
    hud.viewport_aspect = safe_aspect;

    if (!aim_output.override_active || aim_output.blend_alpha <= 0.01f) {
        return hud;
    }

    hud.visible = true;
    hud.locked_highlight = aim_output.has_magnetized_target;

    const float alpha = aim_output.blend_alpha;
    const float arm_len_y = hud.locked_highlight ? 0.032f : 0.026f;
    const float arm_thick_y = 0.005f;
    const float gap_y = hud.locked_highlight ? 0.012f : 0.016f;

    const float arm_len_x = arm_len_y / safe_aspect;
    const float arm_thick_x = arm_thick_y / safe_aspect;
    const float gap_x = gap_y / safe_aspect;

    hud.reticle_quads.reserve(5);
    // Left tick
    hud.reticle_quads.push_back({-gap_x - arm_len_x, -arm_thick_y * 0.5f, arm_len_x, arm_thick_y, alpha});
    // Right tick
    hud.reticle_quads.push_back({gap_x, -arm_thick_y * 0.5f, arm_len_x, arm_thick_y, alpha});
    // Bottom tick
    hud.reticle_quads.push_back({-arm_thick_x * 0.5f, -gap_y - arm_len_y, arm_thick_x, arm_len_y, alpha});
    // Top tick
    hud.reticle_quads.push_back({-arm_thick_x * 0.5f, gap_y, arm_thick_x, arm_len_y, alpha});
    // Center dot
    hud.reticle_quads.push_back({-arm_thick_x * 0.6f, -arm_thick_y * 0.6f, arm_thick_x * 1.2f, arm_thick_y * 1.2f, alpha});

    hud.lock_pips.reserve(aim_output.multi_lock_nodes.size());
    uint8_t idx = 1;
    for (const auto& node : aim_output.multi_lock_nodes) {
        if (!node.on_screen) {
            ++idx;
            continue;
        }
        AimHudPipNdc pip{};
        pip.sequence_index = idx++;
        pip.ndc_x = node.screen_ndc_x;
        pip.ndc_y = node.screen_ndc_y;
        pip.radius_y = 0.036f;
        pip.radius_x = pip.radius_y / safe_aspect;
        pip.alpha = alpha;
        hud.lock_pips.push_back(pip);
    }

    return hud;
}

}  // namespace remaster::camera
