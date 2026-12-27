package com.ntrrecomp.engine;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/**
 * Plain-Java 1:1 mirror of engine/remaster/onboarding/ (OnboardingRegistry, PlaystylePresets,
 * FirstTimeSetupWizard) for Android arm64 Launcher UI and unit tests.
 *
 * Zero Android UI imports so OnboardingTest runs directly on the host JVM.
 */
final class OnboardingModel {
    static final int CURRENT_WIZARD_VERSION = 1;
    static final boolean SHOW_PENDING_OPTIONS = true;

    static final String KEY_WIZARD_COMPLETED = "setup_wizard_completed";
    static final String KEY_WIZARD_VERSION = "setup_wizard_version";
    static final String KEY_PLAYSTYLE_PRESET = "playstyle_preset";

    static final int PRESET_CLASSIC = 0, PRESET_ENHANCED = 1, PRESET_CUSTOM = 2;
    static final int STEP_PLAYSTYLE = 0, STEP_VISUALS = 1, STEP_CONTROLS_ACCESSIBILITY = 2,
            STEP_AUDIO_QOL = 3, STEP_REVIEW = 4, STEP_COUNT = 5;
    static final int KIND_TOGGLE = 0, KIND_CHOICE = 1;
    static final int SECTION_SETUP = 0, SECTION_VISUALS = 1, SECTION_CONTROLS = 2,
            SECTION_ACCESSIBILITY = 3, SECTION_AUDIO_QOL = 4;

    enum Availability { WIRED, PENDING_INTEGRATION }

    static final class FeatureDescriptor {
        final String id;
        final String settingKey;
        final String label;
        final String description;
        final String pendingTodo;
        final int step;
        final int section;
        final int kind;
        final Availability availability;
        final boolean impactsRaHardcore;
        final String[] choices;

        FeatureDescriptor(String id, String settingKey, String label, String description, String pendingTodo,
                          int step, int section, int kind, Availability availability,
                          boolean impactsRaHardcore, String... choices) {
            this.id = id;
            this.settingKey = settingKey;
            this.label = label;
            this.description = description;
            this.pendingTodo = pendingTodo;
            this.step = step;
            this.section = section;
            this.kind = kind;
            this.availability = availability;
            this.impactsRaHardcore = impactsRaHardcore;
            this.choices = choices;
        }

        boolean isWired() { return availability == Availability.WIRED; }
        boolean isPending() { return availability == Availability.PENDING_INTEGRATION; }
    }

    static final class Settings {
        boolean setupWizardCompleted = false;
        int setupWizardVersion = 0;
        int playstylePreset = PRESET_CLASSIC;

        // Visuals (exact ScopedPrefs keys)
        int screen = 0;                // 0=Touch, 1=Top, 2=Both, 3=Single, 4=Auto
        boolean oneCamera = false;
        boolean singleOneCamera = true;
        boolean gpu = true;
        int scale = 2;                 // Android: 2 or 4
        boolean wide = false;
        int wideMode = 1;              // 1=16:9, 2=21:9, 3=16:10
        int texFilter = 0;             // 0..7
        boolean smooth = false;
        boolean hdText = false;
        int fixes = 0;                 // 0..3
        int frameRate = 0;             // 0..5
        boolean smoothCuts = false;
        int cinemaBars = 0;            // 0..2
        int cinemaDof = 0;             // 0..2

        // Controls & Auto-Solve Puzzles
        int padMode = 0;               // 0=Auto/Hybrid, 1=Controller, 2=Touch
        boolean padPlay = true;
        boolean stick = false;
        int virtualStylus = 1;         // 0..2
        boolean choiceSelect = true;
        boolean quickCycle = true;
        boolean lockOn = false;
        boolean freeSailing = true;
        boolean freeCam = false;
        boolean goronDirect = false;
        int zeldaMove = 0;             // 0=Drawn path, 1=Free move, 2=Direct
        boolean autoPuzzles = MenuRows.AUTO_PUZZLES_DEFAULT;
        boolean autoHourglass = false;
        boolean autoDuet = false;
        boolean fishingAssist = false;

        // Accessibility
        boolean autoBlow = true;
        boolean lidButton = true;      // DsPad "lid" touch button / close-lid action
        int itemHold = 0;              // 0=Hold, 1=Toggle
        boolean subtitles = false;
        boolean actionPrompt = false;
        boolean buttonText = false;
        boolean buttonIcons = true;
        boolean splashFade = false;    // LauncherUx.KEY_SPLASH_FADE

        // Audio & QoL
        int masterVolume = 100;        // 0..100
        boolean adventureMenu = true;
        int sailSpeed = 0;             // 0..2

        Settings copy() {
            final Settings c = new Settings();
            c.setupWizardCompleted = setupWizardCompleted;
            c.setupWizardVersion = setupWizardVersion;
            c.playstylePreset = playstylePreset;
            c.screen = screen;
            c.oneCamera = oneCamera;
            c.singleOneCamera = singleOneCamera;
            c.gpu = gpu;
            c.scale = scale;
            c.wide = wide;
            c.wideMode = wideMode;
            c.texFilter = texFilter;
            c.smooth = smooth;
            c.hdText = hdText;
            c.fixes = fixes;
            c.frameRate = frameRate;
            c.smoothCuts = smoothCuts;
            c.cinemaBars = cinemaBars;
            c.cinemaDof = cinemaDof;
            c.padMode = padMode;
            c.padPlay = padPlay;
            c.stick = stick;
            c.virtualStylus = virtualStylus;
            c.choiceSelect = choiceSelect;
            c.quickCycle = quickCycle;
            c.lockOn = lockOn;
            c.freeSailing = freeSailing;
            c.freeCam = freeCam;
            c.goronDirect = goronDirect;
            c.zeldaMove = zeldaMove;
            c.autoPuzzles = autoPuzzles;
            c.autoHourglass = autoHourglass;
            c.autoDuet = autoDuet;
            c.fishingAssist = fishingAssist;
            c.autoBlow = autoBlow;
            c.lidButton = lidButton;
            c.itemHold = itemHold;
            c.subtitles = subtitles;
            c.actionPrompt = actionPrompt;
            c.buttonText = buttonText;
            c.buttonIcons = buttonIcons;
            c.splashFade = splashFade;
            c.masterVolume = masterVolume;
            c.adventureMenu = adventureMenu;
            c.sailSpeed = sailSpeed;
            return c;
        }
    }

