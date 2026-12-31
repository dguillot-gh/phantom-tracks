// The PC menu both games share: its rows (menu_model.hpp) and its input (menu.hpp), without a window or OpenGL.
//  - the rows' manifest (tests/menu_manifest.txt): every row each game has, by its stable key, kind and label, so a
//    row lost or renamed shows up here first (`test_menu --write <file>` writes it afresh);
//  - every row the menu had before its tabs (the old categories' rows), still there;
//  - what choosing a row changes, and what a row that can't be used says;
//  - the keys, the gamepad's buttons (as the main loop turns them into keys) and the mouse: tabs, rows, lists,
//    questions (Cancel first), the binding pages, the states and the trophies;
//  - a long run of random input on every tab, at window sizes from a phone to 21:9, never leaving the menu broken.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "hd_text.hpp"
#include "menu.hpp"
#include "menu_detail.hpp"
#include "tr.hpp"
#include "ui_text.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

static int failures = 0;
#define CHECK(cond)                                                                        \
    do {                                                                                   \
        if (!(cond)) {                                                                     \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            failures++;                                                                    \
        }                                                                                  \
    } while (0)

using namespace ntr;

// The menu's text is measured with the game's font (Inter Bold), as in the game.
namespace {
std::vector<unsigned char> g_font_data;
stbtt_fontinfo g_font;
bool g_font_ok = false;
}  // namespace

namespace ntr::game {
const stbtt_fontinfo* hd_font_info() { return g_font_ok ? &g_font : nullptr; }
const stbtt_fontinfo* ui_font_info() { return g_font_ok ? &g_font : nullptr; }
}  // namespace ntr::game

