package com.ntrrecomp.engine;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

/**
 * First-time setup: the phone's copy of engine/remaster/onboarding/first_time_setup.{h,cpp}. It holds only what the
 * player picks; picks() is the whole list of what Start writes. test_onboarding.cpp compares the two tables.
 * No Android classes, so the unit tests run without a phone.
 */
final class OnboardingModel {
    static final String KEY_DONE = "setup_wizard_completed";
    static final int STEP_CONTROLS = 0, STEP_LOOK = 1, STEP_HELP = 2, STEP_OVERVIEW = 3, STEP_COUNT = 4;
    static final int KEEP = -1;  // "Keep my settings", offered when the setup is run again
    static final int KEYBOARD = 0, CONTROLLER = 1, TOUCH = 2;
    static final int CLASSIC = 0, ENHANCED = 1;

    // key, value when nothing is stored on a PC, on a phone, label, values, words, the game that has it, help line
    // BEGIN_SETTINGS
    static final String[][] SETTINGS = {
        {"pad_mode", "0", "0", "Input mode", "0|1|2", "Auto|Controller|Touch", "", ""},
        {"pad_play", "1", "1", "Button actions", "0|1", "Off|On", "", ""},
        {"stick", "0", "0", "Analog stick movement", "0|1", "Off|On", "", ""},
        {"layout", "bottom", "bottom", "Screen layout", "bottom|top|both|single|auto", "Touch|Top|Both|Single|Auto", "", ""},
        {"renderer", "opengl", "opengl", "Renderer", "software|opengl", "Software|OpenGL", "", ""},
        {"scale", "4", "2", "Resolution", "2|4|6|8", "2x|4x|6x|8x", "", ""},
        {"wide", "0", "0", "Widescreen", "0|1", "Off|On", "", ""},
        {"wide_mode", "1", "1", "Widescreen shape", "1|2|3", "16:9|21:9|16:10", "", ""},
        {"tex_filter", "0", "0", "Texture filter", "0|1|2|3|4|5|6|7", "Off|Smooth|xBR 2x|xBR 3x|xBR 4x|HQ2x|HQ3x|HQ4x", "", ""},
        {"hd_text", "0", "0", "HD text", "0|1", "Off|On", "", ""},
        {"fixes", "0", "0", "3D fixes", "0|1|2|3", "Off|Fewer seams|Stable textures|Both", "", ""},
        {"frame_rate", "0", "0", "3D frame rate", "0|1|2|3|4|5", "Off|60|120|144|165|240", "", ""},
        {"smooth_cuts", "0", "0", "Smooth camera cuts", "0|1", "Off|On", "", ""},
        {"auto_puzzles", "0", "0", "Auto Puzzle Solve", "0|1", "Off|On", "boat", "Drawing and rubbing puzzles solve themselves."},
        {"fishing_assist", "0", "0", "Fishing assist", "0|1", "Off|On", "boat", "Hold A to play a hooked fish."},
        {"auto_hourglass", "0", "0", "Auto hourglass", "0|1", "Off|On", "boat", "Draws the hourglass sign for you."},
        {"auto_duet", "0", "0", "Spirit Flute Auto Duet", "0|1", "Off|On", "train", "Plays your part of the duets."},
        {"subtitles", "0", "0", "Subtitles", "0|1", "Off|On", "", "Shows the top screen's dialogue on the touch screen too."},
        {"button_text", "0", "0", "Button names in text", "0|1", "Off|On", "", "The game's texts name your keys and buttons."},
    };
    // END_SETTINGS
    // the card, key, value, rule ("min": a higher value the player has already is kept)
    // BEGIN_PICKS
    static final String[][] PICKS = {
        {"keyboard", "pad_mode", "0", ""},
        {"keyboard", "pad_play", "1", ""},
        {"controller", "pad_mode", "0", ""},
        {"controller", "pad_play", "1", ""},
        {"controller", "stick", "1", ""},
        {"touch", "pad_mode", "0", ""},
        {"classic", "layout", "bottom", ""},
        {"classic", "wide", "0", ""},
        {"classic", "tex_filter", "0", ""},
        {"classic", "hd_text", "0", ""},
        {"classic", "fixes", "0", ""},
        {"classic", "frame_rate", "0", ""},
        {"classic", "smooth_cuts", "0", ""},
        {"enhanced-pc", "layout", "single", ""},
        {"enhanced-pc", "renderer", "opengl", ""},
        {"enhanced-pc", "scale", "4", "min"},
        {"enhanced-pc", "wide", "1", ""},
        {"enhanced-pc", "wide_mode", "1", ""},
        {"enhanced-pc", "tex_filter", "2", "min"},
        {"enhanced-pc", "hd_text", "1", ""},
        {"enhanced-pc", "fixes", "3", ""},
        {"enhanced-pc", "frame_rate", "1", "min"},
        {"enhanced-pc", "smooth_cuts", "1", ""},
        {"enhanced-phone", "layout", "single", ""},
        {"enhanced-phone", "wide", "1", ""},
        {"enhanced-phone", "wide_mode", "1", ""},
        {"enhanced-phone", "tex_filter", "1", "min"},
        {"enhanced-phone", "hd_text", "1", ""},
    };
    // END_PICKS

