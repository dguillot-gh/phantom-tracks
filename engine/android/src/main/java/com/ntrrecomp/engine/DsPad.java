package com.ntrrecomp.engine;

import android.app.Activity;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.os.SystemClock;
import android.util.SparseArray;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;
import java.util.List;

/**
 * The on-screen DS controls, drawn over the game.
 *
 * The game is played on the touch screen itself: any touch that does not land on a control goes through to
 * the game as the stylus. The controls sit in the bars beside the picture: a D-pad (the D-pad patch moves Link with
 * it), small Mic / Lid / Top-screen buttons and a menu button. A B X Y (in the DS's own places: X top, A right, B
 * bottom, Y left), L / R and Start / Select can be switched on in the menu; every control can be switched off.
 *
 * Positions and sizes are in units of the screen's short side, from the left or the right edge, so the controls keep
 * their physical size on any phone. In landscape they fill the bars beside the picture; in portrait (the Rotate button:
 * both screens stacked at the top, like a DS held open) the same layout fills the space under the screens. Every
 * finger is tracked on its own.
 *
 * The menu's "Joystick" switch turns the D-pad into a stick like the 3DS's circle pad: Link walks the way it is
 * pushed, slowly near the middle and running at the rim (stick input holds the stylus near Link for it). With "Floating
 * joystick" its centre is where the thumb lands (TouchStick), anywhere in its area: between two edges the player drags
 * on the screen (the menu's "Joystick area", StickArea; "stick_area_land" / "stick_area_port"), over the picture too
 * while Link walks. A quick tap there is still the game's.
 *
 * A finger on the picture is the stylus while others hold controls too (walk with one thumb, tap or draw with the other).
 *
 * The menu's "Move and resize controls" opens the layout editor: drag a control anywhere (over the picture too), make
 * it smaller or bigger, hide it, or reset the layout. Each orientation keeps a layout of its own (preferences
 * "lay_land_<id>" / "lay_port_<id>": side, distance from that edge and height, in screen heights, and a size factor;
 * "hide_land_<id>" / "hide_port_<id>"). A control never moved keeps its place in the bars, as above.
 */
public final class DsPad extends View {
    private static final int KIND_BUTTON = 0, KIND_DPAD = 1, KIND_SHOULDER = 2, KIND_TOOL = 3, KIND_MAP = 4;
    private static final int LEFT = -1, RIGHT = 1;
    private static final int TOOL_MENU = 1, TOOL_MIC = 2, TOOL_LID = 3, TOOL_TOP = 4, TOOL_ROTATE = 5,
            TOOL_MIC_SAMPLE = 6, TOOL_MAP = 7, TOOL_ZELDA = 8;
    private static final float FACE_X = 0.24f;  // the middle of A B X Y, from their side's edge
    private static final float HIT_GROW = 1.25f;  // a thumb lands off-centre: the hit area is a bit larger than the drawing

    /** One control. Groups switch on and off together (the menu's list). */
    private static final class Control {
        final int kind, bits, tool, side;
        final String id, label, group;
        final float x, y, r;  // x from the side's edge, y from the top, radius: all in screen heights
        // Moved in the editor (for the orientation shown): the side, the centre's distance from that edge and from
        // the top, in units of the screen's height; and a size factor. `moved` false: the default place.
        boolean moved, hidden;
        int mSide;
        float mx, my, mScale = 1f;
        Control(int kind, int bits, int tool, String id, String label, String group, int side, float x, float y, float r) {
            this.kind = kind;
            this.bits = bits;
            this.tool = tool;
            this.id = id;
            this.label = label;
            this.group = group;
            this.side = side;
            this.x = x;
            this.y = y;
            this.r = r;
        }
    }

    /* The menu's groups: preference key, label, on by default. */
    static final String[][] GROUPS = {
            {"dpad", "D-pad", "1"},
            {"face", "A B X Y buttons", "1"},
            {"shoulders", "L and R", "0"},
            {"startselect", "Start and Select", "1"},
            {"mic", "Mic button", "1"},
            {"mic_sample", "Blow sample button", "1"},
            {"lid", "Lid button", "1"},
            {"top", "Top screen button", "1"},
            {"rotate", "Rotate button (portrait, both screens)", "1"},
            {"map", "Minimap (the other screen; tap it to swap)", "1"},
            {"mapbutton", "Minimap button (shows / hides it)", "1"},
            {"zelda", "Zelda button (shown while Phantom Zelda is there)", "1"},
    };
    private static final float[] OPACITY = {0.85f, 0.6f, 0.4f, 0.25f};
    private static final float[] SIZE = {0.85f, 1.0f, 1.2f};

