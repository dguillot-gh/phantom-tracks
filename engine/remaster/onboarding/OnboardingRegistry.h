// Single source of truth for the First-Time Setup screens and Settings parity.
// Every entry maps directly to a real, working setting on main.
// Zero melonDS, SDL, or platform-UI dependencies.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ntr::remaster::onboarding {

inline constexpr uint32_t kCurrentSetupWizardVersion = 2;

// At most four short screens:
//   0: How you play (keyboard & mouse, controller, or touch)
//   1: The look (Classic, or Enhanced for this device)
//   2: Help (none, or individual helpers with a 1-line description)
//   3: Summary (what will change, Start / Change something / Skip)
enum class WizardStep : uint8_t {
    HowYouPlay = 0,
    TheLook = 1,
    Help = 2,
    Summary = 3,
    Count = 4,
};

enum class InputChoice : uint8_t {
    KeyboardMouse = 0,
    Controller = 1,
    Touch = 2,
};

enum class PlaystylePreset : uint8_t {
    Classic = 0,
    Enhanced = 1,
    Custom = 2,
};

enum class PlatformProfile : uint8_t {
    Desktop = 0,
    MobileAndroid = 1,
};

enum class SettingControlKind : uint8_t {
    Toggle = 0,
    Choice = 1,
};

struct FeatureDescriptor {
    const char* id = "";
    const char* setting_key = "";
    const char* label = "";
    const char* description = "";
    WizardStep wizard_step = WizardStep::Help;
    SettingControlKind kind = SettingControlKind::Toggle;
    int default_choice = 0;
    std::vector<const char*> choices;
};

// Canonical descriptor list shared by PC and Android (verified 1:1 by test_onboarding).
const std::vector<FeatureDescriptor>& GetFeatureRegistry();

const FeatureDescriptor* FindFeature(std::string_view id);
std::vector<const FeatureDescriptor*> FeaturesForStep(WizardStep step);

const char* WizardStepTitle(WizardStep step);
const char* WizardStepSubtitle(WizardStep step);
const char* WizardStepPillLabel(WizardStep step);
const char* InputChoiceName(InputChoice choice);
const char* PlaystylePresetName(PlaystylePreset preset);
const char* PlaystylePresetKey(PlaystylePreset preset);
PlaystylePreset ParsePlaystylePreset(std::string_view value);

}  // namespace ntr::remaster::onboarding
