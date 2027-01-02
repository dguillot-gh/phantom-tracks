package com.ntrrecomp.engine;

/** Calls from the on-screen pad and menu into the game (engine/frontend/src/android_bridge.cpp, second_display.cpp). Safe from the UI thread. */
public final class NativeInput {
    private NativeInput() {}

    /* DS buttons (the KEYINPUT bit order the runtime uses, X and Y after L). */
    public static final int A = 1, B = 1 << 1, SELECT = 1 << 2, START = 1 << 3, RIGHT = 1 << 4, LEFT = 1 << 5,
            UP = 1 << 6, DOWN = 1 << 7, R = 1 << 8, L = 1 << 9, X = 1 << 10, Y = 1 << 11;

    /* Screens the game can show (frontend Layout). */
    // SCREEN_SINGLE: both screens made into one picture, scene by scene (frontend/src/single_screen.hpp).
    public static final int SCREEN_TOUCH = 0, SCREEN_TOP = 1, SCREEN_BOTH = 2, SCREEN_SINGLE = 3, SCREEN_AUTO = 4;

    /** Every DS button held on the pad now. */
    public static native void nativeSetButtons(int held);

    /** The Mic button: while on, the microphone hears a shout (not a blow: the Blow button). */
    public static native void nativeSetMic(boolean on);
    /** Plays the bundled blow sample while held. */
    public static native void nativeSetMicSample(boolean on);

    /** The Lid button: the DS closed (on) or open. */
    public static native void nativeSetLid(boolean closed);
    /** A tap of the lid: the DS shut for a moment (half a second) and opened again, which wakes it if it slept. */
    public static native void nativePulseLid();

    /** Which screen(s) to show: SCREEN_TOUCH, SCREEN_TOP or SCREEN_BOTH. */
    public static native void nativeShowScreen(int screen);

    /** The minimap's rectangle in the window, in pixels (w 0: no minimap): the screen not shown is drawn there. */
    public static native void nativeSetMap(int x, int y, int w, int h);

    /** How far in from the left the pad's buttons at the upper left reach, in pixels (0: none shown). */
    public static native void nativeSetLeftClear(int x, int top);

    /** The game shows no HUD now (a cutscene): the minimap is not drawn, nor its frame. */
    public static native boolean nativeMapHidden();

    /** Link walks now (no scene, conversation, map, vehicle, or item held ready): the floating joystick may start over
     *  the picture (DsPad). */
    public static native boolean nativeWalking();

    /** A menu, a map or a conversation is on, where the stylus does everything. */
    public static native boolean nativeStylusScreen();
    /** Whether a round button (its middle and reach, pixels) lies over the game's file list (the Single layout). */
    public static native boolean nativeOverFileList(float x, float y, float reach);

    /** How far up (pixels, negative) the minimap is drawn this frame: a text box is under its place. */
    public static native int nativeMapOffset();

    /** The phone's own buttons as shown (x, y, w, h of each, window pixels): the Single minimap keeps off them. */
    public static native void nativeSetButtonBoxes(int[] xywh);

    /** The picture filter: smooth (on) or sharp pixels (off). */
    public static native void nativeSetSmooth(boolean on);

    /** Picture size: stretch to fill the whole display (on) or fit keeping shape (off). */
    public static native void nativeSetStretch(boolean on);

    /** Two displays: boss fights / two-screen scenes as one picture on main display (on) or separate (off). */
    public static native void nativeSetDualBoss(boolean on);

    /** Render dialogue text with a smooth vector font at screen resolution. */
    public static native void nativeSetHdText(boolean on);

    /** Top text on touch: with only the touch screen shown, the top screen's dialogue as subtitles on it. */
    public static native void nativeSetSubtitles(boolean on);

    /** The minimap on / off, for the one the game draws itself (Single); the corner one is nativeSetMap's. */
    public static native void nativeSetMinimap(boolean on);

    /** The minimap was switched in the picture (a finger on "Hide" or "Show"): 0 off, 1 on, -1 nothing new. */
    public static native int nativeTakeMinimap();

