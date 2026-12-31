#pragma once

#include "third_person_camera.hpp"

#include <string>
#include <string_view>

namespace remaster::camera {

// Canonical settings keys (all default to Classic / OFF for 0.0 ms parity).
inline constexpr std::string_view kKeyThirdPersonMode = "camera.third_person_mode";
inline constexpr std::string_view kKeyThirdPersonFov = "camera.third_person_fov";
inline constexpr std::string_view kKeyThirdPersonDistance = "camera.third_person_distance";
inline constexpr std::string_view kKeyThirdPersonInvertX = "camera.third_person_invert_x";
inline constexpr std::string_view kKeyThirdPersonInvertY = "camera.third_person_invert_y";
inline constexpr std::string_view kKeyThirdPersonLetterbox = "camera.third_person_letterbox";

// Converts raw integer menu/INI values safely into CameraStyleMode (invalid -> ClassicTopDown).
CameraStyleMode ModeFromInt(int raw) noexcept;
int ModeToInt(CameraStyleMode mode) noexcept;
const char* ModeDisplayLabel(CameraStyleMode mode) noexcept;

// Clamps every tunable parameter into safe runtime ranges.
ThirdPersonCameraConfig SanitizeConfig(ThirdPersonCameraConfig cfg) noexcept;

// Applies a single key=value pair from settings.ini or CLI flags. Returns true if key matched.
bool ApplyConfigKeyValue(ThirdPersonCameraConfig& cfg,
                         std::string_view key,
                         std::string_view value) noexcept;

// Serializes the config into stable INI lines for settings persistence.
std::string SerializeConfigIni(const ThirdPersonCameraConfig& cfg);

} // namespace remaster::camera