namespace {

void load_font() {
#ifdef MENU_TEST_FONT
    std::ifstream f(MENU_TEST_FONT, std::ios::binary);
    g_font_data.assign(std::istreambuf_iterator<char>(f), {});
    g_font_ok = !g_font_data.empty() && stbtt_InitFont(&g_font, g_font_data.data(), 0);
#endif
    if (!g_font_ok) std::fprintf(stderr, "note: no font; the text is measured at a fixed width\n");
}

const char* kind_name(RowKind k) {
    switch (k) {
        case RowKind::Toggle: return "toggle";
        case RowKind::Choice: return "choice";
        case RowKind::Slider: return "slider";
        case RowKind::Action: return "action";
        case RowKind::Buttons: return "buttons";
        case RowKind::Stepper: return "stepper";
        case RowKind::Capture: return "capture";
        case RowKind::Page: return "page";
        case RowKind::Info: return "info";
    }
    return "?";
}

const char* page_name(MenuPage p) {
    return p == MenuPage::PadButtons ? "pad" : p == MenuPage::KeyboardKeys ? "keys" : "main";
}

// A state with everything a row can depend on present: a developer, a Europe ROM, states, trophies, lists.
MenuState full_state(MenuGame game) {
    MenuState s;
    s.game = game;
    s.gpu = true;
    s.europe = true;
    s.resume_time = "12-11 18:02";
    s.slot_time[0] = "12-11 17:40";
    s.slot_time[3] = "12-10 09:12";
    s.build = "v1.0.0 (abc1234)";
    s.rom_name = game == MenuGame::SpiritTracks ? "USA (BKIE)" : "USA (AZEE)";
    s.achievements.total_count = 3;
    s.achievements.unlocked_count = 1;
    for (int i = 0; i < 3; i++) {
        AchievementView a;
        a.number = i + 1;
        a.id = "t" + std::to_string(i + 1);
        a.title = "Trophy " + std::to_string(i + 1);
        a.description = "Something done";
        a.unlocked = i == 0;
        s.achievements.items.push_back(a);
    }
    s.dev.on = true;
    s.dev.sandbox_save = true;
    s.dev.sandbox_saves = {"Story: Temple of the Ocean King"};
    s.dev.sandbox_save_files = {{"ocean_king.sav", "ocean_king.json"}};
    s.dev.test_states = {"Mercay: start", "Temple: B1"};
    s.dev.dev_states = 2;
    s.dev.dev_state_labels = {"12-10 08:59 quick", "12-10 09:30 boss"};
    s.dev.warps = game == MenuGame::PhantomHourglass ? std::vector<std::string>{"0 Sea", "11 Mercay Island"}
                                                     : std::vector<std::string>{"Outset Village", "Castle Town"};
    s.dev.warp_now = game == MenuGame::SpiritTracks;  // (Spirit Tracks can warp at once: "Go now")
    s.dev.flag_diff = true;
    return s;
}

const MenuPage kPages[] = {MenuPage::Main, MenuPage::PadButtons, MenuPage::KeyboardKeys};

// The manifest's lines for one game: "<game> <tab> <page> <key> <kind> <label>".
std::vector<std::string> manifest_lines(MenuGame game) {
    std::vector<std::string> out;
    const MenuState s = full_state(game);
    const char* g = game == MenuGame::SpiritTracks ? "st" : "ph";
    for (int t = 0; t < kMenuTabs; t++) {
        for (MenuPage p : kPages) {
            if (p != MenuPage::Main && MenuTab(t) != MenuTab::Controls) continue;
            for (const MenuRow& r : build_rows(s, MenuTab(t), p)) {
                std::string label = r.label;
                if (r.kind == RowKind::Info) label = r.label;  // (an Info row's read-out changes; its label does not)
                out.push_back(std::string(g) + " " + menu_tab_name(MenuTab(t)) + " " + page_name(p) + " " + r.key + " " +
                              kind_name(r.kind) + " " + label);
            }
        }
    }
    return out;
}

std::vector<std::string> all_manifest() {
    std::vector<std::string> a = manifest_lines(MenuGame::PhantomHourglass);
    const std::vector<std::string> b = manifest_lines(MenuGame::SpiritTracks);
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

[[maybe_unused]] void manifest(const char* path) {
    std::ifstream f(path);
    CHECK(f.good());
    std::vector<std::string> want;
    for (std::string line; std::getline(f, line);)
        if (!line.empty() && line[0] != '#') want.push_back(line);
    const std::vector<std::string> have = all_manifest();
    const std::set<std::string> want_set(want.begin(), want.end()), have_set(have.begin(), have.end());
    for (const std::string& w : want)
        if (!have_set.count(w)) std::fprintf(stderr, "manifest: row gone: %s\n", w.c_str()), failures++;
    for (const std::string& h : have)
        if (!want_set.count(h)) std::fprintf(stderr, "manifest: row not in the manifest: %s\n", h.c_str()), failures++;
    CHECK(want == have || want_set != have_set);  // (the same rows: also in the same order)
    if (want_set == have_set && want != have) std::fprintf(stderr, "manifest: rows in another order\n"), failures++;
}

// Every row is complete: a key, a label, help for what can be chosen, sensible choices; keys never repeat in a game.
void rows_complete() {
    for (MenuGame game : {MenuGame::PhantomHourglass, MenuGame::SpiritTracks}) {
        for (int variant = 0; variant < 4; variant++) {
            MenuState s = full_state(game);
            if (variant == 1) s = MenuState{}, s.game = game;  // (the defaults: no developer, a USA ROM)
            if (variant == 2) s.gpu = false, s.rom_patched = true, s.minimap = false, s.train = 0;
            if (variant == 3) s.gpu_failed = true, s.gpu = false, s.compute = false, s.layout = Layout::Both;
            std::set<std::string> keys;
            for (int t = 0; t < kMenuTabs; t++) {
                if (!menu_tab_shown(MenuTab(t), s)) {
                    CHECK(MenuTab(t) == MenuTab::Dev && !s.dev.on);
                    continue;
                }
                for (MenuPage p : kPages) {
                    if (p != MenuPage::Main && MenuTab(t) != MenuTab::Controls) continue;
                    const std::vector<MenuRow> rows = build_rows(s, MenuTab(t), p);
                    if (MenuTab(t) != MenuTab::States && MenuTab(t) != MenuTab::Trophies) CHECK(!rows.empty());
                    if (!rows.empty()) CHECK(!rows[0].section.empty());  // (the first row starts a section)
                    for (const MenuRow& r : rows) {
                        CHECK(r.key && *r.key);
                        CHECK(!r.label.empty());
                        CHECK(keys.insert(r.key).second);
                        if (!keys.count(r.key)) std::fprintf(stderr, "  (key %s)\n", r.key);
                        if (r.focusable()) CHECK(!r.help.empty());
                        if (r.kind == RowKind::Toggle) CHECK(r.chosen == 0 || r.chosen == 1);
                        if (r.kind == RowKind::Choice || r.kind == RowKind::Slider) {
                            CHECK(r.choices.size() >= 2);
                            CHECK(r.chosen >= -1 && r.chosen < int(r.choices.size()));
                            CHECK(r.enabled.empty() || r.enabled.size() == r.choices.size());
                        }
                        if (r.kind == RowKind::Buttons) CHECK(!r.choices.empty() && r.enabled.size() == r.choices.size());
                        if (r.kind == RowKind::Stepper) CHECK(r.choices.size() >= 4 && r.enabled.size() == r.choices.size());
                        if (r.danger) CHECK(!r.confirm.empty() && !r.confirm_verb.empty());
                    }
                }
            }
        }
    }
}

bool has_key(const std::vector<std::string>& lines, const std::string& game, const std::string& key) {
    for (const std::string& l : lines) {
        std::istringstream in(l);
        std::string g, tab, page, k;
        in >> g >> tab >> page >> k;
        if (g == game && k == key) return true;
    }
    return false;
}

// The rows of the menu before its tabs (its Game, Picture, Controls, Buttons, Keyboard, Achievements and Developer
// categories), each still somewhere.
void old_rows_kept() {
    const std::vector<std::string> m = all_manifest();
    for (const char* g : {"ph", "st"}) {
        for (const char* k : {
                 "game.resume", "game.continue", "game.report", "game.quit",  // (Resume / Continue / Report a bug / Quit)
                 "game.language", "game.lid",                                  // Language (restart), the DS lid
                 "display.screen", "display.fullscreen", "display.picture",    // Screen, Fullscreen, Picture
                 "display.hd_text", "display.subtitles",                       // HD text, Top text on touch
                 "display.minimap", "display.minimap_hints", "display.vehicle_hints", "display.minimap_edit",  // Minimap (F6), its hints, its edit mode
                 "display.fps",                                                // FPS counter (and its corner)
                 "graphics.renderer", "graphics.resolution", "graphics.textures", "graphics.fixes",
                 "graphics.frame_rate", "graphics.wide",                       // Renderer .. Widescreen
                 "controls.mode", "controls.pad_play", "controls.stick",       // Controls, Button actions, left stick
                 "controls.pointer_speed", "controls.virtual_stylus", "controls.choice_select", // Pointer speed, Virtual stylus, Choices with D-pad
                 "controls.aim_mode", "controls.aim_speed", "controls.item_hold", "controls.quick_cycle",
                 "controls.pad_layout", "controls.pad_page", "controls.key_layout", "controls.key_page",
                 "controls.reset",                                             // Reset all buttons and keys
                 "bind.key_reset", "bind.blow", "bind.lid",  // (the keys page's reset, Blow, the lid; the pad page's
                                                              // duplicate reset went with the menu reorganization)
                 "info.unpaced",                                               // 3D frame rate unpaced (testing)
             }) {
            if (!has_key(m, g, k)) std::fprintf(stderr, "old row missing in %s: %s\n", g, k), failures++;
        }
        for (int b = 0; b < kDsButtons; b++) {  // (each DS button: its gamepad button and its key)
            std::string name = kDsButtonNames[b];
            for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
            CHECK(has_key(m, g, "bind.pad." + name));
            CHECK(has_key(m, g, "bind.key." + name));
        }
        for (int d = 0; d < ntr::dev::kRowCount; d++) {  // (the developer rows, as dev_menu.hpp has them)
            MenuState s = full_state(std::string(g) == "st" ? MenuGame::SpiritTracks : MenuGame::PhantomHourglass);
            if (!ntr::dev::row_shown(d, s.dev)) continue;
            bool found = false;
            for (const MenuRow& r : build_rows(s, MenuTab::Dev, MenuPage::Main)) found |= r.id == kRowDev0 + d;
            if (!found) std::fprintf(stderr, "dev row %d missing in %s\n", d, g), failures++;
        }
    }
    CHECK(has_key(m, "ph", "ship.controls"));  // Ship: controller controls
    CHECK(!has_key(m, "st", "ship.controls"));
    for (const char* k : {"train.controls", "train.detent", "train.queue", "flute.duet", "flute.blow", "flute.buttons", "flute.song"}) {
        CHECK(has_key(m, "st", k));  // Train: button controls, stop before reverse, choose switch ahead; the flute
        CHECK(!has_key(m, "ph", k));
    }
}

const MenuRow* row_of(const std::vector<MenuRow>& rows, int id) {
    for (const MenuRow& r : rows)
        if (r.id == id) return &r;
    return nullptr;
}

const MenuRow* find(const MenuState& s, int id) {
    static std::vector<MenuRow> keep;
    for (int t = 0; t < kMenuTabs; t++)
        for (MenuPage p : kPages) {
            keep = build_rows(s, MenuTab(t), p);
            if (const MenuRow* r = row_of(keep, id)) return r;
        }
    return nullptr;
}

// AZEK uses the saved assists and has a menu-only language choice.
void korea_rows() {
    MenuState s = full_state(MenuGame::PhantomHourglass);
    s.europe = false, s.korea = true;
    s.button_text_rules = true;  // (as main.cpp sets it)
    s.sail_speed = 2;
    s.wheel_cycle = 2;
    s.free_sailing = s.free_cam = s.adventure_menu = s.action_prompt = s.goron_direct = s.auto_hourglass = s.cannon_assist = s.quick_cycle = true;
    s.text_speed = 2;
    s.dizziness = false;
    for (int id : {kRowDizziness, kRowTextSpeed, kRowCannonAssist}) {
        const MenuRow* r = find(s, id);
        CHECK(r && r->usable() && r->reason.empty());
    }
    CHECK(find(s, kRowDizziness)->chosen == 0 && find(s, kRowTextSpeed)->chosen == 2);
    CHECK(find(s, kRowCannonAssist)->chosen == 1);
    CHECK(find(s, kRowCannonAssist)->help.find("USA and Korean releases") != std::string::npos);
    CHECK(choose_row(kRowDizziness, 1, s) == MenuResult::Changed && s.dizziness);
    CHECK(choose_row(kRowDizziness, 0, s) == MenuResult::Changed && !s.dizziness);
    CHECK(choose_row(kRowTextSpeed, 1, s) == MenuResult::Changed && s.text_speed == 1);
    CHECK(choose_row(kRowCannonAssist, 0, s) == MenuResult::Changed && !s.cannon_assist);
    for (int id : {kRowSailSpeed, kRowFreeSailing, kRowSailingCalls, kRowFreeCam, kRowAdventureMenu, kRowActionPrompt, kRowPromptStyle, kRowGoron,
                   kRowAutoHourglass, kRowQuickCycle, kRowWheelCycle, kRowButtonText, kRowHdText, kRowSubtitles, kRowShip,
                   kRowSeaCam, kRowFishing, kRowAutoPuzzles, kRowRumble, kRowButtonIcons, kRowLanguage}) {
        const MenuRow* r = find(s, id);
        CHECK(r && r->usable() && r->help.find("Korean ROM") == (id == kRowLanguage ? r->help.find("Korean ROM") : std::string::npos));
    }
    CHECK(find(s, kRowSailSpeed)->chosen == 2 && find(s, kRowWheelCycle)->chosen == 2);
    for (int id : {kRowFreeSailing, kRowFreeCam, kRowAdventureMenu, kRowActionPrompt, kRowGoron, kRowAutoHourglass, kRowQuickCycle}) {
        CHECK(find(s, id)->chosen == 1);
        CHECK(choose_row(id, 0, s) == MenuResult::Changed && find(s, id)->chosen == 0);
        CHECK(choose_row(id, 1, s) == MenuResult::Changed && find(s, id)->chosen == 1);
    }
    CHECK(choose_row(kRowSailSpeed, 1, s) == MenuResult::Changed && s.sail_speed == 1);
    CHECK(find(s, kRowInfoButtons)->value.find("Adventure") != std::string::npos);

    s.language = 2;  // (French, saved on another ROM: shown as English, which the menu is in)
    const MenuRow* r = find(s, kRowLanguage);
    CHECK(r->label == "Menu language" && r->choices.size() == 3 && r->chosen == 1 && r->applies == Applies::AtOnce);
    CHECK(s.language == 2);
    CHECK(choose_row(kRowLanguage, 2, s) == MenuResult::Changed && s.language == 5 && find(s, kRowLanguage)->chosen == 2);
    CHECK(choose_row(kRowLanguage, 0, s) == MenuResult::Changed && s.language == -1);
    CHECK(choose_row(kRowLanguage, 3, s) == MenuResult::None && s.language == -1);

    s.korea = false;
    s.europe = true;
    CHECK(find(s, kRowCannonAssist)->help.find("USA release.") != std::string::npos);
    s.europe = false;
    CHECK(find(s, kRowLanguage)->label == "Language" && find(s, kRowLanguage)->choices.size() == 4);
}

// What a row's choice changes (as the old menu did), and the rows that can't be used and why.
void choices() {
    MenuState s;
    CHECK(choose_row(kRowFullscreen, 1, s) == MenuResult::Changed && s.fullscreen);
    CHECK(choose_row(kRowScreen, 2, s) == MenuResult::Changed && s.layout == Layout(2));
    CHECK(choose_row(kRowFps, 3, s) == MenuResult::Changed && s.fps && s.fps_corner == 2);
    CHECK(choose_row(kRowFps, 0, s) == MenuResult::Changed && !s.fps);
    CHECK(choose_row(kRowQuit, 0, s) == MenuResult::Quit);
    CHECK(choose_row(kRowResume, 0, s) == MenuResult::Close);
    CHECK(choose_row(kRowReport, 0, s) == MenuResult::ReportBug);
    CHECK(choose_row(kRowContinue, 0, s) == MenuResult::None);  // (nothing to continue from)
    s.resume_time = "12-11 18:00";
    CHECK(choose_row(kRowContinue, 0, s) == MenuResult::Continue);

    // Language: Auto, English, French, Spanish (USA), and German, Italian (Europe).
    CHECK(choose_row(kRowLanguage, 3, s) == MenuResult::Changed && s.language == 5);
    CHECK(choose_row(kRowLanguage, 4, s) == MenuResult::None && s.language == 5);
    s.europe = true;
    CHECK(choose_row(kRowLanguage, 3, s) == MenuResult::Changed && s.language == 3);
    CHECK(choose_row(kRowLanguage, 0, s) == MenuResult::Changed && s.language == -1);

    // DS clock: Real (-1) by default; < / > step 0..23 wrapping; Fix/Real toggles between -1 and shown hour.
    {
        CHECK(s.clock == -1);
        const MenuRow* r = find(s, kRowClock);
        CHECK(r && r->value == "Real");
        const std::time_t now_t = std::time(nullptr);
        const int now_h = std::localtime(&now_t) ? std::localtime(&now_t)->tm_hour : 12;
        CHECK(choose_row(kRowClock, 2, s) == MenuResult::Changed && s.clock == (now_h + 1) % 24);
        s.clock = 12;
        r = find(s, kRowClock);
        CHECK(r && r->value == "12:00");
        CHECK(choose_row(kRowClock, 2, s) == MenuResult::Changed && s.clock == 13);
        CHECK(choose_row(kRowClock, 0, s) == MenuResult::Changed && s.clock == 12);
        s.clock = 23;
        CHECK(choose_row(kRowClock, 2, s) == MenuResult::Changed && s.clock == 0);
        CHECK(choose_row(kRowClock, 0, s) == MenuResult::Changed && s.clock == 23);
        CHECK(choose_row(kRowClock, 3, s) == MenuResult::Changed && s.clock == -1);
        CHECK(choose_row(kRowClock, 3, s) == MenuResult::Changed && s.clock == now_h);
        s.clock = -1;
    }

    // The renderers: software has no resolution, textures or widescreen.
    s.gpu = false;
    CHECK(choose_row(kRowResolution, 2, s) == MenuResult::None);
    CHECK(choose_row(kRowWide, 2, s) == MenuResult::None && !s.wide);
    CHECK(choose_row(kRowTextures, 3, s) == MenuResult::None);
    CHECK(choose_row(kRowRenderer, 1, s) == MenuResult::Changed && s.gpu && !s.compute);
    CHECK(choose_row(kRowResolution, 3, s) == MenuResult::Changed && s.scale == 6);
    CHECK(choose_row(kRowWide, 2, s) == MenuResult::Changed && s.wide && s.wide_mode == 1);  // (16:9)
    CHECK(choose_row(kRowWide, 0, s) == MenuResult::Changed && !s.wide);
    // Software and OpenGL only: Compute is for developers (--renderer compute), and a run on it shows OpenGL.
    CHECK(choose_row(kRowRenderer, 2, s) == MenuResult::None && s.gpu && !s.compute);
    s.compute = true;
    {
        const MenuRow* r = find(s, kRowRenderer);
        CHECK(r && r->choices.size() == 2 && r->choices[1] == "OpenGL" && r->chosen == 1);
    }
    CHECK(choose_row(kRowTextures, 1, s) == MenuResult::None);  // (a Compute run: no texture filtering)
    CHECK(choose_row(kRowRenderer, 1, s) == MenuResult::Changed && s.gpu && !s.compute);
    s.gpu_failed = true;
    s.gpu = s.compute = false;
    CHECK(choose_row(kRowRenderer, 1, s) == MenuResult::None && !s.gpu);
    {
        const MenuRow* r = find(s, kRowRenderer);
        CHECK(r && r->enabled.size() == 2 && r->enabled[0] && !r->enabled[1]);
    }

    // The minimap's hints: on unless turned off, a choice of their own.
    CHECK(s.minimap_hints && choose_row(kRowMinimapHints, 0, s) == MenuResult::Changed && !s.minimap_hints);
    CHECK(choose_row(kRowMinimapHints, 1, s) == MenuResult::Changed && s.minimap_hints);
    CHECK(s.vehicle_hints && choose_row(kRowVehicleHints, 0, s) == MenuResult::Changed && !s.vehicle_hints);

    // The minimap's edit mode: only with the minimap shown and one screen.
    s.minimap = true, s.layout = Layout::Bottom;
    CHECK(choose_row(kRowMinimapEdit, 0, s) == MenuResult::MinimapEdit);
    s.layout = Layout::Both;
    CHECK(choose_row(kRowMinimapEdit, 0, s) == MenuResult::None);
    {
        const MenuRow* r = find(s, kRowMinimapEdit);
        CHECK(r && !r->usable());
    }

    // Button actions: a patched ROM plays Link itself.
    s.rom_patched = true;
    CHECK(choose_row(kRowPadPlay, 1, s) == MenuResult::None);
    {
        const MenuRow* r = find(s, kRowPadPlay);
        CHECK(r && !r->usable() && r->chosen == 0);
    }

    // The train's two options only with its controls on.
    s.game = MenuGame::SpiritTracks;
    s.train = 7;
    CHECK(choose_row(kRowTrainDetent, 0, s) == MenuResult::Changed && s.train == 5);
    CHECK(choose_row(kRowTrain, 0, s) == MenuResult::Changed && s.train == 4);
    CHECK(choose_row(kRowTrainQueue, 0, s) == MenuResult::None && s.train == 4);
    {
        const MenuRow* r = find(s, kRowTrainQueue);
        CHECK(r && !r->usable());
    }
    // The flute: Left / Right pick a song (round), A plays it.
    s.flute_song = 0;
    CHECK(choose_row(kRowFluteSong, 0, s) == MenuResult::Changed && s.flute_song == 4);
    CHECK(choose_row(kRowFluteSong, 2, s) == MenuResult::Changed && s.flute_song == 0);
    CHECK(choose_row(kRowFluteSong, 1, s) == MenuResult::None && s.flute_song == 0);  // (the name never plays)
    CHECK(choose_row(kRowFluteSong, 3, s) == MenuResult::FluteSong);
    CHECK(choose_row(kRowAutoDuet, 1, s) == MenuResult::Changed && s.auto_duet);
    CHECK(s.auto_blow);  // (Auto Blow: on at first)
    CHECK(choose_row(kRowAutoBlow, 0, s) == MenuResult::Changed && !s.auto_blow);
    CHECK(choose_row(kRowAutoBlow, 1, s) == MenuResult::Changed && s.auto_blow);
    CHECK(!s.flute_buttons);  // (Flute buttons: off at first)
    CHECK(choose_row(kRowFluteButtons, 1, s) == MenuResult::Changed && s.flute_buttons);
    CHECK(choose_row(kRowFluteButtons, 0, s) == MenuResult::Changed && !s.flute_buttons);
    {
        MenuState eu = s;
        eu.flute_buttons_ok = false;
        const MenuRow* fb = find(eu, kRowFluteButtons);
        CHECK(fb && !fb->usable());
        CHECK(choose_row(kRowFluteButtons, 1, eu) == MenuResult::None && !eu.flute_buttons);
    }

    // The ship (Phantom Hourglass).
    s.game = MenuGame::PhantomHourglass;
    s.boat = 1;
    CHECK(choose_row(kRowShip, 0, s) == MenuResult::Changed && s.boat == 0);

    // The button map: layouts, resets.
    s.buttons = ntr::xbox_button_map();
    CHECK(choose_row(kRowPadLayout, 0, s) == MenuResult::Changed && s.buttons.pad == ntr::nintendo_button_map().pad);
    CHECK(choose_row(kRowPadLayout, 2, s) == MenuResult::None);
    {  // The screen swap and the blow: rows of the Gamepad buttons page, bound by a controller's button alone.
        MenuState d = s;
        const std::vector<MenuRow> pads = build_rows(d, MenuTab::Controls, MenuPage::PadButtons);
        CHECK(pads.size() == size_t(ntr::kPadSlots));
        const MenuRow* swap = row_of(pads, kRowPadBind0 + ntr::kSlotSwap);
        CHECK(swap && swap->value == "L3" && row_of(pads, kRowPadBind0 + ntr::kSlotBlow)->value == "R3" && pads.back().value == "-");
        Menu menu;
        menu.open = true, menu.tab = int(MenuTab::Controls), menu.page = MenuPage::PadButtons;
        menu.capture = ntr::menu_detail::capture_of(kRowPadBind0 + ntr::kSlotBlow);
        CHECK(menu.capture > kDsButtons + 2);  // (not Blow, the lid or the Zelda key of the keys page)
        CHECK(row_of(build_rows(d, MenuTab::Controls, MenuPage::PadButtons, menu.capture), kRowPadBind0 + ntr::kSlotBlow)->value == "Press a button...");
        CHECK(menu.bind_input(-1, SDL_SCANCODE_P, d) == MenuResult::None && menu.bind_input(ntr::kPadLeftTrigger, 0, d) == MenuResult::None);
        CHECK(menu.bind_input(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0, d) == MenuResult::Changed && menu.capture == -1);
        CHECK(d.buttons.blow_pad == ntr::kPadLeftShoulder && d.buttons.pad[ntr::kDsL] == ntr::kPadRightStick);
        CHECK(row_of(build_rows(d, MenuTab::Controls, MenuPage::Main), kRowPadLayout)->chosen == 2);
        CHECK(choose_row(kRowPadLayout, 0, d) == MenuResult::Changed && d.buttons.blow_pad == ntr::kPadRightStick);
        // The mouse cursor's: a back paddle, not A; B cancels while it has none. Its key: on the Keyboard keys page.
        menu.capture = ntr::menu_detail::capture_of(kRowPadBind0 + ntr::kSlotCursor);
        const int b_pad = d.buttons.pad[ntr::kDsB], a_pad = d.buttons.pad[ntr::kDsA];
        CHECK(menu.bind_input(a_pad, 0, d) == MenuResult::None && menu.capture >= 0);
        CHECK(menu.bind_input(b_pad, 0, d) == MenuResult::None && menu.capture == -1 && d.buttons.cursor_pad == ntr::kPadNone);
        menu.capture = ntr::menu_detail::capture_of(kRowPadBind0 + ntr::kSlotCursor);
        CHECK(menu.bind_input(ntr::kPadPaddle1, 0, d) == MenuResult::Changed && d.buttons.cursor_pad == ntr::kPadPaddle1);
        for (int slot = ntr::kSlotSave; slot < ntr::kPadSlots; slot++) {  // (the same for these; a key is no answer)
            menu.capture = ntr::menu_detail::capture_of(kRowPadBind0 + slot);
            CHECK(menu.bind_input(-1, SDL_SCANCODE_P, d) == MenuResult::None && menu.bind_input(a_pad, 0, d) == MenuResult::None && menu.capture >= 0);
            CHECK(menu.bind_input(b_pad, 0, d) == MenuResult::None && menu.capture == -1);
            menu.capture = ntr::menu_detail::capture_of(kRowPadBind0 + slot);
            CHECK(menu.bind_input(ntr::kPadPaddle2, 0, d) == MenuResult::Changed && ntr::slot_of_pad(d.buttons, ntr::kPadPaddle2) == slot);
        }
        menu.page = MenuPage::KeyboardKeys, menu.capture = ntr::menu_detail::capture_of(kRowKeyCursor);
        CHECK(menu.capture != ntr::menu_detail::capture_of(kRowKeyZelda) && menu.bind_input(ntr::kPadWest, 0, d) == MenuResult::None);
        CHECK(menu.bind_input(-1, SDL_SCANCODE_P, d) == MenuResult::Changed && d.buttons.cursor_key == SDL_SCANCODE_P);
    }
    ntr::apply_wasd_keys(s.buttons);
    CHECK(choose_row(kRowKeyReset, 0, s) == MenuResult::Changed);
    {
        ntr::ButtonMap d = s.buttons;
        ntr::apply_default_keys(d);
        CHECK(d.key == s.buttons.key);
    }
    CHECK(!s.vehicle_reset);  // (only "Reset all" touches the train's or the ship's)
    CHECK(choose_row(kRowBindReset, 0, s) == MenuResult::Changed);
    CHECK(s.vehicle_reset);
    CHECK(s.buttons.pad == ntr::default_button_map().pad && s.buttons.key == ntr::default_button_map().key);

    // A developer row's choice says what it asks for.
    MenuState d = full_state(MenuGame::PhantomHourglass);
    CHECK(choose_row(int(kRowDev0) + int(ntr::dev::kSandbox), 0, d) == MenuResult::Dev && d.dev.action == ntr::dev::Action::SandboxOn);
    CHECK(choose_row(kMenuRowCount + 5, 0, d) == MenuResult::None);
}

// The rows main gained in the old per-game menus while the shared menu was being made, carried into it with the same
// labels, defaults (Off), choices and rules: the texture filter (OpenGL only), the 3D frame rate, Single, Phantom
// Hourglass's options (sailing speed and the sea camera, the free camera, rumble, the action prompt), Button names in
// text (both games, Spirit Tracks once it has rules) and Spirit Tracks' warp "Go now".
void carried_rows() {
    const std::vector<std::string> m = all_manifest();
    for (const char* k : {"ship.sail_speed", "ship.sea_camera", "ship.fishing_assist", "fight.auto_hourglass", "puzzle.auto_solve", "controls.rumble"}) {
        CHECK(has_key(m, "ph", k));
        CHECK(!has_key(m, "st", k));
    }
    for (const char* k : {"controls.button_text", "controls.button_icons", "controls.adventure_menu", "controls.free_camera",
                          "display.action_prompt", "display.prompt_style", "display.two_screen"})
        CHECK(has_key(m, "ph", k) && has_key(m, "st", k));
    for (const char* k : {"zelda.move", "bind.zelda"}) CHECK(has_key(m, "st", k) && !has_key(m, "ph", k));

    // Every new option starts Off (a player who never opens the menu sees no change), but Button icons: how the names
    // the other options and the hints show are drawn.
    for (MenuGame game : {MenuGame::PhantomHourglass, MenuGame::SpiritTracks}) {
        MenuState d;
        d.game = game;
        d.gpu = true;
        for (int id : {int(kRowTextures), int(kRowFrameRate), int(kRowSailSpeed), int(kRowSeaCam), int(kRowFreeCam),
                       int(kRowRumble), int(kRowActionPrompt), int(kRowButtonText),
                       int(kRowZeldaMove)}) {
            const MenuRow* r = find(d, id);
            if (!r) continue;  // (a row the other game has)
            CHECK(r->chosen == 0);
        }
        CHECK(d.adventure_menu && find(d, kRowAdventureMenu) && find(d, kRowAdventureMenu)->chosen == 1);
        CHECK(d.button_icons && find(d, kRowButtonIcons) && find(d, kRowButtonIcons)->chosen == 1);
        CHECK(!d.one_camera && find(d, kRowTwoScreen) && find(d, kRowTwoScreen)->chosen == 0);
        CHECK(d.textures == 0 && d.frame_rate == 0 && !d.interp && d.sail_speed == 0 && !d.sea_cam_invert &&
              !d.free_cam && !d.rumble && !d.action_prompt && !d.button_text && d.zelda_move == 0 && !d.goron_direct);
    }

    MenuState s;
    // The texture filter: eight choices with the OpenGL renderer; greyed (and kept) with Compute or Software.
    // OpenGL is the default renderer, so a player who never changed it can pick a filter at once; it is still Off.
    s.gpu = true, s.compute = false;
    {
        const MenuRow* r = find(s, kRowTextures);
        CHECK(r && r->usable() && r->chosen == 0 && s.textures == 0);
    }
    {
        const MenuRow* r = find(s, kRowTextures);
        CHECK(r && r->label == "Texture filter" && r->choices.size() == 8 && r->usable());
        CHECK(r && r->choices[1] == "Smooth" && r->choices[4] == "xBR 4x" && r->choices[7] == "HQ4x");
    }
    CHECK(choose_row(kRowTextures, 7, s) == MenuResult::Changed && s.textures == 7);
    CHECK(choose_row(kRowTextures, 9, s) == MenuResult::Changed && s.textures == 7);  // (clamped)
    s.compute = true;
    {
        const MenuRow* r = find(s, kRowTextures);
        CHECK(r && !r->usable() && r->chosen == 0 && r->enabled[0] && !r->enabled[1]);
        CHECK(r && r->help.find("HQ4x") != std::string::npos);  // (what is kept for OpenGL)
    }
    CHECK(choose_row(kRowTextures, 2, s) == MenuResult::None && s.textures == 7);
    CHECK(choose_row(kRowTextures, 0, s) == MenuResult::Changed && s.textures == 0);
    s.gpu = false, s.compute = false;
    CHECK(choose_row(kRowTextures, 1, s) == MenuResult::None);

    // Autosave: every 5 minutes until the player chooses; minutes.
    {
        const MenuRow* r = find(s, kRowAutosave);
        CHECK(r && r->chosen == 1 && r->choices.size() == 5 && s.autosave == 5);
    }
    CHECK(choose_row(kRowAutosave, 2, s) == MenuResult::Changed && s.autosave == 10 && find(s, kRowAutosave)->chosen == 2);
    CHECK(choose_row(kRowAutosave, 0, s) == MenuResult::Changed && s.autosave == 0);
    // The volumes: each its own, all under one heading, and one row that puts them back.
    CHECK(find(s, kRowMasterVolume)->section != "" && find(s, kRowMusicVolume)->chosen == 10);
    CHECK(choose_row(kRowMusicVolume, 0, s) == MenuResult::Changed && s.music_volume == 0 && s.sfx_volume == 100);
    CHECK(choose_row(kRowSfxVolume, 5, s) == MenuResult::Changed && s.sfx_volume == 50 && s.beep_volume == 100);
    CHECK(choose_row(kRowBeepVolume, 2, s) == MenuResult::Changed && s.beep_volume == 20 && s.master_volume == 100);
    CHECK(choose_row(kRowMuteBackground, 1, s) == MenuResult::Changed && s.mute_background);
    CHECK(find(s, kRowSfxVolume)->chosen == 5 && find(s, kRowBeepVolume)->chosen == 2);
    CHECK(choose_row(kRowAudioReset, 0, s) == MenuResult::Changed && s.music_volume == 100 && s.sfx_volume == 100 &&
          s.beep_volume == 100 && s.master_volume == 100 && !s.mute_background);

    // VSync: a PC row, off until it is turned on.
    {
        const MenuRow* r = find(s, kRowVsync);
        CHECK(r && r->usable() && r->chosen == 0 && r->badge == "PC" && !s.vsync);
    }
    CHECK(choose_row(kRowVsync, 1, s) == MenuResult::Changed && s.vsync && find(s, kRowVsync)->chosen == 1);
    CHECK(choose_row(kRowVsync, 0, s) == MenuResult::Changed && !s.vsync);

    // The 3D frame rate: Off, 60, 120, 144, 165, 240; on is the blended 3D (interp).
    {
        const MenuRow* r = find(s, kRowFrameRate);
        CHECK(r && r->choices.size() == 6 && r->choices[0] == "Off" && r->choices[5] == "240" && r->badge.empty());
    }
    CHECK(choose_row(kRowFrameRate, 3, s) == MenuResult::Changed && s.frame_rate == 3 && s.interp);
    CHECK(find(s, kRowFrameRate)->chosen == 3);
    CHECK(choose_row(kRowFrameRate, 0, s) == MenuResult::Changed && s.frame_rate == 0 && !s.interp);
    s.interp = true;  // (an old settings file: interpolate=1 and no frame_rate reads as 60)
    CHECK(find(s, kRowFrameRate)->chosen == 1);
    s.interp = false;

    // Screen: Single / Auto; no minimap to place then.
    {
        const MenuRow* r = find(s, kRowScreen);
        CHECK(r && r->choices.size() == 5 && r->choices[3] == "Single" && r->choices[4] == "Auto");
    }
    s.minimap = true;
    CHECK(choose_row(kRowScreen, 3, s) == MenuResult::Changed && s.layout == Layout::Single);
    CHECK(choose_row(kRowScreen, 4, s) == MenuResult::Changed && s.layout == Layout::Auto);
    CHECK(choose_row(kRowScreen, 5, s) == MenuResult::None && s.layout == Layout::Auto);
    CHECK(choose_row(kRowMinimapEdit, 0, s) == MenuResult::None);
    CHECK(find(s, kRowMinimapEdit) && !find(s, kRowMinimapEdit)->usable());
    CHECK(find(s, kRowScreen)->chosen == 4);
    s.layout = Layout::Bottom;

    // Phantom Hourglass's options, on the USA release.
    s.game = MenuGame::PhantomHourglass;
    s.europe = false;
    CHECK(choose_row(kRowSailSpeed, 2, s) == MenuResult::Changed && s.sail_speed == 2);
    CHECK(find(s, kRowSailSpeed)->chosen == 2);
    CHECK(choose_row(kRowSeaCam, 1, s) == MenuResult::Changed && s.sea_cam_invert);
    CHECK(find(s, kRowFishing)->chosen == 0 && choose_row(kRowFishing, 1, s) == MenuResult::Changed && s.fishing_assist);
    CHECK(find(s, kRowAutoHourglass)->chosen == 0 && choose_row(kRowAutoHourglass, 1, s) == MenuResult::Changed && s.auto_hourglass);
    CHECK(!ntr::kAutoPuzzlesDefault);  // (off until the player turns it on; the phone's copy: MenuRowsTest)
    CHECK(find(s, kRowAutoPuzzles)->chosen == 0 && choose_row(kRowAutoPuzzles, 1, s) == MenuResult::Changed && s.auto_puzzles);
    CHECK(find(s, kRowAutoPuzzles)->chosen == 1 && choose_row(kRowAutoPuzzles, 0, s) == MenuResult::Changed && !s.auto_puzzles);
    CHECK(find(s, kRowGoron)->chosen == 0 && choose_row(kRowGoron, 1, s) == MenuResult::Changed && s.goron_direct);
    CHECK(choose_row(kRowFreeCam, 1, s) == MenuResult::Changed && s.free_cam);
    CHECK(choose_row(kRowAdventureMenu, 0, s) == MenuResult::Changed && !s.adventure_menu);
    CHECK(choose_row(kRowAdventureMenu, 1, s) == MenuResult::Changed && s.adventure_menu);
    CHECK(choose_row(kRowRumble, 1, s) == MenuResult::Changed && s.rumble);
    CHECK(choose_row(kRowActionPrompt, 1, s) == MenuResult::Changed && s.action_prompt);
    CHECK(choose_row(kRowButtonText, 1, s) == MenuResult::Changed && s.button_text);
    CHECK(choose_row(kRowButtonIcons, 0, s) == MenuResult::Changed && !s.button_icons);
    for (int id : {int(kRowFreeCam), int(kRowAdventureMenu), int(kRowActionPrompt)})
        CHECK(find(s, id)->usable() && find(s, id)->chosen == 1);
    // ...and the same on the Europe release.
    s.europe = true;
    CHECK(find(s, kRowSailSpeed)->chosen == 2 && find(s, kRowFreeSailing)->usable());
    for (int id : {int(kRowFreeCam), int(kRowAdventureMenu), int(kRowActionPrompt)})
        CHECK(find(s, id)->usable() && find(s, id)->chosen == 1);
    for (int id : {int(kRowSeaCam), int(kRowRumble), int(kRowButtonText)}) CHECK(find(s, id)->usable());
    CHECK(choose_row(kRowSailSpeed, 1, s) == MenuResult::Changed && s.sail_speed == 1);
    CHECK(choose_row(kRowSailSpeed, 0, s) == MenuResult::Changed && s.sail_speed == 0);
    CHECK(choose_row(kRowFreeCam, 0, s) == MenuResult::Changed && !s.free_cam);
    // (Spirit Tracks' Europe release: neither of the two)
    s.game = MenuGame::SpiritTracks;
    for (int id : {int(kRowFreeCam), int(kRowAdventureMenu)}) CHECK(!find(s, id)->usable());
    s.game = MenuGame::PhantomHourglass;
    s.europe = false;

    // Linebeck's sailing calls: off with Free sailing; without it always on, and what was chosen is kept.
    CHECK(s.free_sailing && !s.sailing_calls && find(s, kRowSailingCalls)->usable() && find(s, kRowSailingCalls)->chosen == 0);
    s.free_sailing = false;
    CHECK(!find(s, kRowSailingCalls)->usable() && find(s, kRowSailingCalls)->chosen == 1);
    CHECK(choose_row(kRowSailingCalls, 0, s) == MenuResult::None && !s.sailing_calls);
    s.free_sailing = true;
    CHECK(choose_row(kRowSailingCalls, 1, s) == MenuResult::Changed && s.sailing_calls && find(s, kRowSailingCalls)->chosen == 1);
    CHECK(choose_row(kRowSailingCalls, 0, s) == MenuResult::Changed && !s.sailing_calls);

    // Where they are: the ship's beside the ship, the camera and rumble in Controls; what makes the game easier to play
    // or to read in Accessibility, both games in the same order, and each row in one tab only.
    {
        auto tab_of = [&](int id) {
            for (int t = 0; t < kMenuTabs; t++)
                if (row_of(build_rows(s, MenuTab(t), MenuPage::Main), id)) return MenuTab(t);
            return MenuTab::Count;
        };
        CHECK(tab_of(kRowSailSpeed) == MenuTab::Game && tab_of(kRowSeaCam) == MenuTab::Game);
        CHECK(tab_of(kRowFreeCam) == MenuTab::Controls && tab_of(kRowRumble) == MenuTab::Controls);
        CHECK(tab_of(kRowAdventureMenu) == MenuTab::Controls);
        CHECK(tab_of(kRowLid) == MenuTab::Game);
        for (int id : {kRowMasterVolume, kRowMusicVolume, kRowSfxVolume, kRowBeepVolume, kRowMuteBackground, kRowAudioReset})
            CHECK(tab_of(id) == MenuTab::Audio);
        {  // (for testing: with the developer rows, below Game speed)
            MenuState d = s;
            d.dev.on = true;
            const std::vector<MenuRow> rows = build_rows(d, MenuTab::Dev, MenuPage::Main);
            size_t at = 0;
            while (at < rows.size() && rows[at].id != kRowUnpaced) at++;
            CHECK(at > 0 && at < rows.size() && rows[at - 1].id == kRowDev0 + ntr::dev::kSpeed);
            CHECK(choose_row(kRowUnpaced, 1, d) == MenuResult::Changed && d.unpaced);
        }
        auto ids = [](const MenuState& m) {
            std::vector<int> v;
            for (const MenuRow& r : build_rows(m, MenuTab::Accessibility, MenuPage::Main)) v.push_back(r.id);
            return v;
        };
        const std::vector<int> text{kRowItemHold, kRowHdText, kRowSubtitles, kRowMinimapHints, kRowVehicleHints, kRowButtonText, kRowButtonIcons,
                                    kRowActionPrompt, kRowPromptStyle};
        std::vector<int> ph{kRowAutoPuzzles, kRowFishing, kRowAutoHourglass}, st{kRowAutoBlow, kRowAutoDuet, kRowFluteButtons};
        ph.insert(ph.end(), text.begin(), text.end());
        st.insert(st.end(), text.begin(), text.end());
        MenuState other = s;
        other.game = MenuGame::SpiritTracks;
        other.button_text_rules = true;
        CHECK(ids(s) == ph && ids(other) == st);
        for (const MenuState* m : {&s, &other}) {
            std::set<int> seen;
            for (int t = 0; t < kMenuTabs; t++)
                for (const MenuRow& r : build_rows(*m, MenuTab(t), MenuPage::Main)) CHECK(seen.insert(r.id).second);
        }
    }

    // Spirit Tracks: Button names in text only once it has rules; no ship, camera or rumble rows. Phantom Hourglass
    // has no Phantom Zelda.
    CHECK(!find(s, kRowZeldaMove) && !find(s, kRowKeyZelda));
    s.game = MenuGame::SpiritTracks;
    s.button_text_rules = false;
    CHECK(!find(s, kRowButtonText) && find(s, kRowButtonIcons));  // (the prompt and the hints have icons too)
    s.button_text_rules = true;
    CHECK(find(s, kRowButtonText) && find(s, kRowButtonText)->label == "Button names in text");
    for (int id : {int(kRowSailSpeed), int(kRowSeaCam), int(kRowFishing), int(kRowAutoHourglass), int(kRowAutoPuzzles), int(kRowGoron), int(kRowRumble), int(kRowSailingCalls)}) CHECK(!find(s, id));
    CHECK(find(s, kRowAdventureMenu) && find(s, kRowAdventureMenu)->label == "Adventure menu");
    CHECK(find(s, kRowFreeCam) && find(s, kRowFreeCam)->label == "Free camera");

    // Two-screen scenes (Single's boss fights): in Display after Screen, both games.
    for (MenuGame game : {MenuGame::PhantomHourglass, MenuGame::SpiritTracks}) {
        MenuState d;
        d.game = game;
        const std::vector<MenuRow> rows = build_rows(d, MenuTab::Display, MenuPage::Main);
        CHECK(rows.size() > 1 && rows[0].id == kRowScreen && rows[1].id == kRowTwoScreen);
        CHECK(rows[1].label == "Two-screen scenes" && rows[1].choices.size() == 2 && rows[1].choices[1] == "One camera");
        CHECK(!d.one_camera && find(d, kRowTwoScreen)->chosen == 0);
        CHECK(choose_row(kRowTwoScreen, 1, d) == MenuResult::Changed && d.one_camera);
        CHECK(find(d, kRowTwoScreen)->chosen == 1);
        CHECK(choose_row(kRowTwoScreen, 0, d) == MenuResult::Changed && !d.one_camera);
        // (Single has its own choice, on at first; the other layouts' stays as it was)
        d.layout = Layout::Single;
        CHECK(d.single_one_camera && find(d, kRowTwoScreen)->chosen == 1);
        CHECK(choose_row(kRowTwoScreen, 0, d) == MenuResult::Changed && !d.single_one_camera && !d.one_camera);
        CHECK(choose_row(kRowTwoScreen, 1, d) == MenuResult::Changed && d.single_one_camera && !d.one_camera);
        d.layout = Layout::Bottom;
        CHECK(find(d, kRowTwoScreen)->chosen == 0);
    }

    // Spirit Tracks' action prompt (st_prompt.hpp): on both of its releases.
    {
        MenuState d;
        d.game = MenuGame::SpiritTracks;
        d.europe = true;
        const MenuRow* r = find(d, kRowActionPrompt);
        CHECK(r && r->usable() && r->chosen == 0 && r->label == "Action prompt");
        CHECK(find(d, kRowPromptStyle) && !find(d, kRowPromptStyle)->usable());  // (nothing to style while it is off)
        CHECK(choose_row(kRowActionPrompt, 1, d) == MenuResult::Changed && d.action_prompt);
        CHECK(find(d, kRowActionPrompt)->chosen == 1);
        CHECK(find(d, kRowPromptStyle)->usable() && find(d, kRowPromptStyle)->chosen == 0);
        CHECK(choose_row(kRowPromptStyle, 3, d) == MenuResult::Changed && d.prompt_style == 3);
        CHECK(find(d, kRowPromptStyle)->chosen == 3 && find(d, kRowPromptStyle)->choices.back() == "No box");
    }

    // Phantom Zelda (st_zelda.hpp): in Game beside the flute; the USA release's only (zelda_ok).
    {
        MenuState d;
        d.game = MenuGame::SpiritTracks;
        d.zelda_ok = true;
        const MenuRow* r = find(d, kRowZeldaMove);
        CHECK(r && r->label == "Phantom Zelda controls" && r->section == "PHANTOM ZELDA" && r->usable() && r->chosen == 0);
        CHECK(r->choices.size() == 3 && r->choices[0] == "Drawn path (DS)" && r->choices[1] == "Free move" && r->choices[2] == "Direct");
        CHECK(row_of(build_rows(d, MenuTab::Game, MenuPage::Main), kRowZeldaMove));
        CHECK(choose_row(kRowZeldaMove, 1, d) == MenuResult::Changed && d.zelda_move == 1);
        CHECK(find(d, kRowZeldaMove)->chosen == 1);
        CHECK(choose_row(kRowZeldaMove, 2, d) == MenuResult::Changed && d.zelda_move == 2 && find(d, kRowZeldaMove)->chosen == 2);
        CHECK(choose_row(kRowZeldaMove, 1, d) == MenuResult::Changed && d.zelda_move == 1);
        d.zelda_ok = false;  // (Europe: the DS's stylus; the setting is kept for a USA ROM)
        r = find(d, kRowZeldaMove);
        CHECK(r && r->chosen == 0 && r->enabled[0] && !r->enabled[1] && !r->enabled[2] && !r->reason.empty());
        CHECK(choose_row(kRowZeldaMove, 1, d) == MenuResult::None && d.zelda_move == 1);
        // The Zelda key: the Keyboard keys page, after Blow and Lid; it swaps with a key already in use.
        const std::vector<MenuRow> keys = build_rows(d, MenuTab::Controls, MenuPage::KeyboardKeys);
        const MenuRow* k = row_of(keys, kRowKeyZelda);
        CHECK(k && std::string(k->key) == "bind.zelda" && k->kind == RowKind::Capture);
        CHECK(d.buttons.zelda_key == 21);  // (R)
        CHECK(ntr::menu_detail::capture_of(kRowKeyZelda) == kDsButtons + 2);
        Menu menu;
        menu.open = true;
        menu.page = MenuPage::KeyboardKeys;
        menu.capture = kDsButtons + 2;
        const int was_lid = d.buttons.lid_key;
        CHECK(menu.bind_input(-1, was_lid, d) == MenuResult::Changed && menu.capture == -1);
        CHECK(d.buttons.zelda_key == was_lid && d.buttons.lid_key == 21);
    }

    // Spirit Tracks' warp: "Go now" beside Arm, the game's own warp at once.
    {
        MenuState d = full_state(MenuGame::SpiritTracks);
        const MenuRow* r = find(d, int(kRowDev0) + int(ntr::dev::kWarp));
        CHECK(r && r->kind == RowKind::Stepper && r->choices.size() == 5 && r->choices[4] == "Go now" && r->enabled[4]);
        CHECK(choose_row(int(kRowDev0) + int(ntr::dev::kWarp), 4, d) == MenuResult::Dev &&
              d.dev.action == ntr::dev::Action::WarpNow);
        MenuState p = full_state(MenuGame::PhantomHourglass);  // (Phantom Hourglass: armed warps only)
        r = find(p, int(kRowDev0) + int(ntr::dev::kWarp));
        CHECK(r && r->choices.size() == 4);
    }
}

// A few keys at once (as the main loop gives them).
MenuResult keys(Menu& m, MenuState& s, std::initializer_list<SDL_Scancode> list) {
    MenuResult last = MenuResult::None;
    for (SDL_Scancode k : list) last = m.key(k, s);
    return last;
}

int focus_id(const Menu& m, const MenuState& s) {
    const std::vector<MenuRow> r = m.rows(s);
    return m.focus >= 0 && m.focus < int(r.size()) ? r[size_t(m.focus)].id : -1;
}

void focus_on(Menu& m, MenuState& s, MenuTab tab, int id) {
    m.tab = int(tab);
    m.reset();
    const std::vector<MenuRow> r = m.rows(s);
    for (size_t i = 0; i < r.size(); i++)
        if (r[i].id == id) m.focus = int(i);
    CHECK(focus_id(m, s) == id);
}

void input() {
    MenuState s = full_state(MenuGame::PhantomHourglass);
    s.autosave = 0;  // (its three cards come later on)
    s.dev.on = false;
    Menu m;
    m.open = true;

    // L / R: the tabs, round (no Dev tab without the developer flag).
    CHECK(m.on_tab(MenuTab::Game));
    keys(m, s, {SDL_SCANCODE_PAGEUP});
    CHECK(m.on_tab(MenuTab::Info));
    keys(m, s, {SDL_SCANCODE_PAGEUP});
    CHECK(m.on_tab(MenuTab::Trophies));  // (not Dev)
    keys(m, s, {SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_PAGEDOWN});
    CHECK(m.on_tab(MenuTab::Game));
    s.dev.on = true;
    keys(m, s, {SDL_SCANCODE_PAGEUP, SDL_SCANCODE_PAGEUP});
    CHECK(m.on_tab(MenuTab::Dev));
    s.dev.on = false;

    // Up / Down: the rows that can be chosen, round; a tab starts on its first.
    m.tab = int(MenuTab::Game);
    m.focus = 0;
    CHECK(focus_id(m, s) == kRowResume);
    keys(m, s, {SDL_SCANCODE_UP});
    CHECK(m.rows(s)[size_t(m.focus)].focusable());
    keys(m, s, {SDL_SCANCODE_DOWN});
    CHECK(focus_id(m, s) == kRowResume);
    keys(m, s, {SDL_SCANCODE_END});
    CHECK(m.focus == int(m.rows(s).size()) - 1 || !m.rows(s).back().focusable());
    keys(m, s, {SDL_SCANCODE_HOME});
    CHECK(focus_id(m, s) == kRowResume);
    m.tab = int(MenuTab::Info);  // (Info: read-outs, and the one row that can be chosen)
    m.focus = 0;
    keys(m, s, {SDL_SCANCODE_DOWN});
    CHECK(m.rows(s)[size_t(m.focus)].focusable());

    // A: Resume closes; Quit asks, with Cancel first.
    focus_on(m, s, MenuTab::Game, kRowResume);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && !m.open);
    m.open = true;
    focus_on(m, s, MenuTab::Game, kRowQuit);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == kRowQuit && m.modal_pick == 0);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == -1 && m.open);  // (Cancel)
    keys(m, s, {SDL_SCANCODE_RETURN, SDL_SCANCODE_RIGHT});
    CHECK(m.modal_pick == 1);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::Quit);
    keys(m, s, {SDL_SCANCODE_RETURN, SDL_SCANCODE_ESCAPE});  // (B: the question goes, the menu stays)
    CHECK(m.modal == -1 && m.open);

    // Continue loads another moment: it asks first, Cancel chosen. Only Load loads.
    s.resume_time = "12-11 18:00";
    focus_on(m, s, MenuTab::Game, kRowContinue);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == kRowContinue && m.modal_pick == 0);
    CHECK(row_of(m.rows(s), kRowContinue)->confirm.find("12-11 18:00") != std::string::npos);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == -1 && m.open);  // (A twice: nothing lost)
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN, SDL_SCANCODE_ESCAPE}) == MenuResult::None && m.modal == -1 && m.open);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN}) == MenuResult::Continue);
    m.open = true;
    s.resume_time.clear();  // (nothing to continue: nothing to ask)
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == -1);
    // Close the DS: at once, nothing is lost by it.
    focus_on(m, s, MenuTab::Game, kRowLid);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::PulseLid && m.modal == -1);
    m.open = true;

    // A toggle: Left / Right set it, A flips it.
    focus_on(m, s, MenuTab::Display, kRowFullscreen);
    s.fullscreen = false;
    CHECK(keys(m, s, {SDL_SCANCODE_RIGHT}) == MenuResult::Changed && s.fullscreen);
    CHECK(keys(m, s, {SDL_SCANCODE_RIGHT}) == MenuResult::None && s.fullscreen);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::Changed && !s.fullscreen);

    // A choice: Left / Right step it (no wrapping), A opens its list (the choice in use first), B closes the list.
    focus_on(m, s, MenuTab::Display, kRowScreen);
    s.layout = Layout::Bottom;  // (Touch, Top, Both)
    CHECK(keys(m, s, {SDL_SCANCODE_LEFT}) == MenuResult::None && s.layout == Layout::Bottom);
    CHECK(keys(m, s, {SDL_SCANCODE_RIGHT}) == MenuResult::Changed && s.layout == Layout::Top);
    keys(m, s, {SDL_SCANCODE_RETURN});
    CHECK(m.popup == kRowScreen && m.popup_pick == int(Layout::Top));
    keys(m, s, {SDL_SCANCODE_ESCAPE});
    CHECK(m.popup == -1 && m.open && s.layout == Layout::Top);
    keys(m, s, {SDL_SCANCODE_RETURN, SDL_SCANCODE_DOWN});
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::Changed && s.layout == Layout::Both && m.popup == -1);

    // A list skips what can't be chosen (the renderer that failed).
    s.gpu_failed = true, s.gpu = false;
    focus_on(m, s, MenuTab::Graphics, kRowRenderer);
    keys(m, s, {SDL_SCANCODE_RETURN, SDL_SCANCODE_DOWN});
    CHECK(m.popup_pick == 0);
    keys(m, s, {SDL_SCANCODE_ESCAPE});
    CHECK(keys(m, s, {SDL_SCANCODE_RIGHT}) == MenuResult::None && !s.gpu);
    s.gpu_failed = false, s.gpu = true;

    // The binding pages: A opens one, A waits for the button, the button binds it, B goes back to the row that
    // opened the page; Esc while waiting cancels.
    focus_on(m, s, MenuTab::Controls, kRowPadPage);
    keys(m, s, {SDL_SCANCODE_RETURN});
    CHECK(m.page == MenuPage::PadButtons);
    CHECK(m.rows(s)[size_t(m.focus)].kind == RowKind::Capture);
    const int first = m.rows(s)[size_t(m.focus)].id - kRowPadBind0;
    keys(m, s, {SDL_SCANCODE_RETURN});
    CHECK(m.capture == first);
    CHECK(keys(m, s, {SDL_SCANCODE_DOWN}) == MenuResult::None && m.capture == first);  // (waiting: keys do nothing)
    CHECK(m.bind_input(SDL_GAMEPAD_BUTTON_GUIDE, 0, s) == MenuResult::None && m.capture == first);  // (reserved)
    CHECK(m.bind_input(SDL_GAMEPAD_BUTTON_NORTH, 0, s) == MenuResult::Changed && m.capture == -1);
    CHECK(s.buttons.pad[size_t(first)] == SDL_GAMEPAD_BUTTON_NORTH);
    keys(m, s, {SDL_SCANCODE_RETURN});
    CHECK(m.bind_input(-1, SDL_SCANCODE_ESCAPE, s) == MenuResult::None && m.capture == -1);
    keys(m, s, {SDL_SCANCODE_ESCAPE});
    CHECK(m.page == MenuPage::Main && m.open && focus_id(m, s) == kRowPadPage);
    focus_on(m, s, MenuTab::Controls, kRowKeyPage);
    keys(m, s, {SDL_SCANCODE_RETURN, SDL_SCANCODE_RETURN});
    CHECK(m.page == MenuPage::KeyboardKeys && m.capture >= 0);
    CHECK(m.bind_input(SDL_GAMEPAD_BUTTON_SOUTH, 0, s) == MenuResult::None && m.capture >= 0);  // (keys only there)
    CHECK(m.bind_input(-1, SDL_SCANCODE_U, s) == MenuResult::Changed && m.capture == -1);
    keys(m, s, {SDL_SCANCODE_ESCAPE});
    CHECK(m.page == MenuPage::Main && focus_id(m, s) == kRowKeyPage);
    // B at the top closes the menu; Start (F1) closes it from anywhere.
    keys(m, s, {SDL_SCANCODE_ESCAPE});
    CHECK(!m.open);
    m.open = true;
    focus_on(m, s, MenuTab::Controls, kRowPadPage);
    keys(m, s, {SDL_SCANCODE_RETURN, SDL_SCANCODE_RETURN, SDL_SCANCODE_F1});
    CHECK(!m.open && m.capture == -1 && m.page == MenuPage::Main);
    m.open = true;

    // States: the slot moves round the grid; A gives its options; X saves (asking over a used slot); Y loads.
    m.tab = int(MenuTab::States);
    m.reset();
    s.slot = 1;
    CHECK(keys(m, s, {SDL_SCANCODE_LEFT}) == MenuResult::Changed && s.slot == 12);
    CHECK(keys(m, s, {SDL_SCANCODE_DOWN}) == MenuResult::Changed && s.slot == 4);
    // (Y asks: one press, and what was played since would be gone. A opens the slot's list, whose Load does not.)
    CHECK(keys(m, s, {SDL_SCANCODE_L}) == MenuResult::None && m.modal == Menu::kAskLoad && m.modal_pick == 0);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == -1 && m.open);  // (Cancel)
    CHECK(keys(m, s, {SDL_SCANCODE_L, SDL_SCANCODE_L, SDL_SCANCODE_ESCAPE}) == MenuResult::None && m.modal == -1 && m.open);
    CHECK(keys(m, s, {SDL_SCANCODE_L, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN}) == MenuResult::LoadState && s.slot == 4);
    m.open = true;
    CHECK(keys(m, s, {SDL_SCANCODE_S}) == MenuResult::None && m.modal == Menu::kAskOverwrite && m.modal_pick == 0);
    CHECK(keys(m, s, {SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN}) == MenuResult::SaveState);
    s.slot = 2;
    CHECK(keys(m, s, {SDL_SCANCODE_L}) == MenuResult::None && m.modal == -1);  // (nothing to load)
    CHECK(keys(m, s, {SDL_SCANCODE_S}) == MenuResult::SaveState && m.modal == -1);
    keys(m, s, {SDL_SCANCODE_RETURN});
    CHECK(m.popup == Menu::kPopupSlot && m.popup_pick == 1);  // (an empty slot: "Save here")
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::SaveState);
    s.slot = 1;
    keys(m, s, {SDL_SCANCODE_RETURN});
    CHECK(m.popup == Menu::kPopupSlot && m.popup_pick == 0);  // ("Load this state")
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::LoadState);
    // The autosaves: three cards after the slots, once Autosave is on or there is one. Loaded, never saved to.
    CHECK(menu_detail::state_cards(s) == kStateSlots);
    s.autosave = 10;
    CHECK(menu_detail::state_cards(s) == kStateCards);
    s.autosave = 0, s.slot_time[size_t(kStateSlots)] = "12-12 10:00";
    CHECK(menu_detail::state_cards(s) == kStateCards);
    s.slot = 1;
    CHECK(keys(m, s, {SDL_SCANCODE_LEFT}) == MenuResult::Changed && s.slot == 15);
    CHECK(keys(m, s, {SDL_SCANCODE_DOWN}) == MenuResult::Changed && s.slot == 3);
    CHECK(keys(m, s, {SDL_SCANCODE_UP}) == MenuResult::Changed && s.slot == 15);
    {  // An autosave chosen, then none left: Save is for the slot the menu shows, and goes there.
        MenuState t = s;
        t.autosave = 0, t.slot = kStateSlots + 2;
        for (int i = kStateSlots; i < kStateCards; i++) t.slot_time[size_t(i)].clear();
        CHECK(m.key(SDL_SCANCODE_S, t) == MenuResult::SaveState && t.slot == kStateSlots);
    }
    s.slot = 4;  // (its column has no autosave under it)
    CHECK(keys(m, s, {SDL_SCANCODE_UP}) == MenuResult::Changed && s.slot == 12);
    CHECK(keys(m, s, {SDL_SCANCODE_DOWN}) == MenuResult::Changed && s.slot == 4);
    s.slot = 13;
    CHECK(keys(m, s, {SDL_SCANCODE_S}) == MenuResult::None && m.modal == -1);
    CHECK(keys(m, s, {SDL_SCANCODE_L}) == MenuResult::None && m.modal == Menu::kAskLoad && m.modal_pick == 0);
    CHECK(keys(m, s, {SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN}) == MenuResult::LoadState);  // (an autosave too)
    m.open = true;
    keys(m, s, {SDL_SCANCODE_RETURN});
    CHECK(m.popup == Menu::kPopupSlot && menu_detail::popup_entries(m, s, {}).size() == 1);  // (Load alone)
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::LoadState);
    s.slot = 14;
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.popup == -1);
    CHECK(keys(m, s, {SDL_SCANCODE_L}) == MenuResult::None);
    s.slot_time[size_t(kStateSlots)].clear(), s.slot = 1;

    // Trophies: X goes through the filters (All, Locked, Unlocked), Left / Right too; the list holds only trophies.
    m.tab = int(MenuTab::Trophies);
    m.reset();
    m.ach_focus = 0;
    keys(m, s, {SDL_SCANCODE_S});
    CHECK(m.ach_filter == 1 && menu_detail::filtered(s.achievements, m.ach_filter).size() == 2);  // (Locked)
    keys(m, s, {SDL_SCANCODE_S});
    CHECK(m.ach_filter == 2 && menu_detail::filtered(s.achievements, m.ach_filter).size() == 1);  // (Unlocked)
    keys(m, s, {SDL_SCANCODE_S, SDL_SCANCODE_RIGHT});
    CHECK(m.ach_filter == 1);
    keys(m, s, {SDL_SCANCODE_LEFT, SDL_SCANCODE_END});
    CHECK(m.ach_filter == 0 && m.ach_focus == 2);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == -1 && m.popup == -1);
    // Select: Icons & reset. Without a key it starts on the key; the list stays open after the paste and the download.
    s.trophy_icons_ok = true, s.trophy_key = false;
    keys(m, s, {SDL_SCANCODE_DELETE});
    CHECK(m.popup == Menu::kPopupTrophies && m.popup_pick == 1);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::TrophyKey && m.popup == Menu::kPopupTrophies);
    keys(m, s, {SDL_SCANCODE_UP});
    CHECK(m.popup_pick == 0 && keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None);  // (no key saved)
    s.trophy_key = true;
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::TrophyIcons && m.popup == Menu::kPopupTrophies);
    s.icons_state = 1;  // (running: not again)
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None);
    s.icons_state = 0;
    keys(m, s, {SDL_SCANCODE_DELETE});
    CHECK(m.popup == -1 && m.open);
    // ...and Reset asks first, with Cancel chosen.
    keys(m, s, {SDL_SCANCODE_DELETE, SDL_SCANCODE_UP, SDL_SCANCODE_RETURN});
    CHECK(m.modal == Menu::kAskResetTrophies && m.modal_pick == 0 && m.popup == -1);
    CHECK(keys(m, s, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == -1);  // (Cancel)
    CHECK(keys(m, s, {SDL_SCANCODE_DELETE, SDL_SCANCODE_UP, SDL_SCANCODE_RETURN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RETURN}) ==
          MenuResult::ResetAchievements);
    MenuState none = s;
    none.achievements = {};
    CHECK(keys(m, none, {SDL_SCANCODE_DOWN, SDL_SCANCODE_DELETE, SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == -1 && m.popup == -1);

    // The developer's rows that lose something ask first.
    MenuState d = full_state(MenuGame::PhantomHourglass);
    focus_on(m, d, MenuTab::Dev, int(kRowDev0) + int(ntr::dev::kActions));
    m.chip = 0;
    keys(m, d, {SDL_SCANCODE_RIGHT});
    CHECK(m.chip == 1);
    CHECK(keys(m, d, {SDL_SCANCODE_RETURN}) == MenuResult::None && m.modal == Menu::kAskDevChoice);
    CHECK(keys(m, d, {SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN}) == MenuResult::Dev &&
          d.dev.action == ntr::dev::Action::DebugLoad);
}

// The gamepad's held direction: one step at once, a pause, then steps while held.
void repeat() {
    MenuRepeat r;
    CHECK(r.step(2, 1000) == SDL_SCANCODE_DOWN);
    CHECK(r.step(2, 1100) == SDL_SCANCODE_UNKNOWN);
    CHECK(r.step(2, 1379) == SDL_SCANCODE_UNKNOWN);
    CHECK(r.step(2, 1380) == SDL_SCANCODE_DOWN);
    CHECK(r.step(2, 1400) == SDL_SCANCODE_UNKNOWN);
    CHECK(r.step(2, 1470) == SDL_SCANCODE_DOWN);
    CHECK(r.step(1, 1480) == SDL_SCANCODE_UP);  // (another way: at once)
    CHECK(r.step(0, 1490) == SDL_SCANCODE_UNKNOWN);
    CHECK(r.step(3, 1500) == SDL_SCANCODE_LEFT);
    CHECK(r.step(4, 1501) == SDL_SCANCODE_RIGHT);
}

// The mouse, at window sizes from a phone to 21:9: a row under it is chosen, a click on a tab shows it, a click
// beside the panel closes the menu.
void mouse() {
    const float sizes[][2] = {{1280, 720}, {1920, 1080}, {2560, 1080}, {800, 1280}, {640, 360}, {3840, 2160}, {1024, 768}};
    for (const auto& wh : sizes) {
        const float w = wh[0], h = wh[1];
        MenuState s = full_state(MenuGame::SpiritTracks);
        Menu m;
        m.open = true;
        // Somewhere along the left of the window's middle there is a row (the rows pane).
        int chosen = 0;
        for (float y = h * 0.2f; y < h * 0.8f; y += 4) {
            const int before = m.focus;
            m.hover(w * 0.3f, y, w, h, 1, s);
            if (m.focus != before) chosen++;
            CHECK(m.rows(s)[size_t(m.focus)].focusable());
        }
        CHECK(chosen > 2);
        // The tabs: clicking along the top finds every one of them.
        std::set<int> seen;
        for (float y = 0; y < h * 0.4f; y += 3)
            for (float x = 0; x < w; x += 6) {
                Menu t;
                t.open = true;
                t.click(x, y, w, h, 1, s);
                if (t.open) seen.insert(t.tab);
            }
        CHECK(int(seen.size()) == kMenuTabs);  // (all, with Dev)
        // A click in a corner of the window (beside the panel, unless the panel fills the window) closes it.
        Menu c;
        c.open = true;
        c.click(1, 1, w, h, 1, s);
        if (w / std::clamp(std::min(w / 1280.0f, h / 720.0f), 0.72f, 2.4f) >= 860 && h <= w) CHECK(!c.open);
    }
}

}  // namespace

// Where everything is, at window sizes from a small one to 21:9, with the gamepad's words and the keyboard's: nothing
// over another thing, nothing out of its pane. (Menu's own geometry: its friend.)
namespace ntr {
struct MenuLayoutTest {
    static bool inside(const Rect& a, const Rect& b) {
        return a.x >= b.x - 1 && a.y >= b.y - 1 && a.x + a.w <= b.x + b.w + 1 && a.y + a.h <= b.y + b.h + 1;
    }
    static void one(Menu& m, const MenuState& s, float w, float h) {
        using namespace menu_detail;
        const Menu::Geometry g = m.geometry(s, w, h);
        const int before = failures;
        for (const Rect& r : g.hint_rects) CHECK(inside(r, g.footer));
        for (size_t i = 1; i < g.hint_rects.size(); i++) CHECK(g.hint_rects[i].x >= g.hint_rects[i - 1].x + g.hint_rects[i - 1].w);
        CHECK(g.hint_rects.size() == g.hints.size() && !g.hints.empty());
        CHECK(g.rows.h > 0 && g.rows.y + g.rows.h <= g.footer.y && g.help.y + g.help.h <= g.footer.y);
        for (size_t i = 0; i < g.boxes.size(); i++) {
            const auto& b = g.boxes[i];
            const MenuRow& r = g.rows_data[i];
            const float end = b.band.x + kLabelInset * g.u + ui_text_width(kLabelPx * g.u, r.label) +
                              (r.badge.empty() ? 0 : ui_text_width(kBadgePx * g.u, r.badge) + 24 * g.u);
            const float value = b.track.w > 0 ? b.track.x : b.left.w > 0 ? b.left.x : b.value.x;
            if (b.track.w > 0) CHECK(b.track.x + b.track.w < b.value.x && inside(b.track, b.band));
            if (b.value.w > 0 && b.lines.empty()) CHECK(end <= value + 1 && inside(b.value, b.band));
            for (const Rect& c : b.chips) CHECK(inside(c, b.band));
            if (int(i) == g.focus) CHECK(b.visible);
        }
        if (g.more_above || g.more_below) CHECK(g.scroll_total > g.scroll_view && g.scroll_at <= g.scroll_total - g.scroll_view + 1);
        if (m.on_tab(MenuTab::Trophies)) {  // (the totals, the filters, the bar, the list, from the top down)
            const bool beside = g.ach_filter_bar.y < g.ach_summary.y + g.ach_summary.h;
            CHECK(inside(g.ach_summary, g.rows) && inside(g.ach_filter_bar, g.rows));
            if (beside) CHECK(g.ach_summary.x + g.ach_summary.w <= g.ach_filter_bar.x);
            for (const Rect& r : g.ach_filters) CHECK(inside(r, g.ach_filter_bar));
            CHECK(g.ach_bar.y >= g.ach_filter_bar.y + g.ach_filter_bar.h && !g.ach_items.empty());
            for (size_t i = 0; i < g.ach_items.size(); i++) CHECK(inside(g.ach_items[i], g.ach_list));
            CHECK(std::count(g.ach_index.begin(), g.ach_index.end(), m.ach_focus) == 1);
            CHECK(std::any_of(g.hints.begin(), g.hints.end(), [](const Hint& x) { return x.label == "Filter"; }) || m.popup >= 0);
            CHECK(std::any_of(g.hints.begin(), g.hints.end(), [](const Hint& x) { return x.label == "Icons & reset"; }) || m.popup >= 0);
        }
        if (m.popup >= 0) CHECK(inside(g.popup, g.panel));
        if (m.modal >= 0) CHECK(inside(g.modal, g.panel));
        if (failures != before)
            std::fprintf(stderr, "  (tab %s page %d focus %d, %.0f x %.0f, %s)\n", menu_tab_name(m.current()), int(m.page), m.focus, w, h,
                         m.pad_hints ? "gamepad" : "keyboard");
    }

    // Every tab's whole name in its tab, at the window shapes people have, in both languages.
    static void tabs_fit() {
        using namespace menu_detail;
        const float sizes[][2] = {{1024, 768}, {1280, 800}, {1280, 720}, {1680, 720}, {960, 720}, {2400, 1080}};
        for (bool es : {false, true}) {
            set_ui_spanish(es);
            for (const auto& wh : sizes)
                for (bool pad : {true, false}) {
                    MenuState s;
                    Menu m;
                    m.open = true, m.pad_hints = pad;
                    const Menu::Geometry g = m.geometry(s, wh[0], wh[1]);
                    CHECK(g.tabs.size() == size_t(kMenuTabs) - 1);
                    for (size_t i = 0; i < g.tabs.size(); i++) {
                        const float w = ui_text_width(15 * g.u, menu_tab_name(MenuTab(g.tab_ids[i])));
                        if (w > g.tabs[i].w - 12 * g.u)
                            std::fprintf(stderr, "tab %s: %.0f in %.0f at %.0f x %.0f\n", menu_tab_name(MenuTab(g.tab_ids[i])), w, g.tabs[i].w, wh[0], wh[1]), failures++;
                    }
                }
        }
        set_ui_spanish(false);
    }

    // The sliders: a click on the bar sets it, the mouse drags it from there wherever it goes, the list stays still and no
    // other row is chosen, and letting go is told once. A click beside the bar only chooses the row.
    static void sliders_by_mouse() {
        const float sizes[][2] = {{1024, 768}, {1280, 800}, {1280, 720}, {1680, 720}, {640, 360}, {800, 1280}};
        for (const auto& wh : sizes) {
            const float w = wh[0], h = wh[1];
            for (int id : {int(kRowMasterVolume), int(kRowMusicVolume), int(kRowSfxVolume), int(kRowBeepVolume)}) {
                MenuState s = full_state(MenuGame::SpiritTracks);
                Menu m;
                m.open = true, m.tab = int(MenuTab::Audio);
                size_t i = 0;
                while (m.rows(s)[i].id != id) i++;
                m.focus = int(i);  // (scrolled into view; then the mouse alone)
                const auto at = [&] { return m.geometry(s, w, h).boxes[i]; };
                const auto level = [&] { return m.rows(s)[i].chosen; };
                const auto b = at();
                const float y = b.track.y + b.track.h / 2;
                CHECK(b.track.w > 0 && level() == 10);
                CHECK(m.click(b.track.x + b.track.w / 2, y, w, h, 1, s) == MenuResult::Changed && level() == 5 && m.slider == id);
                CHECK(m.drag(b.track.x + b.track.w * 0.52f, w, h, s) == MenuResult::None);  // (not a step yet)
                CHECK(m.drag(-50, w, h, s) == MenuResult::Changed && level() == 0);
                m.hover(b.band.x + 5, b.band.y - b.band.h, w, h, 1, s);
                m.wheel(-1, s);
                CHECK(m.focus == int(i) && at().band.y == b.band.y);
                CHECK(m.drag(w * 2, w, h, s) == MenuResult::Changed && level() == 10);
                CHECK(m.release() && !m.release() && m.drag(0, w, h, s) == MenuResult::None && level() == 10);
                CHECK(m.click(b.band.x + 60, y, w, h, 1, s) == MenuResult::None && level() == 10 && m.slider < 0 && m.focus == int(i));
                CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && level() == 9);
                CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.popup < 0 && level() == 9);
            }
        }
    }

    // The mouse on Continue: a click on it asks, and Cancel or a click beside the question loads nothing.
    static void continue_by_mouse() {
        for (MenuGame game : {MenuGame::PhantomHourglass, MenuGame::SpiritTracks}) {
            MenuState s = full_state(game);
            s.resume_time = "12-11 18:00";
            Menu m;
            m.open = true;
            m.tab = int(MenuTab::Game);
            m.reset();
            const int w = 1280, h = 720;
            const auto click = [&](const Rect& r) { return m.click(r.x + r.w / 2, r.y + r.h / 2, w, h, 1, s); };
            const auto load = [&] {
                const Menu::Geometry g = m.geometry(s, w, h);
                for (size_t i = 0; i < g.rows_data.size(); i++)
                    if (g.rows_data[i].id == kRowContinue) return click(g.boxes[i].band);
                return MenuResult::Quit;
            };
            CHECK(load() == MenuResult::None && m.modal == kRowContinue && m.modal_pick == 0);
            CHECK(click(m.geometry(s, w, h).modal_buttons[0]) == MenuResult::None && m.modal == -1 && m.open);
            CHECK(load() == MenuResult::None && m.modal == kRowContinue);
            CHECK(m.click(2, 2, w, h, 1, s) == MenuResult::None && m.modal == -1);
            m.open = true;
            CHECK(load() == MenuResult::None && m.modal == kRowContinue);
            CHECK(click(m.geometry(s, w, h).modal_buttons[1]) == MenuResult::Continue);
            // The States page's own Load button, the same.
            m = Menu{};
            m.open = true;
            m.tab = int(MenuTab::States);
            m.reset();
            s.slot = 1;
            CHECK(click(m.geometry(s, w, h).state_buttons[2]) == MenuResult::None && m.modal == Menu::kAskLoad && m.modal_pick == 0);
            CHECK(inside(m.geometry(s, w, h).modal, m.geometry(s, w, h).panel));
            CHECK(click(m.geometry(s, w, h).modal_buttons[0]) == MenuResult::None && m.modal == -1 && m.open);
            CHECK(click(m.geometry(s, w, h).state_buttons[2]) == MenuResult::None && m.modal == Menu::kAskLoad);
            CHECK(click(m.geometry(s, w, h).modal_buttons[1]) == MenuResult::LoadState);
        }
    }

    // A stepper with a mouse, both games: only the large arrows pick and only the verb acts; the label, value,
    // gaps and the rest of the band are inert, and a story save's Load asks first with Cancel chosen.
    static void stepper_clicks() {
        const float sizes[][2] = {{1280, 720}, {800, 1280}, {700, 600}, {1920, 1080}};
        for (const auto& wh : sizes)
            for (MenuGame game : {MenuGame::PhantomHourglass, MenuGame::SpiritTracks}) {
                MenuState s = full_state(game);
                s.dev.sandbox_saves = {"01: Start", "07: Temple", "25: End"};
                s.dev.sandbox_save_files = {{"File 1: Start", "File 2: Start"}, {"File 1: Temple", ""}, {"File 1: End", ""}};
                const int id = int(kRowDev0) + int(ntr::dev::kSandboxSaves);
                Menu m;
                m.open = true;
                m.tab = int(MenuTab::Dev);
                m.reset();
                const std::vector<MenuRow> rows = m.rows(s);
                for (size_t i = 0; i < rows.size(); i++)
                    if (rows[i].id == id) m.focus = int(i);
                const auto box = [&] {
                    const Menu::Geometry g = m.geometry(s, wh[0], wh[1]);
                    for (size_t i = 0; i < g.rows_data.size(); i++)
                        if (g.rows_data[i].id == id) return std::pair<Menu::Geometry::Box, float>{g.boxes[i], g.u};
                    return std::pair<Menu::Geometry::Box, float>{};
                };
                const auto click = [&](float x, float y) { return m.click(x, y, wh[0], wh[1], 1, s); };
                const auto [b, u] = box();
                CHECK(b.visible && b.left.w >= 36 * u - 0.5f && b.left.h >= 36 * u - 0.5f && b.right.w >= 36 * u - 0.5f);
                CHECK(b.left.x + b.left.w <= b.value.x && b.value.x + b.value.w <= b.right.x &&
                      b.right.x + b.right.w <= b.verb.x);
                s.dev.action = ntr::dev::Action::None;
                // The label, the value, and the band over the value: focus only, never a load or a question.
                CHECK(click(b.band.x + 50 * u, b.band.y + b.band.h / 2) == MenuResult::None);
                CHECK(click(b.value.x + b.value.w / 2, b.value.y + b.value.h / 2) == MenuResult::None);
                CHECK(click(b.value.x + b.value.w / 2, b.band.y + 2 * u) == MenuResult::None);
                CHECK(s.dev.sandbox_pick == 0 && s.dev.action == ntr::dev::Action::None && m.modal == -1);
                // The arrows only pick, wrapping both ways.
                CHECK(click(b.right.x + b.right.w / 2, b.right.y + b.right.h / 2) == MenuResult::Changed &&
                      s.dev.sandbox_pick == 1);
                CHECK(click(box().first.left.x + 2 * u, b.left.y + b.left.h / 2) == MenuResult::Changed &&
                      s.dev.sandbox_pick == 0);
                CHECK(click(box().first.left.x + 2 * u, b.left.y + b.left.h / 2) == MenuResult::Changed &&
                      s.dev.sandbox_pick == 2);
                // Load asks first (Cancel chosen); Cancel loads nothing, the action loads the picked save.
                s.dev.action = ntr::dev::Action::None;
                const Rect verb = box().first.verb;
                CHECK(click(verb.x + verb.w / 2, verb.y + verb.h / 2) == MenuResult::None);
                CHECK(m.modal == Menu::kAskDevChoice && m.modal_pick == 0 && s.dev.action == ntr::dev::Action::None);
                CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.modal == -1);  // (Cancel)
                CHECK(s.dev.action == ntr::dev::Action::None && s.dev.sandbox_pick == 2);
                const Rect verb2 = box().first.verb;
                CHECK(click(verb2.x + verb2.w / 2, verb2.y + verb2.h / 2) == MenuResult::None && m.modal >= 0);
                m.key(SDL_SCANCODE_RIGHT, s);
                CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::Dev && s.dev.action == ntr::dev::Action::LoadSandboxSave);
                // A controller or keyboard is unchanged: Left / Right pick, A asks.
                s.dev.sandbox_pick = 0;
                s.dev.action = ntr::dev::Action::None;
                m.open = true;
                CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.dev.sandbox_pick == 1);
                CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && s.dev.sandbox_pick == 0);
                s.dev.action = ntr::dev::Action::None;
                CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.modal == Menu::kAskDevChoice && m.modal_pick == 0);
            }
    }
    static void run() {
        stepper_clicks();
        const float sizes[][2] = {{1280, 720}, {1920, 1080}, {2560, 1080}, {800, 1280}, {960, 540}, {3840, 2160}, {1024, 768}, {700, 600}};
        for (const auto& wh : sizes)
            for (MenuGame game : {MenuGame::PhantomHourglass, MenuGame::SpiritTracks})
                for (bool pad : {true, false}) {
                    MenuState s = full_state(game);
                    while (s.achievements.items.size() < 67) s.achievements.items.push_back(s.achievements.items.back());
                    s.achievements.total_count = 67, s.achievements.unlocked_points = 185, s.achievements.total_points = 610;
                    Menu m;
                    m.open = true, m.pad_hints = pad;
                    m.tab = int(MenuTab::Trophies);
                    for (m.ach_focus = 0; m.ach_focus < 67; m.ach_focus += 11) one(m, s, wh[0], wh[1]);
                    m.ach_focus = 0, m.popup = Menu::kPopupTrophies;
                    one(m, s, wh[0], wh[1]);
                    for (int t = 0; t < kMenuTabs; t++)
                        for (MenuPage page : kPages) {
                            if (page != MenuPage::Main && MenuTab(t) != MenuTab::Controls) continue;
                            m.tab = t;
                            m.reset();
                            m.page = page;
                            const int n = std::max(1, int(m.rows(s).size()));
                            for (m.focus = 0; m.focus < n; m.focus++) one(m, s, wh[0], wh[1]);
                            m.focus = 0;
                        }
                }
    }
};
}  // namespace ntr

