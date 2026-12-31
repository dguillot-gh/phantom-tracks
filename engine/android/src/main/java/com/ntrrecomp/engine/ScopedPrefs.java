package com.ntrrecomp.engine;

import android.content.Context;
import android.content.SharedPreferences;

import java.io.File;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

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
        return getVolume(p, "master_volume");
    }

    /** The volumes under the master volume, in the order of NativeInput.nativeSetMixVolumes. */
    static final String[] MIX_KEYS = {"music_volume", "sfx_volume", "beep_volume"};
    static final String[] MIX_ARGS = {"--music-volume", "--sfx-volume", "--beep-volume"};

    static int getVolume(SharedPreferences p, String key) {
        return Math.max(0, Math.min(100, p.getInt(key, 100)));
    }

    static int volumeIndex(SharedPreferences p, String key) {
        return Math.max(0, Math.min(10, (getVolume(p, key) + 5) / 10));
    }

    static void sendMixVolumes(SharedPreferences p) {
        NativeInput.nativeSetMixVolumes(getVolume(p, MIX_KEYS[0]), getVolume(p, MIX_KEYS[1]), getVolume(p, MIX_KEYS[2]));
    }

    static int masterVolumeIndex(SharedPreferences p) {
        return volumeIndex(p, "master_volume");
    }

    static int getCinemaBars(SharedPreferences p) {
        return Math.max(0, Math.min(2, p.getInt("cinema_bars", 0)));
    }

    static int getCinemaDof(SharedPreferences p) {
        return Math.max(0, Math.min(2, p.getInt("cinema_dof", 0)));
    }

    static final String[] DEPTH_GLOW_NAMES = {"Off", "Soft", "Strong"};

    static boolean getRtLight(SharedPreferences p) {
        return p.getBoolean("rt_light", false);
    }

    static int getContactShadows(SharedPreferences p) {
        return Math.max(0, Math.min(2, p.getInt("contact_shadows", 0)));
    }

    static int getGlow(SharedPreferences p) {
        return Math.max(0, Math.min(2, p.getInt("glow", 0)));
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
        } else if (category == LauncherLook.CAT_AUDIO) { // Audio
            if (scope <= 0) {
                putInt(ctx, registry, 0, "master_volume", 100);
                for (String key : MIX_KEYS) putInt(ctx, registry, 0, key, 100);
            } else {
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                e.putInt("master_volume", getMasterVolume(sh));
                for (String key : MIX_KEYS) e.putInt(key, getVolume(sh, key));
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
                putInt(ctx, registry, 0, "text_speed", 0);
                putBoolean(ctx, registry, 0, "dizziness", true);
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
                e.putInt("text_speed", sh.getInt("text_speed", 0));  // (both games)
                e.putBoolean("dizziness", sh.getBoolean("dizziness", true));  // (both games)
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
        }
    }

    // ---- First-time setup (OnboardingModel) ----

    /** A store's settings as the setup spells them ("screen" 3 is layout "single", "gpu" is the renderer). */
    static Map<String, String> setupSpelling(Map<String, ?> all) {
        final Map<String, String> m = new HashMap<>();
        for (Map.Entry<String, ?> e : all.entrySet()) {
            final Object v = e.getValue();
            if (v == null) continue;
            m.put(e.getKey(), v instanceof Boolean ? ((Boolean) v ? "1" : "0") : String.valueOf(v));
        }
        if (m.containsKey("screen")) {
            m.put("layout", SETUP_LAYOUTS[Math.max(0, Math.min(4, OnboardingModel.number(m.get("screen"))))]);
        }
        if (m.containsKey("gpu")) m.put("renderer", "1".equals(m.get("gpu")) ? "opengl" : "software");
        if (!m.containsKey("tex_filter") && m.containsKey("textures")) {
            final int old = OnboardingModel.number(m.get("textures"));
            m.put("tex_filter", old == 1 || old == 2 ? "1" : old == 3 ? "2" : "0");
        }
        if (!m.containsKey("frame_rate") && m.containsKey("interpolate")) m.put("frame_rate", m.get("interpolate"));
        return m;
    }

    private static final String[] SETUP_LAYOUTS = {"bottom", "top", "both", "single", "auto"};

    static SharedPreferences sharedPrefs(Context ctx) {
        return ctx.getSharedPreferences(SHARED_PREFS, Context.MODE_PRIVATE);
    }

    static boolean setupDone(Context ctx) { return sharedPrefs(ctx).contains(OnboardingModel.KEY_DONE); }

    static void markSetupDone(Context ctx) {
        sharedPrefs(ctx).edit().putBoolean(OnboardingModel.KEY_DONE, true).apply();
    }

    static void beginSetup(Context ctx, GameRegistry registry, OnboardingModel setup, boolean again) {
        final List<OnboardingModel.Game> games = new java.util.ArrayList<>();
        for (GameConfig g : registry.games()) {
            games.add(new OnboardingModel.Game(g.boatControls ? "boat" : g.trainControls ? "train" : "", g.shortTitle,
                    setupSpelling(ctx.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE).getAll())));
        }
        setup.begin(setupSpelling(sharedPrefs(ctx).getAll()), games, again);
    }

    /** Writes what the player picked, for all games, and nothing else. */
    static void saveSetup(Context ctx, GameRegistry registry, List<OnboardingModel.Write> picks) {
        final SharedPreferences sh = sharedPrefs(ctx);
        final Map<String, String> shared = setupSpelling(sh.getAll());
        for (GameConfig g : registry.games()) {
            final SharedPreferences gp = ctx.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE);
            final Map<String, String> has = new HashMap<>(shared);  // (what the game runs with: its own, else the shared)
            has.putAll(setupSpelling(gp.getAll()));
            putSetup(gp.edit(), has, g.boatControls ? "boat" : g.trainControls ? "train" : "", picks);
        }
        putSetup(sh.edit().putBoolean(OnboardingModel.KEY_DONE, true), shared, null, picks);
    }

    private static void putSetup(SharedPreferences.Editor e, Map<String, String> has, String kind,
                                 List<OnboardingModel.Write> picks) {
        for (OnboardingModel.Write w : picks) {
            final String[] s = OnboardingModel.setting(w.key);
            if (s == null || (kind != null && !s[6].isEmpty() && !s[6].equals(kind))) continue;
            if (w.atLeast && has.containsKey(w.key)
                    && OnboardingModel.number(has.get(w.key)) >= OnboardingModel.number(w.value)) continue;
            if (w.key.equals("layout")) {
                e.putInt("screen", java.util.Arrays.asList(SETUP_LAYOUTS).indexOf(w.value));
            } else if (w.key.equals("pad_mode") || w.key.equals("scale") || w.key.equals("wide_mode")
                    || w.key.equals("tex_filter") || w.key.equals("fixes") || w.key.equals("frame_rate")) {
                e.putInt(w.key, OnboardingModel.number(w.value));
                if (w.key.equals("tex_filter")) e.remove("textures");
                if (w.key.equals("frame_rate")) e.remove("interpolate");
            } else {
                e.putBoolean(w.key, "1".equals(w.value));
            }
        }
        e.apply();
    }

    /** Has somebody used the app before? Any setting, save, state, ROM or built game counts. */
    static boolean hasPlayerData(Context ctx, GameRegistry registry) {
        if (OnboardingModel.hasPlayerSettings(sharedPrefs(ctx).getAll())) return true;
        for (GameConfig g : registry.games()) {
            if (OnboardingModel.hasPlayerSettings(ctx.getSharedPreferences(g.prefsName, Context.MODE_PRIVATE).getAll())) {
                return true;
            }
            final File dir = GameRegistry.filesDir(ctx, g);
            for (String sub : new String[] {"saves", "states", "rom", "game"}) {
                final String[] files = new File(dir, sub).list();
                if (files != null && files.length > 0) return true;
            }
        }
        return false;
    }
}
