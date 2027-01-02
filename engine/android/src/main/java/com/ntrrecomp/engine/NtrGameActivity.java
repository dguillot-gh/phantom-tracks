package com.ntrrecomp.engine;

import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.hardware.input.InputManager;
import android.os.Build;
import android.os.Bundle;
import android.view.Choreographer;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

import java.io.File;

/**
 * The game: SDL runs the program (libmain.so, frontend/src/main.cpp) and the DS controls (DsPad) sit on top.
 * It runs in its own process (":game" in the manifest): SDL's native side starts once per process, so quitting ends
 * the process and the next Play starts a fresh one.
 */
public class NtrGameActivity extends SDLActivity {
    private GameConfig cfg;
    private DsPad pad;
    private GameMenu menu;
    private FpsBadge fps;
    private DualDisplay dual;  // one DS screen on a second display (dual-screen handhelds)

    private GameConfig config() {
        if (cfg == null) {
            final String gid = getIntent() != null ? getIntent().getStringExtra(EXTRA_GAME_ID) : null;
            cfg = GameRegistry.of(this).byId(gid);
        }
        return cfg;
    }

    /** The second display (the menu's setting). */
    DualDisplay dualDisplay() { return dual; }

    @Override
    protected String[] getLibraries() {
        // SDL3 is linked into libmain.so / libph_main.so / libst_main.so; the game module is loaded by main.
        return new String[] {config().mainLibName};
    }

    /** Where the player puts music files for a game: Android/data/<app>/files/my-music/<ph or st>, open to a PC over USB. */
    private File musicFolder(GameConfig c) {
        final File shared = getExternalFilesDir("my-music");
        if (shared == null) return null;
        final File folder = new File(shared, c.boatControls ? "ph" : "st");
        folder.mkdirs();
        return folder;
    }

