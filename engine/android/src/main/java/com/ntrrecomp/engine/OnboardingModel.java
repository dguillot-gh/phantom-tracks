package com.ntrrecomp.engine;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * Pure-Java 1:1 mirror of engine/remaster/onboarding/ (OnboardingRegistry, PlaystylePresets,
 * FirstTimeSetupWizard). Zero Android framework dependencies so JVM unit tests run fast, and
 * engine/tests/test_onboarding.cpp parses this file directly to fail if keys, choices, or defaults
 * ever drift from C++.
 */
final class OnboardingModel {
    static final int CURRENT_WIZARD_VERSION = 2;
    static final String KEY_WIZARD_COMPLETED = "setup_wizard_completed";
    static final String KEY_WIZARD_VERSION = "setup_wizard_version";
    static final String KEY_PLAYSTYLE_PRESET = "playstyle_preset";

    static final int STEP_HOW_YOU_PLAY = 0;
    static final int STEP_THE_LOOK = 1;
    static final int STEP_HELP = 2;
    static final int STEP_SUMMARY = 3;
    static final int STEP_COUNT = 4;

    static final int INPUT_KEYBOARD_MOUSE = 0;
    static final int INPUT_CONTROLLER = 1;
    static final int INPUT_TOUCH = 2;

    static final int PRESET_CLASSIC = 0;
    static final int PRESET_ENHANCED = 1;
    static final int PRESET_CUSTOM = 2;

    static final int KIND_TOGGLE = 0;
    static final int KIND_CHOICE = 1;

    static final class FeatureDescriptor {
        final String id;
        final String settingKey;
        final String label;
        final String description;
        final int wizardStep;
        final int kind;
        final int defaultChoice;
        final String[] choices;

        FeatureDescriptor(String id, String settingKey, String label, String description,
                          int wizardStep, int kind, int defaultChoice, String[] choices) {
            this.id = id;
            this.settingKey = settingKey;
            this.label = label;
            this.description = description;
            this.wizardStep = wizardStep;
            this.kind = kind;
            this.defaultChoice = defaultChoice;
            this.choices = choices;
        }
    }

    static final class ChoiceCard {
        final int choiceIndex;
        final String title;
        final String subtitle;
        final String[] bullets;

        ChoiceCard(int choiceIndex, String title, String subtitle, String[] bullets) {
            this.choiceIndex = choiceIndex;
            this.title = title;
            this.subtitle = subtitle;
            this.bullets = bullets;
        }
    }

    static final class ItemView {
        final FeatureDescriptor desc;
        final String[] choices;
        final int chosen;

        ItemView(FeatureDescriptor desc, String[] choices, int chosen) {
            this.desc = desc;
            this.choices = choices;
            this.chosen = chosen;
        }
    }

    static final class SettingChange {
        final String settingKey;
        final String label;
        final String fromValue;
        final String toValue;

        SettingChange(String settingKey, String label, String fromValue, String toValue) {
            this.settingKey = settingKey;
            this.label = label;
            this.fromValue = fromValue;
            this.toValue = toValue;
        }
    }

    static final class SetupSummary {
        final String inputName;
        final String lookName;
        final String helpSummary;
        final List<SettingChange> changes;

        SetupSummary(String inputName, String lookName, String helpSummary, List<SettingChange> changes) {
            this.inputName = inputName;
            this.lookName = lookName;
            this.helpSummary = helpSummary;
            this.changes = changes;
        }
    }

    /** Exact defaults of main (verified 1:1 against C++ SuiteSettings / suite_defaults.hpp). */
    static final class Settings {
        boolean setupWizardCompleted = false;
        int setupWizardVersion = 0;
        int playstylePreset = PRESET_CLASSIC;

