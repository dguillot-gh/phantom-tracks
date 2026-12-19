// The in-game menu's rows (menu_model.hpp).
#include "menu_model.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <iterator>
#include <string>

namespace ntr {

namespace {

std::string default_key_name(int scancode) { return scancode ? "Key " + std::to_string(scancode) : std::string("-"); }

// The DS clock's hour as the row shows it: the one chosen, or (Real) the computer's now, where the arrows start from.
int clock_hour(const MenuState& s) {
    if (s.clock >= 0 && s.clock <= 23) return s.clock;
    const std::time_t now = std::time(nullptr);
    const std::tm* local = std::localtime(&now);
    return local ? local->tm_hour : 12;
}

// The binding rows' and the developer rows' keys (each row's own: the manifest's, and the phone's mirror's).
const char* const kPadBindKeys[kDsButtons] = {"bind.pad.a", "bind.pad.b", "bind.pad.x", "bind.pad.y",
                                              "bind.pad.l", "bind.pad.r", "bind.pad.start", "bind.pad.select",
                                              "bind.pad.up", "bind.pad.down", "bind.pad.left", "bind.pad.right"};
const char* const kKeyBindKeys[kDsButtons] = {"bind.key.a", "bind.key.b", "bind.key.x", "bind.key.y",
                                              "bind.key.l", "bind.key.r", "bind.key.start", "bind.key.select",
                                              "bind.key.up", "bind.key.down", "bind.key.left", "bind.key.right"};
const char* const kDevKeys[ntr::dev::kRowCount] = {
    "dev.sandbox", "dev.sandbox_saves", "dev.sandbox_file1", "dev.sandbox_file2", "dev.states", "dev.state_list",
    "dev.jump",    "dev.overlay",       "dev.speed",         "dev.actions",       "dev.flag_diff", "dev.warp",
    "dev.warp_place"};
static_assert(ntr::dev::kRowCount == 13, "a developer row added: give it its key here (dev_menu.hpp's order)");

constexpr int kScales[] = {2, 4, 6, 8};
constexpr int kWideModes[] = {0, 3, 1, 2};            // the Widescreen row: 4:3 (off), 16:10, 16:9, 21:9
constexpr int kAutosaveMinutes[] = {0, 5, 10, 15, 30};
constexpr int kUsaLanguages[] = {-1, 1, 2, 5};        // Auto, English, French, Spanish (AZEE, BKIE)
constexpr int kEurLanguages[] = {-1, 1, 2, 3, 4, 5};  // ...and German, Italian (AZEP, BKIP)
const char* const kSongs[5] = {"Song of Awakening", "Song of Healing", "Song of Birds", "Song of Light",
                               "Song of Discovery"};

MenuRow toggle(int id, const char* key, std::string label, bool on, std::string help) {
    MenuRow r;
    r.id = id, r.key = key, r.label = std::move(label), r.help = std::move(help);
    r.kind = RowKind::Toggle;
    r.choices = {"Off", "On"};
    r.chosen = on ? 1 : 0;
    r.enabled = {true, true};
    return r;
}

MenuRow choice(int id, const char* key, std::string label, std::vector<std::string> choices, int chosen,
               std::string help, std::vector<bool> enabled = {}) {
    MenuRow r;
    r.id = id, r.key = key, r.label = std::move(label), r.help = std::move(help);
    r.kind = RowKind::Choice;
    if (enabled.empty()) enabled.assign(choices.size(), true);
    r.choices = std::move(choices);
    r.enabled = std::move(enabled);
    r.chosen = chosen;
    return r;
}

MenuRow action(int id, const char* key, std::string label, std::string verb, std::string help,
               Applies applies = Applies::Action) {
    MenuRow r;
    r.id = id, r.key = key, r.label = std::move(label), r.help = std::move(help), r.verb = std::move(verb);
    r.kind = RowKind::Action;
    r.choices = {r.verb};
    r.enabled = {true};
    r.applies = applies;
    r.kept = Kept::Nothing;
    return r;
}

MenuRow info(int id, const char* key, std::string label, std::string value) {
    MenuRow r;
    r.id = id, r.key = key, r.label = std::move(label), r.value = std::move(value);
    r.kind = RowKind::Info;
    r.applies = Applies::Nothing;
    r.kept = Kept::Nothing;
    return r;
}

std::string binding_text(const ButtonMap& m, int ds, bool keys, const std::array<int, 4>& face) {
    if (!keys) {
        // (a face button: its letter on this controller, and where it is, as the letters move between controllers)
        const int p = m.pad[size_t(ds)];
        const std::string word = pad_label(face, p);
        if (p >= kPadSouth && p <= kPadNorth && word != pad_short(p)) {
            std::string where = pad_short(p);
            where[0] = char(where[0] - 'A' + 'a');
            return word + " (" + where + ")";
        }
        return word;
    }
    std::string t = menu_key_name(m.key[size_t(ds)]);
    if (ds == kDsSelect && m.select_key2) t += ", " + menu_key_name(m.select_key2);
    return t;
}

void game_rows(const MenuState& s, std::vector<MenuRow>& out) {
    const bool ph = s.game == MenuGame::PhantomHourglass;
    {
        MenuRow r = action(kRowResume, "game.resume", "Resume", "Resume", "Back to the game. Nothing is changed.",
                           Applies::Nothing);
        r.section = "PLAY";
        out.push_back(std::move(r));
    }
    {
        MenuRow r = action(kRowContinue, "game.continue", "Continue",
                           "Load",
                           s.resume_time.empty()
                               ? "Loads the moment you last quit or left the game. There is none yet: it is written "
                                 "when you quit."
                               : "Loads the moment you last quit (" + s.resume_time +
                                     "). What you did since the last save state is lost.");
        if (s.resume_time.empty()) r.reason = "Nothing to continue yet: it is written when you quit.";
        else r.value = s.resume_time;
        out.push_back(std::move(r));
    }
    out.push_back(action(kRowReport, "game.report", "Report a bug", "Report",
                         "Saves the moment, writes a report with the log and opens the issue page, so you can say "
                         "what went wrong. Leaves full screen."));
    {
        MenuRow r = action(kRowQuit, "game.quit", "Quit the game", "Quit",
                           "Closes the game. Where you are is kept: Continue (or F9) brings you back here.");
        r.danger = true;
        r.confirm = "Quit the game? Continue brings you back to this moment.";
        r.confirm_verb = "Quit";
        out.push_back(std::move(r));
    }
    {
        const int* codes = s.europe ? kEurLanguages : kUsaLanguages;
        const int count = s.europe ? 6 : 4;
        int chosen = -1;
        for (int i = 0; i < count; i++)
            if (codes[i] == s.language) chosen = i;
        std::vector<std::string> names = s.europe
            ? std::vector<std::string>{"Auto", "English", "French", "German", "Italian", "Spanish"}
            : std::vector<std::string>{"Auto", "English", "French", "Spanish"};
        MenuRow r = choice(kRowLanguage, "game.language", "Language", names, chosen,
                           "The language the game speaks. Auto follows your system. The game reads it as it starts, "
                           "so it applies on the next launch (not Continue).");
        r.section = "GAME";
        r.badge = "RESTART";
        r.applies = Applies::NextLaunch;
        out.push_back(std::move(r));
    }
    out.push_back(action(kRowLid, "game.lid", "Close and open the DS lid", "Close",
                         "Back to the game with the DS shut for a moment and opened again, which puts it to sleep "
                         "and wakes it. Close the lid (Controls) holds it shut instead."));
    out.push_back(toggle(kRowMenuPause, "game.menu_pause", "Pause in this menu", s.menu_pause,
                         "The game waits while this menu is open. Off: it keeps running behind the menu, so a change "
                         "shows live (the game still gets no buttons)."));
    {
        int chosen = 0;
        for (int i = 0; i < 5; i++)
            if (s.autosave >= kAutosaveMinutes[i]) chosen = i;
        out.push_back(choice(kRowAutosave, "game.autosave", "Autosave", {"Off", "5 min", "10 min", "15 min", "30 min"},
                             chosen,
                             "Saves a state by itself after this many minutes of active play (rotates 3 autosave files "
                             "in the states folder). Off by default."));
    }
    {
        MenuRow r;
        r.id = kRowClock, r.key = "game.clock", r.label = "DS clock";
        r.kind = RowKind::Stepper;
        char buf[16];
        std::snprintf(buf, sizeof buf, "%02d:00", clock_hour(s));
        const std::string shown = s.clock >= 0 ? std::string(buf) : std::string("Real");
        r.choices = {"<", shown, ">", s.clock >= 0 ? "Real" : "Fix"};
        r.enabled = {true, false, true, true};
        r.value = shown;
        r.verb = s.clock >= 0 ? "Real" : "Fix";
        r.help = "The DS's clock (used by time-of-day events): Real follows your system clock, or Left and Right "
                 "choose an hour (00:00-23:00). A switches between Real and the chosen hour.";
        r.applies = Applies::AtOnce;
        out.push_back(std::move(r));
    }
    if (ph) {
        MenuRow r = toggle(kRowShip, "ship.controls", "Ship controller controls", (s.boat & 1) != 0,
                           "At sea, the ship on buttons, keys and the mouse: go and stop, jump, fire the cannon at the "
                           "sight, the chart and the view. On foot nothing changes.");
        r.section = "SHIP";
        out.push_back(std::move(r));
        // (faster sailing: the USA release's addresses only, ph_assist.hpp)
        r = choice(kRowSailSpeed, "ship.sail_speed", "Sailing speed", {"Normal", "1.5x", "2x"},
                   s.europe ? 0 : std::clamp(s.sail_speed, 0, 2),
                   s.europe ? "How fast the ship sails. USA release only: normal speed on this Europe ROM."
                            : "How fast the ship sails: 1.5 or 2 times its own speed.",
                   {true, !s.europe, !s.europe});
        out.push_back(std::move(r));
        out.push_back(choice(kRowSeaCam, "ship.sea_camera", "Sea camera", {"Normal", "Inverted"},
                             s.sea_cam_invert ? 1 : 0, "Which way the camera turns at sea."));
    } else {
        const bool on = (s.train & 1) != 0;
        MenuRow r = toggle(kRowTrain, "train.controls", "Train button controls", on,
                           "The train on buttons: the D-pad and X work the lever, the switch and the whistle.");
        r.section = "TRAIN";
        out.push_back(std::move(r));
        r = toggle(kRowTrainDetent, "train.detent", "Stop before reverse", (s.train & 2) != 0,
                   "Pulling the lever back stops the train at Stop first; pull again to go into reverse.");
        if (!on) r.reason = "Needs Train button controls.";
        out.push_back(std::move(r));
        r = toggle(kRowTrainQueue, "train.queue", "Choose switch ahead", (s.train & 4) != 0,
                   "Set the next track switch before you reach it: the train takes it when it gets there.");
        if (!on) r.reason = "Needs Train button controls.";
        out.push_back(std::move(r));
        r = toggle(kRowAutoDuet, "flute.duet", "Auto Duet", s.auto_duet,
                   "In a duet with a Lokomo, the Spirit Flute plays your part by itself.");
        r.section = "SPIRIT FLUTE";
        out.push_back(std::move(r));
        MenuRow song;
        song.id = kRowFluteSong, song.key = "flute.song", song.label = "Play a song";
        song.kind = RowKind::Stepper;
        const int at = std::clamp(s.flute_song, 0, 4);
        song.choices = {"<", kSongs[at], ">", "Play"};
        song.enabled = {true, false, true, true};  // (the name only shows the pick)
        song.value = kSongs[at];
        song.verb = "Play";
        song.help = "Left and Right pick a song; A plays it and closes the menu. Only while the flute is out.";
        song.applies = Applies::Action;
        song.kept = Kept::Session;
        out.push_back(std::move(song));
        // Phantom Zelda (st_zelda.hpp; the Zelda key is on the Keyboard keys page): the USA release's only.
        r = choice(kRowZeldaMove, "zelda.move", "Phantom Zelda", {"Drawn path (DS)", "Free move"},
                   s.zelda_ok ? std::clamp(s.zelda_move, 0, 1) : 0,
                   "The Zelda key (or a controller's D-pad Up) with the stick: Drawn path draws her path, Free move "
                   "hands her the stick. A tap turns the view; held, it calls her.");
        r.section = "PHANTOM ZELDA";
        if (!s.zelda_ok) {
            r.enabled = {true, false};
            r.reason = "USA release only: the DS's stylus on this Europe ROM.";
        }
        out.push_back(std::move(r));
    }
}

void display_rows(const MenuState& s, std::vector<MenuRow>& out) {
    MenuRow r = choice(kRowScreen, "display.screen", "Screen", {"Touch", "Top", "Both", "Single", "Auto"}, int(s.layout),
                       "Which DS screen fills the window: the touch screen, the top screen, both, one over the other, "
                       "Single: both made into one picture, scene by scene, or Auto: chosen dynamically from what the "
                       "game shows. With one screen the other shows as the minimap. L3 swaps them while you play; "
                       "holding L3 shows or hides the minimap.");
    r.section = "SCREENS";
    out.push_back(std::move(r));
    // (A boss fight the DS splits over both screens, as the Screen setting shows it or as one picture from one camera
    // taking in both, in any layout but Both: single_screen.hpp's one_camera_on, ntr/seam_camera.h. One camera needs a
    // GPU renderer.)
    out.push_back(choice(kRowTwoScreen, "display.two_screen", "Two-screen scenes", {"Two halves", "One camera"},
                         s.one_camera ? 1 : 0,
                         "A boss fight on both screens: as the Screen setting shows it, or as one wide picture from "
                         "one camera, the HUD at its edges, whatever the Screen setting but Both (needs OpenGL)."));
#ifndef __SWITCH__
    r = toggle(kRowFullscreen, "display.fullscreen", "Fullscreen", s.fullscreen,
               "The game fills the whole display. F11 or Alt+Enter does it too.");
    r.badge = "PC";
    out.push_back(std::move(r));
#endif
    r = choice(kRowPicture, "display.picture", "Picture", {"Sharp", "Smooth"}, s.smooth ? 1 : 0,
               "Sharp keeps the DS's pixels square; Smooth blends them as they are scaled up.");
    r.section = "PICTURE";
    out.push_back(std::move(r));
    out.push_back(toggle(kRowHdText, "display.hd_text", "HD text", s.hd_text,
                         "The game's dialogue drawn as sharp, smooth text at your screen's resolution."));
    out.push_back(toggle(kRowSubtitles, "display.subtitles", "Top text on touch", s.subtitles,
                         "While the top screen is hidden, its dialogue is shown on the touch screen as subtitles."));
    if (s.game == MenuGame::PhantomHourglass) {
        out.push_back(toggle(kRowShowcase, "display.showcase", "Showcase", s.showcase,
                             "Your items, treasures, pure metals, spirits and Phantom Hourglass in a side strip while in "
                             "the Temple of the Ocean King (where the window has room)."));
    }
    {
        // Both games (ph_prompt.hpp, st_prompt.hpp); Phantom Hourglass's is its USA release's only.
        const bool eur_only = s.game == MenuGame::PhantomHourglass && s.europe;
        r = toggle(kRowActionPrompt, "display.action_prompt", "Action prompt", s.action_prompt && !eur_only,
                   "Speak, Read, Lift or Open over what is in front of Link, as A would do it.");
        if (eur_only) r.reason = "USA release only: off on this Europe ROM.";
        out.push_back(std::move(r));
        r = choice(kRowPromptStyle, "display.prompt_style", "Prompt style",
                   {"Game bubble", "Smooth bubble", "Dark bubble", "No box"}, s.prompt_style,
                   "How the action prompt looks: the game's own speech bubble, a smooth one, a dark one, or outlined words alone.");
        if (eur_only) r.reason = "USA release only: off on this Europe ROM.";
        else if (!s.action_prompt) r.reason = "Turn the Action prompt on first.";
        out.push_back(std::move(r));
    }
    r = toggle(kRowMinimap, "display.minimap", "Minimap", s.minimap,
               "The screen not shown, small in a corner: drag it to move it, click it to swap the screens (in Single, to "
               "look at the map). Not with both screens shown. F6 turns it on and off.");
    r.section = "MINIMAP";
    out.push_back(std::move(r));
    r = action(kRowMinimapEdit, "display.minimap_edit", "Move and resize minimap", "Open",
               "Closes this menu and lets you place the minimap: stick or D-pad moves it, L and R size it, A keeps it, "
               "B puts it back, Y resets it.");
    if (!s.minimap) r.reason = "Turn the Minimap on first.";
    else if (s.layout == ntr::Layout::Both) r.reason = "No minimap while both screens are shown.";
    else if (s.layout == ntr::Layout::Single) r.reason = "In Single, drag the minimap itself.";
    else if (s.layout == ntr::Layout::Auto) r.reason = "No minimap with Auto.";
    out.push_back(std::move(r));
    r = choice(kRowFps, "display.fps", "FPS counter", {"Off", "Top left", "Top right", "Bottom left", "Bottom right"},
               s.fps ? s.fps_corner + 1 : 0, "The game's frames a second, in a corner of the picture. F4 shows and hides it.");
    r.section = "COUNTER";
    out.push_back(std::move(r));
}

void graphics_rows(const MenuState& s, std::vector<MenuRow>& out) {
#ifdef __SWITCH__
    const bool deko = s.gpu && !s.compute;
    MenuRow r = choice(kRowRenderer, "graphics.renderer", "Renderer", {"Software", "GPU"}, deko && !s.gpu_failed ? 1 : 0,
                       "Software draws the 3D as the DS does. GPU draws it on the Switch's graphics chip, and can draw "
                       "it sharper.");
    r.section = "RENDERER";
    if (s.gpu_failed) r.help += " The GPU renderer could not start, so the game is on Software.";
    out.push_back(std::move(r));
    r = choice(kRowResolution, "graphics.resolution", "Resolution", {"1x", "2x", "3x", "4x"},
               deko ? std::clamp(s.scale, 1, 4) - 1 : 0,
               "How sharp the 3D is drawn inside, before it is fitted to your screen. Higher is sharper and slower.",
               {true, deko, deko, deko});
    if (!deko) r.reason = "Needs the GPU renderer.";
    out.push_back(std::move(r));
    r = choice(kRowTextures, "graphics.textures", "3D textures", {"Pixels", "Smooth", "Sharp", "xBR"},
               deko ? s.textures : 0, "How the 3D's textures are filtered when they are drawn larger.",
               {true, deko, deko, deko});
    if (!deko) r.reason = "Needs the GPU renderer.";
    out.push_back(std::move(r));
#else
    // (Compute is for developers only, --renderer compute: a run on it shows OpenGL here; renderer_choice.hpp.)
    MenuRow r = choice(kRowRenderer, "graphics.renderer", "Renderer", {"Software", "OpenGL"}, s.gpu ? 1 : 0,
                       "Software draws the 3D as the DS does. OpenGL draws it on your graphics card, and can draw it "
                       "larger and wider.",
                       {true, !s.gpu_failed});
    r.section = "RENDERER";
    if (s.gpu_failed) r.help += " The GPU renderer could not start here, so the game stays on Software.";
    out.push_back(std::move(r));
    {
        int chosen = 0;
        for (int i = 0; i < 4; i++)
            if (s.gpu && kScales[i] == s.scale) chosen = i + 1;
        r = choice(kRowResolution, "graphics.resolution", "Resolution", {"1x", "2x", "4x", "6x", "8x"}, chosen,
                   "How sharp the 3D is drawn inside, before it is fitted to your window. 1x is the DS's own size (the "
                   "Software renderer). Higher is sharper and costs more of your graphics card.",
                   {!s.gpu, s.gpu, s.gpu, s.gpu, s.gpu});
        if (!s.gpu) r.reason = "Needs the OpenGL renderer.";
        out.push_back(std::move(r));
    }
    {
        // (the OpenGL renderer's, the default: with Software, or a developer's Compute run, it is greyed and the
        // setting is kept for OpenGL)
        const bool gl = s.gpu && !s.compute;
        r = choice(kRowTextures, "graphics.textures", "Texture filter",
                   {"Off", "Smooth", "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"},
                   gl ? std::clamp(s.textures, 0, 7) : 0,
                   "How the 3D's textures are drawn larger: Smooth blends their texels; xBR and HQ redraw the pixel "
                   "art 2 to 4 times larger. More work for your graphics card.",
                   {true, gl, gl, gl, gl, gl, gl, gl});
        if (!gl) r.reason = "Needs the OpenGL renderer.";
        if (!gl && s.textures) r.help += " Saved: " + std::string(r.choices[size_t(std::clamp(s.textures, 0, 7))]) +
                                         ". Off is running now.";
        out.push_back(std::move(r));
    }
#endif
    r = choice(kRowFixes, "graphics.fixes", "3D fixes", {"Off", "Seams", "Warp", "Both"},
               s.gpu ? s.fixes : (s.fixes & 2),
               "Seams: fewer gaps between the 3D's polygons (GPU renderers). Warp: steadier textures on surfaces the "
               "camera looks along.",
               {true, s.gpu, true, s.gpu});
    r.section = "3D";
    out.push_back(std::move(r));
    r = choice(kRowFrameRate, "graphics.frame_rate", "3D frame rate", {"Off", "60", "120", "144", "165", "240"},
               s.frame_rate > 0 ? std::clamp(s.frame_rate, 0, 5) : (s.interp ? 1 : 0),
               "Smoother 3D motion: each new 3D scene is blended with the one before, so the game's 30 fps 3D moves "
               "faster. Off: as the game draws it. One frame more lag, and more work.");
    out.push_back(std::move(r));
    {
        MenuRow v = toggle(kRowVsync, "graphics.vsync", "VSync", s.vsync,
                           "Waits for the display's refresh before showing a frame, so fast motion does not tear.");
        v.badge = "PC";
        out.push_back(std::move(v));
    }
#ifdef __SWITCH__
    r = choice(kRowWide, "graphics.wide", "Widescreen", {"4:3"}, 0, "The DS's own shape.");
    r.reason = "Not on Switch yet.";
    out.push_back(std::move(r));
#else
    {
        int chosen = 0;
        for (int i = 1; i < 4; i++)
            if (s.wide && s.gpu && kWideModes[i] == s.wide_mode) chosen = i;
        r = choice(kRowWide, "graphics.wide", "Widescreen", {"4:3", "16:10", "16:9", "21:9"}, chosen,
                   "Shows more of the world at the sides, to fill a wide window. The HUD stays at the edges.",
                   {true, s.gpu, s.gpu, s.gpu});
        if (!s.gpu) r.reason = "Needs the OpenGL renderer.";
        out.push_back(std::move(r));
    }
#endif
    {
        r = choice(kRowCinemaBars, "graphics.cinema_bars", "Cinema bars", {"Off", "Cutscenes", "Always"},
                   s.gpu ? std::clamp(s.cinema_bars, 0, 2) : 0,
                   "Black bars above and below the 3D picture (down to 2.39:1), behind dialogue text and the HUD.",
                   {true, s.gpu, s.gpu});
        r.section = "CINEMA";
        if (!s.gpu) r.reason = "Needs a GPU renderer.";
        out.push_back(std::move(r));
        const bool dof_ok = s.gpu && !s.compute;
        r = choice(kRowCinemaDof, "graphics.cinema_dof", "Depth of field", {"Off", "Cutscenes", "Always"},
                   dof_ok ? std::clamp(s.cinema_dof, 0, 2) : 0,
                   "Blurs the 3D scene away from the middle of the picture, leaving dialogue text and the HUD sharp.",
                   {true, dof_ok, dof_ok});
        if (!dof_ok) r.reason = "Needs the OpenGL renderer.";
        out.push_back(std::move(r));
    }
}

void controls_rows(const MenuState& s, std::vector<MenuRow>& out, int capture) {
    const bool ph = s.game == MenuGame::PhantomHourglass;
    MenuRow r = choice(kRowPadMode, "controls.mode", "Controls", {"Auto", "Controller", "Touch"}, s.pad_mode,
                       "Auto: a controller in use gives the pointer and hides the on-screen buttons. Controller and "
                       "Touch keep one way.");
    r.section = "PLAY";
    out.push_back(std::move(r));
    r = toggle(kRowPadPlay, "controls.pad_play", "Button actions",
               s.pad_play && !s.rom_patched,
               ph ? "Link's sword, roll and talk on the buttons: A acts, B swings, Y and B spins, A and a way rolls. "
                    "Select and the D-pad open the game's menus."
                  : "The D-pad controls on the field and the pointer on the game's screens: the stick or D-pad moves "
                    "it, A taps, B goes back.");
    if (s.rom_patched) r.reason = "Your patched ROM has its own controls.";
    out.push_back(std::move(r));
    if (s.button_text_rules)
        out.push_back(toggle(kRowButtonText, "controls.button_text", "Button names in text", s.button_text,
                             "With Button actions, the game's instructions for the stylus name the buttons and keys "
                             "that do it instead."));
    out.push_back(toggle(kRowButtonIcons, "controls.button_icons", "Button icons", s.button_icons,
                         "Buttons and keys as icons, by the controller in use (Xbox, PlayStation, Nintendo) or the "
                         "keyboard: in the game's text with Button names in text, the action prompt, the hints on "
                         "screen and this menu. Off: their names."));
    out.push_back(choice(kRowStick, "controls.stick", "Left stick", {"D-pad", "Analog"}, s.stick ? 1 : 0,
                         "Analog: the left stick moves Link at its own speed, as the stylus does. D-pad: the stick is "
                         "the D-pad."));
    out.push_back(choice(kRowPointerSpeed, "controls.pointer_speed", "Pointer speed", {"Slow", "Normal", "Fast"},
                         s.pointer_speed, "How fast the right stick and the D-pad move the controller's pointer."));
    out.push_back(toggle(kRowChoiceSelect, "controls.choice_select", "Choices with D-pad", s.choice_select,
                         "In a conversation, pick the answer with the D-pad or the stick and A, instead of tapping it."));
    out.push_back(toggle(kRowStartHold, "controls.start_hold", "Hold Start for menu", s.start_hold,
                         "Holding Start for 1.5 seconds opens this menu; a short press opens the game's own pause."));
    if (ph) {
        // (the USA release's addresses only, ph_freecam.hpp)
        r = toggle(kRowFreeCam, "controls.free_camera", "Free camera", s.free_cam && !s.europe,
                   "On land, the right stick turns the camera around Link.");
        if (s.europe) r.reason = "USA release only: off on this Europe ROM.";
        out.push_back(std::move(r));
        out.push_back(toggle(kRowRumble, "controls.rumble", "Rumble", s.rumble,
                             "The controller rumbles when Link is hurt."));
        out.push_back(choice(kRowDirectPad, "controls.direct_pad", "Gamepad mode", {"Classic", "Direct"},
                             s.direct_pad ? 1 : 0,
                             "Classic: Button actions emulate stylus drags and taps. Direct: 3D analog movement, "
                             "lock-on, and direct actions."));
        out.push_back(toggle(kRowDrawSlow, "controls.draw_slow", "Sand of Hours slow-mo", s.draw_slow,
                             "Slows the game while drawing Bellum's hourglass with the controller pointer."));
    }
    r = choice(kRowAimMode, "controls.aim_mode", "Item aiming", {"Item-aware", "Classic pointer"}, s.aim_mode,
               "Item-aware: an item held ready aims its own way (the stick draws the boomerang's path, moves the "
               "bow's reticle). Classic: the pointer, as before.");
    r.section = "ITEMS";
    out.push_back(std::move(r));
    out.push_back(choice(kRowAimSpeed, "controls.aim_speed", "Aim speed", {"1", "2", "3", "4", "5"}, s.aim_speed,
                         "How fast the stick draws a path or moves the reticle while aiming an item."));
    out.push_back(choice(kRowItemHold, "controls.item_hold", "Item hold", {"Hold", "Toggle"}, s.item_hold,
                         "Hold: the item is ready while L or R is held. Toggle: a press makes it ready until the next."));
    r = choice(kRowPadLayout, "controls.pad_layout", "Gamepad layout", {"Nintendo", "Xbox", "Custom"},
               int(pad_layout(s.buttons)),
               "Nintendo puts the DS's A on the right face button, as on a Nintendo pad; Xbox puts it on the bottom "
               "one. Custom: your own, from Gamepad buttons.",
               {true, true, false});
    r.section = "BUTTONS";
    out.push_back(std::move(r));
    r = MenuRow{};
    r.id = kRowPadPage, r.key = "controls.pad_page", r.label = "Gamepad buttons", r.kind = RowKind::Page,
    r.verb = "Open", r.choices = {"Open"}, r.enabled = {true};
    r.help = "Change which gamepad button is each DS button. A button already in use swaps places. This menu follows "
             "your map too.";
    out.push_back(std::move(r));
#ifndef __SWITCH__
    r = choice(kRowKeyLayout, "controls.key_layout", "Keyboard layout", {"Default", "WASD", "Custom"},
               int(key_layout(s.buttons)),
               "Default: arrows move, X is A, Z is B. WASD: the letters move. Custom: your own, from Keyboard keys.",
               {true, true, false});
    r.badge = "PC";
    out.push_back(std::move(r));
    r = MenuRow{};
    r.id = kRowKeyPage, r.key = "controls.key_page", r.label = "Keyboard keys", r.kind = RowKind::Page, r.verb = "Open",
    r.choices = {"Open"}, r.enabled = {true}, r.badge = "PC";
    r.help = "Change which key is each DS button, the microphone's blow and the lid. A key already in use swaps places.";
    out.push_back(std::move(r));
#endif
    r = action(kRowBindReset, "controls.reset", "Reset all buttons and keys", "Reset",
               "Puts every gamepad button and key back as it was at first.", Applies::AtOnce);
    r.kept = Kept::Settings;
    r.danger = true;
    r.confirm = "Reset every gamepad button and key?";
    r.confirm_verb = "Reset";
    out.push_back(std::move(r));
    (void)capture;
}

void pad_page_rows(const MenuState& s, std::vector<MenuRow>& out, int capture) {
    for (int ds = 0; ds < kDsButtons; ds++) {
        MenuRow r;
        r.id = kRowPadBind0 + ds;
        r.key = kPadBindKeys[ds];
        r.label = std::string("DS ") + kDsButtonNames[ds];
        r.kind = RowKind::Capture;
        r.value = capture == ds ? "Press a button..." : binding_text(s.buttons, ds, false, s.pad_face);
        r.verb = "Change";
        r.choices = {"Change"};
        r.enabled = {true};
        r.help = std::string("Press A, then the gamepad button (or key) for the DS's ") + kDsButtonNames[ds] +
                 ". B cancels. L3, R3 and the Guide button are kept for other uses.";
        if (ds == 0) r.section = "DS BUTTONS ON YOUR GAMEPAD";
        out.push_back(std::move(r));
    }
    MenuRow r = action(kRowPadReset, "bind.pad_reset", "Reset all buttons and keys", "Reset",
                       "Puts every gamepad button and key back as it was at first.", Applies::AtOnce);
    r.kept = Kept::Settings;
    r.danger = true;
    r.confirm = "Reset every gamepad button and key?";
    r.confirm_verb = "Reset";
    out.push_back(std::move(r));
}

void key_page_rows(const MenuState& s, std::vector<MenuRow>& out, int capture) {
    for (int ds = 0; ds < kDsButtons; ds++) {
        MenuRow r;
        r.id = kRowKeyBind0 + ds;
        r.key = kKeyBindKeys[ds];
        r.label = std::string("DS ") + kDsButtonNames[ds];
        r.kind = RowKind::Capture;
        r.value = capture == ds ? "Press a key..." : binding_text(s.buttons, ds, true, s.pad_face);
        r.verb = "Change";
        r.choices = {"Change"};
        r.enabled = {true};
        r.help = std::string("Press Enter, then the key for the DS's ") + kDsButtonNames[ds] + ". Esc cancels.";
        if (ds == 0) r.section = "DS BUTTONS ON YOUR KEYBOARD";
        out.push_back(std::move(r));
    }
    const int extras = s.game == MenuGame::SpiritTracks ? 3 : 2;  // (Spirit Tracks: the Zelda key, st_zelda.hpp)
    for (int extra = 0; extra < extras; extra++) {
        MenuRow r;
        r.kind = RowKind::Capture;
        const int me = kDsButtons + extra;
        if (extra == 2) {
            r.id = kRowKeyZelda;
            r.key = "bind.zelda";
            r.label = "Phantom Zelda";
            r.value = capture == me ? "Press a key..." : menu_key_name(s.buttons.zelda_key);
            r.verb = "Change";
            r.choices = {"Change"};
            r.enabled = {true};
            r.help = "With Phantom Zelda: steer her path or walk her (Game: Phantom Zelda); a tap turns the view, "
                     "held, it calls her. Press Enter, then the key.";
            out.push_back(std::move(r));
            continue;
        }
        r.id = extra ? kRowKeyLid : kRowKeyBlow;
        r.key = extra ? "bind.lid" : "bind.blow";
        r.label = extra ? "Close the lid" : "Blow (microphone)";
        const int sc = extra ? s.buttons.lid_key : s.buttons.blow_key;
        r.value = capture == me ? "Press a key..." : menu_key_name(sc);
        if (!extra && s.buttons.blow_key == 16 /* M */) r.value += ", N shouts";
        r.verb = "Change";
        r.choices = {"Change"};
        r.enabled = {true};
        r.help = extra ? "Held, the DS is closed (the game's lid puzzles). Press Enter, then the key."
                       : "Blows into the microphone (candles, the windmill). Press Enter, then the key.";
        if (!extra) r.section = "THE DS ITSELF";
        out.push_back(std::move(r));
    }
    MenuRow r = action(kRowKeyReset, "bind.key_reset", "Reset keyboard keys", "Reset",
                       "Puts every key back as it was at first. Gamepad buttons are kept.", Applies::AtOnce);
    r.kept = Kept::Settings;
    r.danger = true;
    r.confirm = "Reset every keyboard key?";
    r.confirm_verb = "Reset";
    out.push_back(std::move(r));
}

void dev_rows(const MenuState& s, std::vector<MenuRow>& out) {
    bool first = true;
    for (int i = 0; i < ntr::dev::kRowCount; i++) {
        if (!ntr::dev::row_shown(i, s.dev)) continue;
        ntr::dev::RowView v = ntr::dev::row(i, s.dev);
        MenuRow r;
        r.id = kRowDev0 + i;
        r.key = kDevKeys[i];
        r.label = v.label;
        r.choices = v.choices;
        r.chosen = v.chosen;
        r.enabled = v.enabled;
        r.applies = Applies::Action;
        r.kept = Kept::Session;
        r.badge = "";
        const bool stepper = v.choices.size() >= 3 && v.choices[0] == "<" && v.choices[2] == ">";
        if (i == ntr::dev::kOverlay) {
            r.kind = RowKind::Toggle;
            r.applies = Applies::AtOnce;
            r.help = "Live information over the game: where the player is, the frame, the build. Developer only.";
        } else if (i == ntr::dev::kSpeed) {
            r.kind = RowKind::Choice;
            r.applies = Applies::AtOnce;
            r.help = "Runs the game faster, for getting somewhere in testing. Max has no limit. Developer only.";
        } else if (i == ntr::dev::kSandboxFile1 || i == ntr::dev::kSandboxFile2) {
            r.kind = RowKind::Info;
            r.value = v.choices.empty() ? "" : v.choices[0];
            r.label = i == ntr::dev::kSandboxFile1 ? "File 1" : "File 2";
        } else if (stepper) {
            r.kind = RowKind::Stepper;
            r.value = v.choices[1];
            r.verb = v.choices.size() > 3 ? v.choices[3] : "";
            r.help = "Left and Right pick; A does the first action, X and Y the others. Developer only.";
        } else {
            r.kind = RowKind::Buttons;
            r.help = "Left and Right pick a button; A does it. Developer only.";
        }
        if (r.label.empty()) {
            switch (i) {
                case ntr::dev::kStateList: r.label = "Dev state"; break;
                case ntr::dev::kActions: r.label = "Debug"; break;
                case ntr::dev::kWarpPlace: r.label = "Warp: map and entrance"; break;
                default: r.label = "Developer"; break;
            }
        }
        if (first) r.section = "DEVELOPER (TESTING ONLY)", first = false;
        if (i == ntr::dev::kJump || i == ntr::dev::kWarp) r.section = i == ntr::dev::kJump ? "TEST STATES" : "WARP";
        if (i == ntr::dev::kOverlay) r.section = "DEBUG";
        out.push_back(std::move(r));
    }
}

void info_rows(const MenuState& s, std::vector<MenuRow>& out) {
    MenuRow r = info(kRowInfoBuild, "info.build", "Version", s.build.empty() ? "unknown" : s.build);
    r.section = "THIS GAME";
    out.push_back(std::move(r));
    if (!s.rom_name.empty()) out.push_back(info(kRowInfoRom, "info.rom", "Game", s.rom_name));
    {
        char fps[32];
        std::snprintf(fps, sizeof fps, "%.1f", double(s.fps_now));
        out.push_back(info(kRowInfoFps, "info.fps", "Frames a second", fps));
    }
    r = info(kRowInfoButtons, "info.buttons", "Buttons outside this menu",
             s.game == MenuGame::PhantomHourglass
                 ? "Start: the game's Menu button. Select + Start or Guide: this menu. L3: swap screens (hold: the minimap). R3 or M: blow. "
                   "L3 + R3 or N: shout. F1 or Esc: this menu. F5 saves a state, F8 loads it, F9 continues."
                 : "Start: the game's Menu button. Select + Start or Guide: this menu. L3: swap screens (hold: the minimap). R3 or M: blow. "
                   "L3 + R3 or N: shout. F1 or Esc: this menu. F5 saves a state, F8 loads it, F9 continues.");
    r.section = "CONTROLS";
    out.push_back(std::move(r));
    out.push_back(info(kRowInfoMenu, "info.menu",
                       "In this menu",
                       "D-pad or stick: move and change. A: choose. B: back. L and R: tabs. Start: close. If Start "
                       "opens the game's menu first, close it and press Select first."));
    r = toggle(kRowUnpaced, "info.unpaced", "Unpaced (testing only)", s.unpaced,
               "No frame limit and no sound: the game runs as fast as it can. Gameplay bugs may happen. Not kept: "
               "every start is paced again.");
    r.section = "TESTING";
    r.badge = "SESSION";
    r.applies = Applies::Session;
    r.kept = Kept::Session;
    out.push_back(std::move(r));
    out.push_back(toggle(kRowDevTab, "info.dev", "Developer tab", s.dev_tab,
                         "Shows the DEV tab: test states, the dev sandbox, warps and the debug overlay. For testing "
                         "only: gameplay bugs may happen there. Kept until you turn it off."));
}

}  // namespace

std::string pad_label(const std::array<int, 4>& face, int pad) {
    static const char* const kFace[] = {"", "A", "B", "X", "Y", "Cross", "Circle", "Square", "Triangle"};
    if (pad >= kPadSouth && pad <= kPadNorth) {
        const int l = face[size_t(pad)];
        if (l > 0 && l < int(std::size(kFace))) return kFace[l];
    }
    return pad_short(pad);
}

std::string (*menu_key_name)(int scancode) = default_key_name;

const char* menu_tab_name(MenuTab t) {
    switch (t) {
        case MenuTab::Game: return "GAME";
        case MenuTab::Display: return "DISPLAY";
        case MenuTab::Graphics: return "GRAPHICS";
        case MenuTab::Controls: return "CONTROLS";
        case MenuTab::States: return "STATES";
        case MenuTab::Trophies: return "TROPHIES";
        case MenuTab::Dev: return "DEV";
        case MenuTab::Info: return "INFO";
        default: return "";
    }
}

const char* menu_tab_intro(MenuTab t) {
    switch (t) {
        case MenuTab::Game: return "Play, language and this session.";
        case MenuTab::Display: return "How the two screens fill your display.";
        case MenuTab::Graphics: return "How the game is drawn. Higher is not always faster.";
        case MenuTab::Controls: return "Buttons, sticks and the pointer.";
        case MenuTab::States: return "Twelve save states of your own, apart from the game's saves.";
        case MenuTab::Trophies: return "The game's achievements, kept on this device.";
        case MenuTab::Dev: return "For testing only: gameplay bugs may happen.";
        case MenuTab::Info: return "This build, and the buttons outside this menu.";
        default: return "";
    }
}

bool menu_tab_shown(MenuTab t, const MenuState& s) { return t != MenuTab::Dev || s.dev.on || s.dev_tab; }

const char* applies_text(Applies a) {
    switch (a) {
        case Applies::AtOnce: return "at once";
        case Applies::NextLaunch: return "next launch";
        case Applies::Session: return "now, this run only";
        case Applies::Action: return "when chosen";
        default: return "";
    }
}

const char* kept_text(Kept k) {
    switch (k) {
        case Kept::Settings: return "settings, this game";
        case Kept::Session: return "not kept";
        case Kept::OwnFile: return "its own file";
        default: return "";
    }
}

std::vector<MenuRow> build_rows(const MenuState& s, MenuTab tab, MenuPage page, int capture) {
    std::vector<MenuRow> out;
    switch (tab) {
        case MenuTab::Game: game_rows(s, out); break;
        case MenuTab::Display: display_rows(s, out); break;
        case MenuTab::Graphics: graphics_rows(s, out); break;
        case MenuTab::Controls:
            if (page == MenuPage::PadButtons) pad_page_rows(s, out, capture);
            else if (page == MenuPage::KeyboardKeys) key_page_rows(s, out, capture);
            else controls_rows(s, out, capture);
            break;
        case MenuTab::Dev: dev_rows(s, out); break;
        case MenuTab::Info: info_rows(s, out); break;
        default: break;
    }
    return out;
}

MenuResult choose_row(int id, int c, MenuState& s) {
    if (id >= kRowDev0 && id <= kRowDevLast) {  // (the shared developer rows: what they ask, in s.dev.action)
        switch (ntr::dev::choose(id - kRowDev0, c, s.dev)) {
            case ntr::dev::Action::None: return MenuResult::None;
            case ntr::dev::Action::Changed: return MenuResult::Changed;
            case ntr::dev::Action::ReportBug: return MenuResult::ReportBug;
            default: return MenuResult::Dev;
        }
    }
    switch (id) {
        case kRowResume: return MenuResult::Close;
        case kRowContinue: return s.resume_time.empty() ? MenuResult::None : MenuResult::Continue;
        case kRowReport: return MenuResult::ReportBug;
        case kRowQuit: return MenuResult::Quit;
        case kRowLanguage: {
            const int* codes = s.europe ? kEurLanguages : kUsaLanguages;
            const int count = s.europe ? 6 : 4;
            if (c < 0 || c >= count) return MenuResult::None;
            s.language = codes[c];
            break;
        }
        case kRowShip: s.boat = (s.boat & ~1) | (c == 1 ? 1 : 0); break;
        case kRowTrain: s.train = (s.train & ~1) | (c == 1 ? 1 : 0); break;
        case kRowTrainDetent:
            if (!(s.train & 1)) return MenuResult::None;
            s.train = (s.train & ~2) | (c == 1 ? 2 : 0);
            break;
        case kRowTrainQueue:
            if (!(s.train & 1)) return MenuResult::None;
            s.train = (s.train & ~4) | (c == 1 ? 4 : 0);
            break;
        case kRowAutoDuet: s.auto_duet = c == 1; break;
        case kRowFluteSong:
            if (c == 0 || c == 2) {
                s.flute_song = (std::clamp(s.flute_song, 0, 4) + (c == 0 ? 4 : 1)) % 5;
                break;
            }
            return c == 3 ? MenuResult::FluteSong : MenuResult::None;  // (Play only, not the name)
        case kRowScreen:
            if (c < 0 || c > 4) return MenuResult::None;
            s.layout = ntr::Layout(c);
            break;
        case kRowFullscreen: s.fullscreen = c == 1; break;
        case kRowPicture: s.smooth = c == 1; break;
        case kRowHdText: s.hd_text = c == 1; break;
        case kRowSubtitles: s.subtitles = c == 1; break;
        case kRowShowcase: s.showcase = c == 1; break;
        case kRowMinimap: s.minimap = c == 1; break;
        case kRowLid: return MenuResult::PulseLid;
        case kRowMinimapEdit:
            if (!s.minimap || s.layout == ntr::Layout::Both || s.layout == ntr::Layout::Single ||
                s.layout == ntr::Layout::Auto)
                return MenuResult::None;
            return MenuResult::MinimapEdit;
        case kRowFps:
            if (c < 0 || c > 4) return MenuResult::None;
            s.fps = c != 0;
            if (c) s.fps_corner = c - 1;
            break;
#ifdef __SWITCH__
        case kRowRenderer:
            s.gpu = c == 1;
            s.compute = false;
            break;
        case kRowResolution:
            if (!s.gpu || s.compute || c < 0 || c > 3) return MenuResult::None;
            s.scale = c + 1;
            break;
        case kRowTextures:
            if (c != 0 && (!s.gpu || s.compute)) return MenuResult::None;
            s.textures = std::clamp(c, 0, 3);
            break;
#else
        case kRowRenderer:
            if (c >= 1 && s.gpu_failed) return MenuResult::None;
            if (c < 0 || c > 1) return MenuResult::None;
            s.gpu = c == 1;
            s.compute = false;
            break;
        case kRowResolution:
            if (!s.gpu || c <= 0 || c > 4) return MenuResult::None;  // (1x is the software renderer's)
            s.scale = kScales[c - 1];
            break;
        case kRowTextures:
            if (c != 0 && (!s.gpu || s.compute)) return MenuResult::None;  // (the OpenGL renderer only)
            s.textures = std::clamp(c, 0, 7);
            break;
#endif
        case kRowFixes:
            if ((c & 1) && !s.gpu) return MenuResult::None;
            s.fixes = std::clamp(c, 0, 3);
            break;
        case kRowFrameRate:
            s.frame_rate = std::clamp(c, 0, 5);
            s.interp = s.frame_rate > 0;
            break;
        case kRowVsync: s.vsync = c == 1; break;
        case kRowWide:
#ifdef __SWITCH__
            return MenuResult::None;
#else
            if (c < 0 || c > 3 || (c != 0 && !s.gpu)) return MenuResult::None;
            s.wide = c != 0;
            if (s.wide) s.wide_mode = kWideModes[c];
            break;
#endif
        case kRowCinemaBars:
            if (c != 0 && !s.gpu) return MenuResult::None;
            s.cinema_bars = std::clamp(c, 0, 2);
            break;
        case kRowCinemaDof:
            if (c != 0 && (!s.gpu || s.compute)) return MenuResult::None;
            s.cinema_dof = std::clamp(c, 0, 2);
            break;
        case kRowPadMode: s.pad_mode = std::clamp(c, 0, 2); break;
        case kRowPadPlay:
            if (c == 1 && s.rom_patched) return MenuResult::None;
            s.pad_play = c == 1;
            break;
        case kRowStick: s.stick = c == 1; break;
        case kRowPointerSpeed: s.pointer_speed = std::clamp(c, 0, 2); break;
        case kRowChoiceSelect: s.choice_select = c == 1; break;
        case kRowStartHold: s.start_hold = c == 1; break;
        case kRowAimMode: s.aim_mode = std::clamp(c, 0, 1); break;
        case kRowAimSpeed: s.aim_speed = std::clamp(c, 0, 4); break;
        case kRowItemHold: s.item_hold = std::clamp(c, 0, 1); break;
        case kRowPadLayout:
            if (c == 0) s.buttons.pad = ntr::nintendo_button_map().pad;
            else if (c == 1) s.buttons.pad = ntr::xbox_button_map().pad;
            else return MenuResult::None;  // ("Custom" only shows the map is neither)
            break;
        case kRowKeyLayout:
            if (c == 0) ntr::apply_default_keys(s.buttons);
            else if (c == 1) ntr::apply_wasd_keys(s.buttons);
            else return MenuResult::None;
            break;
        case kRowBindReset:
        case kRowPadReset: s.buttons = ntr::default_button_map(); break;
        case kRowKeyReset: ntr::apply_default_keys(s.buttons); break;
        case kRowUnpaced: s.unpaced = c == 1; break;
        case kRowMenuPause: s.menu_pause = c == 1; break;
        case kRowAutosave: s.autosave = kAutosaveMinutes[std::clamp(c, 0, 4)]; break;
        case kRowClock:
            if (c == 0) s.clock = (clock_hour(s) + 23) % 24;
            else if (c == 2) s.clock = (clock_hour(s) + 1) % 24;
            else if (c == 3) s.clock = s.clock >= 0 ? -1 : clock_hour(s);
            else return MenuResult::None;
            break;
        case kRowDevTab: s.dev_tab = c == 1; break;
        case kRowSailSpeed:
            if (c < 0 || c > 2 || (c != 0 && s.europe)) return MenuResult::None;
            s.sail_speed = c;
            break;
        case kRowSeaCam: s.sea_cam_invert = c == 1; break;
        case kRowFreeCam:
            if (c == 1 && s.europe) return MenuResult::None;
            s.free_cam = c == 1;
            break;
        case kRowRumble: s.rumble = c == 1; break;
        case kRowDirectPad: s.direct_pad = c == 1; break;
        case kRowDrawSlow: s.draw_slow = c == 1; break;
        case kRowActionPrompt:
            if (c == 1 && s.europe && s.game == MenuGame::PhantomHourglass) return MenuResult::None;
            s.action_prompt = c == 1;
            break;
        case kRowPromptStyle: s.prompt_style = std::clamp(c, 0, 3); break;
        case kRowButtonText: s.button_text = c == 1; break;
        case kRowButtonIcons: s.button_icons = c == 1; break;
        case kRowTwoScreen: s.one_camera = c == 1; break;
        case kRowZeldaMove:
            if (!s.zelda_ok) return MenuResult::None;
            s.zelda_move = c == 1 ? 1 : 0;
            break;
        default: return MenuResult::None;
    }
    return MenuResult::Changed;
}

}  // namespace ntr