    /** What a game has now, spelled as in SETTINGS. kind: "boat" or "train". */
    static final class Game {
        final String kind, name;
        final Map<String, String> has;

        Game(String kind, String name, Map<String, String> has) { this.kind = kind; this.name = name; this.has = has; }
    }

    static final class Card {
        final int choice;
        final String title, line;
        final String[] points;

        Card(int choice, String title, String line, String... points) {
            this.choice = choice; this.title = title; this.line = line; this.points = points;
        }
    }

    static final class Helper {
        final String key, label, line;
        final boolean on;

        Helper(String key, String label, String line, boolean on) {
            this.key = key; this.label = label; this.line = line; this.on = on;
        }
    }

    static final class Write {
        final String key, value;
        final boolean atLeast;  // leave a game alone that has more already

        Write(String key, String value, boolean atLeast) { this.key = key; this.value = value; this.atLeast = atLeast; }
    }

    static final class Change {
        final String label, from, to;

        Change(String label, String from, String to) { this.label = label; this.from = from; this.to = to; }
    }

    private static final String[] TITLES = {"How do you play?", "How should it look?", "Want any help?", "Ready to play"};
    private static final String[] LINES = {"You can switch at any time while you play.",
            "You can change every part of it later in Settings.", "Turn on only what you want.",
            "Nothing is saved before you press Start."};
    private static final String[] TABS = {"1. Controls", "2. Look", "3. Help", "4. Overview"};

    static String title(int step) { return TITLES[step]; }
    static String line(int step) { return LINES[step]; }
    static String tab(int step) { return TABS[step]; }

    /** By itself the setup opens on a true first start only, once. No version number: an update must never bring it back. */
    static boolean opensByItself(boolean done, boolean playerData, boolean straightToGame) {
        return !done && !playerData && !straightToGame;
    }

    /** What the app notes for itself (its update check) is not a player's setting. */
    static boolean hasPlayerSettings(Map<String, ?> entries) {
        for (String k : entries.keySet()) {
            if (!k.equals("update_last") && !k.equals("update_code") && !k.equals("update_tag")
                    && !k.equals("update_url") && !k.equals("update_last_check")) return true;
        }
        return false;
    }

    private static String word(String[] s, String value) {
        final String[] values = s[4].split("\\|"), names = s[5].split("\\|");
        for (int i = 0; i < values.length; i++) if (values[i].equals(value)) return names[i];
        return value;
    }

    static String[] setting(String key) {
        for (String[] s : SETTINGS) if (s[0].equals(key)) return s;
        return null;
    }

    static int number(String v) {
        try { return Integer.parseInt(v); } catch (NumberFormatException e) { return 0; }
    }

    private Map<String, String> shared = new HashMap<>();
    private List<Game> games = new ArrayList<>();
    private boolean active, again;
    private int step, controls = TOUCH, look = CLASSIC;
    private final Map<String, Boolean> touched = new TreeMap<>();

    void begin(Map<String, String> shared, List<Game> games, boolean again) {
        this.shared = shared;
        this.games = games;
        this.again = again;
        active = true;
        step = 0;
        controls = again ? KEEP : TOUCH;
        look = again ? KEEP : CLASSIC;
        touched.clear();
    }

    boolean active() { return active; }
    boolean again() { return again; }
    void close() { active = false; }
    int step() { return step; }
    void go(int s) { step = Math.max(0, Math.min(STEP_COUNT - 1, s)); }
    boolean next() { if (step >= STEP_COUNT - 1) return false; step++; return true; }
    boolean back() { if (step <= 0) return false; step--; return true; }
    int controls() { return controls; }
    int look() { return look; }
    void pickControls(int c) { controls = c; }
    void pickLook(int l) { look = l; }