        // Display & Graphics
        String layout = "bottom";
        boolean oneCamera = false;
        boolean singleOneCamera = true;
        String renderer = "opengl";
        int scale = 4;
        boolean wide = false;
        int wideMode = 1;
        int texFilter = 0;
        boolean smooth = false;
        boolean hdText = false;
        int fixes = 0;
        int frameRate = 0;
        boolean smoothCuts = false;
        int cinemaBars = 0;
        int cinemaDof = 0;
        boolean rtLight = false;
        int contactShadows = 0;
        int glow = 0;
        int screenFilter = 0;
        int filterStrength = 100;

        // Audio
        int masterVolume = 100;
        int musicVolume = 100;
        int sfxVolume = 100;
        int beepVolume = 100;
        boolean muteBackground = false;

        // Controls
        int padMode = 0;
        boolean padPlay = true;
        boolean stick = false;
        int virtualStylus = 1;
        boolean choiceSelect = true;
        boolean quickCycle = true;
        boolean lockOn = false;
        int wheelCycle = 0;
        boolean shipControls = true;
        boolean trainControls = true;
        boolean freeSailing = true;
        boolean freeCam = false;
        boolean goronDirect = false;
        int zeldaMove = 0;

        // Accessibility & Helpers
        boolean autoPuzzles = false;
        boolean autoHourglass = false;
        boolean autoDuet = false;
        boolean fishingAssist = false;
        boolean autoBlow = true;
        int blowKey = 16;
        int lidKey = 6;
        int itemHold = 0;
        boolean subtitles = false;
        boolean actionPrompt = false;
        boolean buttonText = false;
        boolean buttonIcons = true;
        boolean splashFade = false;

        // QoL
        boolean adventureMenu = true;
        int sailSpeed = 0;

        Settings copy() {
            final Settings c = new Settings();
            c.setupWizardCompleted = setupWizardCompleted;
            c.setupWizardVersion = setupWizardVersion;
            c.playstylePreset = playstylePreset;
            c.layout = layout;
            c.oneCamera = oneCamera;
            c.singleOneCamera = singleOneCamera;
            c.renderer = renderer;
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
            c.rtLight = rtLight;
            c.contactShadows = contactShadows;
            c.glow = glow;
            c.screenFilter = screenFilter;
            c.filterStrength = filterStrength;
            c.masterVolume = masterVolume;
            c.musicVolume = musicVolume;
            c.sfxVolume = sfxVolume;
            c.beepVolume = beepVolume;
            c.muteBackground = muteBackground;
            c.padMode = padMode;
            c.padPlay = padPlay;
            c.stick = stick;
            c.virtualStylus = virtualStylus;
            c.choiceSelect = choiceSelect;
            c.quickCycle = quickCycle;
            c.lockOn = lockOn;
            c.wheelCycle = wheelCycle;
            c.shipControls = shipControls;
            c.trainControls = trainControls;
            c.freeSailing = freeSailing;
            c.freeCam = freeCam;
            c.goronDirect = goronDirect;
            c.zeldaMove = zeldaMove;
            c.autoPuzzles = autoPuzzles;
            c.autoHourglass = autoHourglass;
            c.autoDuet = autoDuet;
            c.fishingAssist = fishingAssist;
            c.autoBlow = autoBlow;
            c.blowKey = blowKey;
            c.lidKey = lidKey;
            c.itemHold = itemHold;
            c.subtitles = subtitles;
            c.actionPrompt = actionPrompt;
            c.buttonText = buttonText;
            c.buttonIcons = buttonIcons;
            c.splashFade = splashFade;
            c.adventureMenu = adventureMenu;
            c.sailSpeed = sailSpeed;
            return c;
        }
    }

    private static final List<FeatureDescriptor> REGISTRY;

