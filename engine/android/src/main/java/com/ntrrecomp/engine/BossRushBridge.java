package com.ntrrecomp.engine;

/**
 * Android touch and gamepad navigation helper for Boss Rush Mode.
 * Mirrors engine/remaster/boss_rush/boss_rush_menu.hpp presets and actions.
 */
public final class BossRushBridge {
    private BossRushBridge() {}

    public static final String[] MODES = {
        "Full PH Gauntlet",
        "Full ST Gauntlet",
        "Practice Mode"
    };

    public static final String[] DIFFICULTY_PRESETS = {
        "Standard",
        "3-Heart Hero",
        "Glass Cannon",
        "Current Save Loadout",
        "Custom"
    };

    public static final String[] HEAL_POLICIES = {
        "Full",
        "Half",
        "None"
    };

    public static final int ACTION_START_RUN = 0;
    public static final int ACTION_RETRY_BOSS = 1;
    public static final int ACTION_RETRY_GAUNTLET = 2;
    public static final int ACTION_CONTINUE_UNRANKED = 3;
    public static final int ACTION_TOGGLE_PAUSE = 4;
    public static final int ACTION_TOGGLE_HUD = 5;
    public static final int ACTION_ABORT_RUN = 6;

    public static int wrapIndex(int current, int delta, int count) {
        if (count <= 0) return 0;
        int next = (current + delta) % count;
        return next < 0 ? next + count : next;
    }

    public static String presetLabel(int index) {
        return DIFFICULTY_PRESETS[wrapIndex(index, 0, DIFFICULTY_PRESETS.length)];
    }

    public static String modeLabel(int index) {
        return MODES[wrapIndex(index, 0, MODES.length)];
    }
}
