package com.ntrrecomp.engine;

import java.util.ArrayList;
import java.util.List;

/**
 * The phone menu's rows: the same keys, tabs, sections, labels and order as the PC menu's
 * (engine/frontend/src/menu_model.cpp, listed in engine/tests/menu_manifest.txt), and the phone's own rows. GameMenu
 * builds its panel from these; MenuRowsTest checks them against the manifest, so a row added on one side only shows
 * up there (with the reason, when it is meant to be one side's).
 *
 * Plain Java (no Android classes): the test runs on the computer.
 */
final class MenuRows {
    private MenuRows() { }

    /** Auto Puzzle Solve, on or off by default (as engine/frontend/src/setting_defaults.hpp). */
    static final boolean AUTO_PUZZLES_DEFAULT = false;
    /** Minutes of play between autosaves until the player chooses (setting_defaults.hpp: kAutosaveDefault). */
    static final int AUTOSAVE_DEFAULT = 5;

    // The tabs, in the order shown (L / R), as on PC. DEV only for a developer.
    static final String[] TABS = {"GAME", "DISPLAY", "GRAPHICS", "AUDIO", "CONTROLS", "ACCESSIBILITY", "STATES", "TROPHIES",
            "DEV", "INFO"};
    static final int GAME = 0, DISPLAY = 1, GRAPHICS = 2, AUDIO = 3, CONTROLS = 4, ACCESSIBILITY = 5, STATES = 6,
            TROPHIES = 7, DEV = 8, INFO = 9;
    /** Each tab's line at the foot of the help (as on PC). */
    static final String[] TAB_INTROS = {
            "Play, language and this session.",
            "How the two screens fill your display.",
            "How the game is drawn.",
            "How loud the game is, and which part of it.",
            "Buttons, sticks and the pointer.",
            "Help in the game, and text that is easier to read.",
            "Twelve states of your own, apart from the game's saves.",
            "The game's achievements, kept on this device.",
            "For testing only: gameplay bugs may happen.",
            "This build, and the buttons outside this menu.",
    };

    // A tab's pages: the Controls tab's lists open from rows on it.
    static final String MAIN = "main", PAD = "pad", TOUCH = "touch";

    // Which games have a row.
    static final int BOTH_GAMES = 0, PH = 1, ST = 2;

    // The kinds, as on PC.
    static final String TOGGLE = "toggle", CHOICE = "choice", SLIDER = "slider", ACTION = "action", BUTTONS = "buttons",
            STEPPER = "stepper", CAPTURE = "capture", PAGE = "page", INFO_ROW = "info";

    static final class Row {
        final String key;       // the PC's key (the manifest's), or the phone's own
        final int tab;
        final String page;
        final String section;   // the section head it starts ("": under the one before)
        final String label;
        final String kind;
        final String help;      // what it does, on the phone
        final boolean phoneOnly;
        final int game;
        final String badge;     // "RESTART", "TEST", "SESSION", "BETA", "PHONE" ("": none)

        Row(String key, int tab, String page, String section, String label, String kind, String help, boolean phoneOnly,
            int game, String badge) {
            this.key = key;
            this.tab = tab;
            this.page = page;
            this.section = section;
            this.label = label;
            this.kind = kind;
            this.help = help;
            this.phoneOnly = phoneOnly;
            this.game = game;
            this.badge = badge;
        }

        boolean inGame(boolean ph, boolean st) { return game == BOTH_GAMES || (game == PH && ph) || (game == ST && st); }
    }

    private static final List<Row> ROWS = new ArrayList<>();

    private static void add(String key, int tab, String section, String label, String kind, String help) {
        ROWS.add(new Row(key, tab, MAIN, section, label, kind, help, false, BOTH_GAMES, ""));
    }

    private static void add(String key, int tab, String page, String section, String label, String kind, String help,
                            boolean phoneOnly, int game, String badge) {
        ROWS.add(new Row(key, tab, page, section, label, kind, help, phoneOnly, game, badge));
    }