    static {
        final List<FeatureDescriptor> r = new ArrayList<>();
        // BEGIN_PARITY_REGISTRY (checked against engine/remaster/onboarding/OnboardingRegistry.cpp)
        r.add(new FeatureDescriptor(
                "play.input", "pad_mode", "How you play",
                "Pick your main controls. You can switch anytime.",
                STEP_HOW_YOU_PLAY, KIND_CHOICE, 0,
                new String[]{"Keyboard & mouse", "Controller", "Touch"}));
        r.add(new FeatureDescriptor(
                "look.preset", "playstyle_preset", "The look",
                "Classic uses default settings. Enhanced tunes visuals for this device.",
                STEP_THE_LOOK, KIND_CHOICE, 0,
                new String[]{"Classic", "Enhanced"}));
        r.add(new FeatureDescriptor(
                "help.auto_puzzles", "auto_puzzles", "Auto-solve touch puzzles",
                "Completes drawing, rubbing, and map puzzles on controller or keyboard.",
                STEP_HELP, KIND_TOGGLE, 0,
                new String[]{"Off", "On"}));
        r.add(new FeatureDescriptor(
                "help.auto_hourglass", "auto_hourglass", "Auto-draw Phantom Sphere",
                "Draws the hourglass symbol with one button.",
                STEP_HELP, KIND_TOGGLE, 0,
                new String[]{"Off", "On"}));
        r.add(new FeatureDescriptor(
                "help.auto_duet", "auto_duet", "Spirit Flute Auto Duet",
                "Plays your part of Lokomo flute duets automatically.",
                STEP_HELP, KIND_TOGGLE, 0,
                new String[]{"Off", "On"}));
        r.add(new FeatureDescriptor(
                "help.fishing_assist", "fishing_assist", "Fishing assist",
                "Hold a button to reel in fish without touch dragging.",
                STEP_HELP, KIND_TOGGLE, 0,
                new String[]{"Off", "On"}));
        r.add(new FeatureDescriptor(
                "help.subtitles", "subtitles", "Dialogue subtitles",
                "Shows top-screen dialogue text on the active screen.",
                STEP_HELP, KIND_TOGGLE, 0,
                new String[]{"Off", "On"}));
        r.add(new FeatureDescriptor(
                "help.button_prompts", "button_text", "Button prompts",
                "Shows button names and on-screen action hints.",
                STEP_HELP, KIND_TOGGLE, 0,
                new String[]{"Off", "On"}));
        // END_PARITY_REGISTRY
        REGISTRY = Collections.unmodifiableList(r);
    }

    static String helpDescription(FeatureDescriptor desc, GameRegistry registry) {
        if (desc == null) return "";
        if (registry != null) {
            if ("help.auto_hourglass".equals(desc.id)) {
                for (GameConfig g : registry.games()) {
                    if (g.boatControls && g.shortTitle != null && !g.shortTitle.isEmpty()) {
                        return "Draws the hourglass symbol with one button in " + g.shortTitle + ".";
                    }
                }
            } else if ("help.auto_duet".equals(desc.id)) {
                for (GameConfig g : registry.games()) {
                    if (g.trainControls && g.shortTitle != null && !g.shortTitle.isEmpty()) {
                        return "Plays your part of Lokomo flute duets automatically in " + g.shortTitle + ".";
                    }
                }
            }
        }
        return desc.description;
    }

    private OnboardingModel() {}

    static List<FeatureDescriptor> registry() { return REGISTRY; }

    static FeatureDescriptor findFeature(String id) {
        for (FeatureDescriptor fd : REGISTRY) {
            if (fd.id.equals(id)) return fd;
        }
        return null;
    }

    static List<FeatureDescriptor> featuresForStep(int step) {
        final List<FeatureDescriptor> out = new ArrayList<>();
        for (FeatureDescriptor fd : REGISTRY) {
            if (fd.wizardStep == step) out.add(fd);
        }
        return out;
    }

    static String stepTitle(int step) {
        switch (step) {
            case STEP_HOW_YOU_PLAY: return "How do you play?";
            case STEP_THE_LOOK: return "How should it look?";
            case STEP_HELP: return "Want any help?";
            case STEP_SUMMARY: return "Ready to play";
            default: return "";
        }
    }

    static String stepSubtitle(int step) {
        switch (step) {
            case STEP_HOW_YOU_PLAY: return "Choose your main input. You can change this anytime in Settings.";
            case STEP_THE_LOOK: return "Keep the original defaults or tune graphics for this device.";
            case STEP_HELP: return "All helpers start off. Turn on only what you want.";
            case STEP_SUMMARY: return "Review what will change before saving.";
            default: return "";
        }
    }