    static final class RaStatus {
        final boolean hardcoreEligible;
        final List<String> blockingToggles;

        RaStatus(boolean hardcoreEligible, List<String> blockingToggles) {
            this.hardcoreEligible = hardcoreEligible;
            this.blockingToggles = Collections.unmodifiableList(blockingToggles);
        }

        String shortBadge() {
            if (hardcoreEligible) return "RetroAchievements: Hardcore Eligible";
            final int n = blockingToggles.size();
            return "RetroAchievements: Softcore (" + n + (n == 1 ? " assist)" : " assists)");
        }
    }

    static final class PlaystyleCard {
        final int preset;
        final String title;
        final String subtitle;
        final String[] bullets;
        final boolean supportsQuickStart;

        PlaystyleCard(int preset, String title, String subtitle, String[] bullets, boolean supportsQuickStart) {
            this.preset = preset;
            this.title = title;
            this.subtitle = subtitle;
            this.bullets = bullets;
            this.supportsQuickStart = supportsQuickStart;
        }
    }

    static final class ItemView {
        final FeatureDescriptor desc;
        final boolean interactive;
        final String disabledReason;
        final String badge;
        final String[] choices;
        final int chosen;

        ItemView(FeatureDescriptor desc, boolean interactive, String disabledReason, String badge,
                 String[] choices, int chosen) {
            this.desc = desc;
            this.interactive = interactive;
            this.disabledReason = disabledReason;
            this.badge = badge;
            this.choices = choices;
            this.chosen = chosen;
        }
    }

    static final class ReviewSummary {
        final String playstyleName;
        final String visualsSummary;
        final String controlsSummary;
        final String accessibilitySummary;
        final String audioQolSummary;
        final RaStatus raStatus;

        ReviewSummary(String playstyleName, String visualsSummary, String controlsSummary,
                      String accessibilitySummary, String audioQolSummary, RaStatus raStatus) {
            this.playstyleName = playstyleName;
            this.visualsSummary = visualsSummary;
            this.controlsSummary = controlsSummary;
            this.accessibilitySummary = accessibilitySummary;
            this.audioQolSummary = audioQolSummary;
            this.raStatus = raStatus;
        }
    }