namespace {

// Random input on every tab and window: the menu stays whole (its focus a row that can be chosen, at most one of a
// list, a question and a binding open at once).
void fuzz() {
    std::mt19937 rng(1234);
    const SDL_Scancode kKeys[] = {SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN,
                                  SDL_SCANCODE_ESCAPE, SDL_SCANCODE_PAGEUP, SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_S,
                                  SDL_SCANCODE_L, SDL_SCANCODE_HOME, SDL_SCANCODE_END, SDL_SCANCODE_TAB, SDL_SCANCODE_DELETE};
    for (int run = 0; run < 40; run++) {
        MenuState s = full_state(run % 2 ? MenuGame::SpiritTracks : MenuGame::PhantomHourglass);
        if (run % 3 == 0) s.dev.on = false;
        if (run % 5 == 0) s.achievements = {};
        const float w = float(400 + rng() % 3000), h = float(300 + rng() % 1800);
        Menu m;
        m.open = true;
        for (int i = 0; i < 3000; i++) {
            const int what = int(rng() % 10);
            if (what < 7) {
                const MenuResult r = m.key(kKeys[rng() % (sizeof kKeys / sizeof kKeys[0])], s);
                if (r == MenuResult::Quit || r == MenuResult::Dev) m.open = true;
            } else if (what == 7) {
                m.hover(float(rng() % int(w)), float(rng() % int(h)), w, h, 1, s);
            } else if (what == 8) {
                m.click(float(rng() % int(w)), float(rng() % int(h)), w, h, 1, s);
            } else if (m.capture >= 0) {
                m.bind_input(rng() % 2 ? int(rng() % 15) : -1, int(4 + rng() % 40), s);
            } else {
                m.wheel(rng() % 2 ? 1.0f : -1.0f, s);
            }
            if (!m.open) {
                m.open = true;
                m.reset();
            }
            s.dev.action = ntr::dev::Action::None;
            CHECK(menu_tab_shown(m.current(), s));
            CHECK(int(m.popup >= 0) + int(m.modal >= 0) + int(m.capture >= 0) <= 1);
            const std::vector<MenuRow> rows = m.rows(s);
            if (!rows.empty() && m.popup < 0 && m.modal < 0 && m.capture < 0 && !m.on_tab(MenuTab::States) &&
                !m.on_tab(MenuTab::Trophies) && (m.focus < 0 || m.focus >= int(rows.size()))) {
                std::fprintf(stderr, "fuzz: focus %d of %zu rows on tab %d\n", m.focus, rows.size(), m.tab);
                failures++;
                m.focus = 0;
            }
            CHECK(s.slot >= 1 && s.slot <= kStateCards);
        }
    }
}

// The buttons the menu names: the footer's for a DS button follow the bindings and the controller's own letters, and
// so do the Gamepad buttons page's values.
void button_words() {
    using menu_detail::key_word;
    MenuState s = full_state(MenuGame::PhantomHourglass);
    const auto pad_value = [&](const char* key) {
        for (const MenuRow& r : build_rows(s, MenuTab::Controls, MenuPage::PadButtons))
            if (std::string(r.key) == key) return r.value;
        return std::string("(no row)");
    };
    // (an Xbox controller, the Xbox layout)
    CHECK(key_word("A", true, s) == "A" && key_word("B", true, s) == "B" && key_word("L", true, s) == "LB");
    CHECK(key_word("START", true, s) == "START" && key_word("A", false, s) == "Enter");
    CHECK(pad_value("bind.pad.a") == "A (bottom)" && pad_value("bind.pad.l") == "LB");
    // (the Nintendo layout on it: the DS's A is the right button, B there)
    s.buttons = ntr::nintendo_button_map();
    CHECK(key_word("A", true, s) == "B" && key_word("B", true, s) == "A");
    CHECK(pad_value("bind.pad.a") == "B (right)");
    // (a Nintendo controller, the Nintendo layout: A where it says A)
    s.pad_face = {2, 1, 4, 3};
    CHECK(key_word("A", true, s) == "A" && key_word("X", true, s) == "X");
    CHECK(pad_value("bind.pad.a") == "A (right)");
    // (a PlayStation controller; a button moved; one on nothing)
    s.buttons = ntr::default_button_map(), s.pad_face = {5, 6, 7, 8};
    CHECK(key_word("A", true, s) == "Cross" && pad_value("bind.pad.y") == "Triangle (top)");
    s.buttons.pad[size_t(ntr::kDsL)] = ntr::kPadLeft;
    CHECK(key_word("L", true, s) == "D-Left" && pad_value("bind.pad.l") == "D-Left");
    s.buttons.pad[size_t(ntr::kDsR)] = -1;
    CHECK(key_word("R", true, s) == "R");
    // (a controller whose letters are unknown: where the buttons are)
    s.pad_face = {0, 0, 0, 0};
    CHECK(key_word("A", true, s) == "Bottom" && pad_value("bind.pad.a") == "Bottom");
}

}  // namespace

