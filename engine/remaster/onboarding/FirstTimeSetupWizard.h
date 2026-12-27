// Backend-agnostic 5-step First-Time Setup Wizard ("How Do You Want to Play?")
// state machine. Zero SDL, Android JNI, or melonDS dependencies.
//
// Shared by Desktop (pc_launcher.cpp) and tests, and mirrored 1:1 on Android.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "OnboardingRegistry.h"
#include "PlaystylePresets.h"

namespace ntr::remaster::onboarding {

struct PlaystyleCard {
    PlaystylePreset preset = PlaystylePreset::Enhanced;
    std::string title;
    std::string subtitle;
    std::vector<std::string> preview_bullets;
    bool supports_quick_start = true;
};

struct WizardItemView {
    std::string feature_id;
    std::string setting_key;
    std::string label;
    std::string description;
    SettingControlKind kind = SettingControlKind::Toggle;
    SettingAvailability availability = SettingAvailability::Wired;
    bool interactive = true;
    std::string disabled_reason;
    std::string badge;
    std::vector<std::string> choices;
    int chosen = 0;
};

struct ReviewSummary {
    std::string playstyle_name;
    std::string visuals_summary;
    std::string controls_summary;
    std::string accessibility_summary;
    std::string audio_qol_summary;
    RetroAchievementsStatus ra_status;
    bool trigger_asset_bake = false;
};

// Shared 1:1 bindings between OnboardingRegistry descriptors and SuiteSettings fields.
// Returns -1 if the feature is PendingIntegration or unknown.
int ReadFeatureChoiceIndex(const FeatureDescriptor& desc, const SuiteSettings& settings, PlatformProfile profile);

// Writes a choice index to SuiteSettings for a Wired descriptor.
// Returns false without modifying settings if the descriptor is PendingIntegration or locked.
bool ApplyFeatureChoiceIndex(const FeatureDescriptor& desc, int choice_index, SuiteSettings& settings,
                             PlatformProfile profile);

// Builds a WizardItemView for a single descriptor against the given SuiteSettings.
WizardItemView BuildFeatureItemView(const FeatureDescriptor& desc, const SuiteSettings& settings,
                                    PlatformProfile profile);

class FirstTimeSetupWizard {
public:
    void Begin(const SuiteSettings& current, PlatformProfile profile, bool is_rerun = false);

    bool IsActive() const { return active_; }
    bool IsCompleted() const { return completed_; }
    bool WasCancelled() const { return cancelled_; }
    bool IsRerun() const { return is_rerun_; }
    WizardStep CurrentStep() const { return step_; }
    int CurrentStepIndex() const { return static_cast<int>(step_); }
    static constexpr int StepCount() { return static_cast<int>(WizardStep::Count); }

    PlaystylePreset SelectedPreset() const { return selected_preset_; }
    PlatformProfile Profile() const { return profile_; }
    const SuiteSettings& DraftSettings() const { return draft_; }
    const SuiteSettings& FinalSettings() const { return final_; }

    // Step 1 cards with live preview bullets derived from PRESENT_ON_MAIN features.
    std::vector<PlaystyleCard> BuildPlaystyleCards() const;

    // Selects Classic, Enhanced, or Custom on Step 1 and updates draft settings live.
    void SelectPreset(PlaystylePreset preset);

    // Quick Start from Step 1 (Classic or Enhanced): finishes immediately and marks wizard complete.
    bool QuickStartFinish();

    // Advances from Step 1 into Step 2 (Visuals & HD Textures) to fine-tune individual toggles.
    void CustomizeDetails();

    // Navigation between the 5 steps. NextStep() on Review commits and finishes.
    bool NextStep();
    bool PrevStep();
    void GoToStep(WizardStep step);

    // Esc / Back cancel behavior: never traps the user.
    // First-run cancel defaults cleanly to Classic (OFF by default) and marks completed so
    // the player can launch right away or re-run from Settings later.
    // Re-run cancel restores the pre-wizard settings untouched.
    void Cancel();

    // Finalizes draft settings, sets setup_wizard_completed = true and setup_wizard_version.
    void CommitAndFinish();

    // Step 2..4 option items (PendingIntegration items are marked non-interactive with "Coming Soon").
    std::vector<WizardItemView> BuildCurrentStepItems(bool include_pending = kShowPendingWizardOptions) const;
    std::vector<WizardItemView> BuildItemsForStep(WizardStep step,
                                                  bool include_pending = kShowPendingWizardOptions) const;

    // Steps a wired feature by `delta` (-1 / +1). Always returns false for PendingIntegration items.
    bool AdjustFeature(std::string_view feature_id, int delta);

    // Sets a wired feature to an explicit choice index. Always returns false for PendingIntegration items.
    bool SetFeatureChoice(std::string_view feature_id, int choice_index);

    // Step 5 live summary including RetroAchievements Hardcore eligibility and blockers.
    ReviewSummary BuildReviewSummary() const;

    // Returns true once rom-asset-bake-cache graduates from PendingIntegration to Wired and is enabled.
    bool ShouldTriggerAssetBake() const;

private:
    bool active_ = false;
    bool completed_ = false;
    bool cancelled_ = false;
    bool is_rerun_ = false;
    WizardStep step_ = WizardStep::Playstyle;
    PlaystylePreset selected_preset_ = PlaystylePreset::Enhanced;
    PlatformProfile profile_ = PlatformProfile::Desktop;
    SuiteSettings initial_{};
    SuiteSettings draft_{};
    SuiteSettings final_{};
};

}  // namespace ntr::remaster::onboarding
