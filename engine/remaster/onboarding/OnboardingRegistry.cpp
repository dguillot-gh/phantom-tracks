#include "OnboardingRegistry.h"

namespace ntr::remaster::onboarding {

const std::vector<FeatureDescriptor>& GetFeatureRegistry() {
    static const std::vector<FeatureDescriptor> kRegistry = {
        // Screen 1: How you play
        {
            "play.input",
            "pad_mode",
            "How you play",
            "Pick your main controls. You can switch anytime.",
            WizardStep::HowYouPlay,
            SettingControlKind::Choice,
            0,
            {"Keyboard & mouse", "Controller", "Touch"},
        },
        // Screen 2: The look
        {
            "look.preset",
            "playstyle_preset",
            "The look",
            "Classic uses default settings. Enhanced tunes visuals for this device.",
            WizardStep::TheLook,
            SettingControlKind::Choice,
            0,
            {"Classic", "Enhanced"},
        },
        // Screen 3: Help (every helper is OFF by default on main)
        {
            "help.auto_puzzles",
            "auto_puzzles",
            "Auto-solve touch puzzles",
            "Completes drawing, rubbing, and map puzzles on controller or keyboard.",
            WizardStep::Help,
            SettingControlKind::Toggle,
            0,
            {"Off", "On"},
        },
        {
            "help.auto_hourglass",
            "auto_hourglass",
            "Auto-draw Phantom Sphere",
            "Draws the hourglass symbol with one button in Phantom Hourglass.",
            WizardStep::Help,
            SettingControlKind::Toggle,
            0,
            {"Off", "On"},
        },
        {
            "help.auto_duet",
            "auto_duet",
            "Spirit Flute Auto Duet",
            "Plays your part of Lokomo flute duets automatically in Spirit Tracks.",
            WizardStep::Help,
            SettingControlKind::Toggle,
            0,
            {"Off", "On"},
        },
        {
            "help.fishing_assist",
            "fishing_assist",
            "Fishing assist",
            "Hold a button to reel in fish without touch dragging.",
            WizardStep::Help,
            SettingControlKind::Toggle,
            0,
            {"Off", "On"},
        },
        {
            "help.subtitles",
            "subtitles",
            "Dialogue subtitles",
            "Shows top-screen dialogue text on the active screen.",
            WizardStep::Help,
            SettingControlKind::Toggle,
            0,
            {"Off", "On"},
        },
        {
            "help.button_prompts",
            "button_text",
            "Button prompts",
            "Shows button names and on-screen action hints.",
            WizardStep::Help,
            SettingControlKind::Toggle,
            0,
            {"Off", "On"},
        },
    };
    return kRegistry;
}

const FeatureDescriptor* FindFeature(std::string_view id) {
    for (const auto& f : GetFeatureRegistry()) {
        if (id == f.id) return &f;
    }
    return nullptr;
}

std::vector<const FeatureDescriptor*> FeaturesForStep(WizardStep step) {
    std::vector<const FeatureDescriptor*> out;
    for (const auto& f : GetFeatureRegistry()) {
        if (f.wizard_step == step) out.push_back(&f);
    }
    return out;
}

const char* WizardStepTitle(WizardStep step) {
    switch (step) {
        case WizardStep::HowYouPlay: return "How do you play?";
        case WizardStep::TheLook: return "How should it look?";
        case WizardStep::Help: return "Want any help?";
        case WizardStep::Summary: return "Ready to play";
        default: return "";
    }
}

const char* WizardStepSubtitle(WizardStep step) {
    switch (step) {
        case WizardStep::HowYouPlay:
            return "Choose your main input. You can change this anytime in Settings.";
        case WizardStep::TheLook:
            return "Keep the original defaults or tune graphics for this device.";
        case WizardStep::Help:
            return "All helpers start off. Turn on only what you want.";
        case WizardStep::Summary:
            return "Review what will change before saving.";
        default: return "";
    }
}

const char* WizardStepPillLabel(WizardStep step) {
    switch (step) {
        case WizardStep::HowYouPlay: return "1. Controls";
        case WizardStep::TheLook: return "2. Look";
        case WizardStep::Help: return "3. Help";
        case WizardStep::Summary: return "4. Summary";
        default: return "";
    }
}

const char* InputChoiceName(InputChoice choice) {
    switch (choice) {
        case InputChoice::KeyboardMouse: return "Keyboard & mouse";
        case InputChoice::Controller: return "Controller";
        case InputChoice::Touch: return "Touch";
    }
    return "Keyboard & mouse";
}

const char* PlaystylePresetName(PlaystylePreset preset) {
    switch (preset) {
        case PlaystylePreset::Classic: return "Classic";
        case PlaystylePreset::Enhanced: return "Enhanced";
        case PlaystylePreset::Custom: return "Custom";
    }
    return "Classic";
}

const char* PlaystylePresetKey(PlaystylePreset preset) {
    switch (preset) {
        case PlaystylePreset::Classic: return "classic";
        case PlaystylePreset::Enhanced: return "enhanced";
        case PlaystylePreset::Custom: return "custom";
    }
    return "classic";
}

PlaystylePreset ParsePlaystylePreset(std::string_view value) {
    if (value == "classic" || value == "0") return PlaystylePreset::Classic;
    if (value == "enhanced" || value == "1") return PlaystylePreset::Enhanced;
    return PlaystylePreset::Custom;
}

}  // namespace ntr::remaster::onboarding