    private static final List<FeatureDescriptor> REGISTRY = Collections.unmodifiableList(Arrays.asList(
            // Step 2: Visuals & HD Textures
            new FeatureDescriptor("visuals.screen_layout", "screen", "Screen layout",
                    "Dual Screen (stacked), Pure Single-Screen, Touch, Top, or Auto.", "",
                    STEP_VISUALS, SECTION_VISUALS, KIND_CHOICE, Availability.WIRED, false,
                    "Touch", "Top", "Dual Screen (Both)", "Pure Single-Screen", "Auto"),
            new FeatureDescriptor("visuals.connected_dual_merge", "single_one_camera",
                    "Connected dual-screen merge",
                    "Render two-screen boss fights and cutscenes as one wide seamless camera.", "",
                    STEP_VISUALS, SECTION_VISUALS, KIND_TOGGLE, Availability.WIRED, false, "Off", "On"),
            new FeatureDescriptor("visuals.renderer", "gpu", "3D renderer",
                    "Software matches original DS hardware; OpenGL enables HD resolution and widescreen.", "",
                    STEP_VISUALS, SECTION_VISUALS, KIND_CHOICE, Availability.WIRED, false,
                    "Software (1x DS)", "OpenGL (HD)"),
            new FeatureDescriptor("visuals.resolution", "scale", "Internal 3D resolution",
                    "Internal OpenGL rendering multiplier (Android: 2x balanced or 4x high).", "",
                    STEP_VISUALS, SECTION_VISUALS, KIND_CHOICE, Availability.WIRED, false, "2x", "4x"),
            new FeatureDescriptor("visuals.widescreen", "wide", "Aspect ratio / Widescreen",
                    "Extend the 3D view beyond native 4:3 with HUD anchored at screen edges.", "",
                    STEP_VISUALS, SECTION_VISUALS, KIND_CHOICE, Availability.WIRED, false,
                    "4:3 (Classic)", "16:10", "16:9", "21:9"),
            new FeatureDescriptor("visuals.tex_filter", "tex_filter", "Built-in texture upscaler",
                    "Upscale 3D pixel art with Smooth, xBR (2x-4x), or HQx (2x-4x) on OpenGL.", "",
                    STEP_VISUALS, SECTION_VISUALS, KIND_CHOICE, Availability.WIRED, false,
                    "Off", "Smooth", "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"),
            // TODO(wire-when-merged: painted-kuwahara-textures)
            new FeatureDescriptor("visuals.painted_kuwahara", "", "Painted / Kuwahara upscaler",
                    "Painterly oil-brush texture upscaler for cel-shaded surfaces.",
                    "wire-when-merged: painted-kuwahara-textures",
                    STEP_VISUALS, SECTION_VISUALS, KIND_TOGGLE, Availability.PENDING_INTEGRATION, false, "Off", "On"),
            // TODO(wire-when-merged: external-hd-texture-packs)
            new FeatureDescriptor("visuals.external_hd_packs", "", "External HD texture packs",
                    "Load user-supplied HD texture replacement packs from the game data folder.",
                    "wire-when-merged: external-hd-texture-packs",
                    STEP_VISUALS, SECTION_VISUALS, KIND_TOGGLE, Availability.PENDING_INTEGRATION, false, "Off", "On"),
            // TODO(wire-when-merged: rom-asset-bake-cache)
            new FeatureDescriptor("visuals.asset_cache_bake", "", "First-boot ROM asset cache bake",
                    "Pre-bake upscaled ROM textures once before launch for stutter-free play.",
                    "wire-when-merged: rom-asset-bake-cache",
                    STEP_VISUALS, SECTION_VISUALS, KIND_TOGGLE, Availability.PENDING_INTEGRATION, false, "Off", "On"),
            new FeatureDescriptor("visuals.hd_text", "hd_text", "HD dialogue text",
                    "Render dialogue boxes with crisp RocknRoll One vector typography.", "",
                    STEP_VISUALS, SECTION_VISUALS, KIND_TOGGLE, Availability.WIRED, false, "Off", "On"),
            new FeatureDescriptor("visuals.frame_rate", "frame_rate", "3D frame rate (gx_interp)",
                    "Native 30 FPS or interpolated 60-240 Hz 3D motion.", "",
                    STEP_VISUALS, SECTION_VISUALS, KIND_CHOICE, Availability.WIRED, false,
                    "30 FPS Native", "60 Hz", "120 Hz", "144 Hz", "165 Hz", "240 Hz"),
            new FeatureDescriptor("visuals.postfx_preset", "cinema_dof", "Camera & Depth-of-Field effects",
                    "Balanced enables smooth camera cuts (default on mobile); High adds Depth of Field.", "",
                    STEP_VISUALS, SECTION_VISUALS, KIND_CHOICE, Availability.WIRED, false,
                    "Off", "Balanced", "High"),
            // TODO(wire-when-merged: remaster-lighting-shadows-mxao)
            new FeatureDescriptor("visuals.shadows_mxao", "", "Dynamic shadows, rim lighting & MXAO",
                    "Enhanced cel-shaded rim lighting, soft shadows, and ambient occlusion.",
                    "wire-when-merged: remaster-lighting-shadows-mxao",
                    STEP_VISUALS, SECTION_VISUALS, KIND_CHOICE, Availability.PENDING_INTEGRATION, false,
                    "Off", "Balanced", "High"),

            // Step 3: Controls, Auto-Solve Puzzles & Accessibility
            new FeatureDescriptor("controls.style", "pad_mode", "Primary control style",
                    "Hybrid auto-switches between controller and touch; Gamepad keeps stylus-free play.", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_CONTROLS, KIND_CHOICE, Availability.WIRED, false,
                    "Hybrid (Auto)", "Gamepad (Stylus-Free)", "Touch / Stylus"),
            new FeatureDescriptor("controls.auto_puzzles", "auto_puzzles", "Auto-solve touch & drawing puzzles",
                    "Auto-complete touch rubbing, map marking, and drawing puzzles on controller (PH).", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_CONTROLS, KIND_TOGGLE, Availability.WIRED, true,
                    "Off (Manual)", "On"),
            // TODO(wire-when-merged: discovery-gated-puzzle-autosolve)
            new FeatureDescriptor("controls.auto_puzzles_discovery", "", "Discovery-gated auto-solve mode",
                    "Unlock puzzle auto-solve only after discovering the in-game clue.",
                    "wire-when-merged: discovery-gated-puzzle-autosolve",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_CONTROLS, KIND_CHOICE, Availability.PENDING_INTEGRATION, true,
                    "Off (Manual)", "Discovery-Gated", "Always Available"),
            new FeatureDescriptor("controls.auto_hourglass", "auto_hourglass", "Phantom Sphere auto-draw (PH)",
                    "Draw the Phantom Sphere hourglass automatically with a button press in final fights.", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_CONTROLS, KIND_TOGGLE, Availability.WIRED, true, "Off", "On"),
            new FeatureDescriptor("controls.auto_duet", "auto_duet", "Spirit Flute Auto Duet (ST)",
                    "Play the player's part of Lokomo Spirit Flute duets automatically.", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_CONTROLS, KIND_TOGGLE, Availability.WIRED, true, "Off", "On"),
            new FeatureDescriptor("controls.companion_assist", "zelda_move",
                    "Companion controls (Gongoron / Phantom Zelda)",
                    "Direct gamepad controls for Gongoron (PH) and Phantom Zelda (ST) without stylus paths.", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_CONTROLS, KIND_CHOICE, Availability.WIRED, true,
                    "Classic Stylus (DS)", "Free Move", "Direct Buttons"),
            new FeatureDescriptor("accessibility.mic_blow_remap", "auto_blow",
                    "Mic / Blow action remap & Spirit Flute assist",
                    "Use button/touch Mic and auto-blow on flute pipes instead of physical mic.", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_TOGGLE, Availability.WIRED, false,
                    "Off", "On"),
            new FeatureDescriptor("accessibility.lid_close_remap", "show_lid",
                    "DS lid-close / fold button remap",
                    "Show one-tap Lid button for DS hinge-close puzzles (Sea Chart stamp).", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_TOGGLE, Availability.WIRED, false,
                    "Off", "On"),
            new FeatureDescriptor("accessibility.item_hold", "item_hold", "Item ready input (Hold vs. Toggle)",
                    "Toggle lets a single L/R press keep an item ready for aiming instead of holding.", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_CHOICE, Availability.WIRED, false,
                    "Hold", "Toggle"),
            // TODO(wire-when-merged: accessibility-hold-toggle-extended)
            new FeatureDescriptor("accessibility.hold_toggle_extended", "", "Toggle inputs for Shield, Roll & Run",
                    "Convert held shield, roll, and run actions into single-press toggles.",
                    "wire-when-merged: accessibility-hold-toggle-extended",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_TOGGLE, Availability.PENDING_INTEGRATION,
                    false, "Hold", "Toggle"),
            new FeatureDescriptor("accessibility.subtitles", "subtitles", "Top-screen dialogue subtitles",
                    "Mirror top-screen dialogue onto the active touch screen when viewing a single screen.", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_TOGGLE, Availability.WIRED, false,
                    "Off", "On"),
            new FeatureDescriptor("accessibility.button_prompts", "button_text",
                    "Controller prompts & action labels",
                    "Show Speak/Open prompts and translate stylus instructions to your active controls.", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_TOGGLE, Availability.WIRED, false,
                    "Off", "On"),
            new FeatureDescriptor("accessibility.reduced_intro_motion", "splash_fade",
                    "Reduced launcher intro motion",
                    "Use a gentle fade instead of the rotating hourglass intro animation.", "",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_TOGGLE, Availability.WIRED, false,
                    "Full Motion", "Fade Only"),
            // TODO(wire-when-merged: theater-mode-dialogue-auto-advance)
            new FeatureDescriptor("accessibility.dialogue_auto_advance", "", "Cutscene dialogue auto-advance",
                    "Automatically advance cutscene dialogue boxes at your preferred reading pace.",
                    "wire-when-merged: theater-mode-dialogue-auto-advance",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_CHOICE, Availability.PENDING_INTEGRATION,
                    false, "Manual", "Slow", "Normal", "Fast"),
            // TODO(wire-when-merged: accessibility-ui-scale)
            new FeatureDescriptor("accessibility.ui_scale", "", "UI scale & readability",
                    "Scale menus and HUD prompts for handhelds and high-DPI phones.",
                    "wire-when-merged: accessibility-ui-scale",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_CHOICE, Availability.PENDING_INTEGRATION,
                    false, "100%", "125%", "150%"),
            // TODO(wire-when-merged: accessibility-high-contrast-hud)
            new FeatureDescriptor("accessibility.high_contrast_hud", "",
                    "High-contrast reticle & colorblind-safe HUD",
                    "Boost aiming reticle visibility and colorblind-safe HUD indicators.",
                    "wire-when-merged: accessibility-high-contrast-hud",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_TOGGLE, Availability.PENDING_INTEGRATION,
                    false, "Off", "On"),
            // TODO(wire-when-merged: accessibility-reduced-shake-flash)
            new FeatureDescriptor("accessibility.reduced_shake_flash", "", "Reduced screen shake & flash",
                    "Dampen intense camera shake and full-screen white/bright flashes.",
                    "wire-when-merged: accessibility-reduced-shake-flash",
                    STEP_CONTROLS_ACCESSIBILITY, SECTION_ACCESSIBILITY, KIND_TOGGLE, Availability.PENDING_INTEGRATION,
                    false, "Off", "On"),

            // Step 4: Audio & Quality of Life
            new FeatureDescriptor("audio.master_volume", "master_volume", "Master game volume",
                    "Overall in-game audio level (0% muted to 100% native DS level).", "",
                    STEP_AUDIO_QOL, SECTION_AUDIO_QOL, KIND_CHOICE, Availability.WIRED, false,
                    "0%", "25%", "50%", "75%", "100%"),
            // TODO(wire-when-merged: audio-remaster-48-96khz-hrtf)
            new FeatureDescriptor("audio.remaster_quality", "", "Audio remastering (48 / 96 kHz)",
                    "High-sample-rate resampled DS audio synthesis pipeline.",
                    "wire-when-merged: audio-remaster-48-96khz-hrtf",
                    STEP_AUDIO_QOL, SECTION_AUDIO_QOL, KIND_CHOICE, Availability.PENDING_INTEGRATION, false,
                    "Native DS", "Remastered 48 kHz", "Remastered 96 kHz"),
            // TODO(wire-when-merged: audio-remaster-48-96khz-hrtf)
            new FeatureDescriptor("audio.spatial_hrtf", "", "Spatial audio / HRTF",
                    "Binaural headphone spatialization for 3D environmental audio.",
                    "wire-when-merged: audio-remaster-48-96khz-hrtf",
                    STEP_AUDIO_QOL, SECTION_AUDIO_QOL, KIND_TOGGLE, Availability.PENDING_INTEGRATION, false,
                    "Off", "On"),
            new FeatureDescriptor("qol.adventure_fast_travel", "adventure_menu",
                    "Adventure Menu & progression fast travel",
                    "Unified tabbed pause menu with progression-respecting Golden Frog / Warp Gate fast travel.", "",
                    STEP_AUDIO_QOL, SECTION_AUDIO_QOL, KIND_TOGGLE, Availability.WIRED, false, "Off", "On"),
            new FeatureDescriptor("qol.free_sailing", "free_sailing", "Direct free sailing (PH)",
                    "Steer the S.S. Linebeck directly at sea instead of drawing routes on the chart.", "",
                    STEP_AUDIO_QOL, SECTION_AUDIO_QOL, KIND_TOGGLE, Availability.WIRED, true,
                    "Off (Classic Chart)", "On"),
            new FeatureDescriptor("qol.sail_speed", "sail_speed", "Sailing speed (PH)",
                    "Increase sea travel speed on the S.S. Linebeck (1.5x or 2x).", "",
                    STEP_AUDIO_QOL, SECTION_AUDIO_QOL, KIND_CHOICE, Availability.WIRED, true,
                    "Normal (1x)", "1.5x", "2x"),
            new FeatureDescriptor("qol.fishing_assist", "fishing_assist", "Fishing assist (PH)",
                    "Hold A once a fish is hooked to reel safely without rapid touch dragging.", "",
                    STEP_AUDIO_QOL, SECTION_AUDIO_QOL, KIND_TOGGLE, Availability.WIRED, true, "Off", "On"),
            // TODO(wire-when-merged: qol-skip-repeat-tutorials)
            new FeatureDescriptor("qol.skip_repeat_tutorials", "", "Skip repeat tutorials",
                    "Skip repeated item pickup descriptions and recurring tutorial popups.",
                    "wire-when-merged: qol-skip-repeat-tutorials",
                    STEP_AUDIO_QOL, SECTION_AUDIO_QOL, KIND_TOGGLE, Availability.PENDING_INTEGRATION, false,
                    "Off", "On")
    ));

