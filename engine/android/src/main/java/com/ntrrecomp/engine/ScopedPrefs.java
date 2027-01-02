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
    static final String[] LINK_CLOTHES_NAMES_3 = {"Original", "Red", "Blue"};
    static final String[] LINK_CLOTHES_NAMES_4 = {"Original", "Red", "Blue", "Purple"};
    static final String[] LINK_CLOTHES_ARGS = {"original", "red", "blue", "purple"};
    static final String[] FRAME_RATE_NAMES = {"Off", "60", "120", "144", "165", "240"};
    static final String[] FRAME_RATE_ARGS = {"off", "60", "120", "144", "165", "240"};
    static final String[] CINEMA_NAMES = {"Off", "Cutscenes", "Always"};
    static final String[] PROMPT_STYLE_NAMES = {"Game bubble", "Smooth bubble", "Dark bubble", "No box"};
    static final String[] SCREEN_FILTER_NAMES = {"None", "Sharp pixels", "Smooth edges", "CRT", "Scanlines",
            "LCD Grid", "Handheld Color", "LCD + Handheld", "CRT Plus", "Edge Smoothing", "DS Colour"};
    static final String[] SCREEN_FILTER_ARGS = {"none", "sharp", "smooth", "crt", "scanlines", "lcd", "handheld",
            "lcdhandheld", "crtplus", "edgesmoothing", "dscolour"};
    static final String[] AUDIO_MODE_NAMES = {"Standard", "Stereo", "Headphones", "5.1", "7.1"};
    static final String[] AUDIO_QUALITY_NAMES = {"48 kHz", "96 kHz"};
    static final String[] MUSIC_NAMES = {"Original", "Enhanced", "My files"};
    static final String[] UPSCALER_NAMES = {"Off", "FSR", "GSR"};
    static final String[] UPSCALER_ARGS = {"off", "fsr", "gsr"};
    static final String[] PERCENT_NAMES = {"0%", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%",
            "100%"};

    private ScopedPrefs() {}

    static int getScreenFilter(SharedPreferences p) {
        return Math.max(0, Math.min(SCREEN_FILTER_NAMES.length - 1, p.getInt("screen_filter", 0)));
    }

    static int getFilterStrength(SharedPreferences p) {
        return Math.max(0, Math.min(100, p.getInt("filter_strength", 100)));
    }

    static final String[] LINK_OUTFIT_NAMES = {
            "As in the story", "Green clothes", "Engineer's uniform"
    };

    static int getLinkOutfit(SharedPreferences p) {
        return Math.max(0, Math.min(2, p.getInt("link_outfit", 0)));
    }

    static int filterStrengthIndex(SharedPreferences p) {
        return Math.max(0, Math.min(10, (getFilterStrength(p) + 5) / 10));
    }

    static int getUpscaler(SharedPreferences p) {
        return Math.max(0, Math.min(UPSCALER_NAMES.length - 1, p.getInt("upscaler", 0)));
    }

    static int getUpscalerSharpness(SharedPreferences p) {
        return Math.max(0, Math.min(100, p.getInt("upscaler_sharpness", 50)));
    }

    static int upscalerSharpnessIndex(SharedPreferences p) {
        return Math.max(0, Math.min(10, (getUpscalerSharpness(p) + 5) / 10));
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

    static int getAudioMode(SharedPreferences p) {
        return Math.max(0, Math.min(AUDIO_MODE_NAMES.length - 1, p.getInt("audio_mode", 0)));
    }

    static int getMusic(SharedPreferences p) {
        return Math.max(0, Math.min(MUSIC_NAMES.length - 1, p.getInt("music", 0)));
    }

    static int getAudioQuality(SharedPreferences p) {
        return Math.max(0, Math.min(1, p.getInt("audio_quality", 0)));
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

    static int getLinkClothes(SharedPreferences p, boolean allowPurple) {
        final int v = p.getInt("link_clothes", 0);
        if (v == 3 && !allowPurple) return 0;
        return (v >= 0 && v <= 3) ? v : 0;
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
                putBoolean(ctx, registry, 0, "dual_boss", false);
                putBoolean(ctx, registry, 0, "fps", false);
            } else {
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                e.putInt("screen", sh.getInt("screen", 0));
                e.putBoolean("portrait", sh.getBoolean("portrait", false));
                e.putBoolean("stretch", sh.getBoolean("stretch", false));
                e.putBoolean("dual_boss", sh.getBoolean("dual_boss", false));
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
                putInt(ctx, registry, 0, "link_clothes", 0);
                putBoolean(ctx, registry, 0, "smooth", false);
                putInt(ctx, registry, 0, "screen_filter", 0);
                putInt(ctx, registry, 0, "filter_strength", 100);
                putInt(ctx, registry, 0, "upscaler", 0);
                putInt(ctx, registry, 0, "upscaler_sharpness", 50);
                putInt(ctx, registry, 0, "link_outfit", 0);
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
                e.putInt("link_clothes", getLinkClothes(sh, true));
                e.putBoolean("smooth", sh.getBoolean("smooth", false));
                e.putInt("screen_filter", getScreenFilter(sh));
                e.putInt("filter_strength", getFilterStrength(sh));
                e.putInt("upscaler", getUpscaler(sh));
                e.putInt("upscaler_sharpness", getUpscalerSharpness(sh));
                e.putInt("link_outfit", getLinkOutfit(sh));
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
                putInt(ctx, registry, 0, "audio_mode", 0);
                putInt(ctx, registry, 0, "audio_quality", 0);
                putInt(ctx, registry, 0, "music", 0);
            } else {
                final SharedPreferences.Editor e = prefsForScope(ctx, registry, scope).edit();
                e.putInt("master_volume", getMasterVolume(sh));
                for (String key : MIX_KEYS) e.putInt(key, getVolume(sh, key));
                e.putInt("audio_mode", getAudioMode(sh));
                e.putInt("audio_quality", getAudioQuality(sh));
                e.putInt("music", getMusic(sh));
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
                putBoolean(ctx, registry, 0, "hero_mode", false);
                putInt(ctx, registry, 0, "sail_speed", 0);
                putBoolean(ctx, registry, 0, "sea_cam_invert", false);
                putBoolean(ctx, registry, 0, "goron_direct", false);
                putBoolean(ctx, registry, 0, "free_cam", false);
                putBoolean(ctx, registry, 0, "adventure_menu", true);
                putBoolean(ctx, registry, 0, "rumble", false);
                putInt(ctx, registry, 0, "zelda_move", 0);
                putInt(ctx, registry, 0, "train_speed", 0);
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
                    e.putBoolean("hero_mode", sh.getBoolean("hero_mode", false));
                    e.putInt("sail_speed", sh.getInt("sail_speed", 0));
                    e.putBoolean("sea_cam_invert", sh.getBoolean("sea_cam_invert", false));
                    e.putBoolean("goron_direct", sh.getBoolean("goron_direct", false));
                    e.putBoolean("rumble", sh.getBoolean("rumble", false));
                }
                if (games.get(idx).trainControls) {
                    e.putInt("zelda_move", sh.getInt("zelda_move", 0));
                    e.putInt("train_speed", sh.getInt("train_speed", 0));
                }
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
                    .putInt(LauncherUx.KEY_LAYOUT, LauncherUx.DEFAULT_LAYOUT);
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
}