    @Override
    protected String[] getArguments() {
        final GameConfig c = config();
        final File files = GameRegistry.filesDir(this, c);
        final SharedPreferences prefs = getSharedPreferences(c.prefsName, MODE_PRIVATE);
        // Android offers Software or OpenGL ("gpu"). The old "compute" preference is ignored: Compute is for
        // developers only (--renderer compute on PC). A run whose OpenGL could not start leaves renderer_fallback in
        // the files dir (main.cpp): remember Software, so later launches do not retry and fail every time.
        final File fallback = new File(files, "renderer_fallback");
        if (fallback.isFile()) {
            prefs.edit().putBoolean("gpu", false).apply();
            fallback.delete();
        }
        final boolean hardware = prefs.getBoolean("gpu", c.gpuDefault);
        final java.util.ArrayList<String> args = new java.util.ArrayList<>(java.util.Arrays.asList(
                new File(files, c.romRelPath).getAbsolutePath(),
                "--save-file", new File(files, c.saveRelPath).getAbsolutePath(),
                "--data-dir", files.getAbsolutePath(),
                "--renderer", hardware ? "opengl" : "software",
                "--scale", String.valueOf(hardware ? Math.min(4, prefs.getInt("scale", 2)) : 1)));
        if (getIntent() != null && getIntent().getBooleanExtra(EXTRA_CONTINUE, false)) args.add("--continue");
        // Migrate (NtrLauncherActivity): a state made with another ROM, opened with that ROM and its own build.
        final int migrateSlot = getIntent() != null ? getIntent().getIntExtra(EXTRA_MIGRATE_SLOT, 0) : 0;
        if (migrateSlot > 0) {
            args.set(0, getIntent().getStringExtra(EXTRA_MIGRATE_ROM));
            args.addAll(java.util.Arrays.asList("--module", Migrate.module(files, c).getAbsolutePath(),
                    "--start-slot", String.valueOf(migrateSlot)));
        } else {
            final File mod = new File(files, "game/" + c.moduleLibName);
            if (mod.isFile()) {
                args.add("--module");
                args.add(mod.getAbsolutePath());
            }
        }
        if (getIntent() != null && getIntent().getBooleanExtra("fps_probe", false)) args.add("--fps-probe");
        // Benchmark (adb: am start ... --ez unpaced true --ei exit_after 1320): as fast as it goes, then quit; the
        // log says how long the frames took ("bench:").
        if (getIntent() != null && getIntent().getBooleanExtra("unpaced", false)) args.add("--unpaced");
        // Developer only, hidden (no setting in the app): adb am start ... --ez dev true (the test state library,
        // where the menu has it) and --es load_state <name in teststates/ or a path> (start from that state).
        if (getIntent() != null && (getIntent().getBooleanExtra("dev", false) || prefs.getBoolean("dev", false)
                || getIntent().getStringExtra("load_state") != null)) args.add("--dev");
        if (getIntent() != null && getIntent().getStringExtra("load_state") != null) {
            args.add("--load-state");
            args.add(getIntent().getStringExtra("load_state"));
        }
        if (getIntent() != null && getIntent().getIntExtra("exit_after", 0) > 0) {
            args.add("--exit-after-frames");
            args.add(String.valueOf(getIntent().getIntExtra("exit_after", 0)));
        }
        if (hardware && prefs.getBoolean("wide", false)) args.add("--wide");
        // A test, off by default (adb: am start ... --ez join_screens true): two-screen 3D shown joined.
        if (getIntent() != null && getIntent().getBooleanExtra("join_screens", false)) args.add("--join-screens");
        if (hardware && prefs.getInt("wide_mode", 1) == 2) args.add("--wide21");
        if (hardware && prefs.getInt("wide_mode", 1) == 3) args.add("--wide1610");
        final int texFilter = ScopedPrefs.getTexFilter(prefs);
        args.add("--textures");
        args.add(ScopedPrefs.TEX_FILTER_ARGS[texFilter]);
        final int linkClothes = ScopedPrefs.getLinkClothes(prefs, c.trainControls);
        args.add("--link-clothes");
        args.add(ScopedPrefs.LINK_CLOTHES_ARGS[linkClothes]);
        args.add("--screen-filter");
        args.add(ScopedPrefs.SCREEN_FILTER_ARGS[ScopedPrefs.getScreenFilter(prefs)]);
        args.add("--filter-strength");
        args.add(String.valueOf(ScopedPrefs.getFilterStrength(prefs)));
        args.add("--upscaler");
        args.add(ScopedPrefs.UPSCALER_ARGS[ScopedPrefs.getUpscaler(prefs)]);
        args.add("--upscaler-sharpness");
        args.add(String.valueOf(ScopedPrefs.getUpscalerSharpness(prefs)));
        args.add("--volume");
        args.add(String.valueOf(ScopedPrefs.getMasterVolume(prefs)));
        for (int i = 0; i < ScopedPrefs.MIX_KEYS.length; i++) {
            args.add(ScopedPrefs.MIX_ARGS[i]);
            args.add(String.valueOf(ScopedPrefs.getVolume(prefs, ScopedPrefs.MIX_KEYS[i])));
        }
        args.add("--audio-mode");
        args.add(String.valueOf(ScopedPrefs.getAudioMode(prefs)));
        args.add("--audio-rate");
        args.add(ScopedPrefs.getAudioQuality(prefs) == 1 ? "96000" : "48000");
        args.add("--music");
        args.add(String.valueOf(ScopedPrefs.getMusic(prefs)));
        final File music = musicFolder(c);
        if (music != null) args.addAll(java.util.Arrays.asList("--music-dir", music.getAbsolutePath()));
        args.add("--fixes");
        args.add(String.valueOf(Math.max(0, Math.min(3, prefs.getInt("fixes", 0)))));
        args.add("--language");
        args.add(prefs.getString("language", "auto"));
        if (prefs.getBoolean("hd_text", false)) args.add("--hd-text");
        final int frameRate = ScopedPrefs.getFrameRate(prefs);
        if (frameRate > 0) {
            args.add("--frame-rate");
            args.add(ScopedPrefs.FRAME_RATE_ARGS[frameRate]);
        }
        if (prefs.getBoolean("smooth_cuts", false)) args.add("--smooth-cuts");
        final int cinemaBars = ScopedPrefs.getCinemaBars(prefs);
        final int cinemaDof = ScopedPrefs.getCinemaDof(prefs);
        if (cinemaBars > 0 || cinemaDof > 0) {
            args.add("--cinema");
            args.add(cinemaBars + ":" + cinemaDof);
        }
        if (ScopedPrefs.getRtLight(prefs)) {
            args.add("--lighting");
        }
        final int contactShadows = ScopedPrefs.getContactShadows(prefs);
        if (contactShadows > 0) {
            args.add("--contact-shadows");
            args.add(String.valueOf(contactShadows));
        }
        final int glowMode = ScopedPrefs.getGlow(prefs);
        if (glowMode > 0) {
            args.add("--glow");
            args.add(String.valueOf(glowMode));
        }
        // Developer option (the launcher's Settings, Developer): the frame timing log in log.txt too (perf_log.hpp).
        if (prefs.getBoolean("perf_log", false)) args.add("--perf-log");
        return args.toArray(new String[0]);
    }

    /** Intent extra: which registered game to launch in suite builds. */
    static final String EXTRA_GAME_ID = "game_id";
    /** Intent extra: start from the resume state (the start screen's Continue). */
    static final String EXTRA_CONTINUE = "continue";
    /** Intent extras: Migrate (the slot made with another ROM, and that ROM). */
    static final String EXTRA_MIGRATE_SLOT = "migrate_slot", EXTRA_MIGRATE_ROM = "migrate_rom";

    /** The FPS counter on or off (the menu's switch). */
    void setFpsShown(boolean on) { if (fps != null) fps.setShown(on); }

    /** Portrait: the phone held upright with both screens stacked (the Rotate button and the menu's switch). */
    boolean portrait() { return getSharedPreferences(config().prefsName, MODE_PRIVATE).getBoolean("portrait", false); }

    void setPortrait(boolean on) {
        getSharedPreferences(config().prefsName, MODE_PRIVATE).edit().putBoolean("portrait", on).apply();
        applyOrientation();
        if (pad == null) return;
        // (and back: the layout picked in the menu, not the plain touch screen)
        final int picked = getSharedPreferences(config().prefsName, MODE_PRIVATE).getInt("screen", NativeInput.SCREEN_TOUCH);
        pad.setScreen(on ? NativeInput.SCREEN_BOTH
                         : Math.max(NativeInput.SCREEN_TOUCH, Math.min(NativeInput.SCREEN_AUTO, picked)));
    }