    static {
        // ---- GAME
        add("game.resume", GAME, "PLAY", "Resume", ACTION, "Back to the game. Nothing is changed.");
        add("game.lid", GAME, "", "Close the DS", ACTION,
                "Back to the game with the DS shut for a moment and opened again, which some puzzles need. The Lid "
                        + "button on the touch screen does the same.");
        add("game.report", GAME, "", "Report a bug", ACTION,
                "Writes a report with the log and shares it, so you can say what went wrong.");
        add("game.quit", GAME, "", "Quit the game", ACTION,
                "Closes the game (asking first). Where you are is kept: Continue on the start screen brings you back.");
        add("game.language", GAME, MAIN, "GAME", "Language", CHOICE,
                "The language the game speaks. Auto follows your phone. The game reads it as it starts, so it applies "
                        + "the next time you start from the title screen (not Continue).", false, BOTH_GAMES, "RESTART");
        add("game.autosave", GAME, MAIN, "", "Autosave", CHOICE,
                "Keeps a state by itself after this much play. The last three are in States, apart from your slots and "
                        + "the game's own saves.", false, BOTH_GAMES, "");
        add("game.clock", GAME, MAIN, "", "DS clock", STEPPER,
                "The DS's clock: Real follows your phone's clock, or Left and Right choose an hour, past 23:00 into the "
                        + "next day. Time goes on from there. Going back to Real is safe: shops and prices count it as "
                        + "a new day.", false, BOTH_GAMES, "");
        add("game.clock_next", GAME, MAIN, "", "Next day", ACTION,
                "The DS's clock goes on to the next day, at the hour shown above. Shops have new goods and prices the "
                        + "next time you go in; letters that take a day come.", false, BOTH_GAMES, "");
        add("game.menu_pause", GAME, MAIN, "", "Pause in this menu", TOGGLE,
                "The game waits while this menu is open. Off: it keeps running behind the menu, so a change shows "
                        + "live (the game still gets no buttons).", false, BOTH_GAMES, "");
        add("game.text_speed", GAME, MAIN, "", "Text speed", CHOICE,
                "How fast the game types its messages. Normal is as on the DS; pauses and page ends always are.", false,
                BOTH_GAMES, "");
        add("game.dizziness", GAME, MAIN, "", "Dizziness", TOGGLE,
                "As on the DS: many rolls or spin attacks in a row leave Link dazed. Off: he never gets dizzy.", false,
                BOTH_GAMES, "");
        add("game.hero_mode", GAME, MAIN, "", "Hero Mode", TOGGLE,
                "Double damage to Link and no recovery hearts dropped in the world. Off: normal difficulty.", false,
                PH, "");
        add("ship.controls", GAME, MAIN, "SHIP", "Ship controller controls", TOGGLE,
                "At sea the buttons under Ship buttons (Controls, Gamepad buttons) go and stop, jump, fire the cannon "
                        + "and open the sea chart; the triggers go and stop too, the left stick moves the crosshair, the "
                        + "right stick looks around. On the "
                        + "touch screen the ship is the game's own. On foot nothing changes.", false, PH, "");
        add("ship.sail_speed", GAME, MAIN, "", "Sailing speed", CHOICE,
                "How fast the ship sails: 1.5 or 2 times its own speed.",
                false, PH, "");
        add("ship.sea_camera", GAME, MAIN, "", "Sea camera", CHOICE,
                "Which way the camera turns at sea. (The field's Free camera is under Controls.)", false, PH, "");
        add("goron.direct", GAME, MAIN, "", "Gongoron on buttons", TOGGLE,
                "Where Gongoron is with you: a tap of LT (R on a keyboard) swaps with him, and B rolls him at an enemy. "
                        + "No tap on his portrait needed.", false, PH, "");
        add("ship.free_sailing", GAME, MAIN, "", "Free sailing", TOGGLE,
                "Steer the ship directly at sea without drawing a route on the Sea Chart; hold Stop to back up.", false, PH, "");
        add("ship.sailing_calls", GAME, MAIN, "", "Linebeck's sailing calls", TOGGLE,
                "\"Hard turn to port!\" and such while you steer. The story, warnings and hits are always heard. "
                        + "Always on without Free sailing.", false, PH, "");
        add("train.controls", GAME, MAIN, "TRAIN", "Train button controls", TOGGLE,
                "On the train the buttons under Train buttons (Controls, Gamepad buttons) move the lever, slide the "
                        + "rail switch, pull the whistle, fire the cannon and open the rail map; the triggers change gear "
                        + "too, the left stick moves the crosshair, the right stick looks around.",
                false, ST, "");
        add("train.speed", GAME, MAIN, "", "Train speed", CHOICE,
                "How fast the train goes: 1.5 or 2 times its own speed. 1st gear keeps to the speed limit signs. Holding L or R "
                        + "still boosts it, with Button actions on.", false, ST, "");
        add("train.detent", GAME, MAIN, "", "Stop before reverse", TOGGLE,
                "Pulling the lever back stops the train at Stop first; one more press a moment later goes into "
                        + "reverse, so braking never slips into it.", false, ST, "");
        add("train.queue", GAME, MAIN, "", "Choose switch ahead", TOGGLE,
                "Left or Right before a fork picks its branch: the switch is slid when it comes up (USA release; "
                        + "elsewhere at once).", false, ST, "");
        add("flute.song", GAME, MAIN, "SPIRIT FLUTE", "Play a song", STEPPER,
                "The arrows only pick a song; Play (or A) plays it and closes the menu. Only while the flute is out.", false, ST,
                "");
        add("zelda.move", GAME, MAIN, "PHANTOM ZELDA", "Phantom Zelda controls", CHOICE,
                "The Zelda key (or a controller's LT) with the stick: Drawn path draws her path, Free move hands "
                        + "her the stick with a tap. In Drawn path a tap turns the view. LT + D-pad Down or G calls her, LT + D-pad "
                        + "Up or Shift + G has her stay. Direct swaps to her with a tap, with every order on buttons, keys or the mouse.", false, ST, "");

        // ---- DISPLAY
        add("display.screen", DISPLAY, "SCREENS", "Screen", CHOICE,
                "Which DS screen fills the display: the touch screen, the top screen, both, one over the other, "
                        + "Single: both made into one picture, or Auto: chosen dynamically from what the game shows. "
                        + "The Swap screens button (L3, or yours from Gamepad buttons) swaps them while you play; held, it "
                        + "shows or hides the minimap.");
        add("display.two_screen", DISPLAY, "", "Two-screen scenes", CHOICE,
                "A boss fight on both screens: as the Screen setting shows it, or as one wide picture from one camera, "
                        + "the HUD at its edges, whatever the Screen setting but Both (needs OpenGL). Single has its own "
                        + "choice, for every scene on both screens.");
        add("display.portrait", DISPLAY, MAIN, "", "Portrait", TOGGLE,
                "Hold the phone upright: both screens stacked, like a DS held open, the controls under them (also the "
                        + "⟳ button).", true, BOTH_GAMES, "PHONE");
        add("display.dual", DISPLAY, MAIN, "", "Dual screen", TOGGLE,
                "One DS screen on each display. Off leaves the second display to other apps.", true, BOTH_GAMES,
                "PHONE");
        add("display.second_shows", DISPLAY, MAIN, "", "Second display shows", CHOICE,
                "AYN Thor: Touch screen (its lower screen is Android's second display; touching it works). Devices "
                        + "whose lower screen is the main one, or a TV: Top screen.", true, BOTH_GAMES, "PHONE");
        add("display.dual_boss", DISPLAY, MAIN, "", "Boss fights on two displays", CHOICE,
                "One picture puts both halves of a boss fight or another two-screen scene together on the main display.",
                true, BOTH_GAMES, "PHONE");
        add("display.stretch", DISPLAY, "", "Picture size", CHOICE,
                "Fit keeps the picture's shape, with black bars if needed. Stretch fills the whole screen, so things "
                        + "look wider or taller. Auto's big-and-small view and multi-picture Single scenes stay Fit.");
        add("display.picture", DISPLAY, "PICTURE", "Pixel scaling", CHOICE,
                "Sharp keeps the DS's pixels square; Smooth blends them as they are scaled up.");
        add("display.minimap", DISPLAY, "MINIMAP", "Minimap", TOGGLE,
                "The screen not shown, small in a corner: drag it to move it, pinch it to size it, tap it to swap the "
                        + "screens.");
        add("display.fps", DISPLAY, "COUNTER", "FPS counter", TOGGLE,
                "The game's frames a second. Drag it anywhere on the screen.");
        add("display.trophy_popups", DISPLAY, MAIN, "TROPHIES", "Achievement pop-ups", TOGGLE,
                "The banner at the top as you unlock an achievement. Off: no banner; it is unlocked all the same, on the "
                        + "Trophies tab.", false, PH, "");

        // ---- GRAPHICS
        add("graphics.renderer", GRAPHICS, "RENDERER", "Renderer", CHOICE,
                "Software draws the 3D as the DS does. OpenGL draws it on the phone's graphics chip, larger and wider. "
                        + "Changing it starts the game again where you are.");
        add("graphics.resolution", GRAPHICS, "", "Resolution", CHOICE,
                "How sharp the 3D is drawn inside, before it is fitted to the screen: up to 4x on a phone. 1x is the "
                        + "DS's own size (the Software renderer).");
        add("graphics.textures", GRAPHICS, "", "Texture filter", CHOICE,
                "How the 3D's textures are drawn larger (the OpenGL renderer): Smooth blends their texels; xBR and HQ "
                        + "redraw the pixel art 2 to 4 times larger, and are more work.");
        add("graphics.link_clothes", GRAPHICS, "", "Link's clothes", CHOICE,
                "Wear Link's multiplayer costume colour during normal play (GPU renderers). Changes at once without "
                        + "a restart, also on the maps.");
        add("graphics.fixes", GRAPHICS, "3D", "3D fixes", CHOICE,
                "Seams: fewer gaps between the 3D's polygons (GPU renderers). Warp: steadier textures on surfaces the "
                        + "camera looks along.");
        add("graphics.frame_rate", GRAPHICS, MAIN, "", "3D frame rate", CHOICE,
                "Smoother 3D motion: each new 3D scene is blended with the one before, so the game's 30 fps 3D moves "
                        + "faster. Off: as the game draws it. One frame more lag, and more work: on phones already "
                        + "below 60 fps it can slow the game.", false, BOTH_GAMES, "");
        add("graphics.smooth_cuts", GRAPHICS, MAIN, "", "Camera cuts", CHOICE,
                "Smooth: a camera cut within the same place becomes a short camera move instead of cutting. Cut: as "
                        + "the game draws it.", false, BOTH_GAMES, "");
        add("graphics.wide", GRAPHICS, "SHAPE", "Widescreen", CHOICE,
                "Shows more of the world at the sides (OpenGL). A change starts the game again where you "
                        + "are.");
        add("graphics.cinema_bars", GRAPHICS, MAIN, "CINEMA", "Cinema bars", CHOICE,
                "Black bars above and below the 3D picture (down to 2.39:1), behind dialogue text and the HUD.",
                false, BOTH_GAMES, "");
        add("graphics.cinema_dof", GRAPHICS, MAIN, "", "Depth of field", CHOICE,
                "Blurs the 3D scene away from the middle of the picture, leaving dialogue text and the HUD sharp.",
                false, BOTH_GAMES, "");
        add("graphics.rt_light", GRAPHICS, MAIN, "LIGHTING", "Real-time lighting", TOGGLE,
                "Sun shadows and light from flames and magic on the 3D scene, leaving dialogue text and the HUD untouched.",
                false, BOTH_GAMES, "BETA");
        add("graphics.contact_shadows", GRAPHICS, MAIN, "", "Contact shadows", CHOICE,
                "Soft darkening in corners and under characters, pots and bushes on the 3D scene.",
                false, BOTH_GAMES, "BETA");
        add("graphics.glow", GRAPHICS, MAIN, "", "Glow", CHOICE,
                "Soft bloom around flames, lava, lamps, warp pads, bright windows and the sun on the sea.",
                false, BOTH_GAMES, "BETA");
        add("graphics.screen_filter", GRAPHICS, MAIN, "SCREEN FILTER", "Screen filter", CHOICE,
                "Post-processing screen shader on the DS picture: None (default, uses Picture's Sharp/Smooth), "
                        + "Sharp, Smooth, CRT, Scanlines, LCD Grid, Handheld Color, LCD + Handheld, CRT Plus, "
                        + "Edge Smoothing, or DS Colour.", false, BOTH_GAMES, "");
        add("graphics.filter_strength", GRAPHICS, MAIN, "", "Filter strength", CHOICE,
                "How strong the screen filter effect is (0% turns the effect off).", false, BOTH_GAMES, "");
        add("graphics.upscaler", GRAPHICS, MAIN, "UPSCALER", "Upscaler", CHOICE,
                "Smooths the jagged edges of a low Resolution without blurring the picture. On a phone try GSR. "
                        + "Paused while a Screen filter is active.", false, BOTH_GAMES, "");
        add("graphics.upscaler_sharpness", GRAPHICS, MAIN, "", "Sharpness", CHOICE,
                "How strong upscaler sharpening is (0% is minimum; default 50%).", false, BOTH_GAMES, "");
        add("graphics.link_outfit", GRAPHICS, MAIN, "OUTFIT", "Link's outfit", CHOICE,
                "Choose what Link wears without changing your save. On the train and in dungeons, it shows in the next area.",
                false, ST, "");

        // ---- AUDIO
        add("game.master_volume", AUDIO, "VOLUME", "Master volume", SLIDER,
                "Overall game audio level (0% mutes sound; 100% is the DS's own level).");
        add("game.music_volume", AUDIO, "", "Music volume", SLIDER,
                "The songs only. Under Master volume; 100% is the game's own level.");
        add("game.sfx_volume", AUDIO, "", "Sound effects volume", SLIDER,
                "Everything that is not a song: effects, voices, menus, the train, the Spirit Flute with its duets, wind "
                        + "and sea, and the short tunes when you find or solve something.");
        add("game.beep_volume", AUDIO, "", "Low health beep volume", SLIDER,
                "The beep while you have few hearts left. Sound effects volume does not change it.");
        add("game.audio_mode", AUDIO, "MUSIC", "Sound output", CHOICE,
                "The game's own music and sounds, mixed cleaner than the DS could. Pick what you listen on; 5.1 and "
                        + "7.1 need that many speakers, else stereo plays. Standard is the DS's own sound.");
        add("game.audio_quality", AUDIO, "", "Audio quality", CHOICE,
                "How finely that sound is mixed. 96 kHz takes more processor time and battery, and most people "
                        + "hear no difference.");
        add("game.music", AUDIO, "", "Music", CHOICE,
                "Enhanced plays the game's songs with more instruments and a larger hall. They are made on this device "
                        + "from your own game, in some minutes while you play. My files plays yours from the my-music "
                        + "folder of this app (Android/data), each named after its song's number.");
        add("game.audio_reset", AUDIO, "", "Restore audio defaults", ACTION, "The four volumes back to 100%.");

        // ---- CONTROLS
        add("controls.mode", CONTROLS, "INPUT", "Input mode", CHOICE,
                "Auto is right for keyboard, controller and touch: a controller in use hides the on-screen buttons, a "
                        + "touch brings them back. Controller always shows the pointer. Touch turns off the pointer, "
                        + "item aiming, and playing choices, shops, menu bars and blocks with buttons.");
        add("controls.pad_play", CONTROLS, "", "Button actions", TOGGLE, "");
        add("controls.lock_on", CONTROLS, "", "Lock-on", TOGGLE,
                "LT held: Link faces the nearest enemy and walks round it. LT again: the next one. For a controller, "
                        + "with Button actions on. While Zelda is with him LT stays her key.");
        add("controls.stick", CONTROLS, "", "Left stick", CHOICE,
                "Analog: Link walks the way you push it, running at the rim (the on-screen pad too, like the 3DS's "
                        + "circle pad). D-pad: the stick is the D-pad.");
        add("controls.pointer_speed", CONTROLS, "", "Pointer speed", CHOICE,
                "How fast the right stick and the D-pad move the controller's pointer.");
        add("controls.virtual_stylus", CONTROLS, "", "Virtual stylus", CHOICE,
                "When a controller brings up its pointer on the touch screen. Fallback: only where the buttons cannot do "
                        + "it, such as maps and puzzles. Always: also with the right stick, anywhere. Off: never. Touch "
                        + "and mouse stay the stylus.");
        add("controls.choice_select", CONTROLS, "", "Choices with D-pad", TOGGLE,
                "In a conversation, pick the answer with the D-pad or the stick and A, instead of tapping it.");
        add("controls.start_hold", CONTROLS, "", "Hold Start for menu", TOGGLE,
                "Holding Start for 1.5 seconds opens this menu; a short press is Start as ever.");
        add("controls.adventure_menu", CONTROLS, MAIN, "", "Adventure menu", TOGGLE,
                "The Menu button, Start, Select, V or a controller's D-pad Left held a moment (Up on the ship or train) open one menu with tabs: items, collection, map, "
                        + "chart/rail map and save.", false, BOTH_GAMES, "");
        add("controls.free_camera", CONTROLS, MAIN, "", "Free camera", TOGGLE,
                "On foot, the right stick turns the camera around Link (a little in temples).", false,
                BOTH_GAMES, "");
        add("controls.rumble", CONTROLS, MAIN, "", "Rumble", TOGGLE, "The controller rumbles when Link is hurt.",
                false, PH, "");
        add("controls.aim_mode", CONTROLS, "ITEMS", "Item aiming", CHOICE,
                "Item-aware: an item held ready (L or R) is aimed its own way: the right stick aims, RT or A uses it, "
                        + "LT is its quick action, B cancels. Classic pointer: the pointer, as on the game's screens. "
                        + "Targets: highlights valid targets in reach; flick to switch, hold to free aim. "
                        + "One button: L or R alone. A tap uses the item at the target in front; held, a stick picks the target, "
                        + "letting go uses it, B goes back.");
        add("controls.aim_speed", CONTROLS, "", "Aim speed", CHOICE,
                "How fast the stick draws a path or moves the reticle while aiming an item.");
        add("controls.item_ready", CONTROLS, "", "Item ready (L / R)", CHOICE,
                "Toggle: a press of L or R readies the item and the next puts it away, so nothing is held while you aim. "
                        + "Also under Accessibility.");
        add("controls.bombchu_mode", CONTROLS, MAIN, "", "Bombchu", CHOICE,
                "Draw a route: its map comes up, as in the original. Drive it: with L or R held, RT or A sends it off, the "
                        + "left stick steers it, and RT or A explodes it. With One button, L or R does both.", false, PH, "");
        add("controls.cannon_assist", CONTROLS, "", "Cannon aim assist", TOGGLE,
                "On the train or at sea, the stick's crosshair slows over an enemy, settles on it and follows it, and the "
                        + "shot goes to it. (At sea: USA release.)");
        add("controls.quick_cycle", CONTROLS, "", "D-pad quick-cycle", TOGGLE,
                "On foot, a tap on D-pad Left or Right takes the item before or after. Holding Right (F on a keyboard) opens the item wheel.");
        add("controls.pad_layout", CONTROLS, "BUTTONS", "Gamepad layout", CHOICE,
                "Nintendo: the right face button is the DS's A (by position). Xbox: the button labeled A is the DS's "
                        + "A. Custom: your own, from Gamepad buttons.");
        add("controls.pad_page", CONTROLS, "", "Gamepad buttons", PAGE,
                "Change which controller button is each DS button, and the train's or ship's own: the cannon's Fire and "
                        + "the others. A button already "
                        + "in use swaps places.");
        add("controls.reset", CONTROLS, "", "Reset all buttons and keys", ACTION,
                "Puts every controller button back as it was at first, the vehicle's too.");
        add("controls.touch_page", CONTROLS, MAIN, "TOUCH", "Touch controls", PAGE,
                "The on-screen controls: which are shown, how solid and how large, and where they are.", true,
                BOTH_GAMES, "PHONE");

        // The Gamepad buttons page.
        final String[] ds = {"A", "B", "X", "Y", "L", "R", "Start", "Select", "Up", "Down", "Left", "Right"};
        for (int i = 0; i < ds.length; i++)
            add("bind.pad." + ds[i].toLowerCase(java.util.Locale.US), CONTROLS, PAD,
                    i == 0 ? "DS BUTTONS ON YOUR GAMEPAD" : "", "DS " + ds[i], CAPTURE,
                    "Press A, then the controller button for the DS's " + ds[i] + ". Home keeps its own use. "
                            + "Cancel leaves it as it was.", false, BOTH_GAMES, "");
        add("bind.pad.swap", CONTROLS, PAD, "SCREENS AND MICROPHONE", "Swap screens", CAPTURE,
                "The controller button that shows the other screen; held, it shows or hides the minimap.", false,
                BOTH_GAMES, "");
        add("bind.pad.blow", CONTROLS, PAD, "", "Blow (microphone)", CAPTURE,
                "The controller button that blows into the microphone; with the Swap screens button, a shout.", false,
                BOTH_GAMES, "");
        add("bind.vehicle", CONTROLS, PAD, "VEHICLE BUTTONS", "Vehicle buttons", CAPTURE,
                "While the train runs (or the ship sails) these buttons are its own, whatever they are on foot; the "
                        + "rest work as on foot.", true, BOTH_GAMES, "PHONE");
        add("bind.vehicle_reset", CONTROLS, PAD, "", "Reset vehicle buttons", ACTION,
                "Puts the vehicle's buttons back as they were at first.", true, BOTH_GAMES, "PHONE");

        // The Touch controls page.
        add("touch.move_with", CONTROLS, TOUCH, "TOUCH CONTROLS", "Move with", CHOICE,
                "The on-screen control that walks Link. Joystick: he walks the way you push it, running at the rim. "
                        + "Floating joystick: it starts wherever your thumb lands, and follows it. A controller's left "
                        + "stick changes with it (Left stick).", true, BOTH_GAMES, "PHONE");
        add("touch.stick_area", CONTROLS, TOUCH, "", "Joystick area", ACTION,
                "Closes this menu: drag the two edges, and the floating joystick starts anywhere between them, over the "
                        + "picture too while Link walks. A quick tap there still reaches the game.", true, BOTH_GAMES,
                "PHONE");
        add("touch.stick_size", CONTROLS, TOUCH, "", "Joystick size", CHOICE,
                "How large the joystick is, apart from the other controls.", true, BOTH_GAMES, "PHONE");
        add("touch.stick_run", CONTROLS, TOUCH, "", "Start running", CHOICE,
                "How soon a push turns from a walk into a run. Always: any push runs.", true, BOTH_GAMES, "PHONE");
        add("touch.edit", CONTROLS, TOUCH, "", "Move and resize controls", ACTION,
                "Closes this menu: drag a control to move it, pinch to size it, then tap Done.", true, BOTH_GAMES,
                "PHONE");
        add("touch.group", CONTROLS, TOUCH, "", "Shown controls", TOGGLE,
                "Each group of on-screen controls on or off.", true, BOTH_GAMES, "PHONE");
        add("touch.opacity", CONTROLS, TOUCH, "LOOK", "Opacity", CHOICE,
                "How solid the on-screen controls are.", true, BOTH_GAMES, "PHONE");
        add("touch.size", CONTROLS, TOUCH, "", "Size", CHOICE, "How large the on-screen controls are.", true,
                BOTH_GAMES, "PHONE");
        add("touch.swap", CONTROLS, TOUCH, "", "Swap sides", TOGGLE,
                "For left-handed play: the D-pad or joystick on the right and A B X Y on the left. Controls you moved "
                        + "yourself stay where they are.", true, BOTH_GAMES, "PHONE");
        add("touch.hide_menus", CONTROLS, TOUCH, "", "Hide in menus", TOGGLE,
                "The D-pad or joystick, A B X Y and L R go away in menus, maps and conversations, where the stylus does "
                        + "everything, and come back after.", true, BOTH_GAMES, "PHONE");
        add("touch.vibrate", CONTROLS, TOUCH, "", "Vibration", TOGGLE, "A short buzz when you touch a control.", true,
                BOTH_GAMES, "PHONE");
        add("touch.stick_push", CONTROLS, TOUCH, "ADVANCED JOYSTICK", "Push distance", CHOICE,
                "How far the thumb goes for a full push. Short answers at once; Long gives finer control.", true,
                BOTH_GAMES, "PHONE");
        add("touch.stick_dead", CONTROLS, TOUCH, "", "Dead zone", CHOICE,
                "How far the thumb moves before Link does. Larger if he walks when you only rest your thumb.", true,
                BOTH_GAMES, "PHONE");
        add("touch.stick_follow", CONTROLS, TOUCH, "", "Follow the thumb", TOGGLE,
                "The floating joystick moves along when your thumb goes past its edge. Off: it stays where it started.",
                true, BOTH_GAMES, "PHONE");
        add("touch.stick_hide", CONTROLS, TOUCH, "", "Hide until touched", TOGGLE,
                "The floating joystick is drawn only while your thumb is on it.", true, BOTH_GAMES, "PHONE");

        // ---- ACCESSIBILITY (gathered from the other tabs: each of these settings is here only)
        add("puzzle.auto_solve", ACCESSIBILITY, MAIN, "HELP IN THE GAME", "Auto Puzzle Solve", TOGGLE,
                "With a controller, touch screen puzzles (the first sea chart, the map in Astrid's basement) solve "
                        + "themselves. Off: the pointer comes up there, to do them by hand.", false, PH, "");
        add("ship.fishing_assist", ACCESSIBILITY, MAIN, "", "Fishing assist", TOGGLE,
                "With a fish on the line, hold A: it reels, keeps the line safe and lets go in time. "
                        + "You set the hook.", false, PH, "");
        add("fight.auto_hourglass", ACCESSIBILITY, MAIN, "", "Auto hourglass", TOGGLE,
                "In the last fights, with the Phantom Sphere ready: LT on a controller (a quick tap, with Lock-on) or a tap on its icon stops "
                        + "time, the hourglass drawn for you.", false, PH, "");
        add("flute.blow", ACCESSIBILITY, MAIN, "HELP IN THE GAME", "Auto Blow", TOGGLE,
                "While you hold the flute's pipes, Link blows by himself: slide to pick a note, lift to stop.", false, ST,
                "");
        add("flute.duet", ACCESSIBILITY, MAIN, "", "Auto Duet", TOGGLE,
                "In a duet with a Lokomo, the Spirit Flute plays your part by itself. The flute's song drawer has "
                        + "the same switch.", false, ST, "");
        add("flute.buttons", ACCESSIBILITY, MAIN, "", "Flute buttons", TOGGLE,
                "Each pipe has its own button, shown on the pipes.", false, ST, "");
        add("controls.item_hold", ACCESSIBILITY, "", "Item ready (L / R)", CHOICE,
                "Hold: the item is ready while L or R is held. Toggle: a press makes it ready until the next.");
        add("display.hd_text", ACCESSIBILITY, MAIN, "TEXT AND HINTS", "HD text and menus", TOGGLE,
                "The game's dialogue as sharp, smooth text. With the OpenGL renderer, also hearts, icons, the menu bar "
                        + "and title cards.", false, BOTH_GAMES, "BETA");
        add("display.subtitles", ACCESSIBILITY, "", "Subtitles (top screen text)", TOGGLE,
                "While the top screen is hidden, its dialogue is shown on the touch screen as subtitles.");
        add("display.minimap_hints", ACCESSIBILITY, "", "Minimap hints", TOGGLE,
                "In Single, the Map and Hide buttons shown beside the minimap. Off hides them; tapping the minimap itself "
                        + "still works.");
        add("display.vehicle_hints", ACCESSIBILITY, "", "Ship and train hints", TOGGLE,
                "With a controller, your buttons beside the ship's and the train's own controls: the lever, Jump or the "
                        + "whistle, Route and Menu. On foot, a line while a boomerang is aimed at targets.");
        add("controls.button_text", ACCESSIBILITY, "", "Button names in text", TOGGLE,
                "With Button actions, the game's instructions for the stylus name the buttons that do it instead.");
        add("controls.button_icons", ACCESSIBILITY, "", "Button icons", TOGGLE,
                "Buttons as icons, by the controller in use (Xbox, PlayStation or Nintendo) or the buttons on the "
                        + "screen: in the game's text with Button names in text, and the action prompt. Off: their "
                        + "names.");
        add("display.action_prompt", ACCESSIBILITY, MAIN, "", "Action prompt", TOGGLE,
                "Speak, Read, Lift or Open over what is in front of Link, as A would do it.", false, BOTH_GAMES, "");
        add("display.prompt_style", ACCESSIBILITY, MAIN, "", "Prompt style", CHOICE,
                "How the action prompt looks: the game's own speech bubble, a smooth one, a dark one, or outlined "
                        + "words alone.", false, BOTH_GAMES, "");

        // ---- STATES and TROPHIES: their own layouts. TROPHIES on the phone: the game's own trophy list.
        add("trophies.open", TROPHIES, MAIN, "TROPHIES", "Trophies", ACTION,
                "The game's achievements, kept on this device: what is unlocked, and what is left.", true, BOTH_GAMES,
                "");

        // ---- DEV (the shared developer rows' keys, dev_menu.hpp; their labels follow the moment)
        add("dev.sandbox", DEV, MAIN, "DEVELOPER (TESTING ONLY)", "Dev sandbox", BUTTONS,
                "Start the game again on a 100% save. Your own save is not touched.", false, BOTH_GAMES, "");
        add("dev.sandbox_saves", DEV, MAIN, "", "Story saves", STEPPER,
                "A save at each point of the game (dev/saves/). The arrows only pick one; Load asks first, then starts the game again on it in the dev sandbox.",
                false, BOTH_GAMES, "");
        add("dev.states", DEV, MAIN, "", "Dev states", BUTTONS,
                "A save state of this moment kept apart from your slots, and the newest one back.", false, BOTH_GAMES,
                "");
        add("dev.jump", DEV, MAIN, "TEST STATES", "Jump to (test states)", STEPPER,
                "The arrows only pick a test state; Load (or A) loads it.", false, BOTH_GAMES, "");
        add("dev.overlay", DEV, MAIN, "DEBUG", "Debug overlay", TOGGLE,
                "Shows the renderer, the timing and where Link is.", false, BOTH_GAMES, "");
        add("dev.speed", DEV, MAIN, "", "Game speed", CHOICE, "Run the game at 1x, 2x, 4x, or as fast as it can.",
                false, BOTH_GAMES, "");
        add("info.unpaced", DEV, MAIN, "", "Unpaced (testing only)", TOGGLE,
                "No 60 fps limit and no sound: the game runs as fast as this device can. Gameplay bugs may happen. "
                        + "Not kept: every start is paced again.", false, BOTH_GAMES, "SESSION");
        add("dev.hold", DEV, MAIN, "", "Pause / Hold", TOGGLE, "Pause the game to look, or step it a frame at a time.",
                true, BOTH_GAMES, "PHONE");
        add("dev.step", DEV, MAIN, "", "Frame step", ACTION, "One frame forward, while held.", true, BOTH_GAMES,
                "PHONE");
        add("dev.actions", DEV, MAIN, "", "Debug", BUTTONS,
                "Debug save keeps this moment as the debug state; Debug load goes back to it (asking first).", false,
                BOTH_GAMES, "");
        add("dev.warp", DEV, MAIN, "WARP", "Warp to (at the next exit)", STEPPER,
                "The arrows only pick a place; the button below (or A) arms the warp, taken at the next exit.", false, BOTH_GAMES, "");
        add("dev.warp_place", DEV, MAIN, "", "Warp: map and entrance", BUTTONS, "The map in that place.", false,
                BOTH_GAMES, "");

        // ---- INFO
        add("info.buttons", INFO, "HELP", "Buttons outside this menu", INFO_ROW, "");
        add("info.menu", INFO, "", "In this menu", INFO_ROW, "");
        add("info.build", INFO, "THIS GAME", "Version", INFO_ROW, "");
        add("info.rom", INFO, "", "Game", INFO_ROW, "");
        add("info.dev", INFO, MAIN, "TESTING", "Developer tab", TOGGLE,
                "Shows the DEV tab: the dev sandbox, story saves, test states, warps and the debug overlay. For "
                        + "testing only: gameplay bugs may happen there. Kept until you turn it off.", false,
                BOTH_GAMES, "");
    }