// The action prompt's small letters (crisp_bitmap): a stem is solid from edge to edge, with nothing half covered beside it.
void crisp_letters() {
    for (int want = 9; want <= 60; want++) {
        const int cap = crisp_cap(&g_font, float(want));
        CHECK(cap >= want && cap <= want * 7 / 6 + 1);
        int w = 0, h = 0, xoff = 0, yoff = 0;
        unsigned char* stem = crisp_bitmap(&g_font, cap, 'L', &w, &h, &xoff, &yoff);
        CHECK(stem && h == cap && yoff == -cap);  // (a capital: whole pixels, on the baseline)
        for (int y = 0; stem && y < h; y++) CHECK(stem[y * w] >= 250);
        stbtt_FreeBitmap(stem, nullptr);
        int small_top = 0;
        for (const char c : {'x', 'o', 'e'}) {  // (round and flat small letters: one height)
            unsigned char* b = crisp_bitmap(&g_font, cap, uint32_t(c), &w, &h, &xoff, &yoff);
            CHECK(b && yoff + h == 0);
            if (c == 'x') small_top = yoff;
            CHECK(yoff == small_top);
            stbtt_FreeBitmap(b, nullptr);
        }
        CHECK(!crisp_bitmap(&g_font, cap, ' ', &w, &h, &xoff, &yoff) && crisp_advance(&g_font, cap, ' ', 0) > 1);
    }
}

