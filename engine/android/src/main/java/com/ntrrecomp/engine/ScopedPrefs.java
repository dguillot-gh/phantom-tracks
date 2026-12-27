package com.ntrrecomp.engine;

import android.content.Context;
import android.content.SharedPreferences;

import java.util.List;

/**
 * Scoped settings storage on Android: mirrors PC suite_settings.hpp.
 * Scope 0 = "All games (shared)" stored in "suite_shared_pad" and propagated to games that did not override
 * the previous shared value. Scope 1..N = specific game's SharedPreferences (cfg.prefsName).
 */
final class ScopedPrefs {
    static final String SHARED_PREFS = "suite_shared_pad";
    static final String PREF_UPDATE_AUTO = "update_auto";
    static final String[] TEX_FILTER_NAMES = {"Off", "Smooth", "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"};
    static final String[] TEX_FILTER_ARGS = {"off", "smooth", "xbr2", "xbr3", "xbr4", "hq2", "hq3", "hq4"};
    static final String[] FRAME_RATE_NAMES = {"Off", "60", "120", "144", "165", "240"};
    static final String[] FRAME_RATE_ARGS = {"off", "60", "120", "144", "165", "240"};
    static final String[] CINEMA_NAMES = {"Off", "Cutscenes", "Always"};
    static final String[] PROMPT_STYLE_NAMES = {"Game bubble", "Smooth bubble", "Dark bubble", "No box"};
    static final String[] SCREEN_FILTER_NAMES = {"None", "Sharp pixels", "Smooth edges", "CRT", "Scanlines",
            "LCD Grid", "Handheld Color", "LCD + Handheld", "CRT Plus", "Edge Smoothing", "DS Colour"};
    static final String[] SCREEN_FILTER_ARGS = {"none", "sharp", "smooth", "crt", "scanlines", "lcd", "handheld",
            "lcdhandheld", "crtplus", "edgesmoothing", "dscolour"};
    static final String[] PERCENT_NAMES = {"0%", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%",
            "100%"};

    private ScopedPrefs() {}

    static int getScreenFilter(SharedPreferences p) {
        return Math.max(0, Math.min(SCREEN_FILTER_NAMES.length - 1, p.getInt("screen_filter", 0)));
    }

    static int getFilterStrength(SharedPreferences p) {
        return Math.max(0, Math.min(100, p.getInt("filter_strength", 100)));
    }

    static int filterStrengthIndex(SharedPreferences p) {
        return Math.max(0, Math.min(10, (getFilterStrength(p) + 5) / 10));
    }

    static int getMasterVolume(SharedPreferences p) {
        return Math.max(0, Math.min(100, p.getInt("master_volume", 100)));
    }

    static int masterVolumeIndex(SharedPreferences p) {
        return Math.max(0, Math.min(10, (getMasterVolume(p) + 5) / 10));
    }

    static int getCinemaBars(SharedPreferences p) {
        return Math.max(0, Math.min(2, p.getInt("cinema_bars", 0)));
    }

    static int getCinemaDof(SharedPreferences p) {
        return Math.max(0, Math.min(2, p.getInt("cinema_dof", 0)));
    }

    static int getPromptStyle(SharedPreferences p) {
        return Math.max(0, Math.min(PROMPT_STYLE_NAMES.length - 1, p.getInt("prompt_style", 0)));
    }

    static int getTexFilter(SharedPreferences p) {
        if (p.contains("tex_filter")) return Math.max(0, Math.min(7, p.getInt("tex_filter", 0)));
        if (p.contains("textures")) {
            final int legacy = p.getInt("textures", 0);
            return legacy == 1 ? 1 : legacy == 2 ? 1 : legacy == 3 ? 2 : 0;
        }
        return 0;
    }

    static int getFrameRate(SharedPreferences p) {
        if (p.contains("frame_rate")) return Math.max(0, Math.min(5, p.getInt("frame_rate", 0)));
        if (p.contains("interpolate")) return p.getBoolean("interpolate", false) ? 1 : 0;
        return 0;
    }