    static String stepPillLabel(int step) {
        switch (step) {
            case STEP_HOW_YOU_PLAY: return "1. Controls";
            case STEP_THE_LOOK: return "2. Look";
            case STEP_HELP: return "3. Help";
            case STEP_SUMMARY: return "4. Summary";
            default: return "";
        }
    }

    static String inputName(int choice) {
        switch (choice) {
            case INPUT_CONTROLLER: return "Controller";
            case INPUT_TOUCH: return "Touch";
            default: return "Keyboard & mouse";
        }
    }

    static String presetName(int preset) {
        switch (preset) {
            case PRESET_CLASSIC: return "Classic";
            case PRESET_ENHANCED: return "Enhanced";
            default: return "Custom";
        }
    }

    static String presetKey(int preset) {
        switch (preset) {
            case PRESET_CLASSIC: return "classic";
            case PRESET_ENHANCED: return "enhanced";
            default: return "custom";
        }
    }

    static int parsePreset(String key) {
        if ("classic".equals(key) || "0".equals(key)) return PRESET_CLASSIC;
        if ("enhanced".equals(key) || "1".equals(key)) return PRESET_ENHANCED;
        return PRESET_CUSTOM;
    }

    static boolean shouldAutoShowWizard(boolean completed, boolean hasExistingData,
                                        boolean bench, boolean relaunch, boolean intentStart) {
        return !completed && !hasExistingData && !bench && !relaunch && !intentStart;
    }

    static void applyClassicPreset(Settings s) {
        final boolean completed = s.setupWizardCompleted;
        final int version = s.setupWizardVersion;
        final Settings def = new Settings();
        copyAll(def, s);
        s.setupWizardCompleted = completed;
        s.setupWizardVersion = version;
        s.playstylePreset = PRESET_CLASSIC;
    }

    static void applyClassicLook(Settings s) {
        final Settings def = new Settings();
        s.playstylePreset = PRESET_CLASSIC;
        s.layout = def.layout;
        s.oneCamera = def.oneCamera;
        s.singleOneCamera = def.singleOneCamera;
        s.renderer = def.renderer;
        s.scale = def.scale;
        s.wide = def.wide;
        s.wideMode = def.wideMode;
        s.texFilter = def.texFilter;
        s.smooth = def.smooth;
        s.hdText = def.hdText;
        s.fixes = def.fixes;
        s.frameRate = def.frameRate;
        s.smoothCuts = def.smoothCuts;
        s.cinemaBars = def.cinemaBars;
        s.cinemaDof = def.cinemaDof;
        s.rtLight = def.rtLight;
        s.contactShadows = def.contactShadows;
        s.glow = def.glow;
        s.screenFilter = def.screenFilter;
        s.filterStrength = def.filterStrength;
    }

    static void applyEnhancedLookMobile(Settings s) {
        s.playstylePreset = PRESET_ENHANCED;
        s.layout = "single";
        s.oneCamera = true;
        s.singleOneCamera = true;
        s.renderer = "opengl";
        s.scale = 2;
        s.wide = true;
        s.wideMode = 1;
        s.texFilter = 1;  // Smooth
        s.smooth = false;
        s.hdText = true;
        s.fixes = 1;      // Seams
        s.frameRate = 1;  // 60 Hz
        s.smoothCuts = true;
        s.cinemaBars = 0;
        s.cinemaDof = 0;  // Off on mobile
        s.screenFilter = 0;
        s.filterStrength = 100;
    }

    static void applyEnhancedPresetMobile(Settings s) {
        applyClassicPreset(s);
        applyEnhancedLookMobile(s);
    }