void spanish_ui() {
    CHECK(!ui_spanish());
    CHECK(std::string(menu_tab_name(MenuTab::Game)) == "GAME");
    set_ui_spanish(true);
    CHECK(ui_spanish());
    CHECK(std::string(menu_tab_name(MenuTab::Game)) == "JUEGO");
    CHECK(std::string(menu_tab_name(MenuTab::Display)) == "PANTALLA");
    CHECK(std::string(menu_tab_name(MenuTab::Graphics)) == "GRÁFICOS");
    CHECK(std::string(menu_tab_name(MenuTab::Audio)) == "AUDIO");
    CHECK(std::string(menu_tab_name(MenuTab::Controls)) == "CONTROLES");
    CHECK(std::string(menu_tab_name(MenuTab::States)) == "GUARDADOS");
    CHECK(std::string(menu_tab_name(MenuTab::Trophies)) == "TROFEOS");

    for (MenuGame g : {MenuGame::PhantomHourglass, MenuGame::SpiritTracks}) {
        MenuState s;
        s.game = g;
        for (MenuTab t : {MenuTab::Game, MenuTab::Display, MenuTab::Graphics, MenuTab::Audio, MenuTab::Controls, MenuTab::Info}) {
            const auto rows = build_rows(s, t, MenuPage::Main, -1);
            CHECK(!rows.empty());
            for (const MenuRow& r : rows) {
                CHECK(!r.label.empty());
                for (uint32_t cp : utf8_codepoints(r.label)) CHECK(cp != 0xFFFDu);
            }
        }
        const auto game_r = build_rows(s, MenuTab::Game, MenuPage::Main, -1);
        CHECK(game_r[0].key == std::string("game.resume") && game_r[0].label == "Continuar");
    }

    AchievementsSnapshot snap;
    snap.unlocked_count = 3, snap.total_count = 67, snap.unlocked_points = 15, snap.total_points = 610;
    const auto fn = menu_detail::filter_names(snap);
    CHECK(fn[0] == "Todos");
    const auto sw = menu_detail::summary_words(snap);
    CHECK(sw[2] == "15 de 610 puntos");

    set_ui_language(UiLanguage::Korean);
    CHECK(ui_korean() && !ui_spanish());
    CHECK(say("Bellumbeck") == "베라문백" && say("PICTURE") == "화면 표현");
    CHECK(say("D-pad up") == "십자 버튼 위" && say("Hide / show") == "숨기기 / 표시");
    CHECK(tr("No translation yet", "Sin traducción") == "No translation yet");
    CHECK(std::string(menu_tab_name(MenuTab::Game)) == "게임");
    for (MenuGame game : {MenuGame::PhantomHourglass, MenuGame::SpiritTracks}) {
        MenuState state;
        state.game = game;
        CHECK(find(state, kRowTextSpeed)->label == "대사 속도");
        CHECK(find(state, kRowTextSpeed)->choices.at(2) == "더 빠르게");
        CHECK(find(state, kRowDizziness)->label == "어지럼증");
        CHECK(find(state, kRowCannonAssist)->label == "대포 조준 보조");
        if (game == MenuGame::SpiritTracks) CHECK(find(state, kRowFluteButtons)->label == "피리 버튼");
        const auto rows = build_rows(state, MenuTab::Game, MenuPage::Main, -1);
        CHECK(rows.front().key == std::string("game.resume") && rows.front().label == "게임으로 돌아가기");
        CHECK(find(state, kRowContinue)->label == "이어하기");
        state.dev.on = true;
        state.dev.dev_states = 2;
        CHECK(find(state, kRowDev0 + int(dev::kStates))->label == "개발용 상태 (2개 보관 중)");
        for (int filter = 0; filter <= 10; ++filter) {
            state.screen_filter = filter;
            state.gpu = (filter % 2 != 0);
            bool cuts = false;
            for (const auto& row : build_rows(state, MenuTab::Graphics, MenuPage::Main)) {
                if (row.id == kRowSmoothCuts) {
                    cuts = true;
                    CHECK(row.label == "시점 전환 방식");
                    CHECK(row.choices.size() == 2 && row.choices[0] == "즉시" && row.choices[1] == "부드럽게");
                    CHECK(row.help == "같은 장소에서 카메라 시점이 바뀌는 방식을 설정합니다.");
                }
                for (const auto& text : {row.help, row.reason}) {
                    if (!text.empty()) CHECK(std::any_of(text.begin(), text.end(), [](unsigned char c) { return c >= 0x80; }));
                }
            }
            CHECK(cuts);
        }
    }
    if (g_font_ok) {
        for (int cp : ko_codes) CHECK(stbtt_FindGlyphIndex(&g_font, cp) != 0);
    }
    set_ui_spanish(false);
    CHECK(!ui_spanish());
    CHECK(std::string(menu_tab_name(MenuTab::Game)) == "GAME");
    MenuState s;
    CHECK(build_rows(s, MenuTab::Game, MenuPage::Main, -1)[0].label == "Resume");
}