    List<Card> controlsCards() {
        final List<Card> c = new ArrayList<>();
        if (again) c.add(new Card(KEEP, "Keep my settings", "Your controls stay as they are."));
        c.add(new Card(TOUCH, "Touch", "Tap and draw, as on the DS.", "A controller works too when you connect one"));
        c.add(new Card(CONTROLLER, "Controller", "Walk with the left stick.", "The further the stick, the faster you go",
                "A pointer comes up where one is needed"));
        c.add(new Card(KEYBOARD, "Keyboard & mouse", "Keys to walk, the mouse to point.", "The mouse is the stylus"));
        return c;
    }

    List<Card> lookCards() {
        final List<Card> c = new ArrayList<>();
        if (again) c.add(new Card(KEEP, "Keep my settings", "Your picture stays as it is."));
        c.add(new Card(CLASSIC, "Classic", "As on the DS.", "The original 4:3 picture", "No filters"));
        c.add(new Card(ENHANCED, "Enhanced", "One wide screen, light on the phone.", "Widescreen 16:9",
                "HD text and smoother textures"));
        return c;
    }

    /** What each game that has the setting runs with: its own value, else the shared one, else the usual one. */
    private List<String> now(String[] s) {
        final String own = shared.get(s[0]);
        final String base = own != null && !own.isEmpty() ? own : s[2];
        final List<String> out = new ArrayList<>();
        for (Game g : games) {
            if (!s[6].isEmpty() && !s[6].equals(g.kind)) continue;
            final String v = g.has.get(s[0]);
            out.add(v != null && !v.isEmpty() ? v : base);
        }
        if (out.isEmpty()) out.add(base);
        return out;
    }

    private static boolean all(List<String> v, String want) {
        for (String x : v) if (!x.equals(want)) return false;
        return true;
    }

    private boolean stored(String[] s) {
        if (shared.containsKey(s[0])) return true;
        for (Game g : games) if ((s[6].isEmpty() || s[6].equals(g.kind)) && !g.has.containsKey(s[0])) return false;
        return !games.isEmpty();
    }

    List<Helper> helpers() {
        final List<Helper> out = new ArrayList<>();
        for (String[] s : SETTINGS) {
            if (s[7].isEmpty()) continue;
            String label = s[3];
            for (Game g : games) if (!s[6].isEmpty() && s[6].equals(g.kind) && !g.name.isEmpty()) label += " (" + g.name + ")";
            final Boolean t = touched.get(s[0]);
            final List<String> v = now(s);
            final boolean mixed = !all(v, v.get(0));
            out.add(new Helper(s[0], label, s[7] + (t == null && mixed ? " Now on in one game only." : ""),
                    t != null ? t : all(v, "1")));
        }
        return out;
    }

    void toggle(String key) {
        final String[] s = setting(key);
        if (s == null || s[7].isEmpty()) return;
        final Boolean t = touched.get(key);
        final boolean on = !(t != null ? t : all(now(s), "1"));
        if (all(now(s), on ? "1" : "0")) touched.remove(key);  // back to what it was: not touched
        else touched.put(key, on);
    }

    void helpersOff() {
        for (String[] s : SETTINGS) {
            if (s[7].isEmpty()) continue;
            if (all(now(s), "0")) touched.remove(s[0]);
            else touched.put(s[0], false);
        }
    }

    List<Write> picks() {
        final String[] sets = {controls == KEYBOARD ? "keyboard" : controls == CONTROLLER ? "controller" : controls == TOUCH ? "touch" : "",
                look == CLASSIC ? "classic" : look == ENHANCED ? "enhanced-phone" : ""};
        final List<Write> out = new ArrayList<>();
        for (String[] s : SETTINGS) {
            final List<String> v = now(s);
            final Boolean t = touched.get(s[0]);
            if (t != null) { out.add(new Write(s[0], t ? "1" : "0", false)); continue; }
            for (String[] p : PICKS) {
                if (!p[1].equals(s[0]) || !(p[0].equals(sets[0]) || p[0].equals(sets[1]))) continue;
                final boolean min = p[3].equals("min");
                boolean enough = min;
                for (String x : v) enough &= number(x) >= number(p[2]);
                if (enough) break;
                if (!all(v, p[2]) || (look == ENHANCED && !stored(s))) out.add(new Write(s[0], p[2], min));
                break;
            }
        }
        return out;
    }

    List<Change> changes() {
        final List<Change> out = new ArrayList<>();
        for (Write w : picks()) {
            final String[] s = setting(w.key);
            final List<String> v = now(s);
            if (all(v, w.value)) continue;
            out.add(new Change(s[3], all(v, v.get(0)) ? word(s, v.get(0)) : "different in each game", word(s, w.value)));
        }
        return out;
    }
}
