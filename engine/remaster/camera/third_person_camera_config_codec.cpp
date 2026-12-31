#include "third_person_camera_config_codec.hpp"

#include <algorithm>
#include <charconv>
#include <sstream>

namespace remaster::camera {

namespace {

bool ParseInt(std::string_view s, int& out) noexcept {
    if (s.empty()) {
        return false;
    }
    const char* begin = s.data();
    const char* end = s.data() + s.size();
    auto res = std::from_chars(begin, end, out);
    return res.ec == std::errc{} && res.ptr == end;
}

bool ParseFloat(std::string_view s, float& out) noexcept {
    if (s.empty()) {
        return false;
    }
    try {
        std::size_t idx = 0;
        const std::string copy(s);
        const float val = std::stof(copy, &idx);
        if (idx != copy.size()) {
            return false;
        }
        out = val;
        return true;
    } catch (...) {
        return false;
    }
}

bool ParseBool(std::string_view s, bool& out) noexcept {
    if (s == "1" || s == "true" || s == "TRUE" || s == "on" || s == "ON") {
        out = true;
        return true;
    }
    if (s == "0" || s == "false" || s == "FALSE" || s == "off" || s == "OFF") {
        out = false;
        return true;
    }
    return false;
}

} // namespace

CameraStyleMode ModeFromInt(int raw) noexcept {
    switch (raw) {
        case 1:
            return CameraStyleMode::FreeOrbitThirdPerson;
        case 2:
            return CameraStyleMode::OverShoulderLockOn;
        default:
            return CameraStyleMode::ClassicTopDown;
    }
}

int ModeToInt(CameraStyleMode mode) noexcept {
    return static_cast<int>(mode);
}

const char* ModeDisplayLabel(CameraStyleMode mode) noexcept {
    switch (mode) {
        case CameraStyleMode::FreeOrbitThirdPerson:
            return "Free Orbit";
        case CameraStyleMode::OverShoulderLockOn:
            return "Over-Shoulder Lock-On";
        case CameraStyleMode::ClassicTopDown:
        default:
            return "Classic (Off)";
    }
}

ThirdPersonCameraConfig SanitizeConfig(ThirdPersonCameraConfig cfg) noexcept {
    cfg.mode = ModeFromInt(ModeToInt(cfg.mode));
    cfg.min_distance = std::clamp(cfg.min_distance, 0.8f, 4.0f);
    cfg.max_distance = std::clamp(cfg.max_distance, cfg.min_distance + 0.5f, 16.0f);
    cfg.follow_distance = std::clamp(cfg.follow_distance, cfg.min_distance, cfg.max_distance);
    cfg.lock_on_distance = std::clamp(cfg.lock_on_distance, cfg.min_distance, cfg.max_distance);
    cfg.base_vertical_fov_deg = std::clamp(cfg.base_vertical_fov_deg, 35.0f, 85.0f);
    cfg.box_test_fov_scale = std::clamp(cfg.box_test_fov_scale, 1.0f, 2.0f);
    return cfg;
}

bool ApplyConfigKeyValue(ThirdPersonCameraConfig& cfg,
                         std::string_view key,
                         std::string_view value) noexcept {
    if (key == kKeyThirdPersonMode) {
        int raw = 0;
        if (ParseInt(value, raw)) {
            cfg.mode = ModeFromInt(raw);
            return true;
        }
        return false;
    }
    if (key == kKeyThirdPersonFov) {
        float fov = 52.0f;
        if (ParseFloat(value, fov)) {
            cfg.base_vertical_fov_deg = fov;
            cfg = SanitizeConfig(cfg);
            return true;
        }
        return false;
    }
    if (key == kKeyThirdPersonDistance) {
        float dist = 5.2f;
        if (ParseFloat(value, dist)) {
            cfg.follow_distance = dist;
            cfg = SanitizeConfig(cfg);
            return true;
        }
        return false;
    }
    if (key == kKeyThirdPersonInvertX) {
        return ParseBool(value, cfg.invert_x);
    }
    if (key == kKeyThirdPersonInvertY) {
        return ParseBool(value, cfg.invert_y);
    }
    if (key == kKeyThirdPersonLetterbox) {
        return ParseBool(value, cfg.enable_lock_on_letterbox);
    }
    return false;
}

std::string SerializeConfigIni(const ThirdPersonCameraConfig& cfg) {
    const ThirdPersonCameraConfig clean = SanitizeConfig(cfg);
    std::ostringstream oss;
    oss << kKeyThirdPersonMode << "=" << ModeToInt(clean.mode) << "\n";
    oss << kKeyThirdPersonFov << "=" << clean.base_vertical_fov_deg << "\n";
    oss << kKeyThirdPersonDistance << "=" << clean.follow_distance << "\n";
    oss << kKeyThirdPersonInvertX << "=" << (clean.invert_x ? 1 : 0) << "\n";
    oss << kKeyThirdPersonInvertY << "=" << (clean.invert_y ? 1 : 0) << "\n";
    oss << kKeyThirdPersonLetterbox << "=" << (clean.enable_lock_on_letterbox ? 1 : 0) << "\n";
    return oss.str();
}

} // namespace remaster::camera