    /** The hints beside the Single screen's minimap ("Map", "Hide"). */
    public static native void nativeSetMinimapHints(boolean on);
    public static native void nativeSetVehicleHints(boolean on);

    /** The banner as an achievement is unlocked. */
    public static native void nativeSetTrophyPopups(boolean on);

    /** The Single screen's two-screen scenes (a boss fight on both screens): one picture from one camera (on), or the
     *  two halves one above the other (off). */
    public static native void nativeSetOneCamera(boolean single, boolean on);

    /** The pad editor's controller map (PadMap's text: the gamepad button each DS button is). */
    public static native void nativeSetPadMap(String map);
    /** The screen swap's button is an action of the vehicle driven now (its own buttons come first). */
    public static native boolean nativeSwapTaken();
    /** A vehicle's buttons (VehicleMap's text); set: 0 the train, 1 the ship, 2 its salvage arm. */
    public static native void nativeSetVehicleMap(int set, String map);

    /** Button actions: controller and on-screen buttons. */
    public static native void nativeSetPadPlay(boolean on);
    /** Spirit Tracks' train controls, bits: 1 on, 2 stop before reverse, 4 choose the switch ahead (GameMenu). */
    public static native void nativeSetTrainOptions(int bits);
    /** The vehicle the game is in (0 none; else ntr::VehicleMode): DsPad steps aside while its touch controls are on. */
    public static native int nativeVehicleMode();
    /** Phantom Hourglass's Go / Stop lever is at the left edge (the game's own Hand Setting: Left-handed). */
    public static native boolean nativeShipLeft();
    public static native boolean nativeVehicleZonesOn();
    /** The vehicle's touch controls: their size and opacity (percent), and bits: 1 on, 2 classic stylus (the touch
     *  screen is the stylus), 4 the throttle on the left (DsPad.sendVehicleOverlay). */
    public static native void nativeSetVehicleOverlay(int scalePercent, int opacityPercent, int flags);
    /** The Controls setting: 0 Auto, 1 Controller, 2 Touch (DsPad.setMode). */
    public static native void nativeSetPadMode(int mode);
    /** Item aiming: 0 Item-aware (an item held ready aimed its own way), 1 Classic pointer, 2 Targets. */
    public static native void nativeSetAimMode(int v);
    /** Aim speed: 0..4 (the item-aware aiming's stick speed). */
    public static native void nativeSetAimSpeed(int v);
    public static native void nativeSetPointerSpeed(int v);  // 0 Slow, 1 Normal, 2 Fast
    public static native void nativeSetVirtualStylus(int v); // 0 Off, 1 Fallback, 2 Always
    public static native void nativeSetChoiceSelect(boolean on);
    /** The game waits between frames while set (the menu open, Pause in this menu on). */
    public static native void nativeSetMenuHold(boolean on);
    /** Minutes of play between autosaves (0: off). */
    public static native void nativeSetAutosave(int minutes);
    /** The menu's picture in `slot` from the player's ROM (rom_art.hpp): {w, h, argb...}, or null. */
    public static native int[] nativeMenuPicture(int slot);
    /** Item hold: 0 Hold (L / R held), 1 Toggle (a press holds the item ready until the next). */
    public static native void nativeSetItemHold(int v);
    public static native void nativeSetBombchuMode(int v);
    public static native void nativeSetTextSpeed(int v);        // 0 as on the DS, 1 Fast, 2 Faster
    public static native void nativeSetDizziness(boolean on);   // on: as on the DS
    public static native void nativeSetHeroMode(boolean on);    // on: double damage and no heart drops (PH)
    public static native void nativeSetCannonAssist(boolean on);
    /** D-pad quick-cycle: tap D-pad Left/Right on foot to cycle unlocked items. */
    public static native void nativeSetQuickCycle(boolean on);
    /** Lock-on: LT held keeps Link facing the nearest enemy. */
    public static native void nativeSetLockOn(boolean on);