    static void applyInputChoice(Settings s, int choice) {
        if (choice == INPUT_CONTROLLER) {
            s.padMode = 1;
            s.padPlay = true;
            s.stick = true;
            s.virtualStylus = 1;
            s.choiceSelect = true;
            s.quickCycle = true;
            s.shipControls = true;
            s.trainControls = true;
        } else if (choice == INPUT_TOUCH) {
            s.padMode = 2;
            s.padPlay = false;
            s.stick = false;
            s.choiceSelect = false;
            s.quickCycle = false;
            s.shipControls = false;
            s.trainControls = false;
        } else {
            s.padMode = 0;
            s.padPlay = true;
            s.stick = false;
            s.virtualStylus = 1;
            s.choiceSelect = true;
            s.quickCycle = true;
            s.shipControls = true;
            s.trainControls = true;
        }
    }

    static int detectInputChoice(Settings s) {
        if (s.padMode == 2) return INPUT_TOUCH;
        if (s.padMode == 1) return INPUT_CONTROLLER;
        return INPUT_KEYBOARD_MOUSE;
    }

    static void clearAllHelpers(Settings s) {
        s.autoPuzzles = false;
        s.autoHourglass = false;
        s.autoDuet = false;
        s.fishingAssist = false;
        s.subtitles = false;
        s.buttonText = false;
        s.actionPrompt = false;
    }

    static int readChoiceIndex(FeatureDescriptor fd, Settings s) {
        switch (fd.id) {
            case "play.input": return Math.max(0, Math.min(2, s.padMode));
            case "look.preset": return s.playstylePreset == PRESET_ENHANCED ? 1 : 0;
            case "help.auto_puzzles": return s.autoPuzzles ? 1 : 0;
            case "help.auto_hourglass": return s.autoHourglass ? 1 : 0;
            case "help.auto_duet": return s.autoDuet ? 1 : 0;
            case "help.fishing_assist": return s.fishingAssist ? 1 : 0;
            case "help.subtitles": return s.subtitles ? 1 : 0;
            case "help.button_prompts": return (s.buttonText || s.actionPrompt) ? 1 : 0;
            default: return -1;
        }
    }

    static boolean applyChoiceIndex(FeatureDescriptor fd, int choice, Settings s) {
        switch (fd.id) {
            case "play.input":
                applyInputChoice(s, Math.max(0, Math.min(2, choice)));
                return true;
            case "look.preset":
                if (choice == 1) applyEnhancedLookMobile(s);
                else applyClassicLook(s);
                return true;
            case "help.auto_puzzles":
                s.autoPuzzles = (choice != 0);
                return true;
            case "help.auto_hourglass":
                s.autoHourglass = (choice != 0);
                return true;
            case "help.auto_duet":
                s.autoDuet = (choice != 0);
                return true;
            case "help.fishing_assist":
                s.fishingAssist = (choice != 0);
                return true;
            case "help.subtitles":
                s.subtitles = (choice != 0);
                return true;
            case "help.button_prompts":
                s.buttonText = (choice != 0);
                s.actionPrompt = (choice != 0);
                return true;
            default:
                return false;
        }
    }

    static ItemView buildItemView(FeatureDescriptor fd, Settings s) {
        int chosen = Math.max(0, readChoiceIndex(fd, s));
        if (fd.choices.length > 0) chosen = Math.min(chosen, fd.choices.length - 1);
        return new ItemView(fd, fd.choices, chosen);
    }

