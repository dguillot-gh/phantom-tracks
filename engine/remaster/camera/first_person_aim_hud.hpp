// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "first_person_aim.hpp"

#include <cstdint>
#include <vector>

namespace remaster::camera {

struct AimHudRectNdc {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float alpha = 1.0f;
};

struct AimHudPipNdc {
    uint8_t sequence_index = 1;  // 1-based lock order
    float ndc_x = 0.0f;
    float ndc_y = 0.0f;
    float radius_x = 0.03f;
    float radius_y = 0.03f;
    float alpha = 1.0f;
};

struct FirstPersonAimHudGeometry {
    bool visible = false;
    bool locked_highlight = false;
    float viewport_aspect = 16.0f / 9.0f;
    // Four crosshair ticks (left, right, top, bottom) + optional center dot.
    std::vector<AimHudRectNdc> reticle_quads;
    std::vector<AimHudPipNdc> lock_pips;
};

// Generates aspect-corrected NDC quads and lock pips for GlPresenter without
// pulling any OpenGL/GLES headers into engine/remaster/.
[[nodiscard]] FirstPersonAimHudGeometry BuildFirstPersonAimHudGeometry(
    const FirstPersonAimOutput& aim_output,
    float viewport_aspect);

}  // namespace remaster::camera