    private OnboardingModel() {}

    static List<FeatureDescriptor> allFeatures() { return REGISTRY; }

    static FeatureDescriptor findFeature(String id) {
        for (FeatureDescriptor f : REGISTRY) if (f.id.equals(id)) return f;
        return null;
    }

    static List<FeatureDescriptor> featuresForStep(int step, boolean includePending) {
        final List<FeatureDescriptor> out = new ArrayList<>();
        for (FeatureDescriptor f : REGISTRY) {
            if (f.step != step) continue;
            if (!includePending && f.isPending()) continue;
            out.add(f);
        }
        return out;
    }

    static List<FeatureDescriptor> featuresForSection(int section, boolean includePending) {
        final List<FeatureDescriptor> out = new ArrayList<>();
        for (FeatureDescriptor f : REGISTRY) {
            if (f.section != section) continue;
            if (!includePending && f.isPending()) continue;
            out.add(f);
        }
        return out;
    }

    static int countByAvailability(Availability avail) {
        int n = 0;
        for (FeatureDescriptor f : REGISTRY) if (f.availability == avail) n++;
        return n;
    }

    static boolean shouldAutoShowWizard(boolean completed, boolean bench, boolean relaunch, boolean intentStart) {
        return !completed && !bench && !relaunch && !intentStart;
    }