    /** The FPS counter in the corner of the picture. */
    public static native void nativeSetFps(boolean on);

    /** The game's frames per second over the last second. */
    public static native float nativeGameFps();

    /** The pictures a second given to the display: the game's and those between them (0: not counted). */
    public static native float nativePictureFps();

    /** The panel's refresh: when an even one came (ns) and the seconds from one to the next. */
    public static native void nativeRefresh(long at, double every);

    /** Where the FPS counter sits on the picture: 0 top left, 1 top right, 2 bottom left, 3 bottom right. */
    public static native void nativeSetFpsCorner(int corner);

    /** Developer option, for testing only: the game runs as fast as it can (no 60 fps limit) and without sound.
     *  Not saved: every start of the app is paced again (unpacedOn mirrors it for the menu). */
    public static native void nativeSetUnpaced(boolean on);
    public static volatile boolean unpacedOn;

    /** Save states: save to slot 1-12 (at the next moment the game allows, within a frame or two), or load one. The
     *  files are files/states/slot-NN.state, .png (both screens) and .txt (when). */
    public static native void nativeSaveState(int slot);
    public static native void nativeLoadState(int slot);  // (or an autosave, 90-92: autosave.hpp)

    /** Set the hardware renderer (GPU) and its internal resolution. Android requests Compute separately. */
    public static native void nativeSetVideo(boolean gpu, int scale);

    /** The GPU renderer could not start on this phone (the game is on the software one). */
    public static native boolean nativeGpuFailed();

    /** Request the Compute renderer; if unavailable, the runtime falls back to OpenGL (nativeComputeFailed). */
    public static native void nativeSetCompute(boolean on);

    public static native boolean nativeComputeFailed();

    /** 3D texture filter (OpenGL and Compute): 0 Off, 1 Smooth, 2..4 xBR 2x..4x, 5..7 HQ2x..4x. */
    public static native void nativeSetTextures(int mode);

    /** Link's multiplayer costume (OpenGL and Compute): 0 Original, 1 Red, 2 Blue, 3 Purple. */
    public static native void nativeSetLinkClothes(int colour);

    /** True when the loaded ROM provided Link's costume textures. */
    public static native boolean nativeLinkClothesAvailable();

    /** The 3D at 60 fps: each new 3D scene of the game's 30 is first shown blended with the one before. */
    public static native void nativeSetInterpolate(boolean on);

    /** 3D frame rate index: 0 Off, 1 60, 2 120, 3 144, 4 165, 5 240. */
    public static native void nativeSetFrameRate(int rateIndex);
    public static native void nativeSetSmoothCuts(boolean on);

    /** Screen post-processing filter (0 None..10 DS Colour) and effect strength (0..100%). */
    public static native void nativeSetScreenFilter(int filter, int strength);
    public static native void nativeSetUpscaler(int mode, int sharpness);

    /** Host master audio volume (0..100%). */
    public static native void nativeSetMasterVolume(int percent);

    /** The songs', the sound effects' and the low health beep's own volume (0..100%), under the master volume. */
    public static native void nativeSetMixVolumes(int music, int effects, int beep);

    /** Sound output (0 Standard, 1 Stereo, 2 Headphones, 3 5.1, 4 7.1) and its rate (0 48 kHz, 1 96 kHz). */
    public static native void nativeSetEnhancedAudio(int mode, int quality);

    /** The player's own music files instead of the game's songs. */
    public static native void nativeSetMusic(int choice);

    /** How many of the enhanced songs are made, times 65536, plus how many there will be. */
    public static native int nativeMusicMade();

    /** Stop any background music build cleanly before the app stops or closes. */
    public static native void nativeCancelMusicBuild();

    /** Cinema effects (0 Off, 1 Cutscenes, 2 Always): bars (any GPU renderer) and depth of field (OpenGL only). */
    public static native void nativeSetCinema(int bars, int dof);
    /** Real-time lighting (OpenGL only): sun shadows and light from flames and magic. */
    public static native void nativeSetLighting(boolean on);
    /** Contact shadows / ambient occlusion (OpenGL only): 0 Off, 1 Soft, 2 Strong. */
    public static native void nativeSetContactShadows(int mode);
    /** Glow / bloom (OpenGL only): 0 Off, 1 Soft, 2 Strong. */
    public static native void nativeSetGlow(int mode);