    static List<SettingChange> diffSettings(Settings a, Settings b) {
        final List<SettingChange> out = new ArrayList<>();
        addDiff(out, "pad_mode", "Input mode", inputName(a.padMode), inputName(b.padMode));
        addDiff(out, "pad_play", "Button actions", fmtBool(a.padPlay), fmtBool(b.padPlay));
        addDiff(out, "stick", "Left stick movement", fmtBool(a.stick), fmtBool(b.stick));
        addDiff(out, "layout", "Screen layout", fmtLayout(a.layout), fmtLayout(b.layout));
        addDiff(out, "one_camera", "Two-screen merge", fmtBool(a.oneCamera), fmtBool(b.oneCamera));
        addDiff(out, "renderer", "Renderer", "software".equals(a.renderer) ? "Software" : "OpenGL",
                "software".equals(b.renderer) ? "Software" : "OpenGL");
        addDiff(out, "scale", "3D resolution", a.scale + "x", b.scale + "x");
        addDiff(out, "wide", "Widescreen", fmtWide(a.wide, a.wideMode), fmtWide(b.wide, b.wideMode));
        addDiff(out, "tex_filter", "Texture filter", fmtTex(a.texFilter), fmtTex(b.texFilter));
        addDiff(out, "hd_text", "HD dialogue text", fmtBool(a.hdText), fmtBool(b.hdText));
        addDiff(out, "fixes", "3D fixes", fmtFixes(a.fixes), fmtFixes(b.fixes));
        addDiff(out, "frame_rate", "3D frame rate", fmtFr(a.frameRate), fmtFr(b.frameRate));
        addDiff(out, "smooth_cuts", "Smooth camera cuts", fmtBool(a.smoothCuts), fmtBool(b.smoothCuts));
        addDiff(out, "cinema_dof", "Depth of field", fmtCinema(a.cinemaDof), fmtCinema(b.cinemaDof));
        addDiff(out, "auto_puzzles", "Auto-solve touch puzzles", fmtBool(a.autoPuzzles), fmtBool(b.autoPuzzles));
        addDiff(out, "auto_hourglass", "Auto-draw Phantom Sphere", fmtBool(a.autoHourglass), fmtBool(b.autoHourglass));
        addDiff(out, "auto_duet", "Spirit Flute Auto Duet", fmtBool(a.autoDuet), fmtBool(b.autoDuet));
        addDiff(out, "fishing_assist", "Fishing assist", fmtBool(a.fishingAssist), fmtBool(b.fishingAssist));
        addDiff(out, "subtitles", "Dialogue subtitles", fmtBool(a.subtitles), fmtBool(b.subtitles));
        addDiff(out, "button_text", "Button prompts",
                fmtBool(a.buttonText || a.actionPrompt), fmtBool(b.buttonText || b.actionPrompt));
        return out;
    }

    private static void addDiff(List<SettingChange> out, String key, String label, String from, String to) {
        if (!from.equals(to)) out.add(new SettingChange(key, label, from, to));
    }

    private static String fmtBool(boolean v) { return v ? "On" : "Off"; }

    private static String fmtLayout(String l) {
        if ("top".equals(l)) return "Top";
        if ("both".equals(l)) return "Both screens";
        if ("single".equals(l)) return "Single screen";
        if ("auto".equals(l)) return "Auto";
        return "Bottom";
    }

    private static String fmtWide(boolean wide, int mode) {
        if (!wide) return "Off (4:3)";
        if (mode == 2) return "21:9";
        if (mode == 3) return "16:10";
        return "16:9";
    }

    private static String fmtTex(int tf) {
        final String[] names = {"Off", "Smooth", "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"};
        return names[Math.max(0, Math.min(names.length - 1, tf))];
    }

    private static String fmtFr(int fr) {
        final String[] names = {"30 FPS", "60 Hz", "120 Hz", "144 Hz", "165 Hz", "240 Hz"};
        return names[Math.max(0, Math.min(names.length - 1, fr))];
    }

    private static String fmtFixes(int f) {
        if (f == 1) return "Seams";
        if (f == 2) return "Warp";
        if (f == 3) return "Seams + Warp";
        return "Off";
    }

    private static String fmtCinema(int c) {
        if (c == 1) return "Cutscenes";
        if (c == 2) return "Always";
        return "Off";
    }

