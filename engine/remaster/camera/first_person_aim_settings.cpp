// SPDX-License-Identifier: GPL-3.0-or-later
#include "first_person_aim_settings.hpp"

#include <algorithm>
#include <cctype>

namespace remaster::camera {

namespace {

std::string ToLowerAscii(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

}  // namespace

const char* FirstPersonAimModeToIniValue(FirstPersonAimMode mode) noexcept {
    switch (mode) {
        case FirstPersonAimMode::EyeLevelFirstPerson:
            return "eye";
        case FirstPersonAimMode::TightOverShoulder:
            return "shoulder";
        case FirstPersonAimMode::Off:
        default:
            return "off";
    }
}

FirstPersonAimMode ParseFirstPersonAimMode(std::string_view value) noexcept {
    const std::string lower = ToLowerAscii(value);
    if (lower == "1" || lower == "eye" || lower == "first_person" || lower == "fp") {
        return FirstPersonAimMode::EyeLevelFirstPerson;
    }
    if (lower == "2" || lower == "shoulder" || lower == "over_shoulder" || lower == "ots") {
        return FirstPersonAimMode::TightOverShoulder;
    }
    return FirstPersonAimMode::Off;
}

const char* FirstPersonAimModeDisplayName(FirstPersonAimMode mode) noexcept {
    switch (mode) {
        case FirstPersonAimMode::EyeLevelFirstPerson:
            return "Eye-Level (First-Person)";
        case FirstPersonAimMode::TightOverShoulder:
            return "Over-Shoulder Aim";
        case FirstPersonAimMode::Off:
        default:
            return "Classic (Off)";
    }
}

bool TryParseFirstPersonAimCliArg(std::string_view arg, FirstPersonAimMode& out_mode) noexcept {
    constexpr std::string_view kPrefix = "--first-person-aim=";
    if (arg.size() <= kPrefix.size() || arg.substr(0, kPrefix.size()) != kPrefix) {
        return false;
    }
    out_mode = ParseFirstPersonAimMode(arg.substr(kPrefix.size()));
    return true;
}

}  // namespace remaster::camera