    static String stepTitle(int step) {
        switch (step) {
            case STEP_PLAYSTYLE: return "Choose Your Way to Play";
            case STEP_VISUALS: return "Visuals & HD Textures";
            case STEP_CONTROLS_ACCESSIBILITY: return "Controls, Auto-Solve & Accessibility";
            case STEP_AUDIO_QOL: return "Audio & Quality of Life";
            case STEP_REVIEW: return "Review & Launch";
            default: return "";
        }
    }

    static String stepSubtitle(int step) {
        switch (step) {
            case STEP_PLAYSTYLE: return "Pick a starting profile. Every option stays editable anytime in Settings.";
            case STEP_VISUALS: return "Configure screen layout, OpenGL resolution, texture filtering, and 3D frame rate.";
            case STEP_CONTROLS_ACCESSIBILITY: return "Tailor gamepad/touch input, puzzle auto-solves, and accessibility helpers.";
            case STEP_AUDIO_QOL: return "Tune volume, fast travel menus, and quality-of-life conveniences.";
            case STEP_REVIEW: return "Confirm your setup and RetroAchievements eligibility before launching.";
            default: return "";
        }
    }

    static String presetName(int preset) {
        if (preset == PRESET_CLASSIC) return "Classic";
        if (preset == PRESET_ENHANCED) return "Enhanced";
        return "Custom";
    }

    static String presetKey(int preset) {
        if (preset == PRESET_CLASSIC) return "classic";
        if (preset == PRESET_ENHANCED) return "enhanced";
        return "custom";
    }

    static int parsePreset(String key) {
        if ("classic".equals(key) || "0".equals(key)) return PRESET_CLASSIC;
        if ("enhanced".equals(key) || "1".equals(key)) return PRESET_ENHANCED;
        return PRESET_CUSTOM;
    }

    static void applyClassicPreset(Settings s) {
        s.playstylePreset = PRESET_CLASSIC;
        s.screen = 2;  // Both
        s.oneCamera = false;
        s.singleOneCamera = false;
        s.gpu = false;
        s.scale = 2;
        s.wide = false;
        s.wideMode = 1;
        s.texFilter = 0;
        s.smooth = false;
        s.hdText = false;
        s.fixes = 0;
        s.frameRate = 0;
        s.smoothCuts = false;
        s.cinemaBars = 0;
        s.cinemaDof = 0;

        s.padMode = 0;
        s.padPlay = false;
        s.stick = false;
        s.virtualStylus = 1;
        s.choiceSelect = false;
        s.quickCycle = false;
        s.lockOn = false;
        s.freeSailing = false;
        s.freeCam = false;
        s.goronDirect = false;
        s.zeldaMove = 0;
        s.autoPuzzles = false;
        s.autoHourglass = false;
        s.autoDuet = false;
        s.fishingAssist = false;

        s.autoBlow = false;
        s.lidButton = true;
        s.itemHold = 0;
        s.subtitles = false;
        s.actionPrompt = false;
        s.buttonText = false;
        s.buttonIcons = true;

        s.masterVolume = 100;
        s.adventureMenu = false;
        s.sailSpeed = 0;
    }

    /** Enhanced defaults tuned safely for Android/mobile GPU performance floors. */
    static void applyEnhancedPresetMobile(Settings s) {
        s.playstylePreset = PRESET_ENHANCED;
        s.screen = 3;  // Single
        s.oneCamera = true;
        s.singleOneCamera = true;
        s.gpu = true;
        s.scale = 2;        // Balanced 2x mobile default
        s.wide = true;
        s.wideMode = 1;     // 16:9
        s.texFilter = 1;    // Smooth (Adreno/Mali friendly)
        s.smooth = false;
        s.hdText = true;
        s.fixes = 1;        // Seams
        s.frameRate = 1;    // 60 Hz
        s.smoothCuts = true;
        s.cinemaBars = 0;
        s.cinemaDof = 0;    // Off on mobile to preserve 60 fps headroom

        s.padMode = 0;
        s.padPlay = true;
        s.stick = true;
        s.virtualStylus = 1;
        s.choiceSelect = true;
        s.quickCycle = true;
        s.lockOn = true;
        s.freeSailing = true;
        s.freeCam = true;
        s.goronDirect = true;
        s.zeldaMove = 2;    // Direct
        s.autoPuzzles = true;
        s.autoHourglass = false;
        s.autoDuet = false;
        s.fishingAssist = false;

        s.autoBlow = true;
        s.lidButton = true;
        s.itemHold = 0;
        s.subtitles = true;
        s.actionPrompt = true;
        s.buttonText = true;
        s.buttonIcons = true;

        s.masterVolume = 100;
        s.adventureMenu = true;
        s.sailSpeed = 0;
    }

