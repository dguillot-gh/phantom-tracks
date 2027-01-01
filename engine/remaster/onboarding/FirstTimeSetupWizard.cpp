#include "FirstTimeSetupWizard.h"

#include <algorithm>
#include <map>
#include <string>

namespace ntr::remaster::onboarding {
namespace {

int wrap_index(int current, int delta, int count) {
    if (count <= 0) return 0;
    int next = (current + delta) % count;
    if (next < 0) next += count;
    return next;
}

std::string format_layout(const std::string& l) {
    if (l == "top") return "Top";
    if (l == "both") return "Both screens";
    if (l == "single") return "Single screen";
    if (l == "auto") return "Auto";
    return "Bottom";
}

std::string format_pad_mode(int m) {
    if (m == 1) return "Controller";
    if (m == 2) return "Touch";
    return "Keyboard & mouse";
}

std::string format_tex_filter(int tf) {
    static constexpr const char* kNames[] = {"Off", "Smooth", "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"};
    return kNames[std::clamp(tf, 0, 7)];
}

std::string format_frame_rate(int fr) {
    static constexpr const char* kNames[] = {"30 FPS", "60 Hz", "120 Hz", "144 Hz", "165 Hz", "240 Hz"};
    return kNames[std::clamp(fr, 0, 5)];
}

std::string format_wide(bool wide, int mode) {
    if (!wide) return "Off (4:3)";
    if (mode == 2) return "21:9";
    if (mode == 3) return "16:10";
    return "16:9";
}

std::string format_cinema(int v) {
    if (v == 1) return "Cutscenes";
    if (v == 2) return "Always";
    return "Off";
}

std::string format_fixes(int v) {
    if (v == 1) return "Seams";
    if (v == 2) return "Warp";
    if (v == 3) return "Seams + Warp";
    return "Off";
}

std::string format_bool(bool v) { return v ? "On" : "Off"; }

}  // namespace

int ReadFeatureChoiceIndex(const FeatureDescriptor& desc, const SuiteSettings& s) {
    const std::string_view id = desc.id;
    if (id == "play.input") return std::clamp(s.pad_mode, 0, 2);
    if (id == "look.preset") return s.playstyle_preset == PlaystylePreset::Enhanced ? 1 : 0;
    if (id == "help.auto_puzzles") return s.auto_puzzles ? 1 : 0;
    if (id == "help.auto_hourglass") return s.auto_hourglass ? 1 : 0;
    if (id == "help.auto_duet") return s.auto_duet ? 1 : 0;
    if (id == "help.fishing_assist") return s.fishing_assist ? 1 : 0;
    if (id == "help.subtitles") return s.subtitles ? 1 : 0;
    if (id == "help.button_prompts") return (s.button_text || s.action_prompt) ? 1 : 0;
    return -1;
}

bool ApplyFeatureChoiceIndex(const FeatureDescriptor& desc, int choice_index, SuiteSettings& s,
                             PlatformProfile profile) {
    const std::string_view id = desc.id;
    if (id == "play.input") {
        ApplyInputChoice(s, static_cast<InputChoice>(std::clamp(choice_index, 0, 2)));
        return true;
    }
    if (id == "look.preset") {
        if (choice_index == 1) ApplyEnhancedLook(s, profile);
        else ApplyClassicLook(s);
        return true;
    }
    if (id == "help.auto_puzzles") {
        s.auto_puzzles = (choice_index != 0);
        return true;
    }
    if (id == "help.auto_hourglass") {
        s.auto_hourglass = (choice_index != 0);
        return true;
    }
    if (id == "help.auto_duet") {
        s.auto_duet = (choice_index != 0);
        return true;
    }
    if (id == "help.fishing_assist") {
        s.fishing_assist = (choice_index != 0);
        return true;
    }
    if (id == "help.subtitles") {
        s.subtitles = (choice_index != 0);
        return true;
    }
    if (id == "help.button_prompts") {
        const bool on = (choice_index != 0);
        s.button_text = on;
        s.action_prompt = on;
        return true;
    }
    return false;
}

WizardItemView BuildFeatureItemView(const FeatureDescriptor& desc, const SuiteSettings& s) {
    WizardItemView v;
    v.feature_id = desc.id;
    v.setting_key = desc.setting_key;
    v.label = desc.label;
    v.description = desc.description;
    v.kind = desc.kind;
    v.choices.reserve(desc.choices.size());
    for (const char* c : desc.choices) v.choices.emplace_back(c);
    v.chosen = std::max(0, ReadFeatureChoiceIndex(desc, s));
    if (!v.choices.empty()) {
        v.chosen = std::clamp(v.chosen, 0, static_cast<int>(v.choices.size()) - 1);
    }
    return v;
}

std::vector<SettingChange> DiffSuiteSettings(const SuiteSettings& a, const SuiteSettings& b) {
    std::vector<SettingChange> out;
    auto check = [&](const char* key, const char* label, const std::string& from, const std::string& to) {
        if (from != to) out.push_back({key, label, from, to});
    };
    check("pad_mode", "Input mode", format_pad_mode(a.pad_mode), format_pad_mode(b.pad_mode));
    check("pad_play", "Button actions", format_bool(a.pad_play), format_bool(b.pad_play));
    check("stick", "Left stick movement", format_bool(a.stick), format_bool(b.stick));
    check("layout", "Screen layout", format_layout(a.layout), format_layout(b.layout));
    check("one_camera", "Two-screen merge", format_bool(a.one_camera), format_bool(b.one_camera));
    check("renderer", "Renderer", a.renderer == "software" ? "Software" : "OpenGL",
          b.renderer == "software" ? "Software" : "OpenGL");
    check("scale", "3D resolution", std::to_string(a.scale) + "x", std::to_string(b.scale) + "x");
    check("wide", "Widescreen", format_wide(a.wide, a.wide_mode), format_wide(b.wide, b.wide_mode));
    check("tex_filter", "Texture filter", format_tex_filter(a.tex_filter), format_tex_filter(b.tex_filter));
    check("hd_text", "HD dialogue text", format_bool(a.hd_text), format_bool(b.hd_text));
    check("fixes", "3D fixes", format_fixes(a.fixes), format_fixes(b.fixes));
    check("frame_rate", "3D frame rate", format_frame_rate(a.frame_rate), format_frame_rate(b.frame_rate));
    check("smooth_cuts", "Smooth camera cuts", format_bool(a.smooth_cuts), format_bool(b.smooth_cuts));
    check("cinema_dof", "Depth of field", format_cinema(a.cinema_dof), format_cinema(b.cinema_dof));
    check("auto_puzzles", "Auto-solve touch puzzles", format_bool(a.auto_puzzles), format_bool(b.auto_puzzles));
    check("auto_hourglass", "Auto-draw Phantom Sphere", format_bool(a.auto_hourglass), format_bool(b.auto_hourglass));
    check("auto_duet", "Spirit Flute Auto Duet", format_bool(a.auto_duet), format_bool(b.auto_duet));
    check("fishing_assist", "Fishing assist", format_bool(a.fishing_assist), format_bool(b.fishing_assist));
    check("subtitles", "Dialogue subtitles", format_bool(a.subtitles), format_bool(b.subtitles));
    check("button_text", "Button prompts", format_bool(a.button_text || a.action_prompt),
          format_bool(b.button_text || b.action_prompt));
    return out;
}

void FirstTimeSetupWizard::Begin(const SuiteSettings& current, PlatformProfile profile, bool is_rerun) {
    active_ = true;
    completed_ = false;
    skipped_ = false;
    is_rerun_ = is_rerun;
    profile_ = profile;
    step_ = WizardStep::HowYouPlay;
    initial_ = current;
    draft_ = current;
    final_ = current;

    if (is_rerun) {
        selected_input_ = DetectInputChoice(current);
        selected_look_ = current.playstyle_preset == PlaystylePreset::Enhanced
                             ? PlaystylePreset::Enhanced
                             : PlaystylePreset::Classic;
    } else {
        // First run starts from Classic (exact main defaults) with platform-appropriate input highlight.
        ApplyClassicPreset(draft_);
        selected_look_ = PlaystylePreset::Classic;
        selected_input_ = (profile == PlatformProfile::MobileAndroid)
                              ? InputChoice::Touch
                              : InputChoice::KeyboardMouse;
        ApplyInputChoice(draft_, selected_input_);
    }
}

std::vector<ChoiceCard> FirstTimeSetupWizard::BuildInputCards() const {
    return {
        {
            static_cast<int>(InputChoice::KeyboardMouse),
            "Keyboard & mouse",
            "Keys for movement, mouse for the stylus.",
            {"Auto-switches if you plug in a controller", "Mouse draws on the touch screen"},
        },
        {
            static_cast<int>(InputChoice::Controller),
            "Controller",
            "Play from the couch with a gamepad.",
            {"Left stick moves Link", "Virtual stylus appears when needed"},
        },
        {
            static_cast<int>(InputChoice::Touch),
            "Touch",
            "Original DS touch-screen style.",
            {"Tap and drag directly on screen", "Best for phones and tablets"},
        },
    };
}

std::vector<ChoiceCard> FirstTimeSetupWizard::BuildLookCards() const {
    ChoiceCard classic;
    classic.choice_index = static_cast<int>(PlaystylePreset::Classic);
    classic.title = "Classic";
    classic.subtitle = "The standard defaults of Phantom Tracks.";
    classic.bullets = {
        "Original 4:3 view and 30 FPS",
        "No texture filters or post-processing",
    };

    ChoiceCard enhanced;
    enhanced.choice_index = static_cast<int>(PlaystylePreset::Enhanced);
    enhanced.title = profile_ == PlatformProfile::Desktop ? "Enhanced for this PC" : "Enhanced for this phone";
    enhanced.subtitle = "Sharper visuals tuned for your device.";
    if (profile_ == PlatformProfile::Desktop) {
        enhanced.bullets = {
            "Single-screen 16:9 widescreen, OpenGL 4x, 60 Hz",
            "xBR 2x textures, HD text, smooth camera cuts",
        };
    } else {
        enhanced.bullets = {
            "Single-screen 16:9 widescreen, OpenGL 2x, 60 Hz",
            "Smooth textures and HD text tuned for mobile GPUs",
        };
    }
    return {classic, enhanced};
}

void FirstTimeSetupWizard::SelectInput(InputChoice choice) {
    selected_input_ = choice;
    ApplyInputChoice(draft_, choice);
}

void FirstTimeSetupWizard::SelectLook(PlaystylePreset look) {
    selected_look_ = (look == PlaystylePreset::Enhanced) ? PlaystylePreset::Enhanced : PlaystylePreset::Classic;
    if (selected_look_ == PlaystylePreset::Enhanced) {
        ApplyEnhancedLook(draft_, profile_);
    } else {
        ApplyClassicLook(draft_);
    }
}

void FirstTimeSetupWizard::SelectNoHelpers() {
    ClearAllHelpers(draft_);
}

std::vector<WizardItemView> FirstTimeSetupWizard::BuildHelpItems() const {
    std::vector<WizardItemView> out;
    const auto features = FeaturesForStep(WizardStep::Help);
    out.reserve(features.size());
    for (const FeatureDescriptor* desc : features) {
        out.push_back(BuildFeatureItemView(*desc, draft_));
    }
    return out;
}

bool FirstTimeSetupWizard::AdjustFeature(std::string_view feature_id, int delta) {
    if (!active_) return false;
    const FeatureDescriptor* desc = FindFeature(feature_id);
    if (!desc || desc->choices.empty()) return false;
    const int cur = std::max(0, ReadFeatureChoiceIndex(*desc, draft_));
    const int next = wrap_index(cur, delta, static_cast<int>(desc->choices.size()));
    return SetFeatureChoice(feature_id, next);
}

bool FirstTimeSetupWizard::SetFeatureChoice(std::string_view feature_id, int choice_index) {
    if (!active_) return false;
    const FeatureDescriptor* desc = FindFeature(feature_id);
    if (!desc) return false;
    if (!ApplyFeatureChoiceIndex(*desc, choice_index, draft_, profile_)) return false;
    if (feature_id == "play.input") selected_input_ = DetectInputChoice(draft_);
    if (feature_id == "look.preset") {
        selected_look_ = (choice_index == 1) ? PlaystylePreset::Enhanced : PlaystylePreset::Classic;
    }
    return true;
}

bool FirstTimeSetupWizard::NextStep() {
    if (!active_) return false;
    if (step_ == WizardStep::Summary) {
        CommitAndFinish();
        return true;
    }
    step_ = static_cast<WizardStep>(static_cast<uint8_t>(step_) + 1);
    return true;
}

bool FirstTimeSetupWizard::PrevStep() {
    if (!active_ || step_ == WizardStep::HowYouPlay) return false;
    step_ = static_cast<WizardStep>(static_cast<uint8_t>(step_) - 1);
    return true;
}

void FirstTimeSetupWizard::GoToStep(WizardStep step) {
    if (!active_) return;
    if (static_cast<uint8_t>(step) < static_cast<uint8_t>(WizardStep::Count)) {
        step_ = step;
    }
}

void FirstTimeSetupWizard::Skip() {
    if (!active_) return;
    active_ = false;
    completed_ = false;
    skipped_ = true;
    // Leave every setting exactly as it was before opening the setup.
    final_ = initial_;
}

void FirstTimeSetupWizard::ChangeSomething() {
    if (!active_) return;
    step_ = WizardStep::HowYouPlay;
}

void FirstTimeSetupWizard::CommitAndFinish() {
    draft_.setup_wizard_completed = true;
    draft_.setup_wizard_version = kCurrentSetupWizardVersion;
    final_ = draft_;
    active_ = false;
    completed_ = true;
    skipped_ = false;
}

SetupSummary FirstTimeSetupWizard::BuildSummary() const {
    SetupSummary sum;
    sum.input_name = InputChoiceName(selected_input_);
    sum.look_name = (selected_look_ == PlaystylePreset::Enhanced)
                        ? (profile_ == PlatformProfile::Desktop ? "Enhanced for this PC" : "Enhanced for this phone")
                        : "Classic";

    std::vector<std::string> enabled_helpers;
    for (const auto& item : BuildHelpItems()) {
        if (item.chosen != 0) enabled_helpers.push_back(item.label);
    }
    if (enabled_helpers.empty()) {
        sum.help_summary = "None";
    } else {
        for (size_t i = 0; i < enabled_helpers.size(); i++) {
            if (i > 0) sum.help_summary += ", ";
            sum.help_summary += enabled_helpers[i];
        }
    }

    sum.changes = DiffSuiteSettings(initial_, draft_);
    return sum;
}

std::vector<std::pair<std::string, std::string>> FirstTimeSetupWizard::ChangedScopedPairs() const {
    const auto before = ScopedSettingsPairs(initial_);
    const auto after = ScopedSettingsPairs(final_);
    std::map<std::string, std::string> before_map(before.begin(), before.end());
    std::vector<std::pair<std::string, std::string>> diff;
    for (const auto& [k, v] : after) {
        const auto it = before_map.find(k);
        if (it == before_map.end() || it->second != v) {
            diff.emplace_back(k, v);
        }
    }
    return diff;
}

}  // namespace ntr::remaster::onboarding