    private static void copyAll(Settings src, Settings dst) {
        final Settings c = src.copy();
        dst.setupWizardCompleted = c.setupWizardCompleted;
        dst.setupWizardVersion = c.setupWizardVersion;
        dst.playstylePreset = c.playstylePreset;
        dst.layout = c.layout;
        dst.oneCamera = c.oneCamera;
        dst.singleOneCamera = c.singleOneCamera;
        dst.renderer = c.renderer;
        dst.scale = c.scale;
        dst.wide = c.wide;
        dst.wideMode = c.wideMode;
        dst.texFilter = c.texFilter;
        dst.smooth = c.smooth;
        dst.hdText = c.hdText;
        dst.fixes = c.fixes;
        dst.frameRate = c.frameRate;
        dst.smoothCuts = c.smoothCuts;
        dst.cinemaBars = c.cinemaBars;
        dst.cinemaDof = c.cinemaDof;
        dst.rtLight = c.rtLight;
        dst.contactShadows = c.contactShadows;
        dst.glow = c.glow;
        dst.screenFilter = c.screenFilter;
        dst.filterStrength = c.filterStrength;
        dst.masterVolume = c.masterVolume;
        dst.musicVolume = c.musicVolume;
        dst.sfxVolume = c.sfxVolume;
        dst.beepVolume = c.beepVolume;
        dst.muteBackground = c.muteBackground;
        dst.padMode = c.padMode;
        dst.padPlay = c.padPlay;
        dst.stick = c.stick;
        dst.virtualStylus = c.virtualStylus;
        dst.choiceSelect = c.choiceSelect;
        dst.quickCycle = c.quickCycle;
        dst.lockOn = c.lockOn;
        dst.wheelCycle = c.wheelCycle;
        dst.shipControls = c.shipControls;
        dst.trainControls = c.trainControls;
        dst.freeSailing = c.freeSailing;
        dst.freeCam = c.freeCam;
        dst.goronDirect = c.goronDirect;
        dst.zeldaMove = c.zeldaMove;
        dst.autoPuzzles = c.autoPuzzles;
        dst.autoHourglass = c.autoHourglass;
        dst.autoDuet = c.autoDuet;
        dst.fishingAssist = c.fishingAssist;
        dst.autoBlow = c.autoBlow;
        dst.blowKey = c.blowKey;
        dst.lidKey = c.lidKey;
        dst.itemHold = c.itemHold;
        dst.subtitles = c.subtitles;
        dst.actionPrompt = c.actionPrompt;
        dst.buttonText = c.buttonText;
        dst.buttonIcons = c.buttonIcons;
        dst.splashFade = c.splashFade;
        dst.adventureMenu = c.adventureMenu;
        dst.sailSpeed = c.sailSpeed;
    }

    static final class WizardSession {
        private boolean active = false;
        private boolean completed = false;
        private boolean skipped = false;
        private boolean isRerun = false;
        private int step = STEP_HOW_YOU_PLAY;
        private int selectedInput = INPUT_TOUCH;
        private int selectedLook = PRESET_CLASSIC;
        private Settings initial = new Settings();
        private Settings draft = new Settings();
        private Settings finalSettings = new Settings();

        void begin(Settings current, boolean rerun) {
            active = true;
            completed = false;
            skipped = false;
            isRerun = rerun;
            step = STEP_HOW_YOU_PLAY;
            initial = current.copy();
            draft = current.copy();
            finalSettings = current.copy();
            if (rerun) {
                selectedInput = detectInputChoice(current);
                selectedLook = (current.playstylePreset == PRESET_ENHANCED) ? PRESET_ENHANCED : PRESET_CLASSIC;
            } else {
                applyClassicPreset(draft);
                selectedLook = PRESET_CLASSIC;
                selectedInput = INPUT_TOUCH;
                applyInputChoice(draft, selectedInput);
            }
        }

        boolean isActive() { return active; }
        boolean isCompleted() { return completed; }
        boolean wasSkipped() { return skipped; }
        boolean isRerun() { return isRerun; }
        int currentStep() { return step; }
        int selectedInput() { return selectedInput; }
        int selectedLook() { return selectedLook; }
        Settings initialSettings() { return initial; }
        Settings draftSettings() { return draft; }
        Settings finalSettings() { return finalSettings; }

