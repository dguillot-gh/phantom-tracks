// Single source of truth for First-Time Setup Wizard and Settings parity.
// Classifies every onboarding option as either Wired (present on origin/main,
// bound directly to a suite_settings key) or PendingIntegration (developed on a
// parallel branch, rendered as a disabled "Coming Soon" placeholder until merged).
//
// Zero melonDS, SDL, or platform-UI dependencies.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ntr::remaster::onboarding {

// Incremented whenever one or more PendingIntegration categories graduate to Wired
// so returning players can optionally be notified in Settings.
inline constexpr uint32_t kCurrentSetupWizardVersion = 1;

// When true, PendingIntegration items appear in the wizard and Settings as clearly
// labeled disabled rows with a "Coming Soon" badge so users never click a broken
// toggle. Flip to false to hide pending items entirely.
inline constexpr bool kShowPendingWizardOptions = true;

enum class SettingAvailability : uint8_t {
    Wired = 0,               // PRESENT_ON_MAIN: reads/writes real suite_settings key
    PendingIntegration = 1,  // PENDING_PARALLEL_PR: non-interactive "Coming Soon" placeholder
};

enum class WizardStep : uint8_t {
    Playstyle = 0,            // Step 1: Classic / Enhanced / Custom
    Visuals = 1,              // Step 2: Visuals & HD Textures
    ControlsAccessibility = 2,// Step 3: Controls, Auto-Solve Puzzles & Accessibility
    AudioQol = 3,             // Step 4: Audio & Quality of Life
    Review = 4,               // Step 5: Review & Launch + live RA status
    Count = 5,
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
    Info = 2,
};

enum class SettingsSection : uint8_t {
    SetupPresets = 0,
    Visuals = 1,
    Controls = 2,
    Accessibility = 3,
    AudioQol = 4,
};

struct FeatureDescriptor {
    const char* id = "";
    const char* setting_key = "";  // Exact suite_settings key when Wired; "" when PendingIntegration
    const char* label = "";
    const char* description = "";
    const char* pending_todo = ""; // Non-empty TODO tag for PendingIntegration items
    WizardStep wizard_step = WizardStep::Visuals;
    SettingsSection settings_section = SettingsSection::Visuals;
    SettingControlKind kind = SettingControlKind::Toggle;
    SettingAvailability availability = SettingAvailability::Wired;
    bool impacts_ra_hardcore = false;
    std::vector<const char*> choices;

    bool is_wired() const { return availability == SettingAvailability::Wired; }
    bool is_pending() const { return availability == SettingAvailability::PendingIntegration; }
};

// Canonical descriptor list shared by the First-Time Setup Wizard and Settings.
const std::vector<FeatureDescriptor>& GetFeatureRegistry();

const FeatureDescriptor* FindFeature(std::string_view id);
std::vector<const FeatureDescriptor*> FeaturesForStep(WizardStep step,
                                                      bool include_pending = kShowPendingWizardOptions);
std::vector<const FeatureDescriptor*> FeaturesForSection(SettingsSection section,
                                                         bool include_pending = kShowPendingWizardOptions);
size_t CountFeaturesByAvailability(SettingAvailability availability);

const char* WizardStepTitle(WizardStep step);
const char* WizardStepSubtitle(WizardStep step);
const char* PlaystylePresetName(PlaystylePreset preset);
const char* PlaystylePresetKey(PlaystylePreset preset);
PlaystylePreset ParsePlaystylePreset(std::string_view value);

}  // namespace ntr::remaster::onboarding
