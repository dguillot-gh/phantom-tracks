// Android JNI bridge for Boss Rush Mode (replaces static-only BossRushBridge.java).
package com.ntrrecomp.engine;

/**
 * Android JNI + UI bridge for Boss Rush Mode.
 * Mirrors engine/frontend/src/boss_rush_host.hpp & boss_rush_launcher.hpp.
 */
public final class BossRushBridge {
    private BossRushBridge() {}

    public static final String[] GAMES = {
        "Phantom Hourglass",
        "Spirit Tracks"
    };

    public static final String[] MODES = {
        "Full Gauntlet",
        "Practice Mode"
    };

    public static final String[] DIFFICULTY_PRESETS = {
        "Standard",
        "3-Heart Hero",
        "Glass Cannon",
        "Current Save Loadout",
        "Custom"
    };

    public static final int ACTION_START_RUN = 0;
    public static final int ACTION_RETRY_BOSS = 1;
    public static final int ACTION_RETRY_GAUNTLET = 2;
    public static final int ACTION_CONTINUE_UNRANKED = 3;
    public static final int ACTION_TOGGLE_PAUSE = 4;
    public static final int ACTION_TOGGLE_HUD = 5;
    public static final int ACTION_ABORT_RUN = 6;
    public static final int ACTION_FINISH_SUMMARY = 7;

    // Native JNI entrypoints implemented in engine/frontend/src/boss_rush_jni.cpp.
    public static native boolean nativeIsActive();
    public static native int nativeGetPhase();
    public static native String nativeGetTopBarText();
    public static native String nativeGetLastAttemptSummary();
    public static native boolean nativeStartRun(int modeIndex, int presetIndex, String practiceBossId,
                                                boolean shuffled, int startingHearts, int potions);
    public static native boolean nativeDispatchAction(int action);

    public static int wrapIndex(int current, int delta, int count) {
        if (count <= 0) return 0;
        int next = (current + delta) % count;
        return next < 0 ? next + count : next;
    }

    public static String gameLabel(int index) {
        return GAMES[wrapIndex(index, 0, GAMES.length)];
    }

    public static String presetLabel(int index) {
        return DIFFICULTY_PRESETS[wrapIndex(index, 0, DIFFICULTY_PRESETS.length)];
    }

    public static String modeLabel(int index) {
        return MODES[wrapIndex(index, 0, MODES.length)];
    }
}
