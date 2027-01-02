// The in-game menu's rows, as data (both games, one list): which tab and section each is in, its label, its help, its
// kind (a switch, a choice, an action...), its choices and the one in use, and what changing it does (when it applies,
// where it is kept). The PC menu (menu.hpp) lays these out and draws them; the phone's menu (GameMenu.java) shows the
// same tabs, labels and order (engine/tests/test_menu_model.cpp checks the list against menu_manifest.txt).
//
// Nothing here draws, reads files or knows SDL: build_rows() is a pure function of the menu's state (MenuState), so a
// test can walk every row of both games.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "autosave.hpp"
#include "setting_defaults.hpp"
#include "achievement_view.hpp"
#include "button_icons.hpp"
#include "button_map.hpp"
#include "dev_menu.hpp"
#include "layout.hpp"

namespace ntr {

constexpr int kStateSlots = 12;
constexpr int kStateCards = kStateSlots + kAutosaves;  // States: the slots, then the autosaves (load only)

// The game the menu is for: the rows only one game has (the ship, the train, the Spirit Flute) follow it.
enum class MenuGame { PhantomHourglass, SpiritTracks };

// What the menu shows and changes (the main thread builds it from the settings; the game thread draws from a copy).
struct MenuState {
    ntr::Layout layout = ntr::Layout::Bottom;
    bool gpu = false;          // the GPU (OpenGL) renderer, else the software one
    int scale = 4;             // the GPU renderer's internal resolution: 2, 4, 6 or 8
    bool smooth = false;       // smooth instead of sharp pixels
    bool fps = false;          // FPS counter
    bool fullscreen = false;
    bool gpu_failed = false;   // the GPU renderer could not start (the game is on the software one)
    int slot = 1;              // the save state slot chosen (1-12; in States also 13-15, an autosave)
    std::array<std::string, kStateCards> slot_time{};  // when each slot was saved ("" = empty)
    int fps_corner = 1;        // the FPS counter's corner of the picture (0 top left .. 3 bottom right)
    std::string resume_time;   // when the resume state (Continue) was written ("" = none)
    bool stick = false;        // a gamepad's left stick moves Link as an analog stick (else it is the D-pad)
    bool wide = false;         // widescreen (GPU and Compute renderers)
    int wide_mode = 1;         // with wide: 1 16:9, 2 21:9, 3 16:10
    int textures = 0;          // 3D texture filter (OpenGL renderer): 0 Off, 1 Smooth, 2..4 xBR 2x..4x, 5..7 HQ2x..4x
    int fixes = 0;             // 3D fixes, bits: 1 fewer seams (GPU renderer), 2 stable textures
    bool interp = false;       // 3D at 60 fps by blending the game's 30 fps 3D (synced with frame_rate > 0)
    int frame_rate = 0;        // 3D frame rate: 0 Off, 1 60, 2 120, 3 144, 4 165, 5 240
    bool vsync = false;        // PC: the picture waits for the monitor's refresh (vsync.hpp)
    bool smooth_cuts = false;  // Smooth camera cuts within the same place (0.7 s move)
    int cinema_bars = 0;       // Cinema bars on the 3D view: 0 Off, 1 Cutscenes, 2 Always
    int cinema_dof = 0;        // Depth of field (OpenGL renderer): 0 Off, 1 Cutscenes, 2 Always
    bool rt_light = false;     // Real-time lighting (OpenGL renderer): sun shadows and light from flames/magic
    int contact_shadows = 0;   // Contact shadows / AO (OpenGL renderer): 0 Off, 1 Soft, 2 Strong
    int glow = 0;              // Glow / bloom (OpenGL renderer): 0 Off, 1 Soft, 2 Strong
    int screen_filter = 0;     // Post-processing screen filter (ScreenFilter, screen_filter.hpp): 0 None..10 DsColour
    int filter_strength = 100; // Screen filter strength percent: 0..100 (default 100)
    int upscaler = 0;          // Spatial upscaler (Upscaler, upscaler.hpp): 0 Off, 1 FSR, 2 GSR
    int upscaler_sharpness = 50; // Upscaler sharpness percent: 0..100 (default 50)
    int master_volume = 100;   // Master audio volume percent: 0..100 (default 100)
    int music_volume = 100, sfx_volume = 100, beep_volume = 100;  // the same for songs, effects, the low health beep
    bool mute_background = false;  // no sound while another program has the keyboard
    int audio_mode = 0;        // Enhanced audio: 0 Off, 1 Stereo, 2 Headphones, 3 5.1, 4 7.1
    int audio_quality = 0;     // ...its rate: 0 48 kHz, 1 96 kHz
    int music = 0;             // 0 the game's, 1 enhanced, 2 the player's own files
    int music_made = 0, music_all = 0;  // the enhanced songs: how many are there
    bool compute = false;      // with gpu: the compute-shader renderer (texture filtering is unavailable)
    int language = -1;         // DS firmware language: -1 auto (system locale), 1 EN, 2 FR, 3 DE, 4 IT, 5 ES
    int clock = -1;            // DS clock (Runtime::set_clock): -1 Real (local time), 0-23 at that hour
    int clock_days = 0;        // that many days after today (with an hour only; Real: 0)
    bool europe = false;       // a Europe ROM (AZEP, BKIP): also carries German and Italian
    bool hd_text = false;      // the dialogue in a vector font; GPU renderers: hearts, icons, menu bars and title cards as our own drawings
    int mouse = 0;             // where the mouse may go during play (MouseFrame): 0 free, 1 while drawing, 2 on screen
    bool unpaced = false;      // developer option (testing only): no frame limit; not saved
    int autosave = kAutosaveDefault;  // minutes of play between autosaves (kAutosaveMinutes; 0: off)
    int mouse_cursor = 0;      // the system's cursor over the game (mouse_cursor.hpp): 0 shown, 1 hidden while playing
    bool menu_pause = true;    // the game waits while the menu is open (off: it runs on behind it)
    bool dev_tab = false;      // the DEV tab shown (dev=1 in settings.ini; --dev shows it for one run too)
    bool subtitles = false;    // Top screen dialogue replicated as subtitles on touch screen
    bool one_camera = false;   // a boss fight over both screens as one picture ("Two-screen scenes": single_screen.hpp)
    bool single_one_camera = true;  // ...in the Single layout: every two-screen scene (the same row, its own choice)
    bool minimap = true;       // the screen not shown, small in a corner (minimap.hpp); its row also opens its edit mode
    bool minimap_hints = true; // the hints beside it in Single ("Map", "Hide")
    bool vehicle_hints = true; // the buttons' names beside the ship's or the train's controls
    bool trophy_popups = true; // the banner as an achievement is unlocked (Phantom Hourglass)
    bool vehicle_reset = false;  // "Reset all buttons and keys" chosen: the train's or the ship's own (vehicle_binds.hpp) too
    ntr::ButtonMap buttons = ntr::default_button_map();  // the pad editor's map (Controls: Gamepad buttons, Keyboard keys)
    // The controller in use: its face buttons' own letters (bottom, right, left, top; SDL_GamepadButtonLabel: 1 A, 2 B,
    // 3 X, 4 Y, 5 Cross, 6 Circle, 7 Square, 8 Triangle, 0 unknown). The footer and the bindings name the buttons so.
    std::array<int, 4> pad_face{1, 2, 3, 4};
    icons::Family pad_family = icons::Family::Xbox;  // ...and whose icons it has (pad_icons.hpp)
    // Trophies: the icons' download (trophy_icons.hpp). A RetroAchievements Web API key saved; the download's state
    // (TrophyDownload::State), how far it is, and the trophies it found no badge for. trophy_icons_ok: it can run here.
    bool trophy_key = false, trophy_icons_ok = false;
    int icons_state = 0, icons_done = 0, icons_total = 0, icons_missing = 0;
    int pad_mode = 0;          // the controls: 0 Auto (a controller in use: the pointer, no on-screen buttons), 1 Controller, 2 Touch
    int pointer_speed = 1;     // the controller's pointer (pointer.hpp): 0 Slow, 1 Normal, 2 Fast
    int virtual_stylus = 1;    // when the controller's pointer comes up (input_mode.hpp): 0 Off, 1 Fallback, 2 Always
    bool choice_select = true;  // a conversation's choices with the D-pad / stick and A (choice_select.hpp)
    bool start_hold = false;    // holding Start for 1.5 s opens this menu; a tap passes Start to the game (start_hold.hpp)
    bool pad_play = true;      // Button actions: the game's actions on the buttons (<game>_actions.hpp)
    int train = 7;             // Spirit Tracks: the train's controls (st_train.hpp), bits: 1 on, 2 reverse detent, 4 queued switches
    bool auto_duet = false;    // Spirit Tracks: the Spirit Flute plays the player's part of a Lokomo duet (st_hooks.hpp)
    bool auto_blow = true;     // Spirit Tracks: holding the flute's pipes blows by itself (st_hooks.hpp; no microphone)
    int flute_song = 0;        // Spirit Tracks: the song the "Play a song" row plays (FluteSong: while the flute is out)
    int train_speed = 0;       // Spirit Tracks: Train speed, 0 Normal, 1 1.5x, 2 2x (st_train.hpp)
    int boat = 1;              // Phantom Hourglass: the ship's controls (ph_boat.hpp), bits: 1 on
    // Phantom Hourglass's options (all Off / Normal at first; the USA release's addresses for sailing speed, the free
    // camera and the action prompt: ph_assist.hpp, ph_freecam.hpp, ph_prompt.hpp):
    int sail_speed = 0;        // Sailing speed: 0 Normal, 1 1.5x, 2 2x
    bool sea_cam_invert = false;  // the sea camera turns the other way (ph_boat.hpp)
    bool fishing_assist = false;  // A held plays the fish once it is hooked (ph_minigames.hpp)
    bool auto_hourglass = false;  // the last fights' Phantom Sphere drawn by itself (ph_sphere.hpp)
    bool auto_puzzles = kAutoPuzzlesDefault;  // Auto Puzzle Solve (setting_defaults.hpp)
    bool goron_direct = false;    // Gongoron on buttons (gongoron_ph.hpp)
    bool free_sailing = true;     // Phantom Hourglass: direct free sailing (ph_sailing.hpp; USA only)
    bool sailing_calls = false;   // Linebeck's sailing calls with it on (ph_sea_calls.hpp)
    bool free_cam = false;     // the right stick orbits the camera on land
    bool adventure_menu = true;   // the game's Menu button, Select and the bar's Collection open one menu with tabs
    bool rumble = false;       // the controller rumbles when Link is hurt
    bool action_prompt = false;  // Speak / Read / Lift / Open over what is in front of Link
    int prompt_style = 0;        // ... its look (prompt::Style, action_prompt.hpp)
    // Both games: the game's stylus instructions name the player's keys and buttons (ph_dialogue.hpp, st_dialogue.hpp).
    // button_text_rules: the game has rules for it (Spirit Tracks: st::dialogue::has_rules()); without, no row.
    bool button_text = false;
    bool button_text_rules = true;
    // Both games: buttons and keys shown as icons instead of their names (button_icons.hpp).
    bool button_icons = true;
    // Spirit Tracks: Phantom Zelda's controls (st_zelda.hpp): 0 Drawn path (the DS's), 1 Free move, 2 Direct
    // (phantom_control.hpp); zelda_ok: the USA release (else the row is greyed and stays on Drawn path).
    int zelda_move = 0;
    bool zelda_ok = false;
    int aim_mode = 0;  // Item aiming: 0 Item-aware (item_aim.hpp), 1 Classic pointer, 2 Targets (item_targets.hpp), 3 One button (one_button.hpp)
    int aim_speed = 2;  // Aim speed: 0..4 (the stick drawing a path or moving the reticle; item_aim.hpp)
    int item_hold = 0;  // Item hold: 0 Hold (L / R held), 1 Toggle (a press holds the item ready until the next)
    int bombchu_mode = 0;  // Bombchu (Phantom Hourglass): 0 Draw a route, 1 Drive it
    bool lock_on = false;     // LT held keeps Link facing an enemy (ph_lock.hpp, st_lock.hpp)
    bool quick_cycle = true;  // D-pad Left/Right quick-cycle through unlocked items on foot (quick_wheel.hpp)
    int wheel_cycle = 0;      // Mouse wheel picks items on foot: 0 Off, 1 On, 2 Reversed (quick_wheel.hpp)
    bool rom_patched = false;  // a patched ROM whose own code plays Link (Button actions off; not one they take over from)
    AchievementsSnapshot achievements{};  // the Trophies tab (empty: the game has none yet, "Coming soon")
    // Developer only (--dev or dev=1 in settings.ini; never shown to players): the Dev tab's shared rows (the test
    // state library, the debug rows, the warp; dev_menu.hpp). A choice there gives MenuResult::Dev, with dev.action.
    ntr::dev::State dev;
    // What the Info tab reads out (set by the program; nothing here changes them).
    MenuGame game = MenuGame::PhantomHourglass;
    std::string build;         // the build's label ("v0.4.2 (abc1234)"; "" unknown)
    std::string rom_name;      // the ROM in use ("USA (AZEE)")
    int latest_slot = 0;       // States: the slot saved last, by its file (1-12, 0: none; slot_time has no year)
    int link_clothes = 0;      // Link's clothes (OpenGL and Compute): 0 Original, 1 Red, 2 Blue, 3 Purple (ST only)
    bool link_clothes_ok = true;  // the ROM had the costume textures (false: row greyed out)
    // Spirit Tracks: Link's outfit (st_outfit.hpp): 0 As in the story, 1 Green clothes, 2 Engineer's uniform.
    // link_outfit_ok: release has verified HasRecruitUniform() addresses (else greyed out).
    int link_outfit = 0;
    bool link_outfit_ok = false;
    bool stretch = false;      // stretch the picture to fill the whole window instead of keeping its shape
    bool flute_buttons = false;    // Per-pipe flute buttons & prompts (Off by default)
    bool flute_buttons_ok = true;  // False on releases without flute hooks (greys out the row)
    int text_speed = 0;        // Text speed: 0 as on the DS, 1 Fast, 2 Faster (text_speed.hpp)
    bool dizziness = true;     // Dizziness: rolls or spins in a row leave Link dazed, as on the DS
    bool hero_mode = false;    // Hero Mode (PH): double damage to Link, no recovery-heart world drops
    bool cannon_assist = false;  // Cannon aim assist (cannon_aim.hpp)
};

// The pictures the menu can show from the player's own ROM (rom_art.hpp), as the presenter's UI images (slot = the
// index here). A picture missing (no ROM art): the menu draws its own instead.
enum MenuArtSlot { kArtEmblem0, kArtEmblem1, kArtEmblem2, kArtCursor, kArtSection0, kArtSection1, kArtSlots };
struct MenuArt {
    std::array<int, kArtSlots> w{}, h{};  // each picture's size in its own pixels (0: none)
    // The section heads the section pictures go beside ("TRAIN"; "": none).
    std::array<std::string, 2> section{};
    bool has(int slot) const { return slot >= 0 && slot < kArtSlots && w[size_t(slot)] > 0 && h[size_t(slot)] > 0; }
    // The emblem's frames, shown in turn (the hourglass's sand); 0: none.
    int emblem_frames() const { return has(kArtEmblem0) ? has(kArtEmblem1) ? has(kArtEmblem2) ? 3 : 2 : 1 : 0; }
    // The player's trophy icons (trophy_icons.hpp), one picture in the presenter's slot kArtTrophyIcons: its grid of
    // cells, and each trophy's cell by its number (-1 none; lock_cell: its locked look).
    static constexpr int kArtTrophyIcons = 7;  // (6: the action prompt's bubble, action_prompt.hpp)
    static constexpr int kTrophyCell = 64;  // (a cell's side, in its own pixels: TrophyIcons::kCell)
    int trophy_cols = 0, trophy_rows = 0;
    std::vector<int> trophy_cell, trophy_lock_cell;
    int trophy_icon(int number, bool locked) const {
        const std::vector<int>& v = locked ? trophy_lock_cell : trophy_cell;
        return number >= 0 && size_t(number) < v.size() ? v[size_t(number)] : -1;
    }
};

enum class MenuResult { None, Changed, Quit, SaveState, LoadState, Continue, ResetAchievements, ReportBug, Dev,
                        MinimapEdit, FluteSong, Close, TrophyKey, TrophyIcons,  // (MinimapEdit: the menu closes into the minimap's edit mode)
                        PulseLid };  // (PulseLid: the menu closes and the DS's lid is shut for a moment)

// The tabs, in the order shown (L / R). Dev only with the developer flag.
enum class MenuTab { Game, Display, Graphics, Audio, Controls, Accessibility, States, Trophies, Dev, Info, Count };
constexpr int kMenuTabs = int(MenuTab::Count);
const char* menu_tab_name(MenuTab t);  // ("GAME", "DISPLAY"...)
const char* menu_tab_intro(MenuTab t);  // the tab's one line (the help pane's foot)
bool menu_tab_shown(MenuTab t, const MenuState& s);

// A tab's own pages: the Controls tab's two binding lists open from rows on it.
enum class MenuPage { Main, PadButtons, KeyboardKeys };

// The kinds of row.
enum class RowKind {
    Toggle,   // Off / On: a switch (Left / Right set it, A flips it)
    Choice,   // one of a list: a value chip (Left / Right step it, A opens the list)
    Slider,   // a level: a bar and its number (Left / Right step it, the mouse drags it)
    Action,   // A does it (a verb at the right when focused)
    Buttons,  // a few actions side by side (developer rows): Left / Right pick one, A does it
    Stepper,  // a staged pick (a song, a test state): Left / Right change the pick only, A does its action
    Capture,  // a binding: A waits for the new button or key
    Page,     // A opens one of the tab's pages
    Info,     // a read-out, not focusable
};

// When a change is seen, and where it is kept (the help pane's last lines).
enum class Applies { AtOnce, NextLaunch, Session, Action, Nothing };
enum class Kept { Settings, Session, Nothing, OwnFile };

// The stable ids of the rows (never an index: rows come and go with the game and the device).
enum MenuRowId {
    kRowResume, kRowContinue, kRowReport, kRowQuit, kRowLanguage, kRowMenuPause, kRowClock, kRowClockNext, kRowShip, kRowTrain, kRowTrainDetent, kRowTrainQueue,
    kRowAutoDuet, kRowAutoBlow, kRowFluteButtons, kRowFluteSong, kRowLid,
    kRowScreen, kRowFullscreen, kRowStretch, kRowPicture, kRowHdText, kRowSubtitles, kRowMinimap, kRowMinimapHints, kRowVehicleHints, kRowMinimapEdit, kRowFps, kRowTrophyPopups,
    kRowRenderer, kRowResolution, kRowTextures, kRowFixes, kRowFrameRate, kRowSmoothCuts, kRowWide, kRowCinemaBars, kRowCinemaDof, kRowRtLight, kRowContactShadows, kRowGlow,
    kRowPadMode, kRowPadPlay, kRowStick, kRowPointerSpeed, kRowVirtualStylus, kRowChoiceSelect, kRowStartHold, kRowAimMode, kRowAimSpeed, kRowBombchuMode, kRowItemHold, kRowItemReady, kRowCannonAssist,
    kRowPadLayout, kRowPadPage, kRowKeyLayout, kRowKeyPage, kRowBindReset,
    kRowPadBind0, kRowPadBindLast = kRowPadBind0 + kPadSlots - 1, kRowPadReset,
    kRowKeyBind0, kRowKeyBindLast = kRowKeyBind0 + kDsButtons - 1, kRowKeyBlow, kRowKeyLid, kRowKeyReset,
    kRowDev0, kRowDevLast = kRowDev0 + ntr::dev::kRowCount - 1,
    kRowInfoBuild, kRowInfoRom, kRowInfoButtons, kRowInfoMenu, kRowUnpaced, kRowDevTab,
    kRowSailSpeed, kRowSeaCam, kRowFreeSailing, kRowFreeCam, kRowRumble, kRowActionPrompt, kRowButtonText, kRowButtonIcons,
    kRowZeldaMove, kRowKeyZelda, kRowTwoScreen, kRowPromptStyle, kRowAdventureMenu,
    kRowVsync, kRowAutosave,
    kRowMouse, kRowScreenFilter, kRowFilterStrength, kRowUpscaler, kRowUpscalerSharpness, kRowLinkOutfit, kRowMasterVolume, kRowMusicVolume, kRowSfxVolume, kRowBeepVolume, kRowMuteBackground, kRowAudioReset, kRowTextSpeed, kRowDizziness, kRowHeroMode, kRowQuickCycle, kRowFishing, kRowGoron, kRowLockOn, kRowAutoHourglass, kRowAutoPuzzles,
    kRowSailingCalls,
    kRowMouseCursor, kRowKeyCursor, kRowKeyCenter,
    kRowWheelCycle,
    kRowKeyItem0, kRowKeyItemLast = kRowKeyItem0 + kMaxItemKeys - 1,
    kRowAudioMode, kRowAudioQuality, kRowMusic,
    kRowLinkClothes,
    kRowTrainSpeed,
    kMenuRowCount
};

// A gamepad binding row's capture number (menu_detail.hpp's capture_of): the DS button, or kCapturePort on for the
// screen swap and the blow (button_map.hpp's PadSlot; the numbers between are keys of the keyboard page).
constexpr int kCaptureCenter = kDsButtons + 4 + kMaxItemKeys;  // (the keyboard page's Recenter mouse)
constexpr int kCapturePort = kCaptureCenter + 1;
constexpr int pad_capture(int slot) { return slot < kDsButtons ? slot : slot - kDsButtons + kCapturePort; }

struct MenuRow {
    int id = -1;
    const char* key = "";       // a stable name ("display.screen": tests, the manifest, the phone's mirror)
    std::string section;        // the section head it is under ("" : under the one before)
    std::string label;
    std::string help;           // what it changes, in a sentence or two
    std::string reason;         // why it can't be used now ("" : it can)
    RowKind kind = RowKind::Info;
    std::vector<std::string> choices;
    int chosen = -1;            // the choice in use (-1: none lit)
    std::vector<bool> enabled;  // per choice
    std::string value;          // Info: the read-out; Capture: what it is bound to; Stepper: the pick
    std::string verb;           // Action / Stepper / Page: what A does ("Resume", "Load", "Open")
    std::string badge;          // "RESTART", "TEST", "SESSION", "BETA", "PC" ("" : none)
    Applies applies = Applies::AtOnce;
    Kept kept = Kept::Settings;
    bool danger = false;        // drawn in red (and it has a question, below)
    std::string confirm;        // the modal's question: A asks it first, Cancel chosen (empty: A acts at once)
    std::string confirm_verb;   // its button ("Quit")
    bool usable() const { return reason.empty(); }
    bool focusable() const { return kind != RowKind::Info; }
};

// The rows of a tab (or a page of it), in order, the ones this game and this device have. `capture`: the binding waiting
// for its button (-1: none). States and Trophies have no rows (their own layouts).
// A gamepad button (kPad*) as the controller in use names it: a face button by its letter ("A", "Cross"; else
// "Bottom"...), the others as pad_short ("LB", "Start", "D-Up").
std::string pad_label(const std::array<int, 4>& face, int pad);

std::vector<MenuRow> build_rows(const MenuState& s, MenuTab tab, MenuPage page, int capture = -1);
// A row's choice: changes `s`, and says what the program must do. Choice rows take a choice index; Toggle 0 / 1;
// Action, Page and Capture ignore it (Page and Capture are the menu's own: None); Buttons and Stepper take the chip's
// index as in dev_menu.hpp.
MenuResult choose_row(int id, int choice, MenuState& s);

// The words shown for a scancode (the menu sets this to SDL's names; tests leave the default "Key 42").
extern std::string (*menu_key_name)(int scancode);

// The help pane's "Applies" and "Kept" lines.
const char* applies_text(Applies a);
const char* kept_text(Kept k);

}  // namespace ntr