    private void applyOrientation() {
        setRequestedOrientation(portrait() ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
                                           : ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    /** SDL sets the orientation from the window it makes (landscape): ours is the player's choice instead. */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        runOnUiThread(this::applyOrientation);
    }

    /** The display rate the 3D frame rate setting asks for: 120, 144, 165 or 240 Hz (frame_rate 2..5), else 0. */
    static final int[] DISPLAY_HZ = {0, 0, 120, 144, 165, 240};

    /** Ask for a display mode that suits the game while it is on screen. With the 3D frame rate at 120 to 240 (the
     *  game draws a picture for each of the display's frames, render_between) the mode of that rate, else the fastest
     *  one below it. Otherwise, and when no mode is fast enough, a whole multiple of 60 Hz: the DS runs at ~60 fps; on
     *  a 90 Hz panel (adaptive phones go there while the screen is touched) a 60 fps game judders. The highest
     *  multiple of 60 is preferred (120 Hz: every frame shows for exactly two refreshes, and a frame that runs late
     *  waits only 8.3 ms, where a plain 60 Hz mode makes it wait a whole 16.7 ms); without one, the mode closest to
     *  60 Hz. Same resolution as the current mode; Android switches back when the game leaves the screen. */
    void preferDisplayRate(int frameRate) {
        if (Build.VERSION.SDK_INT < 23) return;
        final int want = DISPLAY_HZ[Math.max(0, Math.min(5, frameRate))];
        android.view.Display display = getWindowManager().getDefaultDisplay();
        android.view.Display.Mode current = display.getMode(), best = null, closest = null, fast = null;
        for (android.view.Display.Mode m : display.getSupportedModes()) {
            if (m.getPhysicalWidth() != current.getPhysicalWidth() || m.getPhysicalHeight() != current.getPhysicalHeight()) continue;
            float hz = m.getRefreshRate(), multiple = hz / 60f;
            boolean of60 = multiple >= 0.99f && Math.abs(multiple - Math.round(multiple)) < 0.01f;
            if (of60 && (best == null || hz > best.getRefreshRate())) best = m;
            if (closest == null || Math.abs(hz - 60f) < Math.abs(closest.getRefreshRate() - 60f)) closest = m;
            if (want > 0 && hz > 100f && hz <= want + 1f && (fast == null || hz > fast.getRefreshRate())) fast = m;
        }
        if (fast != null) best = fast;
        if (best == null) best = closest;
        if (best == null) return;
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        lp.preferredDisplayModeId = best.getModeId();
        getWindow().setAttributes(lp);
    }

    @Override
    protected void onCreate(Bundle state) {
        final GameConfig c = config();
        setRequestedOrientation(portrait() ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
                                           : ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        preferDisplayRate(ScopedPrefs.getFrameRate(getSharedPreferences(c.prefsName, MODE_PRIVATE)));
        if (Build.VERSION.SDK_INT >= 28) {
            getWindow().getAttributes().layoutInDisplayCutoutMode =
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        }
        super.onCreate(state);
        if (mLayout == null) return;  // SDL could not start (it is finishing)
        if (!new File(GameRegistry.filesDir(this, c), c.romRelPath).isFile()) {  // reached without a ROM: back to the launcher
            finish();
            return;
        }
        pad = new DsPad(this, c);
        pad.setGameView(mSurface);
        mLayout.addView(pad, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        final SharedPreferences prefs = getSharedPreferences(c.prefsName, MODE_PRIVATE);
        // The FPS counter, over the controls: a finger drags it anywhere.
        fps = new FpsBadge(this, prefs);
        mLayout.addView(fps, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        mLayout.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> fps.place());
        menu = new GameMenu(this, pad, prefs, c);
        pad.setMenu(menu);
        // The display choices kept from last time.
        NativeInput.nativeSetSmooth(prefs.getBoolean("smooth", false));
        NativeInput.nativeSetStretch(prefs.getBoolean("stretch", false));
        NativeInput.nativeSetDualBoss(DualDisplay.bossOnePicture(prefs));
        NativeInput.nativeSetHdText(prefs.getBoolean("hd_text", false));
        NativeInput.nativeSetSubtitles(prefs.getBoolean("subtitles", false));
        NativeInput.nativeSetMinimap(prefs.getBoolean("show_map", true));
        NativeInput.nativeSetMinimapHints(prefs.getBoolean("minimap_hints", true));
        NativeInput.nativeSetVehicleHints(prefs.getBoolean("vehicle_hints", true));
        NativeInput.nativeSetTrophyPopups(prefs.getBoolean("trophy_popups", true));
        NativeInput.nativeSetOneCamera(false, prefs.getBoolean("one_camera", false));
        NativeInput.nativeSetOneCamera(true, prefs.getBoolean("single_one_camera", true));
        NativeInput.nativeSetPadPlay(prefs.getBoolean("pad_play", true));
        if (c.trainControls) GameMenu.sendTrainOptions(prefs);
        if (c.trainControls) NativeInput.nativeSetTrainSpeed(prefs.getInt("train_speed", 0));
        if (c.trainControls) NativeInput.nativeSetZeldaMove(prefs.getInt("zelda_move", 0));  // (Phantom Zelda)
        if (c.trainControls) NativeInput.nativeSetLinkOutfit(ScopedPrefs.getLinkOutfit(prefs));  // (Link's outfit)
        else if (c.boatControls) GameMenu.sendShipOptions(prefs);
        pad.sendVehicleOverlay();
        // The Controls setting, and the touch controls back when the last controller goes away (Auto).
        NativeInput.nativeSetPadMode(prefs.getInt("pad_mode", 0));
        pad.setMode(prefs.getInt("pad_mode", 0));
        NativeInput.nativeSetAimMode(prefs.getInt("aim_mode", 0));
        NativeInput.nativeSetAimSpeed(prefs.getInt("aim_speed", 2));
        NativeInput.nativeSetItemHold(prefs.getInt("item_hold", 0));
        NativeInput.nativeSetBombchuMode(prefs.getInt("bombchu_mode", 0));
        NativeInput.nativeSetTextSpeed(prefs.getInt("text_speed", 0));
        NativeInput.nativeSetDizziness(prefs.getBoolean("dizziness", true));
        NativeInput.nativeSetHeroMode(prefs.getBoolean("hero_mode", false));
        NativeInput.nativeSetCannonAssist(prefs.getBoolean("cannon_assist", false));
        NativeInput.nativeSetLockOn(prefs.getBoolean("lock_on", false));
        NativeInput.nativeSetQuickCycle(prefs.getBoolean("quick_cycle", true));
        NativeInput.nativeSetPointerSpeed(prefs.getInt("pointer_speed", 1));
        NativeInput.nativeSetVirtualStylus(prefs.getInt("virtual_stylus", 1));
        NativeInput.nativeSetChoiceSelect(prefs.getBoolean("choice_select", true));
        {
            final String lang = prefs.getString("language", "auto");
            NativeInput.nativeSetUiSpanish("es".equals(lang)
                    || ("auto".equals(lang) && "es".equals(java.util.Locale.getDefault().getLanguage())));
        }
        NativeInput.nativeSetStartHold(prefs.getBoolean("start_hold", false));
        NativeInput.nativeSetClock(prefs.getInt("clock", -1), prefs.getInt("clock_days", 0));
        if (c.trainControls) NativeInput.nativeSetFluteAutoDuet(pad.autoDuet());
        if (c.trainControls) NativeInput.nativeSetFluteAutoBlow(pad.autoBlow());
        if (c.trainControls) NativeInput.nativeSetFluteButtons(pad.fluteButtons());
        final InputManager inputs = (InputManager) getSystemService(INPUT_SERVICE);
        if (inputs != null) inputs.registerInputDeviceListener(new InputManager.InputDeviceListener() {
            @Override public void onInputDeviceAdded(int id) { }
            @Override public void onInputDeviceChanged(int id) { }
            @Override public void onInputDeviceRemoved(int id) {
                if (pad != null && !controllerConnected()) pad.controllerGone();
            }
        }, null);
        NativeInput.nativeSetPadMap(PadMap.parse(prefs.getString(PadMap.PREF, null)).toString());
        for (int set : new int[] {VehicleMap.TRAIN, VehicleMap.BOAT, VehicleMap.SALVAGE})
            if (set == VehicleMap.TRAIN ? c.trainControls : c.boatControls)
                NativeInput.nativeSetVehicleMap(set, VehicleMap.parse(set, prefs.getString(VehicleMap.pref(set), null)).toString());
        if (prefs.contains("key_map")) {
            NativeInput.nativeSetKeyMap(prefs.getString("key_map", ""));
        }
        NativeInput.nativeSetTextures(ScopedPrefs.getTexFilter(prefs));
        NativeInput.nativeSetLinkClothes(ScopedPrefs.getLinkClothes(prefs, c.trainControls));
        NativeInput.nativeSetScreenFilter(ScopedPrefs.getScreenFilter(prefs), ScopedPrefs.getFilterStrength(prefs));
        NativeInput.nativeSetUpscaler(ScopedPrefs.getUpscaler(prefs), ScopedPrefs.getUpscalerSharpness(prefs));
        NativeInput.nativeSetMasterVolume(ScopedPrefs.getMasterVolume(prefs));
        ScopedPrefs.sendMixVolumes(prefs);
        NativeInput.nativeSetEnhancedAudio(ScopedPrefs.getAudioMode(prefs), ScopedPrefs.getAudioQuality(prefs));
        NativeInput.nativeSetMusic(ScopedPrefs.getMusic(prefs));
        NativeInput.nativeSetFrameRate(ScopedPrefs.getFrameRate(prefs));
        NativeInput.nativeSetAutosave(prefs.getInt("autosave", MenuRows.AUTOSAVE_DEFAULT));
        NativeInput.nativeSetSmoothCuts(prefs.getBoolean("smooth_cuts", false));
        NativeInput.nativeSetCinema(ScopedPrefs.getCinemaBars(prefs), ScopedPrefs.getCinemaDof(prefs));
        NativeInput.nativeSetLighting(ScopedPrefs.getRtLight(prefs));
        NativeInput.nativeSetContactShadows(ScopedPrefs.getContactShadows(prefs));
        NativeInput.nativeSetGlow(ScopedPrefs.getGlow(prefs));
        if (c.boatControls) {
            NativeInput.nativeSetSailSpeed(prefs.getInt("sail_speed", 0));
            NativeInput.nativeSetSeaCamInvert(prefs.getBoolean("sea_cam_invert", false));
            NativeInput.nativeSetFishingAssist(prefs.getBoolean("fishing_assist", false));
            NativeInput.nativeSetAutoHourglass(prefs.getBoolean("auto_hourglass", false));
            NativeInput.nativeSetAutoPuzzles(prefs.getBoolean("auto_puzzles", MenuRows.AUTO_PUZZLES_DEFAULT));
            NativeInput.nativeSetGoronDirect(prefs.getBoolean("goron_direct", false));
            NativeInput.nativeSetFreeSailing(prefs.getBoolean("free_sailing", true));
            NativeInput.nativeSetSailingCalls(prefs.getBoolean("sailing_calls", false));
            NativeInput.nativeSetRumble(prefs.getBoolean("rumble", false));
        }
        NativeInput.nativeSetAdventureMenu(prefs.getBoolean("adventure_menu", true));  // (both games)
        NativeInput.nativeSetFreeCam(prefs.getBoolean("free_cam", false));  // (both games)
        NativeInput.nativeSetActionPrompt(prefs.getBoolean("action_prompt", false));  // (both games)
        NativeInput.nativeSetPromptStyle(ScopedPrefs.getPromptStyle(prefs));  // (both games)
        NativeInput.nativeSetButtonText(prefs.getBoolean("button_text", false));  // (both games)
        NativeInput.nativeSetButtonIcons(prefs.getBoolean("button_icons", true));  // (both games)
        NativeInput.nativeSetFixes(Math.max(0, Math.min(3, prefs.getInt("fixes", 0))));
        NativeInput.nativeSetFps(false);  // (the phone's counter is the FpsBadge, not drawn in the picture)
        setFpsShown(prefs.getBoolean("fps", false));
        NativeInput.nativeSetStickMode(pad.stickMode());
        final int wideMode = prefs.getBoolean("wide", false) && prefs.getBoolean("gpu", c.gpuDefault)
                ? Math.max(1, Math.min(3, prefs.getInt("wide_mode", 1))) : 0;
        pad.setWide(wideMode);
        NativeInput.nativeSetWide(wideMode);
        if (portrait()) pad.setScreen(NativeInput.SCREEN_BOTH);
        // (The Single layout is kept from last time, as a way to play; the others start on the touch screen.)
        else if (prefs.getInt("screen", 0) == NativeInput.SCREEN_SINGLE) pad.setScreen(NativeInput.SCREEN_SINGLE);
        else if (prefs.getInt("screen", 0) == NativeInput.SCREEN_AUTO) pad.setScreen(NativeInput.SCREEN_AUTO);
        dual = new DualDisplay(this, prefs);
        clearBarBackgrounds();
        hideSystemBars();
        final View decor = getWindow().getDecorView();
        decor.postDelayed(this::hideSystemBars, 500);
        decor.postDelayed(this::hideSystemBars, 1500);
        for (int ms : new int[] {2000, 4000, 7000}) decor.postDelayed(this::rehideIfCovered, ms);
        screenLog("start");
        decor.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
            if (r - l != or - ol || b - t != ob - ot) screenLog("layout");
        });
        if (mSurface != null) {
            mSurface.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
                if (r - l != or - ol || b - t != ob - ot) screenLog("surface");
            });
        }
        if (Build.VERSION.SDK_INT >= 30) {
            decor.setOnApplyWindowInsetsListener((v, insets) -> {
                screenLog("insets");
                if (hasWindowFocus() && insets.isVisible(WindowInsets.Type.navigationBars())) {
                    v.removeCallbacks(rehide);
                    v.postDelayed(rehide, 2500);
                }
                return v.onApplyWindowInsets(insets);
            });
        }
    }

    private final Runnable rehide = this::hideSystemBars;

    /* What the screen did (for "Report a bug" from the game's menu): the display, the window, SDL's surface and the
     * system bars, at start and on every change. Kept in this process (the game's) only. */
    private static final StringBuilder SCREEN_LOG = new StringBuilder();
    private static final long T0 = android.os.SystemClock.uptimeMillis();

    static synchronized String screenLog() { return SCREEN_LOG.toString(); }

    @SuppressWarnings("deprecation")
    private void screenLog(String why) {
        final StringBuilder l = new StringBuilder();
        l.append(String.format(java.util.Locale.US, "%6.1f s %-8s", (android.os.SystemClock.uptimeMillis() - T0) / 1000.0, why));
        final android.util.DisplayMetrics real = new android.util.DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(real);
        l.append(" display ").append(real.widthPixels).append('x').append(real.heightPixels);
        final View decor = getWindow().getDecorView();
        l.append(", window ").append(decor.getWidth()).append('x').append(decor.getHeight());
        if (Build.VERSION.SDK_INT >= 30) {
            final android.graphics.Rect b = getWindowManager().getCurrentWindowMetrics().getBounds();
            l.append(" at ").append(b.toShortString());
        }
        if (mSurface != null) l.append(", surface ").append(mSurface.getWidth()).append('x').append(mSurface.getHeight());
        if (Build.VERSION.SDK_INT >= 30) {
            final WindowInsets in = decor.getRootWindowInsets();
            if (in != null) {
                l.append(", nav ").append(in.isVisible(WindowInsets.Type.navigationBars()) ? "shown " : "hidden ")
                        .append(in.getInsets(WindowInsets.Type.navigationBars()))
                        .append(", status ").append(in.isVisible(WindowInsets.Type.statusBars()) ? "shown" : "hidden")
                        .append(", taskbar-ish ").append(in.getInsets(WindowInsets.Type.tappableElement()));
            }
        }
        l.append(", ui flags 0x").append(Integer.toHexString(decor.getSystemUiVisibility()))
                .append(", window flags 0x").append(Integer.toHexString(getWindow().getAttributes().flags));
        if (isInMultiWindowMode()) l.append(", multi-window");
        if (hasWindowFocus()) l.append(", focused");
        synchronized (NtrGameActivity.class) {
            if (SCREEN_LOG.length() < 24 * 1024) SCREEN_LOG.append(l).append("\n");
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        hideSystemBars();
    }

    @Override
    protected void onStart() {
        super.onStart();
        if (dual != null) dual.start();
        Choreographer.getInstance().postFrameCallback(refresh);
    }

    /** The panel's real refresh, measured over half a second at a time: the game keeps in step with it (panel_clock.hpp). */
    private final Choreographer.FrameCallback refresh = new Choreographer.FrameCallback() {
        private long first, last, total;
        private int count;
        private double period;
        private float rate;

        @Override
        public void doFrame(long t) {
            final float now = getWindowManager().getDefaultDisplay().getRefreshRate();
            if (Math.abs(now - rate) > 1f) { rate = now; period = 0; last = 0; }  // (another display mode)
            final long gap = t - last;
            if (last == 0 || gap > 3_000_000_000L) {
                first = last = t;
                count = 0;
            } else {
                // (a callback can miss refreshes: count them)
                final int n = Math.max(1, (int) Math.round(gap / 1e9 / (period > 0 ? period : 1.0 / rate)));
                count += n;
                total += n;
                last = t;
                if (count >= 60 && total % 2 == 0) {  // (always an even refresh: a 60 Hz second display goes by twos)
                    final double one = (last - first) / 1e9 / count;
                    period = period > 0 && Math.abs(one / period - 1) < 0.01 ? period + (one - period) * 0.2 : one;
                    if (!mBrokenLibraries) NativeInput.nativeRefresh(last, period);
                    first = last;
                    count = 0;
                }
            }
            // Once the period is known, a callback every 16 refreshes or so tells as much as one at each: those between
            // are counted from the time gone by (above). Not further apart: the count must come out right even with a
            // period 3% off (at 62 refreshes, 0.8% was enough for one too many, and the wrong period then kept itself).
            // Each callback wakes this thread and asks the system for a vsync: at every one, about 4% of the game's CPU.
            if (period > 0 && count < 60) Choreographer.getInstance().postFrameCallbackDelayed(this, 125);
            else Choreographer.getInstance().postFrameCallback(this);
        }
    };

    @Override
    protected void onStop() {
        if (isFinishing()) NativeInput.nativeCancelMusicBuild();
        Choreographer.getInstance().removeFrameCallback(refresh);
        if (dual != null) dual.stop();  // (before SDL lets its own surface go)
        super.onStop();
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        screenLog(focused ? "focus" : "unfocus");
        if (focused) hideSystemBars();
        else if (pad != null) pad.releaseAll();
    }

    /* If a system bar does stay up, the picture shows through it: not a black strip over the bottom of the game. */
    @SuppressWarnings("deprecation")
    private void clearBarBackgrounds() {
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS);
        getWindow().setStatusBarColor(android.graphics.Color.TRANSPARENT);
        getWindow().setNavigationBarColor(android.graphics.Color.TRANSPARENT);
        if (Build.VERSION.SDK_INT >= 29) {
            getWindow().setStatusBarContrastEnforced(false);
            getWindow().setNavigationBarContrastEnforced(false);
        }
    }

    /* True while a system bar, or a window or surface smaller than the screen, still takes part of it. */
    @SuppressWarnings("deprecation")
    private boolean barsCover() {
        final android.util.DisplayMetrics real = new android.util.DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(real);
        final View decor = getWindow().getDecorView();
        if (decor.getHeight() > 0 && (decor.getWidth() < real.widthPixels || decor.getHeight() < real.heightPixels))
            return true;
        if (mSurface != null && mSurface.getHeight() > 0
                && (mSurface.getWidth() < real.widthPixels || mSurface.getHeight() < real.heightPixels))
            return true;
        if (Build.VERSION.SDK_INT >= 30) {
            final WindowInsets in = decor.getRootWindowInsets();
            return in != null && in.isVisible(WindowInsets.Type.navigationBars());
        }
        return false;
    }

    /* The bars shown and hidden again (what turning the screen does) while one still covers part of the screen. */
    @SuppressWarnings("deprecation")
    private void rehideIfCovered() {
        if (isFinishing() || !hasWindowFocus() || isInMultiWindowMode() || !barsCover()) return;
        screenLog("covered");
        android.util.Log.i(config().logTagGame, "screen: still covered after the start: showing and hiding the bars again");
        if (Build.VERSION.SDK_INT >= 30) {
            final WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) c.show(WindowInsets.Type.systemBars());
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
        getWindow().getDecorView().postDelayed(this::hideSystemBars, 150);
    }

    @SuppressWarnings("deprecation")
    private void hideSystemBars() {
        if (Build.VERSION.SDK_INT >= 30) {
            // The Android 11+ way: the old flags below alone don't always hide a large-screen taskbar.
            getWindow().setDecorFitsSystemWindows(false);
            final WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                c.hide(WindowInsets.Type.systemBars());
            }
        }
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
                View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    /* A gamepad or keyboard drives the game through SDL; the touch controls step aside until the screen is touched.
     * Select + Start (either first) opens or closes the menu, as on PC; while it is open the controller drives it. */
    private boolean startDown, selectDown, blowDown;
    private int menuStickDirection;  // the stick's or hat's last direction in the menu (dx * 3 + dy)
    private boolean startAlone;      // Start went down in the menu without Select: its release closes the menu
    private String hatX, hatY;       // the D-pad's directions held, as PadMap names them (null: none)
    // L3 (as on PC; or the button the player made the screen swap's): let go within L3_HOLD_MS, the other screen; held that long, the minimap on / off.
    private static final long L3_HOLD_MS = 500;
    private boolean l3Waiting;
    private final Runnable l3Hold = () -> {
        if (!l3Waiting || pad == null) return;
        l3Waiting = false;
        if (menu == null || !menu.isOpen()) pad.toggleMinimap();
    };

    private boolean overlayBackDown;  // (the Back press that closed the adventure menu: its release is kept too)
    private boolean phoneBackDown;    // the phone's Back went down here: its release is a Back press

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        // Back while a menu the game draws is open (the adventure menu) closes it. Here, before SDL takes the key
        // (SDLSurface keeps a keyboard's Back for itself: onBackPressed() is not reached).
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && (menu == null || !menu.isOpen())) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
                overlayBackDown = NativeInput.nativeOverlayBack();
                if (overlayBackDown) return true;
            } else if (overlayBackDown) {
                if (event.getAction() == KeyEvent.ACTION_UP) overlayBackDown = false;
                return true;
            }
        }
        final boolean controller = fromController(event);
        // Any other Back of the phone's (its button or its gesture), for the same reason: onBackPressed() from here, on
        // the release, as Android does. A controller's Back is a button of its own (Select on some), and a mouse's right
        // button can come as Back: SDL's, as before.
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && !controller && !event.isFromSource(InputDevice.SOURCE_MOUSE)) {
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                if (event.getRepeatCount() == 0) phoneBackDown = true;
            } else if (event.getAction() == KeyEvent.ACTION_UP && phoneBackDown) {
                phoneBackDown = false;
                if (!event.isCanceled()) onBackPressed();
            }
            return true;
        }
        if (pad != null && event.getKeyCode() != KeyEvent.KEYCODE_BACK && controller) pad.hideForController();
        if (controller && menu != null) {
            final int key = event.getKeyCode();
            final boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
            final boolean start = key == KeyEvent.KEYCODE_BUTTON_START, select = key == KeyEvent.KEYCODE_BUTTON_SELECT;
            if (start) startDown = down;
            if (select) selectDown = down;
            if (down && event.getRepeatCount() == 0 && ((start && selectDown) || (select && startDown))) {
                startAlone = false;
                NativeInput.nativeMenuChord();  // (the first of the two waits there: not the game's either)
                if (menu.isOpen()) menu.close();
                else menu.open();
                // (The chord is the menu's: its second button never reaches the game. Its key up, later, does, which
                // changes nothing there.)
                return true;
            }
            if (event.getRepeatCount() == 0) swapOrBlow(PadMap.fromKeyCode(key), down);
            if (menu.isOpen()) {
                // (key ups still reach the game too, so a button held when the menu opened is let go there)
                if (!down) super.dispatchKeyEvent(event);
                if (start) {  // Start alone closes the menu (as on PC); the chord's Start does not
                    if (down && event.getRepeatCount() == 0) startAlone = !selectDown;
                    else if (!down && startAlone) {
                        startAlone = false;
                        menu.close();
                    }
                    return true;
                }
                if (select) {
                    if (down) startAlone = false;
                    return true;
                }
                return menu.onControllerKey(event);
            }
        }
        return super.dispatchKeyEvent(event);
    }

    /* The screen swap's button (L3 at first), as on PC: a tap the other screen, a hold the minimap. With the blow's (R3)
     * it is a shout, neither; the blow itself is the game's (SDL). id: PadMap's, null for none. */
    private void swapOrBlow(String id, boolean down) {
        if (id == null || pad == null || menu == null) return;
        final PadMap map = PadMap.parse(getSharedPreferences(config().prefsName, MODE_PRIVATE).getString(PadMap.PREF, null));
        if (map.is(PadMap.BLOW, id)) {
            blowDown = down;
            if (down && l3Waiting) {
                l3Waiting = false;
                pad.removeCallbacks(l3Hold);
            }
        } else if (map.is(PadMap.SWAP, id)) {
            if (down && !menu.isOpen() && !blowDown && !NativeInput.nativeSwapTaken()) {
                l3Waiting = true;
                pad.postDelayed(l3Hold, L3_HOLD_MS);
            } else if (!down && l3Waiting) {
                l3Waiting = false;
                pad.removeCallbacks(l3Hold);
                if (!menu.isOpen()) pad.swapScreens();
            }
        }
    }

    /* Most controllers' D-pad is a hat, not keys: its directions pressed and let go, for swapOrBlow. */
    private void hatButtons(MotionEvent event) {
        final float x = event.getAxisValue(MotionEvent.AXIS_HAT_X), y = event.getAxisValue(MotionEvent.AXIS_HAT_Y);
        final String nx = x > 0.5f ? "right" : x < -0.5f ? "left" : null, ny = y > 0.5f ? "down" : y < -0.5f ? "up" : null;
        if (!java.util.Objects.equals(nx, hatX)) {
            swapOrBlow(hatX, false);
            swapOrBlow(hatX = nx, true);
        }
        if (!java.util.Objects.equals(ny, hatY)) {
            swapOrBlow(hatY, false);
            swapOrBlow(hatY = ny, true);
        }
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (event.isFromSource(InputDevice.SOURCE_JOYSTICK)) hatButtons(event);
        if (pad != null && event.isFromSource(InputDevice.SOURCE_JOYSTICK)) pad.hideForController();
        if (menu != null && menu.isOpen() && event.isFromSource(InputDevice.SOURCE_JOYSTICK)) {
            final float y = Math.abs(event.getAxisValue(MotionEvent.AXIS_HAT_Y)) > 0.5f
                    ? event.getAxisValue(MotionEvent.AXIS_HAT_Y) : event.getAxisValue(MotionEvent.AXIS_Y);
            final float x = Math.abs(event.getAxisValue(MotionEvent.AXIS_HAT_X)) > 0.5f
                    ? event.getAxisValue(MotionEvent.AXIS_HAT_X) : event.getAxisValue(MotionEvent.AXIS_X);
            // One way at a time (the stronger): up and down move between the rows, left and right change a value.
            int dx = 0, dy = 0;
            if (Math.abs(y) >= Math.abs(x)) dy = y > 0.5f ? 1 : y < -0.5f ? -1 : 0;
            else dx = x > 0.5f ? 1 : x < -0.5f ? -1 : 0;
            final int direction = dx * 3 + dy;
            if (direction != menuStickDirection) {
                menuStickDirection = direction;
                menu.onControllerMove(dx, dy);
            }
            return true;
        }
        return super.dispatchGenericMotionEvent(event);
    }

    /** A gamepad or joystick is connected (a handheld's own controls count). */
    /** The connected controller's vendor id (0: none, or not told): what its face buttons are called (PadMap.printed). */
    static int controllerMaker() {
        for (int id : InputDevice.getDeviceIds()) {
            final InputDevice d = InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && (d.getSources() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD)
                return d.getVendorId();
        }
        return 0;
    }

    static boolean controllerConnected() {
        for (int id : InputDevice.getDeviceIds()) {
            final InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            final int s = d.getSources();
            if ((s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) return true;
        }
        return false;
    }

    private static boolean fromController(KeyEvent event) {
        if (event.isFromSource(InputDevice.SOURCE_GAMEPAD) || event.isFromSource(InputDevice.SOURCE_JOYSTICK)) return true;
        final InputDevice device = event.getDevice();
        return device != null && !device.isVirtual() && device.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC;
    }

    /** Quit: the resume state first (Continue on the start screen), waiting for it up to a few seconds. */
    private void quitWithResume() {
        quitWithResume(this::finish);
    }

    /** A video change that needs a fresh game (a GPU renderer or width): the resume state, then this process ends
     *  and the start screen continues from it at once, with the new settings. */
    void restartWithResume() {
        quitWithResume(() -> {
            startActivity(new Intent(this, config().launcherActivityClass).putExtra(NtrLauncherActivity.EXTRA_RELAUNCH, true)
                    .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP));
            finish();
        });
    }

    private void quitWithResume(Runnable then) {
        NativeInput.nativeRequestResume();
        new Thread(() -> {
            final long until = System.currentTimeMillis() + 6000;
            while (!NativeInput.nativeResumeDone() && System.currentTimeMillis() < until) {
                try {
                    Thread.sleep(30);
                } catch (InterruptedException e) {
                    break;
                }
            }
            runOnUiThread(then);
        }).start();
    }

    /** Back asks first: a stray swipe must not end the game. The save is on disk already (the game writes it). */
    @Override
    public void onBackPressed() {
        if (menu != null && menu.isOpen()) {  // Back closes the menu first (a page of it: back to its tab)
            menu.back();
            return;
        }
        if (NativeInput.nativeOverlayBack()) return;  // (and a menu the game draws: the adventure menu)
        if (pad != null && pad.isEditing()) {  // and the layout editor (keeping what was moved)
            pad.stopEditing();
            return;
        }
        if (pad != null) pad.releaseAll();
        new AlertDialog.Builder(this)
                .setTitle("Quit " + config().shortTitle + "?")
                // (A migration (Migrate in the launcher) writes no Continue point: only the in-game save carries over.)
                .setMessage(getIntent() != null && getIntent().getIntExtra(EXTRA_MIGRATE_SLOT, 0) > 0
                        ? "Did you save in the game (Menu, Save)? That save is what carries over to your current ROM: "
                          + "Play loads it. (No Resume point is kept from this migration.)"
                        : "Resume on the start screen picks up from here next time. (The game's own save "
                          + "holds only what you saved in the game.)")
                .setPositiveButton("Quit", (d, w) -> quitWithResume())
                .setNegativeButton("Keep playing", null)
                .show();
    }

    @Override
    protected void onDestroy() {
        NativeInput.nativeCancelMusicBuild();
        super.onDestroy();
        if (isFinishing()) System.exit(0);  // a fresh process for the next game
    }
}
