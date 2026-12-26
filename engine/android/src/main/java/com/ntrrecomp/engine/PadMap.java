package com.ntrrecomp.engine;

import android.view.KeyEvent;

/**
 * The phone's side of the pad editor (frontend/src/button_map.cpp is the engine's): which controller button each of
 * the DS's 12 buttons is, and the port's own two (the screen swap, L3 at first, and the blow, R3), kept in the app's settings as "pad_map" (the same text as settings.ini on PC) and handed to
 * the game with NativeInput.nativeSetPadMap. A rebind swaps with the DS button that had the new controller button, so
 * nothing is lost; the Home / Mode button keeps its own use and is never bound.
 */
final class PadMap {
    static final String PREF = "pad_map";
    static final String[] DS_NAMES = {"A", "B", "X", "Y", "L", "R", "Start", "Select", "Up", "Down", "Left", "Right"};
    /** The port's own two, after the DS's: their places in {@link #pad} (button_map.hpp's PadSlot). */
    static final int SWAP = 12, BLOW = 13;
    static final String[] SLOT_NAMES = {"A", "B", "X", "Y", "L", "R", "Start", "Select", "Up", "Down", "Left", "Right",
            "Swap screens", "Blow"};
    static final int DS_A = 0, DS_B = 1, DS_X = 2, DS_Y = 3, DS_L = 4, DS_R = 5, DS_UP = 8, DS_DOWN = 9, DS_LEFT = 10,
            DS_RIGHT = 11;
    /** By position, as on a Nintendo pad (the DS's A is the right face button). */
    static final String[] NINTENDO = {"east", "south", "north", "west", "lb", "rb", "start", "back", "up", "down", "left", "right",
            "leftstick", "rightstick"};
    /** By label, as printed on an Xbox-style pad (the DS's A is the bottom face button): the game's default. */
    static final String[] XBOX = {"south", "east", "west", "north", "lb", "rb", "start", "back", "up", "down", "left", "right",
            "leftstick", "rightstick"};
    private static final String[] IDS = {"south", "east", "west", "north", "back", "start", "lb", "rb", "up", "down", "left", "right",
            "leftstick", "rightstick"};
    private static final String[] LABELS = {"Bottom face button", "Right face button", "Left face button", "Top face button",
            "Select / Back", "Start / Menu", "L / L1 / LB", "R / R1 / RB", "D-pad up", "D-pad down", "D-pad left",
            "D-pad right", "Left stick click (L3)", "Right stick click (R3)"};

    final String[] pad = XBOX.clone();

    static PadMap parse(String text) {
        final PadMap m = new PadMap();
        if (text == null) return m;
        final String[] items = text.split(",");
        for (int i = 0; i < items.length && i < m.pad.length; i++)
            if (items[i].equals("none") || index(items[i]) >= 0) m.pad[i] = items[i];
        for (int i = SWAP; i < m.pad.length; i++)  // (a button another one has: that one's, as button_map.cpp)
            for (int j = 0; j < i; j++)
                if (m.pad[j].equals(m.pad[i])) m.pad[i] = "none";
        return m;
    }

    @Override
    public String toString() {
        // (the last two only when they are not L3 and R3: the same text as before them)
        final boolean moved = !pad[SWAP].equals(XBOX[SWAP]) || !pad[BLOW].equals(XBOX[BLOW]);
        return String.join(",", moved ? pad : java.util.Arrays.copyOf(pad, DS_NAMES.length));
    }

    /** A preset's text ({@link #NINTENDO}, {@link #XBOX}). */
    static String preset(String[] of) {
        final PadMap m = new PadMap();
        System.arraycopy(of, 0, m.pad, 0, m.pad.length);
        return m.toString();
    }

    /** 0 Nintendo, 1 Xbox, 2 custom. */
    int layout() {
        if (java.util.Arrays.equals(pad, NINTENDO)) return 0;
        if (java.util.Arrays.equals(pad, XBOX)) return 1;
        return 2;
    }

    void bind(int ds, String id) {
        for (int i = 0; i < pad.length; i++)
            if (i != ds && pad[i].equals(id)) pad[i] = pad[ds];
        pad[ds] = id;
    }

    /** The DS button a controller button is in this map, or -1 for none (button_map.cpp's ds_of_pad). */
    int dsOf(String id) {
        if (id == null) return -1;
        for (int i = 0; i < DS_NAMES.length; i++)
            if (pad[i].equals(id)) return i;
        return -1;
    }

    /** Whether a controller button is the screen swap's or the blow's (SWAP, BLOW). */
    boolean is(int slot, String id) {
        return id != null && !id.equals("none") && pad[slot].equals(id);
    }

    /**
     * What is printed on a controller button, in short ("A", "RB", "L3"; "" for none). maker: the controller's vendor
     * id, for the face buttons by their place: a Nintendo one's A is on the right, a PlayStation one has shapes.
     */
    static String printed(String id, int maker) {
        final boolean nintendo = maker == 0x057E, sony = maker == 0x054C;
        switch (id) {
            case "south": return nintendo ? "B" : sony ? "\u2715" : "A";
            case "east": return nintendo ? "A" : sony ? "\u25CB" : "B";
            case "west": return nintendo ? "Y" : sony ? "\u25A1" : "X";
            case "north": return nintendo ? "X" : sony ? "\u25B3" : "Y";
            case "lb": return nintendo ? "L" : sony ? "L1" : "LB";
            case "rb": return nintendo ? "R" : sony ? "R1" : "RB";
            case "back": return "SELECT";
            case "start": return "START";
            case "up": return "D-pad \u25B2";
            case "down": return "D-pad \u25BC";
            case "left": return "D-pad \u25C0";
            case "right": return "D-pad \u25B6";
            case "leftstick": return "L3";
            case "rightstick": return "R3";
            default: return "";
        }
    }

    static String label(String id) {
        final int i = index(id);
        return i >= 0 ? LABELS[i] : "(none)";
    }

    private static int index(String id) {
        for (int i = 0; i < IDS.length; i++)
            if (IDS[i].equals(id)) return i;
        return -1;
    }

    /** The controller button a key event is (SDL's names, as the game reads it), or null for one that can't be bound. */
    static String fromKeyCode(int keyCode) {
        switch (keyCode) {
            case KeyEvent.KEYCODE_BUTTON_A: return "south";
            case KeyEvent.KEYCODE_BUTTON_B: return "east";
            case KeyEvent.KEYCODE_BUTTON_X: return "west";
            case KeyEvent.KEYCODE_BUTTON_Y: return "north";
            case KeyEvent.KEYCODE_BUTTON_L1: return "lb";
            case KeyEvent.KEYCODE_BUTTON_R1: return "rb";
            case KeyEvent.KEYCODE_BUTTON_START: return "start";
            case KeyEvent.KEYCODE_BUTTON_SELECT: return "back";
            case KeyEvent.KEYCODE_DPAD_UP: return "up";
            case KeyEvent.KEYCODE_DPAD_DOWN: return "down";
            case KeyEvent.KEYCODE_DPAD_LEFT: return "left";
            case KeyEvent.KEYCODE_DPAD_RIGHT: return "right";
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return "leftstick";
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return "rightstick";
            default: return null;  // (Home / Mode, triggers: kept for their own uses)
        }
    }
}
