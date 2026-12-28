// Backend-agnostic 4-screen First-Time Setup state machine.
// Zero SDL, Android JNI, or melonDS dependencies.
//
// Screens:
//   0: How you play (Keyboard & mouse, Controller, or Touch)
//   1: The look (Classic, or Enhanced for this device)
//   2: Help (None, or individual helpers with a 1-line description)
//   3: Summary (shows every setting that will change; Start / Change something / Skip)
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "OnboardingRegistry.h"
#include "PlaystylePresets.h"

namespace ntr::remaster::onboarding {

struct ChoiceCard {
    int choice_index = 0;
    std::string title;
    std::string subtitle;
    std::vector<std::string> bullets;
};

struct WizardItemView {
    std::string feature_id;
    std::string setting_key;
    std::string label;
    std::string description;
    SettingControlKind kind = SettingControlKind::Toggle;
    std::vector<std::string> choices;
    int chosen = 0;
};

struct SettingChange {
    std::string setting_key;
    std::string label;
    std::string from_value;
    std::string to_value;
};

struct SetupSummary {
    std::string input_name;
    std::string look_name;
    std::string help_summary;
    std::vector<SettingChange> changes;
};

// Shared 1:1 bindings between OnboardingRegistry descriptors and SuiteSettings fields.
int ReadFeatureChoiceIndex(const FeatureDescriptor& desc, const SuiteSettings& settings);
bool ApplyFeatureChoiceIndex(const FeatureDescriptor& desc, int choice_index, SuiteSettings& settings,
                             PlatformProfile profile);
WizardItemView BuildFeatureItemView(const FeatureDescriptor& desc, const SuiteSettings& settings);

// Builds a human-readable list of every setting that differs between `before` and `after`.
std::vector<SettingChange> DiffSuiteSettings(const SuiteSettings& before, const SuiteSettings& after);

class FirstTimeSetupWizard {
public:
    void Begin(const SuiteSettings& current, PlatformProfile profile, bool is_rerun = false);

    bool IsActive() const { return active_; }
    bool IsCompleted() const { return completed_; }
    bool WasSkipped() const { return skipped_; }
    bool IsRerun() const { return is_rerun_; }
    WizardStep CurrentStep() const { return step_; }
    int CurrentStepIndex() const { return static_cast<int>(step_); }
    static constexpr int StepCount() { return static_cast<int>(WizardStep::Count); }

    InputChoice SelectedInput() const { return selected_input_; }
    PlaystylePreset SelectedLook() const { return selected_look_; }
    PlatformProfile Profile() const { return profile_; }
    const SuiteSettings& InitialSettings() const { return initial_; }
    const SuiteSettings& DraftSettings() const { return draft_; }
    const SuiteSettings& FinalSettings() const { return final_; }

    // Screen 1 cards: Keyboard & mouse, Controller, Touch.
    std::vector<ChoiceCard> BuildInputCards() const;

    // Screen 2 cards: Classic (main defaults), Enhanced (tuned for this device).
    std::vector<ChoiceCard> BuildLookCards() const;

    // Screen 1 action.
    void SelectInput(InputChoice choice);

    // Screen 2 action (Classic or Enhanced).
    void SelectLook(PlaystylePreset look);

    // Screen 3 quick action: turn all optional helpers off.
    void SelectNoHelpers();

    // Screen 3 items (each with a 1-line description of what it does).
    std::vector<WizardItemView> BuildHelpItems() const;

    // Toggle or step any wired feature by id.
    bool AdjustFeature(std::string_view feature_id, int delta);
    bool SetFeatureChoice(std::string_view feature_id, int choice_index);

    // Navigation across the 4 screens. NextStep() on Summary commits and finishes.
    bool NextStep();
    bool PrevStep();
    void GoToStep(WizardStep step);

    // Available on every screen: leaves all settings exactly as they were.
    void Skip();

    // Screen 4 "Change something": returns to Screen 1 keeping current draft choices.
    void ChangeSomething();

    // Screen 4 "Start": commits draft settings and finishes.
    void CommitAndFinish();

    // Screen 4 live summary including exact list of settings that will change before writing.
    SetupSummary BuildSummary() const;

    // Returns only the key/value pairs that changed from initial_ to final_ (for safe minimal writes).
    std::vector<std::pair<std::string, std::string>> ChangedScopedPairs() const;

private:
    bool active_ = false;
    bool completed_ = false;
    bool skipped_ = false;
    bool is_rerun_ = false;
    WizardStep step_ = WizardStep::HowYouPlay;
    InputChoice selected_input_ = InputChoice::KeyboardMouse;
    PlaystylePreset selected_look_ = PlaystylePreset::Classic;
    PlatformProfile profile_ = PlatformProfile::Desktop;
    SuiteSettings initial_{};
    SuiteSettings draft_{};
    SuiteSettings final_{};
};

}  // namespace ntr::remaster::onboarding
