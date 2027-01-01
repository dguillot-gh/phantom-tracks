// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "first_person_aim.hpp"

#include <string>
#include <string_view>

namespace remaster::camera {

[[nodiscard]] const char* FirstPersonAimModeToIniValue(FirstPersonAimMode mode) noexcept;
[[nodiscard]] FirstPersonAimMode ParseFirstPersonAimMode(std::string_view value) noexcept;
[[nodiscard]] const char* FirstPersonAimModeDisplayName(FirstPersonAimMode mode) noexcept;

// Parses a CLI flag of the form "--first-person-aim=off|eye|shoulder".
// Returns true if the argument matched and updated out_mode.
[[nodiscard]] bool TryParseFirstPersonAimCliArg(
    std::string_view arg,
    FirstPersonAimMode& out_mode) noexcept;

struct FirstPersonAimIniKeys {
    static constexpr const char* kMode = "camera.first_person_aim";
    static constexpr const char* kMultiLock = "camera.fp_multi_lock";
    static constexpr const char* kMagnetism = "camera.fp_reticle_magnetism";
    static constexpr const char* kHidePlayerMesh = "camera.fp_hide_player_mesh";
    static constexpr const char* kInvertY = "camera.fp_invert_y";
};

}  // namespace remaster::camera