    /** Phantom Hourglass enhancements (Phase 0 settings): Sailing speed (0 Normal, 1 1.5x, 2 2x). */
    public static native void nativeSetSailSpeed(int speed);
    /** Spirit Tracks' Train speed (0 Normal, 1 1.5x, 2 2x). */
    public static native void nativeSetTrainSpeed(int speed);
    public static native void nativeSetSeaCamInvert(boolean on);
    public static native void nativeSetFishingAssist(boolean on);
    public static native void nativeSetAutoHourglass(boolean on);
    public static native void nativeSetAutoPuzzles(boolean on);
    // Phantom Hourglass: Gongoron on buttons (gongoron_ph.hpp)
    public static native void nativeSetGoronDirect(boolean on);
    public static native void nativeSetFreeSailing(boolean on);
    /** Phantom Hourglass: Linebeck's sailing calls while Free sailing is on (ph_sea_calls.hpp). */
    public static native void nativeSetSailingCalls(boolean on);
    public static native void nativeSetFreeCam(boolean on);
    /** Phantom Hourglass: Start, Select and the Menu bar's Collection open the adventure menu. */
    public static native void nativeSetAdventureMenu(boolean on);
    /** Back: closes a menu the game draws over itself (the adventure menu) if one is open; false if none. */
    public static native boolean nativeOverlayBack();
    public static native void nativeSetRumble(boolean on);
    public static native void nativeSetActionPrompt(boolean on);
    public static native void nativeSetPromptStyle(int style);  // ScopedPrefs.PROMPT_STYLE_NAMES
    // Spirit Tracks: Phantom Zelda (st_zelda.hpp): the setting (0 Drawn path, 1 Free move, 2 Direct), the ZELDA button
    // held, and what the key does now (0: she is not there; else 1 + the steering, pad_input.hpp).
    public static native void nativeSetZeldaMove(int mode);
    // Spirit Tracks: Link's outfit (st_outfit.hpp): 0 As in the story, 1 Green clothes, 2 Engineer's uniform.
    public static native void nativeSetLinkOutfit(int mode);
    public static native boolean nativeLinkOutfitUsable();
    public static native void nativeSetZeldaKey(boolean held);
    public static native int nativeZeldaHud();
    /** The game's stylus instructions name the player's buttons (Button actions). */
    public static native void nativeSetButtonText(boolean on);
    /** Buttons and keys shown as icons instead of their names (button_icons.hpp). */
    public static native void nativeSetButtonIcons(boolean on);
    /** The game has rules for Button names in text (Spirit Tracks: once st_dialogue_rules.cpp has some). */
    public static native boolean nativeButtonTextRules();

    /** Widescreen mode: 0 off, 1 16:9, 2 21:9, 3 16:10. */
    public static native void nativeSetWide(int mode);

    /** The on-screen analog stick: x, y in -1..1 (y down), 0, 0 at rest. */
    public static native void nativeSetStick(float x, float y);

    /** The analog stick moves Link (on: the on-screen stick and a controller's left stick), or the D-pad does. */
    public static native void nativeSetStickMode(boolean on);

    /** The second display's surface (DualDisplay), or null when it goes: null returns once the game no longer
     *  draws into the old one. */
    public static native void nativeSetSecondWindow(android.view.Surface surface, int width, int height);

    /** Which screen the second display shows: SCREEN_TOUCH or SCREEN_TOP. */
    public static native void nativeSetSecondShows(int screen);

    /** A line for the program's log (log.txt): the displays found, for testers' bug reports. */
    public static native void nativeSecondLog(String line);

    /** A finger on the second display, in its surface's pixels: the stylus when it shows the touch screen. */
    public static native void nativeSecondTouch(float x, float y, boolean down);