        List<ChoiceCard> inputCards() {
            final List<ChoiceCard> out = new ArrayList<>();
            out.add(new ChoiceCard(INPUT_KEYBOARD_MOUSE, "Keyboard & mouse",
                    "Keys for movement, mouse for the stylus.",
                    new String[]{"Auto-switches if you connect a controller", "Mouse draws on the touch screen"}));
            out.add(new ChoiceCard(INPUT_CONTROLLER, "Controller",
                    "Play with a Bluetooth or USB gamepad.",
                    new String[]{"Left stick moves Link", "Virtual stylus appears when needed"}));
            out.add(new ChoiceCard(INPUT_TOUCH, "Touch",
                    "Original DS touch-screen style.",
                    new String[]{"Tap and drag directly on screen", "Best for phones and tablets"}));
            return out;
        }

        List<ChoiceCard> lookCards() {
            final List<ChoiceCard> out = new ArrayList<>();
            out.add(new ChoiceCard(PRESET_CLASSIC, "Classic",
                    "The standard defaults of Phantom Tracks.",
                    new String[]{"Original 4:3 view and 30 FPS", "No texture filters or post-processing"}));
            out.add(new ChoiceCard(PRESET_ENHANCED, "Enhanced for this phone",
                    "Sharper visuals tuned for your device.",
                    new String[]{"Single-screen 16:9 widescreen, OpenGL 2x, 60 Hz",
                            "Smooth textures and HD text tuned for mobile GPUs"}));
            return out;
        }

        void selectInput(int choice) {
            selectedInput = Math.max(0, Math.min(2, choice));
            applyInputChoice(draft, selectedInput);
        }

        void selectLook(int look) {
            selectedLook = (look == PRESET_ENHANCED) ? PRESET_ENHANCED : PRESET_CLASSIC;
            if (selectedLook == PRESET_ENHANCED) applyEnhancedLookMobile(draft);
            else applyClassicLook(draft);
        }

        void selectNoHelpers() {
            clearAllHelpers(draft);
        }

        List<ItemView> helpItems() {
            final List<ItemView> out = new ArrayList<>();
            for (FeatureDescriptor fd : featuresForStep(STEP_HELP)) {
                out.add(buildItemView(fd, draft));
            }
            return out;
        }

        boolean adjustFeature(String featureId, int delta) {
            if (!active) return false;
            final FeatureDescriptor fd = findFeature(featureId);
            if (fd == null || fd.choices.length == 0) return false;
            final int cur = Math.max(0, readChoiceIndex(fd, draft));
            int next = (cur + delta) % fd.choices.length;
            if (next < 0) next += fd.choices.length;
            return applyChoiceIndex(fd, next, draft);
        }

        boolean nextStep() {
            if (!active) return false;
            if (step == STEP_SUMMARY) {
                commitAndFinish();
                return true;
            }
            step++;
            return true;
        }

        boolean prevStep() {
            if (!active || step == STEP_HOW_YOU_PLAY) return false;
            step--;
            return true;
        }

        void goToStep(int target) {
            if (active && target >= 0 && target < STEP_COUNT) step = target;
        }

        void changeSomething() {
            if (active) step = STEP_HOW_YOU_PLAY;
        }

        void skip() {
            if (!active) return;
            active = false;
            completed = false;
            skipped = true;
            finalSettings = initial.copy();
        }

        void commitAndFinish() {
            draft.setupWizardCompleted = true;
            draft.setupWizardVersion = CURRENT_WIZARD_VERSION;
            finalSettings = draft.copy();
            active = false;
            completed = true;
            skipped = false;
        }

        SetupSummary summary() {
            final StringBuilder help = new StringBuilder();
            for (ItemView iv : helpItems()) {
                if (iv.chosen != 0) {
                    if (help.length() > 0) help.append(", ");
                    help.append(iv.desc.label);
                }
            }
            final String helpStr = help.length() == 0 ? "None" : help.toString();
            final String lookStr = (selectedLook == PRESET_ENHANCED) ? "Enhanced for this phone" : "Classic";
            return new SetupSummary(inputName(selectedInput), lookStr, helpStr, diffSettings(initial, draft));
        }
    }
}