    static RaStatus evaluateRaStatus(Settings s) {
        final List<String> blockers = new ArrayList<>();
        if (s.autoPuzzles) blockers.add("Auto-solve touch & drawing puzzles");
        if (s.autoHourglass) blockers.add("Phantom Sphere auto-draw (PH)");
        if (s.autoDuet) blockers.add("Spirit Flute Auto Duet (ST)");
        if (s.fishingAssist) blockers.add("Fishing assist (PH)");
        if (s.sailSpeed > 0) blockers.add("Sailing speed boost (PH)");
        if (s.freeSailing) blockers.add("Direct free sailing (PH)");
        if (s.goronDirect) blockers.add("Gongoron direct controls (PH)");
        if (s.zeldaMove > 0) blockers.add("Phantom Zelda Free/Direct controls (ST)");
        if (s.freeCam) blockers.add("Free camera");
        if (s.lockOn) blockers.add("Enemy lock-on (PH)");
        return new RaStatus(blockers.isEmpty(), blockers);
    }

    private static int widescreenChoice(Settings s) {
        if (!s.wide || !s.gpu) return 0;
        if (s.wideMode == 3) return 1;
        if (s.wideMode == 1) return 2;
        if (s.wideMode == 2) return 3;
        return 0;
    }

    private static int volumeToStep(int vol) {
        if (vol <= 12) return 0;
        if (vol <= 37) return 1;
        if (vol <= 62) return 2;
        if (vol <= 87) return 3;
        return 4;
    }

    static int readChoiceIndex(FeatureDescriptor d, Settings s) {
        if (d.isPending()) return -1;
        switch (d.id) {
            case "visuals.screen_layout": return Math.max(0, Math.min(4, s.screen));
            case "visuals.connected_dual_merge": return (s.singleOneCamera || s.oneCamera) ? 1 : 0;
            case "visuals.renderer": return s.gpu ? 1 : 0;
            case "visuals.resolution": return s.scale >= 4 ? 1 : 0;
            case "visuals.widescreen": return widescreenChoice(s);
            case "visuals.tex_filter": return Math.max(0, Math.min(7, s.texFilter));
            case "visuals.hd_text": return s.hdText ? 1 : 0;
            case "visuals.frame_rate": return Math.max(0, Math.min(5, s.frameRate));
            case "visuals.postfx_preset": return s.cinemaDof > 0 ? 2 : (s.smoothCuts ? 1 : 0);
            case "controls.style": return Math.max(0, Math.min(2, s.padMode));
            case "controls.auto_puzzles": return s.autoPuzzles ? 1 : 0;
            case "controls.auto_hourglass": return s.autoHourglass ? 1 : 0;
            case "controls.auto_duet": return s.autoDuet ? 1 : 0;
            case "controls.companion_assist":
                if (s.zeldaMove == 2 || s.goronDirect) return 2;
                return s.zeldaMove == 1 ? 1 : 0;
            case "accessibility.mic_blow_remap": return s.autoBlow ? 1 : 0;
            case "accessibility.lid_close_remap": return s.lidButton ? 1 : 0;
            case "accessibility.item_hold": return Math.max(0, Math.min(1, s.itemHold));
            case "accessibility.subtitles": return s.subtitles ? 1 : 0;
            case "accessibility.button_prompts": return (s.buttonText || s.actionPrompt) ? 1 : 0;
            case "accessibility.reduced_intro_motion": return s.splashFade ? 1 : 0;
            case "audio.master_volume": return volumeToStep(s.masterVolume);
            case "qol.adventure_fast_travel": return s.adventureMenu ? 1 : 0;
            case "qol.free_sailing": return s.freeSailing ? 1 : 0;
            case "qol.sail_speed": return Math.max(0, Math.min(2, s.sailSpeed));
            case "qol.fishing_assist": return s.fishingAssist ? 1 : 0;
            default: return -1;
        }
    }