    /** Continue: write the resume state (files/states/resume.state, .png, .txt) now, before quitting. */
    public static native void nativeRequestResume();

    /** The resume state asked for is written (or the game gave no moment for it). */
    public static native boolean nativeResumeDone();

    /** Tab-separated snapshot of all local achievements (header line + one line per achievement). */
    public static native String nativeAchievementsData();

    /** Reset all locally unlocked achievements. */
    public static native void nativeResetAchievements();

    /** True when the Spirit Flute / Duet screen is active. */
    public static native boolean nativeFluteActive();

    /** Hold a Spirit Flute pipe (0..5 left-to-right, or -1 to release). */
    public static native void nativeSetFlutePipe(int pipe);

    /** Auto-play a learned Spirit Flute song (0..4). */
    public static native void nativePlayFluteSong(int song);

    /** Enable/disable single-screen Spirit Flute / Duet layout. */
    public static native void nativeSetFluteSingleScreen(boolean on);

    /** Enable/disable optional Lokomo duet auto-pass. */
    public static native void nativeSetFluteAutoDuet(boolean on);

    /** Holding the flute's pipes blows by itself (Auto Blow, default on). */
    public static native void nativeSetFluteAutoBlow(boolean on);

    /** Per-pipe flute buttons and visual prompts (Flute buttons, default off). */
    public static native void nativeSetFluteButtons(boolean on);

    /** Flute buttons: the pipe (0..5) whose button is drawn at x, y of the game's window, -1: none. */
    public static native int nativeFlutePipeAt(float x, float y);

    /** True when this ROM release has the flute hooks required for Flute buttons. */
    public static native boolean nativeFluteButtonsOk();


    /** 3D fixes bitmask (0..3: bit 1 = fewer seams, bit 2 = stable textures). */
    public static native void nativeSetFixes(int fixes);

    /** Set whether native UI text (achievements, etc.) uses Spanish. */
    public static native void nativeSetUiSpanish(boolean on);

    /** Hold Start for 1.5 s to open this menu; tap passes Start to the game. */
    public static native void nativeSetStartHold(boolean on);
    /** The menu took Select + Start: the first of the two, already on its way, is not the game's (menu_chord.hpp). */
    public static native void nativeMenuChord();

    /** Returns true once when StartHold requests opening the in-game menu. */
    public static native boolean nativeTakeStartMenuRequest();

    /** DS clock: -1 for real local time, or 0..23 for that hour, `days` days after today. */
    public static native void nativeSetClock(int hour, int days);

    /** Physical keyboard mapping string ("key_map" as in settings.ini). */
    public static native void nativeSetKeyMap(String map);

    /** Dev menu state & actions (when --dev / dev=1 is enabled). */
    public static native boolean nativeIsDevEnabled();
    public static native boolean nativeDebugOverlay();
    public static native void nativeSetDebugOverlay(boolean on);
    public static native int nativeDebugSpeed();
    public static native void nativeSetDebugSpeed(int idx);
    public static native boolean nativeDebugHold();
    public static native void nativeSetDebugHold(boolean on);
    public static native void nativeDebugStep();
    public static native void nativeDebugSave();
    public static native void nativeDebugLoad();
    public static native boolean nativeSandbox();
    public static native boolean nativeSandboxAvailable();
    public static native void nativeSetSandbox(boolean on);
    public static native int nativeDevStates();
    public static native void nativeDevQuickState(boolean load);
    public static native String[] nativeTestStates();
    public static native void nativeLoadTestState(String name);
    public static native String[] nativeSandboxSaves();
    public static native void nativeLoadSandboxSave(int index);
    public static native String[] nativeWarpCourses();
    public static native String nativeWarpWhere();
    public static native String nativeWarpArmed();
    public static native void nativeWarpArm(int course, int exitIdx);
    public static native void nativeWarpCancel();
    public static native void nativeWarpGo(int course, int exitIdx);
    public static native boolean nativeWarpNowSupported();
}