    /**
     * The PC's rows the phone leaves out, and why (MenuRowsTest: every other PC row must be here too). The dev rows
     * not here that the PC has: the phone's developer section is its own (dev_menu.hpp's rows that need a file
     * browser or a keyboard).
     */
    static final String[][] PC_ONLY = {
            {"game.continue", "the phone continues from its start screen (Continue there)"},
            {"graphics.vsync", "Android shows whole pictures whatever the game asks: there is no tearing to stop"},
            {"game.mute_background", "a phone game stops when another app is in front"},
            {"controls.mouse", "a phone has a touchscreen, not a mouse"},
            {"display.fullscreen", "a phone game is always full screen"},
            {"display.minimap_edit", "the phone moves the minimap with a finger, or with Move and resize controls (Touch controls)"},
            {"controls.key_layout", "keyboard keys: the PC launcher sets them for the phone"},
            {"controls.key_page", "keyboard keys: the PC launcher sets them for the phone"},
            {"bind.key.", "keyboard keys: the PC launcher sets them for the phone"},
            {"controls.mouse_cursor", "PC only: a phone shows no mouse cursor over the game"},
            {"controls.wheel_cycle", "PC only: a phone has a touchscreen, not a mouse wheel"},
            {"bind.pad.cursor", "PC only: as the Mouse cursor row"},
            {"bind.cursor", "PC only: as the Mouse cursor row"},
            {"bind.pad.center", "PC only: as the Mouse cursor row"},
            {"bind.center", "PC only: as the Mouse cursor row"},
            {"bind.item.", "PC only: keyboard item keys; a phone has no keyboard"},
            {"bind.pad.save", "PC only: the phone saves a state from its menu"},
            {"bind.pad.load", "PC only: the phone loads a state from its menu"},
            {"bind.pad.lid", "PC only: the phone has the Lid button on the touch screen"},
            {"bind.pad.shout", "PC only: the phone has the Mic button on the touch screen"},
            {"bind.blow", "the phone has its microphone and the Blow button on the touch screen"},
            {"bind.lid", "the phone has the Lid button on the touch screen"},
            {"bind.zelda", "the phone has the ZELDA button on the touch screen"},
            {"bind.key_reset", "keyboard keys: the PC launcher sets them for the phone"},
            {"dev.sandbox_file1", "the story save's files: the PC's file paths"},
            {"dev.sandbox_file2", "the story save's files: the PC's file paths"},
            {"dev.state_list", "the dev state list: keep and delete are the PC's (its files)"},
            {"dev.flag_diff", "the flag diff writes to the PC's log"},
    };

    /** A PC row's reason for not being on the phone, or null. */
    static String pcOnlyReason(String key) {
        for (String[] p : PC_ONLY)
            if (key.equals(p[0]) || (p[0].endsWith(".") && key.startsWith(p[0]))) return p[1];
        return null;
    }

    /** The row with this key (the phone builds its rows by key: a key not here is a mistake). */
    static Row get(String key) {
        for (Row r : ROWS)
            if (r.key.equals(key)) return r;
        throw new IllegalArgumentException("no menu row " + key);
    }

    /** Every row, in order. */
    static List<Row> all() { return new ArrayList<>(ROWS); }

    /** A tab's rows (a page of it) for this game, in order. */
    static List<Row> rows(int tab, String page, boolean ph, boolean st) {
        final List<Row> out = new ArrayList<>();
        for (Row r : ROWS)
            if (r.tab == tab && r.page.equals(page) && r.inGame(ph, st)) out.add(r);
        return out;
    }
}
