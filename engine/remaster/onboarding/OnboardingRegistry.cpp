#include "OnboardingRegistry.h"

namespace ntr::remaster::onboarding {

const std::vector<FeatureDescriptor>& GetFeatureRegistry() {
    static const std::vector<FeatureDescriptor> kRegistry = {
        // =====================================================================
        // Step 2: Visuals & HD Textures
        // =====================================================================
        {
            "visuals.screen_layout",
            "layout",
            "Screen layout",
            "Dual Screen (stacked), Pure Single-Screen, Touch, Top, or Auto.",
            "",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"Touch", "Top", "Dual Screen (Both)", "Pure Single-Screen", "Auto"},
        },
        {
            "visuals.connected_dual_merge",
            "single_one_camera",
            "Connected dual-screen merge",
            "Render two-screen boss fights and cutscenes as one wide seamless camera.",
            "",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            false,
            {"Off", "On"},
        },
        {
            "visuals.renderer",
            "renderer",
            "3D renderer",
            "Software matches original DS hardware; OpenGL enables HD resolution and widescreen.",
            "",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"Software (1x DS)", "OpenGL (HD)"},
        },
        {
            "visuals.resolution",
            "scale",
            "Internal 3D resolution",
            "Internal OpenGL rendering multiplier (Desktop up to 8x; Android capped at 4x).",
            "",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"2x", "4x", "6x", "8x"},
        },
        {
            "visuals.widescreen",
            "wide",
            "Aspect ratio / Widescreen",
            "Extend the 3D view beyond native 4:3 with HUD anchored at screen edges.",
            "",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"4:3 (Classic)", "16:10", "16:9", "21:9"},
        },
        {
            "visuals.tex_filter",
            "tex_filter",
            "Built-in texture upscaler",
            "Upscale 3D pixel art with Smooth, xBR (2x-4x), or HQx (2x-4x) on OpenGL.",
            "",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"Off", "Smooth", "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"},
        },
        {
            // TODO(wire-when-merged: painted-kuwahara-textures)
            // Bind to SuiteSettings::tex_filter Painted/Kuwahara mode once the remaster texture PR merges.
            "visuals.painted_kuwahara",
            "",
            "Painted / Kuwahara upscaler",
            "Painterly oil-brush texture upscaler for cel-shaded surfaces.",
            "wire-when-merged: painted-kuwahara-textures",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Toggle,
            SettingAvailability::PendingIntegration,
            false,
            {"Off", "On"},
        },
        {
            // TODO(wire-when-merged: external-hd-texture-packs)
            // Bind to SuiteSettings::external_hd_textures once the HD texture pack loader merges.
            "visuals.external_hd_packs",
            "",
            "External HD texture packs",
            "Load user-supplied HD texture replacement packs from the game data folder.",
            "wire-when-merged: external-hd-texture-packs",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Toggle,
            SettingAvailability::PendingIntegration,
            false,
            {"Off", "On"},
        },
        {
            // TODO(wire-when-merged: rom-asset-bake-cache)
            // Bind to SuiteSettings::first_boot_asset_bake and FirstTimeSetupWizard::should_trigger_asset_bake().
            "visuals.asset_cache_bake",
            "",
            "First-boot ROM asset cache bake",
            "Pre-bake upscaled ROM textures once before launch for stutter-free play.",
            "wire-when-merged: rom-asset-bake-cache",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Toggle,
            SettingAvailability::PendingIntegration,
            false,
            {"Off", "On"},
        },
        {
            "visuals.hd_text",
            "hd_text",
            "HD dialogue text",
            "Render dialogue boxes with crisp RocknRoll One vector typography.",
            "",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            false,
            {"Off", "On"},
        },
        {
            "visuals.frame_rate",
            "frame_rate",
            "3D frame rate (gx_interp)",
            "Native 30 FPS or interpolated 60-240 Hz 3D motion.",
            "",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"30 FPS Native", "60 Hz", "120 Hz", "144 Hz", "165 Hz", "240 Hz"},
        },
        {
            "visuals.postfx_preset",
            "cinema_dof",
            "Camera & Depth-of-Field effects",
            "Balanced enables smooth camera cuts; High adds cutscene Depth of Field (Desktop).",
            "",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"Off", "Balanced", "High"},
        },
        {
            // TODO(wire-when-merged: remaster-lighting-shadows-mxao)
            // Bind to SuiteSettings::remaster_lighting_preset once Phase 2 lighting/shadows/MXAO merges.
            "visuals.shadows_mxao",
            "",
            "Dynamic shadows, rim lighting & MXAO",
            "Enhanced cel-shaded rim lighting, soft shadows, and ambient occlusion.",
            "wire-when-merged: remaster-lighting-shadows-mxao",
            WizardStep::Visuals,
            SettingsSection::Visuals,
            SettingControlKind::Choice,
            SettingAvailability::PendingIntegration,
            false,
            {"Off", "Balanced", "High"},
        },

        // =====================================================================
        // Step 3: Controls, Auto-Solve Puzzles & Accessibility
        // =====================================================================
        {
            "controls.style",
            "pad_mode",
            "Primary control style",
            "Hybrid auto-switches between controller and touch/mouse; Gamepad keeps stylus-free play.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Controls,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"Hybrid (Auto)", "Gamepad (Stylus-Free)", "Touch / Mouse Stylus"},
        },
        {
            "controls.auto_puzzles",
            "auto_puzzles",
            "Auto-solve touch & drawing puzzles",
            "Auto-complete touch rubbing, map marking, and drawing puzzles on controller/keyboard (PH).",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Controls,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            true,
            {"Off (Manual)", "On"},
        },
        {
            // TODO(wire-when-merged: discovery-gated-puzzle-autosolve)
            // Upgrade auto_puzzles to 3-way (Off / Discovery-Gated / Always) when clue tracking merges.
            "controls.auto_puzzles_discovery",
            "",
            "Discovery-gated auto-solve mode",
            "Unlock puzzle auto-solve only after discovering the in-game clue.",
            "wire-when-merged: discovery-gated-puzzle-autosolve",
            WizardStep::ControlsAccessibility,
            SettingsSection::Controls,
            SettingControlKind::Choice,
            SettingAvailability::PendingIntegration,
            true,
            {"Off (Manual)", "Discovery-Gated", "Always Available"},
        },
        {
            "controls.auto_hourglass",
            "auto_hourglass",
            "Phantom Sphere auto-draw (PH)",
            "Draw the Phantom Sphere hourglass automatically with a button press in final fights.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Controls,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            true,
            {"Off", "On"},
        },
        {
            "controls.auto_duet",
            "auto_duet",
            "Spirit Flute Auto Duet (ST)",
            "Play the player's part of Lokomo Spirit Flute duets automatically.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Controls,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            true,
            {"Off", "On"},
        },
        {
            "controls.companion_assist",
            "zelda_move",
            "Companion controls (Gongoron / Phantom Zelda)",
            "Direct gamepad controls for Gongoron (PH) and Phantom Zelda (ST) without stylus paths.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Controls,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            true,
            {"Classic Stylus (DS)", "Free Move", "Direct Buttons"},
        },
        {
            "accessibility.mic_blow_remap",
            "auto_blow",
            "Mic / Blow action remap & Spirit Flute assist",
            "Use button press (M / R3 / touch Mic) and auto-blow on flute pipes instead of physical mic.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            false,
            {"Off", "On"},
        },
        {
            "accessibility.lid_close_remap",
            "lid_key",
            "DS lid-close / fold button remap",
            "Map DS hinge-close puzzles (Sea Chart stamp) to a single key (C), gamepad slot, or menu action.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            false,
            {"Off", "On"},
        },
        {
            "accessibility.item_hold",
            "item_hold",
            "Item ready input (Hold vs. Toggle)",
            "Toggle lets a single L/R press keep an item ready for aiming instead of holding.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"Hold", "Toggle"},
        },
        {
            // TODO(wire-when-merged: accessibility-hold-toggle-extended)
            // Bind shield, roll, and run toggle hooks once extended hold/toggle inputs merge.
            "accessibility.hold_toggle_extended",
            "",
            "Toggle inputs for Shield, Roll & Run",
            "Convert held shield, roll, and run actions into single-press toggles.",
            "wire-when-merged: accessibility-hold-toggle-extended",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Toggle,
            SettingAvailability::PendingIntegration,
            false,
            {"Hold", "Toggle"},
        },
        {
            "accessibility.subtitles",
            "subtitles",
            "Top-screen dialogue subtitles",
            "Mirror top-screen dialogue onto the active touch screen when viewing a single screen.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            false,
            {"Off", "On"},
        },
        {
            "accessibility.button_prompts",
            "button_text",
            "Controller prompts & action labels",
            "Show Speak/Open prompts and translate stylus instructions to your active gamepad/keys.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            false,
            {"Off", "On"},
        },
        {
            "accessibility.reduced_intro_motion",
            "splash_fade",
            "Reduced launcher intro motion",
            "Use a gentle fade instead of the rotating hourglass intro animation.",
            "",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            false,
            {"Full Motion", "Fade Only"},
        },
        {
            // TODO(wire-when-merged: theater-mode-dialogue-auto-advance)
            // Bind to SuiteSettings::dialogue_auto_advance when Theater Mode PR merges.
            "accessibility.dialogue_auto_advance",
            "",
            "Cutscene dialogue auto-advance",
            "Automatically advance cutscene dialogue boxes at your preferred reading pace.",
            "wire-when-merged: theater-mode-dialogue-auto-advance",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Choice,
            SettingAvailability::PendingIntegration,
            false,
            {"Manual", "Slow", "Normal", "Fast"},
        },
        {
            // TODO(wire-when-merged: accessibility-ui-scale)
            // Bind to SuiteSettings::ui_scale when global handheld/phone UI scaling merges.
            "accessibility.ui_scale",
            "",
            "UI scale & readability",
            "Scale menus and HUD prompts for handhelds and high-DPI phones.",
            "wire-when-merged: accessibility-ui-scale",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Choice,
            SettingAvailability::PendingIntegration,
            false,
            {"100%", "125%", "150%"},
        },
        {
            // TODO(wire-when-merged: accessibility-high-contrast-hud)
            // Bind to SuiteSettings::high_contrast_hud when reticle/colorblind HUD shaders merge.
            "accessibility.high_contrast_hud",
            "",
            "High-contrast reticle & colorblind-safe HUD",
            "Boost aiming reticle visibility and colorblind-safe HUD indicators.",
            "wire-when-merged: accessibility-high-contrast-hud",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Toggle,
            SettingAvailability::PendingIntegration,
            false,
            {"Off", "On"},
        },
        {
            // TODO(wire-when-merged: accessibility-reduced-shake-flash)
            // Bind to SuiteSettings::reduced_shake_flash when camera shake/flash damper merges.
            "accessibility.reduced_shake_flash",
            "",
            "Reduced screen shake & flash",
            "Dampen intense camera shake and full-screen white/bright flashes.",
            "wire-when-merged: accessibility-reduced-shake-flash",
            WizardStep::ControlsAccessibility,
            SettingsSection::Accessibility,
            SettingControlKind::Toggle,
            SettingAvailability::PendingIntegration,
            false,
            {"Off", "On"},
        },

        // =====================================================================
        // Step 4: Audio & Quality of Life
        // =====================================================================
        {
            "audio.master_volume",
            "master_volume",
            "Master game volume",
            "Overall in-game audio level (0% muted to 100% native DS level).",
            "",
            WizardStep::AudioQol,
            SettingsSection::AudioQol,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            false,
            {"0%", "25%", "50%", "75%", "100%"},
        },
        {
            // TODO(wire-when-merged: audio-remaster-48-96khz-hrtf)
            // Bind to SuiteSettings::audio_quality once feature/audio-remaster-* merges.
            "audio.remaster_quality",
            "",
            "Audio remastering (48 / 96 kHz)",
            "High-sample-rate resampled DS audio synthesis pipeline.",
            "wire-when-merged: audio-remaster-48-96khz-hrtf",
            WizardStep::AudioQol,
            SettingsSection::AudioQol,
            SettingControlKind::Choice,
            SettingAvailability::PendingIntegration,
            false,
            {"Native DS", "Remastered 48 kHz", "Remastered 96 kHz"},
        },
        {
            // TODO(wire-when-merged: audio-remaster-48-96khz-hrtf)
            // Bind to SuiteSettings::audio_hrtf once spatial/HRTF output merges.
            "audio.spatial_hrtf",
            "",
            "Spatial audio / HRTF",
            "Binaural headphone spatialization for 3D environmental audio.",
            "wire-when-merged: audio-remaster-48-96khz-hrtf",
            WizardStep::AudioQol,
            SettingsSection::AudioQol,
            SettingControlKind::Toggle,
            SettingAvailability::PendingIntegration,
            false,
            {"Off", "On"},
        },
        {
            "qol.adventure_fast_travel",
            "adventure_menu",
            "Adventure Menu & progression fast travel",
            "Unified tabbed pause menu with progression-respecting Golden Frog / Warp Gate fast travel.",
            "",
            WizardStep::AudioQol,
            SettingsSection::AudioQol,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            false,
            {"Off", "On"},
        },
        {
            "qol.free_sailing",
            "free_sailing",
            "Direct free sailing (PH)",
            "Steer the S.S. Linebeck directly at sea instead of drawing routes on the chart.",
            "",
            WizardStep::AudioQol,
            SettingsSection::AudioQol,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            true,
            {"Off (Classic Chart)", "On"},
        },
        {
            "qol.sail_speed",
            "sail_speed",
            "Sailing speed (PH)",
            "Increase sea travel speed on the S.S. Linebeck (1.5x or 2x).",
            "",
            WizardStep::AudioQol,
            SettingsSection::AudioQol,
            SettingControlKind::Choice,
            SettingAvailability::Wired,
            true,
            {"Normal (1x)", "1.5x", "2x"},
        },
        {
            "qol.fishing_assist",
            "fishing_assist",
            "Fishing assist (PH)",
            "Hold A once a fish is hooked to reel safely without rapid touch dragging.",
            "",
            WizardStep::AudioQol,
            SettingsSection::AudioQol,
            SettingControlKind::Toggle,
            SettingAvailability::Wired,
            true,
            {"Off", "On"},
        },
        {
            // TODO(wire-when-merged: qol-skip-repeat-tutorials)
            // Bind to SuiteSettings::skip_repeat_tutorials once tutorial-skip hooks merge.
            "qol.skip_repeat_tutorials",
            "",
            "Skip repeat tutorials",
            "Skip repeated item pickup descriptions and recurring tutorial popups.",
            "wire-when-merged: qol-skip-repeat-tutorials",
            WizardStep::AudioQol,
            SettingsSection::AudioQol,
            SettingControlKind::Toggle,
            SettingAvailability::PendingIntegration,
            false,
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

std::vector<const FeatureDescriptor*> FeaturesForStep(WizardStep step, bool include_pending) {
    std::vector<const FeatureDescriptor*> out;
    for (const auto& f : GetFeatureRegistry()) {
        if (f.wizard_step != step) continue;
        if (!include_pending && f.is_pending()) continue;
        out.push_back(&f);
    }
    return out;
}

std::vector<const FeatureDescriptor*> FeaturesForSection(SettingsSection section, bool include_pending) {
    std::vector<const FeatureDescriptor*> out;
    for (const auto& f : GetFeatureRegistry()) {
        if (f.settings_section != section) continue;
        if (!include_pending && f.is_pending()) continue;
        out.push_back(&f);
    }
    return out;
}

size_t CountFeaturesByAvailability(SettingAvailability availability) {
    size_t count = 0;
    for (const auto& f : GetFeatureRegistry()) {
        if (f.availability == availability) ++count;
    }
    return count;
}

const char* WizardStepTitle(WizardStep step) {
    switch (step) {
        case WizardStep::Playstyle: return "Choose Your Way to Play";
        case WizardStep::Visuals: return "Visuals & HD Textures";
        case WizardStep::ControlsAccessibility: return "Controls, Auto-Solve & Accessibility";
        case WizardStep::AudioQol: return "Audio & Quality of Life";
        case WizardStep::Review: return "Review & Launch";
        default: return "";
    }
}

const char* WizardStepSubtitle(WizardStep step) {
    switch (step) {
        case WizardStep::Playstyle:
            return "Pick a starting profile. Every option stays editable anytime in Settings.";
        case WizardStep::Visuals:
            return "Configure screen layout, OpenGL resolution, texture filtering, and 3D frame rate.";
        case WizardStep::ControlsAccessibility:
            return "Tailor gamepad/touch input, puzzle auto-solves, and accessibility helpers.";
        case WizardStep::AudioQol:
            return "Tune volume, fast travel menus, and quality-of-life conveniences.";
        case WizardStep::Review:
            return "Confirm your setup and RetroAchievements eligibility before launching.";
        default: return "";
    }
}

const char* PlaystylePresetName(PlaystylePreset preset) {
    switch (preset) {
        case PlaystylePreset::Classic: return "Classic";
        case PlaystylePreset::Enhanced: return "Enhanced";
        case PlaystylePreset::Custom: return "Custom";
    }
    return "Custom";
}

const char* PlaystylePresetKey(PlaystylePreset preset) {
    switch (preset) {
        case PlaystylePreset::Classic: return "classic";
        case PlaystylePreset::Enhanced: return "enhanced";
        case PlaystylePreset::Custom: return "custom";
    }
    return "custom";
}

PlaystylePreset ParsePlaystylePreset(std::string_view value) {
    if (value == "classic" || value == "0") return PlaystylePreset::Classic;
    if (value == "enhanced" || value == "1") return PlaystylePreset::Enhanced;
    return PlaystylePreset::Custom;
}

}  // namespace ntr::remaster::onboarding