static void rt_light_row() {
    for (MenuGame g : {MenuGame::PhantomHourglass, MenuGame::SpiritTracks}) {
        MenuState s;
        s.game = g;
        CHECK(!s.rt_light);  // off by default
        // Disabled on Software and Compute renderers.
        for (bool comp : {false, true}) {
            s.gpu = comp;
            s.compute = comp;
            const auto rows = build_rows(s, MenuTab::Graphics, MenuPage::Main, -1);
            const auto it = std::find_if(rows.begin(), rows.end(), [](const MenuRow& r) { return r.id == kRowRtLight; });
            CHECK(it != rows.end() && !it->usable() && it->chosen == 0);
            CHECK(choose_row(kRowRtLight, 1, s) == MenuResult::None && !s.rt_light);
        }
        // Usable on OpenGL renderer and toggles cleanly.
        s.gpu = true, s.compute = false;
        const auto rows = build_rows(s, MenuTab::Graphics, MenuPage::Main, -1);
        const auto it = std::find_if(rows.begin(), rows.end(), [](const MenuRow& r) { return r.id == kRowRtLight; });
        CHECK(it != rows.end() && it->usable() && it->chosen == 0);
        CHECK(choose_row(kRowRtLight, 1, s) == MenuResult::Changed && s.rt_light);
        CHECK(choose_row(kRowRtLight, 0, s) == MenuResult::Changed && !s.rt_light);

        // Contact shadows and Glow: off by default, disabled on Software/Compute, Off/Soft/Strong on OpenGL.
        CHECK(s.contact_shadows == 0 && s.glow == 0);
        for (bool comp : {false, true}) {
            s.gpu = comp;
            s.compute = comp;
            const auto r2 = build_rows(s, MenuTab::Graphics, MenuPage::Main, -1);
            const auto ao = std::find_if(r2.begin(), r2.end(), [](const MenuRow& r) { return r.id == kRowContactShadows; });
            const auto gl = std::find_if(r2.begin(), r2.end(), [](const MenuRow& r) { return r.id == kRowGlow; });
            CHECK(ao != r2.end() && !ao->usable() && ao->chosen == 0 && ao->choices.size() == 3);
            CHECK(gl != r2.end() && !gl->usable() && gl->chosen == 0 && gl->choices.size() == 3);
            CHECK(choose_row(kRowContactShadows, 1, s) == MenuResult::None && s.contact_shadows == 0);
            CHECK(choose_row(kRowGlow, 2, s) == MenuResult::None && s.glow == 0);
        }
        s.gpu = true, s.compute = false;
        const auto r3 = build_rows(s, MenuTab::Graphics, MenuPage::Main, -1);
        const auto ao = std::find_if(r3.begin(), r3.end(), [](const MenuRow& r) { return r.id == kRowContactShadows; });
        const auto gl = std::find_if(r3.begin(), r3.end(), [](const MenuRow& r) { return r.id == kRowGlow; });
        CHECK(ao != r3.end() && ao->usable() && ao->chosen == 0);
        CHECK(gl != r3.end() && gl->usable() && gl->chosen == 0);
        CHECK(choose_row(kRowContactShadows, 1, s) == MenuResult::Changed && s.contact_shadows == 1);
        CHECK(choose_row(kRowContactShadows, 2, s) == MenuResult::Changed && s.contact_shadows == 2);
        CHECK(choose_row(kRowContactShadows, 0, s) == MenuResult::Changed && s.contact_shadows == 0);
        CHECK(choose_row(kRowGlow, 1, s) == MenuResult::Changed && s.glow == 1);
        CHECK(choose_row(kRowGlow, 2, s) == MenuResult::Changed && s.glow == 2);
        CHECK(choose_row(kRowGlow, 0, s) == MenuResult::Changed && s.glow == 0);
    }
}