    static boolean applyChoiceIndex(FeatureDescriptor d, int choice, Settings s) {
        if (d.isPending()) return false;
        switch (d.id) {
            case "visuals.screen_layout":
                s.screen = Math.max(0, Math.min(4, choice));
                return true;
            case "visuals.connected_dual_merge":
                s.oneCamera = choice != 0;
                s.singleOneCamera = choice != 0;
                return true;
            case "visuals.renderer":
                s.gpu = choice != 0;
                if (!s.gpu) { s.wide = false; s.texFilter = 0; s.cinemaDof = 0; }
                return true;
            case "visuals.resolution":
                if (!s.gpu) return false;
                s.scale = choice >= 1 ? 4 : 2;
                return true;
            case "visuals.widescreen":
                if (!s.gpu && choice != 0) return false;
                if (choice == 0) { s.wide = false; }
                else {
                    s.wide = true;
                    s.wideMode = choice == 1 ? 3 : (choice == 2 ? 1 : 2);
                }
                return true;
            case "visuals.tex_filter":
                if (!s.gpu) return false;
                s.texFilter = Math.max(0, Math.min(7, choice));
                return true;
            case "visuals.hd_text":
                s.hdText = choice != 0;
                return true;
            case "visuals.frame_rate":
                s.frameRate = Math.max(0, Math.min(5, choice));
                return true;
            case "visuals.postfx_preset":
                final int p = Math.max(0, Math.min(s.gpu ? 2 : 1, choice));
                s.smoothCuts = p >= 1;
                s.cinemaDof = p >= 2 ? 1 : 0;
                return true;
            case "controls.style":
                s.padMode = Math.max(0, Math.min(2, choice));
                final boolean touchOnly = s.padMode == 2;
                s.padPlay = !touchOnly;
                s.stick = !touchOnly;
                s.choiceSelect = !touchOnly;
                s.quickCycle = !touchOnly;
                return true;
            case "controls.auto_puzzles":
                s.autoPuzzles = choice != 0;
                return true;
            case "controls.auto_hourglass":
                s.autoHourglass = choice != 0;
                return true;
            case "controls.auto_duet":
                s.autoDuet = choice != 0;
                return true;
            case "controls.companion_assist":
                final int c = Math.max(0, Math.min(2, choice));
                s.zeldaMove = c;
                s.goronDirect = c == 2;
                return true;
            case "accessibility.mic_blow_remap":
                s.autoBlow = choice != 0;
                return true;
            case "accessibility.lid_close_remap":
                s.lidButton = choice != 0;
                return true;
            case "accessibility.item_hold":
                s.itemHold = Math.max(0, Math.min(1, choice));
                return true;
            case "accessibility.subtitles":
                s.subtitles = choice != 0;
                return true;
            case "accessibility.button_prompts":
                s.buttonText = choice != 0;
                s.actionPrompt = choice != 0;
                s.buttonIcons = true;
                return true;
            case "accessibility.reduced_intro_motion":
                s.splashFade = choice != 0;
                return true;
            case "audio.master_volume":
                final int[] vols = {0, 25, 50, 75, 100};
                s.masterVolume = vols[Math.max(0, Math.min(4, choice))];
                return true;
            case "qol.adventure_fast_travel":
                s.adventureMenu = choice != 0;
                return true;
            case "qol.free_sailing":
                s.freeSailing = choice != 0;
                return true;
            case "qol.sail_speed":
                s.sailSpeed = Math.max(0, Math.min(2, choice));
                return true;
            case "qol.fishing_assist":
                s.fishingAssist = choice != 0;
                return true;
            default:
                return false;
        }
    }

    private static boolean featureImpactsRaNow(String id, Settings s) {
        switch (id) {
            case "controls.auto_puzzles": return s.autoPuzzles;
            case "controls.auto_hourglass": return s.autoHourglass;
            case "controls.auto_duet": return s.autoDuet;
            case "controls.companion_assist": return s.goronDirect || s.zeldaMove > 0;
            case "qol.free_sailing": return s.freeSailing;
            case "qol.sail_speed": return s.sailSpeed > 0;
            case "qol.fishing_assist": return s.fishingAssist;
            default: return false;
        }
    }

    static ItemView buildItemView(FeatureDescriptor d, Settings s) {
        if (d.isPending()) {
            return new ItemView(d, false, "Coming Soon", "Coming Soon", d.choices, 0);
        }
        boolean interactive = true;
        String disabledReason = "";
        String badge = "";
        if (!s.gpu && ("visuals.resolution".equals(d.id) || "visuals.widescreen".equals(d.id)
                || "visuals.tex_filter".equals(d.id))) {
            interactive = false;
            disabledReason = "Requires OpenGL";
            badge = "OpenGL";
        }
        final int chosen = Math.max(0, Math.min(d.choices.length - 1, readChoiceIndex(d, s)));
        if (badge.isEmpty() && d.impactsRaHardcore && featureImpactsRaNow(d.id, s)) {
            badge = "RA Softcore";
        }
        return new ItemView(d, interactive, disabledReason, badge, d.choices, chosen);
    }

    static final class WizardSession {
        private boolean active;
        private boolean completed;
        private boolean cancelled;
        private boolean rerun;
        private int step = STEP_PLAYSTYLE;
        private int selectedPreset = PRESET_ENHANCED;
        private Settings initial = new Settings();
        private Settings draft = new Settings();
        private Settings result = new Settings();

        void begin(Settings current, boolean isRerun) {
            active = true;
            completed = false;
            cancelled = false;
            rerun = isRerun;
            step = STEP_PLAYSTYLE;
            initial = current.copy();
            result = current.copy();
            if (isRerun) {
                draft = current.copy();
                selectedPreset = current.playstylePreset;
            } else {
                selectedPreset = PRESET_ENHANCED;
                draft = current.copy();
                applyEnhancedPresetMobile(draft);
            }
        }

        boolean isActive() { return active; }
        boolean isCompleted() { return completed; }
        boolean wasCancelled() { return cancelled; }
        boolean isRerun() { return rerun; }
        int currentStep() { return step; }
        int selectedPreset() { return selectedPreset; }
        Settings draftSettings() { return draft; }
        Settings finalSettings() { return result; }

        List<PlaystyleCard> playstyleCards() {
            final int wired = countByAvailability(Availability.WIRED);
            final int pending = countByAvailability(Availability.PENDING_INTEGRATION);
            return Arrays.asList(
                    new PlaystyleCard(PRESET_CLASSIC, "Classic", "Authentic original Nintendo DS presentation",
                            new String[] {
                                    "Dual Screen (Both), Software 1x, 4:3, native 30 FPS",
                                    "All texture filters, post-FX, and assists OFF (0.0 ms parity)",
                                    "RetroAchievements Hardcore eligible out of the box"
                            }, true),
                    new PlaystyleCard(PRESET_ENHANCED, "Enhanced (Recommended)",
                            "Modern widescreen remaster tuned for mobile & handhelds",
                            new String[] {
                                    "Pure Single-Screen 16:9, OpenGL 2x, Smooth filter, 60 Hz, HD text",
                                    "Full gamepad & companion controls (Gongoron / Phantom Zelda)",
                                    "Auto-solve touch puzzles, subtitles, action prompts & fast travel"
                            }, true),
                    new PlaystyleCard(PRESET_CUSTOM, "Custom", "Configure every category step by step",
                            new String[] {
                                    wired + " live settings across Visuals, Controls, Accessibility & QoL",
                                    pending + " upcoming remaster options previewed as Coming Soon",
                                    "Live RetroAchievements Hardcore / Softcore preview before launch"
                            }, false)
            );
        }