    private final Activity activity;
    private final SharedPreferences prefs;
    private final boolean menuBottomLeft;  // the game's Menu button is there (Phantom Hourglass)
    private final List<Control> controls = new ArrayList<>();
    private final SparseArray<Control> fingers = new SparseArray<>();  // pointer id -> control it holds
    private final SparseArray<Integer> dpadBits = new SparseArray<>();  // pointer id -> direction on the D-pad
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), edge = new Paint(Paint.ANTI_ALIAS_FLAG),
            text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private int sentButtons = -1;
    private boolean micOn, micSampleOn, lidClosed, topShown, bothShown, hiddenForController;
    // Phantom Zelda (Spirit Tracks): what the game says the key does now (nativeZeldaHud; 0 she is not there), and
    // the ZELDA button held.
    private int zeldaHud;
    private boolean zeldaHeld;
    // The Single layout (the native side draws its own minimap in the picture), and whether the top screen was asked
    // for from it (the TOP button then goes back to Single, not to the touch screen).
    private boolean singleShown, autoShown, topFromSingle;
    private GameMenu menu;  // the ≡ button's panel (NtrGameActivity sets it)
    private boolean stickMode;   // the D-pad is an analog stick
    private int wideMode;        // 0: normal 4:3; 1: 16:9; 2: 21:9; 3: 16:10
    private boolean stickFloat;  // ...whose centre is where the thumb lands (TouchStick)
    private int stickPointer = -1;
    private final TouchStick stick = new TouchStick();
    private View gameView;  // the game's surface (NtrGameActivity sets it): takes the fingers that are the stylus
    private final SparseArray<float[]> gameFingers = new SparseArray<>();  // pointer id -> where it last was, for those
    private int gameDevice;  // the touch screen they are on

    // The layout editor.
    private static final String[] TOOLS = {"Smaller", "Bigger", "Hide / show", "Reset all", "Done"};
    private final RectF[] toolRects = new RectF[TOOLS.length];
    private boolean editing;
    private Control selected;
    private int dragPointer = -1;
    private float dragDx, dragDy;
    // The floating joystick's area, and its editor (the menu's "Joystick area").
    private final StickArea area = new StickArea();
    private static final String[] AREA_TOOLS = {"Reset", "Done"};
    private final RectF[] areaToolRects = {new RectF(), new RectF()};
    private boolean areaEditing;
    private int areaPointer = -1, areaEdge;
    private float areaDx;
    private String loadedFor;  // the orientation whose layout the controls hold ("land" / "port")

    public DsPad(Activity activity, GameConfig cfg) {
        super(activity);
        this.activity = activity;
        prefs = activity.getSharedPreferences(cfg.prefsName, Activity.MODE_PRIVATE);
        menuBottomLeft = cfg.boatControls;
        // Left bar: the D-pad, L, Select, and the menu and Top-screen buttons above.
        controls.add(new Control(KIND_DPAD, 0, 0, "dpad", "", "dpad", LEFT, 0.24f, 0.62f, 0.17f));
        controls.add(new Control(KIND_SHOULDER, NativeInput.L, 0, "l", "L", "shoulders", LEFT, 0.16f, 0.30f, 0.06f));
        controls.add(new Control(KIND_BUTTON, NativeInput.SELECT, 0, "select", "SELECT", "startselect", LEFT, 0.24f, 0.92f, 0.045f));
        controls.add(new Control(KIND_TOOL, 0, TOOL_MENU, "menu", "≡", null, LEFT, 0.07f, 0.08f, 0.05f));
        controls.add(new Control(KIND_TOOL, 0, TOOL_TOP, "top", "TOP", "top", LEFT, 0.19f, 0.08f, 0.05f));
        controls.add(new Control(KIND_TOOL, 0, TOOL_ROTATE, "rotate", "⟳", "rotate", LEFT, 0.31f, 0.08f, 0.05f));
        // Under the menu button (landscape): shows or hides the minimap, the same switch as the menu's "Minimap".
        controls.add(new Control(KIND_TOOL, 0, TOOL_MAP, "mapbutton", "MAP", "mapbutton", LEFT, 0.07f, 0.19f, 0.05f));
        // Right bar: A B X Y in the DS's own places, R, Start, and the Mic and Lid buttons above.
        controls.add(new Control(KIND_BUTTON, NativeInput.A, 0, "a", "A", "face", RIGHT, 0.10f, 0.62f, 0.065f));
        controls.add(new Control(KIND_BUTTON, NativeInput.B, 0, "b", "B", "face", RIGHT, 0.24f, 0.76f, 0.065f));
        controls.add(new Control(KIND_BUTTON, NativeInput.X, 0, "x", "X", "face", RIGHT, 0.24f, 0.48f, 0.065f));
        controls.add(new Control(KIND_BUTTON, NativeInput.Y, 0, "y", "Y", "face", RIGHT, 0.38f, 0.62f, 0.065f));
        controls.add(new Control(KIND_SHOULDER, NativeInput.R, 0, "r", "R", "shoulders", RIGHT, 0.16f, 0.30f, 0.06f));
        controls.add(new Control(KIND_BUTTON, NativeInput.START, 0, "start", "START", "startselect", RIGHT, 0.24f, 0.92f, 0.045f));
        controls.add(new Control(KIND_TOOL, 0, TOOL_MIC, "mic", "MIC", "mic", RIGHT, 0.07f, 0.08f, 0.05f));
        controls.add(new Control(KIND_TOOL, 0, TOOL_LID, "lid", "LID", "lid", RIGHT, 0.19f, 0.08f, 0.05f));
        controls.add(new Control(KIND_TOOL, 0, TOOL_MIC_SAMPLE, "mic_sample", "BLOW", "mic_sample", RIGHT, 0.31f, 0.08f, 0.05f));
        // Under the Mic button: Phantom Zelda's key (st_zelda.hpp), shown only while she is there.
        controls.add(new Control(KIND_TOOL, 0, TOOL_ZELDA, "zelda", "ZELDA", "zelda", RIGHT, 0.07f, 0.19f, 0.05f));
        // The minimap: the screen not shown, small, in the bottom-left corner (landscape), like a game's corner map.
        controls.add(new Control(KIND_MAP, 0, 0, "map", "MAP", "map", LEFT, 0f, 0f, 0f));
        text.setTextAlign(Paint.Align.CENTER);
        text.setFakeBoldText(true);
        edge.setStyle(Paint.Style.STROKE);
        setHapticFeedbackEnabled(prefs.getBoolean("touch_vibrate", true));
        for (int i = 0; i < toolRects.length; i++) toolRects[i] = new RectF();
        stickMode = prefs.getBoolean("stick", false);
        autoDuet = prefs.getBoolean("auto_duet", false);
        autoBlow = prefs.getBoolean("auto_blow", true);
        fluteButtons = prefs.getBoolean("flute_buttons", false);
        stickFloat = prefs.getBoolean("stick_float", false);
    }

    boolean stickMode() { return stickMode; }

    boolean stickFloat() { return stickFloat; }

    void setStickFloat(boolean on) {
        releaseAll();
        stickFloat = on;
        prefs.edit().putBoolean("stick_float", on).apply();
        invalidate();
    }

    // How the joystick feels (the menu's rows under Move with), each a step kept by number; step 1 is the default.
    static final String[] STICK_SIZES = {"Small", "Normal", "Large", "Largest"}, STICK_PUSHES = {"Short", "Normal", "Long"},
            STICK_DEADS = {"Small", "Normal", "Large"}, STICK_RUNS = {"Later", "Normal", "Sooner", "Always"};
    private static final float[] STICK_SIZE = {0.75f, 1f, 1.2f, 1.4f}, STICK_PUSH = {0.6f, 1f, 1.5f},
            STICK_DEAD = {0.1f, TouchStick.GAME_DEAD, 0.4f}, STICK_RUN = {2f, 1f, 0.5f, 0f};

    int stickStep(String pref) {
        final int last = (pref.equals("stick_size") || pref.equals("stick_run") ? 4 : 3) - 1;
        return Math.max(0, Math.min(last, prefs.getInt(pref, 1)));
    }

    void setStickStep(String pref, int step) {
        releaseAll();
        prefs.edit().putInt(pref, step).apply();
        invalidate();
    }

    boolean stickFollow() { return prefs.getBoolean("stick_follow", true); }

    void setStickFollow(boolean on) {
        releaseAll();
        prefs.edit().putBoolean("stick_follow", on).apply();
    }

    /** The floating joystick is drawn only while a thumb is on it. */
    boolean stickHide() { return prefs.getBoolean("stick_hide", false); }

    void setStickHide(boolean on) {
        prefs.edit().putBoolean("stick_hide", on).apply();
        invalidate();
    }

    /** The short buzz when a control is touched. */
    boolean vibrate() { return isHapticFeedbackEnabled(); }

    void setVibrate(boolean on) {
        prefs.edit().putBoolean("touch_vibrate", on).apply();
        setHapticFeedbackEnabled(on);
    }

    /** Left-handed: the D-pad or joystick on the right, A B X Y on the left. A control moved in the editor stays. */
    boolean swapSides() { return prefs.getBoolean("touch_swap", false); }

    void setSwapSides(boolean on) {
        if (on == swapSides()) return;
        releaseAll();
        final SharedPreferences.Editor ed = prefs.edit().putBoolean("touch_swap", on);
        for (String o : new String[] {"land", "port"}) {  // (an area the player set goes along)
            final StickArea a = new StickArea();
            a.load(prefs.getString("stick_area_" + o, null));
            if (a.text() == null) continue;
            a.mirror();
            ed.putString("stick_area_" + o, a.text());
        }
        ed.apply();
        loadLayout();
        invalidate();
    }

    void setGameView(View game) { gameView = game; }

    /** Widescreen: widen the game view and adjust the touch mapping. */
    void setWide(int mode) {
        wideMode = Math.max(0, Math.min(3, mode));
        invalidate();
    }

    /** The analog stick in place of the D-pad (on), or the D-pad (off). The game is told as well. */
    void setStickMode(boolean on) {
        releaseAll();
        stickMode = on;
        prefs.edit().putBoolean("stick", on).apply();
        NativeInput.nativeSetStickMode(on);
        invalidate();
    }

    void setMenu(GameMenu menu) { this.menu = menu; }

    // ---- preferences (the menu changes them) --------------------------------------------------------------------
    boolean groupOn(String group) {
        if (group == null) return true;  // the menu button is always there
        for (String[] g : GROUPS)
            if (g[0].equals(group)) return prefs.getBoolean("show_" + group, g[2].equals("1"));
        return true;
    }

    private float opacity() { return OPACITY[Math.max(0, Math.min(OPACITY.length - 1, prefs.getInt("opacity", 1)))]; }

    private float sizeScale() { return SIZE[Math.max(0, Math.min(SIZE.length - 1, prefs.getInt("size", 1)))]; }

    void setGroup(String group, boolean on) {
        prefs.edit().putBoolean("show_" + group, on).apply();
        if (group.equals("map")) NativeInput.nativeSetMinimap(on);  // (Single: the game draws its own)
        // A switched-off Lid or Top button must not leave the DS closed or the top screen up.
        if (!on && group.equals("lid") && lidClosed) {
            lidClosed = false;
            NativeInput.nativeSetLid(false);
        }
        if (!on && group.equals("top") && topShown) setScreen(NativeInput.SCREEN_TOUCH);
        invalidate();
    }

    int opacityPercent() { return Math.round(opacity() * 100); }

    void cycleOpacity() {
        prefs.edit().putInt("opacity", (prefs.getInt("opacity", 1) + 1) % OPACITY.length).apply();
        sendVehicleOverlay();
        invalidate();
    }

    /** The opacity's and size's steps by number (the menu's choices). */
    int opacityIndex() { return Math.max(0, Math.min(OPACITY.length - 1, prefs.getInt("opacity", 1))); }

    String[] opacityNames() {
        final String[] out = new String[OPACITY.length];
        for (int i = 0; i < OPACITY.length; i++) out[i] = Math.round(OPACITY[i] * 100) + "%";
        return out;
    }

    void setOpacityIndex(int i) {
        prefs.edit().putInt("opacity", Math.max(0, Math.min(OPACITY.length - 1, i))).apply();
        sendVehicleOverlay();
        invalidate();
    }

    int sizeIndex() { return Math.max(0, Math.min(SIZE.length - 1, prefs.getInt("size", 1))); }

    void setSizeIndex(int i) {
        prefs.edit().putInt("size", Math.max(0, Math.min(SIZE.length - 1, i))).apply();
        sendVehicleOverlay();
        invalidate();
    }

    String sizeName() {
        final int s = prefs.getInt("size", 1);
        return s == 0 ? "small" : s == 1 ? "normal" : "large";
    }

    void cycleSize() {
        prefs.edit().putInt("size", (prefs.getInt("size", 1) + 1) % SIZE.length).apply();
        sendVehicleOverlay();
        invalidate();
    }

    /** The screen(s) shown: NativeInput.SCREEN_TOUCH, SCREEN_TOP, SCREEN_BOTH or SCREEN_SINGLE. */
    int screen() {
        return bothShown ? NativeInput.SCREEN_BOTH : topShown ? NativeInput.SCREEN_TOP
                : singleShown ? NativeInput.SCREEN_SINGLE
                : autoShown   ? NativeInput.SCREEN_AUTO
                              : NativeInput.SCREEN_TOUCH;
    }

    // The TOP button, a tap on the minimap, L3: the top screen, and back (to Single when it came from there).
    private int otherScreen() {
        return topShown ? (topFromSingle ? NativeInput.SCREEN_SINGLE : NativeInput.SCREEN_TOUCH) : NativeInput.SCREEN_TOP;
    }

    void setScreen(int screen) {
        topFromSingle = screen == NativeInput.SCREEN_TOP && (singleShown || (topShown && topFromSingle));
        singleShown = screen == NativeInput.SCREEN_SINGLE;
        autoShown = screen == NativeInput.SCREEN_AUTO;
        topShown = screen == NativeInput.SCREEN_TOP;
        bothShown = screen == NativeInput.SCREEN_BOTH;
        NativeInput.nativeShowScreen(screen);
        invalidate();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        loadLayout();  // (rotated: the other orientation's layout)
        invalidate();
    }

    // ---- moved controls (the layout editor's) -----------------------------------------------------------------------
    private String orientation() { return portrait() ? "port" : "land"; }

    private void loadLayout() {
        final String o = orientation();
        loadedFor = o;
        area.load(prefs.getString("stick_area_" + o, null));
        for (Control c : controls) {
            c.moved = false;
            c.mScale = 1f;
            c.hidden = c.tool != TOOL_MENU && prefs.getBoolean("hide_" + o + "_" + c.id, false);
            final String v = prefs.getString("lay_" + o + "_" + c.id, null);
            if (v == null) continue;
            final String[] f = v.split(",");
            if (f.length != 4) continue;
            try {
                c.mSide = Integer.parseInt(f[0]) < 0 ? LEFT : RIGHT;
                c.mx = Float.parseFloat(f[1]);
                c.my = Float.parseFloat(f[2]);
                c.mScale = Math.max(0.5f, Math.min(2.5f, Float.parseFloat(f[3])));
                c.moved = true;
            } catch (NumberFormatException e) {
                c.moved = false;
            }
        }
    }

    private void saveLayout() {
        final String o = orientation();
        final SharedPreferences.Editor ed = prefs.edit();
        for (Control c : controls) {
            if (c.moved) ed.putString("lay_" + o + "_" + c.id, (c.mSide == LEFT ? -1 : 1) + "," + c.mx + "," + c.my + "," + c.mScale);
            else ed.remove("lay_" + o + "_" + c.id);
            if (c.hidden) ed.putBoolean("hide_" + o + "_" + c.id, true);
            else ed.remove("hide_" + o + "_" + c.id);
        }
        ed.apply();
    }

    private void ensureLayout() { if (!orientation().equals(loadedFor)) loadLayout(); }

    // ---- geometry ---------------------------------------------------------------------------------------------------
    // The controls' area on each side: in landscape the bar beside the picture (its whole height), in portrait half the
    // width under the screens. Positions are fractions of that height; sizes and distances from the edge are in a unit
    // as large as the area allows: no control may reach over the picture or another control.
    private boolean portrait() { return getHeight() > getWidth() * 1.25f; }

    // The picture, as frontend/src/layout.hpp places it: its width (landscape) or bottom edge (portrait: at the top, a
    // small margin, one or two DS screens the width of the phone).
    private float pictureWidth() { return pictureAcross() * pictureScale(); }

    // (Both: widescreen makes the two screens together that wide, so each is twice as wide as alone and more:
    // kBothWideExtra and the others in the games' main.cpp)
    private float pictureAcross() {
        if (bothShown && !portrait()) return wideMode == 2 ? 896f : wideMode == 1 ? 682f : wideMode == 3 ? 614f : 256f;
        return wideMode == 2 ? 448f : wideMode == 1 ? 342f : wideMode == 3 ? 308f : 256f;
    }

    // ...and what the window really shows of one screen: Single with Widescreen on fills it, whichever shape is picked.
    private float shownAcross() {
        return singleShown && wideMode != 0 ? CornerTools.singleAcross(getWidth(), getHeight()) : pictureAcross();
    }

    private float pictureScale() { return Math.min(getWidth() / pictureAcross(), getHeight() / (bothShown ? 384f : 192f)); }

    private float portraitTop() {
        final float h = getHeight(), w = getWidth();
        final float screens = w * (bothShown ? 1.5f : 0.75f);
        final float margin = Math.max(0f, Math.min((h - screens) / 2f, h * 0.035f));
        return margin + screens;
    }

    // (A short phone held upright has little room under two screens: the controls then keep a usable size and sit over
    // the bottom of the touch screen.)
    private float areaHeight() {
        return portrait() ? Math.max(getHeight() - portraitTop(), getWidth() * 0.42f) : getHeight();
    }

    private float areaTop() { return getHeight() - areaHeight(); }

    private float areaWidth() {
        if (portrait()) return getWidth() / 2f;
        // A 21:9 image is wider than the Pixel's 20:9 display, so it fills the width and leaves no side bars.
        // Keep a usable control rail over each edge of the image instead of shrinking the controls to zero.
        final float minimumRail = getHeight() * 0.22f;
        return Math.max(minimumRail, (getWidth() - pictureWidth()) / 2f);
    }

    private float scaleOf(Control c) { return c.kind == KIND_TOOL ? 1f : sizeScale(); }

    // How far from the edge the controls reach, in units (the widest one decides).
    private float reach() {
        float m = 0.3f;
        for (Control c : controls) {
            if (!groupOn(c.group) || c.kind == KIND_MAP) continue;
            m = Math.max(m, (c.x + c.r * (c.kind == KIND_SHOULDER ? 1.8f : 1f)) * scaleOf(c));
        }
        return m;
    }

    private float unit() { return Math.min(areaHeight(), areaWidth() / reach()); }

    private float radius(Control c) {
        final float own = c.kind == KIND_DPAD && stickMode ? STICK_SIZE[stickStep("stick_size")] : 1f;
        return c.r * unit() * scaleOf(c) * (c.moved ? c.mScale : 1f) * own;
    }

    private float cx(Control c) {
        if (c.kind == KIND_MAP) return mapRect(c).centerX();
        if (c.moved) {
            final float off = c.mx * getHeight();
            return c.mSide == LEFT ? off : getWidth() - off;
        }
        final boolean swapped = (c.kind == KIND_DPAD || "face".equals(c.group)) && swapSides();
        // (A B X Y keep their own places among themselves: A still right, Y still left)
        final float x = swapped && c.kind != KIND_DPAD ? 2 * FACE_X - c.x : c.x;
        final float off = x * unit() * scaleOf(c) + (inCorner(c) ? cornerShift() : 0);
        return (c.side == LEFT) != swapped ? off : getWidth() - off;
    }

    private static boolean inCorner(Control c) { return c.tool == TOOL_MIC || c.tool == TOOL_LID || c.tool == TOOL_MIC_SAMPLE; }

    // Mic, Lid and Blow over a wide picture: clear of what the game has in its top right corner (CornerTools).
    private float cornerShift() {
        if (portrait() || bothShown) return 0;
        float start = Float.MAX_VALUE, end = 0, bottom = 0;
        for (Control c : controls) {
            if (!inCorner(c) || c.moved || !groupOn(c.group)) continue;
            start = Math.min(start, (c.x - c.r) * unit());
            end = Math.max(end, (c.x + c.r) * unit());
            bottom = Math.max(bottom, cy(c) + c.r * unit());
        }
        final float across = shownAcross();
        final float scale = Math.min(getWidth() / across, getHeight() / 192f);
        return CornerTools.shift(start, end, bottom, (getWidth() - across * scale) / 2f,
                (getHeight() - 192f * scale) / 2f, scale, atSea && singleShown);
    }

    private float cy(Control c) {
        if (c.kind == KIND_MAP) return mapRect(c).centerY();
        return c.moved ? c.my * getHeight() : areaTop() + c.y * areaHeight();
    }

    // ---- the minimap --------------------------------------------------------------------------------------------------
    // Its place by default, from this phone's screen: the bottom-left corner, 4:3, as large as the left bar allows under
    // the D-pad (at least a sixth of the screen's height: over the D-pad's lower edge on a short bar). Moved or resized
    // in the editor, it keeps that size times the editor's factor, centred where it was put.
    private float mapMargin() { return getHeight() * 0.015f; }

    private float defaultMapHeight() {
        final float h = getHeight(), m = mapMargin();
        float top = h * 0.5f;
        for (Control c : controls)
            if (c.kind == KIND_DPAD && visible(c)) top = cy(c) + radius(c) + m;
        final float bar = Math.max(areaWidth() - 2f * m, h * 0.2f);
        return Math.max(h * 0.16f, Math.min(h - m - top, bar * 0.75f));
    }

    // A button switched on down there (Select, a moved one) stays clear: the map then goes higher up the bar, a little
    // smaller if it must (MapPlace).
    private RectF defaultMapRect() {
        final List<float[]> buttons = new ArrayList<>();
        float[] dpad = null;
        for (Control c : controls) {
            if (c.kind == KIND_MAP || !visible(c)) continue;
            final float x = cx(c), y = cy(c), ry = radius(c), rx = ry * (c.kind == KIND_SHOULDER ? 1.8f : 1f);
            if (x >= getWidth() / 2f) continue;
            final float[] box = {x - rx, y - ry, x + rx, y + ry};
            if (c.kind == KIND_DPAD) dpad = box;
            else buttons.add(box);
        }
        // (a left-handed train has its lever above Menu there: the map goes beside the button, not over it)
        if (onTrain && trainLeft) buttons.add(trainButton());
        final float[] r = MapPlace.place(getHeight(), defaultMapHeight(), mapMargin(),
                (getWidth() - pictureWidth()) / 2f, buttons, dpad, onTrain ? (trainLeft ? null : trainButton()) : gameButton());
        return new RectF(r[0], r[1], r[2], r[3]);
    }

    // Phantom Hourglass's Menu button, in the picture's bottom-left corner: 56 x 28 of the DS's pixels. (Also while the
    // top screen is shown, so the minimap does not jump when a tap on it swaps the screens.) Spirit Tracks': on the right.
    private float[] gameButton() {
        if (!menuBottomLeft) return null;
        final float ds = pictureScale(), left = (getWidth() - pictureWidth()) / 2f, bottom = (getHeight() + 192f * ds) / 2f;
        return new float[] {left, bottom - 28f * ds, left + 56f * ds, bottom};
    }

    // Spirit Tracks' train has Route or Menu there, and its route map and talks come and go: the whole ride, so that the
    // map does not jump.
    private boolean onTrain, trainLeft;

    private float[] trainButton() {
        final float ds = pictureScale();
        return MapPlace.trainButton(trainLeft, (getWidth() - pictureWidth()) / 2f, (getHeight() + 192f * ds) / 2f, ds);
    }

    private RectF mapRect(Control c) {
        if (!c.moved) return defaultMapRect();
        final float hh = defaultMapHeight() / 2f * c.mScale, hw = hh * 4f / 3f;
        final float x = c.mSide == LEFT ? c.mx * getHeight() : getWidth() - c.mx * getHeight(), y = c.my * getHeight();
        return new RectF(x - hw, y - hh, x + hw, y + hh);
    }

    private boolean mapShown(Control c) { return !portrait() && !bothShown && !singleShown && !autoShown && groupOn(c.group) && !c.hidden; }

    // The game hides its HUD (cutscenes): the frontend then leaves the minimap out, and so do its frame and its tap.
    // Asked a few times a second while the minimap is on.
    private boolean mapHidden;
    private int mapDy;  // the frontend draws it this far up (a text box under its place)

    // Spirit Flute accessibility: one-tap song drawer + Auto Duet toggle.
    private boolean fluteActive;
    private boolean songDrawerOpen;
    private boolean autoDuet;
    private final RectF fluteSongsBtn = new RectF();
    private final RectF fluteAutoDuetBtn = new RectF();
    private int flutePipePointer = -1;
    private int flutePipeDown = -1;
    private final RectF[] fluteSongRects = {
            new RectF(), new RectF(), new RectF(), new RectF(), new RectF()
    };
    // The vehicle controls (the train, the ship): while the game is in a vehicle and its touch controls are on, the
    // game draws its own (touch_zones.hpp) and takes every finger, so this view steps aside but for the menu, the
    // tools and the minimap (a tap on the corner map still swaps the screens on the train).
    private boolean vehicleActive;
    private static final int VEHICLE_TRAIN = 4;  // ntr::VehicleMode::Train: the one vehicle with on-screen touch controls
                                                 // (vehicle_touch_controls; the ship's are the game's own)

    /** The train has the fingers: its picture is the stylus (Controls not set to Controller). */
    private boolean vehicleTouch(int vehicleMode) {
        // Follow the zones actually up, not mode alone: Top and peek show this pad, a map or conversation
        // keeps the picture all stylus, and no layout leaves neither zones nor pad.
        return NativeInput.nativeVehicleZonesOn() && mode != 1;
    }

    /** The vehicle's touch controls' settings to the game: the controls' size and opacity (the same as this view's),
     *  and the pure stylus: no controls are drawn beside the train's picture. */
    void sendVehicleOverlay() {
        NativeInput.nativeSetVehicleOverlay(Math.round(sizeScale() * 100), Math.round(opacity() * 100),
                1 | 2);  // (on, classic stylus)
    }

    static final String[] SONG_LABELS = {"Awakening", "Healing", "Birds", "Light", "Discovery"};

    /** Auto Duet (the drawer's switch and the menu's row: one setting, kept as "auto_duet"). */
    boolean autoDuet() { return autoDuet; }

    void setAutoDuet(boolean on) {
        autoDuet = on;
        prefs.edit().putBoolean("auto_duet", on).apply();
        NativeInput.nativeSetFluteAutoDuet(on);
        invalidate();
    }

    /** Auto Blow (the menu's row, kept as "auto_blow"): holding the flute's pipes blows by itself. */
    private boolean autoBlow = true;
    boolean autoBlow() { return autoBlow; }

    void setAutoBlow(boolean on) {
        autoBlow = on;
        prefs.edit().putBoolean("auto_blow", on).apply();
        NativeInput.nativeSetFluteAutoBlow(on);
    }

    /** Flute buttons (the menu's row, kept as "flute_buttons"): per-pipe buttons & prompts (default off). */
    private boolean fluteButtons = false;
    boolean fluteButtons() { return fluteButtons; }

    void setFluteButtons(boolean on) {
        fluteButtons = on;
        prefs.edit().putBoolean("flute_buttons", on).apply();
        NativeInput.nativeSetFluteButtons(on);
        if (!on && flutePipeDown >= 0) {
            flutePipeDown = -1;
            flutePipePointer = -1;
            NativeInput.nativeSetFlutePipe(-1);
        }
        invalidate();
    }

    // The minimap as drawn now: its place, slid up above a text box.
    private RectF mapShownRect(Control c) {
        final RectF rr = mapRect(c);
        rr.offset(0, mapDy);
        return rr;
    }
    private final Runnable mapPoll = new Runnable() {
        @Override
        public void run() {
            pollScreen();
            sendButtons();
            final boolean h = NativeInput.nativeMapHidden();
            final int dy = NativeInput.nativeMapOffset();
            final int told = NativeInput.nativeTakeMinimap();
            if (told >= 0 && groupOn("map") != (told == 1)) {
                prefs.edit().putBoolean("show_map", told == 1).apply();
                invalidate();
            }
            final boolean f = NativeInput.nativeFluteActive();
            final boolean v = vehicleTouch(NativeInput.nativeVehicleMode());
            final boolean train = !menuBottomLeft && NativeInput.nativeVehicleMode() != 0;
            final boolean trainHand = train && NativeInput.nativeShipLeft();
            if (train != onTrain || trainHand != trainLeft) {
                onTrain = train;
                trainLeft = trainHand;
                invalidate();
            }
            final int z = NativeInput.nativeZeldaHud();
            if (z != zeldaHud) {
                zeldaHud = z;
                if (z == 0 && zeldaHeld) {  // (she is gone: the key let go)
                    zeldaHeld = false;
                    NativeInput.nativeSetZeldaKey(false);
                    for (int i = fingers.size() - 1; i >= 0; i--)
                        if (fingers.valueAt(i).tool == TOOL_ZELDA) fingers.removeAt(i);
                }
                invalidate();
            }
            if (v != vehicleActive) {
                vehicleActive = v;
                if (v) releaseAll();  // (a control held as the vehicle starts: let go, the game has the fingers now)
                invalidate();
            }
            if (h != mapHidden || dy != mapDy || f != fluteActive) {
                mapHidden = h;
                mapDy = dy;
                if (f != fluteActive) {
                    fluteActive = f;
                    if (!f) {
                        songDrawerOpen = false;
                    }
                }
                invalidate();
            }
            if (menu != null && !menu.isOpen() && NativeInput.nativeTakeStartMenuRequest()) menu.open();
            postDelayed(this, 100);
        }
    };

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        postDelayed(mapPoll, 250);
    }

    @Override
    protected void onDetachedFromWindow() {
        removeCallbacks(mapPoll);
        super.onDetachedFromWindow();
    }

    private final int[] sentMap = {-1, -1, -1, -1};

    // Tells the frontend where to draw the minimap (nothing: width 0).
    private void sendMap() {
        int x = 0, y = 0, mw = 0, mh = 0;
        for (Control c : controls) {
            if (c.kind != KIND_MAP || !mapShown(c)) continue;
            final RectF rr = mapRect(c);
            x = Math.round(rr.left);
            y = Math.round(rr.top);
            mw = Math.round(rr.width());
            mh = Math.round(rr.height());
        }
        if (x == sentMap[0] && y == sentMap[1] && mw == sentMap[2] && mh == sentMap[3]) return;
        sentMap[0] = x;
        sentMap[1] = y;
        sentMap[2] = mw;
        sentMap[3] = mh;
        NativeInput.nativeSetMap(x, y, mw, mh);
    }

    private int sentLeftClear = -1, sentTopClear = -1;

    // Tells the frontend how far in the buttons shown at the upper left reach: a gauge the game has there (Phantom
    // Hourglass's fishing) is drawn beside them, not under them. Not the row along the top: only the gauge's top end
    // reaches it, and further in the gauge would be far from the edge. That row is told apart, for a HUD in the corner
    // (the salvage arm's marks).
    private void sendLeftClear() {
        final float w = getWidth(), h = getHeight();
        float in = 0, top = 0;
        for (Control c : controls) {
            if (c.kind == KIND_MAP || !visible(c) || away(c)) continue;
            final float r = radius(c) * (c.kind == KIND_SHOULDER ? 1.9f : 1f), x = cx(c), y = cy(c);
            if (x < w * 0.25f && y - r < h * 0.46f && y + r > h * 0.12f) in = Math.max(in, x + r);
            if (x < w * 0.25f && y - r < h * 0.12f) top = Math.max(top, x + r);
        }
        final int px = Math.round(in), topPx = Math.round(top);
        if (px == sentLeftClear && topPx == sentTopClear) return;
        sentLeftClear = px;
        sentTopClear = topPx;
        NativeInput.nativeSetLeftClear(px, topPx);
    }

    private void drawMap(Canvas canvas, Control c, int alpha) {
        final RectF rr = editing ? mapRect(c) : mapShownRect(c);
        final float corner = rr.height() * 0.06f;
        if (editing) {  // (in the editor: show where it is)
            fill.setColor(0xFF203040);
            fill.setAlpha(alpha);
            canvas.drawRoundRect(rr, corner, corner, fill);
            text.setColor(0xFFFFFFFF);
            text.setAlpha(alpha);
            text.setTextSize(rr.height() * 0.2f);
            canvas.drawText("MAP", rr.centerX(), rr.centerY() + rr.height() * 0.07f, text);
        }
        edge.setColor(0xFFFFFFFF);
        edge.setAlpha(Math.min(255, alpha));
        edge.setStrokeWidth(Math.max(2f, getHeight() * 0.004f));
        canvas.drawRoundRect(rr, corner, corner, edge);
    }

    private boolean visible(Control c) {
        // (The flute hides the minimap too; a vehicle does not: its tap to swap is wanted most there. The MAP button
        // that shows and hides it stays away with the rest.)
        if ((fluteActive || (vehicleActive && c.kind != KIND_MAP)) && c.tool != TOOL_MENU && c.tool != TOOL_MIC
                && c.tool != TOOL_MIC_SAMPLE && c.tool != TOOL_TOP)
            return false;
        if (c.kind == KIND_MAP) return mapShown(c) && !mapHidden;
        if (c.tool == TOOL_MAP && portrait()) return false;  // (portrait shows both screens: no minimap)
        if (c.tool == TOOL_ZELDA && zeldaHud == 0) return false;  // (only while Phantom Zelda is there)
        // (The ≡ button stays while a controller hides the rest, faintly: Controls set to Controller hid it too, and
        // the menu was then reachable only through Select + Start, which few know: Phantom Hourglass #54.)
        return groupOn(c.group) && !c.hidden && (!hiddenForController || c.tool == TOOL_MENU);
    }

    // Hide in menus: the D-pad or joystick, A B X Y and L R are away in a menu, a map or a conversation, so the picture
    // is all the stylus's. Only once it has lasted half a second (Link is stopped for a moment by a hit, too), never
    // while a control is held; back at once. Start, Select and the small buttons stay: they skip scenes and open menus.
    private static final int AWAY_POLLS = 5;  // (of mapPoll, 100 ms each)
    private int screenPolls;
    private boolean away;

    // At sea in Phantom Hourglass, a wide picture has the game's lever, Route and Menu button under these: a group that
    // covers one of them is away as a whole, so a tap on Stop stops the ship. Beside the picture they stay.
    private static final int VEHICLE_BOAT = 1;  // ntr::VehicleMode::Boat
    private boolean atSea, shipLeft;

    private boolean coversShip(String group) {
        final float across = shownAcross(), ds = Math.min(getWidth() / across, getHeight() / 192f), wide = across * ds;
        for (Control c : controls)
            if (group.equals(c.group) && visible(c) && ShipButtons.covers(cx(c), cy(c), radius(c) * HIT_GROW,
                    (getWidth() - wide) / 2f, (getHeight() - 192f * ds) / 2f, wide, ds, shipLeft)) return true;
        return false;
    }

    // On the file select (the Single layout) the game's list is under these, and is all taps: a group that covers a part
    // of it is away as a whole. Never while a control is held.
    private static final String[] LIST_GROUPS = {"dpad", "face", "shoulders", "startselect"};
    private int overList;  // (a bit for each of those)

    private int groupsOverList() {
        int bits = 0;
        for (Control c : controls)
            for (int i = 0; i < LIST_GROUPS.length; i++)
                if (LIST_GROUPS[i].equals(c.group) && visible(c)
                        && NativeInput.nativeOverFileList(cx(c), cy(c), radius(c) * (c.kind == KIND_SHOULDER ? 1.8f : 1f)))
                    bits |= 1 << i;
        return bits;
    }

    private boolean awayOverList(Control c) {
        for (int i = 0; i < LIST_GROUPS.length; i++)
            if ((overList & 1 << i) != 0 && LIST_GROUPS[i].equals(c.group)) return true;
        return false;
    }

    private boolean away(Control c) {
        if (overList != 0 && awayOverList(c)) return true;
        if (atSea && !portrait() && !bothShown && ("face".equals(c.group) || "startselect".equals(c.group))
                && coversShip(c.group)) return true;
        return away && (c.kind == KIND_DPAD || "face".equals(c.group) || "shoulders".equals(c.group));
    }

    // The buttons shown, told to the game when they change. (One that is away for a menu keeps its place.)
    private int[] sentBoxes = new int[0];

    private void sendButtons() {
        final int[] all = new int[4 * controls.size()];
        int n = 0;
        for (Control c : controls) {
            if (c.kind == KIND_MAP || !visible(c)) continue;
            final float ry = radius(c), rx = ry * (c.kind == KIND_SHOULDER ? 1.8f : 1f);
            all[n++] = (int) (cx(c) - rx);
            all[n++] = (int) (cy(c) - ry);
            all[n++] = (int) (2 * rx);
            all[n++] = (int) (2 * ry);
        }
        final int[] boxes = java.util.Arrays.copyOf(all, n);
        if (java.util.Arrays.equals(boxes, sentBoxes)) return;
        sentBoxes = boxes;
        NativeInput.nativeSetButtonBoxes(boxes);
    }

    private void pollScreen() {
        final boolean sea = NativeInput.nativeVehicleMode() == VEHICLE_BOAT;
        final boolean left = sea && NativeInput.nativeShipLeft();
        if ((sea != atSea || left != shipLeft) && (!sea || (fingers.size() == 0 && !stick.held()))) {  // (never while a control is held)
            atSea = sea;
            shipLeft = left;
            invalidate();
        }
        final int list = groupsOverList();
        if (list != overList && (list == 0 || (fingers.size() == 0 && !stick.held()))) {
            overList = list;
            invalidate();
        }
        final boolean on = hideInMenus() && NativeInput.nativeStylusScreen();
        screenPolls = on ? Math.min(AWAY_POLLS, screenPolls + 1) : 0;
        final boolean now = on && (away || (screenPolls >= AWAY_POLLS && fingers.size() == 0 && !stick.held()));
        if (now == away) return;
        away = now;
        invalidate();
    }

    boolean hideInMenus() { return prefs.getBoolean("touch_hide_menus", false); }

    void setHideInMenus(boolean on) { prefs.edit().putBoolean("touch_hide_menus", on).apply(); }

    // In the editor every control switched on in the menu shows, hidden ones faintly (to show them again).
    private boolean shownInEditor(Control c) { return groupOn(c.group); }

    private Control controlAt(float x, float y) {
        Control best = null;
        float bestD = Float.MAX_VALUE;
        for (Control c : controls) {
            if (editing ? !shownInEditor(c) : !visible(c) || away(c)) continue;
            if (c.kind == KIND_MAP) {
                if (!portrait() && !bothShown && !singleShown && !autoShown && (editing ? mapRect(c) : mapShownRect(c)).contains(x, y) && best == null) {
                    best = c;
                    bestD = Float.MAX_VALUE / 2;  // (a round control over it still wins)
                }
                continue;
            }
            final float dx = x - cx(c), dy = y - cy(c), d = (float) Math.hypot(dx, dy);
            final float reach = radius(c) * (c.kind == KIND_SHOULDER ? 1.6f : 1f) * HIT_GROW;
            if (d <= reach && d < bestD) {
                best = c;
                bestD = d;
            }
        }
        return best;
    }

    // The floating joystick, when a touch is in its area. Beside the picture (held upright: under the screens) that is
    // any time; over it only while Link walks, so a menu, a map or a conversation has the whole picture for the stylus.
    // (The Single layout's picture may fill the window in those.)
    private Control floatingStickAt(float x, float y) {
        if (!stickMode || !stickFloat || stick.held()) return null;
        for (Control c : controls) {
            if (c.kind != KIND_DPAD) continue;
            suitArea(c);
            final float w = getWidth(), bar = (w - pictureWidth()) / 2f;
            if (!visible(c) || away(c) || !area.contains(x / w) || y < stickAreaTop()) return null;
            final boolean beside = !singleShown && !autoShown && (portrait() || x < bar || x > w - bar);
            return beside || NativeInput.nativeWalking() ? c : null;
        }
        return null;
    }

    // The area until the player sets one: the stick's side, the bar beside the picture, or a fifth of the window where
    // that is narrower (a widescreen picture leaves little or none); held upright, half the width.
    private void suitArea(Control c) {
        final float w = Math.max(1f, getWidth());
        final float wide = portrait() ? 0.5f : Math.max(0.2f, (w - pictureWidth()) / 2f / w);
        if (cx(c) < w / 2f) area.suit(0f, wide);
        else area.suit(1f - wide, 1f);
    }

    // (under the row of small buttons, and held upright under the screens)
    private float stickAreaTop() {
        final float top = areaTop() + 0.26f * areaHeight();
        return portrait() ? Math.max(top, portraitTop()) : top;
    }

    /* The D-pad direction (one of eight) under a finger, as DS bits; 0 in the dead centre. */
    private int dpadDirection(Control c, float x, float y) {
        final float dx = x - cx(c), dy = y - cy(c), r = radius(c);
        if (Math.hypot(dx, dy) < r * 0.22f) return 0;
        final double a = Math.toDegrees(Math.atan2(dy, dx));  // 0 = right, 90 = down
        int bits = 0;
        if (a > -67.5 && a < 67.5) bits |= NativeInput.RIGHT;
        if (a > 112.5 || a < -112.5) bits |= NativeInput.LEFT;
        if (a > 22.5 && a < 157.5) bits |= NativeInput.DOWN;
        if (a < -22.5 && a > -157.5) bits |= NativeInput.UP;
        return bits;
    }

    // ---- drawing ----------------------------------------------------------------------------------------------------
    @Override
    protected void onDraw(Canvas canvas) {
        ensureLayout();
        sendMap();
        sendLeftClear();
        if (editing || areaEditing) canvas.drawColor(0x66000000);
        final int full = Math.round(255 * opacity());
        for (Control c : controls) {
            if (editing ? !shownInEditor(c) : !visible(c) || away(c)) continue;
            final int alpha = editing ? (c.hidden ? 70 : 230) : hiddenForController ? full / 2 : full;
            final boolean pressed = !editing && isHeld(c);
            switch (c.kind) {
                case KIND_DPAD:
                    if (stickMode) drawStick(canvas, c, alpha);
                    else drawDpad(canvas, c, alpha);
                    break;
                case KIND_SHOULDER: drawShoulder(canvas, c, pressed, alpha); break;
                case KIND_MAP: if (!portrait() && !bothShown && !singleShown && !autoShown) drawMap(canvas, c, alpha); break;
                default: drawRound(canvas, c, pressed, alpha); break;
            }
            if (editing && c == selected) {  // the selected one: a ring around it
                edge.setColor(0xFF8AB4FF);
                edge.setAlpha(255);
                edge.setStrokeWidth(unit() * 0.012f);
                if (c.kind == KIND_MAP) {
                    final RectF rr = new RectF(mapRect(c));
                    rr.inset(-unit() * 0.012f, -unit() * 0.012f);
                    canvas.drawRect(rr, edge);
                } else {
                    final float r = radius(c) * (c.kind == KIND_SHOULDER ? 1.9f : 1.15f);
                    canvas.drawCircle(cx(c), cy(c), r, edge);
                }
            }
        }
        if (editing) drawToolbar(canvas);
        if (areaEditing) drawArea(canvas);
        if (!editing && fluteActive) drawFluteUi(canvas, full);
    }

    private void layoutFluteUi() {
        final float w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        if (!portrait()) {
            final float btnR = Math.min(h * 0.092f, w * 0.052f);
            final float btnW = btnR * 2.5f, btnH = btnR * 1.05f;
            final float margin = w * 0.02f;
            fluteSongsBtn.set(w - margin - btnW, h * 0.05f, w - margin, h * 0.05f + btnH);
            final float rowW = btnR * 3.1f, rowH = btnR * 1.0f, gap = btnR * 0.14f;
            final float rx = w - margin - rowW;
            float ry = fluteSongsBtn.bottom + gap;
            for (int i = 0; i < SONG_LABELS.length; i++) {
                fluteSongRects[i].set(rx, ry, rx + rowW, ry + rowH);
                ry += rowH + gap;
            }
            fluteAutoDuetBtn.set(rx, ry, rx + rowW, ry + rowH);
        } else {
            final float padX = w * 0.03f, gap = w * 0.015f;
            final float btnW = (w - 2f * padX - 5f * gap) / 6f;
            final float btnH = Math.min(btnW * 1.15f, h * 0.085f);
            float rowY = h * 0.67f;
            final float sW = w * 0.24f, sH = btnH * 0.78f;
            fluteSongsBtn.set(w - padX - sW, rowY - sH - gap * 1.4f, w - padX, rowY - gap * 1.4f);
            final float dGap = gap * 1.2f;
            final float colW = (w - 2f * padX - dGap) / 2f;
            final float dRowH = btnH * 0.85f;
            if (fluteButtons) {  // SONGS below the two screens: the last pipe's button is where it was. The songs open above it.
                final float sy = Math.min(h - sH - gap, w * 1.5f + h * 0.08f);
                fluteSongsBtn.set(w - padX - sW, sy, w - padX, sy + sH);
                rowY = Math.min(rowY, sy - 3f * (dRowH + dGap) - dGap * 1.5f);
            }
            for (int i = 0; i < SONG_LABELS.length; i++) {
                final int col = i % 2, row = i / 2;
                final float x0 = padX + col * (colW + dGap);
                final float y0 = rowY + dGap * 1.5f + row * (dRowH + dGap);
                fluteSongRects[i].set(x0, y0, x0 + colW, y0 + dRowH);
            }
            final int col = SONG_LABELS.length % 2, row = SONG_LABELS.length / 2;
            final float ax0 = padX + col * (colW + dGap);
            final float ay0 = rowY + dGap * 1.5f + row * (dRowH + dGap);
            fluteAutoDuetBtn.set(ax0, ay0, ax0 + colW, ay0 + dRowH);
        }
    }

    private void drawFluteUi(Canvas canvas, int fullAlpha) {
        layoutFluteUi();
        final float stroke = Math.max(2f, Math.min(getWidth(), getHeight()) * 0.005f);
        final float sc = fluteSongsBtn.height() * 0.28f;
        fill.setColor(songDrawerOpen ? 0xE63B82F6 : 0xD81F2937);
        canvas.drawRoundRect(fluteSongsBtn, sc, sc, fill);
        edge.setColor(0xCCFFFFFF);
        edge.setStrokeWidth(stroke);
        canvas.drawRoundRect(fluteSongsBtn, sc, sc, edge);
        text.setColor(0xFFFFFFFF);
        text.setTextSize(fluteSongsBtn.height() * 0.42f);
        canvas.drawText(songDrawerOpen ? "CLOSE" : "SONGS", fluteSongsBtn.centerX(),
                fluteSongsBtn.centerY() + fluteSongsBtn.height() * 0.14f, text);
        if (songDrawerOpen) {
            for (int i = 0; i < SONG_LABELS.length; i++) {
                final RectF r = fluteSongRects[i];
                final float rc = r.height() * 0.24f;
                fill.setColor(0xE8111827);
                canvas.drawRoundRect(r, rc, rc, fill);
                edge.setColor(0xAA93C5FD);
                edge.setStrokeWidth(stroke);
                canvas.drawRoundRect(r, rc, rc, edge);
                text.setColor(0xFFF9FAFB);
                text.setTextSize(r.height() * 0.42f);
                canvas.drawText(SONG_LABELS[i], r.centerX(), r.centerY() + r.height() * 0.14f, text);
            }
            final float ac = fluteAutoDuetBtn.height() * 0.24f;
            fill.setColor(autoDuet ? 0xE8166534 : 0xE81F2937);
            canvas.drawRoundRect(fluteAutoDuetBtn, ac, ac, fill);
            edge.setColor(autoDuet ? 0xFF86EFAC : 0xAA9CA3AF);
            edge.setStrokeWidth(stroke);
            canvas.drawRoundRect(fluteAutoDuetBtn, ac, ac, edge);
            text.setColor(0xFFF9FAFB);
            text.setTextSize(fluteAutoDuetBtn.height() * 0.36f);
            canvas.drawText(autoDuet ? "Auto Duet: ON" : "Auto Duet: OFF", fluteAutoDuetBtn.centerX(),
                    fluteAutoDuetBtn.centerY() + fluteAutoDuetBtn.height() * 0.13f, text);
        }
    }

    private boolean fluteTouch(MotionEvent e, int action) {
        if (!fluteActive) {
            if (flutePipeDown >= 0) {
                flutePipeDown = -1;
                flutePipePointer = -1;
                NativeInput.nativeSetFlutePipe(-1);
            }
            return false;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP
                || action == MotionEvent.ACTION_CANCEL) {
            if (flutePipeDown >= 0 && (action == MotionEvent.ACTION_CANCEL
                    || e.getPointerId(e.getActionIndex()) == flutePipePointer)) {
                flutePipeDown = -1;
                flutePipePointer = -1;
                NativeInput.nativeSetFlutePipe(-1);
                invalidate();
                return true;
            }
            return false;
        }
        if (action != MotionEvent.ACTION_DOWN && action != MotionEvent.ACTION_POINTER_DOWN) return false;
        layoutFluteUi();
        final int idx = e.getActionIndex();
        final float x = e.getX(idx), y = e.getY(idx);
        if (fluteSongsBtn.contains(x, y)) {
            songDrawerOpen = !songDrawerOpen;
            performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
            invalidate();
            return true;
        }
        if (fluteButtons && !songDrawerOpen) {  // (a finger on a pipe's button plays that pipe; anywhere else is the game's)
            final int pipe = NativeInput.nativeFlutePipeAt(x, y);
            if (pipe >= 0) {
                flutePipeDown = pipe;
                flutePipePointer = e.getPointerId(idx);
                NativeInput.nativeSetFlutePipe(pipe);
                performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                return true;
            }
        }
        if (songDrawerOpen) {
            for (int i = 0; i < SONG_LABELS.length; i++) {
                if (fluteSongRects[i].contains(x, y)) {
                    NativeInput.nativePlayFluteSong(i);
                    songDrawerOpen = false;
                    performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    invalidate();
                    return true;
                }
            }
            if (fluteAutoDuetBtn.contains(x, y)) {
                setAutoDuet(!autoDuet);
                performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                invalidate();
                return true;
            }
        }
        return false;
    }

    private void drawToolbar(Canvas canvas) {
        final float h = getHeight(), bh = 0.085f * Math.min(h, getWidth()), gap = bh * 0.18f;
        text.setTextSize(bh * 0.4f);
        float total = 0;
        final float[] widths = new float[TOOLS.length];
        for (int i = 0; i < TOOLS.length; i++) {
            widths[i] = text.measureText(TOOLS[i]) + bh * 0.8f;
            total += widths[i] + (i > 0 ? gap : 0);
        }
        // In the middle of the screen, a little above centre (clear of the bars' controls).
        float x = (getWidth() - total) / 2f;
        final float y = h * 0.40f;
        for (int i = 0; i < TOOLS.length; i++) {
            final boolean needsSelection = i < 3;
            final boolean on = !needsSelection || (selected != null && (i != 2 || selected.tool != TOOL_MENU));
            toolRects[i].set(x, y, x + widths[i], y + bh);
            fill.setColor(on ? 0xE0303038 : 0x80303038);
            canvas.drawRoundRect(toolRects[i], bh * 0.25f, bh * 0.25f, fill);
            text.setColor(on ? 0xFFFFFFFF : 0x80FFFFFF);
            canvas.drawText(TOOLS[i], toolRects[i].centerX(), y + bh * 0.64f, text);
            x += widths[i] + gap;
        }
        text.setTextSize(bh * 0.34f);
        text.setColor(0xFFFFFFFF);
        canvas.drawText(selected == null ? "Tap a control to choose it, drag it to move it ("
                + (portrait() ? "portrait" : "landscape") + " layout)" : "Chosen: " + describe(selected)
                + (selected.hidden ? " (hidden)" : ""), getWidth() / 2f, y - gap * 1.5f, text);
    }

    private static String describe(Control c) {
        switch (c.id) {
            case "dpad": return "D-pad / stick";
            case "menu": return "menu button (always shown)";
            case "rotate": return "Rotate button";
            case "map": return "minimap";
            case "mapbutton": return "Minimap button";
            default: return c.label + " button";
        }
    }

    private boolean isHeld(Control c) {
        if (c.tool == TOOL_MIC) return micOn;
        if (c.tool == TOOL_MIC_SAMPLE) return micSampleOn;
        if (c.tool == TOOL_LID) return lidClosed;
        if (c.tool == TOOL_ZELDA) return zeldaHeld;
        if (c.tool == TOOL_TOP) return topShown;
        if (c.tool == TOOL_ROTATE) return portrait();
        if (c.tool == TOOL_MAP) return groupOn("map");  // (lit while the minimap is shown)
        for (int i = 0; i < fingers.size(); i++)
            if (fingers.valueAt(i) == c) return true;
        return false;
    }

    private void body(boolean pressed, int alpha) {
        fill.setColor(pressed ? 0xFFFFFFFF : 0xFF1A1A1A);
        fill.setAlpha(pressed ? alpha * 3 / 4 : alpha * 2 / 3);
        edge.setColor(0xFFFFFFFF);
        edge.setAlpha(alpha);
        edge.setStrokeWidth(unit() * 0.006f);
        text.setColor(pressed ? 0xFF000000 : 0xFFFFFFFF);
        text.setAlpha(alpha);
    }

    private void drawRound(Canvas canvas, Control c, boolean pressed, int alpha) {
        final float x = cx(c), y = cy(c), r = radius(c);
        body(pressed, alpha);
        canvas.drawCircle(x, y, r, fill);
        canvas.drawCircle(x, y, r, edge);
        final String label = c.tool == TOOL_ZELDA ? zeldaLabel() : c.label;
        text.setTextSize(r * (label.length() > 2 ? 0.55f : 1.0f));
        canvas.drawText(label, x, y - (text.descent() + text.ascent()) / 2, text);
    }

    // What the ZELDA button does now (pad_input.hpp zelda_hud): hand the stick back to Link, the pen drawing her path,
    // else Zelda's (the stick to her, the view, a path).
    private String zeldaLabel() {
        if (zeldaHud == 2) return "LINK";
        if (zeldaHud == 4) return "DRAW";
        return "ZELDA";
    }

    private void drawShoulder(Canvas canvas, Control c, boolean pressed, int alpha) {
        final float x = cx(c), y = cy(c), r = radius(c);
        body(pressed, alpha);
        final RectF box = new RectF(x - r * 1.8f, y - r, x + r * 1.8f, y + r);
        canvas.drawRoundRect(box, r, r, fill);
        canvas.drawRoundRect(box, r, r, edge);
        text.setTextSize(r * 1.0f);
        canvas.drawText(c.label, x, y - (text.descent() + text.ascent()) / 2, text);
    }

    // The stick: its round base, and the knob where the thumb holds it.
    private void drawStick(Canvas canvas, Control c, int alpha) {
        final boolean held = stick.held();
        if (!held && stickFloat && stickHide() && !isEditing()) return;
        final float x = held ? stick.centreX() : cx(c), y = held ? stick.centreY() : cy(c), r = radius(c);
        body(false, alpha);
        canvas.drawCircle(x, y, r, fill);
        canvas.drawCircle(x, y, r, edge);
        body(held, alpha);
        final float kr = r * 0.42f, kx = x + stick.x() * (r - kr), ky = y + stick.y() * (r - kr);
        canvas.drawCircle(kx, ky, kr, fill);
        canvas.drawCircle(kx, ky, kr, edge);
    }

    private void stickDown(int id, Control c, float x, float y) {
        stickPointer = id;
        stick.follow(stickFollow());
        stick.feel(STICK_DEAD[stickStep("stick_dead")], STICK_RUN[stickStep("stick_run")]);
        // (the knob's travel: the base's radius less the knob's, times the player's Push distance)
        stick.down(cx(c), cy(c), x, y, radius(c) * 0.58f * STICK_PUSH[stickStep("stick_push")], stickFloat, getWidth(), getHeight());
        NativeInput.nativeSetStick(stick.gameX(), stick.gameY());
    }

    private void drawDpad(Canvas canvas, Control c, int alpha) {
        final float x = cx(c), y = cy(c), r = radius(c), w = r * 0.36f;
        int held = 0;
        for (int i = 0; i < dpadBits.size(); i++) held |= dpadBits.valueAt(i);
        // The cross.
        body(false, alpha);
        path.reset();
        path.moveTo(x - w, y - r);
        path.lineTo(x + w, y - r);
        path.lineTo(x + w, y - w);
        path.lineTo(x + r, y - w);
        path.lineTo(x + r, y + w);
        path.lineTo(x + w, y + w);
        path.lineTo(x + w, y + r);
        path.lineTo(x - w, y + r);
        path.lineTo(x - w, y + w);
        path.lineTo(x - r, y + w);
        path.lineTo(x - r, y - w);
        path.lineTo(x - w, y - w);
        path.close();
        canvas.drawPath(path, fill);
        canvas.drawPath(path, edge);
        // The arms that are held.
        fill.setColor(0xFFFFFFFF);
        fill.setAlpha(alpha * 3 / 4);
        if ((held & NativeInput.UP) != 0) canvas.drawRect(x - w, y - r, x + w, y - w, fill);
        if ((held & NativeInput.DOWN) != 0) canvas.drawRect(x - w, y + w, x + w, y + r, fill);
        if ((held & NativeInput.LEFT) != 0) canvas.drawRect(x - r, y - w, x - w, y + w, fill);
        if ((held & NativeInput.RIGHT) != 0) canvas.drawRect(x + w, y - w, x + r, y + w, fill);
    }

    // ---- touch ------------------------------------------------------------------------------------------------------
    @Override
    public boolean onTouchEvent(MotionEvent e) {
        final int action = e.getActionMasked();
        if (areaEditing) return areaTouch(e, action);
        if (editing) return editTouch(e, action);
        if (fluteTouch(e, action)) return true;
        if (mapTouch(e, action)) {
            invalidate();
            return true;
        }
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                final int i = e.getActionIndex();
                if (action == MotionEvent.ACTION_DOWN && stick.held()) releaseStick();  // (the first finger: none is on it)
                if (hiddenForController && mode == 0) {  // a touch: the touch controls are back (Auto; the touch goes on)
                    hiddenForController = false;
                    invalidate();
                }
                Control c = controlAt(e.getX(i), e.getY(i));
                final boolean floated = c == null && (c = floatingStickAt(e.getX(i), e.getY(i))) != null;
                // Not on a control: the touch is the game's (the stylus), so this view does not take it. While a finger
                // holds a control Android sends the others here all the same, and this view passes them on.
                if (c == null) {
                    if (action == MotionEvent.ACTION_DOWN) return false;
                    toGame(e, i, MotionEvent.ACTION_DOWN);
                    return true;
                }
                press(e.getPointerId(i), c, e.getX(i), e.getY(i));
                tapUntil = floated ? e.getEventTime() + TAP_MS : stickPointer == e.getPointerId(i) ? 0 : tapUntil;
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    if (gameFingers.get(e.getPointerId(i)) != null) toGame(e, i, MotionEvent.ACTION_MOVE);
                    else move(e.getPointerId(i), e.getX(i), e.getY(i));
                }
                break;
            case MotionEvent.ACTION_POINTER_UP:
                lift(e, e.getActionIndex(), MotionEvent.ACTION_UP);
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                for (int i = 0; i < e.getPointerCount(); i++) lift(e, i, action);
                break;
            default: break;
        }
        send();
        invalidate();
        return true;
    }

    private void lift(MotionEvent e, int i, int action) {
        final int id = e.getPointerId(i);
        if (gameFingers.get(id) != null) {
            toGame(e, i, action);
            return;
        }
        final boolean tap = id == stickPointer && action == MotionEvent.ACTION_UP && e.getEventTime() <= tapUntil;
        release(id);
        if (tap) tapGame(e, i);
    }

    // A touch in the floating joystick's room let go at once, with no push: a tap on the game, as the stick took the
    // finger from it. The tap is held a few frames: the game looks at the touch screen once a frame.
    private static final int TAP_MS = 250, TAP_HELD_MS = 60, TAP_POINTER = 31;  // (31: Android's last pointer id)
    private static final float TAP_PUSH = 0.25f;  // (the games' own dead zone for the stick)
    private long tapUntil;
    private final Runnable tapUp = () -> liftGameFinger(TAP_POINTER);

    private void tapGame(MotionEvent e, int i) {
        if (gameView == null) return;
        removeCallbacks(tapUp);
        liftGameFinger(TAP_POINTER);
        gameDevice = e.getDeviceId();
        final MotionEvent.PointerProperties p = new MotionEvent.PointerProperties();
        final MotionEvent.PointerCoords at = new MotionEvent.PointerCoords();
        e.getPointerProperties(i, p);
        e.getPointerCoords(i, at);
        p.id = TAP_POINTER;
        gameFingers.put(TAP_POINTER, new float[] {at.x, at.y});
        sendToGame(MotionEvent.ACTION_DOWN, p, at, e.getEventTime(), e.getSource());
        postDelayed(tapUp, TAP_HELD_MS);
    }

    // ---- the stylus beside a held control ----------------------------------------------------------------------------
    // Finger `i` of this view's event to the game's surface, as an event of its own.
    private void toGame(MotionEvent e, int i, int action) {
        if (gameView == null) return;
        gameDevice = e.getDeviceId();
        final int id = e.getPointerId(i);
        final MotionEvent.PointerProperties p = new MotionEvent.PointerProperties();
        final MotionEvent.PointerCoords at = new MotionEvent.PointerCoords();
        e.getPointerProperties(i, p);
        e.getPointerCoords(i, at);
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_MOVE) gameFingers.put(id, new float[] {at.x, at.y});
        else gameFingers.remove(id);
        sendToGame(action, p, at, e.getEventTime(), e.getSource());
    }

    private void sendToGame(int action, MotionEvent.PointerProperties p, MotionEvent.PointerCoords at, long time, int source) {
        at.x += getLeft() - gameView.getLeft();
        at.y += getTop() - gameView.getTop();
        final MotionEvent m = MotionEvent.obtain(time, time, action, 1, new MotionEvent.PointerProperties[] {p},
                new MotionEvent.PointerCoords[] {at}, 0, 0, 1f, 1f, gameDevice, 0, source, 0);
        gameView.dispatchTouchEvent(m);
        m.recycle();
    }

    // Lifts the fingers passed on (the menu opens, the app loses focus): the game must not keep a stylus held down.
    private void liftGameFingers() {
        while (gameView != null && gameFingers.size() > 0) liftGameFinger(gameFingers.keyAt(0));
    }

    private void liftGameFinger(int id) {
        final float[] last = gameFingers.get(id);
        if (gameView == null || last == null) return;
        final MotionEvent.PointerProperties p = new MotionEvent.PointerProperties();
        p.id = id;
        p.toolType = MotionEvent.TOOL_TYPE_FINGER;
        final MotionEvent.PointerCoords at = new MotionEvent.PointerCoords();
        at.x = last[0];
        at.y = last[1];
        gameFingers.remove(id);
        sendToGame(MotionEvent.ACTION_UP, p, at, SystemClock.uptimeMillis(), InputDevice.SOURCE_TOUCHSCREEN);
    }

    // ---- the minimap's own gestures (not in the editor) -----------------------------------------------------------------
    // A tap swaps the screens, a drag moves it, a second finger pinches its size (MapTouch). Kept like the editor's moves
    // ("lay_land_map"). The other fingers go on holding the controls and the stylus meanwhile.
    private final MapTouch map = new MapTouch();
    private final Runnable mapLongPress = () -> {  // (held still: it is picked up, and the finger feels it)
        if (map.pickUp()) performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
    };

    private Control mapControl() {
        for (Control c : controls)
            if (c.kind == KIND_MAP) return c;
        return null;
    }

    // True: the finger that went down is the minimap's. (Its moves and lifts mean nothing to the controls, which hold
    // other fingers: those go on to them.)
    private boolean mapTouch(MotionEvent e, int action) {
        final Control m = mapControl();
        if (m == null) return false;
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_CANCEL || !visible(m)) dropMap();
        final int i = e.getActionIndex();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                final float x = e.getX(i), y = e.getY(i);
                final Control c = controlAt(x, y);
                if (map.held()) {
                    if (c != null && c != m && !map.near(x, y)) return false;  // (a control: walking goes on)
                    removeCallbacks(mapLongPress);
                    map.pinch(e.getPointerId(i), x, y);
                    return true;
                }
                if (c != m) return false;
                final RectF rr = mapRect(m);
                final float mapH = defaultMapHeight();
                map.down(e.getPointerId(i), x, y, rr.centerX(), rr.centerY(), rr.height() / mapH,
                        mapH * 4f / 3f, mapH, getWidth(), getHeight());
                postDelayed(mapLongPress, 400);
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                boolean moved = false;
                for (int k = 0; k < e.getPointerCount(); k++) moved |= map.move(e.getPointerId(k), e.getX(k), e.getY(k));
                if (moved) {
                    moveTo(m, map.centreX(), map.centreY());
                    m.mScale = map.scale();
                }
                return false;
            }
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_UP: {
                final MapTouch.Lift lift = map.up(e.getPointerId(i));
                if (!map.held()) removeCallbacks(mapLongPress);
                if (lift == MapTouch.Lift.SAVE) saveLayout();
                if (lift == MapTouch.Lift.SWAP) {
                    performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                    setScreen(otherScreen());
                }
                return false;
            }
            default: return false;
        }
    }

    // The minimap went away under the finger (a cutscene, the menu): let go, back where it was.
    private void dropMap() {
        removeCallbacks(mapLongPress);
        if (map.cancel()) loadLayout();
    }

    private void press(int id, Control c, float x, float y) {
        if (c.kind == KIND_DPAD && stickMode && stick.held()) return;  // (one thumb has it: another finger does nothing)
        performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        if (c.kind == KIND_TOOL) {
            switch (c.tool) {
                case TOOL_MENU: if (menu != null) menu.open(); return;
                case TOOL_MIC: micOn = true; fingers.put(id, c); NativeInput.nativeSetMic(true); return;
                case TOOL_MIC_SAMPLE: micSampleOn = true; fingers.put(id, c); NativeInput.nativeSetMicSample(true); return;
                case TOOL_LID:  // a tap closes and opens the DS; held, it stays shut until let go
                    lidClosed = true;
                    fingers.put(id, c);
                    NativeInput.nativePulseLid();
                    NativeInput.nativeSetLid(true);
                    return;
                case TOOL_TOP: setScreen(otherScreen()); return;
                case TOOL_ROTATE:
                    if (activity instanceof NtrGameActivity) ((NtrGameActivity) activity).setPortrait(!portrait());
                    return;
                case TOOL_MAP: setGroup("map", !groupOn("map")); return;
                case TOOL_ZELDA: zeldaHeld = true; fingers.put(id, c); NativeInput.nativeSetZeldaKey(true); return;
                default: return;
            }
        }
        fingers.put(id, c);
        if (c.kind == KIND_DPAD && stickMode) {
            stickDown(id, c, x, y);
        } else if (c.kind == KIND_DPAD) {
            dpadBits.put(id, dpadDirection(c, x, y));
        }
    }

    private void move(int id, float x, float y) {
        final Control c = fingers.get(id);
        if (c == null) return;
        if (c.kind == KIND_DPAD && stickMode) {
            if (id != stickPointer) return;
            stick.move(x, y);
            if (Math.hypot(stick.x(), stick.y()) > TAP_PUSH) tapUntil = 0;  // (pushed: not a tap)
            NativeInput.nativeSetStick(stick.gameX(), stick.gameY());
        } else if (c.kind == KIND_DPAD) {
            dpadBits.put(id, dpadDirection(c, x, y));
        } else if (c.kind == KIND_BUTTON) {
            // A finger sliding from one face button onto another presses the new one.
            final Control under = controlAt(x, y);
            if (under != null && under != c && under.kind == KIND_BUTTON) {
                fingers.put(id, under);
                performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            }
        }
    }

    private void release(int id) {
        final Control c = fingers.get(id);
        fingers.remove(id);
        dpadBits.remove(id);
        if (id == stickPointer) releaseStick();
        if (c != null && c.tool == TOOL_MIC) {
            micOn = false;
            NativeInput.nativeSetMic(false);
        }
        if (c != null && c.tool == TOOL_MIC_SAMPLE) {
            micSampleOn = false;
            NativeInput.nativeSetMicSample(false);
        }
        if (c != null && c.tool == TOOL_LID) {
            lidClosed = false;
            NativeInput.nativeSetLid(false);
        }
        if (c != null && c.tool == TOOL_ZELDA) {
            zeldaHeld = false;
            NativeInput.nativeSetZeldaKey(false);
        }
    }

    private void releaseStick() {
        stickPointer = -1;
        stick.up();
        NativeInput.nativeSetStick(0, 0);
    }

    private void send() {
        int bits = 0;
        for (int i = 0; i < fingers.size(); i++) bits |= fingers.valueAt(i).bits;  // (the D-pad's and stick's are 0)
        for (int i = 0; i < dpadBits.size(); i++) bits |= dpadBits.valueAt(i);
        if (bits != sentButtons) {
            sentButtons = bits;
            NativeInput.nativeSetButtons(bits);
        }
    }

    // ---- the layout editor -------------------------------------------------------------------------------------------
    /** The menu's "Move and resize controls". */
    void startEditing() { setEditing(true); }

    boolean isEditing() { return editing || areaEditing; }

    void stopEditing() {
        if (areaEditing) setAreaEditing(false);
        else setEditing(false);
    }

    private void setEditing(boolean on) {
        if (on) releaseAll();
        ensureLayout();
        editing = on;
        selected = null;
        dragPointer = -1;
        if (!on) saveLayout();
        invalidate();
    }

    // While editing, every touch is the editor's (none reaches the game).
    private boolean editTouch(MotionEvent e, int action) {
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                final int i = e.getActionIndex();
                editDown(e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) editMove(e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            case MotionEvent.ACTION_POINTER_UP:
                if (e.getPointerId(e.getActionIndex()) == dragPointer) dragPointer = -1;
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                dragPointer = -1;
                break;
            default: break;
        }
        invalidate();
        return true;
    }

    private void editDown(int id, float x, float y) {
        for (int i = 0; i < toolRects.length; i++)
            if (toolRects[i].contains(x, y)) {
                tool(i);
                return;
            }
        final Control c = controlAt(x, y);
        selected = c;
        if (c == null) return;
        performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        dragPointer = id;
        dragDx = cx(c) - x;
        dragDy = cy(c) - y;
    }

    private void editMove(int id, float x, float y) {
        if (id != dragPointer || selected == null) return;
        final float w = getWidth(), h = getHeight();
        final float px = Math.max(0, Math.min(w, x + dragDx)), py = Math.max(0, Math.min(h, y + dragDy));
        moveTo(selected, px, py);
    }

    // Places a control at (px, py), anchored to the nearer side so the layout keeps its place from the edges on
    // phones of another shape.
    private void moveTo(Control c, float px, float py) {
        final float w = getWidth(), h = Math.max(1f, getHeight());
        if (!c.moved) c.mScale = c.kind == KIND_MAP ? defaultMapRect().height() / defaultMapHeight() : 1f;
        c.moved = true;
        c.mSide = px < w / 2f ? LEFT : RIGHT;
        c.mx = (c.mSide == LEFT ? px : w - px) / h;
        c.my = py / h;
    }

    private void tool(int index) {
        switch (index) {
            case 0:  // Smaller
            case 1:  // Bigger
                if (selected == null) break;
                if (!selected.moved) moveTo(selected, cx(selected), cy(selected));
                selected.mScale = Math.max(0.5f, Math.min(2.5f, index == 0 ? selected.mScale / 1.12f : selected.mScale * 1.12f));
                break;
            case 2:  // Hide / show
                if (selected != null && selected.tool != TOOL_MENU) selected.hidden = !selected.hidden;
                break;
            case 3:  // Reset all (this orientation)
                for (Control c : controls) {
                    c.moved = false;
                    c.hidden = false;
                    c.mScale = 1f;
                }
                selected = null;
                break;
            case 4:  // Done
                setEditing(false);
                return;
            default: break;
        }
        performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
    }

    // ---- the floating joystick's area --------------------------------------------------------------------------------
    /** The menu's "Joystick area": its two edges over the running game, dragged into place. */
    void startAreaEditing() { setAreaEditing(true); }

    private void setAreaEditing(boolean on) {
        if (on) releaseAll();
        ensureLayout();
        areaEditing = on;
        areaPointer = -1;
        invalidate();
    }

    // Every touch is the editor's: a button's, or it takes the nearer edge along.
    private boolean areaTouch(MotionEvent e, int action) {
        final float w = Math.max(1f, getWidth());
        final int i = e.getActionIndex();
        if (action == MotionEvent.ACTION_DOWN) {
            for (int b = 0; b < areaToolRects.length; b++) {
                if (!areaToolRects[b].contains(e.getX(i), e.getY(i))) continue;
                performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                if (b == 0) {
                    area.reset();
                    saveArea();
                    invalidate();
                } else {
                    setAreaEditing(false);
                }
                return true;
            }
            final float x = e.getX(i) / w;
            areaPointer = e.getPointerId(i);
            areaEdge = area.edgeAt(x);
            areaDx = (areaEdge == StickArea.LEFT ? area.left() : area.right()) - x;
        } else if (action == MotionEvent.ACTION_MOVE) {
            for (int p = 0; p < e.getPointerCount(); p++)
                if (e.getPointerId(p) == areaPointer) area.drag(areaEdge, e.getX(p) / w + areaDx);
        } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL
                || (action == MotionEvent.ACTION_POINTER_UP && e.getPointerId(i) == areaPointer)) {
            if (areaPointer >= 0) saveArea();
            areaPointer = -1;
        }
        invalidate();
        return true;
    }

    private void saveArea() {
        final SharedPreferences.Editor ed = prefs.edit();
        final String key = "stick_area_" + orientation(), v = area.text();
        if (v == null) ed.remove(key);
        else ed.putString(key, v);
        ed.apply();
    }

    private void drawArea(Canvas canvas) {
        for (Control c : controls) if (c.kind == KIND_DPAD) suitArea(c);
        final float w = getWidth(), h = getHeight(), s = Math.min(w, h), top = stickAreaTop();
        fill.setColor(0x508AB4FF);
        canvas.drawRect(area.left() * w, top, area.right() * w, h, fill);
        // The edges, each with a grip for the thumb (kept whole at the window's edge).
        final float line = s * 0.006f, grip = s * 0.04f, gy = (top + h) / 2f;
        fill.setColor(0xFF8AB4FF);
        for (float at : new float[] {area.left() * w, area.right() * w}) {
            canvas.drawRect(at - line, top, at + line, h, fill);
            canvas.drawCircle(Math.max(grip, Math.min(w - grip, at)), gy, grip, fill);
        }
        // The words and the buttons, over the area's top.
        final float bh = 0.085f * s, gap = bh * 0.18f, bw = bh * 2.6f, y = h * (portrait() ? 0.12f : 0.13f);
        text.setColor(0xFFFFFFFF);
        text.setTextSize(bh * 0.34f);
        canvas.drawText("Drag the two edges. The joystick starts anywhere between them.", w / 2f, y - gap * 1.5f, text);
        text.setTextSize(bh * 0.4f);
        float x = (w - bw * AREA_TOOLS.length - gap * (AREA_TOOLS.length - 1)) / 2f;
        for (int i = 0; i < AREA_TOOLS.length; i++, x += bw + gap) {
            areaToolRects[i].set(x, y, x + bw, y + bh);
            fill.setColor(0xE0303038);
            canvas.drawRoundRect(areaToolRects[i], bh * 0.25f, bh * 0.25f, fill);
            canvas.drawText(AREA_TOOLS[i], areaToolRects[i].centerX(), y + bh * 0.64f, text);
        }
    }

    /** Lets go of everything (the app lost focus). */
    public void releaseAll() {
        dropMap();
        fingers.clear();
        dpadBits.clear();
        liftGameFingers();
        releaseStick();
        micOn = false;
        micSampleOn = false;
        lidClosed = false;
        NativeInput.nativeSetMic(false);
        NativeInput.nativeSetMicSample(false);
        NativeInput.nativeSetLid(false);
        zeldaHeld = false;
        NativeInput.nativeSetZeldaKey(false);
        songDrawerOpen = false;
        send();
        invalidate();
    }

    /** A controller's L3 (or the button made the screen swap's) tapped: the other screen, as the TOP button (landscape; portrait shows both). */
    public void swapScreens() {
        if (!portrait()) setScreen(otherScreen());
    }

    /** A controller's L3 held: the minimap on / off, as the MAP button and the menu's "Minimap". */
    public void toggleMinimap() {
        setGroup("map", !groupOn("map"));
    }

    /** The Controls setting: 0 Auto (the touch controls step aside while a controller is used), 1 Controller (always
     *  hidden: the menu is Select + Start), 2 Touch (always shown). */
    private int mode;

    public void setMode(int m) {
        mode = m;
        hiddenForController = m == 1;
        if (m == 1) releaseAll();
        invalidate();
    }

    /** The last controller went away (Auto): the touch controls come back. */
    public void controllerGone() {
        if (mode != 0 || !hiddenForController) return;
        hiddenForController = false;
        invalidate();
    }

    /** A controller is in use: the touch controls step aside, all of them (the menu is Select + Start then), until
     *  the screen is touched or the controller goes away (Auto only). */
    public void hideForController() {
        if (hiddenForController || mode == 2) return;
        hiddenForController = true;
        releaseAll();
        invalidate();
    }
}
