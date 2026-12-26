package com.ntrrecomp.engine;

import java.util.Arrays;

/**
 * The phone's side of the vehicles' own controls (frontend/src/vehicle_binds.cpp is the engine's): the controller
 * button (and the PC's key, kept as it is) each of a vehicle's actions is while the player drives it - Spirit
 * Tracks's train ("train_map"), Phantom Hourglass's ship ("boat_map") and its salvage arm ("salvage_map"); the same text as settings.ini on PC, handed to
 * the game with NativeInput.nativeSetVehicleMap. Apart from the On foot map (PadMap): while the vehicle runs its
 * buttons are its actions. A rebind swaps with the action that had the button, so nothing is lost.
 */
final class VehicleMap {
    static final int TRAIN = 0, BOAT = 1, SALVAGE = 2;  // (ntr::VehicleSet)
    // label, default controller button, default key (scancode)
    private static final String[][] TRAIN_ACTIONS = {
            {"Speed up", "none", "82"}, {"Slow down / reverse", "none", "81"}, {"Switch track left", "left", "80"},
            {"Switch track right", "right", "79"}, {"Whistle", "west", "44"},
            {"Fire the cannon", "south", "9"}, {"Rail map (route)", "north", "21"}};
    private static final String[][] BOAT_ACTIONS = {
            {"Go", "none", "82"}, {"Stop", "none", "81"}, {"Jump", "west", "44"}, {"Fire the cannon", "south", "9"},
            {"Sea chart (draw a route)", "north", "21"}, {"Steer left (free sailing)", "none", "80"},
            {"Steer right (free sailing)", "none", "79"}};

    // (none of its own at first: the On foot map's Left, Right, Down, Up and B - followed)
    private static final String[][] SALVAGE_ACTIONS = {
            {"Move left", "none", "0"}, {"Move right", "none", "0"}, {"Faster", "none", "0"}, {"Slower", "none", "0"},
            {"Back to the ship", "none", "0"}};
    private static final int[] SALVAGE_DS = {PadMap.DS_LEFT, PadMap.DS_RIGHT, PadMap.DS_DOWN, PadMap.DS_UP, PadMap.DS_B};

    final int set;
    final String[] pad;
    final String[] key;

    private VehicleMap(int set) {
        this.set = set;
        final String[][] a = actions(set);
        pad = new String[a.length];
        key = new String[a.length];
        reset();
    }

    private static String[][] actions(int set) {
        return set == TRAIN ? TRAIN_ACTIONS : set == BOAT ? BOAT_ACTIONS : SALVAGE_ACTIONS;
    }

    static String pref(int set) {
        return set == TRAIN ? "train_map" : set == BOAT ? "boat_map" : "salvage_map";
    }

    int count() {
        return pad.length;
    }

    String label(int action) {
        return actions(set)[action][0];
    }

    /** The action's controller button in words: the lever's are the triggers, always, with any button put on them. */
    String padText(int action) {
        if (action > 1 || set == SALVAGE) return PadMap.label(pad[action]);
        final String trigger = action == 0 ? "R2 / RT" : "L2 / LT";
        return pad[action].equals("none") ? trigger : trigger + " or " + PadMap.label(pad[action]);
    }

    /** The salvage arm with none of its own: the On foot map's, filled in (what the menu shows, and a rebind swaps). */
    VehicleMap following(PadMap foot) {
        if (set != SALVAGE) return this;
        for (String p : pad) if (!p.equals("none")) return this;
        for (int i = 0; i < pad.length; i++) pad[i] = foot.pad[SALVAGE_DS[i]];
        return this;
    }

    static VehicleMap parse(int set, String text) {
        final VehicleMap m = new VehicleMap(set);
        if (text == null) return m;
        final String[] p = m.pad.clone(), k = m.key.clone();
        final String[] items = text.split(",");
        int parsedCount = 0;
        for (int i = 0; i < items.length && i < p.length; i++) {
            parsedCount = i + 1;
            final String[] pk = items[i].trim().split(":");
            if (pk.length != 2) continue;  // (an older map of DS buttons: the default)
            if (pk[0].equals("none") || !PadMap.label(pk[0]).equals("(none)")) p[i] = pk[0];
            if (pk[1].matches("\\d{1,3}")) k[i] = pk[1];
        }
        if (set != SALVAGE && p[0].equals("up") && p[1].equals("down")) p[0] = p[1] = "none";  // (the first defaults: the triggers' now)
        // (saved before the last actions were added: the player's entries stay, and a new action whose default one of
        // them has swaps with it, as a rebind does; vehicle_binds.cpp does the same)
        for (int i = 0; i < parsedCount; i++) {
            final String[] old = actions(set)[i];
            for (int j = parsedCount; j < p.length; j++) {
                if (!p[j].equals("none") && p[j].equals(p[i])) p[j] = Arrays.asList(p).contains(old[1]) ? "none" : old[1];
                if (!k[j].equals("0") && k[j].equals(k[i])) k[j] = Arrays.asList(k).contains(old[2]) ? "0" : old[2];
            }
        }
        for (int i = 0; i < p.length; i++)  // (one button twice: edited by hand; keep the default)
            for (int j = i + 1; j < p.length; j++)
                if ((!p[i].equals("none") && p[i].equals(p[j])) || (!k[i].equals("0") && k[i].equals(k[j]))) return m;
        System.arraycopy(p, 0, m.pad, 0, p.length);
        System.arraycopy(k, 0, m.key, 0, k.length);
        return m;
    }

    @Override
    public String toString() {
        final StringBuilder b = new StringBuilder();
        for (int i = 0; i < pad.length; i++) {
            if (i > 0) b.append(',');
            b.append(pad[i]).append(':').append(key[i]);
        }
        return b.toString();
    }

    /** The action's controller button (PadMap's ids); another action that had it gets this one's old one. */
    void bind(int action, String id) {
        for (int i = 0; i < pad.length; i++)
            if (i != action && pad[i].equals(id)) pad[i] = pad[action];
        pad[action] = id;
    }

    void reset() {
        final String[][] a = actions(set);
        for (int i = 0; i < a.length; i++) {
            pad[i] = a[i][1];
            key[i] = a[i][2];
        }
    }
}