        void selectPreset(int preset) {
            selectedPreset = preset;
            if (preset == PRESET_CLASSIC) applyClassicPreset(draft);
            else if (preset == PRESET_ENHANCED) applyEnhancedPresetMobile(draft);
            else draft.playstylePreset = PRESET_CUSTOM;
        }

        boolean quickStartFinish() {
            if (!active || step != STEP_PLAYSTYLE || selectedPreset == PRESET_CUSTOM) return false;
            commitAndFinish();
            return true;
        }

        void customizeDetails() {
            if (active) step = STEP_VISUALS;
        }

        boolean nextStep() {
            if (!active) return false;
            if (step == STEP_REVIEW) {
                commitAndFinish();
                return true;
            }
            step++;
            return true;
        }

        boolean prevStep() {
            if (!active || step == STEP_PLAYSTYLE) return false;
            step--;
            return true;
        }

        void goToStep(int target) {
            if (active && target >= 0 && target < STEP_COUNT) step = target;
        }

        void cancel() {
            if (!active) return;
            active = false;
            completed = false;
            cancelled = true;
            if (rerun) {
                result = initial.copy();
            } else {
                result = initial.copy();
                applyClassicPreset(result);
                result.setupWizardCompleted = true;
                result.setupWizardVersion = CURRENT_WIZARD_VERSION;
            }
        }

        void commitAndFinish() {
            draft.setupWizardCompleted = true;
            draft.setupWizardVersion = CURRENT_WIZARD_VERSION;
            result = draft.copy();
            active = false;
            completed = true;
            cancelled = false;
        }

        List<ItemView> currentStepItems() {
            final List<ItemView> out = new ArrayList<>();
            for (FeatureDescriptor d : featuresForStep(step, SHOW_PENDING_OPTIONS)) {
                out.add(buildItemView(d, draft));
            }
            return out;
        }

        boolean adjustFeature(String featureId, int delta) {
            if (!active) return false;
            final FeatureDescriptor d = findFeature(featureId);
            if (d == null || d.isPending()) return false;
            final ItemView cur = buildItemView(d, draft);
            if (!cur.interactive || cur.choices.length == 0) return false;
            final int n = cur.choices.length;
            final int next = ((cur.chosen + delta) % n + n) % n;
            if (!applyChoiceIndex(d, next, draft)) return false;
            selectedPreset = PRESET_CUSTOM;
            draft.playstylePreset = PRESET_CUSTOM;
            return true;
        }

        ReviewSummary reviewSummary() {
            final String[] layouts = {"Touch", "Top", "Dual Screen", "Pure Single-Screen", "Auto"};
            final String[] tex = ScopedPrefs.TEX_FILTER_NAMES;
            final String[] fr = {"30 FPS Native", "60 Hz", "120 Hz", "144 Hz", "165 Hz", "240 Hz"};
            final String ren = draft.gpu ? ("OpenGL " + (draft.scale >= 4 ? "4x" : "2x")) : "Software 1x";
            final String wide = (draft.gpu && draft.wide)
                    ? (draft.wideMode == 3 ? "16:10" : draft.wideMode == 2 ? "21:9" : "16:9") : "4:3";
            final String vis = layouts[Math.max(0, Math.min(4, draft.screen))] + " \u00b7 " + ren + " \u00b7 " + wide
                    + " \u00b7 Textures: " + tex[Math.max(0, Math.min(7, draft.texFilter))]
                    + " \u00b7 " + fr[Math.max(0, Math.min(5, draft.frameRate))]
                    + (draft.hdText ? " \u00b7 HD Text" : "");

            final String[] modes = {"Hybrid (Auto)", "Gamepad (Stylus-Free)", "Touch / Stylus"};
            final String[] comps = {"Classic Stylus", "Free Move", "Direct Buttons"};
            final int comp = (draft.zeldaMove == 2 || draft.goronDirect) ? 2 : (draft.zeldaMove == 1 ? 1 : 0);
            final String ctrl = modes[Math.max(0, Math.min(2, draft.padMode))]
                    + " \u00b7 Auto-Solve Puzzles: " + (draft.autoPuzzles ? "On" : "Off")
                    + " \u00b7 Companions: " + comps[comp];

            final String acc = "Mic/Blow Remap: " + (draft.autoBlow ? "On" : "Off")
                    + " \u00b7 Lid Button: " + (draft.lidButton ? "On" : "Off")
                    + " \u00b7 Item Ready: " + (draft.itemHold != 0 ? "Toggle" : "Hold")
                    + " \u00b7 Subtitles: " + (draft.subtitles ? "On" : "Off");

            final String[] sails = {"1x", "1.5x", "2x"};
            final String qol = "Volume: " + draft.masterVolume + "%"
                    + " \u00b7 Adventure Menu & Fast Travel: " + (draft.adventureMenu ? "On" : "Off")
                    + " \u00b7 Free Sailing: " + (draft.freeSailing ? "On" : "Off")
                    + " \u00b7 Sail Speed: " + sails[Math.max(0, Math.min(2, draft.sailSpeed))];

            return new ReviewSummary(presetName(draft.playstylePreset), vis, ctrl, acc, qol, evaluateRaStatus(draft));
        }
    }
}