void item_key_rows() {
    // PH: 7 item rows, no potions, nothing set at first.
    {
        MenuState s;
        s.game = MenuGame::PhantomHourglass;
        const auto rows = build_rows(s, MenuTab::Controls, MenuPage::KeyboardKeys, -1);
        int count = 0;
        for (const MenuRow& r : rows) {
            if (r.id >= kRowKeyItem0 && r.id <= kRowKeyItemLast) {
                count++;
                CHECK(r.label.find("Potion") == std::string::npos);
                CHECK(r.value == "None");
            }
        }
        CHECK(count == 7);
    }
    // ST USA: 6 item rows, no potions, no Spirit Flute.
    {
        MenuState s;
        s.game = MenuGame::SpiritTracks;
        s.europe = false;
        const auto rows = build_rows(s, MenuTab::Controls, MenuPage::KeyboardKeys, -1);
        int count = 0;
        for (const MenuRow& r : rows) {
            if (r.id >= kRowKeyItem0 && r.id <= kRowKeyItemLast) {
                count++;
                CHECK(r.label.find("Potion") == std::string::npos);
                CHECK(r.label.find("Flute") == std::string::npos);
                CHECK(r.value == "None");
            }
        }
        CHECK(count == 6);
    }
    // ST Europe: item rows hidden, just like the quick wheel.
    {
        MenuState s;
        s.game = MenuGame::SpiritTracks;
        s.europe = true;
        const auto rows = build_rows(s, MenuTab::Controls, MenuPage::KeyboardKeys, -1);
        int count = 0;
        for (const MenuRow& r : rows)
            if (r.id >= kRowKeyItem0 && r.id <= kRowKeyItemLast) count++;
        CHECK(count == 0);
    }
}

int main(int argc, char** argv) {
    load_font();
    if (argc == 3 && std::strcmp(argv[1], "--write") == 0) {
        std::ofstream f(argv[2]);
        f << "# The PC menu's rows, both games (engine/tests/test_menu.cpp): <game> <tab> <page> <key> <kind> <label>.\n"
             "# A row added, moved or renamed: write this again with `test_menu --write <this file>`, and say why in the "
             "change.\n"
             "# PH includes AZEK for game.text_speed, game.dizziness and controls.cannon_assist.\n";
        for (const std::string& l : all_manifest()) f << l << "\n";
        return f.good() ? 0 : 1;
    }
#ifdef MENU_MANIFEST
    manifest(MENU_MANIFEST);
#endif
    rows_complete();
    old_rows_kept();
    choices();
    korea_rows();
    carried_rows();
    rt_light_row();
    item_key_rows();
    input();
    repeat();
    mouse();
    MenuLayoutTest::run();
    MenuLayoutTest::continue_by_mouse();
    MenuLayoutTest::sliders_by_mouse();
    MenuLayoutTest::tabs_fit();
    fuzz();
    button_words();
    crisp_letters();
    spanish_ui();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("menu: all checks passed\n");
    return 0;
}
