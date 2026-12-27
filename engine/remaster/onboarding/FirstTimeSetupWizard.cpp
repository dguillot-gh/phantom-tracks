#include "FirstTimeSetupWizard.h"

#include <algorithm>
#include <string>

namespace ntr::remaster::onboarding {
namespace {

int wrap_index(int current, int delta, int count) {
    if (count <= 0) return 0;
    int next = (current + delta) % count;
    if (next < 0) next += count;
    return next;
}

int scale_to_index(int scale, PlatformProfile profile) {
    if (profile == PlatformProfile::MobileAndroid) {
        return scale >= 4 ? 1 : 0;
    }
    if (scale <= 2) return 0;
    if (scale <= 4) return 1;
    if (scale <= 6) return 2;
    return 3;
}

int index_to_scale(int index, PlatformProfile profile) {
    if (profile == PlatformProfile::MobileAndroid) {
        return index >= 1 ? 4 : 2;
    }
    static constexpr int kDesktopScales[4] = {2, 4, 6, 8};
    return kDesktopScales[std::clamp(index, 0, 3)];
}

int volume_to_step(int volume) {
    if (volume <= 12) return 0;
    if (volume <= 37) return 1;
    if (volume <= 62) return 2;
    if (volume <= 87) return 3;
    return 4;
}

int step_to_volume(int step) {
    static constexpr int kVols[5] = {0, 25, 50, 75, 100};
    return kVols[std::clamp(step, 0, 4)];
}

bool feature_impacts_ra_currently(std::string_view id, const SuiteSettings& s) {
    if (id == "controls.auto_puzzles") return s.auto_puzzles;
    if (id == "controls.auto_hourglass") return s.auto_hourglass;
    if (id == "controls.auto_duet") return s.auto_duet;
    if (id == "controls.companion_assist") return s.goron_direct || s.zelda_move > 0;
    if (id == "qol.free_sailing") return s.free_sailing;
    if (id == "qol.sail_speed") return s.sail_speed > 0;
    if (id == "qol.fishing_assist") return s.fishing_assist;
    return false;
}

}  // namespace

int ReadFeatureChoiceIndex(const FeatureDescriptor& desc, const SuiteSettings& s, PlatformProfile profile) {
    if (desc.is_pending()) return -1;
    const std::string_view id = desc.id;
    if (id == "visuals.screen_layout") return LayoutToIndex(s.layout);
    if (id == "visuals.connected_dual_merge") return (s.single_one_camera || s.one_camera) ? 1 : 0;
    if (id == "visuals.renderer") return s.renderer == "software" ? 0 : 1;
    if (id == "visuals.resolution") return scale_to_index(s.scale, profile);
    if (id == "visuals.widescreen") return WidescreenChoiceIndex(s);
    if (id == "visuals.tex_filter") return std::clamp(s.tex_filter, 0, 7);
    if (id == "visuals.hd_text") return s.hd_text ? 1 : 0;
    if (id == "visuals.frame_rate") return std::clamp(s.frame_rate, 0, 5);
    if (id == "visuals.postfx_preset") return PostFxPresetIndex(s);

    if (id == "controls.style") return std::clamp(s.pad_mode, 0, 2);
    if (id == "controls.auto_puzzles") return s.auto_puzzles ? 1 : 0;
    if (id == "controls.auto_hourglass") return s.auto_hourglass ? 1 : 0;
    if (id == "controls.auto_duet") return s.auto_duet ? 1 : 0;
    if (id == "controls.companion_assist") {
        if (s.zelda_move == 2 || s.goron_direct) return 2;
        if (s.zelda_move == 1) return 1;
        return 0;
    }

    if (id == "accessibility.mic_blow_remap") return (s.auto_blow || s.blow_key > 0) ? 1 : 0;
    if (id == "accessibility.lid_close_remap") return s.lid_key > 0 ? 1 : 0;
    if (id == "accessibility.item_hold") return std::clamp(s.item_hold, 0, 1);
    if (id == "accessibility.subtitles") return s.subtitles ? 1 : 0;
    if (id == "accessibility.button_prompts") return (s.button_text || s.action_prompt) ? 1 : 0;
    if (id == "accessibility.reduced_intro_motion") return s.splash_fade ? 1 : 0;

    if (id == "audio.master_volume") return volume_to_step(s.master_volume);
    if (id == "qol.adventure_fast_travel") return s.adventure_menu ? 1 : 0;
    if (id == "qol.free_sailing") return s.free_sailing ? 1 : 0;
    if (id == "qol.sail_speed") return std::clamp(s.sail_speed, 0, 2);
    if (id == "qol.fishing_assist") return s.fishing_assist ? 1 : 0;
    return -1;
}

bool ApplyFeatureChoiceIndex(const FeatureDescriptor& desc, int choice_index, SuiteSettings& s,
                             PlatformProfile profile) {
    if (desc.is_pending()) return false;
    const std::string_view id = desc.id;
    const bool is_gl = (s.renderer != "software");

    if (id == "visuals.screen_layout") {
        s.layout = IndexToLayout(std::clamp(choice_index, 0, 4));
        return true;
    }
    if (id == "visuals.connected_dual_merge") {
        const bool on = (choice_index != 0);
        s.one_camera = on;
        s.single_one_camera = on;
        return true;
    }
    if (id == "visuals.renderer") {
        s.renderer = (choice_index == 0) ? "software" : "opengl";
        if (s.renderer == "software") {
            s.wide = false;
            s.tex_filter = 0;
            s.cinema_dof = 0;
        }
        return true;
    }
    if (id == "visuals.resolution") {
        if (!is_gl) return false;
        s.scale = index_to_scale(choice_index, profile);
        return true;
    }
    if (id == "visuals.widescreen") {
        if (!is_gl && choice_index != 0) return false;
        ApplyWidescreenChoice(s, choice_index);
        return true;
    }
    if (id == "visuals.tex_filter") {
        if (!is_gl) return false;
        s.tex_filter = std::clamp(choice_index, 0, 7);
        return true;
    }
    if (id == "visuals.hd_text") {
        s.hd_text = (choice_index != 0);
        return true;
    }
    if (id == "visuals.frame_rate") {
        s.frame_rate = std::clamp(choice_index, 0, 5);
        return true;
    }
    if (id == "visuals.postfx_preset") {
        const int clamped = std::clamp(choice_index, 0, is_gl ? 2 : 1);
        ApplyPostFxPreset(s, clamped, profile);
        return true;
    }

    if (id == "controls.style") {
        const int mode = std::clamp(choice_index, 0, 2);
        s.pad_mode = mode;
        const bool touch_only = (mode == 2);
        s.pad_play = !touch_only;
        s.stick = !touch_only;
        s.choice_select = !touch_only;
        s.quick_cycle = !touch_only;
        s.ship_controls = !touch_only;
        s.train_controls = !touch_only;
        return true;
    }
    if (id == "controls.auto_puzzles") {
        s.auto_puzzles = (choice_index != 0);
        return true;
    }
    if (id == "controls.auto_hourglass") {
        s.auto_hourglass = (choice_index != 0);
        return true;
    }
    if (id == "controls.auto_duet") {
        s.auto_duet = (choice_index != 0);
        return true;
    }
    if (id == "controls.companion_assist") {
        const int c = std::clamp(choice_index, 0, 2);
        s.zelda_move = c;
        s.goron_direct = (c == 2);
        return true;
    }

    if (id == "accessibility.mic_blow_remap") {
        const bool on = (choice_index != 0);
        s.auto_blow = on;
        s.blow_key = on ? 16 : 0;  // M key on PC, Spirit Flute Auto Blow on PC & Android
        return true;
    }
    if (id == "accessibility.lid_close_remap") {
        const bool on = (choice_index != 0);
        s.lid_key = on ? 6 : 0;  // C key on PC
        return true;
    }
    if (id == "accessibility.item_hold") {
        s.item_hold = std::clamp(choice_index, 0, 1);
        return true;
    }
    if (id == "accessibility.subtitles") {
        s.subtitles = (choice_index != 0);
        return true;
    }
    if (id == "accessibility.button_prompts") {
        const bool on = (choice_index != 0);
        s.button_text = on;
        s.action_prompt = on;
        s.button_icons = true;
        return true;
    }
    if (id == "accessibility.reduced_intro_motion") {
        s.splash_fade = (choice_index != 0);
        return true;
    }

    if (id == "audio.master_volume") {
        s.master_volume = step_to_volume(choice_index);
        return true;
    }
    if (id == "qol.adventure_fast_travel") {
        s.adventure_menu = (choice_index != 0);
        return true;
    }
    if (id == "qol.free_sailing") {
        s.free_sailing = (choice_index != 0);
        return true;
    }
    if (id == "qol.sail_speed") {
        s.sail_speed = std::clamp(choice_index, 0, 2);
        return true;
    }
    if (id == "qol.fishing_assist") {
        s.fishing_assist = (choice_index != 0);
        return true;
    }
    return false;
}

WizardItemView BuildFeatureItemView(const FeatureDescriptor& desc, const SuiteSettings& s, PlatformProfile profile) {
    WizardItemView v;
    v.feature_id = desc.id;
    v.setting_key = desc.setting_key;
    v.label = desc.label;
    v.description = desc.description;
    v.kind = desc.kind;
    v.availability = desc.availability;

    if (std::string_view(desc.id) == "visuals.resolution" && profile == PlatformProfile::MobileAndroid) {
        v.choices = {"2x", "4x"};
    } else {
        v.choices.reserve(desc.choices.size());
        for (const char* c : desc.choices) v.choices.emplace_back(c);
    }

    if (desc.is_pending()) {
        v.interactive = false;
        v.disabled_reason = "Coming Soon";
        v.badge = "Coming Soon";
        v.chosen = 0;
        return v;
    }

    const bool is_gl = (s.renderer != "software");
    const std::string_view id = desc.id;
    if (!is_gl && (id == "visuals.resolution" || id == "visuals.widescreen" || id == "visuals.tex_filter")) {
        v.interactive = false;
        v.disabled_reason = "Requires OpenGL renderer";
        v.badge = "OpenGL";
    }

    v.chosen = std::max(0, ReadFeatureChoiceIndex(desc, s, profile));
    if (!v.choices.empty()) {
        v.chosen = std::clamp(v.chosen, 0, static_cast<int>(v.choices.size()) - 1);
    }
    if (v.badge.empty() && desc.impacts_ra_hardcore && feature_impacts_ra_currently(id, s)) {
        v.badge = "RA Softcore";
    }
    return v;
}

void FirstTimeSetupWizard::Begin(const SuiteSettings& current, PlatformProfile profile, bool is_rerun) {
    active_ = true;
    completed_ = false;
    cancelled_ = false;
    is_rerun_ = is_rerun;
    profile_ = profile;
    step_ = WizardStep::Playstyle;
    initial_ = current;
    final_ = current;

    if (is_rerun) {
        draft_ = current;
        selected_preset_ = current.playstyle_preset;
    } else {
        // First-time onboarding highlights Enhanced (Recommended) as the ready-to-play default card.
        selected_preset_ = PlaystylePreset::Enhanced;
        draft_ = current;
        ApplyEnhancedPreset(draft_, profile_);
    }
}

std::vector<PlaystyleCard> FirstTimeSetupWizard::BuildPlaystyleCards() const {
    const size_t wired_count = CountFeaturesByAvailability(SettingAvailability::Wired);
    const size_t pending_count = CountFeaturesByAvailability(SettingAvailability::PendingIntegration);

    PlaystyleCard classic;
    classic.preset = PlaystylePreset::Classic;
    classic.title = "Classic";
    classic.subtitle = "Authentic original Nintendo DS presentation";
    classic.preview_bullets = {
        "Dual Screen (Both), Software 1x, 4:3, native 30 FPS",
        "All texture filters, post-FX, and assists OFF (0.0 ms parity)",
        "RetroAchievements Hardcore eligible out of the box",
    };
    classic.supports_quick_start = true;

    PlaystyleCard enhanced;
    enhanced.preset = PlaystylePreset::Enhanced;
    enhanced.title = "Enhanced (Recommended)";
    enhanced.subtitle = "Modern widescreen remaster & full gamepad controls";
    enhanced.preview_bullets = {
        profile_ == PlatformProfile::Desktop
            ? "Pure Single-Screen 16:9, OpenGL 4x, xBR 2x, 60 Hz, HD text"
            : "Pure Single-Screen 16:9, OpenGL 2x, Smooth filter, 60 Hz, HD text",
        "Full gamepad & companion controls (Gongoron / Phantom Zelda)",
        "Auto-solve touch puzzles, subtitles, action prompts & fast travel menu",
    };
    enhanced.supports_quick_start = true;

    PlaystyleCard custom;
    custom.preset = PlaystylePreset::Custom;
    custom.title = "Custom";
    custom.subtitle = "Configure every category step by step";
    custom.preview_bullets = {
        std::to_string(wired_count) + " live settings across Visuals, Controls, Accessibility & QoL",
        pending_count > 0
            ? (std::to_string(pending_count) + " upcoming remaster options previewed as Coming Soon")
            : "All onboarding options currently active",
        "Live RetroAchievements Hardcore / Softcore preview before launching",
    };
    custom.supports_quick_start = false;

    return {classic, enhanced, custom};
}

void FirstTimeSetupWizard::SelectPreset(PlaystylePreset preset) {
    selected_preset_ = preset;
    if (preset == PlaystylePreset::Classic) {
        ApplyClassicPreset(draft_);
    } else if (preset == PlaystylePreset::Enhanced) {
        ApplyEnhancedPreset(draft_, profile_);
    } else {
        draft_.playstyle_preset = PlaystylePreset::Custom;
    }
}

bool FirstTimeSetupWizard::QuickStartFinish() {
    if (!active_ || step_ != WizardStep::Playstyle) return false;
    if (selected_preset_ == PlaystylePreset::Custom) return false;
    CommitAndFinish();
    return true;
}

void FirstTimeSetupWizard::CustomizeDetails() {
    if (!active_) return;
    step_ = WizardStep::Visuals;
}

bool FirstTimeSetupWizard::NextStep() {
    if (!active_) return false;
    if (step_ == WizardStep::Review) {
        CommitAndFinish();
        return true;
    }
    step_ = static_cast<WizardStep>(static_cast<uint8_t>(step_) + 1);
    return true;
}

bool FirstTimeSetupWizard::PrevStep() {
    if (!active_ || step_ == WizardStep::Playstyle) return false;
    step_ = static_cast<WizardStep>(static_cast<uint8_t>(step_) - 1);
    return true;
}

void FirstTimeSetupWizard::GoToStep(WizardStep step) {
    if (!active_) return;
    if (static_cast<uint8_t>(step) < static_cast<uint8_t>(WizardStep::Count)) {
        step_ = step;
    }
}

void FirstTimeSetupWizard::Cancel() {
    if (!active_) return;
    active_ = false;
    completed_ = false;
    cancelled_ = true;

    if (is_rerun_) {
        final_ = initial_;
    } else {
        // First-run cancel defaults cleanly to Classic (OFF by default) and marks completed so the
        // player is never trapped and can re-run the wizard from Settings anytime.
        final_ = initial_;
        ApplyClassicPreset(final_);
        final_.setup_wizard_completed = true;
        final_.setup_wizard_version = kCurrentSetupWizardVersion;
    }
}

void FirstTimeSetupWizard::CommitAndFinish() {
    draft_.setup_wizard_completed = true;
    draft_.setup_wizard_version = kCurrentSetupWizardVersion;
    final_ = draft_;
    active_ = false;
    completed_ = true;
    cancelled_ = false;
}

std::vector<WizardItemView> FirstTimeSetupWizard::BuildCurrentStepItems(bool include_pending) const {
    return BuildItemsForStep(step_, include_pending);
}

std::vector<WizardItemView> FirstTimeSetupWizard::BuildItemsForStep(WizardStep step, bool include_pending) const {
    std::vector<WizardItemView> out;
    const auto features = FeaturesForStep(step, include_pending);
    out.reserve(features.size());
    for (const FeatureDescriptor* desc : features) {
        out.push_back(BuildFeatureItemView(*desc, draft_, profile_));
    }
    return out;
}

bool FirstTimeSetupWizard::AdjustFeature(std::string_view feature_id, int delta) {
    if (!active_) return false;
    const FeatureDescriptor* desc = FindFeature(feature_id);
    if (!desc || desc->is_pending()) return false;
    const WizardItemView current = BuildFeatureItemView(*desc, draft_, profile_);
    if (!current.interactive || current.choices.empty()) return false;
    const int next = wrap_index(current.chosen, delta, static_cast<int>(current.choices.size()));
    return SetFeatureChoice(feature_id, next);
}

bool FirstTimeSetupWizard::SetFeatureChoice(std::string_view feature_id, int choice_index) {
    if (!active_) return false;
    const FeatureDescriptor* desc = FindFeature(feature_id);
    if (!desc || desc->is_pending()) return false;
    const SuiteSettings before = draft_;
    if (!ApplyFeatureChoiceIndex(*desc, choice_index, draft_, profile_)) return false;
    if (!(draft_ == before)) {
        selected_preset_ = PlaystylePreset::Custom;
        draft_.playstyle_preset = PlaystylePreset::Custom;
    }
    return true;
}

ReviewSummary FirstTimeSetupWizard::BuildReviewSummary() const {
    ReviewSummary sum;
    sum.playstyle_name = PlaystylePresetName(draft_.playstyle_preset);

    // Visuals summary
    static constexpr const char* kLayoutNames[] = {"Touch", "Top", "Dual Screen", "Pure Single-Screen", "Auto"};
    static constexpr const char* kTexNames[] = {"Off", "Smooth", "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"};
    static constexpr const char* kFrNames[] = {"30 FPS Native", "60 Hz", "120 Hz", "144 Hz", "165 Hz", "240 Hz"};
    const std::string ren = (draft_.renderer == "software")
                                ? "Software 1x"
                                : ("OpenGL " + std::to_string(draft_.scale) + "x");
    const std::string wide = (draft_.renderer != "software" && draft_.wide)
                                 ? (draft_.wide_mode == 3 ? "16:10" : draft_.wide_mode == 2 ? "21:9" : "16:9")
                                 : "4:3";
    sum.visuals_summary = std::string(kLayoutNames[LayoutToIndex(draft_.layout)]) + "  ·  " + ren + "  ·  " + wide +
                          "  ·  Textures: " + kTexNames[std::clamp(draft_.tex_filter, 0, 7)] + "  ·  " +
                          kFrNames[std::clamp(draft_.frame_rate, 0, 5)] +
                          (draft_.hd_text ? "  ·  HD Text" : "");

    // Controls summary
    static constexpr const char* kModeNames[] = {"Hybrid (Auto)", "Gamepad (Stylus-Free)", "Touch / Stylus"};
    static constexpr const char* kCompNames[] = {"Classic Stylus", "Free Move", "Direct Buttons"};
    const int comp = (draft_.zelda_move == 2 || draft_.goron_direct) ? 2 : (draft_.zelda_move == 1 ? 1 : 0);
    sum.controls_summary = std::string(kModeNames[std::clamp(draft_.pad_mode, 0, 2)]) +
                           "  ·  Auto-Solve Puzzles: " + (draft_.auto_puzzles ? "On" : "Off") +
                           "  ·  Companions: " + kCompNames[comp];

    // Accessibility summary
    sum.accessibility_summary = std::string("Mic/Blow Remap: ") +
                                ((draft_.auto_blow || draft_.blow_key > 0) ? "On" : "Off") +
                                "  ·  Lid Remap: " + (draft_.lid_key > 0 ? "On" : "Off") +
                                "  ·  Item Ready: " + (draft_.item_hold ? "Toggle" : "Hold") +
                                "  ·  Subtitles: " + (draft_.subtitles ? "On" : "Off");

    // Audio & QoL summary
    static constexpr const char* kSailNames[] = {"1x", "1.5x", "2x"};
    sum.audio_qol_summary = "Volume: " + std::to_string(draft_.master_volume) + "%" +
                            "  ·  Adventure Menu & Fast Travel: " + (draft_.adventure_menu ? "On" : "Off") +
                            "  ·  Free Sailing: " + (draft_.free_sailing ? "On" : "Off") +
                            "  ·  Sail Speed: " + kSailNames[std::clamp(draft_.sail_speed, 0, 2)];

    sum.ra_status = EvaluateRetroAchievementsStatus(draft_);
    sum.trigger_asset_bake = ShouldTriggerAssetBake();
    return sum;
}

bool FirstTimeSetupWizard::ShouldTriggerAssetBake() const {
    // TODO(wire-when-merged: rom-asset-bake-cache)
    // Flip to check draft_.first_boot_asset_bake once the ROM asset bake pipeline merges on origin/main.
    const FeatureDescriptor* desc = FindFeature("visuals.asset_cache_bake");
    return desc != nullptr && desc->is_wired();
}

}  // namespace ntr::remaster::onboarding