    static void remove(Context ctx, GameRegistry registry, int scope, String key) {
        if (scope <= 0) {
            ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE).edit().remove(key).apply();
            for (GameConfig g : registry.games()) {
                ctx.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE).edit().remove(key).apply();
            }
            return;
        }
        prefsForScope(ctx, registry, scope).edit().remove(key).apply();
    }

    static SharedPreferences prefsForScope(Context ctx, GameRegistry registry, int scope) {
        if (scope <= 0) return ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE);
        final List<GameConfig> games = registry.games();
        final int idx = Math.max(0, Math.min(games.size() - 1, scope - 1));
        return ctx.getSharedPreferences(games.get(idx).prefsName, Context.MODE_PRIVATE);
    }

    static void putBoolean(Context ctx, GameRegistry registry, int scope, String key, boolean val) {
        if (scope <= 0) {
            final SharedPreferences sh = ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE);
            final boolean hadOld = sh.contains(key);
            final boolean oldVal = sh.getBoolean(key, val);
            sh.edit().putBoolean(key, val).apply();
            for (GameConfig g : registry.games()) {
                final SharedPreferences gp = ctx.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE);
                if (!gp.contains(key) || (hadOld && gp.getBoolean(key, !oldVal) == oldVal)) {
                    gp.edit().putBoolean(key, val).apply();
                }
            }
            return;
        }
        prefsForScope(ctx, registry, scope).edit().putBoolean(key, val).apply();
    }

    static void putInt(Context ctx, GameRegistry registry, int scope, String key, int val) {
        if (scope <= 0) {
            final SharedPreferences sh = ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE);
            final boolean hadOld = sh.contains(key);
            final int oldVal = sh.getInt(key, val);
            sh.edit().putInt(key, val).apply();
            for (GameConfig g : registry.games()) {
                final SharedPreferences gp = ctx.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE);
                if (!gp.contains(key) || (hadOld && gp.getInt(key, oldVal - 1) == oldVal)) {
                    gp.edit().putInt(key, val).apply();
                }
            }
            return;
        }
        prefsForScope(ctx, registry, scope).edit().putInt(key, val).apply();
    }

    static void putString(Context ctx, GameRegistry registry, int scope, String key, String val) {
        if (scope <= 0) {
            final SharedPreferences sh = ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE);
            final boolean hadOld = sh.contains(key);
            final String oldVal = sh.getString(key, null);
            sh.edit().putString(key, val).apply();
            for (GameConfig g : registry.games()) {
                final SharedPreferences gp = ctx.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE);
                if (!gp.contains(key) || (hadOld && oldVal != null && oldVal.equals(gp.getString(key, null)))) {
                    gp.edit().putString(key, val).apply();
                }
            }
            return;
        }
        prefsForScope(ctx, registry, scope).edit().putString(key, val).apply();
    }

    /** A setting every game shares whatever the scope (the On foot controller map): the shared store and each game's. */
    static void putEveryGame(Context ctx, GameRegistry registry, String key, String val) {
        ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE).edit().putString(key, val).apply();
        for (GameConfig g : registry.games())
            ctx.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE).edit().putString(key, val).apply();
    }

    static boolean isSetupWizardCompleted(Context ctx) {
        return ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE)
                .getBoolean(OnboardingModel.KEY_WIZARD_COMPLETED, false);
    }

    static int getSetupWizardVersion(Context ctx) {
        return ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE)
                .getInt(OnboardingModel.KEY_WIZARD_VERSION, 0);
    }

    static OnboardingModel.Settings loadOnboardingSettings(Context ctx, GameRegistry registry, int scope,
                                                           boolean gpuDefault) {
        final SharedPreferences sp = prefsForScope(ctx, registry, scope);
        final SharedPreferences sh = ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE);
        final SharedPreferences ux = ctx.getSharedPreferences(LauncherUx.PREFS, Context.MODE_PRIVATE);
        final OnboardingModel.Settings s = new OnboardingModel.Settings();
        s.setupWizardCompleted = sh.getBoolean(OnboardingModel.KEY_WIZARD_COMPLETED, false);
        s.setupWizardVersion = sh.getInt(OnboardingModel.KEY_WIZARD_VERSION, 0);
        s.playstylePreset = OnboardingModel.parsePreset(sh.getString(OnboardingModel.KEY_PLAYSTYLE_PRESET, "classic"));

        s.screen = Math.max(0, Math.min(4, sp.getInt("screen", 0)));
        s.oneCamera = sp.getBoolean("one_camera", false);
        s.singleOneCamera = sp.getBoolean("single_one_camera", true);
        s.gpu = sp.getBoolean("gpu", gpuDefault);
        s.scale = sp.getInt("scale", 2) >= 4 ? 4 : 2;
        s.wide = sp.getBoolean("wide", false);
        s.wideMode = Math.max(1, Math.min(3, sp.getInt("wide_mode", 1)));
        s.texFilter = getTexFilter(sp);
        s.smooth = sp.getBoolean("smooth", false);
        s.hdText = sp.getBoolean("hd_text", false);
        s.fixes = Math.max(0, Math.min(3, sp.getInt("fixes", 0)));
        s.frameRate = getFrameRate(sp);
        s.smoothCuts = sp.getBoolean("smooth_cuts", false);
        s.cinemaBars = getCinemaBars(sp);
        s.cinemaDof = getCinemaDof(sp);

        s.padMode = Math.max(0, Math.min(2, sp.getInt("pad_mode", 0)));
        s.padPlay = sp.getBoolean("pad_play", true);
        s.stick = sp.getBoolean("stick", false);
        s.virtualStylus = Math.max(0, Math.min(2, sp.getInt("virtual_stylus", 1)));
        s.choiceSelect = sp.getBoolean("choice_select", true);
        s.quickCycle = sp.getBoolean("quick_cycle", true);
        s.lockOn = sp.getBoolean("lock_on", false);
        s.freeSailing = sp.getBoolean("free_sailing", true);
        s.freeCam = sp.getBoolean("free_cam", false);
        s.goronDirect = sp.getBoolean("goron_direct", false);
        s.zeldaMove = Math.max(0, Math.min(2, sp.getInt("zelda_move", 0)));
        s.autoPuzzles = sp.getBoolean("auto_puzzles", MenuRows.AUTO_PUZZLES_DEFAULT);
        s.autoHourglass = sp.getBoolean("auto_hourglass", false);
        s.autoDuet = sp.getBoolean("auto_duet", false);
        s.fishingAssist = sp.getBoolean("fishing_assist", false);

        s.autoBlow = sp.getBoolean("auto_blow", true);
        s.lidButton = sp.getBoolean("show_lid", true);
        s.itemHold = Math.max(0, Math.min(1, sp.getInt("item_hold", 0)));
        s.subtitles = sp.getBoolean("subtitles", false);
        s.actionPrompt = sp.getBoolean("action_prompt", false);
        s.buttonText = sp.getBoolean("button_text", false);
        s.buttonIcons = sp.getBoolean("button_icons", true);
        s.splashFade = ux.getBoolean(LauncherUx.KEY_SPLASH_FADE, false);

        s.masterVolume = getMasterVolume(sp);
        s.adventureMenu = sp.getBoolean("adventure_menu", true);
        s.sailSpeed = Math.max(0, Math.min(2, sp.getInt("sail_speed", 0)));
        return s;
    }

    static void saveOnboardingSettings(Context ctx, GameRegistry registry, int scope, OnboardingModel.Settings s) {
        putInt(ctx, registry, scope, "screen", Math.max(0, Math.min(4, s.screen)));
        putBoolean(ctx, registry, scope, "one_camera", s.oneCamera);
        putBoolean(ctx, registry, scope, "single_one_camera", s.singleOneCamera);
        putBoolean(ctx, registry, scope, "gpu", s.gpu);
        putBoolean(ctx, registry, scope, "compute", false);
        putInt(ctx, registry, scope, "scale", s.scale >= 4 ? 4 : 2);
        putBoolean(ctx, registry, scope, "wide", s.wide);
        putInt(ctx, registry, scope, "wide_mode", Math.max(1, Math.min(3, s.wideMode)));
        putInt(ctx, registry, scope, "tex_filter", Math.max(0, Math.min(7, s.texFilter)));
        remove(ctx, registry, scope, "textures");
        putBoolean(ctx, registry, scope, "smooth", s.smooth);
        putBoolean(ctx, registry, scope, "hd_text", s.hdText);
        putInt(ctx, registry, scope, "fixes", Math.max(0, Math.min(3, s.fixes)));
        putInt(ctx, registry, scope, "frame_rate", Math.max(0, Math.min(5, s.frameRate)));
        remove(ctx, registry, scope, "interpolate");
        putBoolean(ctx, registry, scope, "smooth_cuts", s.smoothCuts);
        putInt(ctx, registry, scope, "cinema_bars", Math.max(0, Math.min(2, s.cinemaBars)));
        putInt(ctx, registry, scope, "cinema_dof", Math.max(0, Math.min(2, s.cinemaDof)));

        putInt(ctx, registry, scope, "pad_mode", Math.max(0, Math.min(2, s.padMode)));
        putBoolean(ctx, registry, scope, "pad_play", s.padPlay);
        putBoolean(ctx, registry, scope, "stick", s.stick);
        putInt(ctx, registry, scope, "virtual_stylus", Math.max(0, Math.min(2, s.virtualStylus)));
        putBoolean(ctx, registry, scope, "choice_select", s.choiceSelect);
        putBoolean(ctx, registry, scope, "quick_cycle", s.quickCycle);
        putBoolean(ctx, registry, scope, "lock_on", s.lockOn);
        putBoolean(ctx, registry, scope, "free_sailing", s.freeSailing);
        putBoolean(ctx, registry, scope, "free_cam", s.freeCam);
        putBoolean(ctx, registry, scope, "goron_direct", s.goronDirect);
        putInt(ctx, registry, scope, "zelda_move", Math.max(0, Math.min(2, s.zeldaMove)));
        putBoolean(ctx, registry, scope, "auto_puzzles", s.autoPuzzles);
        putBoolean(ctx, registry, scope, "auto_hourglass", s.autoHourglass);
        putBoolean(ctx, registry, scope, "auto_duet", s.autoDuet);
        putBoolean(ctx, registry, scope, "fishing_assist", s.fishingAssist);

        putBoolean(ctx, registry, scope, "auto_blow", s.autoBlow);
        putBoolean(ctx, registry, scope, "show_lid", s.lidButton);
        putInt(ctx, registry, scope, "item_hold", Math.max(0, Math.min(1, s.itemHold)));
        putBoolean(ctx, registry, scope, "subtitles", s.subtitles);
        putBoolean(ctx, registry, scope, "action_prompt", s.actionPrompt);
        putBoolean(ctx, registry, scope, "button_text", s.buttonText);
        putBoolean(ctx, registry, scope, "button_icons", s.buttonIcons);

        putInt(ctx, registry, scope, "master_volume", Math.max(0, Math.min(100, s.masterVolume)));
        putBoolean(ctx, registry, scope, "adventure_menu", s.adventureMenu);
        putInt(ctx, registry, scope, "sail_speed", Math.max(0, Math.min(2, s.sailSpeed)));

        ctx.getSharedPreferences(LauncherUx.PREFS, Context.MODE_PRIVATE).edit()
                .putBoolean(LauncherUx.KEY_SPLASH_FADE, s.splashFade).apply();
        ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE).edit()
                .putBoolean(OnboardingModel.KEY_WIZARD_COMPLETED, s.setupWizardCompleted)
                .putInt(OnboardingModel.KEY_WIZARD_VERSION, s.setupWizardVersion)
                .putString(OnboardingModel.KEY_PLAYSTYLE_PRESET, OnboardingModel.presetKey(s.playstylePreset))
                .apply();
    }

    static void restoreCategoryDefaults(Context ctx, GameRegistry registry, int scope, int category,
                                        boolean gpuDefault) {
        final SharedPreferences sh = ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE);
        if (category == LauncherLook.CAT_DISPLAY) { // Display
            if (scope <= 0) {
                putInt(ctx, registry, 0, "screen", 0);
                putBoolean(ctx, registry, 0, "portrait", false);
                putBoolean(ctx, registry, 0, "stretch", false);
                putBoolean(ctx, registry, 0, "fps", false);
            } else {
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                e.putInt("screen", sh.getInt("screen", 0));
                e.putBoolean("portrait", sh.getBoolean("portrait", false));
                e.putBoolean("stretch", sh.getBoolean("stretch", false));
                e.putBoolean("fps", sh.getBoolean("fps", false));
                e.apply();
            }
        } else if (category == LauncherLook.CAT_GRAPHICS) { // Graphics
            if (scope <= 0) {
                putBoolean(ctx, registry, 0, "gpu", gpuDefault);
                putBoolean(ctx, registry, 0, "compute", false);
                putInt(ctx, registry, 0, "scale", 2);
                putInt(ctx, registry, 0, "tex_filter", 0);
                remove(ctx, registry, 0, "textures");
                putBoolean(ctx, registry, 0, "smooth", false);
                putInt(ctx, registry, 0, "screen_filter", 0);
                putInt(ctx, registry, 0, "filter_strength", 100);
                putInt(ctx, registry, 0, "fixes", 0);
                putBoolean(ctx, registry, 0, "wide", false);
                putInt(ctx, registry, 0, "wide_mode", 1);
                putInt(ctx, registry, 0, "frame_rate", 0);
                remove(ctx, registry, 0, "interpolate");
            } else {
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                e.putBoolean("gpu", sh.getBoolean("gpu", gpuDefault));
                e.putBoolean("compute", false);
                e.putInt("scale", sh.getInt("scale", 2));
                e.putInt("tex_filter", getTexFilter(sh));
                e.remove("textures");
                e.putBoolean("smooth", sh.getBoolean("smooth", false));
                e.putInt("screen_filter", getScreenFilter(sh));
                e.putInt("filter_strength", getFilterStrength(sh));
                e.putInt("fixes", sh.getInt("fixes", 0));
                e.putBoolean("wide", sh.getBoolean("wide", false));
                e.putInt("wide_mode", sh.getInt("wide_mode", 1));
                e.putInt("frame_rate", getFrameRate(sh));
                e.remove("interpolate");
                e.apply();
            }
        } else if (category == LauncherLook.CAT_CONTROLS) { // Controls
            final String defPad = PadMap.parse(null).toString();
            if (scope <= 0) {
                putInt(ctx, registry, 0, "pad_mode", 0);
                putBoolean(ctx, registry, 0, "pad_play", true);
                putBoolean(ctx, registry, 0, "stick", false);
                putString(ctx, registry, 0, PadMap.PREF, defPad);
            } else {
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                e.putInt("pad_mode", sh.getInt("pad_mode", 0));
                e.putBoolean("pad_play", sh.getBoolean("pad_play", true));
                e.putBoolean("stick", sh.getBoolean("stick", false));
                e.putString(PadMap.PREF, sh.getString(PadMap.PREF, defPad));
                e.apply();
            }
        } else if (category == LauncherLook.CAT_ACCESSIBILITY) {
            if (scope <= 0) {
                putBoolean(ctx, registry, 0, "auto_puzzles", MenuRows.AUTO_PUZZLES_DEFAULT);
                putBoolean(ctx, registry, 0, "fishing_assist", false);
                putBoolean(ctx, registry, 0, "auto_hourglass", false);
                putBoolean(ctx, registry, 0, "hd_text", false);
                putBoolean(ctx, registry, 0, "subtitles", false);
                putBoolean(ctx, registry, 0, "vehicle_hints", true);
                putBoolean(ctx, registry, 0, "button_text", false);
                putBoolean(ctx, registry, 0, "button_icons", true);
                putBoolean(ctx, registry, 0, "action_prompt", false);
                putInt(ctx, registry, 0, "prompt_style", 0);
            } else {
                final List<GameConfig> games = registry.games();
                final int idx = Math.max(0, Math.min(games.size() - 1, scope - 1));
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                if (games.get(idx).boatControls) {
                    e.putBoolean("auto_puzzles", sh.getBoolean("auto_puzzles", MenuRows.AUTO_PUZZLES_DEFAULT));
                    e.putBoolean("fishing_assist", sh.getBoolean("fishing_assist", false));
                    e.putBoolean("auto_hourglass", sh.getBoolean("auto_hourglass", false));
                }
                e.putBoolean("hd_text", sh.getBoolean("hd_text", false));
                e.putBoolean("subtitles", sh.getBoolean("subtitles", false));
                e.putBoolean("vehicle_hints", sh.getBoolean("vehicle_hints", true));
                e.putBoolean("button_text", sh.getBoolean("button_text", false));
                e.putBoolean("button_icons", sh.getBoolean("button_icons", true));
                e.putBoolean("action_prompt", sh.getBoolean("action_prompt", false));
                e.putInt("prompt_style", getPromptStyle(sh));
                e.apply();
            }
        } else if (category == LauncherLook.CAT_GAME) { // Game
            if (scope <= 0) {
                putString(ctx, registry, 0, "language", "auto");
                putInt(ctx, registry, 0, "master_volume", 100);
                putInt(ctx, registry, 0, "sail_speed", 0);
                putBoolean(ctx, registry, 0, "sea_cam_invert", false);
                putBoolean(ctx, registry, 0, "goron_direct", false);
                putBoolean(ctx, registry, 0, "free_cam", false);
                putBoolean(ctx, registry, 0, "adventure_menu", true);
                putBoolean(ctx, registry, 0, "rumble", false);
                putInt(ctx, registry, 0, "zelda_move", 0);
            } else {
                final List<GameConfig> games = registry.games();
                final int idx = Math.max(0, Math.min(games.size() - 1, scope - 1));
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                e.putString("language", sh.getString("language", "auto"));
                e.putInt("master_volume", getMasterVolume(sh));
                e.putBoolean("free_cam", sh.getBoolean("free_cam", false));  // (both games)
                e.putBoolean("adventure_menu", sh.getBoolean("adventure_menu", true));  // (both games)
                if (games.get(idx).boatControls) {
                    e.putInt("sail_speed", sh.getInt("sail_speed", 0));
                    e.putBoolean("sea_cam_invert", sh.getBoolean("sea_cam_invert", false));
                    e.putBoolean("goron_direct", sh.getBoolean("goron_direct", false));
                    e.putBoolean("rumble", sh.getBoolean("rumble", false));
                }
                if (games.get(idx).trainControls) e.putInt("zelda_move", sh.getInt("zelda_move", 0));
                e.apply();
            }
        } else if (category == LauncherLook.CAT_LAUNCHER) { // Launcher (the intro plays every open; splash_seen is retired)
            final SharedPreferences.Editor ux =
                    ctx.getSharedPreferences(LauncherUx.PREFS, Context.MODE_PRIVATE).edit()
                    .putBoolean(LauncherUx.KEY_CONTINUE_PICTURE, false)
                    .putBoolean(LauncherUx.KEY_SPLASH_FADE, false)
                    .putInt(LauncherUx.KEY_VOLUME, LauncherUx.DEFAULT_VOLUME)
                    .putInt(LauncherUx.KEY_LAUNCHER_SOUNDS, 0)
                    .putInt(LauncherUx.KEY_LAUNCH_SOUND, LauncherUx.LAUNCH_PUZZLE)
                    .putInt(LauncherUx.KEY_LAYOUT, 0);
            for (GameConfig g : registry.games()) {
                ux.putBoolean(LauncherUx.continuePictureKey(g.gameId), false);
                ux.remove(LauncherUx.musicKey(g.gameId));  // nothing stored is the title theme
            }
            ux.apply();
            sh.edit().putBoolean(UpdateCheck.PREF_ON, true).apply();
            for (GameConfig g : registry.games()) {
                ctx.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE).edit()
                        .putBoolean(UpdateCheck.PREF_ON, true).apply();
            }
        } else if (category == LauncherLook.CAT_ADVANCED) { // Advanced
            if (scope <= 0) {
                putBoolean(ctx, registry, 0, "dev", false);
                putBoolean(ctx, registry, 0, "perf_log", false);
            } else {
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                e.putBoolean("dev", sh.getBoolean("dev", false));
                e.putBoolean("perf_log", sh.getBoolean("perf_log", false));
                e.apply();
            }
        } else if (category == 7) { // Accessibility
            if (scope <= 0) {
                putBoolean(ctx, registry, 0, "auto_blow", true);
                putBoolean(ctx, registry, 0, "show_lid", true);
                putInt(ctx, registry, 0, "item_hold", 0);
                putBoolean(ctx, registry, 0, "subtitles", false);
                putBoolean(ctx, registry, 0, "button_text", false);
                putBoolean(ctx, registry, 0, "action_prompt", false);
                putBoolean(ctx, registry, 0, "button_icons", true);
                ctx.getSharedPreferences(LauncherUx.PREFS, Context.MODE_PRIVATE).edit()
                        .putBoolean(LauncherUx.KEY_SPLASH_FADE, false).apply();
            } else {
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                e.putBoolean("auto_blow", sh.getBoolean("auto_blow", true));
                e.putBoolean("show_lid", sh.getBoolean("show_lid", true));
                e.putInt("item_hold", sh.getInt("item_hold", 0));
                e.putBoolean("subtitles", sh.getBoolean("subtitles", false));
                e.putBoolean("button_text", sh.getBoolean("button_text", false));
                e.putBoolean("action_prompt", sh.getBoolean("action_prompt", false));
                e.putBoolean("button_icons", sh.getBoolean("button_icons", true));
                e.apply();
            }
        }
    }
}
