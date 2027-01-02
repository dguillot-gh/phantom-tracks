// The Legend of Zelda: Spirit Tracks -- native recomp, the program (PC and Android).
//
// One window showing one DS screen at a time (the touch screen by default), scaled to fit at the DS's aspect ratio
// (black bars, never cropped). The mouse or a finger is the stylus. Microphone: hold M (or click the right stick) for
// generated noise, or N / BLOW for the bundled blow sample. Lid: tap C to close and open the DS (hold it to keep it shut). F1 or Esc opens the menu (PC);
// the Android app has its own (StMenu).
// Save states: 12 slots in <data>/states (slot-NN.state, .png both screens when taken, .txt when); F5 saves to the slot
// chosen in the menu (F7 the next, Shift+F7 the one before), F8 loads it. The cartridge save (the game's own saving) is never touched by them.
// Continue: quitting (and on the phone, going to the background) first writes a "resume" state (resume.state, .png,
// .txt in the same folder); --continue, the PC menu's Continue or F9 loads it. When the game saves itself later in a
// session the resume state is older than the save, so it is deleted (and written again at the next quit).
//
// The game runs on a thread of its own, which also draws, with OpenGL (gl_present.cpp; OpenGL ES on the phone): the
// runtime's GPU renderer (2x-8x) needs the context current on the thread that runs the game. The main thread handles
// the window, input, the menu's input and the save file. A phone without OpenGL ES 3.0 falls back to SDL's renderer
// on the main thread (software renderer only).
//
//   SpiritTracks.exe <rom.nds> [--save-file F] [--data-dir D] [--input-script S] [--exit-after-frames N]
//                        [--fullscreen] [--stretch 0|1] [--unpaced] [--module M] [--read-only-save] [--renderer software|compute|opengl]
//                        [--scale 2|4|6|8] [--continue] [--wide] [--wide21] [--wide1610] [--textures off|smooth|xbr2|xbr3|xbr4|hq2|hq3|hq4]
//                        [--fixes 0-3] [--hd-text] [--language auto|en|fr|de|it|es] [--setup] [--no-launcher]
//                        [--pad-mode auto|controller|touch] [--zelda-move path|free|direct] [--virtual-stylus off|fallback|always] [--interpolate] [--frame-rate off|60|120|144|165|240] [--fps-probe] [--gx-probe] [--gx-check] [--gx-dump-at-frame N]
//                        [--dev] [--load-state FILE]
// --dev (or dev=1 in settings.ini, or the launcher's Dev menu option): the developer-only rows on the menu's Dev
// category, shared with Phantom Hourglass (dev_menu.hpp; this game's side is st_dev.cpp): the test state library
// ("Jump to": the *.state files in the data folder's teststates/, each labelled by a .txt beside it or its file name),
// the debug overlay, the game's speed, F10 pause / F7 one frame, a debug save state, a bug report and the log. Never
// shown otherwise. --load-state FILE: loads that state as the game starts (a path, or a name in teststates/), for
// scripted tests; it needs no --dev.
// --adventure-menu: the Adventure menu on for this run (a scripted test starts from the defaults, where it is off).
// --virtual-stylus: the Virtual stylus setting for this run (input_mode.hpp).
// --pad-mode: the Controls setting for this run (a scripted test starts from the defaults, Auto, which uses Button
// actions' pointer only while a controller is connected; controller: the script's D-pad and A drive the pointer).
// --zelda-move: the Phantom Zelda setting for this run (path, free or direct; a scripted test starts from Drawn path).
// --interpolate: the 3D at 60 fps, blended between the game's 30 Hz scenes (runtime/src/gx_stream.cpp). The probes
// (testing, docs/TESTING.md) log how often a new 3D scene comes, how well consecutive scenes match and how many were
// interpolated or cut (--gx-probe), whether replaying a scene gives the real polygon list (--gx-check, which turns
// interpolation off), and write one scene's commands to gx_scene.txt (game data: keep it local).
// PC release builds (ST_PC_SETUP) open the launcher first (pc_launcher.cpp), unless a test, --continue or --no-launcher.
#include <SDL3/SDL.h>
#ifdef __ANDROID__
#include <SDL3/SDL_main.h>  // (SDL's Android activity calls SDL_main in libmain.so)
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "cpu_info.hpp"
#include "dev_menu.hpp"
#include "hold_back.hpp"
#include "boss_rush_host.hpp"
#include "boss_rush_ui.hpp"
#include "st_boss_rush.hpp"
#include "save_sink.hpp"
#include "dev_save.hpp"
#include "dev_states.hpp"
#include "quick_wheel.hpp"
#include "quick_wheel_draw.hpp"
#include "save_flow.hpp"
#include "game_info.hpp"  // (NTR_GAME_SHORT)
#include "game.hpp"
#include "game_module.hpp"
#include "hd_art.hpp"
#include "layout.hpp"
#include "auto_settle.hpp"
#include "autosave.hpp"
#include "cameras.hpp"
#include "single_layers.hpp"
#include "focus_ring.hpp"
#include "quiet_badge.hpp"
#include "single_draw.hpp"
#include "title_words.hpp"
#include "single_screen.hpp"
#include "log_file.hpp"
#include "last_input.hpp"
#include "mouse_cursor.hpp"
#include "minimap.hpp"
#include "notice.hpp"
#include "ntr/rom.hpp"
#include "ntr/runtime.hpp"
#include "renderer_choice.hpp"
#include "pad_icons.hpp"
#include "pad_input.hpp"
#include "pad_triggers.hpp"
#include "input_mode.hpp"
#include "stylus.hpp"
#include "game_audio.hpp"
#include "perf_log.hpp"
#include "sound_queue.hpp"
#include "fast_cores.hpp"
#include "perf_hint.hpp"
#include "second_display.hpp"
#ifdef ST_PC_CLANG
#include "build_folder.hpp"
#include "pc_optimizer.hpp"
#endif
// The PC data folder's name (%APPDATA%\ST-Recomp\<name>): test builds get their own (-DST_DATA_NAME=...).
#ifndef ST_DATA_NAME
#define ST_DATA_NAME "SpiritTracks"
#endif
#include "st_fast_travel.hpp"
#include "st_tower.hpp"
#include "st_stick.hpp"
#include "st_freecam.hpp"
#include "st_hooks.hpp"
#include "st_text.hpp"
#include "st_rail_route.hpp"
#include "st_train.hpp"
#include "st_block.hpp"
#include "st_door.hpp"
#include "st_shop.hpp"
#include "st_sounds.hpp"
#include "st_warp.hpp"
#include "../../../engine/remaster/realtime_light.hpp"
#include "st_dialogue.hpp"
#include "st_lock.hpp"
#include "st_prompt.hpp"
#include "st_showcase.hpp"
#include "st_showcase_art.hpp"
#include "st_showcase_draw.hpp"
#include "phantom_zelda_st.hpp"
#include "st_zelda.hpp"
#include "st_zelda_hints.hpp"
#include "st_outfit.hpp"
#include "continue_capture.hpp"
#include "opening_video.hpp"
#include "png.hpp"
#include "gl_present.hpp"
#include "button_map.hpp"
#include "st_train_hints.hpp"
#include "vehicle_binds.hpp"
#include "vehicle_hints_draw.hpp"
#include "vsync.hpp"
#include "panel_clock.hpp"
#include "ntr/clock_date.hpp"
#include "st_clock.hpp"
#include "aim_hud.hpp"
#include "cannon_aim.hpp"
#include "touch_seq.hpp"
#include "touch_zones.hpp"
#include "ui_text.hpp"
#include "tr.hpp"
#include "choice_select.hpp"
#include "scene_change.hpp"
#include "scene_skip.hpp"
#include "menu_chord.hpp"
#include "pad_buttons.hpp"
#include "start_hold.hpp"
#include "shop_select.hpp"
#include "menu_select.hpp"
#include "overlay_tap.hpp"
#include "st_menus.hpp"
#include "settings_file.hpp"
#include "vehicle_input.hpp"
#include "st_actions.hpp"
#include "st_flute_buttons.hpp"
#include "item_aim.hpp"
#include "item_targets.hpp"
#include "one_button.hpp"
#include "text_speed.hpp"
#include "st_aim.hpp"
#include "menu.hpp"
#include "rom_art.hpp"
#include "link_costume.hpp"
#ifndef __ANDROID__
#include "background.hpp"
#include "bug_report.hpp"
#include "minimap_draw.hpp"
#ifdef ST_PC_SETUP

#include "game_builder.hpp"
#include "pc_launcher.hpp"
#include "pc_launcher_art.hpp"
#include "rom_note.hpp"
#include "embedded_toolchain.hpp"
#ifdef _WIN32
namespace ntr { std::string win_pick_rom(std::string& error); std::string win_exe_path(); }  // win_pick.cpp
#else
#include <unistd.h>
namespace ntr {
// The running program's path (Linux: /proc/self/exe; inside an AppImage, the program in its mounted image).
std::string win_exe_path() {
    char buf[4096];
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    return n > 0 ? std::string(buf, size_t(n)) : std::string();
}
}  // namespace ntr
#endif
#endif
#endif

namespace fs = std::filesystem;
using ntr::Layout;

extern "C" int ffcc_join_screens;  // (melonDS, third_party/CMakeLists.txt: two-screen 3D shown joined)
#include "ntr/seam_camera.h"  // (the seam camera: ffcc_seam_k, _s, _cy, read by melonDS)
#include "ntr/seam_union.h"   // (the union: ffcc_seam_union, ffcc_union_bad)

namespace {

#ifdef ST_BUILD_LABEL
constexpr char kTitle[] = "The Legend of Zelda: Spirit Tracks - " ST_BUILD_LABEL;
#else
constexpr char kTitle[] = "The Legend of Zelda: Spirit Tracks";
#endif
constexpr int kW = 256, kH = 192;
constexpr double kFrameSeconds = 560190.0 / 33513982.0;  // one DS frame (59.8261 Hz)
constexpr int kScales[] = {2, 4, 6, 8};
constexpr int kSlots = 12;  // save state slots
constexpr int kWideExtra = 43;  // widescreen (a test): 256 + 2 x 43 = 342 pixels across 192, about 16:9
constexpr int kUltraWideExtra = 96;  // 256 + 2 x 96 = 448 pixels across 192, 21:9
constexpr int kWide1610Extra = 26;  // 256 + 2 x 26 = 308 pixels across 192, 16:10 (Steam Deck, tablets)
constexpr int kBothWideExtra = 213;  // stacked dual-screen 16:9: 256 + 2 x 213 = 682 pixels across 384 (16:9)
constexpr int kBothUltraWideExtra = 320;  // stacked dual-screen 21:9: 256 + 2 x 320 = 896 pixels across 384 (21:9)
constexpr int kBothWide1610Extra = 179;  // stacked dual-screen 16:10: 256 + 2 x 179 = 614 pixels across 384 (16:10)
constexpr int kDevSlot = 96;  // (save_slot_ while a dev state is taken: dev_states/, not a file slot)
constexpr int kDebugSlot = 97;  // the developer debug state (debug.state: the menu's Debug save / load)
constexpr int kTestSlot = 98;  // (load_slot_ while a developer test state loads: not a file slot)
constexpr int kResumeSlot = 99;  // the state written at quit, for Continue (resume.*)
// Migrate (PC launcher): a save state made with another ROM of this game, opened with that ROM (migrate\).
struct Migration {
    int slot = 0;  // 0: none
    fs::path rom, module;
};
constexpr uint64_t kResumeStaleFrames = 1800;  // a cartridge save after this much play makes the resume state old

// ---- save state slots: <dir>/slot-NN.state, .png (both screens, 256 x 384) and .txt (when, "MM-DD HH:MM") ----------
fs::path slot_file(const fs::path& dir, int slot, const char* ext) {
    char name[32];
    if (slot == kResumeSlot) std::snprintf(name, sizeof name, "resume.%s", ext);
    else if (slot == kDebugSlot) std::snprintf(name, sizeof name, "debug.%s", ext);
    else if (ntr::is_autosave(slot)) return dir / ntr::autosave_file(slot, ext);
    else std::snprintf(name, sizeof name, "slot-%02d.%s", slot, ext);
    return dir / name;
}

// When the resume state was written ("" = there is none).
std::string resume_time(const fs::path& dir) {
    std::error_code ec;
    if (!fs::exists(slot_file(dir, kResumeSlot, "state"), ec)) return {};
    std::ifstream f(slot_file(dir, kResumeSlot, "txt"));
    std::string t;
    if (!std::getline(f, t) || t.empty()) t = "saved";
    return t;
}

// The menu's cards (States): the player's slots, then the autosaves. The slot number of one.
constexpr int kCards = kSlots + ntr::kAutosaves;
constexpr int card_slot(int i) { return i < kSlots ? i + 1 : ntr::kAutosaveSlot + i - kSlots; }

// When each was saved ("" = empty).
[[maybe_unused]] std::array<std::string, kCards> slot_times(const fs::path& dir) {  // (the PC menu)
    std::array<std::string, kCards> t;
    for (int i = 0; i < kCards; i++) {
        std::error_code ec;
        if (!fs::exists(slot_file(dir, card_slot(i), "state"), ec)) continue;
        std::ifstream f(slot_file(dir, card_slot(i), "txt"));
        if (!std::getline(f, t[size_t(i)]) || t[size_t(i)].empty()) t[size_t(i)] = "saved";
    }
    return t;
}

// The one saved last, by its file's time (1-12, an autosave 13-15; 0: none).
[[maybe_unused]] int latest_slot(const fs::path& dir) {  // (the PC menu)
    int latest = 0;
    fs::file_time_type best{};
    for (int i = 1; i <= kCards; i++) {
        std::error_code ec;
        const fs::file_time_type at = fs::last_write_time(slot_file(dir, card_slot(i - 1), "state"), ec);
        if (!ec && (!latest || at > best)) latest = i, best = at;
    }
    return latest;
}

// What the PC menu shows of the states, read from their files.
struct SlotFiles {
    std::array<std::string, kCards> times{};
    int latest = 0;
    std::string resume;                                    // when the resume state was written ("" none)
    std::array<std::vector<uint32_t>, kCards> pixels{};    // both screens, one over the other (empty: no picture)
};
[[maybe_unused]] SlotFiles read_slots(const fs::path& dir) {
    SlotFiles f;
    f.times = slot_times(dir), f.latest = latest_slot(dir), f.resume = resume_time(dir);
    for (int i = 0; i < kCards; i++) {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        if (!f.times[size_t(i)].empty() && ntr::read_png(slot_file(dir, card_slot(i), "png").string(), px, w, h) && w == kW && h == kH * 2)
            f.pixels[size_t(i)] = std::move(px);
    }
    return f;
}

std::vector<uint8_t> read_file(const fs::path& p) {
    // One sized read in large chunks. (The old istreambuf_iterator copy went byte by byte through the
    // stream's small buffer and grew the vector as it went: on Switch that made the ~64 MB ROM read
    // from SD take ~11 s at boot.)
#ifdef _WIN32
    std::FILE* f = _wfopen(p.c_str(), L"rb");  // (wide path: non-ASCII folders on Windows)
#else
    std::FILE* f = std::fopen(p.c_str(), "rb");
#endif
    if (!f) return {};
    std::vector<uint8_t> out;
    if (std::fseek(f, 0, SEEK_END) == 0) {
        const long size = std::ftell(f);
        if (size > 0 && std::fseek(f, 0, SEEK_SET) == 0) {
            out.resize(size_t(size));
            constexpr size_t kChunk = size_t(4) << 20;
            size_t done = 0;
            while (done < out.size()) {
                const size_t want = std::min(kChunk, out.size() - done);
                const size_t got = std::fread(out.data() + done, 1, want, f);
                if (got == 0) break;
                done += got;
            }
            out.resize(done);
        }
    }
    std::fclose(f);
    return out;
}

// Writes through a temporary file, so a crash mid-write never leaves a half-written save.
bool write_file_atomic(const fs::path& p, const std::vector<uint8_t>& data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    const fs::path tmp = p.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        if (!f) return false;
    }
    fs::rename(tmp, p, ec);
    return !ec;
}

// ---- firmware language (DS UserData.Settings bits 0..2): -1 auto (system locale, else English) ---------------------
// (Ported from Phantom Hourglass Recomp's language selector by Chouette, PR #6.)
constexpr int kLangAuto = -1;
constexpr int kLangJa = 0, kLangEn = 1, kLangFr = 2, kLangDe = 3, kLangIt = 4, kLangEs = 5;

// Parses "auto", ISO-639 codes ("en", "fr", "es", "ja", "de", "it"), full names or DS codes 0-5; returns -2 if unknown.
int parse_language(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) start++;
    s.erase(0, start);
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (s == "auto") return kLangAuto;
    if (s == "ja" || s == "jp" || s == "japanese" || s == "0") return kLangJa;
    if (s == "en" || s == "english" || s == "1") return kLangEn;
    if (s == "fr" || s == "french" || s == "2") return kLangFr;
    if (s == "de" || s == "german" || s == "3") return kLangDe;
    if (s == "it" || s == "italian" || s == "4") return kLangIt;
    if (s == "es" || s == "spanish" || s == "5") return kLangEs;
    return -2;
}

const char* language_name(int lang) {
    switch (lang) {
        case kLangAuto: return "auto";
        case kLangJa: return "ja";
        case kLangEn: return "en";
        case kLangFr: return "fr";
        case kLangDe: return "de";
        case kLangIt: return "it";
        case kLangEs: return "es";
        default: return "en";
    }
}

uint8_t resolve_language(int lang, bool europe) {
    if (lang >= 0 && lang <= 5) return uint8_t(lang);
    int count = 0;
    if (SDL_Locale** locales = SDL_GetPreferredLocales(&count)) {
        int picked = -1;
        for (int i = 0; i < count && locales[i] && picked < 0; i++) {
            if (!locales[i]->language) continue;
            const int code = parse_language(locales[i]->language);
            // Pick the first preferred locale this release carries: BKIE (USA, Australia) has English, French and
            // Spanish; BKIP (Europe) adds German and Italian.
            if (code == kLangEn || code == kLangFr || code == kLangEs || (europe && (code == kLangDe || code == kLangIt)))
                picked = code;
        }
        SDL_free(locales);
        if (picked >= 0) return uint8_t(picked);
    }
    return uint8_t(kLangEn);
}

// ---- settings.ini: a few key=value lines --------------------------------------------------------------------------
struct Settings {
    Layout layout = Layout::Bottom;
    bool fullscreen = false;
    bool stretch = false;  // fill the whole window instead of keeping the DS's shape
    bool dual_boss = false;  // two displays: boss fights / two-screen scenes joined on main display
    bool smooth = false;  // linear filtering instead of sharp pixels
    bool fps = false;
    bool gpu = true;       // the GPU (OpenGL) renderer, else the software one
    bool compute = false;  // with gpu: melonDS's compute-shader renderer (OpenGL 4.3 / GLES 3.1+), developers only
                           // (--renderer compute; renderer_choice.hpp)
    int scale = 4;        // its internal resolution
    int slot = 1;         // the save state slot chosen (1-12)
    int fps_corner = 1;   // the FPS counter's corner of the picture (0 top left, 1 top right, 2 bottom left, 3 bottom right)
    bool stick = false;   // the analog stick moves Link (a gamepad's left stick, the phone's on-screen stick)
    bool wide = false;    // widescreen, 16:9 (a test; GPU and Compute renderers)
    int wide_mode = 1;    // 1: 16:9, 2: 21:9, 3: 16:10
    int tex_filter = 0;   // 3D texture filter (GPU/Compute): 0 Off, 1 Smooth, 2..4 xBR 2x..4x, 5..7 HQ2x..4x
    int link_clothes = 0; // Link's multiplayer costume (GPU/Compute): 0 Original, 1 Red, 2 Blue, 3 Purple
    int fixes = 0;        // 3D fixes, bits: 1 fewer seams (GPU renderer's better polygons), 2 stable textures (no warp)
    bool hd_text = false; // HD text and menus: the dialogue in a vector font; with OpenGL, hearts, icons and menus as our own drawings
    bool subtitles = false; // replicate top-screen dialogue as subtitles on touch screen
    bool button_text = false;  // the game's text names the bound keys or buttons (st_dialogue.hpp; shown once it has rules)
    bool button_icons = true;  // the buttons and keys shown as icons, not their names (button_icons.hpp)
    bool lock_on = false;        // LT held keeps Link facing an enemy (st_lock.hpp)
    bool action_prompt = false;  // "Speak", "Read", ... above what Link would act on (st_prompt.hpp)
    int prompt_style = 0;  // ... its look (prompt::Style, action_prompt.hpp)
    int pad_mode = 0;      // the Controls: 0 Auto, 1 Controller, 2 Touch (menu.hpp)
    int pointer_speed = 1;  // the controller's pointer (pointer.hpp): 0 Slow, 1 Normal, 2 Fast
    int virtual_stylus = 1; // when the controller's pointer comes up (input_mode.hpp): 0 Off, 1 Fallback, 2 Always
    bool choice_select = true;  // a conversation's choices with the D-pad / stick and A (choice_select.hpp)
    bool start_hold = false;    // holding Start for 1.5 s opens the menu; a tap passes Start to the game
    bool free_cam = false;      // on foot the right stick turns the camera (st_freecam.hpp)
    bool adventure_menu = true;  // ST Adventure Menu Showcase / Collection panel (st_showcase.hpp)
    int aim_mode = 0;  // an item held ready (L / R): 0 Item-aware (item_aim.hpp), 1 Classic pointer, 2 Targets (item_targets.hpp), 3 One button (one_button.hpp)
    int aim_speed = 2;  // the item-aware aiming's speed (drawing a path, moving the reticle): 0..4, 2 the middle
    int item_hold = 0;  // L / R and the item: 0 held while they are held, 1 a press holds it ready until the next (ItemHold)
    int text_speed = 0;     // the game's messages: 0 as on the DS, 1 Fast, 2 Faster (text_speed.hpp)
    bool dizziness = true;  // rolls or spins in a row leave Link dazed, as on the DS
    bool cannon_assist = false;  // Cannon aim assist (cannon_aim.hpp)
    bool quick_cycle = true;  // D-pad Left/Right tapped quick-cycle unlocked items on foot (quick_wheel.hpp)
    int wheel_cycle = 0;      // Mouse wheel picks items on foot: 0 Off, 1 On, 2 Reversed (quick_wheel.hpp)
    bool pad_play = true;  // Button actions: the D-pad controls on the field, the pointer elsewhere (st_actions.hpp)
    int train_speed = 0;   // Train speed: 0 Normal, 1 1.5x, 2 2x (st_train.hpp, speeds)
    int train = 7;         // the train's controls (st_train.hpp), bits: 1 on, 2 the reverse detent, 4 queued switches
    bool auto_duet = false;  // the Spirit Flute plays the player's part of a Lokomo duet (st_hooks.hpp)
    bool auto_blow = true;   // holding the flute's pipes blows by itself (st_hooks.hpp): no microphone needed
    bool flute_buttons = false;  // per-pipe buttons and button prompts on the Spirit Flute (st_flute_buttons.hpp)
    int zelda_move = 0;      // Phantom Zelda (st_zelda.hpp): 0 Drawn path (the DS's), 1 Free move, 2 Direct (phantom_control.hpp)
    ntr::ButtonMap buttons = ntr::default_button_map();  // the pad editor's map (button_map.hpp)
    // The train's own buttons and keys (vehicle_binds.hpp; the launcher's Controller Mapping, Train): while it runs they
    // are the train's, not the DS buttons the On foot map makes them.
    ntr::VehicleBinds train_binds = ntr::default_vehicle_binds(ntr::VehicleSet::Train);
    int language = kLangAuto;  // DS firmware language: -1 auto (system locale), 0-5 explicit DS code
    int clock = -1;            // DS clock (Runtime::set_clock): -1 Real (local time), 0-23 at that hour
    int clock_days = 0;        // that many days after today (with an hour only)
    bool clock_moved = false;  // days were ever chosen: the game's dates may be ahead of the real one (kept)
    int autosave = ntr::kAutosaveDefault;  // minutes of play between autosaves (autosave.hpp; 0: off)
    int autosave_card = 0;     // States: the autosave chosen in the menu (1-3), not a slot to save to (not kept)
    bool menu_pause = true;    // the game waits while the menu is open (Pause in this menu)
    int mouse_cursor = 0;      // the system's cursor over the game (mouse_cursor.hpp): 0 shown, 1 hidden while playing
    int mouse = 0;             // where the mouse may go during play (MouseFrame): 0 free, 1 drag, 2 always
    int frame_rate = 0;   // 3D frame rate: 0 Off, 1 60, 2 120, 3 144, 4 165, 5 240
    bool interp = false;  // 3D at 60 fps: the game's 30 fps 3D blended (synced with frame_rate > 0)
    bool vsync = false;        // the picture waits for the monitor's refresh (vsync.hpp)
    bool smooth_cuts = false;  // smooth camera cuts within the same place (0.7 s move)
    int cinema_bars = 0;  // black bars: 0 off, 1 in cutscenes, 2 always (Runtime::set_cinema)
    int cinema_dof = 0;   // depth of field (OpenGL renderer): 0 off, 1 in cutscenes, 2 always
    bool rt_light = false;  // real-time lighting (OpenGL renderer; Runtime::set_lighting)
    int contact_shadows = 0;  // contact shadows / AO (0 Off, 1 Soft, 2 Strong)
    int glow = 0;             // glow / bloom (0 Off, 1 Soft, 2 Strong)
    int screen_filter = 0;     // post-processing screen filter (ScreenFilter, screen_filter.hpp)
    int filter_strength = 100; // screen filter intensity percent (0..100)
    int upscaler = 0;          // spatial upscaler (Upscaler, upscaler.hpp): 0 Off, 1 FSR, 2 GSR
    int upscaler_sharpness = 50; // upscaler sharpness percent (0..100)
    int link_outfit = 0;       // Link's outfit (st_outfit.hpp): 0 As in the story, 1 Green clothes, 2 Engineer's uniform
    int master_volume = 100;   // host master audio volume percent (0..100)
    int music_volume = 100, sfx_volume = 100, beep_volume = 100;  // the same for the songs, the effects, the low health beep
    bool mute_background = false;  // no sound while another program has the keyboard (PC)
    pt::remaster::audio::AudioRemasterConfig audio;  // enhanced audio (audio_* keys; default off)
    bool perf_log = false;  // developer option: the frame timing log in log.txt too (perf_log.hpp)
    bool minimap = true;      // PC: the screen not shown, small in a corner (minimap.hpp; the phone has its own)
    bool minimap_hints = true;  // Single: the hints beside it ("Map", "Hide")
    bool vehicle_hints = true;  // the buttons' names beside the train's own controls (vehicle_hints.hpp)
    bool one_camera = false;  // Single: two-screen scenes as one picture ("Two-screen scenes", single_screen.hpp)
    bool single_one_camera = true;  // ...and every two-screen scene in Single (on unless turned off there)
    ntr::MapPlace map_place;  // ...where, and how big (minimap_place=side,mx,my,scale; absent: the default place)
    ntr::MapPlace single_map_place;  // the Single minimap, once dragged (single_minimap_place=...; absent: the scene's own)
    bool dev = false;       // developer only, by hand (dev=1) or the launcher: the Dev rows on the menu (--dev for one run)
};

Settings load_settings(const fs::path& p) {
    Settings s;
    std::ifstream f(p);
    std::string line;
    bool has_tex_filter = false, has_legacy_textures = false;
    int legacy_textures = 0;
    bool has_frame_rate = false, has_legacy_interp = false;
    bool legacy_interp = false;
    std::string cursor_key, center_key;
    std::string item_keys;
    std::array<std::string, ntr::kPadSlots> optional_pads;  // (cursor_pad, save_pad... by their PadSlot)
    while (std::getline(f, line)) {
        // (a file copied from another system may end its lines CRLF, and a hand edit may pad the key or the
        // value: neither may change what a line means)
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
        const size_t v0 = v.find_first_not_of(" \t");
        v.erase(0, v0 == std::string::npos ? v.size() : v0);
        if (k == "layout") s.layout = v == "top" ? Layout::Top : v == "both" ? Layout::Both : v == "single" ? Layout::Single : v == "auto" ? Layout::Auto : Layout::Bottom;
        else if (k == "fullscreen") s.fullscreen = v == "1";
        else if (k == "stretch") s.stretch = v == "1";
        else if (k == "smooth") s.smooth = v == "1";
        else if (k == "fps") s.fps = v == "1";
        else if (k == "renderer") {  // ("compute", the old default, is OpenGL now: renderer_choice.hpp)
            const auto c = ntr::renderer_choice::from_setting(v);
            s.gpu = c.gpu, s.compute = c.compute;
        }
        else if (k == "scale") s.scale = std::atoi(v.c_str());
        else if (k == "slot") s.slot = std::clamp(std::atoi(v.c_str()), 1, kSlots);
        else if (k == "fps_corner") s.fps_corner = std::clamp(std::atoi(v.c_str()), 0, 3);
        else if (k == "stick") s.stick = v == "1";
        else if (k == "wide") s.wide = v == "1";
        else if (k == "wide_mode") s.wide_mode = std::clamp(std::atoi(v.c_str()), 1, 3);
        else if (k == "tex_filter") {
            s.tex_filter = std::clamp(std::atoi(v.c_str()), 0, 7);
            has_tex_filter = true;
        } else if (k == "textures") {
            legacy_textures = std::clamp(std::atoi(v.c_str()), 0, 3);
            has_legacy_textures = true;
        }
        else if (k == "link_clothes") s.link_clothes = ntr::parse_link_clothes(v, /*allow_purple=*/true);
        else if (k == "fixes") s.fixes = std::clamp(std::atoi(v.c_str()), 0, 3);
        else if (k == "hd_text") s.hd_text = v == "1";
        else if (k == "frame_rate") {
            s.frame_rate = std::clamp(std::atoi(v.c_str()), 0, 5);
            has_frame_rate = true;
        } else if (k == "vsync") {
            s.vsync = v == "1" || v == "true";
        } else if (k == "smooth_cuts") {
            s.smooth_cuts = v == "1" || v == "true";
        } else if (k == "cinema_bars") {
            s.cinema_bars = std::clamp(std::atoi(v.c_str()), 0, 2);
        } else if (k == "rt_light") {
            s.rt_light = v == "1";
        } else if (k == "contact_shadows") {
            s.contact_shadows = std::clamp(std::atoi(v.c_str()), 0, 2);
        } else if (k == "glow") {
            s.glow = std::clamp(std::atoi(v.c_str()), 0, 2);
        } else if (k == "cinema_dof") {
            s.cinema_dof = std::clamp(std::atoi(v.c_str()), 0, 2);
        } else if (k == "screen_filter") {
            s.screen_filter = int(ntr::parse_screen_filter(v));
        } else if (k == "filter_strength") {
            s.filter_strength = std::clamp(std::atoi(v.c_str()), 0, 100);
        } else if (k == "upscaler") {
            s.upscaler = int(ntr::parse_upscaler(v));
        } else if (k == "upscaler_sharpness") {
            s.upscaler_sharpness = ntr::clamp_upscaler_sharpness(std::atoi(v.c_str()));
        } else if (k == "link_outfit") {
            s.link_outfit = st::outfit::to_index(st::outfit::parse_setting(v));
        } else if (k == "master_volume") {
            s.master_volume = std::clamp(std::atoi(v.c_str()), 0, 100);
        } else if (k == "music_volume") {
            s.music_volume = std::clamp(std::atoi(v.c_str()), 0, 100);
        } else if (k == "sfx_volume") {
            s.sfx_volume = std::clamp(std::atoi(v.c_str()), 0, 100);
        } else if (k == "beep_volume") {
            s.beep_volume = std::clamp(std::atoi(v.c_str()), 0, 100);
        } else if (k == "mute_background") {
            s.mute_background = v == "1";
        } else if (pt::remaster::audio::readAudioSetting(s.audio, k, v)) {
            // (enhanced audio)
        } else if (k == "interpolate") {
            legacy_interp = v == "1";
            has_legacy_interp = true;
        }
        else if (k == "perf_log") s.perf_log = v == "1";
        else if (k == "dev") s.dev = v == "1";
        else if (k == "subtitles") s.subtitles = v == "1";
        else if (k == "button_text") s.button_text = v == "1";
        else if (k == "button_icons") s.button_icons = v != "0";
        else if (k == "action_prompt") s.action_prompt = v == "1";
        else if (k == "prompt_style") s.prompt_style = std::clamp(std::atoi(v.c_str()), 0, ntr::prompt::kStyles - 1);
        else if (k == "pad_play") s.pad_play = v == "1";
        else if (k == "lock_on") s.lock_on = v == "1";
        else if (k == "train_controls") s.train = (s.train & ~1) | (v == "1" ? 1 : 0);
        else if (k == "auto_duet") s.auto_duet = v == "1";
        else if (k == "auto_blow") s.auto_blow = v == "1";
        else if (k == "flute_buttons") s.flute_buttons = st::flute_buttons::parse_setting(v);
        else if (k == "zelda_move") s.zelda_move = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "train_speed") s.train_speed = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "reverse_detent") s.train = (s.train & ~2) | (v == "1" ? 2 : 0);
        else if (k == "queued_switches") s.train = (s.train & ~4) | (v == "1" ? 4 : 0);
        else if (k == "pad_mode") s.pad_mode = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "pointer_speed") s.pointer_speed = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "virtual_stylus") s.virtual_stylus = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "choice_select") s.choice_select = v != "0";
        else if (k == "start_hold") s.start_hold = v != "0";
        else if (k == "free_cam") s.free_cam = v == "1";
        else if (k == "adventure_menu") s.adventure_menu = v != "0";
        else if (k == "aim_mode") s.aim_mode = static_cast<int>(ntr::parse_aim_mode(v));
        else if (k == "aim_speed") s.aim_speed = std::clamp(std::atoi(v.c_str()), 0, 4);
        else if (k == "item_hold") s.item_hold = std::clamp(std::atoi(v.c_str()), 0, 1);
        else if (k == "text_speed") s.text_speed = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "dizziness") s.dizziness = v == "1";
        else if (k == "cannon_assist") s.cannon_assist = v == "1";
        else if (k == "quick_cycle") s.quick_cycle = v != "0";
        else if (k == "wheel_cycle") s.wheel_cycle = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "pad_map") ntr::parse_pad_map(v, s.buttons);
        else if (k == "key_map") ntr::parse_key_map(v, s.buttons);
        else if (k == "train_map") ntr::parse_vehicle_binds(v, ntr::VehicleSet::Train, s.train_binds);
#ifndef __ANDROID__
        else if (k == "minimap") s.minimap = v == "1";
        else if (k == "minimap_hints") s.minimap_hints = v == "1";
        else if (k == "vehicle_hints") s.vehicle_hints = v == "1";
        else if (k == "one_camera") s.one_camera = v == "1";
        else if (k == "single_one_camera") s.single_one_camera = v == "1";
        else if (k == "minimap_place") ntr::minimap::parse(v, s.map_place);
#endif
        else if (k == "single_minimap_place") ntr::minimap::parse(v, s.single_map_place);  // (the phone too: its drag is native)
        else if (k == "blow_key") {
            const int sc = std::atoi(v.c_str());
            if (sc == 0 || ntr::is_valid_key_code(sc)) s.buttons.blow_key = sc;
        } else if (k == "lid_key") {
            const int sc = std::atoi(v.c_str());
            if (sc == 0 || ntr::is_valid_key_code(sc)) s.buttons.lid_key = sc;
        } else if (k == "autosave") {
            s.autosave = ntr::kAutosaveMinutes[ntr::autosave_choice(std::atoi(v.c_str()))];
        } else if (k == "menu_pause") {
            s.menu_pause = v != "0";
        } else if (k == "mouse") {
            s.mouse = v == "lock" ? 2 : v == "drag" ? 1 : 0;  // ("screen": the old default, free now)
        } else if (k == "mouse_cursor") {
            s.mouse_cursor = v == "1";
        } else if (k == "cursor_key") {
            cursor_key = v;
        } else if (k == "center_key") {
            center_key = v;
        } else if (k == "item_keys") {
            item_keys = v;
        } else if (const int slot = ntr::optional_slot(k); slot >= 0) {
            optional_pads[size_t(slot)] = v;
        } else if (k == "zelda_key") {
            const int sc = std::atoi(v.c_str());
            if (sc == 0 || ntr::is_valid_key_code(sc)) s.buttons.zelda_key = sc;
        } else if (k == "language") {
            const int parsed = parse_language(v);
            if (parsed >= kLangAuto) s.language = parsed;
        } else if (k == "clock") {
            s.clock = v == "real" ? -1 : std::clamp(std::atoi(v.c_str()), 0, 23);
        } else if (k == "clock_days") {
            s.clock_days = std::clamp(std::atoi(v.c_str()), 0, 36524);
        } else if (k == "clock_moved") {
            s.clock_moved = v == "1";
        }
    }
    // Settings from before tex_filter / frame_rate: the old 3D textures (2 sharp -> Smooth, 3 xBR -> xBR 2x) and 60 fps 3D.
    ntr::parse_cursor_key(cursor_key, s.buttons);  // (after the maps)
    ntr::parse_center_key(center_key, s.buttons);
    ntr::parse_item_keys(item_keys, s.buttons);
    for (int slot = ntr::kSlotCursor; slot < ntr::kPadSlots; slot++) ntr::parse_optional_pad(slot, optional_pads[size_t(slot)], s.buttons);
    if (!has_tex_filter && has_legacy_textures) {
        s.tex_filter = legacy_textures == 1 ? 1 : legacy_textures == 2 ? 1 : legacy_textures == 3 ? 2 : 0;
    }
    if (!has_frame_rate && has_legacy_interp) {
        s.frame_rate = legacy_interp ? 1 : 0;
    }
    s.interp = s.frame_rate > 0;
    if (std::find(std::begin(kScales), std::end(kScales), s.scale) == std::end(kScales)) s.scale = 4;
    return s;
}

// False: not on the disk (the file could not be replaced). Every save writes all settings, so the next one makes up for it;
// the last one is at the end of main().
bool save_settings(const fs::path& p, const Settings& s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ostringstream f;
    f << "# Spirit Tracks recomp settings\n";
    f << "layout=" << (s.layout == Layout::Top ? "top" : s.layout == Layout::Both ? "both" : s.layout == Layout::Single ? "single" : s.layout == Layout::Auto ? "auto" : "bottom") << "\n";
    f << "fullscreen=" << (s.fullscreen ? 1 : 0) << "\n";
    f << "stretch=" << (s.stretch ? 1 : 0) << "\n";
    f << "smooth=" << (s.smooth ? 1 : 0) << "\n";
    f << "fps=" << (s.fps ? 1 : 0) << "\n";
    f << "renderer=" << ntr::renderer_choice::to_setting({s.gpu, s.compute}, "opengl") << "\n";
    f << "scale=" << s.scale << "\n";
    f << "slot=" << s.slot << "\n";
    f << "fps_corner=" << s.fps_corner << "\n";
    f << "stick=" << (s.stick ? 1 : 0) << "\n";
    f << "wide=" << (s.wide ? 1 : 0) << "\n";
    f << "wide_mode=" << s.wide_mode << "\n";
    f << "tex_filter=" << s.tex_filter << "\n";
    f << "link_clothes=" << ntr::link_clothes_name(s.link_clothes, /*allow_purple=*/true) << "\n";
    f << "fixes=" << s.fixes << "\n";
    f << "hd_text=" << (s.hd_text ? 1 : 0) << "\n";
    f << "frame_rate=" << s.frame_rate << "\n";
    f << "vsync=" << (s.vsync ? 1 : 0) << "\n";
    f << "smooth_cuts=" << (s.smooth_cuts ? 1 : 0) << "\n";
    f << "cinema_bars=" << s.cinema_bars << "\n";
    f << "cinema_dof=" << s.cinema_dof << "\n";
    f << "rt_light=" << (s.rt_light ? 1 : 0) << "\n";
    f << "contact_shadows=" << std::clamp(s.contact_shadows, 0, 2) << "\n";
    f << "glow=" << std::clamp(s.glow, 0, 2) << "\n";
    f << "screen_filter=" << s.screen_filter << "\n";
    f << "filter_strength=" << s.filter_strength << "\n";
    f << "upscaler=" << ntr::upscaler_key(ntr::Upscaler(std::clamp(s.upscaler, 0, ntr::kUpscalerCount - 1))) << "\n";
    f << "upscaler_sharpness=" << ntr::clamp_upscaler_sharpness(s.upscaler_sharpness) << "\n";
    f << "link_outfit=" << st::outfit::setting_name(st::outfit::from_index(s.link_outfit)) << "\n";
    f << "master_volume=" << s.master_volume << "\n";
    f << "music_volume=" << s.music_volume << "\n";
    f << "sfx_volume=" << s.sfx_volume << "\n";
    f << "beep_volume=" << s.beep_volume << "\n";
    f << "mute_background=" << (s.mute_background ? 1 : 0) << "\n";
    f << pt::remaster::audio::writeAudioSettings(s.audio);
    f << "perf_log=" << (s.perf_log ? 1 : 0) << "\n";
    f << "subtitles=" << (s.subtitles ? 1 : 0) << "\n";
    f << "button_text=" << (s.button_text ? 1 : 0) << "\n";
    f << "button_icons=" << (s.button_icons ? 1 : 0) << "\n";
    f << "action_prompt=" << (s.action_prompt ? 1 : 0) << "\n";
    f << "prompt_style=" << s.prompt_style << "\n";
    f << "pad_play=" << (s.pad_play ? 1 : 0) << "\n";
    f << "lock_on=" << (s.lock_on ? 1 : 0) << "\n";
    f << "train_controls=" << (s.train & 1) << "\n";
    f << "auto_duet=" << (s.auto_duet ? 1 : 0) << "\n";
    f << "auto_blow=" << (s.auto_blow ? 1 : 0) << "\n";
    f << "flute_buttons=" << st::flute_buttons::format_setting(s.flute_buttons) << "\n";
    f << "zelda_move=" << s.zelda_move << "\n";
    f << "train_speed=" << s.train_speed << "\n";
    f << "reverse_detent=" << ((s.train >> 1) & 1) << "\n";
    f << "queued_switches=" << ((s.train >> 2) & 1) << "\n";
    f << "pad_mode=" << s.pad_mode << "\n";
    f << "pointer_speed=" << s.pointer_speed << "\n";
    f << "virtual_stylus=" << s.virtual_stylus << "\n";
    f << "choice_select=" << (s.choice_select ? 1 : 0) << "\n";
    f << "start_hold=" << (s.start_hold ? 1 : 0) << "\n";
    f << "free_cam=" << (s.free_cam ? 1 : 0) << "\n";
    f << "adventure_menu=" << (s.adventure_menu ? 1 : 0) << "\n";
    f << "aim_mode=" << ntr::aim_mode_to_ini(ntr::clamp_aim_mode(s.aim_mode)) << "\n";
    f << "aim_speed=" << s.aim_speed << "\n";
    f << "item_hold=" << s.item_hold << "\n";
    f << "text_speed=" << s.text_speed << "\n";
    f << "dizziness=" << (s.dizziness ? 1 : 0) << "\n";
    f << "cannon_assist=" << (s.cannon_assist ? 1 : 0) << "\n";
    f << "quick_cycle=" << (s.quick_cycle ? 1 : 0) << "\n";
    f << "wheel_cycle=" << s.wheel_cycle << "\n";
    f << "pad_map=" << ntr::pad_map_string(s.buttons) << "\n";
    f << "key_map=" << ntr::key_map_string(s.buttons) << "\n";
    f << "train_map=" << ntr::vehicle_binds_string(s.train_binds, ntr::VehicleSet::Train) << "\n";
    f << "blow_key=" << s.buttons.blow_key << "\n";
    f << "lid_key=" << s.buttons.lid_key << "\n";
    f << "zelda_key=" << s.buttons.zelda_key << "\n";
    f << "language=" << language_name(s.language) << "\n";
    f << "clock=" << (s.clock < 0 ? std::string("real") : std::to_string(s.clock)) << "\n";
    f << "clock_days=" << (s.clock < 0 ? 0 : s.clock_days) << "\n";
    f << "clock_moved=" << (s.clock_moved || (s.clock >= 0 && s.clock_days > 0) ? 1 : 0) << "\n";
    f << "autosave=" << s.autosave << "\n";
    f << "menu_pause=" << (s.menu_pause ? 1 : 0) << "\n";
    f << "mouse=" << (s.mouse == 0 ? "free" : s.mouse == 1 ? "drag" : "lock") << "\n";
    f << "mouse_cursor=" << s.mouse_cursor << "\n";
    for (int slot = ntr::kSlotCursor; slot < ntr::kPadSlots; slot++)
        f << ntr::optional_pad_id(slot) << "=" << ntr::pad_id(ntr::slot_pad(s.buttons, slot)) << "\n";
    f << "cursor_key=" << s.buttons.cursor_key << "\n";
    f << "center_key=" << s.buttons.center_key << "\n";
    f << "item_keys=" << ntr::item_keys_string(s.buttons) << "\n";
#ifndef __ANDROID__
    f << "minimap=" << (s.minimap ? 1 : 0) << "\n";
    f << "minimap_hints=" << (s.minimap_hints ? 1 : 0) << "\n";
    f << "vehicle_hints=" << (s.vehicle_hints ? 1 : 0) << "\n";
    f << "one_camera=" << (s.one_camera ? 1 : 0) << "\n";
    f << "single_one_camera=" << (s.single_one_camera ? 1 : 0) << "\n";
    if (s.map_place.custom) f << "minimap_place=" << ntr::minimap::format(s.map_place) << "\n";
#endif
    if (s.single_map_place.custom) f << "single_minimap_place=" << ntr::minimap::format(s.single_map_place) << "\n";
    if (s.dev) f << "dev=1\n";  // (developer only: written back only when set)
    return ntr::write_if_changed(p, f.str()) != ntr::FileWrite::Failed;
}

ntr::VideoSettings video_for(const Settings& s) {
    ntr::VideoSettings v;
    v.renderer = !s.gpu ? ntr::Renderer::Software : s.compute ? ntr::Renderer::Compute : ntr::Renderer::OpenGL;
    v.scale = s.gpu ? s.scale : 1;
#ifdef __ANDROID__
    if (s.compute) v.scale = std::min(v.scale, 4);  // (its tile memory at 6x: some 300 MB of a phone's graphics memory)
#endif
    const bool dual = s.layout == Layout::Both;
    v.wide_extra = !s.gpu || !s.wide
                       ? 0
                       : dual ? (s.wide_mode == 2 ? kBothUltraWideExtra : s.wide_mode == 3 ? kBothWide1610Extra : kBothWideExtra)
                              : (s.wide_mode == 2 ? kUltraWideExtra : s.wide_mode == 3 ? kWide1610Extra : kWideExtra);
    v.hud_edges = v.wide_extra > 0;  // the HUD at the wide picture's edges (touches on it are mapped back: to_ds)
    v.hud_sides = v.hud_edges;       // (as Phantom Hourglass: a HUD piece moved out keeps its place under a dialogue box,
                                     // the bands' clusters go to their side, a bar sliding out stays with the Menu button)
    v.hud_profile.menu_bar_right = true;    // (the Menu button at the right)
    v.hud_profile.hanging_from_top = true;  // (the train's horn cord)
    v.wide_follow_scene = true;  // (the game sets its full-screen viewport once per scene)
    v.tex_filter = ntr::TextureFilter(std::clamp(s.tex_filter, 0, 7));  // (OpenGL only: apply_video)
    v.hd_sprites = s.hd_text;  // (HD text and menus: the 2D sprites with the letters)
    v.link_clothes = ntr::global_link_costumes().ready()
                         ? ntr::clamp_link_clothes(s.link_clothes, /*allow_purple=*/true)
                         : 0;
    v.better_polygons = (s.fixes & 1) != 0;  // (seams between polygons in upscaled 3D)
    v.stable_textures = (s.fixes & 2) != 0;  // (textures the DS bends with the view, smeared)
    v.interpolate = s.frame_rate > 0;  // (all renderers: the 3D's matrices are blended before it is drawn)
    v.display_rate = s.frame_rate >= 2;  // 120-240 Hz: a picture for each of the display's frames (GL renderers; render_between)
    v.smooth_cuts = s.smooth_cuts;
    return v;
}

// ---- --input-script: scripted input and screenshots for unattended tests --------------------------------------------
//   <frame> press A+Up [frames]   <frame> touch x,y [frames]   <frame> blow [frames]   <frame> shot file.png
//   <frame> rclick x,y [frames]   (the right mouse button, over the touch screen)   <frame> rstick x,y [frames]   (-100..100)
//   <frame> shout [frames]   <frame> lid [frames]   (the lid closed for that many frames, default 30, then open)
//   <frame> savestate N   <frame> loadstate N   <frame> audio N (enhanced audio, 0-4)   <frame> music 0|1|2   <frame> quit
//   <frame> devstate save|load   (a dev state, dev_states.hpp: a quick save, and the newest one back)
//   <frame> clock HOUR [DAYS]   (the DS clock setting, as the menu's: -1 Real, or that hour, so many days after today)
//   <frame> autosave SECONDS   (an autosave every so many seconds of play from there on; 0: none)
//   <frame> camera DEGREES HEIGHT   (the free camera on, turned that far and at that height, -1..1: st_freecam.hpp)
//   <frame> warp SCENE ROOM SPAWN   (there now, as the developer warp's Go: st_warp.hpp)
//   <frame> rstick X,Y [frames]   (the right stick, -1..1, y down: the free camera's)
struct ScriptStep {
    uint64_t frame = 0, frames = 4;
    uint32_t buttons = 0;
    int tx = -1, ty = -1;
    int mx = 0, my = 0;  // rclick
    bool mouse = false;
    std::string shot;
    int go_to[3] = {-1, 0, 0};  // goto SCENE ROOM SPAWN: the game's own warp at once (st_warp.hpp)
    bool map = false;   // map: the Single layout's map key (the map looked at, and back)
    std::string wshot;  // wshot PATH: the window, as drawn (shot: the two screens)
    bool quit = false;
    bool blow = false;  // the microphone hears blowing
    bool shout = false;  // ...or a shout
    bool lid = false;  // the lid closed for `frames` frames (ntr::pulse_lid_close)
    int save_slot = 0, load_slot = 0;  // savestate N / loadstate N
    int audio_mode = -1;  // enhanced audio (0 Off .. 4 7.1)
    int music = -1;       // the music (0 the game's, 1 enhanced, 2 the player's files)
    int sandbox = 0;  // sandbox on (1) / off (2): the dev sandbox (save_sink.hpp)
    int dev_state = 0;  // devstate save (1) / load (2): a dev state (dev_states.hpp)
    double autosave = -1;  // autosave SECONDS
    int clock = -2, clock_days = 0;  // clock HOUR [DAYS] (-2: none)
    bool camera = false;  // camera: the free camera on, at this view
    float cam_yaw = 0, cam_h = 0;
    float rx = 0, ry = 0;  // rstick
    int warp[3] = {-1, 0, 0};  // warp: scene, room, spawn
    int wheel_mode = -1;  // wheelmode 0|1|2: Mouse wheel picks items (Off, On, Reversed)
    bool wheel = false;   // wheel Y [flipped]: one mouse wheel event through WheelCycle
    float wheel_y = 0;
    bool wheel_flipped = false;
    int item_key = -1;    // itemkey SLOT: one item key event (0..kMaxItemKeys-1)
    bool aim_mouse = false, aim_keys = false;  // aimmouse X,Y[,1 left|2 right|3 both] / aimkeys X,Y: an item's aiming (item_aim.hpp)
    float aim_x = 0, aim_y = 0;
    int aim_buttons = 0;
    std::string ram;    // ram PATH: the game's memory as it is (4 MB from 0x02000000, then the 16 KB at 0x027E0000)
};

// (a script's "press padup" and so on: a controller's own D-pad, 16 bits up from the DS's; "press lt": its LT; and
// Phantom Zelda's Direct keys: "press zkey", "shift" and "call", the keyboard's R, left Shift and G)
constexpr uint32_t kScriptPadDpad = (ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight) << 16, kScriptLt = 1u << 30,
                   kScriptZelda = 1u << 29, kScriptShift = 1u << 28, kScriptCall = 1u << 27;

uint32_t button_bit(std::string name) {
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    static const std::map<std::string, uint32_t> kBits = {
        {"a", ntr::KeyA}, {"b", ntr::KeyB}, {"x", ntr::KeyX}, {"y", ntr::KeyY}, {"l", ntr::KeyL}, {"r", ntr::KeyR},
        {"start", ntr::KeyStart}, {"select", ntr::KeySelect}, {"up", ntr::KeyUp}, {"down", ntr::KeyDown},
        {"left", ntr::KeyLeft}, {"right", ntr::KeyRight}, {"padup", ntr::KeyUp << 16}, {"paddown", ntr::KeyDown << 16},
        {"padleft", ntr::KeyLeft << 16}, {"padright", ntr::KeyRight << 16}, {"lt", kScriptLt}, {"zkey", kScriptZelda},
        {"shift", kScriptShift}, {"call", kScriptCall}};
    const auto it = kBits.find(name);
    return it == kBits.end() ? 0 : it->second;
}

bool load_script(const fs::path& p, std::vector<ScriptStep>& out, std::string& error) {
    std::ifstream f(p);
    if (!f) return error = "cannot read " + p.string(), false;
    std::string line;
    int n = 0;
    while (std::getline(f, line)) {
        n++;
        if (const auto h = line.find('#'); h != std::string::npos) line.erase(h);
        std::istringstream ss(line);
        ScriptStep s;
        std::string cmd, arg;
        if (!(ss >> s.frame)) continue;
        ss >> cmd;
        if (cmd == "sandbox") {
            ss >> arg;
            if (arg != "on" && arg != "off")
                return error = p.string() + ":" + std::to_string(n) + ": sandbox needs on or off", false;
            s.sandbox = arg == "on" ? 1 : 2;
        } else if (cmd == "quit") {
            s.quit = true;
        } else if (cmd == "lid") {
            s.lid = true;
            s.frames = ntr::kLidPulseFrames;
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else if (cmd == "blow" || cmd == "shout") {
            (cmd == "blow" ? s.blow : s.shout) = true;
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else if (cmd == "music") {
            if (!(ss >> s.music) || s.music < 0 || s.music >= pt::remaster::audio::kMusicChoices)
                return error = p.string() + ":" + std::to_string(n) + ": music needs 0, 1 or 2", false;
        } else if (cmd == "audio") {
            if (!(ss >> s.audio_mode) || s.audio_mode < 0 || s.audio_mode >= pt::remaster::audio::kAudioModes)
                return error = p.string() + ":" + std::to_string(n) + ": audio needs a mode 0-4", false;
        } else if (cmd == "savestate" || cmd == "loadstate") {
            int slot = 0;
            if (!(ss >> slot) || slot < 1 || slot > kSlots)
                return error = p.string() + ":" + std::to_string(n) + ": " + cmd + " needs a slot 1-12", false;
            (cmd == "savestate" ? s.save_slot : s.load_slot) = slot;
        } else if (cmd == "clock") {
            if (!(ss >> s.clock) || s.clock < -1 || s.clock > 23)
                return error = p.string() + ":" + std::to_string(n) + ": clock needs an hour, or -1", false;
            if (!(ss >> s.clock_days) || s.clock_days < 0) s.clock_days = 0;
        } else if (cmd == "autosave") {
            if (!(ss >> s.autosave) || s.autosave < 0)
                return error = p.string() + ":" + std::to_string(n) + ": autosave needs seconds", false;
        } else if (cmd == "devstate") {
            ss >> arg;
            if (arg != "save" && arg != "load")
                return error = p.string() + ":" + std::to_string(n) + ": devstate needs save or load", false;
            s.dev_state = arg == "save" ? 1 : 2;
        } else if (cmd == "camera") {
            s.camera = true;
            if (!(ss >> s.cam_yaw >> s.cam_h))
                return error = p.string() + ":" + std::to_string(n) + ": camera needs degrees and a height", false;
        } else if (cmd == "wheelmode") {
            if (!(ss >> s.wheel_mode) || s.wheel_mode < 0 || s.wheel_mode > 2)
                return error = p.string() + ":" + std::to_string(n) + ": wheelmode needs 0, 1 or 2", false;
        } else if (cmd == "wheel") {
            if (!(ss >> s.wheel_y))
                return error = p.string() + ":" + std::to_string(n) + ": wheel needs y", false;
            int flip = 0;
            if (ss >> flip) s.wheel_flipped = flip != 0;
            s.wheel = true;
        } else if (cmd == "itemkey") {
            if (!(ss >> s.item_key) || s.item_key < 0 || s.item_key >= ntr::kMaxItemKeys)
                return error = p.string() + ":" + std::to_string(n) + ": itemkey needs a slot", false;
        } else if (cmd == "warp") {
            ss >> arg >> s.warp[1] >> s.warp[2];
            if (!ss || (s.warp[0] = st::warp::parse_course(arg)) < 0)
                return error = p.string() + ":" + std::to_string(n) + ": warp needs a scene, a room and a spawn", false;
        } else if (cmd == "rstick") {
            ss >> arg;
            if (std::sscanf(arg.c_str(), "%f,%f", &s.rx, &s.ry) != 2)
                return error = p.string() + ":" + std::to_string(n) + ": rstick needs x,y", false;
            if (std::hypot(s.rx, s.ry) > 1.5f) s.rx /= 100.0f, s.ry /= 100.0f;  // (or in hundredths)
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else if (cmd == "ram") {
            std::getline(ss >> std::ws, s.ram);
        } else if (cmd == "aimmouse" || cmd == "aimkeys") {
            ss >> arg;
            if (std::sscanf(arg.c_str(), "%f,%f,%d", &s.aim_x, &s.aim_y, &s.aim_buttons) < 2)
                return error = p.string() + ":" + std::to_string(n) + ": " + cmd + " needs x,y", false;
            (cmd == "aimmouse" ? s.aim_mouse : s.aim_keys) = true;
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else if (cmd == "shot") {
            std::getline(ss >> std::ws, s.shot);
        } else if (cmd == "goto") {
            if (!(ss >> s.go_to[0] >> s.go_to[1] >> s.go_to[2]))
                return error = p.string() + ":" + std::to_string(n) + ": goto needs a scene, a room and a spawn", false;
        } else if (cmd == "map") {
            s.map = true;
        } else if (cmd == "wshot") {
            std::getline(ss >> std::ws, s.wshot);
        } else if (cmd == "rclick") {
            ss >> arg;
            s.mouse = true;
            if (std::sscanf(arg.c_str(), "%d,%d", &s.mx, &s.my) != 2)
                return error = p.string() + ":" + std::to_string(n) + ": " + cmd + " needs x,y", false;
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else if (cmd == "press" || cmd == "touch") {
            ss >> arg;
            if (cmd == "press") {
                std::stringstream parts(arg);
                std::string b;
                while (std::getline(parts, b, '+')) {
                    const uint32_t bit = button_bit(b);
                    if (!bit) return error = p.string() + ":" + std::to_string(n) + ": unknown button " + b, false;
                    s.buttons |= bit;
                }
            } else if (std::sscanf(arg.c_str(), "%d,%d", &s.tx, &s.ty) != 2) {
                return error = p.string() + ":" + std::to_string(n) + ": touch needs x,y", false;
            }
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else {
            return error = p.string() + ":" + std::to_string(n) + ": unknown step " + cmd, false;
        }
        out.push_back(s);
    }
    return true;
}

// ---- what the main thread and the game thread share ---------------------------------------------------------------
// The PC always has a keyboard; a phone with no controller is played by touch.
#ifdef __ANDROID__
constexpr bool kHasKeyboard = false;
#else
constexpr bool kHasKeyboard = true;
#endif

struct Shared {
    bool europe = false;  // a BKIP (Europe) ROM: the menu also offers German and Italian
    bool link_clothes_ok = false;
    bool rom_patched = false;  // a game built from a D-pad patched ROM: its own code plays Link (no Button actions)
    // Input, written by the main thread.
    std::atomic<uint32_t> held{0};
    std::atomic<uint32_t> held_buttons{0};  // held, but the buttons alone: no left stick read as the D-pad
    std::atomic<uint32_t> pressed{0};  // went down since the game thread last took them (taps shorter than a frame)
    std::atomic<bool> touching{false};
    std::atomic<int> touch_x{0}, touch_y{0};
    std::atomic<float> refresh_hz{0};  // the monitor the window is on (the main thread asks; 0: not known)
    std::atomic<bool> window_focus{false};  // the window has the player's input (as often)
    std::atomic<bool> fast_forward{false};
    std::atomic<bool> blow{false};  // the player's "blow into the mic" input is held
    std::atomic<bool> blow_sample{false};
    std::atomic<bool> blow_pressed{false};  // the blow button or key went down: a press shorter than a frame is not lost
    std::atomic<int> pipe_pressed{-1};       // ...and the same for the flute's keys 1 to 6: the pipe (0..5), -1 none
    std::atomic<bool> shout{false};  // the player's "shout into the mic" input is held (not a blow)
    std::atomic<bool> stick_on{false};       // the analog stick moves Link (st_stick.hpp)
    std::atomic<int> stick_x{0}, stick_y{0};  // where it is, -1000..1000 (y down)
    std::atomic<bool> lock_on{false};        // LT locks on (Settings::lock_on, and LT is no DS button of the player's)
    std::atomic<bool> pad_play{false};       // Button actions (st_actions.hpp): on, and the ROM not patched
    std::atomic<int> pointer_stick_x{0}, pointer_stick_y{0};  // the stick for the pointer (always, -1000..1000)
    // Vehicle controls (vehicle_input.hpp): the pads' other axes and the mouse's motion, read for the vehicle modules.
    std::atomic<int> right_x{0}, right_y{0};      // right stick, -1000..1000 (y down): the farthest pushed of every pad
    std::atomic<int> trigger_l{0}, trigger_r{0};  // 0..1000, the farthest pulled
    std::atomic<int> mouse_dx{0}, mouse_dy{0};    // relative mouse motion not yet taken by the game thread, 1/256 px
    std::atomic<bool> mouse_right{false};         // the right mouse button held (the mouse turns the train's view then)
    std::atomic<int> train_speed{0};              // Settings::train_speed (-1: a patched ROM, its own)
    std::atomic<int> train{7};                    // the Train controls settings (Settings::train)
    // Phantom Zelda (st_zelda.hpp): the release has her controls, the setting, the Zelda key held (the keyboard's or
    // the phone's), a controller's D-pad Up held (the key while she is there), and the keyboard key (for the hint).
    std::atomic<bool> zelda_ok{false};
    std::atomic<bool> link_outfit_ok{false};
    std::atomic<bool> shop_ok{false};  // the shop selector's addresses (st_shop.hpp): the USA release's
    std::atomic<bool> rail_ok{false};   // the Rail Map's stations by button (st_rail_route.hpp): the USA release
    std::atomic<bool> menus_ok{false};  // the menu bars' (st_menus.hpp): the USA release's too
    std::atomic<bool> left_handed{false};  // the save in play: its Menu button is at the left (st::left_handed)
    std::atomic<int> zelda_move{0};
    std::atomic<bool> zelda_key{false}, zelda_pad_up{false}, zelda_lt{false};
    std::atomic<bool> touch_only{false};  // the phone, with no controller in use
    // ...and Direct's own keys: left Shift (her shield), G (Call; with Shift: Stay); she is there, so the right mouse
    // button is hers.
    std::atomic<bool> zelda_shift{false}, zelda_call{false}, zelda_mouse{false};
    std::atomic<bool> zelda_no_down{false};  // a controller's D-pad Down has another job: LT held calls her, as with no D-pad
    std::atomic<uint32_t> train_buttons{0};       // the train's actions held (VehicleButton bits; the main loop, by train_map)
    ntr::VehicleTouchLink vtouch;                 // the vehicle's touch zones: the main loop's fingers (touch_zones.hpp)
    std::atomic<int> train_hud_gear{0}, train_hud_target{0}, train_hud_queued{0};
    std::atomic<bool> train_hud_armed{false};
    // Button actions' pointer is up (st_actions.hpp): with the top screen alone shown, the touch screen is shown
    // instead meanwhile (the pointer is there), and the top one again after - one screen, a controller, the whole game.
    std::atomic<bool> pointer_shown{false};
    std::atomic<bool> action_prompt{false};  // Settings::action_prompt (st_prompt.hpp)
    std::atomic<int> prompt_style{0};         // Settings::prompt_style
    std::atomic<bool> adventure_menu{false};  // Settings::adventure_menu (st_showcase.hpp)
    std::atomic<bool> adventure_usable{false};  // ...and it can open: the USA release, and something to draw it with
    std::atomic<uint32_t> pad_dpad{0};          // the directions held on a controller's D-pad alone (not the stick, the keys)
    std::atomic<bool> pad_up{false};            // a controller's D-pad Up is held (it opens the adventure menu)
    std::atomic<bool> adventure_key{false};     // ...and V on the keyboard, which closes it too
    std::atomic<bool> adventure_open{false};  // the Showcase panel is currently open
    std::atomic<bool> menu_bar_open{false};  // the game's menu bar is up: A, B and the D-pad are its own (VehicleOwnButtons)
    // The quick wheel (quick_wheel.hpp): F on the keyboard is held; it is open, and the mouse moved to this window pixel.
    std::atomic<bool> wheel_key{false}, wheel_open{false}, wheel_moved{false};
    std::atomic<int> wheel_x{0}, wheel_y{0};
    std::atomic<bool> quit_asked{false};   // the Adventure menu's Quit, answered yes: leave as the menu's Quit does
    std::atomic<bool> save_dialog{false};  // the Save question is up (save_flow.hpp): a tap is its answer
    std::atomic<bool> adventure_tap{false};
    std::atomic<int> adventure_tap_x{0}, adventure_tap_y{0};
    // The item-aware aiming (item_aim.hpp) is on: the mouse aims and its buttons are the item's (not the stylus; a
    // finger still is). Where it is over the touch screen (DS pixels x16, widescreen margins included) and its buttons.
    std::atomic<bool> aim_active{false};
    // The vehicle's cannon is aimed now (cannon_aim.hpp): the mouse aims and fires, but on the game's own controls it is
    // the stylus. Which of those are up (1 left-handed, 2 the switch's handle), and the mouse then.
    std::atomic<bool> cannon_active{false};
    std::atomic<int> cannon_controls{0};
    std::atomic<bool> cannon_mouse_valid{false}, cannon_mouse_l{false};
    std::atomic<int> aim_mouse_x{0}, aim_mouse_y{0};
    std::atomic<bool> cursor_not_needed{false};  // the mouse need not point now (mouse_cursor.hpp)...
    std::atomic<uint64_t> cursor_ms{0};          // ...as of this tick
    std::atomic<bool> aim_mouse_valid{false}, aim_mouse_l{false}, aim_mouse_r{false};
    std::atomic<int> link_x{128}, link_y{100};  // Link on the touch screen (st_warp.hpp joined_touch)
    std::atomic<bool> rabbit_field{false}, aim_key_a{false};  // catching a rabbit from the train; the keyboard's A held
    std::atomic<int> aim_key_x{0}, aim_key_y{0};  // the keyboard's direction keys, when they aim (item_aim.hpp, KeyAim)
    std::atomic<bool> flute_active{false};
    std::atomic<int> flute_pipe{-1};
    std::atomic<bool> flute_buttons_ok{false};
    std::atomic<bool> flute_buttons{false};
    std::atomic<bool> flute_text_box{false};
    std::atomic<uint32_t> flute_pad_mask{0};
    std::atomic<int> flute_input_device{int(st::flute_buttons::InputDevice::Keyboard)};
    std::atomic<int> flute_pad_family{int(ntr::icons::Family::Nintendo)};
    std::atomic<uint32_t> flute_pad_face{0};
    std::atomic<bool> pad_connected{false};
    std::atomic<int> pointer_speed{1};  // the Pointer speed setting (pointer.hpp)
    std::atomic<int> virtual_stylus{1}; // the Virtual stylus setting (input_mode.hpp)
    std::atomic<bool> choice_select{true};  // the Choices with D-pad setting (choice_select.hpp)
    std::atomic<bool> free_cam{false};      // Settings::free_cam (st_freecam.hpp)
    std::atomic<int> pad_mode{0};  // the Controls setting: 0 Auto, 1 Controller (always the pointer), 2 Touch (never)  // a controller is connected (the pointer is drawn only then, or once used)
    std::atomic<int> aim_mode{0};  // the Item aiming setting: 0 Item-aware, 1 Classic pointer, 2 Targets, 3 One button
    std::atomic<int> aim_speed{2};  // the Aim speed setting: 0..4 (item_aim.hpp, aim_speed_px)
    std::atomic<int> item_hold{0};  // the Item hold setting: 0 Hold, 1 Toggle (item_aim.hpp, ItemHold)
    std::atomic<bool> dizziness{true};  // the Dizziness setting
    std::atomic<bool> cannon_assist{false};  // the Cannon aim assist setting
    std::atomic<bool> quick_cycle{true};  // D-pad quick-cycle (quick_wheel.hpp)
    std::atomic<int> wheel_cycle{0};      // Mouse wheel item cycling mode (0 Off, 1 On, 2 Reversed)
    std::atomic<int> wheel_cycle_step{0};  // Mouse wheel item step (-1 / +1; drained every frame, no queue)
    std::atomic<int> item_equip_slot{-1};  // Direct item key slot (0..kItemSlots-1; drained every frame)
    // Widescreen as drawn: the extra pixels each side of the wide screen (0: none), and its layer (0 top, 1 bottom).
    std::atomic<int> wide_extra{0}, wide_layer{1};
    // The Single screen layout: the scene the frame shown was laid out as (ntr::SingleScene), for input.
    std::atomic<int> single_scene{int(ntr::SingleScene::Field)};
    std::mutex title_mutex;  // the Single title's prompt: the Start control's name ("" on touch: "Tap to start")
    std::string title_key = "Start";
    // The Single layout's key hints (single_draw.hpp): the controls they name (the window's thread), the places a press
    // takes them (the game thread), and the map peek they open (Tab, L3, a press on "Map").
    std::atomic<bool> lt_mapped{false}, rt_mapped{false};  // LT / RT is a DS button: no Quick or Use of an item
    std::mutex hint_mutex;
    ntr::HintKeys hint_keys;
    ntr::HintHits hint_hits;
    ntr::Rect single_mini;  // the Single minimap as drawn (empty: not shown), for its drag (minimap.hpp)
    ntr::MovedPieces single_moved;  // (the menu board's corner buttons: where a press on them goes)
    ntr::OneCameraHud single_hud;   // (the one-camera scene's HUD, drawn full size: a press on it goes to its piece)
    std::atomic<bool> single_peek{false};
    std::atomic<float> touch_bend{0.0f};  // how much the screen filter bends the frame shown (GlPresenter::screen_bend)
    std::atomic<bool> single_now{false};  // the frame was laid out as Single (the layout, or a boss fight's one camera)
    std::atomic<bool> dual_boss_active{false};  // two displays: main display shows joined halves, second display shows touch
    std::atomic<int> auto_mode{int(ntr::AutoView::BigSmall)}, auto_main{1};
    std::atomic<bool> auto_swapped{false};
    ntr::AutoView auto_view() const {
        ntr::AutoView v;
        v.mode = ntr::AutoView::Mode(auto_mode.load());
        v.main = auto_main.load();
        if (v.mode == ntr::AutoView::BigSmall && auto_swapped.load() && !aim_active.load()) v.main = 1 - v.main;  // (an item aimed: the game stays big)
        return v;
    }
    std::mutex hud_mutex;  // the HUD clusters moved to the edges in the frame shown (ntr::to_ds)
    std::array<ntr::HudMove, 32> hud{};
    int hud_count = 0;
    std::atomic<bool> quit{false};
    std::atomic<bool> paused{false};  // the app is in the background (Android): the game waits
    std::atomic<bool> resume_done{false};  // the resume state asked for at quit / going to the background is written (or failed)
    std::atomic<bool> has_focus{true};  // one of our windows has the keyboard
    std::atomic<bool> background_event{false}, foreground_event{false};
    std::atomic<bool> window_lost{false};  // Android took the window's surface away; the game thread takes the new one

    // The last finished frame from the software renderer, both screens stacked (top, then bottom).
    std::mutex frame_mutex;
    std::vector<uint32_t> frame = std::vector<uint32_t>(size_t(kW) * kH * 2, 0xFF000000u);
    bool frame_new = false;

    // What the game thread draws (PC): the screens shown, the filter, the menu; and the renderer asked for.
    std::mutex view_mutex;
    Settings view;
    bool menu_open = false;
    // The pictures from the player's ROM (rom_art.hpp): the menu's (PC), the action prompt's bubble. Read once at start;
    // the game thread uploads them.
    ntr::MenuPictures menu_pictures;
    st::showcase::Art adventure_art;  // the adventure menu's pieces of the game's menus (st_showcase_art.hpp)
#ifndef __ANDROID__
    ntr::Menu menu;            // (a copy of the main thread's, for the game thread to draw)
    int menu_flute_song = 0;   // (its "Play a song" row: the song chosen)
    std::string rom_name;      // ("USA (BKIE)": the menu's Info tab)
#endif
    bool video_dirty = false;
    std::atomic<bool> gpu_failed{false};  // the GPU renderer could not start
    uint64_t gpu_reset_at = 0;  // testing (gpu-reset.txt): the frame at which the graphics context is lost; 0: never
    bool gpu_reset_hang = false;
    // A renderer that could not start at launch, for the main thread to note once and remember (renderer_choice.hpp):
    // 1 OpenGL (or Compute and then OpenGL) -> Software, 2 Compute -> OpenGL.
    std::atomic<int> fallback{0};
    std::atomic<bool> compute_failed{false};  // the compute renderer was asked for and cannot run (the OpenGL one does)
    std::atomic<int> gl_display{0};       // 1: the game thread draws with OpenGL; -1: it cannot (phone fallback)
    std::atomic<bool> shot_request{false};
    fs::path shot_dir;

    // Save states: a slot to save to or load (1-12, 0 none), asked for by the main thread or the phone's menu; a line
    // of text shown over the game for a moment ("Saved to slot 3"); a count of changes to the slots' files.
    std::atomic<int> state_save{0}, state_load{0};
    fs::path state_dir;
    // Dev states (developer: dev_states.hpp): the folder, a quick save (1) or the newest one back (2) asked for by the
    // menu or a test script, and how many are kept (for the menu).
    fs::path dev_state_dir;
    std::atomic<int> dev_state_req{0};
    std::atomic<int> dev_states{0};
    // A test state to load (developer: the menu's Jump to, or --load-state), by the main thread; empty: none.
    std::mutex test_state_mutex;
    fs::path test_state_load;
    // The menu's developer rows (the test states, debug: dev_menu.hpp) as the main thread last built them: the game
    // thread draws the menu from its own state, which has none of them.
#ifndef __ANDROID__
    std::mutex dev_menu_mutex;
    ntr::MenuState dev_menu{};
#endif
    // Developer debug: the overlay and its fixed lines (ROM, build), the speed, the pause and frame advance.
    std::atomic<bool> debug_overlay{false}, debug_hold{false}, debug_step{false};
    std::atomic<ntr::boss_rush_host::BossRushHost*> boss_rush{nullptr};
    std::atomic<ntr::boss_rush_ui::BossRushUi*> boss_rush_ui{nullptr};
    std::atomic<bool> br_ui_blocks{false};
    std::atomic<st::boss_rush::StBossStateAdapter*> boss_rush_adapter{nullptr};
    std::mutex boss_rush_sandbox_mutex;
    fs::path boss_rush_sandbox_file;
    std::atomic<int> debug_speed{0};
    std::string debug_about;  // (set before the game thread starts)
    std::mutex note_mutex;
    std::string note;
    uint64_t note_until = 0;
    std::atomic<int> states_version{0};
    void say(const std::string& text, uint64_t ms = 2500) {
        std::fprintf(stderr, "state: %s\n", text.c_str());
        std::lock_guard<std::mutex> lock(note_mutex);
        note = text;
        note_until = SDL_GetTicks() + ms;
    }
    std::string current_note() {
        std::lock_guard<std::mutex> lock(note_mutex);
        return SDL_GetTicks() < note_until ? note : std::string();
    }

    // The cartridge save memory as the game last wrote it.
    std::mutex save_mutex;
    std::vector<uint8_t> save;
    bool save_dirty = false;
    bool save_backup_pending = false;  // a state was loaded: the file is kept once before the game's next save
    // The dev sandbox (save_sink.hpp): the game on a save that is not the player's. Asked for by the developer menu or
    // a test script (sandbox_req: 1 on, 2 off). The game then stops (restart 1), the game thread says it has (2), the
    // main thread writes the stopped game's last save, changes where saves go and gives the save to start on
    // (restart_save, under save_mutex; 3), and the game thread starts the game again (0).
    std::atomic<int> sandbox_req{0};
    std::atomic<bool> sandboxed{false};
    std::atomic<int> restart{0};
    std::vector<uint8_t> restart_save;
    bool can_restart = false;  // the game thread kept the ROM (set before it starts)

    std::atomic<int> started{0};  // 1: the game is running; -1: it could not start (start_error)
    std::string start_error;
    std::atomic<bool> game_done{false};
    int exit_code = 0;
};

#ifdef __ANDROID__
// SDL's Android application lifecycle events are delivered to event watches, not the SDL_PollEvent queue.
bool SDLCALL watch_android_lifecycle(void* userdata, SDL_Event* event) {
    auto& shared = *static_cast<Shared*>(userdata);
    switch (event->type) {
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
        case SDL_EVENT_DID_ENTER_BACKGROUND:
            if (!shared.paused.exchange(true)) shared.resume_done = false;
            shared.window_lost = true;
            shared.background_event = true;
            std::fprintf(stderr, "android: lifecycle background event %u\n", unsigned(event->type));
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            shared.foreground_event = true;
            shared.paused = false;
            std::fprintf(stderr, "android: lifecycle foreground event\n");
            break;
        default:
            break;
    }
    return true;
}
#endif

class Host final : public ntr::Host {
public:
    Host(Shared& s, SDL_Window* window, ntr::GameAudio& audio, std::vector<ScriptStep> script, uint64_t exit_after,
         bool unpaced)
        : s_(s), window_(window), audio_(audio), script_(std::move(script)), exit_after_(exit_after), unpaced_(unpaced) {}

    void attach(ntr::Runtime* rt) {
        rt_ = rt;
        if (auto* ad = s_.boss_rush_adapter.load(std::memory_order_acquire)) {
            ad->set_memory_callbacks(
                [rt](uint32_t a) { return rt ? rt->peek32(a) : 0u; },
                [rt](uint32_t a, uint32_t v) { return rt ? rt->poke32(a, v) : false; });
        }
    }
    void set_clock(int start, const Settings& s) {
        clock_live_ = start != ntr::Runtime::kClockLeft, clock_chosen_ = s.clock, clock_days_ = s.clock_days;
        clock_moved_ = clock_live_ && (s.clock_moved || (s.clock >= 0 && s.clock_days > 0));
    }
    // Continue: load the resume state as soon as the game runs. `resume`: write one when the app quits or goes to the
    // background (not in scripted test runs).
    void record_opening(const std::string& file, const std::string& key) {
        if (!recorder_.start(fs::u8path(file), key, ntr::opening_video::kRangeST)) std::fprintf(stderr, "opening: cannot write %s\n", file.c_str());
    }
    void set_resume(bool continue_at_start, bool resume) { continue_ = continue_at_start, resume_ = resume; }
    void set_start_slot(int slot) { start_slot_ = slot; }  // (Migrate: that slot as soon as the game runs)
    void set_gl(ntr::GlPresenter* gl) { gl_ = gl, ntr::notice::hint_look() = ntr::notice::kRails; }  // (and its colours)
    ~Host() override {
        if (autosave_writer_.joinable()) autosave_writer_.join();  // (its files whole before the program ends)
    }

    // The game was started again (the dev sandbox turned on or off): nothing of the game before is under way.
    void restarted() {
        save_slot_ = load_slot_ = 0;
        resume_pending_ = false;
        have_last_ = false;
        st::hd_text_reset(), st::dialogue::reset(), st::prompt::camera().reset();
        prompt_chooser_.reset(), prompt_ = {}, lock_.reset(), st::set_lock(nullptr);
        shop_sel_.reset(), shop_reset(), menu_sel_.reset(), menu_yield_.reset();
        direct_reset(), zelda_.reset(), zelda_out_ = {}, zelda_here_ = zelda_can_stay_ = false, zelda_call_wait_ = 0;
    }

    // Android, back from the background: the window has a new surface, and the presenter takes it (its old one is gone:
    // a context still bound to it shows nothing more).
    void retake_window() {
        s_.window_lost = false;
        showcase_uploaded_ = false;  // (the presenter's pictures went with its context)
        if (!gl_) return;
        swap_due_ = false;  // (gone with the surface)
        ntr::second::release();
        gl_->release();
        if (!gl_->acquire()) lose_gpu();  // (gone with the surface: rebuild_display)
    }

    // The graphics context is lost: Android resets it when the GPU hangs or the driver fails, and takes it in the
    // background. The software renderer for the rest of this run, whatever the settings say (draw() sees gpu_lost_):
    // the settings asked for again would bring OpenGL back. They are not changed: the next start tries it again.
    void lose_gpu() {
        if (!std::exchange(gpu_lost_, true)) {
            std::fprintf(stderr, "video: Android renderer resources were lost; using software renderer for this run\n");
            s_.say("Graphics reset: software renderer until the next start", 6000);
        }
        s_.gpu_failed = true;
        rt_->set_video(ntr::VideoSettings{});
    }

    // Between two frames: a lost display is made again in a new context. Not before the runtime has the software
    // renderer: the OpenGL one deletes its objects as it goes, and in the new context their names are the display's own.
    void rebuild_display(const ntr::Frame& frame) {
        if (!gpu_lost_ || frame.gl_texture || rt_->video().renderer != ntr::Renderer::Software) return lose_gpu();
        swap_due_ = false;
        showcase_uploaded_ = false;  // (the presenter's pictures went with its context)
        ntr::second::release();
        std::string error;
        if (gl_->recover(error)) {
            rebuild_tries_ = 0;
            std::fprintf(stderr, "video: Android GL context recovered (frame %llu)\n", (unsigned long long)frames_);
        } else if (++rebuild_tries_ >= 120) {  // (some two seconds: the driver may still be starting again)
            std::fprintf(stderr, "video: could not recover Android GL context: %s\n", error.c_str());
            s_.quit = true;
        }
    }

    bool on_frame(const ntr::Frame& frame) override {
        const uint64_t f = ++frames_;
        last_ = frame;
        have_last_ = true;
        if (rt_)  // (the software renderer does not say which screen engine A was drawn on)
            st::hd_text_frame([this](uint32_t a) { return rt_->video16(a); }, frame, frame.top ? rt_->screen_swap() : frame.wide_layer == 0);
        if (frame.top && frame.bottom) {
            std::lock_guard<std::mutex> lock(s_.frame_mutex);
            std::memcpy(s_.frame.data(), frame.top, sizeof(uint32_t) * kW * kH);
            std::memcpy(s_.frame.data() + kW * kH, frame.bottom, sizeof(uint32_t) * kW * kH);
            s_.frame_new = true;
        }
        // Back from the background before the resume state was written: the wait below never came, and the window has a
        // new surface all the same.
        if (s_.window_lost.load() && !s_.paused.load()) retake_window();
        // The frame timing log (perf_log.hpp): the game's part and melonDS's rendering, then the picture and its swap.
        perf_.game = std::max(0.0, frame.emu_ms - frame.render_ms), perf_.render = frame.render_ms;
        perf_.draw = perf_.swap = 0;
        perf_cutscene_ = frame.gl_texture && frame.hud_absent > 20;  // (the HUD gone: a cutscene)
        if (gl_ && !s_.paused.load()) {
            const uint64_t draw_start = SDL_GetTicksNS();
            swap_sum_ = 0;
            hand_over();
            if (s_.gpu_reset_at && f >= s_.gpu_reset_at)  // (testing: gpu-reset.txt)
                s_.gpu_reset_at = 0, gl_->lose_for_test(s_.gpu_reset_hang);
            if (gl_->lost()) rebuild_display(frame);
            if (!panel_present(frame)) present(frame, frame_x(), true);  // (in the background the window may be gone)
            perf_.swap = swap_sum_;
            perf_.draw = std::max(0.0, double(SDL_GetTicksNS() - draw_start) / 1e6 - perf_.swap);
        }

        // Input for the next frame: the player's, plus any script steps active then.
        // (A scripted run takes only the script's input, so it does the same thing whatever happens in the window.)
        const bool live = script_.empty();
        uint32_t held = live ? s_.held.load() : 0;
        uint32_t held_buttons = live ? s_.held_buttons.load() : 0;  // (the menu selector's: menu_select.hpp)
        uint32_t pressed = s_.pressed.exchange(0);
        if (!live) pressed = 0;
        bool touching = live && s_.touching.load();
        int tx = s_.touch_x.load(), ty = s_.touch_y.load();
        bool blow = live && s_.blow.load();
        bool blow_sample = (s_.blow_pressed.exchange(false) && live) || (live && s_.blow_sample.load());
        bool shout = live && s_.shout.load();
        // (a script's steps first, as in Phantom Hourglass: its buttons drive Button actions as a player's would)
        bool quit = false, pad_up = live && s_.pad_up.load();  // (a controller's D-pad Up)
        script_mouse_ = false, script_rx_ = script_ry_ = 0;
        for (const ScriptStep& st : script_) {
            if (st.frame == f) {
                if (st.quit) quit = true;
                if (st.sandbox) s_.sandbox_req = st.sandbox;
                if (st.dev_state) s_.dev_state_req = st.dev_state;
                if (st.autosave >= 0) script_autosave_ = st.autosave;
                if (st.clock >= -1) clock_live_ = script_clock_ = true, choose_clock(st.clock, st.clock_days);
                if (st.warp[0] >= 0) st::warp::go(st.warp[0], st.warp[1], st.warp[2]);
                if (st.camera) script_cam_ = true, st::freecam::state().set_view(st.cam_yaw * 0.0174533f, st.cam_h);
                if (st.wheel_mode >= 0) script_wheel_mode_ = st.wheel_mode, script_wheel_.reset();
                if (st.wheel) {
                    const int mode = script_wheel_mode_ >= 0 ? script_wheel_mode_ : s_.wheel_cycle.load();
                    if (const int dir = script_wheel_.step(st.wheel_y, st.wheel_flipped, mode, false, false))
                        s_.wheel_cycle_step.store(dir);
                }
                if (st.item_key >= 0) s_.item_equip_slot.store(st.item_key);
                if (!st.shot.empty()) shot(st.shot);
                if (!st.wshot.empty()) window_shot_ = st.wshot;
                if (!st.ram.empty()) write_ram(st.ram);
                if (st.go_to[0] >= 0) st::warp::go(st.go_to[0], st.go_to[1], st.go_to[2]);
                if (st.map) s_.single_peek = !s_.single_peek.load();
                if (st.save_slot) s_.state_save = st.save_slot;
                if (st.lid) ntr::pulse_lid_close(int(std::min<uint64_t>(st.frames, 36000)));
                if (st.load_slot) s_.state_load = st.load_slot;
                if (st.audio_mode >= 0) ntr::pad::audio_mode = st.audio_mode;
                if (st.music >= 0) ntr::pad::music = st.music;
            }
            if (f >= st.frame && f < st.frame + st.frames) {
                held |= st.buttons, held_buttons |= st.buttons;
                if (f == st.frame) pressed |= st.buttons;
                if (st.tx >= 0) touching = true, tx = st.tx, ty = st.ty;
                if (st.blow) blow = true;
                if (st.shout) shout = true;
                if (st.mouse) script_mouse_ = true, script_mx_ = st.mx, script_my_ = st.my;
                if (st.rx || st.ry) script_rx_ = st.rx, script_ry_ = st.ry;
            }
        }
        // (the directions held on a controller's own D-pad and nowhere else: the stick walks Link, so not those)
        uint32_t pad_dpad = live ? s_.pad_dpad.load() : (held & kScriptPadDpad) >> 16;
        if (!live) {
            pad_up = (pad_dpad & ntr::KeyUp) != 0;
            const auto own = [](uint32_t& b) { b = (b & 0xFFFFu) | (b & kScriptPadDpad) >> 16; };
            script_lt_ = (held & kScriptLt) != 0, script_zelda_ = (held & kScriptZelda) != 0;
            script_shift_ = (held & kScriptShift) != 0, script_call_ = (held & kScriptCall) != 0;
            own(held), own(held_buttons), own(pressed);
        }
        bool pad_up_down = pad_up && !last_pad_up_;  // (going down)
        last_pad_up_ = pad_up;
        const bool adv_key = live && s_.adventure_key.load();
        const bool adv_key_down = adv_key && !last_adv_key_ && !travel_.IsWarpInProgress();
        last_adv_key_ = adv_key;
        // A touch sequence in progress (touch_seq.hpp: the vehicle controls' taps and drags) comes first: nothing else
        // touches the screen until it ends, so a finger or the pointer cannot break a drag half way.
        // Fast travel (st_fast_travel.hpp) keeps them off it too, until the train is out of the gate chosen.
        travel_.TickFrame();
        const bool travelling = travel_.IsWarpInProgress();
        // (the train's Menu bar in the way of the trip: closed by its own Menu button)
        if (!travelling) trip_tap_ = 0;
        else if (travel_.wants_bar_closed()) trip_tap_ = 3;
        const ntr::TouchPoint trip_touch = trip_tap_ > 0 ? st::menus::menu_button(s_.left_handed.load()) : ntr::TouchPoint{};
        if (trip_tap_ > 0) trip_tap_--;
        const bool seq_busy = seq_.busy() || travelling;
        const ntr::TouchPoint seq_touch = travelling ? trip_touch : seq_.resolve({});
        // Nothing of the player's gets past here on the way: neither to the game nor to a menu, and what is still down
        // as the trip ends is not the game's until it is let go.
        if (travelling) {
            showcase_hold_back_.add(held | pressed);
            held = held_buttons = pressed = pad_dpad = 0;
            pad_up = pad_up_down = blow = blow_sample = shout = false;
            s_.single_peek = false;
        } else if (was_travelling_) {
            showcase_touch_eaten_ = touching;
        }
        was_travelling_ = travelling;
        if (seq_busy) touching = seq_touch.on, tx = seq_touch.x, ty = seq_touch.y;
        // Rubbing to get Link free (st::rub_asked): mashing A or B rubs, and nothing below sees the presses.
        {
            const bool prompt = live && st::rub_asked();
            if (prompt != rub_prompt_ && st::pad_debug())
                std::fprintf(stderr, "pad: rub prompt %s (frame %llu)\n", prompt ? "up" : "gone", (unsigned long long)f);
            rub_prompt_ = prompt;
            constexpr uint32_t kRubKeys = ntr::KeyA | ntr::KeyB;
            // (a button going down counts too: the phone's controller gives buttons as held only, no press of their own)
            const uint32_t down = held & kRubKeys;
            st::set_rub(prompt && ((pressed & kRubKeys) | (down & ~rub_keys_)) != 0);
            rub_keys_ = down;
            if (prompt) held &= ~kRubKeys, pressed &= ~kRubKeys;
        }
        // The vehicle controls' input (vehicle_input.hpp), taken every frame: nothing uses it on foot, but the mouse's
        // motion would pile up.
        vraw_ = {};
        {
            const float mdx = float(s_.mouse_dx.exchange(0)) / 256.0f, mdy = float(s_.mouse_dy.exchange(0)) / 256.0f;
            if (live) {
                vraw_.lx = float(s_.pointer_stick_x.load()) / 1000.0f;
                vraw_.ly = float(s_.pointer_stick_y.load()) / 1000.0f;
                vraw_.rx = float(s_.right_x.load()) / 1000.0f, vraw_.ry = float(s_.right_y.load()) / 1000.0f;
                vraw_.lt = float(s_.trigger_l.load()) / 1000.0f, vraw_.rt = float(s_.trigger_r.load()) / 1000.0f;
                vraw_.mouse_dx = mdx, vraw_.mouse_dy = mdy;
                vraw_.mouse_right = s_.mouse_right.load();
            }
            for (const ScriptStep& st : script_)
                if (f >= st.frame && f < st.frame + st.frames) vraw_.rx += st.rx, vraw_.ry += st.ry;
        }
        if (travelling) vraw_ = {};
        // The Save question and the taps on the game's bar (save_flow.hpp): while one is up the sticks and the buttons are
        // its own - Link, the camera and the pointer rest. (After the quick wheel the right stick rests until it is let
        // go: the push that chose would turn the camera or bring the pointer.)
        const bool overlay_input = save_flow_.active() || errand_.active();
        const ntr::VehicleRaw overlay_raw = vraw_;
        const uint32_t overlay_held = held, overlay_pressed = pressed | (held & ~overlay_last_held_);
        overlay_last_held_ = held | pressed;
        if (std::hypot(overlay_raw.rx, overlay_raw.ry) < 0.3f) wheel_stick_rest_ = false;
        bool right_rests = overlay_input || wheel_stick_rest_;
        if (overlay_input) vraw_ = {}, held = held_buttons = pressed = 0, pad_up = false;
        if (right_rests) vraw_.rx = vraw_.ry = 0.0f;
        if (save_flow_.dialog_open()) touching = false;
        // Button actions (st_actions.hpp): the game's own code reads the player's buttons where it reads the stylus
        // (st_pad.cpp, st::set_buttons below); the game itself no longer sees them as buttons, but for Select's
        // screens (Layout). Where Link cannot move (the game's screens, a conversation, the train), the pointer on the
        // touch screen. (In scripted runs too, as in Phantom Hourglass: a script's buttons drive it; the stick only
        // when live.)
        const bool link_free = st::link_free_frame();
        const bool pad_play = s_.pad_play.load();
        const int touch_mode = st::ui_mode([this](uint32_t a) { return rt_->peek32(a); });
        if ((touch_mode != last_touch_mode_ || link_free != last_link_free_) && st::pad_debug())
            std::fprintf(stderr, "pad: touch screen %d -> %d (Link free %d, frame %llu)\n", last_touch_mode_, touch_mode,
                         int(link_free), (unsigned long long)f);
        last_touch_mode_ = touch_mode, last_link_free_ = link_free;
        // (B or the map key went down: the log's line, below)
        const bool screen_b = (pressed & ntr::KeyB) != 0, screen_map = (pressed & ntr::KeyDown) && (held & ntr::KeySelect);
        // Item aiming "One button" (one_button.hpp): L or R (the player's own buttons for them) is the item's alone: it
        // readies it, aims it and, let go, uses it.
        {
            ntr::OneButton::In oi;
            oi.on = pad_play && s_.pad_mode.load() != 2 && s_.aim_mode.load() == int(ntr::AimMode::OneButton);
            if (oi.on) {
                oi.free = link_free, oi.stop = last_cutscene_;
                one_keys_.take(held, pressed, one_.busy(), oi.held, oi.pressed);
                oi.touch = touching;
                oi.b_held = held & ntr::KeyB, oi.b_pressed = pressed & ntr::KeyB;
                oi.use = (!s_.rt_mapped.load() && vraw_.rt >= 0.5f) || (held & ntr::KeyA) || (live && s_.aim_mouse_valid.load() && s_.aim_mouse_l.load());
                oi.toggle = s_.item_hold.load() == 1;
                oi.busy = aim_.pen_down() || aim_.routing() || targets_.throwing();
                oi.takes_back = targets_.takes_back(), oi.by_hand = targets_.by_hand();
                const int eq = st::aim::equipped([this](uint32_t a) { return rt_->peek32(a); });
                oi.path = st::aim::profile_of(eq) == ntr::AimProfile::Path;
                // (not while Zelda has the stick or her path is being drawn: st::zelda::Out::steering)
                const bool hers = zelda_out_.steering == 1 || zelda_out_.steering == 3;
                if (!hers && !s_.flute_active.load()) oi.way = ntr::OneButton::way_of(st::aim::profile_of(eq), eq == st::aim::kBombs);
            }
            const bool was = one_.active();
            const ntr::OneButton::Out oo = one_.step(oi);
            if (oi.on) one_keys_.hide(oo.mine, one_.busy(), held, pressed);
            else one_keys_.reset();
            if (oo.ready) held |= ntr::KeyR, pressed |= was ? 0u : uint32_t(ntr::KeyR);
            if (oo.eat_b) held &= ~ntr::KeyB, pressed &= ~ntr::KeyB;
            // (nothing of the arrows walks him while he aims; A is a use button then)
            if (one_.stands()) held &= ~ntr::Pointer::kDpad, pressed &= ~ntr::Pointer::kDpad;
        }
        // (the Item hold setting's Toggle: a press of L or R keeps it held for the game until pressed again)
        hold_.step(pad_play && s_.item_hold.load() == 1, link_free,
                   one_.active() ? 0u : ntr::KeyL | ntr::KeyR, held, pressed);
        // The controller's pointer (pointer.hpp): a stylus, on any ROM and with or without Button actions. Up by
        // itself where Link cannot move (the game's screens, a conversation, the train), not in a cutscene (nothing
        // to touch); the right stick brings it up anywhere, a cutscene too (not on the train: there it is the
        // camera's).
        const bool cutscene = in_cutscene(link_free);
        if (st::pad_debug()) {  // (checking the cutscene signals in game: pad-debug.txt)
            uint32_t vptr = 0;
            const int state = link_state(vptr);
            static const char* const kNames[] = {"other", "demo 1", "demo 2", "demo 3 (talk)", "demo 4 (talk)",
                                                 "scene change"};
            if (cutscene != last_cutscene_ || vptr != last_link_vptr_)
                std::fprintf(stderr, "pad: cutscene %s, Link's state %s (vtable %08x), free %d (frame %llu)\n",
                             cutscene ? "on" : "off", kNames[state], vptr, int(link_free), (unsigned long long)f);
            last_link_vptr_ = vptr;
        }
        last_cutscene_ = cutscene;
        // (L or R held: an item held ready - its pointer starts on Link; B is the item's then, not the back arrow)
        // (the Whip Race's whip and the Pirate Hideout's bow: in his hands without them)
        const uint32_t ready = held | (st::aim::game_holds_item(st::warp::current_course(), [this](uint32_t a) { return rt_->peek32(a); })
                                           ? uint32_t(ntr::KeyR)
                                           : 0u);
        const bool item = pad_play && link_free && (ready & (ntr::KeyL | ntr::KeyR));
        // (the Controls setting: Touch never uses the pointer; Controller always shows it)
        const int mode = s_.pad_mode.load();
        // (Auto: only while a controller is connected - with none, the on-screen buttons and touch alone, as in Touch;
        // the pointer, hidden, would otherwise still take the on-screen A and D-pad)
        const bool pointer_on = mode == 1 || (mode == 0 && s_.pad_connected.load());
        // (the buttons' own ways of playing the touch screen - answers, wares, menu bars, blocks - are the keyboard's too)
        const bool buttons_on = ntr::buttons_play(mode, s_.pad_connected.load(), kHasKeyboard);
        // Item-aware aiming (item_aim.hpp, st_aim.hpp): the item held ready used its own way, by the gamepad or the
        // mouse, instead of the pointer - unless the setting is Classic, the Controls are Touch, or the item has no
        // way of its own (then the pointer, as before).
        uint32_t loaded[st::actions::kOverlaySlots];
        for (int i = 0; i < st::actions::kOverlaySlots; i++)
            loaded[i] = rt_->peek32(st::addresses().overlay_manager + 4u * uint32_t(i));
        ntr::AimCtx actx = st::aim::context([this](uint32_t a) { return rt_->peek32(a); }, ready,
                                                  pad_play && link_free, loaded, st::actions::kOverlaySlots);
        // (in the Pirate Hideout he turns with the bow and never walks: the heading of his walk stays where it was, so a tap
        // goes the way he himself faces)
        if (s_.aim_mode.load() == 3 && st::warp::current_course() == 59) {
            float a = 0;
            if (st::prompt::link_heading([this](uint32_t at) { return rt_->peek32(at); }, a)) actx.facing_x = std::sin(a), actx.facing_y = std::cos(a);
        }
        actx.range_px = st::aim::reach(st::warp::current_course(), actx.item, actx.range_px);
        if (lock_.on()) actx.lock = true, actx.lock_x = lock_.middle_x(), actx.lock_y = lock_.middle_y();  // (just off the picture too)
        s_.link_x = int(actx.anchor_x), s_.link_y = int(actx.anchor_y);
        const bool aiming = item && mode != 2 && s_.aim_mode.load() != 1 && ntr::ItemAim::supports(actx.profile);
        // (The right stick that aimed rests until it is let go: it would turn the free camera as the item is put away.)
        if (item) aim_stick_rest_ = std::hypot(overlay_raw.rx, overlay_raw.ry) >= 0.3f;
        else if (std::hypot(overlay_raw.rx, overlay_raw.ry) < 0.3f) aim_stick_rest_ = false;
        else if (aim_stick_rest_) right_rests = true, vraw_.rx = vraw_.ry = 0.0f;
        if (st::pad_debug()) {
            const std::string line = st::aim::debug_text() + " profile " + ntr::aim_profile_name(actx.profile) +
                                     (aiming ? " (aimed)" : "");
            if (line != aim_debug_) std::fprintf(stderr, "aim: %s (frame %llu)\n", line.c_str(), (unsigned long long)f);
            aim_debug_ = line;
        }
        ntr::AimOut aim;
        if (aiming) {
            ntr::AimRaw ar;
            ar.lx = vraw_.lx, ar.ly = vraw_.ly, ar.rx = vraw_.rx, ar.ry = vraw_.ry, ar.lt = lock_held_ || s_.lt_mapped.load() ? 0.0f : vraw_.lt, ar.rt = s_.rt_mapped.load() ? 0.0f : vraw_.rt;
            ar.a_held = held & ntr::KeyA, ar.b_pressed = pressed & ntr::KeyB;
            if (live) {
                ar.mouse_valid = s_.aim_mouse_valid.load();
                ar.mouse_x = float(s_.aim_mouse_x.load()) / 16.0f, ar.mouse_y = float(s_.aim_mouse_y.load()) / 16.0f;
                ar.mouse_left = s_.aim_mouse_l.load(), ar.mouse_right = s_.aim_mouse_r.load();
                ar.kx = float(s_.aim_key_x.load()), ar.ky = float(s_.aim_key_y.load());
            } else {
                for (const ScriptStep& st : script_) {
                    if (f < st.frame || f >= st.frame + st.frames) continue;
                    if (st.aim_mouse) ar.mouse_valid = true, ar.mouse_x = st.aim_x, ar.mouse_y = st.aim_y, ar.mouse_left = st.aim_buttons & 1, ar.mouse_right = st.aim_buttons & 2;
                    if (st.aim_keys) ar.kx = st.aim_x, ar.ky = st.aim_y;
                }
            }
            const bool threw = targets_.throwing();
            if (one_.drop()) aim_.reset(), targets_.reset();
            targets_.set_one_button(one_.active());
            if (one_.active()) one_.shape(ar), actx.stand = one_.stands();
            actx.blowing = blow || blow_sample, actx.camera_turned = st::camera_turned();
            if (ntr::aims_at_targets(s_.aim_mode.load())) aim_targeted_ = aim_at_target(actx, ar, touching);
            else targets_.reset(), aim_targeted_ = false;
            // (Item ready: Toggle - a boomerang thrown at its targets is out of his hands: the next press readies it again)
            if (threw && !targets_.throwing()) hold_.let_go();
            aim = aim_.step(actx, ar, aim_tuning());
            if (aim_targeted_ && !targets_.throwing()) aim.hud.shown = false;  // (its own marks instead)
            {  // (widescreen: a HUD piece moved out is pressed where it is drawn, never by aiming where it was)
                std::lock_guard<std::mutex> lock(s_.hud_mutex);
                const int mx = int(std::floor(ar.mouse_x)), my = int(std::floor(ar.mouse_y));
                const int on = ar.mouse_valid && ar.mouse_left && touch_hud_moved()
                                   ? ntr::unmove_hud_x(mx, my, s_.hud.data(), s_.hud_count)
                                   : mx;
                if (!aim.touch.on) aim_shift_x_ = aim_shift_y_ = 0;
                else if (!aim_touched_) {
                    int x = aim.touch.x, y = aim.touch.y;
                    if (on != mx) x = std::clamp(on, 0, 255), y = std::clamp(my, 0, 191);
                    else ntr::clear_of_moved_buttons(x, y, s_.hud.data(), s_.hud_count);
                    aim_shift_x_ = x - aim.touch.x, aim_shift_y_ = y - aim.touch.y;
                }
                aim_touched_ = aim.touch.on;
                aim.touch.x = std::clamp(aim.touch.x + aim_shift_x_, 0, 255), aim.touch.y = std::clamp(aim.touch.y + aim_shift_y_, 0, 191);
            }
            // (the pen's last point, kept for an aiming gap: the touch choice below holds it)
            if (aim.touch.on) aim_hold_x_ = aim.touch.x, aim_hold_y_ = aim.touch.y, aim_dip_ = ntr::ItemAim::kDipFrames;
            else aim_dip_ = 0;
        } else if (aim_.profile() != ntr::AimProfile::None) {
            // A momentary link_free dip must not destroy a stroke in progress: ST's link_free is a
            // countdown the field update feeds, and it empties within a few frames while the item state
            // holds Link - resetting here truncated every boomerang draw to a stub around him. Reset only
            // when the item is put away (L/R let go, Button actions or the item aiming switched off) or
            // the item - and with it the profile - changed; a dip with the buttons still held keeps the
            // stroke, and step() takes it up again when Link is free. (A profile change is also caught by
            // step() itself when aiming resumes.)
            // (Only a supported profile counts as a change: the adapter reads the equipped item from
            // the game every frame, and a flicker of that read to no item must not reset either.)
            const bool put_away = !pad_play || !(ready & (ntr::KeyL | ntr::KeyR)) || mode == 2 ||
                                  s_.aim_mode.load() == 1;
            const bool changed = actx.item_out && ntr::ItemAim::supports(actx.profile) &&
                                 actx.profile != aim_.profile();
            if (put_away || changed) aim_.reset(), aim_dip_ = 0;
            else if (aim_dip_ > 0) aim_dip_--;  // (a gap inside the window ages: the pen's hold runs out)
        }
        if (aim_.by_keys() || targets_.by_keys()) held &= ~ntr::Pointer::kDpad, pressed &= ~ntr::Pointer::kDpad;  // (they aim: they do not walk Link)
        if (!aiming && aim_.profile() == ntr::AimProfile::None) targets_.reset();
        if (!aiming) aim_targeted_ = false;
        aim_hud_ = aim.hud, aim_active_ = aiming;
        ntr::set_no_letterbox(one_cam_up_ || single_far_);  // (the one camera fills the window: no cutscene bars, its two screens have one each)
        s_.aim_active = aiming;
        // (An item taken out closes Single's big map: it would hide what is aimed at. The map's key opens it again.)
        if (item && !item_out_was_) s_.single_peek = false;
        item_out_was_ = item;
        if (item && !pointer_.shown())
            if (int lx = 0, ly = 0; st::link_on_screen(lx, ly)) pointer_.place(float(lx), float(ly));
        // The screen (st_actions.hpp, screen_of): on the train B touches nothing (the corner is "Route" there); on
        // the Spirit Flute Left / Right (or the stick) slide the flute, and L, R or X blows (X: else the spin attack).
        // (the flute's overlay stays loaded after the flute is put away: its screen only while the flute's update runs)
        const bool flute_out = st::flute_frame();
        st::actions::Screen screen = st::actions::screen_of(loaded, st::actions::kOverlaySlots, flute_out);
        if (screen != last_screen_ && st::pad_debug())
            std::fprintf(stderr, "pad: screen %d (frame %llu)\n", int(screen), (unsigned long long)f);
        last_screen_ = screen;
        const bool flute_active = screen == st::actions::Screen::Flute;
        s_.flute_active.store(flute_active);
        ntr::pad::flute_active.store(flute_active);
        const bool train = screen == st::actions::Screen::Train;
        // The train's controls (st_train.hpp): on the train the train's own buttons and keys (train_map: by default the
        // D-pad and X) are the lever, the switch and the whistle, not the pointer's (the stick still moves it: A taps
        // there, the cannon), nor the game's (a D-pad patched ROM's own code opens the rail map on Left). With or
        // without Button actions, a patched ROM too. (the main loop sends them as train_buttons, vehicle_binds.hpp)
        const bool train_on = (s_.train.load() & 1) && screen == st::actions::Screen::Train;
        const bool train_map = train_on && map_open();  // (mode published below, once dialogue is known)
        uint32_t train_buttons = train_on ? s_.train_buttons.load() : 0;
        // A conversation: Link talking (PlayerDemo 3 or 4), or text on the train, with a text box shown - and no map
        // open (the map drawing or the world map: the touch screen is played there). The pointer stays away then, as
        // in a cutscene; the choice selector has its messages and choices.
        // (on the train only a message's box counts, as wide as the screen nearly: not the train's own labels - and
        // only the touch screen's box: Zelda's banners on the top screen are warnings he drives under)
        const bool game_over = touch_mode == st::menus::kUiGameOver;
        bool plates = false;                     // (its two plates: the words on each are as wide as a message's)
        bool dialogue = false, talking = false;  // (talking: Link in his talk states, words shown or not)
        bool message_box = false;                // (a message's box on the touch screen, whatever Link's state)
        bool wordless = false;                   // (PlayerDemo 3 with no words up)
        if (!link_free) {
            bool text = false, message = false;
            int wide = 0, names = 0;  // (names: of those, a boss's name as he comes in, nothing to tap)
            for (int layer = 0; layer < 2; layer++) {
                std::vector<st::TextBox> shown;
                st::text_boxes(layer, shown);
                for (const st::TextBox& b : shown) {
                    if (train && layer == 1 && st::menus::place_banner(b.x0, b.y0, b.x1, b.y1)) continue;  // (the train is driven under it)
                    text = true, wide += layer == 1 && b.x1 - b.x0 >= 160.0f;
                    const bool name = layer == 1 && st::menus::name_plate(b.x0, b.y0, b.x1, b.y1);
                    names += name;
                    if (layer == 1 && b.x1 - b.x0 >= 160.0f && !last_wide_ && st::pad_debug())
                        std::fprintf(stderr, "pad: wide box (%.0f,%.0f)-(%.0f,%.0f)%s (frame %llu)\n", b.x0, b.y0, b.x1, b.y1,
                                     name ? ", a name" : "", (unsigned long long)f);
                }
            }
            message = wide > 0, plates = game_over && wide >= 2;
            uint32_t vptr = 0;
            const int state = link_state(vptr);
            talking = (state == kDemo3 || state == kDemo4) && !map_open();
            // (the Collection's letters are text boxes too)
            dialogue = text && (talking || (train && message)) && !map_open() && !st::menus::ui_back_arrow(touch_mode) && !game_over;
            message_box = wide > names && !map_open();
            last_wide_ = message;
            wordless = state == kDemo3 && !text && !train && !map_open();
        }
        if (link_free) last_wide_ = false;
        listen_frames_ = wordless ? listen_frames_ + 1 : 0;
        if (dialogue != last_dialogue_ && st::pad_debug())
            std::fprintf(stderr, "pad: dialogue %s (frame %llu)\n", dialogue ? "on" : "off", (unsigned long long)f);
        last_dialogue_ = dialogue;
        const bool words_up = st::menus::words_up(dialogue, touch_mode) || train_destroyed();
        // The game's own menu bar, open and at rest (st_menus.hpp): the game waits under it, on land and on the train.
        ntr::MenuMatch bar;
        bool bar_opening = false;
        if (s_.menus_ok.load()) {
            const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
            const int ui = st::ui_mode(peek);
            if (ui == st::menus::kUiMenuBar) st::menus::read_bar(peek, ui, st::aim::equipped(peek), bar);
            bar_opening = st::menus::opening(peek, st::mode_addresses().ui, ui);
        }
        const bool game_bar = bar.panel != nullptr;
        const bool left_handed = st::left_handed([this](uint32_t a) { return rt_->peek32(a); });
        s_.left_handed = left_handed;
        ntr::pad::ship_left.store(left_handed);  // (the phone's minimap keeps off the train's button in the corner: DsPad)
        if (const auto did = bar_press_.step(seq_, bar); did != st::menus::BarPress::Did::Nothing) {
            using Did = st::menus::BarPress::Did;
            std::fprintf(stderr, "showcase: %s (frame %llu)\n", did == Did::Tapped ? "the Menu bar's button tapped"
                         : did == Did::NoButton ? "the Menu bar has no such button now" : "the Menu bar did not open",
                         (unsigned long long)f);
        }
        s_.menu_bar_open = game_bar;
        // Real states, as Phantom Hourglass's boat answers: driving, or map/conversation/cutscene/menu bar where the
        // picture is the stylus alone and no lever or cord gesture can be queued into the wrong screen.
        // (the Collection and its pages, no overlay of their own: kept while one slides to the next, -1)
        if (touch_mode != -1) train_screen_ = train_on && (st::menus::ui_back_arrow(touch_mode) || game_over);
        const bool train_driving = train_on && !train_map && !train_screen_ && !dialogue && !cutscene && !game_bar;
        const ntr::VehicleMode train_mode = !train_on ? ntr::VehicleMode::None
                                            : train_driving ? ntr::VehicleMode::Train : ntr::VehicleMode::Map;
        if (int(train_mode) != ntr::pad::vehicle_mode.load() && st::pad_debug())
            std::fprintf(stderr, "pad: train mode %s (map %d dialogue %d cutscene %d frame %llu)\n",
                         ntr::vehicle_mode_name(train_mode), int(train_map), int(dialogue), int(cutscene),
                         (unsigned long long)f);
        ntr::pad::vehicle_mode.store(int(train_mode));
        train_hints_ = train_driving;
        // (the phone's floating joystick: a drag over the picture is the stylus's anywhere but here)
        const bool walking = link_free && !cutscene && !item && !train && !flute_active && !map_open();
        if (walking != ntr::pad::walking.exchange(walking) && st::pad_debug())
            std::fprintf(stderr, "pad: walking %s (frame %llu)\n", walking ? "on" : "off", (unsigned long long)f);
        // (...and a menu, a map or a conversation, where its buttons may hide: DsPad waits until it has lasted a moment)
        const bool stylus_only = (dialogue || map_open() || !link_free) && !item && !train && !flute_active;
        if (stylus_only != ntr::pad::stylus_screen.exchange(stylus_only) && st::pad_debug())
            std::fprintf(stderr, "pad: stylus screen %s (frame %llu)\n", stylus_only ? "on" : "off", (unsigned long long)f);
        st::prompt::camera().tick();  // (a frame went by: the camera the action prompt and Phantom Zelda place with)
        // Phantom Zelda (st_zelda.hpp): the Zelda key, her icons, her path. While she has the stick (Free move), or
        // the stick draws her path, Link's stick and A are at rest; a controller's LT is the key while she is there (D-pad
        // Up on one with no stick, or whose LT is a DS button).
        bool zelda_stands = false, zelda_up = false;
        {
            const bool usable = s_.zelda_ok.load();
            zelda_wait_ &= held, held &= ~zelda_wait_, pressed &= ~zelda_wait_;  // (a menu's A is not hers: he would hop off)
            st::zelda::steer().on = usable;
            const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
            const st::zelda::Mem mem{peek, [this](uint32_t a, uint32_t v) { rt_->poke32(a, v); }};
            zelda_up = live && usable && zelda_here_ && s_.zelda_pad_up.load();
            const bool lt = zelda_lt_.step(script_lt_ ? 1.0f : s_.zelda_lt.load() ? vraw_.lt : 0.0f, usable && zelda_here_ && !item && !aiming);
            if (zelda_up) held &= ~ntr::KeyUp, pressed &= ~ntr::KeyUp;
            // (a message over her icons and their hint: Link holds up an item, in no talk state)
            bool covered = false;
            if (message_box) {
                std::vector<st::TextBox> shown;
                st::text_boxes(1, shown);
                for (const st::TextBox& b : shown) covered |= st::zelda::covers_icons({b.x0, b.y0, b.x1, b.y1});
            }
            st::zelda::In zi;
            zi.on = usable && st::ui_mode(peek) == 1 && !cutscene && !train && !aiming && !dialogue && !talking &&
                    !covered && !pointer_.shown();
            zi.free_move = s_.zelda_move.load() == 1;
            if (zi.on) {
                std::vector<ntr::ObjRect> objs;
                uint32_t oseq = 0;
                st::zelda::steer().still = st::touch_objs_3d(objs);  // (two-screen 3D: the last battle)
                if (!st::zelda::steer().still) st::touch_objs(1, objs, oseq);
                zi.icons = st::zelda::find_icons(objs);
                zi.cam.ok = st::prompt::camera().get(peek, zi.cam.m);  // (the action prompt's camera: st_prompt.hpp)
            }
            // (the way the player steers: the analog stick, else the arrow keys or the phone's D-pad)
            float sx = live && s_.stick_on.load() ? float(s_.stick_x.load()) / 1000.0f : 0.0f;
            float sy = live && s_.stick_on.load() ? float(s_.stick_y.load()) / 1000.0f : 0.0f;
            if (std::hypot(sx, sy) <= 0.3f) {
                const uint32_t d = held & ~pad_dpad;
                sx = float(((d & ntr::KeyRight) ? 1 : 0) - ((d & ntr::KeyLeft) ? 1 : 0));
                sy = float(((d & ntr::KeyDown) ? 1 : 0) - ((d & ntr::KeyUp) ? 1 : 0));
                if (const float m = std::hypot(sx, sy); m > 1.0f) sx /= m, sy /= m;
            }
            zi.sx = sx, zi.sy = sy;
            zi.key = usable && ((live && s_.zelda_key.load()) || script_zelda_ || zelda_up || lt);
            zi.action = (held & ntr::KeyA) != 0, zi.slash = (held & ntr::KeyB) != 0;
            zi.touching = live && s_.touching.load();
            int lx = 0, ly = 0;
            zi.link_screen = st::link_on_screen(lx, ly), zi.link_x = float(lx), zi.link_y = float(ly);
            // Call and stay, each on its own: LT held and the D-pad, or G (what a press of G is, its Shift says as it goes down).
            // The key held alone calls her only where the D-pad cannot: D-pad Up is the key itself, or Down has another job.
            {
                const bool g = live ? s_.zelda_call.load() : script_call_;
                if (g && !last_zelda_g_) zelda_g_stays_ = live ? s_.zelda_shift.load() : script_shift_;
                last_zelda_g_ = g;
                const uint32_t with_key = zi.key && !(held & ntr::KeySelect) ? pad_dpad : 0;
                zi.call = !flute_active && ((g && !zelda_g_stays_) || (with_key & ntr::KeyDown));
                zi.stay = !flute_active && ((g && zelda_g_stays_) || (lt && (with_key & ntr::KeyUp)));
                zi.hold_calls = lt ? live && s_.zelda_no_down.load() : zelda_up && !s_.zelda_key.load();
            }
            if (s_.zelda_move.load() == 2)
                zelda_direct(mem, zi, {live, lt, zi.on && !item && !map_open() && !question_ && !choice_.active && !menu_.active &&
                                                 !shop_.active && !overlay_input,
                                       !train && !flute_active, cutscene, dialogue || talking || covered || question_},
                             held, pressed, pad_dpad);
            else {
                direct_reset(), zelda_out_ = zelda_.frame(mem, zi, seq_);
                if (zelda_out_.stay) st::zelda::PhantomAdapter::order_stay(mem);
                // (asked for until she takes it, as Direct does; any order of the player's ends it)
                if (zelda_out_.call) zelda_call_wait_ = st::zelda::PhantomAdapter::kWant;
                else if (!zelda_out_.active || zelda_out_.stay || zelda_out_.steering == 1 || zelda_out_.steering == 3) zelda_call_wait_ = 0;
                if (zelda_call_wait_ > 0 && st::zelda::PhantomAdapter::order_call(mem, zelda_out_.call)) zelda_call_wait_ = 0;
                else if (zelda_call_wait_ > 0) zelda_call_wait_--;
                // (the D-pad with her key held is hers, until it is let go: no menu opens, and nobody walks by it)
                zelda_dpad_ = (zelda_dpad_ | (zi.key && zelda_out_.active && !(held & ntr::KeySelect) ? pad_dpad : 0u)) & pad_dpad;
                if (zelda_dpad_ & ntr::KeyUp) pad_up_down = false;
                held &= ~zelda_dpad_, pressed &= ~zelda_dpad_, pad_dpad &= ~zelda_dpad_;
            }
            zelda_can_stay_ = zi.on && !item && !flute_active && st::zelda::PhantomAdapter::can_stay(mem);
            st::zelda::settle(st::zelda::steer());
            st::freecam::set_shift(st::zelda::steer().view_x, st::zelda::steer().view_z);
            zelda_here_ = zelda_out_.active;
            zelda_stands = zelda_out_.link_stands;
            if (zelda_out_.toast) s_.say(zelda_out_.toast);
            ntr::pad::zelda_hud.store(zelda_out_.active ? 1 + zelda_out_.steering : 0);
            if (zelda_stands) {
                constexpr uint32_t kHers = ntr::KeyA | ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight;
                held &= ~kHers, pressed &= ~kHers;
            }
            if (st::pad_debug() && zelda_out_.steering != last_zelda_steering_)
                std::fprintf(stderr, "pad: zelda steering %d (view %s, frame %llu)\n", zelda_out_.steering,
                             zelda_out_.viewed ? "hers" : "Link's", (unsigned long long)f);
            last_zelda_steering_ = zelda_out_.steering;
        }
        if (phantom_out_.takes_dpad) pad_up_down = false;  // (D-pad Up with LT held: she stays)
        const int wide_extra = s_.wide_extra.load();
        const int wide_layer = s_.wide_layer.load();
        const int bot_extra = wide_layer != 0 ? wide_extra : 0;
        const bool flute = pointer_.shown() && flute_active;
        float stick_x = live ? float((overlay_input ? 0 : s_.pointer_stick_x.load())) / 1000.0f : 0.0f;
        float stick_y = live ? float((overlay_input ? 0 : s_.pointer_stick_y.load())) / 1000.0f : 0.0f;
        if (phantom_out_.takes_camera) vraw_.rx = vraw_.ry = 0.0f;  // (the right stick chooses an eye)
        // A scene's "Skip" (scene_skip.hpp): Start brings it up, Start again taps it.
        ntr::SceneSkip::Out skip;
        {
            std::vector<ntr::ObjRect> objs;
            uint32_t skip_seq = 0;
            if (cutscene)
                objs = ntr::skip_objs([&](int layer, std::vector<ntr::ObjRect>& o) { st::touch_objs(layer, o, skip_seq); });
            skip = scene_skip_.step(cutscene, objs, held, pressed);
            held &= ~skip.keys, pressed &= ~skip.keys;
        }
        // The selector for a conversation's choices (choice_select.hpp): with a controller or the keyboard, Up / Down (the D-pad or
        // the stick) highlight an answer and A chooses it - the game sees a tap on it. In a conversation or a
        // cutscene, the answers on the touch screen and the question shown too (another text box). Its keys are neither the
        // pointer's nor the game's meanwhile; the pointer stays for the rest (B, the right stick). In a cutscene or an
        // event, where the pointer stays away, A also turns a message's page (a tap on it: Button actions keep A from
        // the game). A finger or the mouse on the touch screen still comes first.
        {
            std::vector<ntr::ChoiceBox> answers;
            std::vector<ntr::ShopWare> wares;
            ntr::ChoiceBox page;
            bool turn_page = false;
            // (the save's question is no conversation: Link counts as free under it. Told by its boxes)
            const bool conversation = dialogue || cutscene;
            question_ = false;
            // (what Link got, held up: a box of no conversation, which A and B close - held_message)
            ntr::HeldMessage hm;
            hm.message = message_box, hm.link_free = link_free, hm.conversation = conversation;
            hm.other_screen = game_bar || bar_opening || flute_active || item || st::menus::ui_back_arrow(touch_mode);
            const bool got_item = ntr::held_message(hm);
            if (buttons_on && s_.choice_select.load() && !flute_active &&
                (conversation || game_over || (!train && !item && !map_open()))) {
                // (the answers: their own boxes - bubbles - or lines of one box beside the question's)
                std::vector<st::TextBox> top, bottom, bottom_lines;
                st::text_boxes(0, top);
                st::text_boxes(1, bottom);
                st::text_lines(1, bottom_lines);
                std::vector<ntr::ChoiceBox> boxes, lines;
                for (const st::TextBox& b : bottom) boxes.push_back({b.x0, b.y0, b.x1, b.y1});
                for (const st::TextBox& b : bottom_lines) lines.push_back({b.x0, b.y0, b.x1, b.y1});
                answers = ntr::find_answers(boxes, lines, int(top.size()), true);
                if (!conversation) {
                    question_ = ntr::answers_a_message(boxes, answers);
                    if (!question_) answers.clear();
                }
                // (answers up on the train: the lever's buttons are the selector's Up / Down, not the lever's)
                if (train_on && !answers.empty()) {
                    uint32_t keys = 0;
                    if (train_buttons & ntr::kVbGearUp) keys |= ntr::KeyUp;
                    if (train_buttons & ntr::kVbGearDown) keys |= ntr::KeyDown;
                    held |= keys, pressed |= keys & ~train_choice_keys_;
                    train_choice_keys_ = keys;
                    train_buttons &= ~(ntr::kVbGearUp | ntr::kVbGearDown);
                } else {
                    train_choice_keys_ = 0;
                }
                // (A turns the page only with no pointer up: the pointer brought up by the right stick taps where
                // it is - a shop's wares, a map - and its A is its own)
                if ((cutscene || dialogue || got_item) && (!bottom.empty() || !top.empty()) && !pointer_.shown())
                    page = ntr::message_box(boxes), turn_page = true;
                if (st::pad_debug() && (conversation || question_)) log_choices(boxes, lines, answers, f);
            } else {
                last_choice_boxes_ = last_choice_lines_ = last_choice_answers_ = 0;
                train_choice_keys_ = 0;
            }
            if (buttons_on && s_.choice_select.load() && answers.empty()) wares = shop_wares(f);
            else shop_reset();  // (not watched now: nothing seen before counts when it is again)
            if (!wares.empty()) turn_page = false;
            if (turn_page && got_item) held = ntr::held_message_keys(held), pressed = ntr::held_message_keys(pressed);
            // (erasing a file, or copying over one, starts on "No")
            const bool last_first = !answers.empty() && st::dialogue::may_lose_a_file() &&
                                    st::game_mode_file_select([this](uint32_t a) { return rt_->peek32(a); });
            choice_ = choice_sel_.step(answers, held, pressed, stick_x, stick_y, turn_page ? &page : nullptr, last_first,
                                        !pointer_.shown());
            held &= ~choice_.keys, pressed &= ~choice_.keys;
            // The shop's selector (shop_select.hpp, st_shop.hpp).
            shop_ = shop_sel_.step(choice_.active ? std::vector<ntr::ShopWare>{} : wares, held, pressed, stick_x, stick_y);
            held &= ~shop_.keys, pressed &= ~shop_.keys;
            if (shop_.active != last_shop_ && st::pad_debug())
                std::fprintf(stderr, "pad: shop selector %s (%d wares, frame %llu)\n", shop_.active ? "on" : "off",
                             shop_sel_.count(), (unsigned long long)f);
            last_shop_ = shop_.active;
            if (choice_.active || shop_.active) stick_x = stick_y = 0.0f, vraw_.lx = vraw_.ly = 0.0f;
        }
        // Push blocks (st_block.hpp, #310): with a controller or the keyboard, while Link holds a block (its arrows are up on the touch
        // screen), the stick or the D-pad taps the arrow that way - a square at a time - and B or A lets go by a tap
        // on free ground beside him (the DS's own B would leave him holding on, unable to walk). Its keys and the
        // stick are its own meanwhile; Select + D-pad still opens the game's screens.
        {
            st::block::Hold::Out bo;
            st::block::Hold::In bi;
            if (!buttons_on) {
                block_.reset();
            } else if (!link_free || cutscene || train || dialogue || talking || item || aiming || flute_active ||
                       choice_.active || shop_.active || pointer_.shown()) {
                bi.paused = true;  // (Link is not the player's while the block slides: its keys stay its own)
                bo = block_.frame(bi);
            } else {
                std::vector<ntr::ObjRect> objs;
                uint32_t oseq = 0;
                st::touch_objs(1, objs, oseq);
                int lx = 0, ly = 0;
                bi.objs = &objs, bi.link = st::link_on_screen(lx, ly), bi.lx = float(lx), bi.ly = float(ly);
                // (the way: the stick, else the D-pad - the controller's or the keys')
                bi.sx = live && s_.stick_on.load() ? float(s_.stick_x.load()) / 1000.0f : 0.0f;
                bi.sy = live && s_.stick_on.load() ? float(s_.stick_y.load()) / 1000.0f : 0.0f;
                if (std::hypot(bi.sx, bi.sy) <= 0.3f) {
                    bi.sx = float(((held & ntr::KeyRight) ? 1 : 0) - ((held & ntr::KeyLeft) ? 1 : 0));
                    bi.sy = float(((held & ntr::KeyDown) ? 1 : 0) - ((held & ntr::KeyUp) ? 1 : 0));
                }
                bi.a = (pressed & ntr::KeyA) != 0, bi.b = (pressed & ntr::KeyB) != 0;
                bi.select = (held & ntr::KeySelect) != 0, bi.busy = seq_busy;
                bo = block_.frame(bi);
            }
            if (bo.active) {
                uint32_t mine = ntr::KeyA | ntr::KeyB;
                if (!(held & ntr::KeySelect)) mine |= ntr::Pointer::kDpad;
                held &= ~mine, pressed &= ~mine;
                stick_x = stick_y = 0.0f, vraw_.lx = vraw_.ly = 0.0f;
                if (bo.touch) seq_.tap(int(std::lround(bo.x)), int(std::lround(bo.y)), bo.frames);
            }
            if (bo.active != last_block_ && st::pad_debug())
                std::fprintf(stderr, "pad: block hold %s (frame %llu)\n", bo.active ? "on" : "off",
                             (unsigned long long)f);
            if (bo.touch && st::pad_debug())
                std::fprintf(stderr, "pad: block %s: tap %.0f,%.0f (frame %llu)\n", bo.letting_go ? "let go" : "move",
                             bo.x, bo.y, (unsigned long long)f);
            last_block_ = bo.active;
        }
        // A two-ringed door's ring (st_door.hpp): while Link holds one, B or A, or the stick held away from it, lets go by a tap on
        // the floor behind him, the DS's only way. Not while Zelda is steered: those are hers then.
        {
            const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
            st::door::Hold::In di;
            st::prompt::Ring at;
            std::vector<ntr::ObjRect> objs;
            std::vector<st::door::Box> avoid;
            di.held = buttons_on && link_free && !cutscene && !train && st::prompt::held_ring(peek, at);
            if (di.held) {
                di.link = !zelda_stands && !zelda_up && !(live && s_.zelda_key.load()) && !script_zelda_ && !dialogue && !talking && !item &&
                          !aiming && !flute_active && !choice_.active && !shop_.active && !pointer_.shown() && !question_ && !overlay_input;
                int lx = 0, ly = 0;
                di.place = st::link_on_screen(lx, ly) && st::link_facing(di.fx, di.fy), di.lx = float(lx), di.ly = float(ly);
                di.sx = live && s_.stick_on.load() ? float(s_.stick_x.load()) / 1000.0f : 0.0f;
                di.sy = live && s_.stick_on.load() ? float(s_.stick_y.load()) / 1000.0f : 0.0f;
                if (std::hypot(di.sx, di.sy) <= 0.3f) {
                    di.sx = float(((held & ntr::KeyRight) ? 1 : 0) - ((held & ntr::KeyLeft) ? 1 : 0));
                    di.sy = float(((held & ntr::KeyDown) ? 1 : 0) - ((held & ntr::KeyUp) ? 1 : 0));
                }
                di.a = (pressed & ntr::KeyA) != 0, di.b = (pressed & ntr::KeyB) != 0, di.busy = seq_busy;
                uint32_t oseq = 0;
                st::touch_objs(1, objs, oseq);
                if (st::prompt::Matrices cam; st::prompt::aim_camera().get(peek, cam) || st::prompt::camera().get(peek, cam)) {
                    // (the way to the door: to the ring. Link's own heading follows the stick, though he stays as he is)
                    float x0, y0, x1, y1;
                    if (st::prompt::project(cam, at.lx, at.ly, at.lz, x0, y0) && st::prompt::project(cam, at.x, at.ly, at.z, x1, y1))
                        if (const float d = std::hypot(x1 - x0, y1 - y0); d > 1) di.fx = (x1 - x0) / d, di.fy = (y1 - y0) / d;
                    const auto keep_off = [&](float x, float y, float z, float high, float half) {
                        float bx, by, tx, ty;
                        if (st::prompt::project(cam, x, y, z, bx, by) && st::prompt::project(cam, x, y + high, z, tx, ty))
                            avoid.push_back({bx - half, std::min(ty, by) - 4, bx + half, std::max(ty, by) + 14});
                    };
                    const auto q = [&](uint32_t a) { return float(int32_t(peek(a))) / 4096.0f; };
                    if (const uint32_t z = peek(st::zelda::kLand + 0x328); s_.zelda_ok.load() && in_ram(z))
                        keep_off(q(z), q(z + 4), q(z + 8), 2.4f, 18.0f);
                    st::prompt::Here here;
                    std::vector<st::prompt::Foe> foes;
                    if (st::prompt::foes(peek, st::prompt::release(), here, foes))
                        for (const st::prompt::Foe& e : foes) keep_off(e.x, e.y, e.z, 1.5f, 16.0f);
                }
                di.objs = &objs, di.avoid = &avoid;
            }
            const st::door::Hold::Out ring = ring_.frame(di);
            ring_hint_ = ring.hint, ring_x_ = di.lx, ring_y_ = di.ly;
            if (ring.active) held &= ~(ntr::KeyA | ntr::KeyB), pressed &= ~(ntr::KeyA | ntr::KeyB);
            if (ring.touch) {
                seq_.tap(int(std::lround(ring.x)), int(std::lround(ring.y)), st::door::Hold::kTap);
                if (st::pad_debug())
                    std::fprintf(stderr, "pad: door ring let go: tap %.0f,%.0f (frame %llu)\n", ring.x, ring.y, (unsigned long long)f);
            }
        }
        // Lock-on (st_lock.hpp): a controller's LT, pulled with no item out (then it is the item's quick action), on foot with
        // Button actions, and with Zelda not there (then it is her key). It stays while he takes an item out, and aims it.
        {
            const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
            const bool able = s_.lock_on.load() && pad_play && !zelda_here_ && !dialogue && !talking && !cutscene && !train &&
                              !flute_active && !overlay_input && st::ui_mode(peek) == 1 && !st::warp::joined_minigame(st::warp::current_course());
            lock_held_ = lock_lt_.step(script_lt_ ? 1.0f : vraw_.lt, able && link_free && !item);
            st::prompt::Matrices cam;
            // (with an item out Link's walk rests, and its camera with it: the aiming's own then)
            const bool have_cam = (lock_held_ || lock_.on()) && (st::prompt::camera().get(peek, cam) || st::prompt::aim_camera().get(peek, cam));
            const uint32_t was = lock_.actor();
            lock_.frame(peek, st::prompt::release(), have_cam ? &cam : nullptr, {lock_held_, able, float(bot_extra), item}, f);
            if (lock_.actor() != was && st::pad_debug()) std::fprintf(stderr, "pad: lock %08x (frame %llu)\n", lock_.actor(), (unsigned long long)f);
            const st::Locked to{lock_.angle(), lock_.distance(), !item};
            st::set_lock(lock_.on() ? &to : nullptr);
        }
        // The action prompt (st_prompt.hpp): with the setting on, where Link is the player's - not in a conversation,
        // a cutscene, on the train, aiming an item, or with a selector up - the label above what he would act on.
        {
            st::prompt::Shown shown;
            if (s_.action_prompt.load() && link_free && !cutscene && !train && !dialogue && !talking && !aiming &&
                !choice_.active && !shop_.active && !last_block_ && !ring_hint_) {
                const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
                if (st::prompt::Matrices cam; st::prompt::camera().get(peek, cam))
                    shown = prompt_chooser_.frame(peek, st::prompt::release(), cam,
                                                  float((overlay_input ? 0 : s_.pointer_stick_x.load())) / 1000.0f,
                                                  float((overlay_input ? 0 : s_.pointer_stick_y.load())) / 1000.0f, s_.pad_play.load());
                else
                    prompt_chooser_.reset();
            } else {
                prompt_chooser_.reset();
            }
            prompt_ = shown;
        }
        // The selector for the touch screen's menu bars (menu_select.hpp, st_menus.hpp): with a controller and Choices
        // with D-pad on, while the game's bar is open, on land or on the train, the D-pad moves a highlight between its
        // buttons, A taps the button, B taps the bar's close arrow (the stick moves nothing: the selector has the
        // buttons' own directions only). Link is not free while a bar is open (the game waits), so an open bar is
        // itself the leave to look. On land the right stick brings the pointer instead (on the train it is the
        // view's); MenuYield hands the bar back when the pointer is put away, on D-pad press, or when a bar opens. Off
        // in a cutscene, dialogue, shop, flute, with an item held ready or aiming, and during a touch sequence.
        // (the Virtual stylus setting, input_mode.hpp: may the right stick bring the pointer up on foot?)
        const ntr::VirtualStylusMode vstylus = ntr::virtual_stylus_mode(s_.virtual_stylus.load());
        const bool field_stylus = ntr::field_needs_stylus(pad_play, s_.choice_select.load());
        const bool field_summon = ntr::pointer_policy(ntr::InputMode::Field, vstylus, field_stylus).allow_summon;
        bool menu_put_away = false;  // (the pointer goes this frame: the selector has the bar)
        // The free camera (the Free camera setting, st_freecam.hpp): on foot, in plain play, the right stick turns the
        // camera round Link instead of bringing up the pointer. The USA release's hooks: off on the Europe ones.
        bool free_cam_steer = false;
        {
            const bool enabled = (s_.free_cam.load() || script_cam_) && !s_.europe;
            const bool on = enabled && !train && !flute_active && !cutscene && st::freecam::play_camera() != 0 &&
                            (link_free || st::freecam::following());  // (a caught boomerang has a mode of its own)
            free_cam_steer = on && !dialogue && !talking && link_free && !aiming;
            if (script_cam_ && f % 60 == 0 && st::pad_debug())
                std::fprintf(stderr, "camera: %s, turned %.0f, height %.2f, weight %.2f, steer %d (frame %llu)\n",
                             st::warp::where_text().c_str(), double(st::freecam::state().yaw()) * 57.29578,
                             double(st::freecam::state().height()), double(st::freecam::state().weight()),
                             int(free_cam_steer), (unsigned long long)f);
            st::freecam::set_enabled(enabled);
            st::freecam::state().frame(enabled, on, free_cam_steer, vraw_.rx, vraw_.ry, 0, dialogue || cutscene,
                                       st::freecam::limits_for(st::warp::course_name(st::warp::current_course()),
                                                               st::warp::current_map()));
            // (3D between the game's pictures: a quick turn by the player is no camera cut)
            const ntr::freecam::FreeCam& turned = st::freecam::state();
            if (turned.yaw() != cam_yaw_was_ || turned.height() != cam_height_was_) rt_->camera_by_hand();
            cam_yaw_was_ = turned.yaw(), cam_height_was_ = turned.height();
        }
        bool menu_bar = false;       // (a bar is open that the selector may play)
        {
            const bool look = buttons_on && s_.choice_select.load();
            // (Zelda's icons; the train lever's side; a block's arrows)
            const bool debug = st::pad_debug();
            const bool fb_on = ntr::pad::flute_buttons.load() && s_.flute_buttons_ok.load();
            st::set_touch_objs((look && debug) || s_.zelda_ok.load() || train_on || (buttons_on && link_free) || cutscene || st::menus::ui_shop_page(touch_mode) || (single_hints_ && s_.single_now.load()) || (fb_on && flute_active));
            const bool lr_ready = link_free && !train && (held & (ntr::KeyL | ntr::KeyR));
            const bool can = look && (link_free || game_bar) && !cutscene && !dialogue && !item && !lr_ready && !aiming &&
                             !seq_busy && !shop_.active && !flute_active;
            ntr::MenuMatch match;
            if (can) match = bar;
            menu_bar = match.panel != nullptr;
            const uint32_t seq = uint32_t(f);  // (read from the game this frame: always the newest)
            if (look && debug) {  // (the log: the bar found, and the sprites of every screen)
                std::vector<ntr::ObjRect> objs;
                uint32_t oseq = 0;
                st::touch_objs(1, objs, oseq);
                log_menu(objs, oseq, match, f);
            }
            ntr::MenuYield::In yi;
            if (live && field_summon && !train && !free_cam_steer)  // (on the train the right stick is the view's; on foot the free camera's)
                yi.right_x = float((right_rests ? 0 : s_.right_x.load())) / 1000.0f, yi.right_y = float((right_rests ? 0 : s_.right_y.load())) / 1000.0f;
            yi.pointer_up = pointer_.shown() && pointer_.summoned(), yi.looking = can, yi.bar = match.panel != nullptr;
            yi.select = (held & ntr::KeySelect) != 0;
            yi.held = ntr::MenuSelect::buttons_held(held, held_buttons), yi.pressed = pressed;
            const ntr::MenuYield::Out yo = menu_yield_.step(yi);
            held &= ~yo.keys, pressed &= ~yo.keys;
            menu_put_away = yo.put_away;
            if (yo.put_away && debug)
                std::fprintf(stderr, "pad: menu takes the bar from the pointer (%s) (frame %llu)\n",
                             yo.opened ? "a bar opened" : "D-pad", (unsigned long long)f);
            ntr::MenuSelect::In mi;
            mi.wanted = can && !yo.yield;
            if (mi.wanted && match.panel) mi.match = &match;
            mi.seq = seq;
            if (mi.wanted != last_menu_wanted_ && debug)
                std::fprintf(stderr, "pad: menu look %s (look %d free %d cutscene %d dialogue %d item %d aim %d seq %d "
                             "yield %d) (frame %llu)\n", mi.wanted ? "on" : "off", int(look), int(link_free),
                             int(cutscene), int(dialogue), int(item), int(aiming), int(seq_busy), int(yo.yield),
                             (unsigned long long)f);
            last_menu_wanted_ = mi.wanted;
            mi.held = ntr::MenuSelect::buttons_held(held, held_buttons), mi.pressed = pressed;
            mi.select = (held & ntr::KeySelect) != 0;
            mi.touching = touching;
            if (live) {
                mi.mouse_valid = s_.aim_mouse_valid.load();
                mi.mouse_x = float(s_.aim_mouse_x.load()) / 16.0f;
                mi.mouse_y = float(s_.aim_mouse_y.load()) / 16.0f;
                if (touch_hud_moved()) {  // (a button moved out for widescreen: where the game has it)
                    std::lock_guard<std::mutex> lock(s_.hud_mutex);
                    mi.mouse_x = ntr::unmove_hud_exact(mi.mouse_x, mi.mouse_y, s_.hud.data(), s_.hud_count);
                }
                mi.mouse_click = s_.aim_mouse_l.load();
            }
            menu_ = menu_sel_.step(mi);
            held &= ~menu_.keys, pressed &= ~menu_.keys;
            held &= ~ntr::MenuSelect::stick_keys(menu_.active, mi.select);  // (the stick's directions: not the game's)
            // (the debug log: the highlighted button and each tap, so a scripted run can check them)
            const int focus = menu_sel_.panel() ? menu_sel_.focus() : -1;
            const bool tap = menu_.touch && !last_menu_touch_;
            if (debug && (focus != last_menu_focus_ || tap)) {
                const std::string at = tap ? " tap " + std::to_string(menu_.x) + "," + std::to_string(menu_.y) : "";
                std::fprintf(stderr, "pad: menu focus %d%s (frame %llu)\n", focus, at.c_str(), (unsigned long long)f);
            }
            last_menu_focus_ = focus, last_menu_touch_ = menu_.touch;
        }
        constexpr uint32_t kLeftRight = ntr::KeyLeft | ntr::KeyRight;
        ntr::Pointer::Input pin;
        // Scenes are the choice selector's (Choices with D-pad on): no pointer in a cutscene or a conversation, nor in
        // the moments around them where Link still cannot move (between two pages, a conversation's last words, the
        // frames before he is free again). It comes up by itself only once Link has been held a moment with no
        // scene (a game screen: the menu, the map, the Collection), or at once with an item out, or the right stick.
        const bool scene = (cutscene || dialogue || talking) && (cutscene || s_.choice_select.load());
        // (A menu bar is the selector's: the pointer comes only when the right stick brings it, and not in the moments the
        // bar slides in or away.)
        scene_quiet_ = scene || link_free || menu_bar || bar_opening ? 0 : std::min(scene_quiet_ + 1, kSceneSettle);
        // After a scene it waits for the player: hidden until the D-pad or the stick is pushed (a scene the checks
        // above do not know - the train pulling out of a station - is played on with no pointer in the way). Not with a
        // new message on the touch screen: that waits for a tap (an item handed over in a conversation, as Russell's
        // sword: Link holds it up, in no talk state), and A must close it with no stick pushed first, as after a chest.
        // (the conversation's own last box still fading is not a new one: it has to have gone first)
        if (scene) scene_box_ = true;
        else if (!message_box) scene_box_ = false;
        if (scene && s_.choice_select.load()) scene_wait_ = true;
        else if ((pressed & ntr::Pointer::kDpad) || std::hypot(stick_x, stick_y) > 0.5f || link_free || item || (message_box && !scene_box_))
            scene_wait_ = false;
        else if (st::menus::ui_shop_page(touch_mode))
            scene_wait_ = false;  // (a shop's page of things to tap: at once, the talk brought it up)
        else if ((pressed & ntr::KeyB) && st::menus::ui_back_arrow(touch_mode))
            scene_wait_ = false;  // (B is the back arrow's: a controller leaves a screen with no stick pushed first)
        // (Through a door the pointer stays away, a stick held or not, until he is the player's again there.)
        const uint32_t exits = st::warp::exits_asked();
        const bool door = door_.step(exits != door_asked_, link_free, train || st::menus::ui_back_arrow(touch_mode));
        door_asked_ = exits;
        if (door) scene_quiet_ = 0;
        const bool settled = !s_.choice_select.load() || (scene_quiet_ >= kSceneSettle && !scene_wait_);
        // What the player is doing, and whether the pointer may come up for it (input_mode.hpp, the Virtual stylus setting).
        const auto mode_peek = [this](uint32_t a) { return rt_->peek32(a); };
        ntr::InputModeSignals msig;
        msig.main_menu = st::game_mode_title(mode_peek) || st::game_mode_file_select(mode_peek);
        msig.main_menu |= game_over && !choice_.active;  // (its questions are the choice selector's)
        msig.overlay_menu = s_.adventure_open.load();  // (the quick wheel too)
        msig.save_screen = save_flow_.active();
        msig.cutscene = cutscene;
        msig.spirit_flute = flute_active;
        msig.shop = shop_.active;
        msig.dialogue = scene || choice_.active;
        msig.menu_bar = menu_bar || menu_.active;  // (an open bar is the selector's)
        msig.map_chart = map_open();
        msig.vehicle = train_driving;
        msig.link_free = link_free;
        msig.at_block = block_.active();
        msig.item_aiming = aiming;
        msig.item_unmapped = item && !aiming;
        ntr::PointerGate gate;
        gate.pointer_on = pointer_on, gate.scene = scene || door, gate.settled = settled, gate.live = live;
        gate.right_stick_taken = aiming || train;
        gate.field_needs_stylus = field_stylus;
        const ntr::PointerWant want = ntr::keyboard_want(ntr::pointer_want(msig, gate, vstylus), pointer_on, buttons_on, vstylus,
                                                         st::menus::ui_back_arrow(touch_mode) || train_map,  // (the Rail Map while driving: 3)
                                                         st::menus::ui_collection(touch_mode) || plates);
        pin.needed = want.needed, pin.can_summon = want.can_summon && (!door || msig.main_menu), pin.back_only = want.back_only;
        pin.unseen = st::game_mode_title(mode_peek);  // (not over the opening film: A there is its tap with no pointer drawn)
        // (Link's stick puts a pointer brought up on demand away)
        pin.walks = link_free && !cutscene && !train && !flute_active && !block_.active();
        if (st::menus::ui_shop_page(touch_mode)) {
            std::vector<ntr::ObjRect> objs;
            uint32_t oseq = 0;
            st::touch_objs(1, objs, oseq);
            st::menus::shop_page_exit(touch_mode, objs, pin.back_x, pin.back_y);  // (else the back arrow)
        }
        const ntr::InputMode input_mode = ntr::classify_input_mode(msig);
        if (input_mode != last_input_mode_ && st::pad_debug())
            std::fprintf(stderr, "pad: mode %s -> %s (virtual stylus %s, needed %d, summon %d, frame %llu)\n",
                         ntr::input_mode_name(last_input_mode_), ntr::input_mode_name(input_mode),
                         ntr::virtual_stylus_mode_name(vstylus), int(want.needed), int(want.can_summon),
                         (unsigned long long)f);
        last_input_mode_ = input_mode;
        {  // (the system's mouse cursor, hidden while playing: whether the mouse has to point at something)
            const bool points = (field_stylus && !s_.rom_patched) || mode == 2 || dialogue || (aiming && aim_.mouse_unmarked());
            s_.cursor_not_needed = ntr::cursor_not_needed(input_mode, (aiming && !aim_.mouse_unmarked()) || s_.cannon_active.load(), points);
            s_.cursor_ms = SDL_GetTicks();
        }
        if (menu_put_away) pin.can_summon = false;  // (the menu selector took the bar: the pointer goes)
        pin.held = flute ? held & ~kLeftRight : held, pin.pressed = pressed;
        if (!pointer_on && pin.needed && !pointer_.visible(false)) pin.held &= ~ntr::KeyA, pin.pressed &= ~ntr::KeyA;  // (no touch before it is seen)
        // (driving, B and the right stick are the train's; on its rail map B is the back arrow and the stick the pointer's)
        pin.item = item || (pad_play && train_driving), pin.wide_extra = bot_extra;
        if (!flute) pin.stick_x = stick_x, pin.stick_y = stick_y;
        if (live && !train_driving && !free_cam_steer) pin.right_x = float((right_rests ? 0 : s_.right_x.load())) / 1000.0f, pin.right_y = float((right_rests ? 0 : s_.right_y.load())) / 1000.0f;
        pointer_.set_speed(s_.pointer_speed.load());
        // The Rail Map with buttons (st_rail_route.hpp): the D-pad goes from station to station, A draws the route there.
        // The stick still moves the pointer freely, and A anywhere else is its touch. With no controller (the keys, the
        // phone's own pad) the pointer comes up at the first direction, whose stick then goes a station a push, and
        // it leaves again at a touch. (The Controls setting Touch: no buttons, as for the pointer.) A tap on a station,
        // by finger or mouse, draws the route there too, whatever the setting.
        if (train_map && s_.rail_ok.load() && !scene && !bar_press_.active()) {
            if (touching && !seq_busy) rail_pointer_ = false;
            std::vector<ntr::ObjRect> objs;
            uint32_t oseq = 0;
            st::touch_objs(1, objs, oseq);
            const st::rail::Map rails = st::rail::read([this](uint32_t a) { return rt_->peek32(a); });
            st::rail::Picker::Input ri;
            ri.held = pin.held, ri.pressed = pin.pressed, ri.x = pointer_.x(), ri.y = pointer_.y(), ri.objs = &objs;
            ri.up = pointer_on || rail_pointer_;
            ri.touch = touching && !seq_busy, ri.touch_x = float(tx), ri.touch_y = float(ty);
            const float push = std::hypot(stick_x, stick_y);
            // (a stick pushed may also read as the D-pad: with a controller it moves the pointer, not to a station)
            if (push > ntr::Pointer::kDead) ri.pressed &= ~ntr::Pointer::kDpad;
            if (mode == 2) {
                ri.held = ri.pressed = 0;
            } else if (!pointer_on) {
                if (push > 0.6f && !rail_push_) {
                    ri.pressed |= std::abs(stick_x) > std::abs(stick_y) ? (stick_x < 0 ? ntr::KeyLeft : ntr::KeyRight)
                                                                        : (stick_y < 0 ? ntr::KeyUp : ntr::KeyDown);
                    rail_push_ = true;
                }
                if (push < 0.3f) rail_push_ = false;
                pin.stick_x = pin.stick_y = 0.0f;
            }
            if (!pin.needed && !rail_pointer_) ri.pressed &= ntr::Pointer::kDpad;  // (no pointer yet: A and B are not its)
            const bool by_dpad = (ri.pressed & ntr::Pointer::kDpad) != 0;
            const st::rail::Picker::Out ro = rail_picker_.step(rails, ri, seq_);
            if (by_dpad && ro.move) rail_pointer_ = true;
            if (rail_pointer_) pin.needed = true;
            if (ro.move && (pointer_on || rail_pointer_)) pointer_.jump(ro.x, ro.y);
            else if (ro.move) pointer_.place(ro.x, ro.y);  // (a controller that wakes later finds it there)
            pin.held &= ~ro.keys, pin.pressed &= ~ro.keys, held &= ~ro.keys, pressed &= ~ro.keys;
            if (ro.log && st::pad_debug())
                std::fprintf(stderr, "pad: rail map: %s %s (frame %llu)\n", ro.log, ro.scene ? ro.scene : "",
                             (unsigned long long)f);
        } else {
            rail_picker_.reset();
            rail_pointer_ = rail_push_ = false;
        }
        const bool was_pointing = pointer_.shown();
        st::actions::Pointer::Touch pt = pointer_.step(pin);
        const bool pointing = pointer_.shown();
        if (pin.back_only && !pin.item) held &= ~ntr::KeyB, pressed &= ~ntr::KeyB;  // (B is the back arrow's, with no pointer)
        // (B put the pointer away: that B is not also the sword's)
        if (was_pointing && !pointing && (pressed & ntr::KeyB)) held &= ~ntr::KeyB, pressed &= ~ntr::KeyB;
        if (pointing != was_pointing && st::pad_debug())
            std::fprintf(stderr, "pad: pointer %s%s (frame %llu)\n", pointing ? "on" : "off",
                         pointer_.summoned() ? " (right stick)" : "", (unsigned long long)f);
        if ((screen_b || screen_map) && touch_mode > 1) {  // (for a player's log: input_mode.hpp)
            ntr::ScreenPress sp;
            sp.b = screen_b, sp.map = screen_map, sp.screen = int(touch_mode), sp.link_free = link_free;
            sp.pad = s_.pad_connected.load(), sp.pointer = pointing, sp.controls = mode, sp.stylus = int(vstylus), sp.finger = touching;
            sp.tap = !touching && ((pt.on && pt.is_ds));
            sp.x = pt.x, sp.y = pt.y;
            std::fprintf(stderr, "%s (frame %llu)\n", ntr::screen_press_line(sp).c_str(), (unsigned long long)f);
        }
        const bool flute_text_up = dialogue || words_up;
        s_.flute_text_box.store(flute_text_up);
        const bool flute_buttons_on = ntr::pad::flute_buttons.load() && s_.flute_buttons_ok.load();
        const bool flute_buttons_play = flute_buttons_on && flute_active && !flute_text_up;
        // With Flute buttons on, D-pad Left/Right play pipes 0 and 2 instead of sliding (the left stick still slides).
        const uint32_t flute_held = flute_buttons_play ? (held & ~uint32_t(ntr::KeyLeft | ntr::KeyRight)) : held;
        const st::actions::Pointer::Touch ft = flute ? flute_.step(flute_held, stick_x, touching || pt.on) : st::actions::Pointer::Touch{};
        // (another touch as the flute's rests: the pen goes up in between, or the game takes it for one long slide)
        // (and B's back arrow is off the screen while the pipes are held: it is tapped once it is back)
        const bool back = flute && pt.on && pt.x == st::actions::Pointer::kBackX && pt.y == st::actions::Pointer::kBackY;
        if (flute_lift_ > 0) flute_lift_--;
        if (ft.on) flute_gap_ = 2, flute_back_ = 0;
        else if (back && flute_lift_ > 0) {  // (a button's note, or a song playing by itself, holds the pipes too: B ends it)
            flute_back_ = 40, blow_wait_ = pipe_wait_ = true;
            blow_tap_.reset(), pipe_tap_.reset(), flute_.stop_song();
            touching = false, pt.on = false;
        } else if (flute_gap_ > 0) {
            if (back) flute_back_ = 40;
            flute_gap_--, touching = false, pt.on = false;
        } else if (flute_back_ > 0) {
            if (!flute || touching) flute_back_ = 0;
            else if (--flute_back_ < 4) touching = true, tx = st::actions::Pointer::kBackX, ty = st::actions::Pointer::kBackY;
        }
        // (also before the stick has woken the pointer; R3 blows anywhere: the main loop)
        // With Flute buttons on, X (top face) plays pipe 4 instead of blowing; L and R still blow.
        const uint32_t blow_mask = flute_buttons_play ? uint32_t(ntr::KeyL | ntr::KeyR) : uint32_t(ntr::KeyL | ntr::KeyR | ntr::KeyX);
        if (flute_active && ((held | pressed) & blow_mask)) blow = true;
        if (!flute_active) {
            blow_tap_.reset(), blow_wait_ = true, blow_note_ = false;
            st::set_flute_breath(st::Breath::None);
        } else {
            // On the flute a blow button is the game's own breath, not a sound in the microphone, which is heard some
            // frames late and still for some after. A button held since before the flute was out (RB of the quick wheel)
            // blows once it is pressed again.
            const bool on = blow || blow_sample;
            if (!on) blow_wait_ = false;
            const int note = blow_tap_.step(on && !blow_wait_ ? 0 : -1);  // (a tap: its whole note)
            blow_note_ = note >= 0;
            st::set_flute_breath(note < 0 ? st::Breath::None : on ? st::Breath::Held : st::Breath::Tail);
            blow = blow_sample = false;
        }
        st::set_pad_active(pad_play && !pointing);
        st::set_pad_play(pad_play);
        st::set_train_speed(s_.train_speed.load());
        s_.pointer_shown = pointer_.visible(pointer_on) || aiming;
        if (ft.on && !touching) touching = true, tx = ft.x, ty = ft.y;
        if (choice_.touch && !touching) touching = true, tx = choice_.x, ty = choice_.y;  // (DS pixels already)
        if (skip.touch && !touching) touching = true, tx = skip.x, ty = skip.y;           // (a scene's "Skip")
        if (shop_.touch && !touching) touching = true, tx = shop_.x, ty = shop_.y;        // (the game's own pixels)
        if (menu_.touch && !touching) touching = true, tx = menu_.x, ty = menu_.y;        // (DS pixels already)
        bool aim_touch = false;  // (the touch is the aiming's: Link may still walk, if the item lets him)
        if (aim.touch.on && !touching) touching = aim_touch = true, tx = aim.touch.x, ty = aim.touch.y;
        else if (!aiming && aim_dip_ > 0 && !touching)
            // (an aiming gap inside the dip window: the pen stays down at its last point, so the game
            // does not end the stroke the aiming kept; the release comes when the window runs out)
            touching = aim_touch = true, tx = aim_hold_x_, ty = aim_hold_y_;
        if (aim.blow) blow_sample = true;
        if (pt.on && !touching) {
            int px = pt.x;
            if (!pt.is_ds && touch_hud_moved()) {  // (a moved HUD button: where the game has it)
                std::lock_guard<std::mutex> lock(s_.hud_mutex);
                px = ntr::unmove_hud_x(pt.x, pt.y, s_.hud.data(), s_.hud_count);
            }
            int py = pt.y;
            // (on the train, the cannon's reticle on the view: kept off the edges where a held touch turns the view,
            // along the line from Link toward it - vehicle_input.hpp; a HUD button moved out for widescreen is still
            // touched where the game has it)
            if (train_on && !pt.is_ds && px == pt.x) {
                int lx = 128, ly = 120;
                st::link_on_screen(lx, ly);
                const int sx = px, sy = py;
                ntr::edge_safe_touch(float(lx), float(ly), float(sx), float(sy), px, py);
                if ((px != sx || py != sy) && st::pad_debug() && (pressed & ntr::KeyA))
                    std::fprintf(stderr, "pad: train reticle %d,%d -> touch %d,%d (frame %llu)\n", sx, sy, px, py,
                                 (unsigned long long)f);
            }
            touching = true, tx = std::clamp(px, 0, 255), ty = py;
        }
        if (train_on && !train_driving) {
            if (seq_.busy() && !bar_press_.active() && !errand_.active() && !rail_picker_.playing()) seq_.cancel();  // (no driving gesture plays into a map)
            cannon_aim_.reset();
        }
        // (not driving, if only for a frame: no crosshair, and the mouse is the stylus)
        if (!train_driving) cannon_shown_ = false, s_.cannon_active = false;
        // (a rabbit's field: no train controls there, a touch anywhere throws the net - the direction keys and A too)
        const bool rabbit = train_driving && st::ui_mode([this](uint32_t a) { return rt_->peek32(a); }) == st::menus::kUiRabbit;
        s_.rabbit_field = rabbit;
        if (!rabbit) net_hint_ = false;
        if (train_driving) {
            train_gone_ = 0;
            vraw_.buttons |= train_buttons;
            if (rabbit) {
                vraw_.buttons = (vraw_.buttons & ntr::kVbFire) | (s_.aim_key_a.load() ? ntr::kVbFire : 0u);
                if (std::hypot(vraw_.rx, vraw_.ry) > std::hypot(vraw_.lx, vraw_.ly)) vraw_.lx = vraw_.rx, vraw_.ly = vraw_.ry;
                vraw_.rx = vraw_.ry = vraw_.lt = vraw_.rt = 0, vraw_.throttle = -1, vraw_.mouse_right = false;
            }
            if (!vraw_.mouse_right) vraw_.mouse_dx = vraw_.mouse_dy = 0;  // (the mouse turns the view only with its right button)
            vraw_.mouse_look_hold = true;
            vraw_.touch_down = touching;
            if (live) s_.vtouch.take(vraw_);  // (the touch zones: latched edges, the rail, the buttons)
            int lx = 128, ly = 120;
            st::link_on_screen(lx, ly);
            ntr::CannonRaw craw;
            craw.active = true;
            craw.show_idle = pointer_on;
            craw.mouse_valid = live && s_.cannon_mouse_valid.load();
            craw.mouse_x = float(s_.aim_mouse_x.load()) / 16.0f;
            craw.mouse_y = float(s_.aim_mouse_y.load()) / 16.0f;
            craw.mouse_left = live && s_.cannon_mouse_l.load();
            if (rabbit) craw.kb_dx = float(s_.aim_key_x.load()), craw.kb_dy = float(s_.aim_key_y.load());
            if (craw.kb_dx != 0.0f || craw.kb_dy != 0.0f) vraw_.buttons &= ~ntr::kVbLook;  // (W, A, S, D aiming there: not the view as well)
            craw.origin_x = float(lx), craw.origin_y = float(ly);
            craw.ahead_x = 128.0f, craw.ahead_y = 80.0f;
            craw.wide_extra = bot_extra;
            craw.aim_speed = s_.aim_speed.load();
            // (a shot is never a press of the lever, the cord, the switch, Route or Menu; the rabbit's field has none)
            const bool switch_up = !train_switch_known_ || train_switch_shown_;
            if (s_.cannon_assist.load()) {
                const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
                cannon_targets_.clear();
                if (st::prompt::Matrices cam; st::prompt::camera().get(peek, cam))
                    st::prompt::cannon_targets(peek, cam, bot_extra, cannon_targets_);
                craw.targets = &cannon_targets_;
            }
            const ntr::CannonOut cout = ntr::cannon_frame(cannon_aim_, craw, vraw_, [&](int x, int y) {
                return !rabbit && st::train::control_at(x, y, train_.options().left_handed, switch_up);
            });
            cannon_shown_ = cout.shown, cannon_on_target_ = cout.on_target, cannon_x_ = cout.x, cannon_y_ = cout.y;
            s_.cannon_controls = (train_.options().left_handed ? 1 : 0) |
                                 (switch_up ? 2 : 0);
            s_.cannon_active = cout.active;
            s_.pointer_shown = pointer_.visible(pointer_on) || aiming || cannon_shown_;
            if (st::pad_debug() && cout.fire_pressed)
                std::fprintf(stderr, "pad: train fires at cannon aim %.0f,%.0f -> tap %.0f,%.0f (src %d, frame %llu)\n",
                             double(cout.x), double(cout.y), double(vraw_.aim_x), double(vraw_.aim_y), int(cout.source),
                             (unsigned long long)f);
            if (st::pad_debug() && (vraw_.touch_pressed || vraw_.throttle >= 0 || vraw_.aim_valid))
                std::fprintf(stderr, "pad: train touch take pressed %x held %x throttle %d aim %d (frame %llu)\n",
                             vraw_.touch_pressed, vraw_.touch_buttons, vraw_.throttle, int(vraw_.aim_valid),
                             (unsigned long long)f);
            const ntr::VehicleIntent in = vehicle_.blend(vraw_, 1.0f / 60.0f);
            if (in.boost) held |= ntr::KeyL;  // (the existing L/R speed preset; gated on Button actions in st_pad.cpp)
            const st::train::Readback rb =
                st::train::read(st::train::release_addresses(), [this](uint32_t a) { return rt_->peek32(a); });
            const int opts = s_.train.load();
            train_.options().reverse_detent = (opts & 2) != 0;
            train_.options().queued_switches = (opts & 4) != 0;
            {  // the save's handedness, from the drawn lever (st_train.hpp): kept until a clear frame says otherwise
                std::vector<ntr::ObjRect> objs; uint32_t oseq = 0;
                st::touch_objs(1, objs, oseq);
                if (const int side = st::train::controls_side(objs)) {
                    const bool left = side < 0;
                    if (left != train_.options().left_handed && st::pad_debug())
                        std::fprintf(stderr, "pad: train controls %s (frame %llu)\n", left ? "left" : "right", (unsigned long long)f);
                    train_.options().left_handed = left;
                }
                // (the names beside the controls go with them; a frame or two without its sprites is nothing)
                if (rabbit) train_lever_frames_ = 0;
                else if (st::train::lever_shown(objs, train_.options().left_handed)) train_lever_frames_ = 4;
                else if (train_lever_frames_ > 0) train_lever_frames_--;
                net_hint_ = rabbit && st::train::rabbit_clock_shown(objs);
            }
            ntr::TouchPoint look;
            train_.step(in, rb, seq_, look);
            if (look.on && !touching) touching = true, tx = look.x, ty = look.y;
            if ((rb.valid != train_readback_ || !on_train_ || f % 60 == 0) && st::pad_debug()) {
                const st::train::Addresses& ta = st::train::release_addresses();
                const uint32_t tobj = ta.train_ptr ? rt_->peek32(ta.train_ptr) : 0, ctrl = tobj + ta.ctrl_offset;
                std::fprintf(stderr, "pad: train read back %s (frame %llu; train %08x, +0C %08x, gear %d, target %d)\n",
                             rb.valid ? "on" : "off", (unsigned long long)f, tobj,
                             ta.train_ptr ? rt_->peek32(ctrl + 0x0C) : 0u, rb.gear, train_.target());
            }
            train_readback_ = rb.valid;
            train_switch_known_ = rb.valid, train_switch_shown_ = rb.switch_shown;
            train_hud_ = train_.hud();
            s_.train_hud_gear = train_hud_.gear, s_.train_hud_target = train_hud_.target_gear;
            s_.train_hud_queued = train_hud_.queued_switch, s_.train_hud_armed = train_hud_.reverse_armed;
            on_train_ = true;
        } else if (on_train_ && !train_on && ++train_gone_ > 30) {
            // Off the train for good (a one-frame flicker, a map or a conversation keeps gear and queue).
            train_.reset();
            cannon_aim_.reset();
            vehicle_.reset();
            seq_.cancel();
            on_train_ = train_readback_ = false;
            train_gone_ = 0;
        }
        st::set_flute_auto_duet(ntr::pad::flute_auto_duet.load());
        st::set_flute_auto_blow(ntr::pad::flute_auto_blow.load());
        st::duet_frame();
        const int req_song = ntr::pad::flute_song.exchange(-1);
        if (req_song >= 0) pending_song_.queue(req_song);
        st::set_flute_pen(!flute_active || !touching ? st::Pen::Up : ft.on ? st::Pen::Stick : st::Pen::Touch);
        const int pipe_pressed = s_.pipe_pressed.exchange(-1);
        if (flute_active) {
            if (const int play = pending_song_.poll(true); play >= 0) flute_.start_song(play);
            int key = live && !touching ? s_.flute_pipe.load() : -1;
            if (key < 0 && live && !touching) key = pipe_pressed;  // (a tap already over)
            if (s_.flute_pipe.load() < 0) pipe_wait_ = false;  // (let go, not only while the pen is down)
            const int gated = duet_gate_.step(pipe_wait_ ? -1 : key, flute_buttons_on && st::in_duet());
            const int pipe = pipe_tap_.step(gated);
            if (touching) {
                pipe_tap_.reset();
                flute_.stop_song();
                st::set_flute_override(-1, false);
            } else {
                auto pr = flute_.step_pipe(pipe);
                // (a blow button with no touch on the flute, as when it has just been taken out: the game hears a breath only
                // while it is held, so the pipe under the mouth is played as a pipe key's)
                if (blow_note_ && !pr.blow && !flute_.song_playing()) pr = {st::flute_pipe(), true};
                if (pr.blow) flute_lift_ = 30;
                st::set_flute_override(pr.pipe, pr.blow);
            }
        } else {
            pending_song_.poll(false);
            st::set_flute_override(-1, false);
            st::clear_duet_override();
            flute_.reset(), pipe_tap_.reset(), duet_gate_.reset(), pipe_wait_ = true;
        }
        // The analog stick (st_stick.hpp: the game's code reads it this frame); a finger on the touch screen comes first.
        // The hooks get it with the buttons, its direction among them (st::set_buttons, as Phantom Hourglass's
        // padhooks): the D-pad's moves decide from a direction held whether Link moves at all, the stick then the
        // exact way and speed. Without Button actions (a patched ROM: the patch's own code reads the game's D-pad)
        // the game gets that direction itself.
        if (live && !overlay_input && s_.stick_on.load() && (!touching || aim_touch) && !pointing && !choice_.active && !shop_.active &&
            !aim.suppress_move && !zelda_stands && !last_block_) {
            const float sx = float(s_.stick_x.load()) / 1000.0f, sy = float(s_.stick_y.load()) / 1000.0f;
            st::set_stick(sx, sy);
            if (!pad_play) held |= st::stick_dpad(sx, sy);
        } else {
            st::set_stick(0.0f, 0.0f);
        }
        if (st::pad_debug()) {  // (what keeps a stick pushed from Link)
            const char* by = std::hypot(vraw_.lx, vraw_.ly) < 0.3f ? "" : !live ? "script" : overlay_input ? "overlay" : !s_.stick_on.load() ? "setting"
                             : touching && !aim_touch ? "touch" : pointing ? "pointer" : choice_.active ? "choice" : shop_.active ? "shop"
                             : aim.suppress_move ? "aim" : zelda_stands ? "Zelda" : last_block_ ? "block" : st::stick_waits() ? "A" : "nothing";
            if (by != last_stick_by_) std::fprintf(stderr, "pad: stick kept by: %s (Link free %d, frame %llu)\n", *by ? by : "(at rest)", int(link_free), (unsigned long long)f);
            last_stick_by_ = by;
        }
        // The hooks get the player's buttons, then the game what Layout leaves it. (Aiming: A and B are the item's,
        // not Link's.)
        // A controller's D-pad is for menus: it does not walk Link, nor work the train (Select's screens still take it).
        if ((link_free || train_mode == ntr::VehicleMode::Train) && !pointing && !choice_.active && !shop_.active && !flute_active &&
            !(held & ntr::KeySelect))
            held &= ~pad_dpad, pressed &= ~pad_dpad;
        constexpr uint32_t kItemKeys = ntr::KeyA | ntr::KeyB;
        st::set_buttons(aiming ? held & ~kItemKeys : held, aiming ? pressed & ~kItemKeys : pressed);
        if (pad_play) play_.step(held, pressed);
        else play_.reset();
        // (the pointer up: the game does not also see its buttons - Button actions' Layout already takes them away)
        if (pointing && !pad_play) held &= ~ntr::Pointer::kKeys, pressed &= ~ntr::Pointer::kKeys;
        if (s_.shot_request.exchange(false)) {
            std::error_code ec;
            fs::create_directories(s_.shot_dir, ec);
            shot((s_.shot_dir / ("shot-" + std::to_string(SDL_GetTicks()) + ".png")).string());
        }
        if (continue_ && f == 2) continue_ = false, start_load(kResumeSlot);
        if (start_slot_ && f == 2) {
            const int slot = start_slot_;
            start_slot_ = 0;
            start_load(slot);
        }
        if (const int slot = s_.state_save.exchange(0)) start_save(slot);
        autosave_step(frame);
        if (const int slot = s_.state_load.exchange(0)) start_load(slot);
        if (const int want = s_.dev_state_req.exchange(0)) {
            if (want == 1) start_save(kDevSlot);
            else start_load_dev();
        }
        {
            fs::path test;
            {
                std::lock_guard<std::mutex> lock(s_.test_state_mutex);
                if (!load_slot_) test.swap(s_.test_state_load);
            }
            if (!test.empty()) start_load_test(test);
        }
        // (developer: where Link is, for the debug overlay; dev_menu.hpp)
        ntr::game::dev_tools()->frame([this](uint32_t a) { return rt_->peek32(a); });
        if (auto* br = s_.boss_rush.load(std::memory_order_relaxed); br && br->is_active()) {
            br->set_host_paused(s_.debug_hold.load() || ntr::pad::menu_hold.load() ||
                                s_.br_ui_blocks.load(std::memory_order_relaxed));
            br->tick_frame();
        }
        if (!s_.dizziness.load())
            st::no_dizziness([this](uint32_t a) { return rt_->peek32(a); }, [this](uint32_t a, uint32_t v) { return rt_->poke32(a, v); });
        if (blow != last_blow_ && st::pad_debug()) std::fprintf(stderr, "pad: blow %s\n", blow ? "on" : "off");
        last_blow_ = blow;
        if (shout != last_shout_ && st::pad_debug()) std::fprintf(stderr, "pad: shout %s\n", shout ? "on" : "off");
        last_shout_ = shout;
        ntr::set_mic_blow(blow);
        ntr::set_mic_sample(blow_sample);
        ntr::set_mic_shout(shout);  // (a shout comes first: the engine plays nothing else with it)
        bool menu_open_now = false;
        {
            std::lock_guard<std::mutex> lock(s_.view_mutex);
            menu_open_now = s_.menu_open;
        }
        const uint32_t open_key = pressed & ~showcase_hold_back_.mask() & (ntr::KeyStart | ntr::KeySelect);
        // The quick wheel (quick_wheel.hpp): on foot, a controller's own D-pad Right held a moment or F on the keyboard opens it
        // (a finger held on the game's own button, below, too); Left / Right tapped take the item before or after without it
        // (the D-pad quick-cycle setting). Never the stick or the keys that walk, nor where the D-pad is a selector's. The
        // USA release only (its addresses). It opens after this frame's input, and the game waits meanwhile (wheel_run()).
        // Nor in a mini-game (st_warp.hpp), while the game itself has no Menu button up: looked at as one of them is asked for.
        const bool minigame_scene = st::warp::minigame(st::warp::current_course());
        if (minigame_scene && (open_key || pad_up_down || adv_key_down || (pad_dpad & ~wheel_last_dpad_) ||
                               (live && s_.wheel_key.load() && !wheel_last_key_) ||
                               (touching && !wheel_last_touch_ && st::menus::on_menu_button(tx, ty, left_handed))))
            minigame_menu_up_ = menu_button_up(left_handed);
        const bool minigame = minigame_scene && !minigame_menu_up_;
        // A song stone asked for its song sings it again and again, Link held in a talk without words, until a tap - and the
        // game has its Menu button up meanwhile: the flute is taken out there. So the menu and the quick wheel open there too,
        // and B steps back. (The button is looked at as one of them is asked for.)
        const bool listening = listen_frames_ > 20 && !cutscene && !seq_busy && !game_bar &&
                               (open_key || pad_up_down || adv_key_down || (overlay_pressed & ntr::KeyB) || (pad_dpad & ~wheel_last_dpad_) || dpad_hold_.pending() ||
                                (live && s_.wheel_key.load() && !wheel_last_key_)) &&
                               menu_button_up(left_handed);
        if (flute_buttons_on) {
            const bool stone_listen = listen_frames_ > 20 && !cutscene && !seq_busy && !game_bar;
            const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
            st::prompt::Matrices cam;
            const bool have_cam = st::prompt::camera().get(peek, cam);
            stone_tracker_.update(stone_listen, flute_active, rt_->peek32(st::kSceneState), false, peek,
                                  have_cam ? &cam : nullptr);
        } else {
            stone_tracker_.reset();
        }
        bool wheel_open = false, wheel_tapped = false;
        ntr::DpadHold::Out dpad_did;
        {
            wheel_last_dpad_ = pad_dpad;
            const bool key = live && s_.wheel_key.load(), key_down = key && !wheel_last_key_;
            wheel_last_key_ = key;
            wheel_free_ = pad_play && gl_ && !s_.europe && !save_flow_.active() && !errand_.active() &&
                          !(overlay_held & ntr::KeySelect) && ((walking && !talking) || listening) && !minigame && !pointing && !seq_busy && !words_up &&
                          !question_ && !st::zelda::items_wait(zelda_out_) && !choice_.active && !menu_.active && !shop_.active && !last_block_;
            // (as the two buttons stand on the touch screen: Left the menu, Right the items; Up the map, Down the travel page)
            dpad_did = dpad_hold_.step(pad_dpad, wheel_free_);
            const int wheel_step = s_.wheel_cycle_step.exchange(0);
            const int item_slot = s_.item_equip_slot.exchange(-1);
            if (wheel_free_ && key_down) wheel_open = true;
            else if (dpad_did.wheel) wheel_open = wheel_tapped = true;  // (it stays up)
            else if (dpad_did.cycle && s_.quick_cycle.load()) quick_cycle(dpad_did.cycle);
            else if (wheel_free_ && item_slot >= 0) equip_item_slot(item_slot);
            else if (wheel_free_ && wheel_step != 0) quick_cycle(wheel_step);
        }
        // The Save question (save_flow.hpp), then the game's own Save, answered and closed for the player (BarErrand).
        if (errand_.active()) {
            ntr::BarErrand::In ein;
            std::vector<ntr::ChoiceBox> answers;
            bool message_box = false;
            in_boxes(answers, message_box);
            ein.seq_busy = seq_.busy();
            ein.answers = answers.size() == 2;
            if (ein.answers) ein.yes_x = int(answers[0].cx()), ein.yes_y = int(answers[0].cy());
            ein.message = message_box, ein.saved = save_flow_.save_seen();
            const auto kind = errand_.kind();
            const ntr::BarErrand::Out eout = errand_.step(ein);
            if (eout.did == ntr::BarErrand::Did::Tap) seq_.tap(eout.x, eout.y, 3), seq_.wait(6);
            if (eout.did == ntr::BarErrand::Did::Finished && kind == ntr::BarErrand::Kind::Save) save_observed_ = true;
            if (eout.did == ntr::BarErrand::Did::Lost) errand_lost_ = kind == ntr::BarErrand::Kind::Save;
            if (eout.did != ntr::BarErrand::Did::Nothing)
                std::fprintf(stderr, "%s: %s (frame %llu)\n", kind == ntr::BarErrand::Kind::Save ? "save" : "potion",
                             eout.did == ntr::BarErrand::Did::Tap ? "tapped" : eout.did == ntr::BarErrand::Did::Lost ? "the game did not ask" : "done",
                             (unsigned long long)f);
        }
        if (save_flow_.active() || save_flow_.toast_visible()) {
            const bool was_dialog = save_flow_.dialog_open();
            ntr::SaveFlow::In sfin;
            sfin.pressed = overlay_pressed;
            const float side = std::fabs(overlay_raw.lx) > 0.5f ? overlay_raw.lx : 0.0f;  // (the stick chooses, too)
            if (side != 0.0f && !save_stick_was_) sfin.pressed |= side < 0 ? ntr::KeyLeft : ntr::KeyRight;
            save_stick_was_ = side != 0.0f;
            sfin.cancel = ntr::pad::overlay_back.exchange(false);
            sfin.seq_busy = seq_.busy() || errand_.active();
            sfin.save_observed = save_observed_.exchange(false);
            sfin.failed = std::exchange(errand_lost_, false);
            if (was_dialog && live && s_.adventure_tap.exchange(false)) {
                int dw = 0, dh = 0;
                SDL_GetWindowSizeInPixels(window_, &dw, &dh);
                sfin.tap = true;
                sfin.tap_choice = ntr::save_dialog_hit_test(dw, dh, s_.adventure_tap_x.load(), s_.adventure_tap_y.load());
            }
            const ntr::SaveFlow::Out sfout = save_flow_.step(sfin);
            if (sfout.start_seq) {
                save_observed_ = false;
                seq_.cancel();
                bar_press_.ask(seq_, st::menus::kSave, save_open_from_bar_, s_.left_handed.load());
                errand_.start(ntr::BarErrand::Kind::Save);
                save_open_from_bar_ = false;
            }
            if (sfout.cancel_seq) seq_.cancel(), errand_.cancel();
            if (sfout.quit) std::fprintf(stderr, "menu: quit\n"), s_.quit_asked = true;
            if (sfout.finished || sfout.failed) std::fprintf(stderr, "save: %s (frame %llu)\n", save_flow_.toast_text(), (unsigned long long)f);
            if (was_dialog && !save_flow_.dialog_open()) {  // (closed: what is still down is not the game's)
                s_.save_dialog = false;
                ntr::pad::overlay_open = false;
                showcase_hold_back_.add(overlay_held), showcase_touch_eaten_ = true;
            }
        }
        // As in Phantom Hourglass, only while the player controls Link or drives the train: over a message (a song's too,
        // which is no conversation), the maps or the save's question, the touches it makes on the Menu bar would land there.
        // (The game holds Link while its own Menu bar is up, too: there it may open, and those touches go straight to the bar.)
        s_.adventure_usable = s_.adventure_menu.load() && !s_.europe && gl_;  // (no gl_: it would open unseen)
        const bool showcase_asked = s_.adventure_usable.load() && !menu_open_now && open_key != 0 &&
                                    !s_.adventure_open.load();
        const bool showcase_quiet = !cutscene && !words_up && (!talking || listening) && !flute_active && !item && !seq_busy &&
                                    !shop_.active && !question_ && !map_open() && !minigame;
        travel_.set_now({train, !cutscene && !words_up && !talking && !flute_active && !item && !shop_.active && !question_ && !map_open() &&
                                    !save_flow_.active() && !menu_open_now,
                         st::warp::current_course(), have_last_ && game_white(last_), game_bar || bar_opening, map_open()});
        const bool showcase_bar = showcase_asked && showcase_quiet && !train && !link_free && bar.panel == &st::menus::land_panel();
        // (a controller's D-pad Left held too - Up and Down on foot its Map and Travel tabs -, on the train and with Button
        // actions off its Up, as Left and Right set the points there: not where it moves
        // something on the screen - a held block, too - nor Select's screens; and V on the keyboard)
        const bool pad_menu = train || !pad_play ? pad_up_down && !zelda_up : dpad_did.menu || (dpad_did.map && !zelda_up) || dpad_did.travel;
        const bool showcase_up = s_.adventure_usable.load() && !menu_open_now && !s_.adventure_open.load() && showcase_quiet && (train || link_free || listening) &&
                                 (adv_key_down || (pad_menu && !(held & ntr::KeySelect) && (train || !pointing) && !choice_.active &&
                                                  !menu_.active && !last_block_));
        const bool showcase_want = (showcase_asked && showcase_quiet && (train || link_free || listening || showcase_bar)) || showcase_up;
        if (listening && !showcase_want && !wheel_open && pad_play) {
            if (overlay_pressed & ntr::KeyB) {  // (a tap anywhere: away from the stone)
                seq_.tap(kW / 2, kH / 2, 3);
                pressed &= ~uint32_t(ntr::KeyB), held &= ~uint32_t(ntr::KeyB);
            } else if (open_key & ntr::KeyStart) {  // (the Adventure menu off: the game's own bar)
                const ntr::TouchPoint at = st::menus::menu_button(left_handed);
                seq_.tap(at.x, at.y, 3);
            }
        }
        if (showcase_bar || (showcase_want && game_bar)) showcase_from_bar_ = true;  // (the train's bar up, too)
        if (showcase_asked && !showcase_want)  // (why not: the log)
            std::fprintf(stderr, "showcase: not now (free %d train %d cutscene %d dialogue %d talking %d flute %d item %d "
                         "seq %d shop %d map %d) (frame %llu)\n", int(link_free), int(train), int(cutscene),
                         int(dialogue), int(talking), int(flute_active), int(item), int(seq_busy), int(shop_.active),
                         int(map_open()), (unsigned long long)f);
        const st::showcase::Tab showcase_open_tab =
            (open_key & ntr::KeySelect) ? st::showcase::Tab::Collection
            : open_key == 0 && dpad_did.map ? st::showcase::Tab::Map
            : open_key == 0 && dpad_did.travel ? st::showcase::Tab::Travel
                                               : showcase_last_tab_;
        if (showcase_want) {
            const uint32_t keys = ntr::KeyStart | ntr::KeySelect | (pad_menu ? pad_dpad : 0u);
            pressed &= ~keys, held &= ~keys;
            play_.reset();  // (Button actions saw the Select going down: let go, it would open the game's Collection)
        }
        // (the key that closed the panel, still down: the game does not see it until it is let go, or its own
        // Start menu would open as the panel closes)
        showcase_hold_back_.step(held, pressed);
        if (showcase_hold_back_.mask() & ntr::KeySelect) play_.reset();  // (nor its Select, let go, the game's Collection)
        if (travelling) held = 0, pressed = 0, seq_.cancel();  // (nor a gesture queued meanwhile, later)
        rt_->set_buttons(held, pressed);
        if (seq_busy) touching = seq_touch.on, tx = seq_touch.x, ty = seq_touch.y;  // (whatever came after)
        // As in Phantom Hourglass: a touch begun on the land Menu bar's Collection opens the adventure menu instead
        // (on its Collection), and the game does not see that touch (nor a touch still down as the menu closed) until
        // it is let go. The bar and its Collection are the game's own (st_menus.hpp), for either hand.
        bool bar_open = false, button_open = false;
        // In rooms with 3D on both screens the wide picture is one screen's each frame, in turn, and the other's is cut
        // to 4:3, the Menu button's part beside it with it: a touch begun there waits for the frame that shows it whole.
        if (touching && !wheel_last_touch_ && !seq_busy && menu_touch_waits_ < 2 && gl_ && have_last_ &&
            last_.wide_extra > 0 && last_.wide_layer != 1 && st::menus::on_menu_button(tx, ty, left_handed)) {
            ++menu_touch_waits_;
            touching = false;
        } else {
            menu_touch_waits_ = 0;
        }
        {
            // A touch held on the game's Menu button opens the quick wheel (the game has no button for the items alone);
            // let go sooner it is that button's tap: the adventure menu, or the game's own.
            const bool begun = touching && !wheel_last_touch_ && !seq_busy;
            wheel_last_touch_ = touching;
            const bool on = begun && wheel_free_ && st::menus::on_menu_button(tx, ty, left_handed) && menu_button_up(left_handed);
            if (on) wheel_touch_x_ = tx, wheel_touch_y_ = ty;
            const ntr::QuickWheelHold::Out held_on = wheel_hold_.step(touching && !seq_busy, on);
            if (held_on == ntr::QuickWheelHold::Out::Tap) {
                if (s_.adventure_usable.load() && !menu_open_now && !showcase_want) button_open = true;
                else seq_.tap(wheel_touch_x_, wheel_touch_y_, 3);
            }
            if (held_on == ntr::QuickWheelHold::Out::Open && wheel_free_) wheel_open = wheel_tapped = true;
            if (held_on == ntr::QuickWheelHold::Out::Eat || held_on == ntr::QuickWheelHold::Out::Open) touching = false;
        }
        {
            const bool begun = touching && !showcase_last_touch_;
            showcase_last_touch_ = touching;
            if (begun && !seq_busy && s_.adventure_usable.load() && !menu_open_now && !cutscene &&
                !words_up && !flute_active && !train && !s_.adventure_open.load() &&
                st::menus::on_collection(bar, tx, ty)) {
                bar_open = true;
                showcase_from_bar_ = true;
            }
            // ...and one begun on the Menu button opens it on the tab it was last on.
            if (begun && !showcase_want && !bar_open && showcase_quiet && s_.adventure_usable.load() && !menu_open_now &&
                (train || link_free) && !s_.adventure_open.load() &&
                st::menus::on_menu_button(tx, ty, left_handed) && menu_button_up(left_handed))
                button_open = true;
            // (nor one begun with the button that opens it: on the Menu button, the game's bar would slide in as it closes)
            if (bar_open || button_open || (showcase_want && begun)) showcase_touch_eaten_ = true;
            if (seq_busy) showcase_touch_eaten_ = false;  // (the panel's own taps on the game's screen)
            if (showcase_touch_eaten_) {
                if (touching) touching = false;
                else showcase_touch_eaten_ = false;
            }
        }
        if (touching)
            rt_->touch(std::clamp(tx, 0, kW - 1), std::clamp(ty, 0, kH - 1));
        else
            rt_->release_touch();

        // Benchmark (--unpaced --exit-after-frames N, e.g. with --continue): the time from frame 120 (the resume
        // state has loaded) to the last frame, in the log.
        record_now_ = recorder_.wants(f);
        if (exit_after_ && f == 120) bench_start_ns_ = SDL_GetTicksNS();
        if (exit_after_ && f >= exit_after_ && bench_start_ns_ && f > 120) {
            const double s = double(SDL_GetTicksNS() - bench_start_ns_) / 1e9;
            SDL_Log("bench: %llu frames in %.3f s = %.1f fps", (unsigned long long)(f - 120), s, double(f - 120) / s);
        }
        if (quit || (exit_after_ && f >= exit_after_)) return false;
        if (s_.restart.load() == 1) return false;  // (the dev sandbox: the game stops, to start again on another save)
        if (s_.paused.load() && resume_ && !s_.resume_done.load()) {
            // Android, going to the background (where the app may be killed): first the resume state, a frame or
            // two more of the game (not drawn, without input), then the wait below.
            if (!save_slot_) start_save(kResumeSlot);
            if (save_slot_ == kResumeSlot || ntr::is_autosave(save_slot_)) {  // (an autosave under way: after it)
                pace();
                return !s_.quit.load();
            }
        }
        if (s_.paused.load()) {  // (Android: the window's surface goes in the background)
            if (gl_) {
                swap_due_ = false;
                ntr::second::release();  // (Java may take its window away while the game waits: it does not wait for us)
                gl_->release();
            }
            while (s_.paused.load() && !s_.quit.load()) SDL_Delay(50);
            retake_window();
        }
        if ((showcase_want || bar_open || button_open) && have_last_)
            showcase_run(bar_open ? st::showcase::Tab::Collection : showcase_open_tab, train);
        else if (wheel_open)
            wheel_run(wheel_tapped);
        pace();
        return !s_.quit.load();
    }

    // The quick wheel's slots: only what Link has.
    void wheel_slots(const st::showcase::Inventory& inv, bool flute) {
        namespace adv = st::showcase;
        quick_wheel_slots_.clear();
        const auto add = [this](int id, bool potion, int bottle, int count, bool equipped, const char* name) {
            ntr::QuickWheelSlot s;
            s.id = id, s.is_potion = potion, s.potion_slot = bottle, s.count = count, s.equipped = equipped, s.name = name;
            quick_wheel_slots_.push_back(s);
        };
        for (const int it : adv::kItemSlots)
            if (inv.has_item(it)) add(it, false, -1, it == adv::kBow ? inv.arrows : it == adv::kBombs ? inv.bombs : -1, inv.equipped == it, adv::item_name(it));
        for (int b = 0; b < 2; b++)
            if (const int kind = inv.potions[size_t(b)]; kind > 0) add(kind, true, b, -1, false, adv::potion_name(kind));
        if (flute && inv.has_flute()) add(adv::kFluteSlot, false, -1, -1, false, "Spirit Flute");
    }

    // An item in hand from the quick wheel, as the adventure menu does it.
    void wheel_equip(const st::showcase::Inventory& inv, int item) {
        namespace adv = st::showcase;
        if (item < 0 || item == inv.equipped) return;
        int n = 0;
        const auto w = adv::equip_writes(inv, item, n);
        for (int i = 0; i < n; i++) rt_->poke32(w[size_t(i)].address, w[size_t(i)].value);
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        if (n) {  // (its picture on the HUD too)
            int icons = 0;
            const auto ic = adv::icon_writes(peek, item, st::addresses().ui_counters, st::addresses().ui_items_vtable, icons);
            for (int i = 0; i < icons; i++) rt_->poke32(ic[size_t(i)].address, ic[size_t(i)].value);
        }
        if (n) std::fprintf(stderr, "quick wheel: %s in hand (frame %llu)\n", adv::item_name(item), (unsigned long long)frames_);
    }

    // The Spirit Flute out, nothing played: its button on the game's Menu bar. (A song asked for earlier is not waiting.)
    void take_flute(bool from_bar) {
        pending_song_.cancel();
        bar_press_.ask(seq_, int(st::menus::kFlute), from_bar, s_.left_handed.load());
        std::fprintf(stderr, "menu: the Spirit Flute asked for (frame %llu)\n", (unsigned long long)frames_);
    }

    // D-pad Left / Right, tapped: the item before or after.
    void quick_cycle(int dir) {
        namespace adv = st::showcase;
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const adv::Inventory inv = adv::read(peek, st::addresses().misc_adv_manager);
        if (!inv.valid) return;
        wheel_slots(inv, false);  // (the flute is not for the hand)
        wheel_equip(inv, ntr::QuickWheel::quick_cycle(quick_wheel_slots_, inv.equipped, dir));
    }

    // Direct item key: puts that item in hand if owned and not already equipped.
    void equip_item_slot(int slot) {
        namespace adv = st::showcase;
        if (slot < 0 || slot >= int(adv::kItemSlots.size())) return;
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const adv::Inventory inv = adv::read(peek, st::addresses().misc_adv_manager);
        if (!inv.valid) return;
        wheel_slots(inv, false);  // (the flute and potions are not for item keys)
        wheel_equip(inv, ntr::QuickWheel::item_key_equip(quick_wheel_slots_, inv.equipped, adv::kItemSlots[size_t(slot)]));
    }

    // The quick wheel, open (quick_wheel.hpp): as the adventure menu, the game waits here, between frames, its last
    // picture drawn again with the wheel over it. `tapped`: opened by a finger.
    void wheel_run(bool tapped) {
        namespace adv = st::showcase;
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const adv::Inventory inv = adv::read(peek, st::addresses().misc_adv_manager);
        if (!inv.valid || !have_last_) return;
        wheel_slots(inv, true);
        quick_wheel_.open(quick_wheel_slots_, tapped);
        if (!quick_wheel_.is_open()) return;  // (nothing yet)
        const int count = int(quick_wheel_slots_.size());
        s_.adventure_open = true, s_.wheel_open = true;  // (clicks and fingers are taps)
        ntr::pad::overlay_open = true;
        s_.adventure_tap = false, s_.wheel_moved = false, ntr::pad::overlay_back = false;
        s_.pressed.exchange(0);
        constexpr uint32_t kWalk = ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight;
        const bool scripted = !script_.empty();
        uint32_t last = s_.held_buttons.load();
        wheel_input_.begin(last | kWalk);
        std::fprintf(stderr, "quick wheel: open, %d (frame %llu)\n", count, (unsigned long long)frames_);
        const auto busy = [this] {
            return s_.quit.load() || s_.paused.load() || s_.restart.load() || s_.state_save.load() || s_.state_load.load() ||
                   (gl_ && gl_->lost());  // (made again between two frames of the game)
        };
        const uint64_t began = SDL_GetTicks();
        ntr::QuickWheelOut out;
        for (uint32_t step = 1; quick_wheel_.is_open() && !busy(); step++) {
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(window_, &w, &h);
            const ntr::QuickWheelLayout layout = ntr::QuickWheelLayout::at(w, h, count);
            ntr::QuickWheelInput::Raw raw;
            if (scripted) {
                // (a scripted run, as the adventure menu's: a touch is a tap at the 640 x 360 canvas's pixel)
                const uint64_t vf = ++frames_;
                raw.ms = step * 16;
                for (const ScriptStep& st : script_) {
                    if (vf >= st.frame && vf < st.frame + st.frames) raw.held |= st.buttons;
                    if (st.frame != vf) continue;
                    if (st.tx >= 0) {
                        const adv::Fit fit = adv::fit(w, h);
                        raw.press = true, raw.x = float(fit.x) + float(st.tx) * fit.scale, raw.y = float(fit.y) + float(st.ty) * fit.scale;
                    }
                    if (!st.shot.empty()) wheel_shot_ = st.shot;
                    if (st.quit) s_.quit = true;
                }
                raw.dpad = (raw.held & kScriptPadDpad) >> 16, raw.held &= 0xFFFF;
                s_.pressed.exchange(0);
            } else {
                raw.ms = uint32_t(SDL_GetTicks() - began);
                raw.held = s_.held_buttons.load(), raw.pressed = s_.pressed.exchange(0), raw.dpad = s_.pad_dpad.load();
                raw.left_x = float(s_.pointer_stick_x.load()) / 1000.0f, raw.left_y = float(s_.pointer_stick_y.load()) / 1000.0f;
                raw.right_x = float(s_.right_x.load()) / 1000.0f, raw.right_y = float(s_.right_y.load()) / 1000.0f;
                raw.back = ntr::pad::overlay_back.exchange(false);
                if (s_.wheel_moved.exchange(false)) raw.moved = true, raw.x = float(s_.wheel_x.load()), raw.y = float(s_.wheel_y.load());
                if (s_.adventure_tap.exchange(false)) {
                    raw.moved = false, raw.press = true;
                    raw.x = float(s_.adventure_tap_x.load()), raw.y = float(s_.adventure_tap_y.load());
                }
            }
            raw.button = !scripted && s_.wheel_key.load();
            last = raw.held | raw.pressed;  // (a press can be seen before its button reads as held)
            out = quick_wheel_.step(wheel_input_.step(raw, layout, count), quick_wheel_slots_);
            if (!quick_wheel_.is_open()) break;
            draw(last_, false);
            SDL_Delay(scripted ? 16 : 1);
        }
        quick_wheel_.close();
        s_.adventure_open = false, s_.wheel_open = false;
        ntr::pad::overlay_open = false;
        s_.pressed.exchange(0);
        wheel_last_dpad_ = s_.pad_dpad.load(), wheel_last_key_ = s_.wheel_key.load();
        dpad_hold_.seen(scripted ? kWalk : wheel_last_dpad_);
        wheel_stick_rest_ = true;
        zelda_wait_ = last & (ntr::KeyA | ntr::KeyB | ntr::KeyY);
        showcase_hold_back_.set(last & ~kWalk);  // (what is held now is not the game's until let go; the keys that walk are)
        showcase_touch_eaten_ = true;         // (nor a touch still down)
        next_ = {}, perf_end_ = {};  // (the time open is not a slow frame)
        std::fprintf(stderr, "quick wheel: closed (frame %llu)\n", (unsigned long long)frames_);
        if (out.action == ntr::QuickWheelAction::Equip && out.item_id == adv::kFluteSlot) take_flute(false);
        else if (out.action == ntr::QuickWheelAction::Equip) wheel_equip(inv, out.item_id);
        if (out.action == ntr::QuickWheelAction::DrinkPotion) drink_potion(out.potion_slot, inv.hearts >= inv.max_hearts, false);
    }

    // Spirit Tracks's Adventure Menu Showcase / Collection panel (st_showcase.hpp): pauses between frames,
    // redraws the last picture with the 640x360 panel over it, handles Equip / PlaySong (via PendingSong) / Close.
    void showcase_run(st::showcase::Tab tab, bool on_train) {
        namespace sc = st::showcase;
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const uint32_t misc_ptr = st::addresses().misc_adv_manager;
        showcase_inv_ = sc::read(peek, misc_ptr, st::addresses().save_manager);
        if (!showcase_inv_.valid || !have_last_) {
            showcase_from_bar_ = false;
            return;
        }
        showcase_scene_.on_train = on_train;
        const int course = st::warp::current_course();
        showcase_scene_.place = on_train ? std::string("Spirit Train")
                                         : (course >= 0 ? std::string(st::warp::course_label(course)) : "");
        showcase_.set_travel(st::tower::inside(course) ? st::tower::travel_view(st::tower::lifts(peek), course, st::tower::rail_maps(peek)) : ntr::travel::view(travel_));
        showcase_.open(tab);
        s_.adventure_open = true;
        ntr::pad::overlay_open = true;
        s_.adventure_tap = false;
        ntr::pad::overlay_back = false;
        s_.pressed.exchange(0);
        uint32_t last_held = s_.held_buttons.load() | ntr::KeyStart | ntr::KeySelect;
        constexpr uint32_t kDirs = ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight;
        uint32_t opener = kDirs;
        const auto busy = [this] {
            return s_.quit.load() || s_.paused.load() || s_.restart.load() || s_.state_save.load() || s_.state_load.load() ||
                   (gl_ && gl_->lost());  // (made again between two frames of the game)
        };
        std::fprintf(stderr, "showcase: open on %s%s\n", sc::tab_name(tab), showcase_from_bar_ ? " (the Menu bar)" : "");
        int potion_slot = -1;  // (DrinkPotion: which)
        int destination = -1;  // (Travel: where)
        sc::Action done = sc::Action::None;
        // A scripted run: the script's steps go on while the menu is open, counted in the menu's own frames (frames_
        // goes on with them), so a test can turn the tabs, take shots and close it; the player's input is not read.
        const bool scripted = !script_.empty();
        while (!busy()) {
            sc::Menu::In in;
            uint32_t held = 0, script_pressed = 0;
            if (scripted) {
                const uint64_t f = ++frames_;
                bool quit = false;
                for (const ScriptStep& st : script_) {
                    if (st.frame == f) {
                        if (st.quit) quit = true;
                        if (!st.shot.empty()) shot(st.shot);
                        if (!st.wshot.empty()) window_shot_ = st.wshot;
                        if (st.tx >= 0) in.tap = true, in.tap_x = st.tx, in.tap_y = st.ty;  // (canvas pixels)
                    }
                    if (f >= st.frame && f < st.frame + st.frames) {
                        held |= st.buttons;
                        if (f == st.frame) script_pressed |= st.buttons;
                    }
                }
                if (quit) {
                    s_.quit = true;
                    break;
                }
            } else {
                held = s_.held_buttons.load();
            }
            const auto own = [](uint32_t& b) { b = (b & 0xFFFFu) | (b & kScriptPadDpad) >> 16; };
            own(held), own(script_pressed);
            in.pressed = (scripted ? script_pressed : s_.pressed.exchange(0)) | (held & ~last_held);
            last_held = held | in.pressed;  // (a press seen before its button reads as held is not a second one)
            if (const bool k = !scripted && s_.adventure_key.load(); k != last_adv_key_)  // (V again: closed)
                last_adv_key_ = k, in.pressed |= k ? uint32_t(ntr::KeyStart) : 0u;
            opener &= held;  // (what was down as it opened moves nothing until it is let go)
            in.held = held & ~opener, in.pressed &= ~opener;
            in.stick_x = float(s_.pointer_stick_x.load()) / 1000.0f;
            in.stick_y = float(s_.pointer_stick_y.load()) / 1000.0f;
            in.back = ntr::pad::overlay_back.exchange(false);
            if (s_.adventure_tap.exchange(false)) {
                int w = 0, h = 0;
                SDL_GetWindowSizeInPixels(window_, &w, &h);
                const sc::Fit f = sc::fit(w, h);
                in.tap = true;
                in.tap_x = f.to_canvas_x(s_.adventure_tap_x.load());
                in.tap_y = f.to_canvas_y(s_.adventure_tap_y.load());
            }
            const sc::Menu::Out out = showcase_.step(in, showcase_inv_);
            if (out.action == sc::Action::Equip) {
                int n = 0;
                const auto writes = sc::equip_writes(showcase_inv_, out.item, n);
                for (int i = 0; i < n; i++) rt_->poke32(writes[size_t(i)].address, writes[size_t(i)].value);
                if (n) {  // (its picture on the HUD too)
                    int icons = 0;
                    const auto icon = sc::icon_writes(peek, out.item, st::addresses().ui_counters,
                                                      st::addresses().ui_items_vtable, icons);
                    for (int i = 0; i < icons; i++) rt_->poke32(icon[size_t(i)].address, icon[size_t(i)].value);
                }
                if (n) std::fprintf(stderr, "showcase: equipped %s\n", sc::item_name(out.item));
                showcase_inv_ = sc::read(peek, misc_ptr, st::addresses().save_manager);
            } else if (out.action == sc::Action::PlaySong) {
                pending_song_.queue(out.song);
                std::fprintf(stderr, "showcase: queued flute song %d (%s)\n", out.song, sc::song_name(out.song));
                done = out.action, potion_slot = out.potion_slot;
                break;
            } else if (out.action != sc::Action::None) {
                done = out.action, potion_slot = out.potion_slot, destination = out.destination;
                break;
            }
            if (gl_) draw(last_, false);
            SDL_Delay(scripted ? 16 : gl_ ? 1 : 16);  // (a scripted run's menu frames at about the game's rate)
        }
        showcase_last_tab_ = showcase_.tab();
        wheel_last_dpad_ = s_.pad_dpad.load();
        dpad_hold_.seen(scripted ? kDirs : wheel_last_dpad_);  // (a direction still down does nothing more)
        zelda_wait_ = last_held & (ntr::KeyA | ntr::KeyB | ntr::KeyY);
        showcase_hold_back_.set(last_held & (ntr::KeyStart | ntr::KeySelect | ntr::KeyA | ntr::KeyB | ntr::KeyUp));
        showcase_.close();
        s_.adventure_open = false;
        ntr::pad::overlay_open = false;
        next_ = {}, perf_end_ = {};
        showcase_touch_eaten_ = true;  // (a touch still down is not the game's until let go)
        // As in Phantom Hourglass, the game's own screen asked for, by a touch sequence on its Menu bar (the
        // Menu button first unless the bar is up already: the panel was opened from it): Save, Map, Rail Map, or the
        // Spirit Flute in its item row, whose song the queued one then plays (PendingSong). Each is tapped where the
        // game has it, right- or left-handed (BarPress), on land and on the train; but the train's bar has no flute: there
        // the menu offers none.
        int button = -1;
        switch (done) {
            case sc::Action::OpenSave: ask_save(showcase_from_bar_); break;
            case sc::Action::AskQuit: ask_save(false, true); break;
            case sc::Action::DrinkPotion: drink_potion(potion_slot, showcase_inv_.hearts >= showcase_inv_.max_hearts, showcase_from_bar_); break;
            case sc::Action::Travel:
                if (const int scene = st::warp::current_course(); st::tower::inside(scene))
                    st::tower::go(st::tower::lifts([this](uint32_t a) { return rt_->peek32(a); }), scene, destination);
                else travel_.StartWarp(destination);
                break;
            case sc::Action::OpenCollection: button = st::menus::kCollection; break;
            case sc::Action::OpenMap: button = st::menus::kMap; break;
            case sc::Action::OpenRailMap: button = st::menus::kRailMap; break;
            case sc::Action::TakeFlute: take_flute(showcase_from_bar_); break;
            case sc::Action::PlaySong: button = int(st::menus::kFlute); break;  // (never on the train: Menu)
            default: break;
        }
        if (button >= 0) bar_press_.ask(seq_, button, showcase_from_bar_, s_.left_handed.load());
        std::fprintf(stderr, "showcase: closed%s\n", button >= 0 ? ", opening the game's screen" : "");
        showcase_from_bar_ = false;
    }

    // No sound while the game runs at another speed than its own.
    bool sound_off() const {
        return unpaced_ || ntr::pad::unpaced.load() || s_.fast_forward.load() || s_.debug_speed.load() != 0;
    }
    void on_audio(const int16_t* samples, size_t frames) override {
        if (!sound_off()) audio_.classic(samples, frames);
    }
    void on_audio_enhanced(const float* samples, size_t frames, int rate, int channels) override {
        if (!sound_off()) audio_.enhanced(samples, frames, rate, channels);
    }

    // The answers the game shows on the touch screen now (Yes first), and whether a message box is up.
    void in_boxes(std::vector<ntr::ChoiceBox>& answers, bool& message) {
        std::vector<st::TextBox> top, bottom, bottom_lines;
        st::text_boxes(0, top);
        st::text_boxes(1, bottom);
        st::text_lines(1, bottom_lines);
        std::vector<ntr::ChoiceBox> boxes, lines;
        for (const st::TextBox& b : bottom) boxes.push_back({b.x0, b.y0, b.x1, b.y1}), message |= b.x1 - b.x0 >= 160.0f;
        for (const st::TextBox& b : bottom_lines) lines.push_back({b.x0, b.y0, b.x1, b.y1});
        answers = ntr::find_answers(boxes, lines, int(top.size()), true);
    }

    // The game's own potion, on its bar of items: it asks, drinks and heals. With full hearts its question is left to
    // the player. `bar_up`: that bar is open already.
    void drink_potion(int slot, bool full, bool bar_up) {
        if (slot < 0 || slot > 1) return;
        bar_press_.ask(seq_, slot ? st::menus::kPotion2 : st::menus::kPotion1, bar_up, s_.left_handed.load());
        errand_.start(ntr::BarErrand::Kind::Potion, !full);
    }

    // The Save tab's Save, or its Quit: ask first.
    void ask_save(bool from_bar, bool quit = false) {
        save_open_from_bar_ = from_bar;
        s_.adventure_tap = false, ntr::pad::overlay_back = false;
        s_.save_dialog = true, ntr::pad::overlay_open = true;
        overlay_last_held_ = ~0u;  // (the A that chose Save is no answer)
        save_stick_was_ = true;
        if (quit) save_flow_.request_quit(resume_);
        else save_flow_.request();
    }

    void on_save(const uint8_t* data, size_t size) override {
        save_observed_.store(true);
        {
            std::lock_guard<std::mutex> lock(s_.save_mutex);
            s_.save.assign(data, data + size);
            s_.save_dirty = true;
        }
        // The game saved itself after a while of play: a resume state from before is older than the save now, and
        // continuing from it would go back before that save. (A save right at the start is not that.)
        if (frames_ > kResumeStaleFrames && !resume_cleared_ && !s_.sandboxed.load()) {  // (the player's saves only)
            resume_cleared_ = true;
            std::error_code ec;
            for (const char* ext : {"state", "png", "txt", "hdtext"}) fs::remove(slot_file(s_.state_dir, kResumeSlot, ext), ec);
            ntr::continue_capture::clear(s_.state_dir);  // (its continue picture with it)
            s_.states_version++;
        }
    }

    // An autosave is packed and written on a thread of its own: the game goes on without a wait.
    bool pack_state_later() override { return ntr::is_autosave(save_slot_); }
    void on_state_taken(std::function<std::vector<uint8_t>()> pack) override {
        const int slot = std::exchange(save_slot_, 0);
        if (resume_pending_) resume_pending_ = false, s_.state_save = kResumeSlot;  // (asked for during this one)
        write_autosave(slot, std::move(pack));
    }

    void on_state_saved(std::vector<uint8_t> state) override {
        const int slot = save_slot_;
        save_slot_ = 0;
        if (!slot) return;
        if (slot == kResumeSlot) {
            // Quitting goes on, written or not. (The main thread ends the game only after this returns.)
            s_.resume_done = true;
            if (state.empty()) return (void)std::fprintf(stderr, "state: no moment for the resume state\n");
        }
        if (resume_pending_) resume_pending_ = false, s_.state_save = kResumeSlot;  // (asked for during this one)
        if (ntr::is_autosave(slot)) return autosave_.failed(autosave_every_);  // (one taken: on_state_taken)
        if (state.empty()) return s_.say("Could not save now: try again in a moment");
        if (slot == kDevSlot) return save_dev_state(state);
        // The old continue picture goes before the new state replaces the old one, so a blank frame or a failed
        // write leaves none, never an old picture beside a newer state (continue_capture.hpp).
        if (slot == kResumeSlot) ntr::continue_capture::clear(s_.state_dir);
        if (!write_file_atomic(slot_file(s_.state_dir, slot, "state"), state))
            return s_.say("Could not write slot " + std::to_string(slot));
        if (!thumb_.empty()) ntr::write_png(slot_file(s_.state_dir, slot, "png").string(), thumb_.data(), kW, kH * 2);
        // The HD text shown in its boxes (never drawn into the DS's memory: st_text.hpp), beside the state.
        write_file_atomic(slot_file(s_.state_dir, slot, "hdtext"), st::hd_text_save());
        const std::time_t now = std::time(nullptr);
        char when[32] = "saved";
        if (const std::tm* t = std::localtime(&now)) std::strftime(when, sizeof when, "%m-%d %H:%M", t);
        std::ofstream(slot_file(s_.state_dir, slot, "txt"), std::ios::trunc) << when << "\n";
        // Last, after resume.png, so the launcher takes this one (the newest current picture, a tie to it).
        if (slot == kResumeSlot && !resume_picture_.empty() &&
            !ntr::continue_capture::write(s_.state_dir, resume_picture_, ntr::write_png))
            std::fprintf(stderr, "state: no continue picture (the resume state is written)\n");
        resume_picture_ = {};
        s_.states_version++;
        if (slot == kResumeSlot) {
            resume_cleared_ = false;  // (a new one: the next cartridge save makes it old again)
            return (void)std::fprintf(stderr, "state: resume state written (for Continue)\n");
        }
        autosave_.restart();
        s_.say("Saved to slot " + std::to_string(slot));
    }

    void on_state_loaded(bool ok, const std::string& error) override {
        const int slot = load_slot_;
        load_slot_ = 0;
        if (ok) {  // (the state brought its own save memory: the next save the game makes replaces the file)
            std::lock_guard<std::mutex> lock(s_.save_mutex);
            s_.save_backup_pending = true;
        }
        if (ok) autosave_.restart();
        if (ok) {
            st::hd_text_reset(), st::dialogue::reset(), st::prompt::camera().reset(), door_.reset();
            prompt_chooser_.reset(), prompt_ = {}, lock_.reset(), st::set_lock(nullptr);
            shop_sel_.reset(), shop_reset(), menu_sel_.reset(), menu_yield_.reset();
            direct_reset(), zelda_.reset(), zelda_out_ = {}, zelda_here_ = zelda_can_stay_ = false, zelda_call_wait_ = 0;
            // (the train's controls start afresh, as the ship's: no gear, switch, shot or aim from before the load)
            train_.reset(), cannon_aim_.reset(), vehicle_.reset(), seq_.cancel(), travel_.cancel();
            cannon_shown_ = false, s_.cannon_active = false;
            on_train_ = train_readback_ = train_switch_known_ = false, train_gone_ = 0;
            if (!load_hd_text_.empty()) st::hd_text_restore(load_hd_text_);
        }
        // (the state's own time is that of when it was taken; with Real, and days never chosen, it is left at that)
        if (ok && clock_live_ && (clock_chosen_ >= 0 || clock_moved_)) set_game_clock();
        load_hd_text_.clear();
        std::string why = error;
#ifdef ST_PC_SETUP
        if (!ok && why.rfind("made with another ROM", 0) == 0)
            why += ". Migrate in the launcher (Settings, Game files) brings its progress over";
#endif
        if (slot == kResumeSlot) return s_.say(ok ? "Continued from where you left off" : "Could not continue: " + why);
        if (ntr::is_autosave(slot)) return s_.say(ok ? "Autosave loaded" : "Autosave not loaded: " + why);
        if (slot == kDebugSlot) return s_.say(ok ? "Debug state loaded" : "Debug state not loaded: " + why);
        if (slot == kTestSlot && test_is_dev_)
            return s_.say(ok ? "Dev state " + test_name_ + " loaded" : "Dev state " + test_name_ + " not loaded: " + why);
        if (slot == kTestSlot) return s_.say(ok ? "Test state " + test_name_ : "Test state " + test_name_ + " not loaded: " + why);
        s_.say(ok ? "Loaded slot " + std::to_string(slot) : "Slot " + std::to_string(slot) + " not loaded: " + why);
    }

private:
    // Button actions' pointer (st_actions.hpp), on the touch screen drawn at `bottom` (`extra`: its wide pixels each
    // side): a ring with a dot, dark edged (aim_hud.hpp). While the choice selector is up (choice_select.hpp), its highlight on the
    // answer instead (`moves`: the HUD clusters the widescreen moved).
    // Phantom Zelda (st_zelda.hpp): a word above a thing her line can be drawn to ("Warp", "Light"), and on the PC
    // what the Zelda key does now, beside the game's view icon (the phone's ZELDA button says it on itself).
    void draw_label(const ntr::Rect& bottom, int extra, float x, float y, const std::string& s, bool centred,
                    const std::string& key = {}, ntr::badge::Timer* timer = nullptr) {
        const float show = timer ? timer->step(key + " " + s, double(SDL_GetTicks()) / 1000.0) : 1.0f;
        ntr::unbend_ds(bottom, extra, gl_->screen_bend(), x, y);
        ntr::badge::draw(*gl_, bottom, extra, std::max(1.0f, SDL_GetWindowDisplayScale(window_)), x, y, key, s, centred, show,
                         ntr::badge::kRails);
    }
    // Zelda's Direct control, one frame: the player's input to the controller, and what it takes out of the game's.
    struct DirectNow {
        bool live, lt, ui_free, on_foot, cutscene, message;
    };
    void direct_reset() {
        if (!direct_on_) return;
        phantom_.reset(), phantom_game_.reset(), phantom_out_ = {}, st::zelda::steer() = {}, zelda_.reset();
        st::hide_zelda_icons(false);
        direct_on_ = direct_call_ = false, direct_drop_ = direct_dpad_ = 0, direct_health_ = direct_state_ = -1;
        s_.zelda_mouse = false;
    }
    void zelda_direct(const st::zelda::Mem& mem, const st::zelda::In& zi, const DirectNow& now, uint32_t& held, uint32_t& pressed,
                      uint32_t& pad_dpad) {
        using ntr::remaster::PhantomState;
        if (!direct_on_) zelda_.reset(), st::zelda::steer() = {}, direct_on_ = true;
        const bool usable = s_.zelda_ok.load();
        st::zelda::steer().on = usable;
        st::zelda::PhantomAdapter::Frame f;
        f.build_ok = usable, f.on_foot = now.on_foot, f.ui_free = now.ui_free, f.cutscene = now.cutscene;
        f.scene = st::warp::current_course(), f.room = st::warp::current_map(), f.cam = zi.cam;
        f.link_screen = zi.link_screen, f.link_x = zi.link_x, f.link_y = zi.link_y;
        const uint32_t player = usable ? mem.r32(st::zelda::kPlayers) : 0;
        const int health = player >= 0x02000000u && player < 0x02400000u ? int(mem.r32(player) & 0xFF) : -1;
        f.link_hurt = direct_health_ > 0 && health >= 0 && health < direct_health_;
        direct_health_ = health;

        ntr::remaster::PhantomInput in;
        in.lx = zi.sx, in.ly = zi.sy, in.rx = now.live ? vraw_.rx : script_rx_, in.ry = now.live ? vraw_.ry : script_ry_;
        const bool shift = now.live ? s_.zelda_shift.load() : script_shift_;
        in.swap = zi.key, in.swap_is_shield = now.lt || ntr::pad::zelda_key.load(), in.shield = shift;  // (held LT, or the phone's ZELDA button)
        in.attack = zi.slash, in.action = zi.action, in.eyes = (held & ntr::KeyY) != 0;
        direct_call_ = (zi.icons.call && !zi.icons.on_her) || st::hidden_call();
        in.call = zi.call, in.stay = zi.stay, in.hold_call = zi.hold_calls && direct_call_;
        in.go = zi.key && (pad_dpad & ntr::KeyRight);
        if (now.live && s_.aim_mouse_valid.load()) {
            in.mouse = true, in.right_button = s_.aim_mouse_r.load();
            in.mx = float(s_.aim_mouse_x.load()) / 16.0f, in.my = float(s_.aim_mouse_y.load()) / 16.0f;
        }
        if (!now.live && script_mouse_) script_last_x_ = float(script_mx_), script_last_y_ = float(script_my_);
        if (!now.live) in.mouse = true, in.right_button = script_mouse_, in.mx = script_last_x_, in.my = script_last_y_;
        phantom_game_.begin(mem, f, seq_);
        phantom_out_ = phantom_.step(phantom_game_, in, usable);
        if (phantom_out_.state != PhantomState::Off) phantom_game_.end();
        const char* const toast = phantom_out_.state != PhantomState::Off ? phantom_game_.toast() : nullptr;

        const auto& o = phantom_out_;
        const uint32_t raw = held;
        uint32_t take = 0;
        if (o.takes_stick) take |= ntr::KeyA | ntr::KeyB | ntr::KeyY | ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight;
        if (o.takes_attack) take |= ntr::KeyB;
        if (o.takes_eyes) take |= ntr::KeyY;
        if (o.swapped) st::drop_presses(), direct_drop_ = raw & (ntr::KeyA | ntr::KeyB | ntr::KeyY);  // (a press begun for the one is not the other's)
        direct_drop_ &= raw, take |= direct_drop_;
        direct_dpad_ = (direct_dpad_ | (o.takes_dpad ? pad_dpad : 0u)) & pad_dpad;
        take |= direct_dpad_, pad_dpad &= ~direct_dpad_;
        held &= ~take, pressed &= ~take;

        st::zelda::Out z;
        z.active = o.state != PhantomState::Off;
        z.link_stands = o.takes_stick, z.aboard = z.active && phantom_game_.context().link_riding;
        z.toast = toast;
        z.icons = zi.icons, z.viewed = zi.icons.on_her;
        z.steering = !z.active ? -1 : o.state == PhantomState::ZeldaTacticalPath ? 3 : o.state == PhantomState::ZeldaDirect ? 1 : 0;
        zelda_out_ = z;
        s_.zelda_mouse = z.active;
        // (one screen shows who has the stick by itself: the DS's view and Call icons are left out, but not for a
        // player with only the phone's touch screen, who taps them, nor under a message, whose box is taken for them: its
        // left end went with its words)
        st::hide_zelda_icons(z.active && !now.message && s_.single_now.load() && !s_.touch_only.load());
        if (st::pad_debug() && int(o.state) != direct_state_)
            std::fprintf(stderr, "pad: phantom control %s (%s, gate %d)\n", ntr::remaster::phantom_state_name(o.state),
                         ntr::remaster::phantom_form_name(o.form), int(ntr::remaster::phantom_gate(phantom_game_.context())));
        direct_state_ = int(o.state);
    }
    // ...and what it shows: who has the stick and her Phantom's kind, and the thing A, a send or the path would use.
    void draw_direct(const ntr::Rect& bottom, int extra, const ntr::HintKeys& keys, const ntr::HudMove* moves, int count) {
        using Kind = ntr::remaster::PhantomTargetKind;
        using ntr::remaster::PhantomState;
        const auto& o = phantom_out_;
        if (o.state == PhantomState::Off || o.form == ntr::remaster::PhantomForm::None) return;  // (paused: a menu, a warp)
        const float left = float(-extra), right = float(256 + extra);  // (the picture's edges: widescreen shows more)
        const bool seen = o.marker.sx >= left && o.marker.sx < right && o.marker.sy >= 0 && o.marker.sy < 192;
        if (o.has_marker && (seen || o.aiming_eye)) {
            const char* verb = o.marker.kind == Kind::Eye       ? "Warp"
                               : o.marker.kind == Kind::Torch   ? "Light"
                               : o.marker.kind == Kind::Door    ? "Grab"
                               : o.marker.kind == Kind::Switch  ? "Hit"
                               : o.marker.kind == Kind::Phantom ? "Talk"
                               : o.marker.kind == Kind::Key     ? "Lift"
                               : o.marker.kind == Kind::Lock    ? "Place"
                                                                : "Attack";
            if (seen) {
                const float x = std::clamp(o.marker.sx, left + 26.0f, right - 26.0f);  // (clear of the hearts)
                draw_label(bottom, extra, x, std::clamp(o.marker.sy - 10.0f, x < left + 120.0f ? 44.0f : 10.0f, 180.0f), verb, true);
            } else {  // (an eye off the picture: an arrow at the edge it is past, clear of the hearts, the map and the badge)
                const float dx = o.marker.sx - 128.0f, dy = o.marker.sy - 96.0f;
                const bool side = std::fabs(dx) * 0.75f > std::fabs(dy);
                const std::string s = side ? (dx < 0 ? std::string("< ") + verb : std::string(verb) + " >")
                                           : std::string(dy < 0 ? "^ " : "v ") + verb;
                const float x = std::clamp(o.marker.sx, left + 34.0f, right - 34.0f);
                draw_label(bottom, extra, x, std::clamp(o.marker.sy, x > right - 116.0f ? 114.0f : 44.0f, 156.0f), s, true);
            }
        }
        const bool hers = o.state != PhantomState::LinkActive;
        const std::string who = hers && o.form == ntr::remaster::PhantomForm::Herself ? std::string("Zelda")
                                : hers ? std::string("Zelda: ") + ntr::remaster::phantom_form_name(o.form) : "Link";
        const std::string& key = keys.zelda;
        const bool call = !hers && direct_call_ && !keys.call_word.empty();  // (she is away: how to call her)
        const bool stay = !call && !keys.stay_word.empty() && st::zelda::stay_hint_shows(zelda_out_, direct_call_, zelda_can_stay_);
        // Where the DS's icons were, or beside them: at the picture's edge, as they are in widescreen. While they slide in
        // or out, beside their last place.
        if (s_.single_now.load() && !s_.touch_only.load()) {
            if (call) draw_label(bottom, extra, left + 6, 166, keys.call_word, false, keys.call, &call_badge_);
            if (stay) draw_label(bottom, extra, left + 6, 166, keys.stay_word, false, keys.stay, &stay_badge_);
            return draw_label(bottom, extra, left + 6, 180, who, false, key, &who_badge_);
        }
        if (zelda_out_.icons.view) {
            direct_icon_ = zelda_out_.icons.view_box;
            const int cx = int(direct_icon_.cx());
            direct_icon_dx_ = ntr::move_hud_x(cx, int(direct_icon_.cy()), moves, count) - cx;
        }
        if (const auto& i = zelda_out_.icons; call && i.call)
            draw_label(bottom, extra, i.call_box.x1 + 2 + float(std::max(direct_icon_dx_, -extra)), i.call_box.cy(), keys.call_word, false,
                       keys.call, &call_badge_);
        if (stay)
            draw_label(bottom, extra, direct_icon_.x1 + 2 + float(std::max(direct_icon_dx_, -extra)), direct_icon_.cy() - st::zelda::kStayAbove,
                       keys.stay_word, false, keys.stay, &stay_badge_);
        draw_label(bottom, extra, direct_icon_.x1 + 2 + float(std::max(direct_icon_dx_, -extra)), direct_icon_.cy(), who, false, key, &who_badge_);
    }
    void draw_zelda(const ntr::Rect& bottom, int extra, const ntr::HintKeys& keys, const ntr::HudMove* moves, int count) {
        if (direct_on_) return draw_direct(bottom, extra, keys, moves, count);
        const st::zelda::Out& z = zelda_out_;
        if (!z.active) return;
        if (z.marker && z.verb) draw_label(bottom, extra, z.mx, z.my, z.verb, true);
        // (beside the icons where widescreen has them, as draw_direct)
        const auto beside = [&](const st::zelda::Box& b) {
            return b.x1 + 2 + float(std::max(ntr::move_hud_x(int(b.cx()), int(b.cy()), moves, count) - int(b.cx()), -extra));
        };
        // (on a phone only a controller's: without one the game's Call is tapped)
        if (z.icons.call && !z.viewed && (z.steering == 0 || z.steering == 2) && !keys.call_word.empty())
            draw_label(bottom, extra, beside(z.icons.call_box), z.icons.call_box.cy(), keys.call_word, false, keys.call, &call_badge_);
        if (z.icons.view && !keys.stay_word.empty() && st::zelda::stay_hint_shows(z, z.icons.call, zelda_can_stay_))
            draw_label(bottom, extra, beside(z.icons.view_box), z.icons.view_box.cy() - st::zelda::kStayAbove, keys.stay_word, false,
                       keys.stay, &stay_badge_);
#ifndef __ANDROID__
        const std::string& key = keys.zelda;
        if (key.empty()) return;
        const char* what = z.steering == 0 ? "Zelda"
                         : z.steering == 1 ? "Link"
                         : z.steering == 2 ? ntr::tr_c("+ steer: her path", "+ mover: su ruta")
                         : z.steering == 3 ? ntr::tr_c("let go: she walks", "suelta: camina")
                                           : nullptr;
        if (what && z.icons.view)
            draw_label(bottom, extra, beside(z.icons.view_box), z.icons.view_box.cy(), what, false, key, &who_badge_);
#endif  // (the phone's ZELDA button says it on itself)
    }

    void draw_pointer(const ntr::Rect& bottom, int extra, const ntr::HintKeys& keys,
                      const ntr::HudMove* moves = nullptr, int count = 0) {
        // The action prompt (st_prompt.hpp): its label and look are Phantom Hourglass's (action_prompt.hpp).
        const auto label = [&] {
            const st::prompt::Shown p = prompt_;
            if (!p.on) return;
            float x = p.x, y = p.y;
            ntr::unbend_ds(bottom, extra, gl_->screen_bend(), x, y);
            ntr::prompt::draw_label(*gl_, bottom, extra, std::max(1.0f, SDL_GetWindowDisplayScale(window_)), x, y,
                                    ntr::prompt::label_key(s_.pad_play.load(), keys.act), ntr::prompt::verb_name(p.verb),
                                    s_.prompt_style.load(), s_.menu_pictures.bubble, prompt_bubble_);
        };
        if (lock_.shown()) {  // (locked on: its mark)
            float x = lock_.middle_x(), y = lock_.middle_y(), tx = lock_.top_x(), ty = lock_.top_y();
            ntr::unbend_ds(bottom, extra, gl_->screen_bend(), x, y);
            ntr::unbend_ds(bottom, extra, gl_->screen_bend(), tx, ty);
            ntr::draw_lock_mark(*gl_, bottom, extra, x, y, tx, ty, 0.5f + 0.5f * std::sin(float(frames_ % 60) * 0.10472f));
        }
        if (!draw_marks(bottom, extra, keys, moves, count)) label();
    }
    // draw_pointer's marks on the picture. False: none, so the action prompt may show.
    bool draw_marks(const ntr::Rect& bottom, int extra, const ntr::HintKeys& keys, const ntr::HudMove* moves, int count) {
        if (ring_hint_ && !keys.back.empty())
            draw_label(bottom, extra, ring_x_, std::min(180.0f, ring_y_ + 26.0f), "Let go", true, keys.back, &ring_badge_);  // (at his feet: the minimap's hints are above him in 4:3)
        draw_zelda(bottom, extra, keys, moves, count);  // (its boxes are not bent: only moved, draw_label)
        const ntr::GlPresenter::BentOver bent(*gl_, bottom);
        ntr::ChoiceBox b;
        const bool lit = (choice_.active && choice_sel_.highlighted_bubble(b)) || (menu_.active && menu_sel_.highlighted(b));
        if (lit) {
            draw_choice(ntr::choice_place(b, bottom, extra, moves, count), bottom);
            return true;
        }
        if (ntr::ChoiceBox w; shop_.active && shop_sel_.highlighted(w)) {
            const bool flat = shop_sel_.highlighted_flat();
            draw_choice(ntr::choice_place(w, bottom, extra, flat ? moves : nullptr, flat ? count : 0), bottom);
            return true;
        }
        if (aim_active_ && aim_targeted_) ntr::draw_target_hud(*gl_, bottom, extra, targets_.hud());
        if (aim_active_) return ntr::draw_aim_hud(*gl_, bottom, extra, aim_hud_), true;  // (the item-aware aiming's marks)
        if (cannon_shown_) return ntr::draw_cannon_reticle(*gl_, bottom, extra, cannon_x_, cannon_y_, cannon_on_target_), true;
        if (!s_.pointer_shown.load()) return false;
        ntr::draw_reticle(*gl_, bottom, extra, pointer_.x(), pointer_.y());
        return true;
    }

    // The vehicle's touch controls (touch_zones.hpp), as the main loop laid them out for the fingers: the train's
    // throttle rail (its lit notch the gear), the whistle, the switch's arrows.
    void draw_vehicle_zones() {
        ntr::VehicleDraw d;
        if (!s_.vtouch.drawn(d) || d.layout.find(ntr::ZoneKind::ThrottleRail) < 0) {
            // No controls drawn (the train's picture is the stylus): a pad or keys still get their cues.
            if (!on_train_ || (!train_hud_.queued_switch && !train_hud_.reverse_armed)) return;
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(window_, &w, &h);
            const std::string t = train_hud_.queued_switch
                                      ? (train_hud_.queued_switch < 0 ? "SWITCH LEFT" : "SWITCH RIGHT")
                                      : "DOWN: REVERSE";
            // The touch controls' own look ("chart and rail", touch_zones.cpp): a navy pill, brass for a
            // switch chosen ahead, the danger colour for reverse.
            float px = std::clamp(float(h) * 0.030f, 16.0f, 40.0f);
            if (const float room = float(w) - 24.0f, need = ntr::ui_text_width(px, t) + px * 1.4f; need > room && need > 0)
                px *= room / need;
            const float bw = ntr::ui_text_width(px, t) + px * 1.4f, bh = px * 1.8f;
            const ntr::Rect box{(float(w) - bw) / 2, float(h) - bh - px * 0.6f, bw, bh};
            const uint32_t accent = train_hud_.queued_switch ? 0xFFE8B84Bu : 0xFFFF8A7Au;
            gl_->round_rect(box, std::clamp(0.16f * bh, 6.0f, 22.0f), 0xE6121A22u);
            gl_->round_rect(box, std::clamp(0.16f * bh, 6.0f, 22.0f), accent, std::clamp(0.045f * bh, 2.5f, 5.0f));
            gl_->ui_text(box.x + bw / 2, box.y + bh / 2, px, t, accent, 1);
            return;
        }
        ntr::draw_vehicle_layout(d, on_train_ ? train_hud_ : ntr::VehicleHud{}, {[this](const ntr::Rect& r, uint32_t argb) { gl_->fill(r, argb); },
             [this](const ntr::Rect& r, float radius, uint32_t argb, float border) {
                 gl_->round_rect(r, radius, argb, border);
             },
             [this](const ntr::Rect& r, float px, const std::string& s, uint32_t argb) {
                 if (const float w = ntr::ui_text_width(px, s); w > r.w * 0.84f && w > 0) px *= r.w * 0.84f / w;
                 gl_->ui_text(r.x + r.w / 2, r.y + r.h / 2, px, s, argb, 1);
             }});
    }

    // The DS clock setting into the game's own time, which it keeps itself once started (st_clock.hpp).
    void set_game_clock() {
        const std::time_t now = std::time(nullptr);
        const std::tm* local = std::localtime(&now);
        if (!local) return;
        st::clock::set(ntr::ds_clock::wanted(clock_chosen_, clock_days_, *local), s_.europe ? st::clock::kEurope : st::clock::kUsa,
                       [this](uint32_t a) { return rt_->peek32(a); }, [this](uint32_t a, uint32_t v) { rt_->poke32(a, v); });
    }
    void choose_clock(int hour, int days) {
        clock_chosen_ = hour, clock_days_ = hour < 0 ? 0 : days, clock_moved_ |= clock_days_ > 0;
        rt_->set_clock(clock_chosen_, clock_days_);
        set_game_clock();
    }
    // Autosave (autosave.hpp): counts the time played, and takes a state when one is due.
    void autosave_step(const ntr::Frame& frame) {
        if (const int mins = ntr::pad::autosave_minutes.exchange(-1); mins >= 0) autosave_phone_ = mins;
        int minutes = autosave_phone_;
        if (minutes < 0) {
            std::lock_guard<std::mutex> lock(s_.view_mutex);
            minutes = s_.view.autosave;
        }
        if (save_next_ && !save_slot_) start_save(std::exchange(save_next_, 0));
        const bool input = s_.held.load() || s_.touching.load() || s_.stick_on.load();
        const bool playing = !s_.paused.load() && !ntr::pad::menu_hold.load() && !ntr::pad::overlay_open.load() &&
                             !s_.fast_forward.load() && !s_.sandboxed.load() && !save_slot_ && !load_slot_ &&
                             !autosave_writing_.load();  // (a slow disk: the next one waits, never the game)
        autosave_every_ = script_autosave_ >= 0 ? script_autosave_ : minutes * 60.0;
        if (autosave_.frame(kFrameSeconds, input, playing, frame.hud_absent < 15, autosave_every_))
            start_save(ntr::next_autosave(s_.state_dir));
    }

    // The state taken: packed and its files written on a thread of their own.
    void write_autosave(int slot, std::function<std::vector<uint8_t>()> pack) {
        if (autosave_writer_.joinable()) autosave_writer_.join();  // (the last one's, done: autosave_writing_)
        autosave_writing_ = true;
        autosave_writer_ = std::thread([this, slot, dir = s_.state_dir, pack = std::move(pack), thumb = thumb_,
                                        hd = st::hd_text_save()] {
            struct Done {
                std::atomic<bool>& writing;
                ~Done() { writing = false; }
            } done{autosave_writing_};
            const std::vector<uint8_t> state = pack();
            if (!write_file_atomic(slot_file(dir, slot, "state"), state)) return s_.say("Could not write the autosave");
            if (!thumb.empty()) ntr::write_png(slot_file(dir, slot, "png").string(), thumb.data(), kW, kH * 2);
            write_file_atomic(slot_file(dir, slot, "hdtext"), hd);
            const std::time_t now = std::time(nullptr);
            char when[32] = "saved";
            if (const std::tm* t = std::localtime(&now)) std::strftime(when, sizeof when, "%m-%d %H:%M", t);
            std::ofstream(slot_file(dir, slot, "txt"), std::ios::trunc) << when << "\n";
            s_.states_version++;
            std::fprintf(stderr, "state: autosave %d written (%zu KB)\n", slot - ntr::kAutosaveSlot + 1, state.size() / 1024);
            s_.say("Autosaved");
        });
    }

    // A save state of the frame being shown: its picture now, the state itself when the game gives a moment.
    void start_save(int slot) {
        if (s_.sandboxed.load() && slot != kDebugSlot && slot != kDevSlot) {  // (a dev state is marked as the sandbox's)
            // The dev sandbox: no resume state and no slot of the player's gets the sandbox's save memory.
            if (slot == kResumeSlot) return (void)(s_.resume_done = true);
            return s_.say("Dev sandbox: the slots are off (the debug state works)");
        }
        if (save_slot_) {  // (one at a time; the resume state right after)
            if (slot == kResumeSlot) resume_pending_ = true;
            else if (ntr::is_autosave(save_slot_)) save_next_ = slot;  // (the player's own is not lost to an autosave)
            return;
        }
        std::vector<uint32_t> pixels;
        int w = kW, h = kH * 2;
        screens(pixels, w, h);
        thumb_.assign(size_t(kW) * kH * 2, 0xFF000000u);  // at the DS's resolution whatever the renderer's
        if (w > 0 && h > 0 && pixels.size() >= size_t(w) * size_t(h))
            for (int y = 0; y < kH * 2; y++)
                for (int x = 0; x < kW; x++)
                    thumb_[size_t(y) * kW + size_t(x)] = pixels[size_t(y * h / (kH * 2)) * size_t(w) + size_t(x * w / kW)];
        resume_picture_ = {};
        if (slot == kResumeSlot) {
            // The launcher continue picture, from the frame being shown: the renderer's own resolution with its
            // vector HD text, no reconfigured renderer and no extra emulated frame (continue_capture.hpp). The
            // state itself is taken at the game's next moment, as the thumbnail always was. Every failure is no
            // picture: the launcher falls back to resume.png, and saving and quitting go on.
#ifndef __ANDROID__
            if (!(gl_ && have_last_ &&
                  gl_->read_continue_screen(last_, 1, resume_picture_.px, resume_picture_.w, resume_picture_.h)))
#endif
                resume_picture_ = ntr::continue_capture::bottom_half(
                    pixels, w, h, have_last_ ? last_.wide_extra : 0, have_last_ ? last_.wide_layer : 0);
            ntr::continue_capture::prepare(resume_picture_);  // (blank or oversize: no picture)
        }
        save_slot_ = slot;
        std::fprintf(stderr, "state: saving to slot %d (at the game's next moment)\n", slot);
        rt_->set_state_flags(s_.sandboxed.load() ? ntr::kStateSandbox : 0u);
        rt_->request_save_state();
    }

    // A state taken in the dev sandbox holds the sandbox's save memory, and one taken outside it the player's. Each
    // loads only where it was taken, so the game's next save never puts one's progress in the other's file.
    bool state_fits(const std::vector<uint8_t>& data) {
        const int flags = ntr::state_flags(data.data(), data.size());
        if (flags < 0) return true;  // (not a save state: the runtime says so)
        const bool boxed = (uint32_t(flags) & ntr::kStateSandbox) != 0;
        if (boxed == s_.sandboxed.load()) return true;
        s_.say(boxed ? "That state is from the dev sandbox: turn the sandbox on first"
                     : "That state is from your own save: leave the dev sandbox first", 4000);
        return false;
    }

    void start_load(int slot) {
        if (s_.sandboxed.load() && slot != kDebugSlot) return s_.say("Dev sandbox: the slots are off (the debug state works)");
        if (load_slot_) return;
        std::vector<uint8_t> data = read_file(slot_file(s_.state_dir, slot, "state"));
        if (data.empty())
            return s_.say(slot == kResumeSlot ? std::string("Nothing to continue from")
                                              : "Slot " + std::to_string(slot) + " is empty");
        if (!state_fits(data)) return;
        load_slot_ = slot;
        load_hd_text_ = read_file(slot_file(s_.state_dir, slot, "hdtext"));  // (none for a state from before HD text)
        std::fprintf(stderr, "state: loading slot %d (%zu KB)\n", slot, data.size() / 1024);
        auto_settle_.loaded();
        rt_->request_load_state(std::move(data));
    }

    // A dev state (dev_states.hpp): the state just taken, with its picture and what it is, in dev_states/.
    void save_dev_state(const std::vector<uint8_t>& state) {
        ntr::dev::DevStateInfo info;
        info.game = NTR_GAME_SHORT;
        info.sandbox = s_.sandboxed.load();
        const ntr::dev::Where at = ntr::game::dev_tools()->where();
        info.scene = at.scene, info.room = at.room;
        const fs::path file = ntr::dev::new_dev_state(s_.dev_state_dir, std::time(nullptr), info);
        if (file.empty() || !write_file_atomic(file, state)) return s_.say("Could not write the dev state");
        if (!thumb_.empty()) ntr::write_png(fs::path(file).replace_extension(".png").string(), thumb_.data(), kW, kH * 2);
        write_file_atomic(fs::path(file).replace_extension(".hdtext"), st::hd_text_save());  // (as beside a slot)
        ntr::dev::write_dev_state_info(file, info);
        ntr::dev::prune_quick_states(s_.dev_state_dir);
        s_.dev_states = int(ntr::dev::list_dev_states(s_.dev_state_dir).size());
        std::fprintf(stderr, "state: dev state %s written (%zu KB)\n", info.id.c_str(), state.size() / 1024);
        s_.say("Dev state saved: " + info.id);
    }

    // The newest dev state taken on the save the game is on now (the sandbox's, or the player's).
    void start_load_dev() {
        if (load_slot_) return;
        const bool boxed = s_.sandboxed.load();
        for (const ntr::dev::DevState& d : ntr::dev::list_dev_states(s_.dev_state_dir))
            if (d.info.sandbox == boxed) return start_load_test(d.file);
        s_.say(boxed ? "No dev state taken in the dev sandbox yet" : "No dev state taken on your own save yet", 4000);
    }

    // A developer test state (teststates/, or --load-state): any file, not a slot (with its HD text, if beside it).
    void start_load_test(const fs::path& file) {
        std::vector<uint8_t> data = read_file(file);
        // (a dev state from the menu's list or a quick load comes this way too: said as a dev state, not a test state)
        const bool dev_file = file.parent_path() == s_.dev_state_dir;
        if (data.empty())
            return s_.say(std::string(dev_file ? "Dev" : "Test") + " state not loaded: cannot read " + file.filename().string());
        if (!state_fits(data)) return;
        load_slot_ = kTestSlot;
        test_name_ = file.stem().string();
        test_is_dev_ = dev_file;
        fs::path hd = file;
        load_hd_text_ = read_file(hd.replace_extension(".hdtext"));
        std::fprintf(stderr, "state: loading test state %s (%zu KB)\n", file.string().c_str(), data.size() / 1024);
        auto_settle_.loaded();
        rt_->request_load_state(std::move(data));
    }

    // Both screens of the frame being shown, stacked (at the renderer's resolution).
    void screens(std::vector<uint32_t>& pixels, int& w, int& h) {
        if (gl_ && have_last_ && gl_->read_screens(with_3d(last_), pixels, w, h)) return;
        std::lock_guard<std::mutex> lock(s_.frame_mutex);
        pixels = s_.frame;
        w = kW, h = kH * 2;
    }

    // Both screens of the frame being shown, stacked, as a PNG (at the renderer's resolution).
    void shot(const std::string& path) {
        std::vector<uint32_t> pixels;
        int w = kW, h = kH * 2;
        screens(pixels, w, h);
        if (!ntr::write_png(path, pixels.data(), w, h)) std::fprintf(stderr, "screenshot: cannot write %s\n", path.c_str());
    }

    // The settings' video, as wide as the scene wants (boss_cam_extra_); a joined scene's screens are drawn wider by the
    // game's own camera, so it is told the width, and their sprites go to the edges.
    void set_scene_video(const Settings& view) {
        ntr::VideoSettings vs = video_for(view);
        const int set_extra = vs.wide_extra;
        if ((boss_cam_extra_ > 0 || single_width_) && view.gpu) vs.wide_extra = boss_cam_extra_;
        if (joined_wide_ && view.gpu) vs.hud_edges = vs.hud_sides = true;
        // (Single's file select and menu pages draw the DS's own 256 pixels: the back arrow, the Letters page's title and
        // mailbox, moved to a wide edge, would be cut off)
        if (plain_page_) vs.hud_edges = vs.hud_sides = false;
        st::set_wide_extra(joined_wide_ ? vs.wide_extra : set_extra);
        rt_->set_video(vs);
    }

    // Shows the frame (and the FPS counter, a note, the PC's menu) and applies a renderer change asked for in the menu.
    // The game has faded its screens to white (MASTER_BRIGHT: 1 in the top bits, up; 16 is all the way).
    static bool game_white(const ntr::Frame& f) {
        for (const uint16_t mb : f.master_bright)
            if (mb >> 14 == 1 && (mb & 31) >= 16) return true;
        return false;
    }
    // The picture drawn last, to the display (draw() leaves it to be handed over later while swap_later_).
    void hand_over() {
        if (!std::exchange(swap_due_, false)) return;
        ntr::second::window_timing(window_, swap_at_);
        gl_->end();
        swap_sum_ += gl_->last_swap_ms();
    }

    // A frame whose own 3D was left out (Frame::no_3d), with it.
    ntr::Frame with_3d(ntr::Frame frame) {
        if (!frame.no_3d || !rt_) return frame;
        if (const unsigned tex = rt_->render_shown()) frame.gl_texture = tex;
        frame.no_3d = false;
        return frame;
    }

    void draw(const ntr::Frame& emulated, bool count_game_frame = true) {
        const ntr::Frame frame = with_3d(emulated);
        hand_over();
        const uint64_t draw_began = SDL_GetTicks();
        Settings view;
        bool menu_open, video_dirty;
#ifndef __ANDROID__
        ntr::Menu menu;
#endif
        {
            std::lock_guard<std::mutex> lock(s_.view_mutex);
            view = s_.view;
            menu_open = s_.menu_open;
#ifndef __ANDROID__
            menu = s_.menu;
#endif
            video_dirty = s_.video_dirty;
            s_.video_dirty = false;
        }
        if (gpu_lost_) view.gpu = view.compute = false;
        {  // The frame timing log's context: what draws, and whether a cutscene plays (perf_log.hpp).
            std::string r = !frame.gl_texture ? std::string("Software") : std::string(view.compute ? "Compute " : "OpenGL ") +
                            std::to_string(frame.scale) + "x" + (frame.wide_extra ? " wide" : "") + (display_hz_ > 0 ? " " + std::to_string(int(display_hz_)) + "fps-3D" : view.frame_rate > 0 || view.interp ? " 60fps-3D" : "");
            if (r != perf_renderer_ || perf_cutscene_ != perf_context_cutscene_) {
                perf_renderer_ = r, perf_context_cutscene_ = perf_cutscene_;
                ntr::perf::set_context(r, perf_cutscene_);
            }
        }
        if (clock_live_ && !script_clock_ && (view.clock != clock_chosen_ || (view.clock >= 0 && view.clock_days != clock_days_)))
            choose_clock(view.clock, view.clock_days);
        if (video_dirty) {
            set_scene_video(view);
            video_asked_ = frames_;
        }
        if (!gl_->can_display(frame)) {
            if (!gpu_lost_) lose_gpu();
            return;
        }
        // A GPU renderer that could not start falls back to software: say so in the menu. (The runtime switches
        // between frames, so until a couple of frames after a change it still reports the renderer it had.)
        if (view.gpu && rt_->video().renderer == ntr::Renderer::Software && frames_ > video_asked_ + 2 &&
            !s_.gpu_failed.exchange(true))
            s_.fallback = 1;
        if (frames_ > video_asked_ + 2) {
            const bool cf = view.gpu && view.compute && rt_->video().renderer == ntr::Renderer::OpenGL;
            if (s_.compute_failed.exchange(cf) != cf && cf) s_.fallback = 2;
        }

        // Two-screen 3D: some scenes (Zelda in the Tower of Spirits) draw their 3D on both screens, the top one frame
        // and the bottom the next, engine A moving between them (POWCNT1); each screen meanwhile shows engine B's copy
        // of its last picture (display capture), which is 256 pixels wide. In widescreen each screen then went from
        // the wide picture to a 4:3 one with black sides every frame, and the layout with it: a shaking, narrow scene.
        // While engine A changes screens every frame, each screen shows engine A's own (wide) picture from the frame
        // it was last there, kept by the presenter, and both screens are wide.
        const int frame_extra = (view.wide || boss_cam_extra_ > 0) ? frame.wide_extra : 0;  // (0 until the renderer has made the change)
        // (Once per emulated frame: the pictures between frames at 120-240 Hz show the same screens.)
        const bool moved = count_game_frame && last_wide_layer_ >= 0 && frame.wide_layer != last_wide_layer_;
        if (count_game_frame) {
            last_wide_layer_ = frame.wide_layer;
            dual_run_ = moved ? std::min(dual_run_ + 1, 1000) : 0;
            dual_still_ = moved ? 0 : std::min(dual_still_ + 1, 1000);
            dual_3d_ = frame.gl_texture && (dual_run_ >= 2 || (dual_3d_ && dual_still_ < 3));
            // 3D at the display's rate (frame_rate 2..5) when the renderer took it (a GL renderer; the software one
            // stays at 60 fps interpolation).
            static constexpr double kDisplayHz[6] = {0, 0, 120, 144, 165, 240};
            display_hz_ = rt_->video().display_rate ? kDisplayHz[std::clamp(view.frame_rate, 0, 5)] : 0;
            const int bars = view.gpu ? std::clamp(view.cinema_bars, 0, 2) : 0;
            const int dof = (view.gpu && !view.compute) ? std::clamp(view.cinema_dof, 0, 2) : 0;
            const bool light = view.rt_light && view.gpu && !view.compute;
            if (light != light_sent_) rt_->set_lighting(light_sent_ = light);
            const int ao = (view.gpu && !view.compute) ? std::clamp(view.contact_shadows, 0, 2) : 0;
            if (ao != ao_sent_) rt_->set_contact_shadows(ao_sent_ = ao);
            const int gl = (view.gpu && !view.compute) ? std::clamp(view.glow, 0, 2) : 0;
            if (gl != glow_sent_) rt_->set_glow(glow_sent_ = gl);
            if (light) {
                rt_->set_lighting_indoors(
                    ntr::remaster::is_indoors_st(st::warp::course_name(st::warp::current_course()), st::warp::current_map()));
            }
            if (bars != cinema_sent_[0] || dof != cinema_sent_[1]) {
                cinema_sent_ = {bars, dof};
                rt_->set_cinema(bars, dof);
            }
            const bool muted = view.mute_background && !s_.has_focus.load(std::memory_order_relaxed);
            const std::array<int, 4> levels{muted ? 0 : view.master_volume, view.music_volume, view.sfx_volume,
                                            view.beep_volume};
            if (levels != audio_sent_) {
                audio_sent_ = levels;
                rt_->set_audio_gains(levels[0], levels[1], levels[2], levels[3]);
            }
            if (view.audio.music == pt::remaster::audio::MusicChoice::Enhanced) {
                const auto p = rt_->music_progress();
                ntr::pad::music_made = p.made, ntr::pad::music_all = p.all;
            }
            if (view.audio != enhanced_sent_) {
                enhanced_sent_ = view.audio;
                rt_->set_enhanced_audio(audio_.fit(view.audio));
            }
        }
        st::set_dual_screen_3d(dual_3d_);
        ffcc_join_screens = dual_3d_ ? 1 : 0;  // (closes the gap the game leaves between the two halves: third_party)
        // (a joined scene: a new width is shown when both halves have it)
        const bool joined_scene = view.gpu && view.layout != Layout::Both &&
                                  (st::warp::joined_minigame(st::warp::current_course()) ||
                                   st::warp::joined_tower(st::warp::current_course()));
        if (count_game_frame) hold_tick_++;
        if (count_game_frame && frame.gl_texture &&
            (frame_extra > 0 || joined_scene ? moved || dual_3d_ : display_hz_ > 0 && dual_3d_))
            gl_->hold_wide(frame, dual_3d_ && halves_joined_ && display_hz_ <= 0, joined_scene ? hold_tick_ : 0);
        const bool changing = joined_scene && dual_3d_ && gl_->changing();
        const int extra = changing ? gl_->held_extra() : frame_extra;
        const auto layer_wide = [&](int layer) { return extra > 0 && (dual_3d_ || layer == frame.wide_layer); };
        const auto layer_held = [&](int layer) { return dual_3d_ && (extra > 0 || joined_scene || display_hz_ > 0) && (changing || layer != frame.wide_layer || (layer == 1 && gl_->waiting())); };

        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        // (touches and the pointer: none on a board drawn as the DS's 256 across)
        const int touch_extra = s_.single_now.load() && ntr::plain_screens(single_scene_) ? 0 : extra;
        s_.wide_extra = touch_extra;
        s_.wide_layer = dual_3d_ ? 2 : frame.wide_layer;
        std::array<ntr::HudMove, 32> frame_hud{};
        int frame_hud_count = 0;
        {
            std::lock_guard<std::mutex> lock(s_.hud_mutex);
            if (!changing) touch_hud_.frame(dual_3d_, frame.wide_layer, extra, frame.hud_move, frame.hud_moves);
            s_.hud = touch_hud_.moves, s_.hud_count = touch_extra ? touch_hud_.count : 0;
            frame_hud_count = extra ? std::clamp(int(frame.hud_moves), 0, int(frame_hud.size())) : 0;
            for (int i = 0; i < frame_hud_count; i++) {
                const auto& m = frame.hud_move[i];
                frame_hud[size_t(i)] = {m.x0, m.y0, m.x1, m.y1, m.dx};
            }
        }
        // (what goes on the touch screen's picture: with that picture's moves, also while the top one is the new one)
        const bool touch_hud = extra > 0 && (dual_3d_ || frame.wide_layer == 1);
        const ntr::HudMove* const touch_moves = touch_hud ? touch_hud_.moves.data() : nullptr;
        const int touch_move_count = touch_hud ? touch_hud_.count : 0;
        // A second display (dual-screen handhelds, second_display.hpp): one screen there, the other in the window,
        // whatever the layout asked for. Drawn first, into its own EGL surface; then SDL's window is current again.
        ntr::Views v;
        int second_w = 0, second_h = 0;
        const bool two_displays = ntr::second::begin(second_w, second_h);
        bool flute_single = false;
        // Two-screen 3D as one picture (the "Two-screen scenes" setting: One camera; LinkFarore's seam camera,
        // ntr/seam_camera.h): in a boss fight (ntr::boss_course_st, the b_ scenes) in play, with a GPU renderer (layer
        // renders), whatever the Screen setting but Both: the Single layout's one-camera scene then fills the window.
        // With the union (ntr/seam_union.h: what only the top screen's list has, added): halves that are not one
        // camera fall back to the Screen setting's view until a good fit, play beginning again, or a course change.
        bool boss_cam = false, want_boss_cam = false, dual_boss_now = false;
        {
            const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
            const char* course = st::warp::course_name(st::warp::current_course());
            const bool playing = st::game_mode_playing(peek) == 1;
            const bool play = playing && st::ui_mode(peek) == 1 && !last_cutscene_;
            const bool boss = playing && ntr::boss_course_st(course);
            // (Single: every two-screen scene in play, but the ones that are two shots: LinkFarore's st_halves_scene, and a
            // shop's counter, UI 16)
            const bool in_single = view.layout == Layout::Single;
            const bool single_cam = in_single && dual_3d_ && playing && st::ui_mode(peek) != 16 &&
                                    ntr::single_one_camera_st(course) &&
                                    !st::warp::joined_minigame(st::warp::current_course());
            if (union_latch_.course != (course ? course : "")) ffcc_union_have_good = 0;  // (a new course: a new fit)
            ffcc_union_keep = (boss && play) || single_cam ? 1 : 0;
            union_off_ = union_latch_.update(course ? course : "", play, ffcc_union_good, ffcc_union_bad,
                                              single_cam && !play && ffcc_union_have_good);
            if (union_off_) ffcc_union_have_good = 0;  // (fell back to halves: don't reuse an older phase's map on resume)
            const bool wide_view = extra > 0 || (h > 0 && float(w) * 3.0f > float(h) * 4.0f + 0.5f);
            want_boss_cam = ntr::one_camera_on(in_single ? view.single_one_camera : view.one_camera,
                                               in_single ? single_cam : boss, dual_3d_, frame.gl_texture,
                                               view.layout == Layout::Both, two_displays, false, wide_view || in_single);
            boss_cam = want_boss_cam && !union_off_;
            // (the Whip Race, the Pirate Hideout and the Tower's stairs are one view over both screens: the two joined, drawn
            // as wide as the window - ntr::single_wide_extra - whatever the Screen setting but Both)
            const bool joined = view.gpu && dual_3d_ && frame.gl_texture && !two_displays && !boss_cam && playing &&
                                view.layout != Layout::Both && (st::warp::joined_minigame(st::warp::current_course()) ||
                                                                st::warp::joined_tower(st::warp::current_course()));
            const bool dual_boss_scene = play && (ntr::single_one_camera_st(course) ||
                                                  st::warp::joined_minigame(st::warp::current_course()) ||
                                                  st::warp::joined_tower(st::warp::current_course()));
            dual_boss_now = ntr::dual_boss_on(view.dual_boss, dual_boss_scene, dual_3d_, view.gpu && frame.gl_texture != 0, two_displays);
            // (Single: as wide as the window for every scene, SceneWidth; the scene is the last frame's)
            const bool single_width = in_single && view.gpu && frame.gl_texture && !two_displays;
            if (!single_width && !joined && !dual_boss_now) scene_width_.reset();
            const int want_cam_extra = boss_cam && !single_width ? ntr::one_camera_wide_extra(w, h)
                                       : boss_cam ? scene_width_.frame(ntr::SingleScene::OneCamera, w, h, view.wide)
                                       : (joined || dual_boss_now) ? scene_width_.frame(ntr::SingleScene::Stitched, w, h, view.wide)
                                       : single_width ? scene_width_.frame(single_scene_, w, h, view.wide)
                                                      : 0;
            const bool want_joined = joined && want_cam_extra > 0;
            const bool plain_page = view.layout == Layout::Single &&
                                    (single_scene_ == ntr::SingleScene::Board ||
                                     st::game_mode_file_select([this](uint32_t a) { return rt_->peek32(a); }));
            if (want_cam_extra != boss_cam_extra_ || want_joined != joined_wide_ || single_width != single_width_ ||
                plain_page != plain_page_) {
                boss_cam_extra_ = want_cam_extra, joined_wide_ = want_joined, single_width_ = single_width;
                plain_page_ = plain_page;
                set_scene_video(view);
                video_asked_ = frames_;
            }
            const int why = (boss ? 1 : 0) | (play ? 2 : 0) | (dual_3d_ ? 4 : 0) | (frame.gl_texture ? 8 : 0) |
                            (union_off_ ? 16 : 0) | (boss_cam ? 32 : 0) | (view.one_camera ? 64 : 0);
            const bool tick = boss_cam && ffcc_seam_union && frames_ - one_cam_logged_ >= 120;
            if (boss && (why != one_cam_why_ || tick)) {
                one_cam_logged_ = frames_;
                std::fprintf(stderr,
                             "one camera: %s course %s play %d dual_3d %d gpu %d setting %d layout %d union_off %d "
                             "(fit good %d model %d bad %d matched %d inliers %d added %d kept %d) frame %llu\n",
                             boss_cam ? "on" : "off", course ? course : "-", int(play), int(dual_3d_),
                             int(frame.gl_texture != 0), int(view.one_camera), int(view.layout), int(union_off_),
                             ffcc_union_good, ffcc_union_model, ffcc_union_bad, ffcc_union_matched,
                             ffcc_union_inliers, ffcc_union_added, ffcc_union_have_good,
                             (unsigned long long)frames_);
            }
            one_cam_why_ = boss ? why : 0;
        }
        const bool split_displays = two_displays && !dual_boss_now;
        s_.dual_boss_active.store(dual_boss_now);
        ring_light_ = ntr::screen_fade(frame, 1);
        if (two_displays) {
            const int sl_want = ntr::dual_second_layer(ntr::second::layer(), dual_boss_now);
            const ntr::DualViews d = ntr::compute_views_dual(float(w), float(h), float(second_w), float(second_h),
                                                           sl_want, view.stretch, extra,
                                                           dual_3d_ ? 2 : frame.wide_layer);
            if (split_displays) {
                v = d.views;
            } else {
                single_scene_ = ntr::SingleScene::Stitched;
                s_.single_scene.store(int(single_scene_));
                single_ = ntr::compute_single_views(float(w), float(h), single_scene_, extra, 2, false, false, false,
                                                    view.stretch);
                v = single_.views;
            }
            const int sl = d.second_layer;
            if (!ntr::second::skipped()) {
            gl_->begin(second_w, second_h);
            gl_->screen(frame, sl, d.second, view.smooth, extra > 0, layer_held(sl));
            const bool hud_here = extra > 0 && frame.wide_layer == sl;
            gl_->draw_hd_text(sl, d.second, layer_wide(sl) ? extra : 0, hud_here ? frame_hud.data() : nullptr,
                              hud_here ? frame_hud_count : 0);
            if (sl == 1) {
                ntr::HintKeys keys;
                {
                    std::lock_guard<std::mutex> lock(s_.hint_mutex);
                    keys = s_.hint_keys;
                }
                draw_pointer(d.second, layer_wide(1) ? extra : 0, keys, touch_moves, touch_move_count);
            }
            ntr::second::end();
            }
        } else {
            const Layout shown = view.layout == Layout::Top && s_.pointer_shown.load() ? Layout::Bottom : view.layout;
            if (shown == Layout::Auto) {
                const bool engine_a_top = frame.wide_layer == 0;
                const uint32_t bcnt = frame.dispcnt[1];
                const bool b_blank = ((bcnt >> 16) & 3) == 0 ||
                                     (((bcnt >> 8) & 0x0F) == 0 && (!(bcnt & 0x1000) || frame.obj_count[1] == 0));
                const auto two_views = [&] {
                    if (!rt_) return false;
                    const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
                    const char* course = st::warp::course_name(st::warp::current_course());
                    return st::game_mode_playing(peek) == 1 && st::ui_mode(peek) == 1 && !last_cutscene_ &&
                           ntr::boss_course_st(course);
                };
                ntr::AutoSettle::Seen seen{dual_3d_, b_blank, engine_a_top, frame.top != nullptr, frame.hud_absent};
                seen.two_views = two_pictures_.frame(dual_3d_, engine_a_top, two_views);
                if (auto_settle_.frame(seen)) {
                    const ntr::AutoView& av = auto_settle_.now();
                    s_.auto_main = av.main;
                    s_.auto_mode = int(av.mode);
                    s_.auto_swapped = false;
                }
            }
            flute_single = s_.flute_active.load() && (ntr::pad::flute_single.load() != 0) && shown != Layout::Both &&
                           !dual_3d_;
            if (flute_single) {
                v = ntr::compute_flute_views(float(w), float(h), view.stretch, extra, frame.wide_layer);
            } else if (view.layout == Layout::Single || boss_cam || joined_wide_) {
                // The Single screen layout (single_screen.hpp; LinkFarore's single-screen design). The scene from the
                // frame and the game's mode (gGame's GameMode object by its vtable, per release: st_hooks.hpp,
                // ModeAddresses; zeldaret/st usa, eur, eur1). The train is a field: its touch controls are on the main
                // view, and the minimap goes to the left, clear of the gear lever and the whistle.
                const bool train = ntr::VehicleMode(ntr::pad::vehicle_mode.load()) == ntr::VehicleMode::Train;
                layer_want_.clear();
                ntr::SingleFrame sf;
                sf.train = train;
                sf.dual_3d = dual_3d_;
                // (any mode but the adventure is not play: the start-up's logos and Battle's menus are their own modes, and
                // as a field their top screen would be a minimap or a message box over the buttons)
                sf.playing = st::game_mode_playing([this](uint32_t a) { return rt_->peek32(a); }) == 1 ? 1 : 0;
                sf.wide_layer = frame.wide_layer;
                // A two-screen menu in play (engine A's 2D over the top screen, both screens' backdrops whole) and the
                // file select (its triangle board whole): one board each (single_draw.hpp, his single.c).
                const bool fs_mode = st::game_mode_file_select([this](uint32_t a) { return rt_->peek32(a); });
                boards_.want(layer_want_, frame, sf.playing == 1 && frame.wide_layer == 0 && !dual_3d_ && frame.gl_texture,
                             fs_mode && !dual_3d_ && frame.gl_texture, false);
                boards_.judge(frame, count_game_frame);
                sf.board = boards_.board();
                sf.file_select = fs_mode && boards_.file_select();
                // The title (the title GameMode, its vtable per release, with two-screen 3D): the stitched view with
                // our words over the lower screen, once the banner's sprites are up (LinkFarore's single.c: 20 sprites
                // or more on an engine not faded out), and for a few frames after.
                const bool title_mode =
                    dual_3d_ && st::game_mode_title([this](uint32_t a) { return rt_->peek32(a); });
                if (count_game_frame) {
                    if (title_mode) title_banner_.frame(ntr::title_banner(frame));
                    else title_banner_.reset();
                }
                // (his: the upper screen's camera from further off and lower, so that the lower screen's scene is in it too:
                // the opening flight, then the logo, which is in the 3D, with our words under it)
                if (title_mode && frame.gl_texture) (title_banner_.on(4) ? sf.title = 1 : int(sf.opening = true));
                else if (title_mode && title_banner_.on(4)) sf.title = 2;
                // Two-screen 3D as one picture: boss_cam (above). (His also frames the title so; here the title keeps
                // its joined view, TitleJoined, which comes first.)
                one_cam_.want(layer_want_, boss_cam);
                one_cam_.judge(frame, count_game_frame);
                sf.one_camera = boss_cam;
                sf.peek = s_.single_peek.load();
                if (ntr::single_scene_of(sf) != ntr::SingleScene::Field) s_.single_peek = false;  // (the field's)
                const ntr::SingleScene scene = ntr::single_scene(sf);
                if (scene != single_scene_ && std::getenv("NTR_SINGLE_LOG"))
                    std::fprintf(stderr, "single: %s (frame %llu)\n", ntr::single_scene_name(scene), (unsigned long long)frames_);
                single_scene_ = scene;
                s_.single_scene = int(scene);
                // (The minimap goes with the HUD, as the other layouts' does: last frame's quiet input counts. On foot
                // only in the field's own touch-screen UI, not over a panel such as the map view or
                // the pause screen: UI 1, or its state not there. Not tested on the train, whose UI is not known.)
                const int ui = st::ui_mode([this](uint32_t a) { return rt_->peek32(a); });
                // A message on the other screen (single_draw.hpp, his message_box): its box over the field, the
                // minimap away.
                message_.update(layer_want_, frame, scene == ntr::SingleScene::Field, count_game_frame);
                // A message over the map without halting the game (single_layers.hpp, MessageOverMap): HD text only, whose
                // letters the corner map lacks.
                if (scene == ntr::SingleScene::Field && st::hd_text_enabled()) {
                    std::vector<st::TextBox> top_boxes;
                    std::vector<ntr::HdGlyph> top_letters;
                    st::text_boxes(0, top_boxes);
                    st::hd_text_draw_list(0, top_letters);
                    st::TextBox bubble;
                    map_message_.update(top_boxes, top_letters, count_game_frame, st::top_speech_bubble(bubble));
                } else {
                    map_message_.reset();
                }
                const bool hud_ok = !(frame.hud_absent >= 30 && map_input_quiet_ >= 60) &&
                                    (train || ((ui == 1 || ui == -2) && !last_cutscene_)) && ui != st::menus::kUiRabbit && !message_.shown && !map_message_.on();
                const bool map_ok = hud_ok && view.minimap;  // (the minimap setting: F6, the "Hide" key hint)
                single_hints_ = hud_ok && scene == ntr::SingleScene::Field;
                // (the equipped item, for the hints to keep clear of: on foot, that corner is something else's on a vehicle)
                if (!single_hints_ || train) {
                    corner_item_.reset();
                } else if (count_game_frame) {
                    std::vector<ntr::ObjRect> objs;
                    uint32_t objs_seq = 0;
                    st::touch_objs(1, objs, objs_seq);
                    corner_item_.frame(objs);
                }
                single_ = ntr::compute_single_views(float(w), float(h), scene, extra, dual_3d_ ? 2 : frame.wide_layer,
                                                    map_ok, false, train, view.stretch);
                // Unmoved, on the train: the corner minimap clear of the drawn touch controls where there is room
                // (touch_zones.hpp). A place the player dragged or resized to wins, below. Not the map peek's big map.
                if (train && scene == ntr::SingleScene::Field && single_.mini.w > 0) {
                    ntr::VehicleDraw d;
                    if (s_.vtouch.drawn(d)) {
                        const ntr::Rect clear = ntr::minimap_clear_of_controls(single_.mini, d.layout, single_.picture);
                        if (!view.single_map_place.custom) {
                            single_.mini = single_.mini_home = clear;
                            if (clear.w <= 0) single_.mini_shown = false;
                        } else if (clear.w > 0) {
                            single_.mini_home = clear;  // (the hidden map's key hints)
                        }
                    }
                }
                // On foot: down under the equipped item's picture, its count and "Put Away", clear of a phone's buttons.
                if (train || view.single_map_place.custom) {
                    under_item_.reset();
                } else {
                    under_item_.place(single_, corner_item_.rect(single_.views.bottom, layer_wide(1) ? extra : 0, touch_moves, touch_move_count),
                                      ntr::pad::shown_boxes(), count_game_frame);
                }
                // Dragged before: where the player put it, not the scene corner (minimap.hpp, PlacedMap).
                ntr::place_single_minimap(single_, view.single_map_place, float(w), float(h));
                v = single_.views;
            } else if (shown == Layout::Auto) {
                v = ntr::auto_views(float(w), float(h), s_.auto_view(), view.stretch, extra, dual_3d_ ? 2 : frame.wide_layer);
            } else {
                v = ntr::compute_views(float(w), float(h), shown, view.stretch, extra, dual_3d_ ? 2 : frame.wide_layer);
            }
        }
        const bool single = dual_boss_now || ((view.layout == Layout::Single || boss_cam || joined_wide_) && !two_displays && !flute_single);
        s_.single_now = single;
        {  // (the phone's buttons step aside over the file list, DsPad)
            const ntr::Rect list = single && single_.scene == ntr::SingleScene::FileSelect ? single_.views.bottom : ntr::Rect{};
            ntr::pad::list_x = int(list.x), ntr::pad::list_y = int(list.y), ntr::pad::list_w = int(list.w), ntr::pad::list_h = int(list.h);
        }
        // The seam camera's view for the geometry engine (melonDS; from the next 3D on): only in the one-camera scene.
        const bool seam = single && single_.scene == ntr::SingleScene::OneCamera;
        one_cam_up_ = seam;
        single_seam_ = seam && view.layout == Layout::Single;
        if (!single_seam_) seam_fit_.reset();
        else if (count_game_frame && ffcc_union_have_good && !seam_set_by_test()) seam_fit_.frame(ffcc_union_ytop);
        // (the opening and the title: one screen's camera from further off)
        ntr::SeamView fixed;
        const bool far_view = single && dual_3d_ && frame.gl_texture && ntr::single_fixed_view(single_.scene, fixed);
        if (far_view) {
            // (the logo is up: eased to the screens' own centre, further off - sky above it, the prompt over the grass)
            // (begun a moment before the logo, by the title's clock: it fades in high up, past the opening view's top)
            if (count_game_frame)
                title_ease_.frame(single_.scene == ntr::SingleScene::Title ||
                                  st::title_logo_soon(st::title_clock([this](uint32_t a) { return rt_->peek32(a); })));
            fixed = title_ease_.view(ntr::cover_title(single_, float(w), float(h)));
            v = single_.views;
            static const char* const title_test = std::getenv("PT_TITLE_VIEW");  // ("s,cy,k": another framing, a test)
            ntr::parse_seam_view(title_test, fixed);
        } else {
            title_ease_.reset();
        }
        single_far_ = far_view;
        const ntr::SeamView cam_view = far_view ? fixed : ntr::seam_view_now();
        if (seam || far_view) ffcc_seam_s = cam_view.fixed_s(), ffcc_seam_cy = cam_view.fixed_cy();
        ffcc_seam_k = seam || far_view ? cam_view.k : -1;
        ntr::set_even_veil(single && view.layout == Layout::Single);
        ntr::set_full_bars(single && view.layout == Layout::Single);
        ring_h_ = single && view.layout == Layout::Single ? float(h) : 0.0f;
        // (what hangs on a body - the sword in his hand, a tentacle's thorns - is placed from what the game reads back: in
        // every layout with the one camera, not only Single, else the whip goes through the thorns: issue 540)
        ffcc_seam_raw_read = seam || far_view ? 1 : 0;
        // (the union: from the touch screen's list only, k 1; PT_UNION=0 leaves it out, a test)
        static const bool union_test_off = [] { const char* e = std::getenv("PT_UNION"); return e && e[0] == '0'; }();
        // (4: its models have another polygon ID in each list, and are not added twice for it)
        ffcc_seam_union = seam && ntr::seam_view().k == 1 && !union_test_off ? 4 : 0;
        // (when the latch fell back to the halves, keep fitting in the background so a returning single camera re-arms it)
        ffcc_union_probe =
            !ffcc_seam_union && union_off_ && want_boss_cam && ntr::seam_view().k == 1 && !union_test_off ? 1 : 0;
        // The layer renders the scene draws from (single_layers.hpp), asked for the next frame, once a game frame; none
        // with the software renderer. Outside Single only Top text on touch's, the top screen without its sprites,
        // so a minimap there can leave out a dialogue box whose words are the subtitles.
        // (Single: also for a talk over the minimap, only while it lasts: that picture is a whole screen more to draw)
        if (!single) layer_want_.clear();
        if ((view.subtitles || (single && (map_message_.on()))) && view.layout != Layout::Both && frame.gl_texture && !two_displays)
            layer_want_.add(ntr::top_without_sprites(frame));
        if (count_game_frame) {
            if ((single || layer_want_.count() > 0) && frame.gl_texture) layer_req_.send(*rt_, layer_want_);
            else layer_req_.stop(*rt_);
        }
        halves_joined_ = dual_3d_ && !split_displays && !seam && !far_view && v.top_shown && v.bottom_shown &&
                         (!single || single_.scene == ntr::SingleScene::Stitched) &&
                         ntr::halves_wait_st(st::warp::course_name(st::warp::current_course()));
        gl_->begin(w, h);
        gl_->set_screen_filter(
            ntr::ScreenFilter(std::clamp(view.screen_filter, 0, ntr::kScreenFilterCount - 1)),
            float(std::clamp(view.filter_strength, 0, 100)) / 100.0f, single && single_.custom);
        gl_->set_upscaler(
            ntr::Upscaler(std::clamp(view.upscaler, 0, ntr::kUpscalerCount - 1)),
            ntr::clamp_upscaler_sharpness(view.upscaler_sharpness));
        s_.touch_bend = gl_->screen_bend();
        ntr::HintKeys hint_keys;  // (the key hints' controls, from the window's thread)
        ntr::HintHits hint_hits;  // (where this frame's key hints are)
        {
            std::lock_guard<std::mutex> lock(s_.hint_mutex);
            hint_keys = s_.hint_keys;
        }
        ntr::MovedPieces board_moved;  // (the menu board's corner buttons)
        ntr::OneCameraHud cam_hud;     // (the one-camera scene's HUD)
        if (single && single_.custom)  // (the menu board, the file select: drawn from layer renders)
            boards_.draw(*gl_, frame, single_, view.smooth, board_moved);
        bool far_drawn = false;
        if (seam) {  // (two-screen 3D as one picture; its first frame, before the 3D's layer render: the view's screen)
            if (!one_cam_.draw(*gl_, frame, single_, view.smooth, &cam_hud, single_seam_))
                gl_->screen(frame, ntr::seam_view().k, single_.picture, view.smooth, extra > 0,
                            layer_held(ntr::seam_view().k));
        } else if (far_view) {
            far_drawn = one_cam_.draw_view(*gl_, frame, single_, view.smooth);
        } else {
            one_cam_.not_drawn();
        }
        // (the panes, his single.c: the scene out of focus and darkened behind them, the 3D's a framed panel; the map
        // drawn on at full height, plain)
        const bool panes = single && single_.framed, map_pane = panes && single_.scene == ntr::SingleScene::Map;
        if (panes) {
            const int behind = frame.wide_layer == 1 ? 1 : 0;
            gl_->backdrop(frame, behind, {0, 0, float(w), float(h)}, 106.0f / 256.0f, layer_wide(behind), layer_held(behind));
        }
        // (the one camera, in every layout: the touch screen's 2D is over the whole window, OneCameraHud, and what goes on
        // it too, a boss's name on its banner)
        const ntr::Rect& flat = seam ? single_.hud : v.bottom;
        const int text_extra = single && ntr::plain_screens(single_.scene) ? 0 : extra;
        const float ui = std::max(1.0f, SDL_GetWindowDisplayScale(window_));
        if (v.top_shown && !single_seam_ && !far_drawn) {
            if (panes) gl_->framed_screen(frame, 0, v.top, float(h), 1.0f, extra > 0 && !map_pane, layer_held(0));
            else if (!(single && single_.custom)) gl_->screen(frame, 0, v.top, view.smooth, extra > 0, layer_held(0));
            const bool hud_top = text_extra > 0 && frame.wide_layer == 0;
            gl_->draw_hd_text(0, v.top, layer_wide(0) && !map_pane ? text_extra : 0, hud_top ? frame_hud.data() : nullptr,
                              hud_top ? frame_hud_count : 0);
        }
        if (v.bottom_shown && !(single && single_.touch_unseen) && !far_drawn) {
            if (!(single && single_.custom))
                gl_->screen(frame, 1, v.bottom, view.smooth, extra > 0, layer_held(1),
                            flute_single ? ntr::kFluteCropV0 : 0.0f, 1.0f);
            const ntr::HudMove* const hud_moves = text_extra > 0 ? touch_moves : nullptr;
            const int hud_move_count = text_extra > 0 ? touch_move_count : 0;
            if (!flute_single) {
                gl_->draw_hd_text(1, flat, layer_wide(1) ? text_extra : 0, hud_moves, hud_move_count);
            } else {  // (the flute's view shows the screen's lower part: its text placed on the whole screen, clipped)
                const float px = v.bottom.h / float(192 - ntr::kFluteCropY);  // (one DS line, in pixels)
                const ntr::Rect whole{v.bottom.x, v.bottom.y - float(ntr::kFluteCropY) * px, v.bottom.w, 192.0f * px};
                gl_->draw_hd_text(1, whole, layer_wide(1) ? extra : 0, hud_moves, hud_move_count, &v.bottom);
            }
            // (Single's file select: the top screen's words in the part of it drawn beside the list, not over the list)
            ntr::Rect fs_top, fs_shown;
            const bool fs_words = single && single_.scene == ntr::SingleScene::FileSelect && boards_.top_screen(fs_top, fs_shown);
            if (fs_words) gl_->draw_hd_text(0, fs_top, 0, nullptr, 0, &fs_shown);
            if (!v.top_shown && !fs_words && (view.subtitles || (single && map_message_.on())) && !(single && message_.shown)) {
                // (Single: a remark over the scene - Zelda's on the train - in a box of its own, at the top)
                gl_->draw_top_subtitles_on_bottom(v.bottom, layer_wide(1) ? extra : 0, ui,
                                                  single && single_.scene == ntr::SingleScene::Field ? -0.035f : 0.0f);
            }
            const int train_extra = layer_wide(1) ? extra : 0;
            const bool hints_lit = view.vehicle_hints && ntr::vehicle_hints_lit(ntr::screen_fade(frame, 1));
            if (hints_lit && net_hint_ && !hint_keys.vehicle.net.empty()) {  // (beside the clock's frame, DS x 80..176 at the bottom)
                const float s = v.bottom.h / 192.0f, mid = v.bottom.x + v.bottom.w / 2;
                ntr::draw_aim_hint(*gl_, v.bottom, {{hint_keys.vehicle.net, ntr::tr("Throw", "Lanzar")}}, {mid - 48 * s, v.bottom.y + 150 * s, 96 * s, 42 * s});
            }
            if (hints_lit && train_hints_ && train_lever_frames_ > 0 && !flute_single) {  // (the buttons' names beside the train's own controls)
                const float sx = v.bottom.w / (256.0f + 2.0f * float(train_extra)), sy = v.bottom.h / 192.0f;
                const ntr::Rect keep[3] = {
                    single ? (single_.mini_shown ? single_.mini : ntr::Rect{})
                           : ntr::Rect{float(ntr::pad::map_x.load()), float(ntr::pad::map_y.load()), float(ntr::pad::map_w.load()), float(ntr::pad::map_h.load())},
                    cannon_shown_ ? ntr::Rect{v.bottom.x + (cannon_x_ + float(train_extra)) * sx - 9 * sy, v.bottom.y + (cannon_y_ - 9) * sy, 18 * sy, 18 * sy} : ntr::Rect{},
                    s_.pointer_shown.load() && !cannon_shown_ ? ntr::Rect{v.bottom.x + (pointer_.x() + float(train_extra)) * sx - 9 * sy, v.bottom.y + (pointer_.y() - 9) * sy, 18 * sy, 18 * sy} : ntr::Rect{}};
                ntr::draw_vehicle_hints(*gl_, st::train::hint_spots(hint_keys.vehicle, train_.options().left_handed, train_switch_shown_, train_hud_.gear != st::train::kStop), v.bottom, train_extra,
                                        hud_moves, hud_move_count, keep, 3);
            }
            const ntr::AimHint aim_hint = !aim_active_ ? ntr::AimHint::None
                                          : one_.aiming() ? !aim_targeted_ ? ntr::AimHint::OneFree : targets_.chaining() ? ntr::AimHint::OneChain : ntr::AimHint::OneMark
                                          : !one_.active() && aim_targeted_ && targets_.chaining() ? ntr::AimHint::Chain : ntr::AimHint::None;
            if (view.vehicle_hints && aim_hint != ntr::AimHint::None)  // (what the buttons do: a boomerang's targets, the one button)
                ntr::draw_aim_hint(*gl_, v.bottom, ntr::aim_hint_parts(aim_hint, one_.active() && one_keys_.left() ? hint_keys.aim.with_left() : hint_keys.aim, s_.item_hold.load() == 1),
                                   single ? (single_.mini_shown ? single_.mini : ntr::Rect{})
                                          : ntr::Rect{float(ntr::pad::map_x.load()), float(ntr::pad::map_y.load()), float(ntr::pad::map_w.load()), float(ntr::pad::map_h.load())});
            if (!flute_single)
                draw_pointer(v.bottom, layer_wide(1) ? text_extra : 0, hint_keys, hud_moves, hud_move_count);
        }
        if (!flute_single) draw_vehicle_zones();  // (Top and peek too: controls without a touch picture)
        std::array<uint32_t, 6> flute_spots{};  // (the pipes' buttons, for a finger: pad_input.hpp)
        if (ntr::pad::flute_buttons.load() && s_.flute_buttons_ok.load() && !far_drawn) {
            const auto dev = st::flute_buttons::InputDevice(s_.flute_input_device.load());
            const auto fam = ntr::icons::Family(s_.flute_pad_family.load());
            const uint32_t pf = s_.flute_pad_face.load();
            const std::array<int, 4> pad_face = {int(pf & 0xFFu), int((pf >> 8) & 0xFFu), int((pf >> 16) & 0xFFu), int((pf >> 24) & 0xFFu)};
            const auto label_for = [&](int pipe) {
                return st::flute_buttons::pipe_label(pipe, dev, fam, pad_face, view.buttons, view.button_icons);
            };
            std::vector<ntr::ObjRect> top_objs, touch_objs;
            uint32_t oseq = 0;
            if (v.top_shown) st::touch_objs(0, top_objs, oseq);
            if (v.bottom_shown) st::touch_objs(1, touch_objs, oseq);
            // Section 3: replace known staff diamond notes with button badges (unknown notes keep the game's diamond).
            if (v.top_shown) {
                for (const st::flute_buttons::StaffNote& n : st::flute_buttons::collect_staff_notes(top_objs, 0)) {
                    const auto wp = st::flute_buttons::ds_to_window(v, 0, n.ds_x, n.ds_y, extra, frame.wide_layer, false);
                    if (!wp.visible) continue;
                    const float r = std::max(7.0f, 0.52f * n.ds_size * std::min(wp.scale_x, wp.scale_y));
                    st::flute_buttons::draw_badge(*gl_, wp.x, wp.y, r, label_for(n.pipe), n.state, 1.0f, true);
                }
            }
            if (v.bottom_shown) {
                for (const st::flute_buttons::StaffNote& n : st::flute_buttons::collect_staff_notes(touch_objs, 1)) {
                    const auto wp = st::flute_buttons::ds_to_window(v, 1, n.ds_x, n.ds_y, extra, frame.wide_layer, flute_single);
                    if (!wp.visible) continue;
                    const float r = std::max(7.0f, 0.52f * n.ds_size * std::min(wp.scale_x, wp.scale_y));
                    st::flute_buttons::draw_badge(*gl_, wp.x, wp.y, r, label_for(n.pipe), n.state, 1.0f, true);
                }
            }
            // Section 5: buttons on the pipes (only while the pipes' sprites are visible and no lesson text box is up).
            if (s_.flute_active.load() && !s_.flute_text_box.load() && st::flute_buttons::has_pipe_sprites(top_objs, touch_objs)) {
                // (a pipe hops into the upper screen as it sounds: its button stays on the touch screen)
                const bool below = v.bottom_shown && st::flute_buttons::any_pipe_visible(st::flute_buttons::find_touch_pipe_spots(touch_objs));
                if (v.top_shown && !below) {
                    for (const st::flute_buttons::PipeSpot& sp : st::flute_buttons::find_upper_pipe_spots(top_objs)) {
                        if (!sp.visible) continue;
                        const auto wp = st::flute_buttons::ds_to_window(v, 0, sp.ds_x, sp.ds_y, extra, frame.wide_layer, false);
                        if (!wp.visible) continue;
                        const float r = std::max(7.0f, 9.0f * std::min(wp.scale_x, wp.scale_y));
                        st::flute_buttons::draw_badge(*gl_, wp.x, wp.y, r, label_for(sp.pipe));
                    }
                }
                if (v.bottom_shown) {
                    // (played by touch the buttons are for a finger: larger)
                    const float ds_r = dev == st::flute_buttons::InputDevice::Touch ? 12.0f : 9.0f;
                    const auto spots = st::flute_buttons::find_touch_pipe_spots(touch_objs, 24.0f, ds_r);
                    for (const st::flute_buttons::PipeSpot& sp : spots) {
                        if (!sp.visible) continue;
                        const auto wp = st::flute_buttons::ds_to_window(v, 1, sp.ds_x, sp.ds_y, extra, frame.wide_layer, flute_single);
                        if (!wp.visible) continue;
                        const float scale = std::min(wp.scale_x, wp.scale_y);
                        st::flute_buttons::draw_badge(*gl_, wp.x, wp.y, std::max(7.0f, ds_r * scale), label_for(sp.pipe));
                        flute_spots[size_t(sp.pipe)] = uint32_t(std::max(1.0f, wp.x)) << 16 | (uint32_t(wp.y) & 0xFFFFu);
                        ntr::pad::flute_spot_reach = int(18.0f * scale);  // (half the way to the next pipe)
                    }
                }
            }
            // Section 4: song stone bubbles while listening, and the short row above the flute while playing back.
            if (v.bottom_shown) {
                for (const st::flute_buttons::StoneBubble& b : stone_tracker_.bubbles()) {
                    const auto wp = st::flute_buttons::ds_to_window(v, 1, b.ds_x, b.ds_y, extra, frame.wide_layer, flute_single);
                    if (!wp.visible) continue;
                    const float r = std::max(7.0f, 0.5f * b.ds_size * std::min(wp.scale_x, wp.scale_y));
                    st::flute_buttons::draw_badge(*gl_, wp.x, wp.y, r, label_for(b.pipe), st::flute_buttons::NoteState::Normal, b.alpha, false);
                }
                if (stone_tracker_.show_row()) {
                    st::flute_buttons::draw_stone_row(*gl_, v, stone_tracker_.row_notes(), extra, frame.wide_layer, flute_single, label_for);
                }
            }
        }
        for (size_t i = 0; i < flute_spots.size(); i++) ntr::pad::flute_spots[i] = flute_spots[i];
        if (single && single_hints_ && !s_.menu_bar_open.load())  // (the key hints beside the minimap: "Map", "Hide")
            ntr::draw_mini_hints(*gl_, single_, view.minimap, hint_keys, hint_hits,
                                  (single_.mini_shown ? hint_fade_.shown() : 1.0f) * ntr::mini_hints_light(frame, single_.mini_shown),
                                  view.minimap_hints, corner_item_.rect(v.bottom, layer_wide(1) ? text_extra : 0, touch_moves, touch_move_count),
                                  mini_fade_.aside());
        if (single && single_.scene == ntr::SingleScene::Peek) {  // (the map peek: the big map over the darkened scene)
            gl_->fill({0, 0, float(w), float(h)}, 0x6E000000u);
            ntr::draw_single_minimap(*gl_, frame, single_.mini, view.subtitles, float(h), 1.0f);
            const float uh = std::min(float(h), float(w) * 0.75f), hh = uh * 0.062f, m = uh * 0.02f;  // (a phone held upright; "Back", in its corner)
            const float bw = ntr::hint_pill(*gl_, 0, 0, hh, hint_keys.map, "Back", 1, false);
            const ntr::Rect r = ntr::peek_back_rect(single_.mini, float(w), float(h), bw, hh, m);
            if (bw > 0) ntr::hint_pill(*gl_, r.x, r.y, hh, hint_keys.map, "Back", 0.9f), hint_hits.add(r, ntr::HintAction::Map);
        }
        {
            std::lock_guard<std::mutex> lock(s_.hint_mutex);
            s_.hint_hits = hint_hits;
            // (not the big map of the peek: a tap on that closes it; nor the map while it is out of the way for the aim or an
            // answer: the press is theirs)
            const bool mini_aside = single_.scene == ntr::SingleScene::Field && mini_fade_.aside();
            s_.single_mini = single && single_.mini_shown && single_.scene != ntr::SingleScene::Peek && !mini_aside
                                 ? single_.mini : ntr::Rect{};
            s_.single_moved = board_moved;
            s_.single_hud = cam_hud;
        }
        if (single && message_.shown && single_.scene == ntr::SingleScene::Field)  // (the other screen's message box)
            ntr::draw_message_box(*gl_, frame, message_.job, message_.cut, message_.place(single_.picture), view.smooth,
                                  layer_wide(0) ? extra : 0);
        if (single && single_.title_words) {  // (the title: "Press <Start> to start", the copyright)
            ntr::TitlePrompt prompt;
            {
                std::lock_guard<std::mutex> lock(s_.title_mutex);
                prompt.key = s_.title_key;
            }
            if (prompt.key.empty()) prompt = {"Tap to start", "", ""};
            // (A soft band behind the prompt: the DS's own banner is still under it. Not yet checked against a
            // recording.)
            ntr::draw_title_words(*gl_, single_, prompt, ntr::kTitleColoursST, "\xC2\xA9 2009 Nintendo",
                                  double(SDL_GetTicks()) / 1000.0, single_.scene == ntr::SingleScene::TitleJoined);
        }
        // The minimap: the screen not shown, small, where the phone's pad put it (ntr::pad::map_*), like a game's
        // corner map. The same picture as that screen would show, kept to its own shape inside the rectangle.
        // (Hidden while the game shows no HUD for half a second: cutscenes. DsPad hides its frame too. But Spirit Tracks
        // slides its Menu button away while Link moves, so while the player moves him, by the stick, the D-pad or the
        // touch screen, and for a second after, a missing HUD is not a cutscene: the minimap stayed hidden while running.)
        // (A touch counts only when held a quarter second, as when the stylus walks Link: a tap that moves a cutscene's
        // text on does not bring the minimap back.)
        map_touch_frames_ = s_.touching.load() ? std::min(map_touch_frames_ + 1, 1000) : 0;
        const bool moving = map_touch_frames_ >= 15 || std::abs(s_.stick_x.load()) > 150 || std::abs(s_.stick_y.load()) > 150 ||
                            (s_.held.load() & (ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight)) != 0;
        map_input_quiet_ = moving ? 0 : std::min(map_input_quiet_ + 1, 1000);
        // (PC: the edit mode keeps it shown, map_hot 2: it cannot vanish while it is moved. The phone never sets it.)
        const bool map_editing = ntr::pad::map_hot.load() == 2;
        // (Not while engine A - the screen with the 3D, wide_layer - is the one the minimap shows: the HUD check reads
        // engine A's sprites, so with engine A moved to the screen not shown it finds no HUD there and takes any such
        // scene for a cutscene, as Phantom Hourglass's fishing log did. A cutscene drawn on that screen is better shown
        // small than not at all.)
        // (dual_still_: engine A has stayed there. Two-screen 3D moves it every frame, and without widescreen dual_3d_
        // does not see that: the minimap would flicker.)
        const int map_layer = v.top_shown == v.bottom_shown ? -1 : v.top_shown ? 1 : 0;
        const bool a_on_map = !dual_3d_ && dual_still_ >= 4 && map_layer >= 0 && frame.wide_layer == map_layer;
        // (Nor while the game has that screen black: an open letter, whose first words the black box covered.)
        const bool map_black = map_blank_.frame(map_layer < 0 ? 1.0f : ntr::screen_fade(frame, map_layer), count_game_frame);
        // (Nor over a scene's "Skip" - scene_skip.hpp - where that screen is the one shown.)
        const bool map_off = ((frame.hud_absent >= 30 && map_input_quiet_ >= 60 && !a_on_map) || map_black ||
                              (scene_skip_.up() && v.bottom_shown)) && !map_editing;
        ntr::pad::map_hidden.store(map_off || dual_3d_ || two_displays || flute_single || single);  // (two displays: each shows its screen)  // (two-screen 3D: both screens are shown, joined)
        if (single && single_.mini_shown && single_.scene == ntr::SingleScene::Field) {
            // The Single layout's minimap (single_draw.hpp, its HD text with it), at the picture's top
            // right, under the item icon.
            // (it makes room for the action prompt, the aim and answers: MiniMapFade)
            if (count_game_frame) {
                const float px = v.bottom.w / (256.0f + 2.0f * float(extra)), py = v.bottom.h / 192.0f;
                auto over = ntr::MiniMapFade::Clear;
                if (prompt_.on && ntr::MiniMapFade::hides(single_.mini, float(h), v.bottom.x + (prompt_.x + float(extra)) * px,
                                                          v.bottom.y + prompt_.y * py, 1.0f, 2.0f))
                    over = ntr::MiniMapFade::Under;
                if (aim_active_ || choice_.active) over = ntr::MiniMapFade::Aside;
                // (a place's or a boss's name, an answer: the map and its key hints step aside for the words)
                std::vector<st::TextBox> words;
                st::text_boxes(1, words);
                const bool named = ntr::text_over_map(single_, v.bottom, float(extra), words);
                if (named) over = ntr::MiniMapFade::Aside;
                mini_fade_.frame(over);
                // (the hints go and come back with the map)
                hint_fade_.frame(over == ntr::MiniMapFade::Aside ? over : ntr::MiniMapFade::Clear);
            }
            ntr::draw_single_minimap(*gl_, frame, single_.mini, view.subtitles || map_message_.on(), float(h),
                                     mini_fade_.now() * ntr::master_fade(frame, ntr::engine_of_screen(0, frame.wide_layer)));
        }
        if (single && single_hints_ && !on_train_)  // (the Tears of Light and small keys, which the DS has on the map screen)
            st::showcase::draw_counts(*gl_, s_.adventure_art, showcase_uploaded_,
                                      st::showcase::read_counts([this](uint32_t a) { return rt_->peek32(a); }), v.bottom,
                                      v.bottom.w / (256.0f + 2.0f * float(extra)), v.bottom.h / 192.0f,
                                      ntr::master_fade(frame, ntr::engine_of_screen(1, frame.wide_layer)));
        if (!single && !flute_single && v.top_shown != v.bottom_shown && !two_displays && ntr::pad::map_w.load() > 0 && ntr::pad::map_h.load() > 0 && !map_off) {
            const int layer = v.top_shown ? 1 : 0;
            const int layer_extra = layer_wide(layer) ? extra : 0;
            const float aspect = (256.0f + 2.0f * float(layer_extra)) / 192.0f;
            const float bx = float(ntr::pad::map_x.load()), by = float(ntr::pad::map_y.load());
            const float bw = float(ntr::pad::map_w.load()), bh = float(ntr::pad::map_h.load());
            ntr::Rect r{bx, by, bw, bh};
            if (bw / bh > aspect) r.w = bh * aspect, r.x = bx;  // (anchored to the corner it sits in: left and bottom)
            else r.h = bw / aspect, r.y = by + bh - r.h;
            // A text box under it (dialogue, a choice): the minimap goes up, just above the highest such box.
            // (Not in the PC's edit mode: it stays where it is being put.)
            if (map_editing) map_lift_ = {}, ntr::pad::map_dy.store(0);
            else {
                const ntr::Rect& main_r = v.top_shown ? v.top : v.bottom;
                const int main_layer = v.top_shown ? 0 : 1;
                const int main_extra = layer_wide(main_layer) ? extra : 0;
                const float mx = main_r.w / (256.0f + 2.0f * float(main_extra)), my = main_r.h / 192.0f;
                std::vector<st::TextBox> boxes;
                st::text_boxes(main_layer, boxes);
                float bottom = r.y + r.h;
                for (const st::TextBox& b : boxes) {
                    const float x0 = main_r.x + (b.x0 + float(main_extra)) * mx, x1 = main_r.x + (b.x1 + float(main_extra)) * mx;
                    const float y0 = main_r.y + b.y0 * my, y1 = main_r.y + b.y1 * my;
                    if (x0 < r.x + r.w && x1 > r.x && y0 < bottom && y1 > r.y) bottom = std::min(bottom, y0 - 6.0f);
                }
                const float dy = map_lift_.frame(std::min(0.0f, std::max(bottom - r.h, 0.0f) - r.y), count_game_frame);
                r.y += dy;
                ntr::pad::map_dy.store(int(std::lround(dy)));
            }
            gl_->screen(frame, layer, r, view.smooth, extra > 0, layer_held(layer));
            const bool hud = layer_extra && layer == frame.wide_layer;
            // (Top text on touch, the top screen here: its dialogue box taken out, its words being the subtitles;
            // else its text, so no speech bubble is left empty. The atlas only grows, so two sizes cost no rebuild.
            // The box's place is in the screen's DS 256 pixels, the middle of a wide picture.)
            const float ds_w = r.w * 256.0f / (256.0f + 2.0f * float(layer_extra));
            const ntr::Rect ds{r.x + (r.w - ds_w) / 2, r.y, ds_w, r.h};
            if (!(layer == 0 && view.subtitles && ntr::hide_relocated_boxes(*gl_, frame, ds, view.smooth, &r)))
                gl_->draw_hd_text(layer, r, layer_extra, hud ? frame_hud.data() : nullptr, hud ? frame_hud_count : 0);
#ifndef __ANDROID__
            ntr::minimap_frame(*gl_, r, ntr::pad::map_hot.load(), float(w), float(h), ui,
                               hint_keys.place);  // (the phone's pad draws its own)
#endif
        }
        // Frames per second: the game's frames shown, counted over a second.
        if (count_game_frame) fps_frames_++;
        if (save_flow_.dialog_open() || save_flow_.toast_visible()) ntr::draw_save_overlay(*gl_, w, h, save_flow_);
        fps_pictures_++;
        if (count_game_frame) if (const uint64_t now = SDL_GetTicks(); now - fps_since_ >= 1000) {
            ntr::pad::game_fps10 = int(fps_frames_ * 10000 / (now - fps_since_));
            ntr::pad::picture_fps10 = int(fps_pictures_ * 10000 / (now - fps_since_));
            fps_frames_ = fps_pictures_ = 0;
            fps_since_ = now;
        }
        // `ui` is already computed above for subtitle scaling.
        if (ntr::pad::fps.load()) {  // (the PC menu, F4 and the phone menu all set it)
            char text[16];
            std::snprintf(text, sizeof text, "%d.%d", ntr::pad::game_fps10.load() / 10, ntr::pad::game_fps10.load() % 10);
            // In a corner of the picture (not of the window: on the phone its bars hold the controls).
            ntr::Rect pic = v.top_shown ? v.top : v.bottom;
            if (v.top_shown && v.bottom_shown) {
                const float x1 = std::max(v.top.x + v.top.w, v.bottom.x + v.bottom.w);
                const float y1 = std::max(v.top.y + v.top.h, v.bottom.y + v.bottom.h);
                pic.x = std::min(v.top.x, v.bottom.x), pic.y = std::min(v.top.y, v.bottom.y);
                pic.w = x1 - pic.x, pic.h = y1 - pic.y;
            }
            const float size = 12 * ui, bw = size * float(std::strlen(text)) + 8 * ui, bh = size + 8 * ui;
            const int corner = ntr::pad::fps_corner.load();
            const float bx = (corner & 1) ? pic.x + pic.w - bw - 4 * ui : pic.x + 4 * ui;
            const float by = (corner & 2) ? pic.y + pic.h - bh - 4 * ui : pic.y + 4 * ui;
            gl_->fill({bx, by, bw, bh}, 0xA0000000);
            gl_->text(bx + 4 * ui, by + 4 * ui, size, text, 0xFFFFFFFF);
        }
        auto* br_ptr = s_.boss_rush.load(std::memory_order_relaxed);
        if (s_.sandboxed.load() && !(br_ptr && br_ptr->is_active())) {  // Developer: the game is on the sandbox's save, not the player's (hidden during Boss Rush)
            const char* const label = "DEV SANDBOX SAVE";
            const float size = 12 * ui, bw = size * float(std::strlen(label)) + 12 * ui, bh = size + 8 * ui;
            const float bx = (float(w) - bw) / 2, by = 6 * ui;  // (top centre: the phone's buttons are in the corners)
            gl_->fill({bx, by, bw, bh}, 0xE0A03000u);
            gl_->text(bx + 6 * ui, by + 4 * ui, size, label, 0xFFFFFFFFu);
        }
        if (s_.debug_overlay.load()) {  // Developer: live info, top left of the window, and the wide screen outlined
            const char* const renderers[] = {"Software", "Compute", "OpenGL"};
            const char* const wides[] = {"", "16:9", "21:9", "16:10"};
            const char* const speeds[] = {"1x", "2x", "4x", "max"};
            char line[160];
            std::vector<std::string> lines;
            std::snprintf(line, sizeof line, "%s %dx  wide %s  layer %s", renderers[!view.gpu ? 0 : view.compute ? 1 : 2],
                          view.gpu ? view.scale : 1, extra > 0 ? wides[std::clamp(view.wide_mode, 1, 3)] : "off",
                          !extra ? "-" : frame.wide_layer == 0 ? "top" : "bottom");
            lines.push_back(line);
            std::snprintf(line, sizeof line, "%d.%d fps  frame %.1f ms  game %.1f ms  speed %s%s", ntr::pad::game_fps10.load() / 10,
                          ntr::pad::game_fps10.load() % 10, debug_total_ms_, debug_game_ms_, speeds[std::clamp(s_.debug_speed.load(), 0, 3)],
                          s_.debug_hold.load() ? "  PAUSED" : "");
            lines.push_back(line);
            ntr::game::dev_tools()->overlay_lines(lines);  // (the game's own lines, st_dev.cpp)
            lines.push_back(s_.debug_about);
            ntr::dev::draw_overlay(*gl_, lines, float(w), float(h), ui);  // (wrapped to fit the window)
            const auto outline = [&](const ntr::Rect& r, uint32_t argb) {
                const float t = 2 * ui;
                gl_->fill({r.x, r.y, r.w, t}, argb);
                gl_->fill({r.x, r.y + r.h - t, r.w, t}, argb);
                gl_->fill({r.x, r.y, t, r.h}, argb);
                gl_->fill({r.x + r.w - t, r.y, t, r.h}, argb);
            };
            if (v.top_shown && extra > 0 && frame.wide_layer == 0) outline(v.top, 0xC000C0FFu);
            if (v.bottom_shown && extra > 0 && frame.wide_layer == 1) outline(v.bottom, 0xC000C0FFu);
        }
        if (auto* br = s_.boss_rush.load(std::memory_order_relaxed)) {
            if (auto* brui = s_.boss_rush_ui.load(std::memory_order_relaxed)) {
                brui->draw(*gl_, *br, float(w), float(h), v.top_shown && v.bottom_shown, SDL_GetTicks());
            }
        }
        if (const std::string note = s_.current_note(); !note.empty())  // "Saved to slot 3"
            ntr::notice::draw(*gl_, float(w), float(h), ui, note, ntr::notice::kRails);
        if (const float white = travel_.white(); white > 0)  // (fast travel: until the game's own white)
            gl_->fill({0, 0, float(w), float(h)}, uint32_t(white * 255.0f) << 24 | 0xFCFCFCu);  // (as white as the DS gets)
        if (quick_wheel_.is_open()) {
            st::showcase::draw_wheel(*gl_, s_.adventure_art, showcase_uploaded_, quick_wheel_, quick_wheel_slots_, w, h, hint_keys.menu);
            if (!wheel_shot_.empty()) {  // (a scripted run's picture of it: the window)
                std::vector<uint32_t> px;
                int sw = 0, sh = 0;
                if (gl_->read_window(px, sw, sh) && !ntr::write_png(wheel_shot_, px.data(), sw, sh))
                    std::fprintf(stderr, "screenshot: cannot write %s\n", wheel_shot_.c_str());
                wheel_shot_.clear();
            }
        }
        if (s_.adventure_open.load())
            st::showcase::draw(*gl_, s_.adventure_art, showcase_uploaded_, showcase_, showcase_inv_, showcase_scene_, w,
                               h, hint_keys.menu);
#ifndef __ANDROID__
        if (menu_open) {
            // The slots' pictures, read again when a slot changed. (On a thread of its own, as the trophy icons below: this
            // one is the game's, and waiting for a slow disk here would stop the game and the menu.)
            if (const int version = s_.states_version.load(); version != thumbs_version_ && !slots_read_.busy()) {
                thumbs_version_ = version;
                slots_read_.start([dir = s_.state_dir] { return read_slots(dir); });
            }
            if (SlotFiles read; slots_read_.take(read)) {
                times_ = read.times, latest_slot_ = read.latest, resume_time_ = read.resume;
                for (int i = 0; i < kCards; i++)
                    if (!read.pixels[size_t(i)].empty()) gl_->set_thumbnail(i, read.pixels[size_t(i)].data());
            }
            // The menu's pictures from the ROM: given to the presenter once (rom_art.hpp).
            if (!menu_art_ready_) {
                menu_art_ready_ = true;
                for (int i = 0; i < ntr::kArtSlots; i++) {
                    const ntr::RomPicture& pic = s_.menu_pictures.slot[size_t(i)];
                    if (pic.empty()) continue;
                    gl_->set_ui_image(i, pic.w, pic.h, pic.argb.data());
                    menu_art_.w[size_t(i)] = pic.w, menu_art_.h[size_t(i)] = pic.h;
                }
                menu_art_.section = s_.menu_pictures.section;
            }
            menu.open = true;
            ntr::MenuState ms{view.layout, view.gpu, view.scale, view.smooth, view.fps, view.fullscreen, s_.gpu_failed.load(),
                             view.autosave_card ? kSlots + view.autosave_card : view.slot, times_};
            ms.fps_corner = view.fps_corner;
            ms.resume_time = resume_time_;
            ms.latest_slot = latest_slot_;
            ms.stick = view.stick;
            ms.wide = view.wide;
            ms.wide_mode = view.wide_mode;
            ms.textures = view.tex_filter;
            ms.link_clothes = view.link_clothes;
            ms.link_clothes_ok = s_.link_clothes_ok;
            ms.fixes = view.fixes;
            ms.frame_rate = view.frame_rate;
            ms.interp = view.frame_rate > 0 || view.interp;
            ms.vsync = view.vsync;
            ms.smooth_cuts = view.smooth_cuts;
            ms.stretch = view.stretch;
            ms.cinema_bars = view.cinema_bars;
            ms.cinema_dof = view.cinema_dof;
            ms.rt_light = view.rt_light;
            ms.contact_shadows = view.contact_shadows;
            ms.glow = view.glow;
            ms.screen_filter = view.screen_filter;
            ms.filter_strength = view.filter_strength;
            ms.upscaler = view.upscaler;
            ms.upscaler_sharpness = view.upscaler_sharpness;
            ms.link_outfit = view.link_outfit, ms.link_outfit_ok = s_.link_outfit_ok.load();
            ms.master_volume = view.master_volume;
            ms.music_volume = view.music_volume;
            ms.sfx_volume = view.sfx_volume;
            ms.beep_volume = view.beep_volume;
            ms.mute_background = view.mute_background;
            ms.audio_mode = pt::remaster::audio::audioMode(view.audio);
            ms.audio_quality = pt::remaster::audio::audioQuality(view.audio);
            ms.music = int(view.audio.music);
            ms.music_made = ntr::pad::music_made, ms.music_all = ntr::pad::music_all;
            ms.compute = view.compute;
            ms.hd_text = view.hd_text;
            ms.subtitles = view.subtitles;
            ms.button_text = view.button_text;
            ms.button_icons = view.button_icons;
            ms.button_text_rules = st::dialogue::has_rules();  // (no rules yet: no row; st_dialogue_rules.cpp)
            ms.action_prompt = view.action_prompt;
            ms.prompt_style = view.prompt_style;
            ms.zelda_move = view.zelda_move, ms.zelda_ok = s_.zelda_ok.load();
            ms.minimap = view.minimap, ms.minimap_hints = view.minimap_hints, ms.vehicle_hints = view.vehicle_hints;
            ms.one_camera = view.one_camera, ms.single_one_camera = view.single_one_camera;
            ms.buttons = view.buttons;
            ms.pad_face = menu.pad_face, ms.pad_family = menu.pad_family;
            ms.pad_play = view.pad_play;
            ms.lock_on = view.lock_on;
            ms.train = view.train;
            ms.train_speed = view.train_speed;
            ms.pad_mode = view.pad_mode;
            ms.pointer_speed = view.pointer_speed;
            ms.virtual_stylus = view.virtual_stylus;
            ms.choice_select = view.choice_select;
            ms.start_hold = view.start_hold;
            ms.free_cam = view.free_cam;
            ms.adventure_menu = view.adventure_menu;
            ms.aim_mode = view.aim_mode;
            ms.aim_speed = view.aim_speed;
            ms.item_hold = view.item_hold;
            ms.text_speed = view.text_speed;
            ms.dizziness = view.dizziness;
            ms.cannon_assist = view.cannon_assist;
            ms.quick_cycle = view.quick_cycle;
            ms.wheel_cycle = view.wheel_cycle;
            ms.auto_duet = view.auto_duet;
            ms.auto_blow = view.auto_blow;
            ms.flute_buttons = view.flute_buttons;
            ms.flute_buttons_ok = s_.flute_buttons_ok.load();
            ms.flute_song = s_.menu_flute_song;
            ms.rom_patched = s_.rom_patched;
            ms.unpaced = ntr::pad::unpaced.load();
            ms.language = view.language;
            ms.clock = view.clock;
            ms.clock_days = view.clock_days;
            ms.menu_pause = view.menu_pause;
            ms.autosave = view.autosave;
            ms.mouse = view.mouse;
            ms.mouse_cursor = view.mouse_cursor;
            ms.dev_tab = view.dev;
            ms.europe = s_.europe;
            {
                std::lock_guard<std::mutex> lock(s_.dev_menu_mutex);
                ms.dev = s_.dev_menu.dev;
            }
            ms.game = ntr::MenuGame::SpiritTracks;
#ifdef ST_BUILD_LABEL
            ms.build = ST_BUILD_LABEL;
#endif
            ms.rom_name = s_.rom_name;
            const int layer = view.layout == Layout::Top ? 0 : 1;  // the screen the player looks at
            menu.draw(*gl_, ms, float(w), float(h), ui, menu_art_, SDL_GetTicks(),
                      [&](int slot, const ntr::Rect& r) { gl_->thumbnail(slot, layer, r); }, &menu_motion_);
        } else {
            menu_motion_ = {};
        }
#else
        (void)menu_open;
#endif
        const uint64_t drawn = SDL_GetTicks();
        if (record_now_) {  // (--record-opening: the launcher's video of it)
            std::vector<uint32_t> px;
            int sw = 0, sh = 0;
            if (gl_->read_window(px, sw, sh)) recorder_.add(px, sw, sh);
            record_now_ = false;
        }
        if (!window_shot_.empty()) {  // (a scripted run's picture of the window)
            std::vector<uint32_t> px;
            int sw = 0, sh = 0;
            if (gl_->read_window(px, sw, sh) && !ntr::write_png(window_shot_, px.data(), sw, sh))
                std::fprintf(stderr, "screenshot: cannot write %s\n", window_shot_.c_str());
            window_shot_.clear();
        }
        // VSync: on or off as the menu has it, and off while the game runs free of the clock.
        const double refresh = s_.refresh_hz.load();
        swaps_.set_refresh(refresh);
        gl_->set_vsync(swap_watch_.waits(ntr::vsync_waits(view.vsync, runs_free() || s_.debug_speed.load() != 0, refresh),
                                         s_.window_focus.load(), gl_->last_swap_ms() / 1000.0, 1.0 / swaps_.hz(),
                                         seconds(std::chrono::steady_clock::now())));
        if (gl_->vsync()) swaps_.shown(seconds(std::chrono::steady_clock::now()));
        swap_at_ = picture_at_, swap_due_ = true;
        if (swap_later_) gl_->flush();
        else hand_over();
        // (a picture that held the game up: which part of it did)
        if (const uint64_t now = SDL_GetTicks(); now - draw_began > 500)
            std::fprintf(stderr, "video: a picture took %d ms (drawing %d, handing it over %d; menu %s)\n", int(now - draw_began),
                         int(drawn - draw_began), int(now - drawn), menu_open ? "open" : "closed");
    }

    // Runs at the DS's 59.83 frames a second (unless unpaced, by --unpaced or the menu's developer option, or
    // fast-forwarding).
    void pace() {
        using clock = std::chrono::steady_clock;
        const auto now = clock::now();
        // This frame's work (emulating and drawing) ran from the end of the last wait until now: tell Android, so it
        // keeps the cores fast enough for the deadline (perf_hint.hpp). Not during fast-forward or a pause.
        perf_hint_.start(int64_t(kFrameSeconds * 1e9));
        fast_cores_.frame();  // (and off the phone's small cores: fast_cores.hpp)
        if (work_start_.time_since_epoch().count() != 0 && !s_.paused.load() && !s_.fast_forward.load())
            perf_hint_.report(std::chrono::duration_cast<std::chrono::nanoseconds>(now - work_start_).count());
        if (runs_free()) {
            next_ = now;
            work_start_ = clock::now();
            perf_end_ = {};
            return;
        }
        const int speed = s_.debug_speed.load() == 2 ? 4 : s_.debug_speed.load() == 1 ? 2 : 1;  // (developer: 2x, 4x)
        const auto period = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>((locked_ ? panel_.frame : kFrameSeconds) / speed));
        if (next_.time_since_epoch().count() == 0 || now - next_ > std::chrono::milliseconds(100)) next_ = now;
        const auto frame_start = next_;
        next_ += period;
        // (the frame's start drawn slowly onto the refresh)
        if (locked_) next_ -= std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(std::clamp(panel_.phase * 0.05, -0.0002, 0.0002)));
        const bool late = next_ <= now;
        if (!locked_ && display_hz_ > 0 && speed == 1 && gl_ && have_last_ && !s_.paused.load()) present_between(frame_start, now);
        const auto wake = clock::now();
        if (next_ > wake) SDL_DelayPrecise(uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(next_ - wake).count()));
        work_start_ = clock::now();
        // The frame timing log: this frame from the end of the last one's wait to the end of its own.
        if (perf_end_.time_since_epoch().count() != 0 && !s_.paused.load()) {
            perf_.wait = late ? 0.0 : std::chrono::duration<double, std::milli>(work_start_ - now).count();
            perf_.total = std::chrono::duration<double, std::milli>(work_start_ - perf_end_).count();
            perf_.late = late;
            ntr::perf::frame(perf_);
            debug_total_ms_ = perf_.total, debug_game_ms_ = perf_.game;
        }
        perf_end_ = work_start_;
        // Developer pause (F10) and frame advance (F7): the game thread waits here, between frames.
        if (s_.debug_hold.load()) {
            while (s_.debug_hold.load() && !s_.debug_step.exchange(false) && !s_.quit.load()) SDL_Delay(5);
            next_ = {}, perf_end_ = {};  // (the time paused is not a slow frame)
        }
        // Pause in this menu: the game waits here while the menu is open, its last picture drawn again with the menu
        // over it (still inside on_frame, so the frame's pictures are the runtime's still).
        // A state saved or loaded from the menu, or a save under way, lets the game run on to do it.
        const auto hold = [this] {
            return ((ntr::pad::menu_hold.load() && !(gl_ && gl_->lost())) || s_.br_ui_blocks.load(std::memory_order_relaxed)) &&
                   !s_.quit.load() && !s_.paused.load() && !save_slot_ && !load_slot_ &&
                   !s_.state_save.load() && !s_.state_load.load() && !s_.restart.load();
        };
        if (hold() && have_last_) {
            while (hold()) {
                if (gl_) draw(last_, false);
                SDL_Delay(gl_ ? 1 : 16);
            }
            next_ = {}, perf_end_ = {};
        }
    }

    // No wait between frames: unpaced (testing), fast-forward, the developer's fastest speed.
    bool runs_free() const {
        return unpaced_ || ntr::pad::unpaced.load() || s_.fast_forward.load() || s_.debug_speed.load() == 3;
    }

    static double seconds(std::chrono::steady_clock::time_point t) {
        return std::chrono::duration<double>(t.time_since_epoch()).count();
    }

    // How far into the emulated frame being shown it is now (0 to 1): the moment of a picture, for render_between().
    double frame_x() const {
        if (next_.time_since_epoch().count() == 0) return 0;
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - next_).count();
        return std::clamp(s / kFrameSeconds, 0.0, 1.0);
    }

    // Draws a picture of the frame `x` (0 to 1) of a frame after it began. At 120-240 Hz (VideoSettings::display_rate)
    // every picture, the first of a frame too, has its 3D from render_between(), so the 3D is always the same time
    // behind; otherwise the frame as it is.
    void present(const ntr::Frame& frame, double x, bool game_frame) {
        const bool display_rate = rt_ && rt_->video().display_rate;
        const unsigned tex = !display_rate ? 0 : dual_3d_ ? dual_picture(frame, x, game_frame) : rt_->render_between(x);
        if (!tex) {
            draw(frame, game_frame);
            return;
        }
        ntr::Frame between = frame;
        between.gl_texture = tex;
        between.no_3d = false;
        draw(between, game_frame);
    }

    // Two-screen 3D at the display's rate: the game draws the two screens in turn, a frame each. The screen of this frame
    // gets its picture now, and the one for the same moment of the next frame, when its 2D is the other screen's; that
    // screen shows what was kept for it the frame before. Returns this frame's screen, or 0 (as the emulated frame has it).
    unsigned dual_picture(const ntr::Frame& frame, double x, bool game_frame) {
        dual_slot_ = game_frame ? 0 : dual_slot_ + 1;
        if (frame.wide_layer != 0 && frame.wide_layer != 1) return 0;
        const int slot = std::min(dual_slot_, ntr::GlPresenter::kAhead - 1);
        if (game_frame) gl_->forget_ahead(frame.wide_layer);
        // (one camera for both screens has only the one's 3D: the seam camera)
        if (ffcc_seam_k >= 0) return gl_->forget_ahead(0), gl_->forget_ahead(1), 0u;
        gl_->hold_ahead(1 - frame.wide_layer, slot);
        ntr::Frame ahead = frame;
        // (the second display shows only a frame's first picture: panel_present)
        if (slot > 0 && locked_ && ntr::second::active() && ntr::second::layer() == frame.wide_layer) return 0;
        ahead.gl_texture = rt_->render_dual((1.0 + x) / 2);
        if (ahead.gl_texture) gl_->keep_ahead(ahead, slot);
        return rt_->render_dual(x / 2);
    }
    int dual_slot_ = 0;  // which picture of the frame is being drawn

    // In step with the panel (panel_clock.hpp): all of the frame's pictures now, each for its refresh. False: the
    // panel's refresh does not suit, or is not known (a PC): present() and present_between() by the clock.
    bool panel_present(const ntr::Frame& frame) {
        const bool was_locked = locked_;
        locked_ = false;
        const ntr::PanelRefresh panel{ntr::pad::panel_at.load(), ntr::pad::panel_every.load()};
        if (display_hz_ > 0 && gl_ && !runs_free() && s_.debug_speed.load() == 0 && next_.time_since_epoch().count()) {
            using clock = std::chrono::steady_clock;  // (CLOCK_MONOTONIC, as the panel's)
            const auto ns = [](clock::time_point t) { return int64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count()); };
            // The wait grows on a phone that shows its pictures late. (Not with a second display in use: it takes a picture
            // for every two refreshes, the even ones.)
            const bool two = ntr::second::active();
            const ntr::second::Shown shown = ntr::second::window_shown(was_locked && !two && !lead_.settled());
            if (!shown.known && panel_.refreshes == 1) lead_.unknown();
            else if (lead_.shown(shown.pictures, shown.late)) std::fprintf(stderr, "video: pictures come late, they wait %d refreshes now\n", ntr::PanelPlan::kLead * panel_.refreshes + lead_.extra());
            panel_ = ntr::plan_panel(panel, ns(next_), display_hz_, kFrameSeconds, two && panel_.refreshes > 1 ? 0 : lead_.extra());
            locked_ = panel_.locked;
            if (locked_) {
                next_ += std::chrono::duration_cast<clock::duration>(std::chrono::nanoseconds(panel_.shift));
                for (int k = 0; k < panel_.pictures; k++) {
                    // Behind: the pictures in between go first, not the game's speed.
                    if (k && ns(clock::now()) > ns(next_) + int64_t(panel_.frame * 1.5e9)) break;
                    picture_at_ = panel_.at(panel, k);
                    // The driver holds the thread that hands over a picture until the GPU is done with the one before: 4
                    // to 5 ms at 4x, which the game needs. So the last one goes when the next frame is emulated: the
                    // GPU has had that time, and the picture is not due before.
                    swap_later_ = k > 0 && k == panel_.pictures - 1;
                    ntr::second::timing(picture_at_, k > 0);
                    present(frame, double(k) / panel_.pictures, k == 0);
                }
                picture_at_ = 0, swap_later_ = false;
                ntr::second::timing(0, false);
            }
        }
        // (the game a little faster or slower than the DS, to keep in step: its sound too)
        // And in step the sound keeps kSoundQueue waiting, by up to 0.5% (a twelfth of a semitone): frames of uneven length
        // would find it empty, and nothing else would ever fill it again.
        double ratio = 1.0;
        if (locked_) {
            constexpr double kSoundQueue = 0.060;  // s
            if (const double queued = audio_.waiting(); queued >= 0) queued_ += (queued - queued_) * 0.05;
            ratio = kFrameSeconds / panel_.frame * (1.0 + std::round(std::clamp((queued_ - kSoundQueue) * 0.25, -0.005, 0.005) * 2000.0) / 2000.0);
        } else {
            queued_ = 0;
        }
        if (std::fabs(ratio - audio_ratio_) > 1e-4) audio_.set_speed(audio_ratio_ = ratio);
        return locked_;
    }

    // 3D at 120-240 Hz: the pictures between this emulated frame and the next, while pace() waits. They are drawn on a
    // clock of their own at the display's rate (144 and 165 are not multiples of the DS's rate, so a frame gets two
    // or three); a moment that passed while the game ran is skipped. The swap does not wait for the display,
    // so the clock is what paces them; with VSync it does, and only the pictures the monitor has room for are drawn
    // (vsync.hpp). Off and 60 never come here.
    void present_between(std::chrono::steady_clock::time_point frame_start, std::chrono::steady_clock::time_point now) {
        using clock = std::chrono::steady_clock;
        const auto sub = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(1.0 / (gl_->vsync() ? std::min(display_hz_, swaps_.hz()) : display_hz_)));
        if (next_sub_ < frame_start || next_sub_ > next_ + sub) next_sub_ = frame_start + sub;
        while (next_sub_ <= now) next_sub_ += sub;
        while (next_sub_ + sub / 4 < next_ && !s_.quit.load()) {  // (not just before the next frame's own picture)
            const auto t = clock::now();
            // (a wait for the monitor went past this one, or it has no room for it)
            if (gl_->vsync() && (next_sub_ + sub <= t || !swaps_.fits(seconds(std::max(t, next_sub_)), seconds(next_)))) {
                next_sub_ += sub;
                continue;
            }
            if (next_sub_ > t) SDL_DelayPrecise(uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(next_sub_ - t).count()));
            const double x = std::chrono::duration<double>(next_sub_ - frame_start).count() / kFrameSeconds;
            present(last_, std::clamp(x, 0.0, 1.0), false);
            next_sub_ += sub;
        }
    }

    ntr::SwapBudget swaps_;  // VSync: the pictures the monitor has room for
    ntr::SwapWatch swap_watch_;  // (and whether waiting for it holds the game up)
    ntr::PanelPlan panel_;       // this frame's pictures, in step with the panel (panel_present)
    ntr::PanelLead lead_;        // how much longer they wait on a 60 Hz panel
    bool locked_ = false;        // ... it is
    int64_t picture_at_ = 0;     // the moment the picture being drawn is for (0: at once)
    bool swap_later_ = false, swap_due_ = false;  // hand_over()
    int64_t swap_at_ = 0;
    double audio_ratio_ = 1, queued_ = 0;  // the sound's speed, and how much of it waits (s, smoothed)
    double swap_sum_ = 0;        // this frame's swaps (ms)
    double display_hz_ = 0;  // 3D at the display's rate: 120, 144, 165 or 240 pictures a second (0: off, or 60)
    std::array<int, 2> cinema_sent_{0, 0};
    bool light_sent_ = false;
    int ao_sent_ = 0;
    int glow_sent_ = 0;
    std::array<int, 4> audio_sent_{100, 100, 100, 100};  // master, music, effects, beep
    pt::remaster::audio::AudioRemasterConfig enhanced_sent_;
    std::chrono::steady_clock::time_point next_sub_{};  // the next picture between frames (present_between)

    ntr::perf::Frame perf_;  // this frame's times so far (the frame timing log)
    double debug_total_ms_ = 0, debug_game_ms_ = 0;  // the last paced frame's times (the debug overlay)
    bool perf_cutscene_ = false;
    std::string perf_renderer_;  // (the context last given to the log)
    bool perf_context_cutscene_ = false;
    std::chrono::steady_clock::time_point perf_end_{};  // when the last frame's wait ended

    ntr::PerfHint perf_hint_;
    ntr::FastCores fast_cores_;
    std::chrono::steady_clock::time_point work_start_{};  // when this frame's work began (the end of the last wait)

    Shared& s_;
    SDL_Window* window_;  // (the window the game thread draws to)
    ntr::GameAudio& audio_;
    std::vector<ScriptStep> script_;
    void write_ram(const std::string& path) const {
        std::vector<uint32_t> w;
        w.reserve(0x101000);
        for (uint32_t a = 0x02000000; a < 0x02400000; a += 4) w.push_back(rt_->peek32(a));
        for (uint32_t a = 0x027E0000; a < 0x027E4000; a += 4) w.push_back(rt_->peek32(a));
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(w.data()), std::streamsize(w.size() * 4));
    }
    uint64_t exit_after_;
    uint64_t bench_start_ns_ = 0;
    bool unpaced_;
    ntr::Runtime* rt_ = nullptr;
    // The DS clock setting: followed (not in a test, unless its script says), as chosen, and whether days ever were.
    bool clock_live_ = false, script_clock_ = false, clock_moved_ = false;
    int clock_chosen_ = -1, clock_days_ = 0;
    ntr::Frame last_{};  // (a copy: the runtime's goes when on_frame returns)
    bool have_last_ = false;
    ntr::AutoSave autosave_;
    double autosave_every_ = 0;     // seconds, as last asked
    double script_autosave_ = -1;   // a script's, in seconds (a test runs without the settings file)
    int autosave_phone_ = -1;       // the phone's setting (-1: the settings file's, on PC)
    int save_next_ = 0;             // a slot the player asked for while an autosave was under way
    std::atomic<bool> autosave_writing_{false};
    std::thread autosave_writer_;
    int save_slot_ = 0, load_slot_ = 0;  // a save or load under way
    std::vector<uint8_t> load_hd_text_;  // the HD text saved beside the state being loaded (st_text.hpp)
    std::string test_name_;  // the developer test state loading (kTestSlot)
    bool test_is_dev_ = false;  // ...is a dev state (from dev_states/: it is announced as one)
    bool continue_ = false, resume_ = false;  // (set_resume)
    int start_slot_ = 0;                     // (set_start_slot)
    bool resume_cleared_ = false;  // the resume state was deleted as older than a cartridge save
    bool resume_pending_ = false;  // the resume state was asked for while another state was being saved
    std::vector<uint32_t> thumb_;        // the picture of the state being saved
    ntr::continue_capture::Picture resume_picture_;  // the launcher continue picture, the resume slot only
    uint64_t frames_ = 0;
    bool gpu_lost_ = false;    // the graphics context was lost: the software renderer for this run (lose_gpu)
    int rebuild_tries_ = 0;
    uint64_t video_asked_ = 0;  // the frame of the last renderer change asked for
    uint64_t fps_since_ = 0, fps_frames_ = 0, fps_pictures_ = 0;  // (the FPS counter)
    std::chrono::steady_clock::time_point next_{};
    ntr::GlPresenter* gl_ = nullptr;  // (null: the phone's fallback, the main thread draws)
    ntr::VehicleRaw vraw_;  // the vehicle controls' input this frame (on_frame)
    bool rub_prompt_ = false;  // the game wants the stylus rubbed (st::rub_asked)
    uint32_t rub_keys_ = 0;    // A and B as held last frame, for it
    ntr::TouchSeq seq_;  // the vehicle controls' taps and drags, first in the touch chain (on_frame)
    st::zelda::Controller zelda_;  // Phantom Zelda's controls (st_zelda.hpp), and what they showed this frame
    st::lock::LockOn lock_;            // Lock-on (st_lock.hpp)
    st::zelda::TriggerKey lock_lt_;    // ... its LT
    bool lock_held_ = false;           // ... held for it
    st::zelda::TriggerKey zelda_lt_;  // a controller's LT as her key
    bool script_lt_ = false, script_zelda_ = false, script_shift_ = false, script_call_ = false, script_mouse_ = false;
    int script_mx_ = 0, script_my_ = 0;
    float script_last_x_ = 128, script_last_y_ = 96;
    float script_rx_ = 0, script_ry_ = 0;
    st::zelda::Out zelda_out_;
    // Phantom Zelda's Direct control (phantom_control.hpp, phantom_zelda_st.hpp).
    ntr::remaster::PhantomControlController phantom_;
    st::zelda::PhantomAdapter phantom_game_;
    ntr::remaster::PhantomOutput phantom_out_;
    bool direct_on_ = false;
    st::zelda::Box direct_icon_{0, 156, 47, 188};  // the DS's view icon, where last seen, and how far widescreen moved it
    int direct_icon_dx_ = 0;
    ntr::badge::Timer who_badge_, call_badge_, stay_badge_;  // what the Zelda key does, for a moment after it changes
    uint32_t direct_drop_ = 0, direct_dpad_ = 0;  // (presses and D-pad ways taken until they are let go)
    int direct_health_ = -1, direct_state_ = -1;
    bool zelda_here_ = false;
    bool last_zelda_g_ = false, zelda_g_stays_ = false;  // G held, and its press was with Shift (stay)
    uint32_t zelda_dpad_ = 0;   // the D-pad's directions pressed with her key held, till they are let go
    bool zelda_can_stay_ = false;  // she follows Link, and would stay if told to (the hint)
    int zelda_call_wait_ = 0;   // frames left that she is asked to come (Out::call)
    bool direct_call_ = false;  // Direct: the game offers its Call, shown or hidden
    int last_zelda_steering_ = -1;
    ntr::VehicleInput vehicle_;     // ...blended into one intent a frame
    st::train::Train train_;        // the train's controls (st_train.hpp)
    ntr::CannonAim cannon_aim_;     // decoupled cannon crosshair (cannon_aim.hpp)
    bool cannon_shown_ = false, cannon_on_target_ = false;
    std::vector<ntr::CannonTarget> cannon_targets_;  // (Cannon aim assist: this frame's)
    float cannon_x_ = 128.0f, cannon_y_ = 80.0f;
    ntr::VehicleHud train_hud_;     // ...what they show (the touch rail lights the gear)
    bool on_train_ = false;         // the train's controls ran last frame
    bool train_switch_known_ = false, train_switch_shown_ = false;  // the rail switch's handle, as last read
    int train_lever_frames_ = 0;  // above 0 while the lever is on the picture (st_train.hpp, lever_shown)
    bool net_hint_ = false;     // a rabbit is being caught: the net's button is named (rabbit_clock_shown)
    bool train_hints_ = false;  // the train's controls are up and its own: their buttons' names are drawn
    int train_gone_ = 0;            // frames off the train (a flicker does not reset it)
    uint32_t train_choice_keys_ = 0;  // the lever's Up / Down held for the choice selector last frame (on the train)
    bool train_readback_ = false;   // ...with the game's train read back
    st::actions::Pointer pointer_;   // Button actions' pointer on the game's screens (st_actions.hpp)
    ntr::ChoiceSelect choice_sel_;   // the selector for a conversation's choices (choice_select.hpp)
    ntr::SceneSkip scene_skip_;      // a scene's "Skip", by Start (scene_skip.hpp)
    ntr::SceneChange door_;          // Link goes through a door (scene_change.hpp)
    uint32_t door_asked_ = 0;        // ... the exits asked for so far
    ntr::ChoiceSelect::Out choice_;  // ... this frame
    ntr::ShopSelect shop_sel_;       // the selector for a shop's wares (shop_select.hpp)
    ntr::ShopSelect::Out shop_;      // ... this frame
    st::prompt::Chooser prompt_chooser_;  // the Action prompt's target (st_prompt.hpp)
    st::prompt::Shown prompt_;            // ... shown this frame
    ntr::prompt::Bubble prompt_bubble_;
    bool last_shop_ = false;
    st::block::Hold block_;    // holding a push block (st_block.hpp)
    bool last_block_ = false;  // ... this frame
    st::door::Hold ring_;      // holding a two-ringed door's ring (st_door.hpp)
    bool ring_hint_ = false;   // ... its hint, at Link's feet (on the touch screen)
    float ring_x_ = 0, ring_y_ = 0;
    ntr::badge::Timer ring_badge_;
    const char* last_stick_by_ = "";  // (the log: what kept the stick from Link)
    size_t last_choice_boxes_ = 0, last_choice_lines_ = 0, last_choice_answers_ = 0;  // (the debug log's: log_choices)
    ntr::MenuSelect menu_sel_;   // the selector for the touch screen's menu bars (menu_select.hpp, st_menus.hpp)
    ntr::MenuSelect::Out menu_;  // ... this frame
    ntr::MenuYield menu_yield_;  // the pointer brought by the right stick has the bar meanwhile (menu_select.hpp)
    bool last_menu_wanted_ = false;
    int last_menu_focus_ = -1;
    bool last_menu_touch_ = false;
    const ntr::MenuPanel* last_menu_panel_ = nullptr;
    uint32_t last_menu_hash_ = 0;
    uint64_t last_menu_dump_ = 0;
    // The debug log (pad-debug.txt): the bar found (or none) each time that changes, and the touch screen's sprites
    // (raw attributes, box, palette, priority, mode) each time they change, at most once a second - to measure bars
    // that st_menus.hpp does not know yet, and to check the ones it does.
    void log_menu(const std::vector<ntr::ObjRect>& objs, uint32_t seq, const ntr::MenuMatch& match, uint64_t f) {
        if (match.panel != last_menu_panel_) {
            std::string t;
            for (const ntr::MenuTarget& m : match.targets)
                t += " " + std::to_string(m.id) + "@(" + std::to_string(int(m.box.cx())) + "," +
                     std::to_string(int(m.box.cy())) + ")";
            std::fprintf(stderr, "pad: menu %s:%s (seq %u, frame %llu)\n", match.panel ? match.panel->name : "none",
                         t.c_str(), seq, (unsigned long long)f);
            last_menu_panel_ = match.panel;
        }
        const uint32_t h = ntr::obj_hash(objs);
        if (h == last_menu_hash_ || (last_menu_dump_ && f - last_menu_dump_ < 60)) return;
        last_menu_hash_ = h, last_menu_dump_ = f;
        std::fprintf(stderr, "pad: menu sprites %08x seq %u, %zu:%s (frame %llu)\n", h, seq, objs.size(),
                     ntr::obj_list_text(objs).c_str(), (unsigned long long)f);
    }
    // The shop's wares and buttons to choose from (st_shop.hpp), for the shop selector: at a shop's counter (the
    // touch screen's UI 16, not merely the shop's room), no pointer up (the right stick brought it: its A is its own).
    // While the player chooses (the close-up has placed the wares lately): the wares and Quit; once one is picked up
    // (Quit and Buy shown), the two buttons alone, a new set: the highlight starts on Buy (A buys). Quit is marked: it
    // is left of Buy here, and B is Quit's (puts the ware back, or leaves). A purchase turned down ("You already have
    // a shield!"): the ware stays held up with Quit alone below it; Quit alone is offered, so A puts it back. After a
    // purchase the item-get pages wait
    // for a tap (a button does not turn them at the counter): with their page arrow up and no shop button shown, the
    // arrow is the one thing offered, and A (or B) taps it - ST-PC-Recomp's "Continue".
    std::vector<ntr::ShopWare> shop_wares(uint64_t f) {
        std::vector<ntr::ShopWare> out;
        if (!s_.shop_ok.load()) return out;
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const int ui = st::shop::ui(peek);
        st::shop::counter_wares(peek, shop_now_);
        if (ui != st::shop::kCounterUi) shop_now_.clear();  // (in the shop's room, not at its counter)
        st::prompt::Matrices cam;
        const bool have_cam = st::prompt::read_glb(peek, cam);
        shop_places_.frame(shop_now_, have_cam ? &cam : nullptr);
        const float rest = shop_rest_.frame(shop_now_);
        std::vector<ntr::ObjRect> top, touch;
        uint32_t seq = 0;
        st::touch_objs(0, top, seq);
        st::touch_objs(1, touch, seq);
        st::shop::Button arrow;
        const bool seen = st::shop::page_arrow(touch, &arrow) || st::shop::page_arrow(top, &arrow);
        if (seen) shop_arrow_ = arrow;
        const bool page = shop_page_.frame(seen) && ui == st::shop::kCounterUi;
        st::shop::Button found[2];
        int nf = st::shop::buttons(touch, found);
        if (nf == 0) nf = st::shop::buttons(top, found);  // (the touch screen's engine: the other every other frame)
        const int nb = shop_buttons_.frame(shop_now_.empty() ? 0 : nf, found);
        const bool held_up = shop_turned_down_.frame(st::shop::ware_raised(shop_now_, rest), nb);  // (Quit alone)
        const bool cont = page && nb == 0 && nf == 0;  // (the item-get pages: no shop button anywhere)
        const bool on = !pointer_.shown() && ((shop_places_.fresh() && !page) || cont);
        if (st::pad_debug() && (int(shop_now_.size()) != last_shop_wares_ || nb != last_shop_buttons_ ||
                                page != last_shop_page_ || on != last_shop_on_)) {
            std::string w;
            for (const auto& p : shop_places_.places())
                w += " (" + std::to_string(int(p.x)) + "," + std::to_string(int(p.y)) + ")";
            std::fprintf(stderr, "pad: shop: UI %d, %zu wares, at%s%s; %d buttons; page %d; %s (frame %llu)\n", ui,
                         shop_now_.size(), w.c_str(), shop_places_.fresh() ? "" : " (stale)", nb, page ? 1 : 0,
                         on ? "on" : "off", (unsigned long long)f);
            last_shop_wares_ = int(shop_now_.size()), last_shop_buttons_ = nb, last_shop_page_ = page;
            last_shop_on_ = on;
        }
        if (!on) return out;
        if (cont) {
            const st::shop::Button& a = shop_arrow_;
            ntr::ShopWare s;
            s.box = {a.x0 - 4, a.y0 - 4, a.x1 + 4, a.y1 + 4};
            s.tap_x = int(a.x0 + a.x1) / 2, s.tap_y = int(a.y0 + a.y1) / 2;
            s.id = 0xB0770003u, s.flat = true;  // (the page arrow: not an actor)
            out.push_back(s);
            return out;
        }
        for (const auto& p : shop_places_.places()) {
            if (nb == 2 || held_up) break;  // (one picked up: the buttons alone)
            ntr::ShopWare s;
            s.box = {p.x - st::shop::kHalf, p.y - st::shop::kHalf, p.x + st::shop::kHalf, p.y + st::shop::kHalf};
            s.tap_x = int(std::lround(p.x)), s.tap_y = int(std::lround(p.y)), s.id = p.actor;
            out.push_back(s);
        }
        for (int i = 0; i < nb; i++) {
            const st::shop::Button& b = shop_buttons_[i];
            ntr::ShopWare s;
            s.box = {b.x0, b.y0, b.x1, b.y1};
            s.tap_x = int(b.x0 + b.x1 - 1) / 2, s.tap_y = int(b.y0 + b.y1 - 1) / 2;
            // (not actors: Quit, Buy, a picked ware's Quit, a turned-down ware's Quit - each set its own, so the
            // highlight starts afresh: on Buy, or Quit)
            s.id = nb == 2 ? (i == 0 ? 0xB0770002u : 0xB0770001u) : held_up ? 0xB0770004u : 0xB0770000u;
            s.flat = true, s.quit = i == 0;
            out.push_back(s);
        }
        return out;
    }
    // What shop_wares() keeps from frame to frame, forgotten when it is not run or the game is restarted or loaded.
    void shop_reset() {
        shop_places_.reset(), shop_rest_.reset(), shop_buttons_.reset(), shop_page_.reset(), shop_turned_down_.reset();
    }
    std::vector<st::shop::Ware> shop_now_;
    st::shop::Places shop_places_;
    st::shop::Rest shop_rest_;
    st::shop::ButtonHold shop_buttons_;
    st::shop::TurnedDown shop_turned_down_;
    st::shop::PageWait shop_page_;
    st::shop::Button shop_arrow_;  // (where the page arrow was last seen)
    int last_shop_wares_ = -1, last_shop_buttons_ = -1;
    bool last_shop_page_ = false, last_shop_on_ = false;
    // The item-aware aiming (item_aim.hpp): on while an item is held ready, its marks drawn instead of the pointer.
    ntr::ItemAim aim_;
    ntr::OneButton one_;  // Item aiming "One button"
    ntr::ItemButtons one_keys_{ntr::KeyL, ntr::KeyR};  // ... either of them
    bool aim_touched_ = false;  // (its pen was down last frame; how far this touch went to clear a moved HUD piece)
    int aim_shift_x_ = 0, aim_shift_y_ = 0;
    ntr::ItemHold hold_;  // (the Item hold setting's Toggle)
    ntr::AimHud aim_hud_;
    // Item aiming "Targets" (item_targets.hpp): what the item in hand can be aimed at, and the one chosen, given to ItemAim.
    ntr::TargetAim targets_;
    bool aim_targeted_ = false;
    std::vector<st::StWorldEntity> target_things_;
    ntr::TargetMotion target_motion_;
    bool aim_at_target(ntr::AimCtx& ctx, ntr::AimRaw& raw, bool touching) {
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const ntr::TargetItemKind item = st::st_item_to_target_kind(ctx.item);
        ntr::TargetList list;
        st::prompt::Matrices cam;
        st::prompt::Here link;
        st::prompt::aim_camera().tick();
        const char* course = st::warp::course_name(st::warp::current_course());
        const bool boss = course && std::strncmp(course, "b_", 2) == 0;  // (it has its own weak points: only what st_targets.cpp knows, the rest is aimed at by the player)
        // (the Whip Race and the Pirate Hideout are one view over both screens, and this camera only one half's: a mark would be a
        // screen too low. There the player aims.)
        const bool joined = st::warp::joined_minigame(st::warp::current_course());
        if (!joined && st::prompt::aim_camera().get(peek, cam) &&
            st::prompt::world_entities(peek, st::prompt::release(), cam, s_.wide_layer.load() != 0 ? s_.wide_extra.load() : 0, target_things_, link,
                                       &target_motion_, st::st_item_lead(item))) {
            st::st_build_target_list(item, link.x, link.z, target_things_.data(), int(target_things_.size()), list, lock_.actor(), boss);
            if (!aim_targeted_) list.only_locked(lock_.actor());  // (what is aimed at already stays)
            list.facing_x = std::sin(link.facing), list.facing_z = std::cos(link.facing);
            list.link_x = link.x, list.link_z = link.z;
            list.ground = [cam, y = link.y + st::prompt::kThrowLevel](float x, float z, float& sx, float& sy) { return st::prompt::project(cam, x, y, z, sx, sy); };
        }
        return targets_.step(item, list, touching, aim_.routing(), aim_.pen_down(), aim_tuning(), ctx, raw);
    }
    bool aim_active_ = false;
    int aim_hold_x_ = 0, aim_hold_y_ = 0;  // the aiming pen's last point, held through a short aiming gap
    int aim_dip_ = 0;                      // frames of that hold left (ItemAim::kDipFrames at most)
    std::string aim_debug_;  // (the ST_PAD_DEBUG line last written)
    ntr::AimTuning aim_tuning() const {
        ntr::AimTuning t;
        t.trace_speed = t.reticle_speed = ntr::aim_speed_px(s_.aim_speed.load());
        return t;
    }
    st::actions::Flute flute_;       // ...the Spirit Flute's drag
    st::actions::NoteTap blow_tap_, pipe_tap_;  // ...and a short tap's whole note
    st::flute_buttons::DuetNoteGate duet_gate_;  // one short note per button press in a duet
    st::flute_buttons::SongStoneTracker stone_tracker_;  // song stone bubbles & playback row
    bool blow_note_ = false;                    // ...a blow button's note plays this frame
    bool blow_wait_ = true, pipe_wait_ = true;  // ...and a button held since before the flute was out: not yet a note
    int flute_gap_ = 0;              // ...frames with the pen up after it, before another touch
    int flute_back_ = 0;             // ...frames until B's tap on the back arrow is over
    int flute_lift_ = 0;             // ...frames a button's note still has the pipes up
    st::showcase::PendingSong pending_song_;  // ...and a song queued before the flute opens
    st::showcase::Menu showcase_;             // ST Adventure Menu Showcase / Collection panel
    st::showcase::Inventory showcase_inv_;
    st::showcase::Scene showcase_scene_;
    st::travel::GateTravel travel_{[this](uint32_t a) { return rt_->peek32(a); }};  // fast travel, by the Warp Gates
    st::showcase::Tab showcase_last_tab_ = st::showcase::Tab::Items;  // (the first time; then the one used last, as in Phantom Hourglass)
    st::rail::Picker rail_picker_;           // the Rail Map with buttons (st_rail_route.hpp)
    bool script_cam_ = false;  // a script's camera step turned the free camera on (a test starts from the defaults)
    float cam_yaw_was_ = 0, cam_height_was_ = 0;  // the free camera in the frame before
    ntr::WheelCycle script_wheel_;
    int script_wheel_mode_ = -1;
    bool rail_pointer_ = false;              // ... the pointer up there with no controller
    bool rail_push_ = false;                 // ... the on-screen stick is pushed (a station a push)
    st::menus::BarPress bar_press_;           // ... the Menu bar's button it asked for, once that bar is open
    int trip_tap_ = 0;             // frames left of the tap that closes the train's Menu bar for a trip
    bool was_travelling_ = false;
    bool showcase_from_bar_ = false, showcase_touch_eaten_ = false, showcase_last_touch_ = false;
    ntr::SaveFlow save_flow_;
    std::atomic<bool> save_observed_{false};
    bool save_open_from_bar_ = false;
    ntr::BarErrand errand_;                 // the game's own save or potion, answered for the player
    bool errand_lost_ = false;              // ... which it never asked about
    uint32_t overlay_last_held_ = 0;        // last frame's buttons, for the wheel's and the question's presses
    uint32_t wheel_last_dpad_ = 0;          // ... and its D-pad
    bool wheel_stick_rest_ = false;         // the right stick chose on the wheel: at rest until let go
    bool aim_stick_rest_ = false;           // ... or it aimed an item
    bool save_stick_was_ = false;           // the stick is already pushed (one step a push)
    ntr::QuickWheel quick_wheel_;
    std::vector<ntr::QuickWheelSlot> quick_wheel_slots_;
    ntr::QuickWheelInput wheel_input_;
    ntr::DpadHold dpad_hold_;               // the D-pad's jobs on foot
    ntr::QuickWheelHold wheel_hold_;        // a touch held on the game's own button
    int listen_frames_ = 0;                 // how long Link has been in a talk with no words (a song stone's)
    bool wheel_free_ = false;               // it can open now
    bool wheel_last_key_ = false, wheel_last_touch_ = false;
    int wheel_touch_x_ = 0, wheel_touch_y_ = 0;
    int menu_touch_waits_ = 0;              // frames a touch on the Menu button has waited for its picture
    std::string wheel_shot_;                // (a scripted run's picture)
    std::string window_shot_;               // (the same, of the window: wshot)
    ntr::opening_video::Recorder recorder_;  // --record-opening
    bool record_now_ = false;
    // (where the picture read back has a DS pixel across: widescreen moves the HUD's clusters out)
    int shown_x(int x, int y) {
        std::lock_guard<std::mutex> lock(s_.hud_mutex);
        return ntr::move_hud_x(x, y, s_.hud.data(), s_.hud_count);
    }
    bool minigame_menu_up_ = false;  // in a mini-game's scene: the Menu button was up as a menu was last asked for (after its round)
    // The Menu button is shown (the touch screen's picture, read back once, on a touch begun there).
    bool menu_button_up(bool left) {
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        screens(px, w, h);
        if (w <= 0 || h <= 0 || px.size() < size_t(w) * size_t(h)) return false;
        const int k = std::max(1, h / (kH * 2)), ox = std::max(0, (w - kW * k) / 2);
        const auto at = [&](int x, int y) {
            return px[size_t((kH + y) * k + k / 2) * size_t(w) + size_t(std::clamp(ox + shown_x(x, y) * k + k / 2, 0, w - 1))];
        };
        return st::menus::menu_button_shown(at, left);
    }
    bool last_pad_up_ = false, last_adv_key_ = false;
    bool showcase_uploaded_ = false;  // the atlas given to the presenter (again after its context goes)
    uint32_t zelda_wait_ = 0;  // the keys down as a panel closed, kept from Phantom Zelda until let go
    ntr::HoldBack showcase_hold_back_;  // the keys down as the panel closed, kept from the game until let go
    st::actions::Layout play_;       // Button actions: what the game still sees of the buttons (st_actions.hpp)
    st::actions::Screen last_screen_ = st::actions::Screen::Other;  // (the debug log's)
    // A cutscene with nothing to touch (the controller's pointer stays away; zeldaret/st): a cutscene scene (the scene
    // state's isCS byte, UnkStruct_027e09a4 +0x0C: the game's IsCutscene) or an event inside an ordinary one (Link in
    // PlayerDemo 1 or 2). Its messages and choices are the choice selector's (choice_select.hpp: A turns a page, Up /
    // Down and A pick an answer). Data only: the same on a patched ROM.
    // Between two scripted states (an event, then the walk out of the scene) Link is in his ordinary state for a few
    // frames, and gone while the next scene loads: an event goes on until the player has Link again, the train or
    // the flute's screen comes, or a second passes in no scripted state (kEventHold).
    bool in_cutscene(bool link_free) {
        bool event = false;
        const uint32_t p = rt_->peek32(st::kSceneState);
        if (in_ram(p) || in_dtcm(p)) event = (rt_->peek32(p + 0x0C) & 0xFF) != 0;
        uint32_t vptr = 0;
        const int state = link_state(vptr);
        if (state == kDemo1 || state == kDemo2 || state == kSceneChange) event = true, event_hold_ = kEventHold;
        else if (link_free || screen_now() != st::actions::Screen::Other) event_hold_ = 0;
        else if (event_hold_ > 0) event = true, event_hold_--;
        return event;
    }
    static bool in_ram(uint32_t a) { return a >= 0x02000000 && a < 0x02400000; }
    static bool in_dtcm(uint32_t a) { return a >= 0x027E0000 && a < 0x027E4000; }
    // Link's state now, as far as the pointer cares (zeldaret/st UnkStruct_ov000_020b2cec.hpp): his LinkStateBase
    // (PlayerLinkActor_A0 +0x80) by its vtable, `vptr` (0: no Link). PlayerDemo is overlay 113 and PlayerSceneChange
    // overlay 112: each only while that overlay is loaded (another one in its place has other code there).
    enum LinkState { kOther, kDemo1, kDemo2, kDemo3, kDemo4, kSceneChange };
    int link_state(uint32_t& vptr) const {
        vptr = 0;
        const uint32_t holder = rt_->peek32(st::kPlayerLink);
        if (!in_ram(holder) && !in_dtcm(holder)) return kOther;
        const uint32_t a0 = rt_->peek32(holder + 4);
        if (!in_ram(a0)) return kOther;
        const uint32_t state = rt_->peek32(a0 + 0x80);
        if (!in_ram(state)) return kOther;
        vptr = rt_->peek32(state);
        bool demo = false, scene_change = false;
        for (int i = 0; i < st::actions::kOverlaySlots; i++) {
            const uint32_t o = rt_->peek32(st::addresses().overlay_manager + 4u * uint32_t(i));
            demo |= o == kOverlayPlayerDemo, scene_change |= o == kOverlayPlayerSceneChange;
        }
        const auto& A = st::addresses();
        for (int i = 0; i < 4 && demo; i++)
            if (vptr == A.player_demo[i]) return kDemo1 + i;
        for (int i = 0; i < 2 && scene_change; i++)
            if (vptr == A.player_scene_change[i]) return kSceneChange;
        return kOther;
    }
    static constexpr uint32_t kOverlayPlayerSceneChange = 112, kOverlayPlayerDemo = 113;  // (OverlayIndex,
                                                                // zeldaret/st System/OverlayManager.hpp)
    // Link is on the train and it has no hearts left (st_menus.hpp).
    bool train_destroyed() const {
        const auto in_ram = [](uint32_t p) { return p >= 0x02000000u && p < 0x02400000u; };
        const uint32_t player = rt_->peek32(st::showcase::kPlayerStatePtr);
        if (!in_ram(player) || !rt_->peek32(player + st::showcase::kPsTrain)) return false;
        const uint32_t tracks = rt_->peek32(player + st::showcase::kPsTracks);
        return in_ram(tracks) && st::menus::train_destroyed(rt_->peek32(tracks + st::showcase::kTrainHearts),
                                                            rt_->peek32(tracks + st::showcase::kTrainHeartsMax));
    }
    // The game's screen now, from the overlays it has loaded (st_actions.hpp).
    // A map open on the touch screen: the map drawing (Paint, overlay index 5), the rail editor (6), the world map
    // (10) or Tetsuo's map (12) loaded (zeldaret/st docs/overlays.md).
    bool map_open() const {
        for (int i = 0; i < st::actions::kOverlaySlots; i++) {
            const uint32_t o = rt_->peek32(st::addresses().overlay_manager + 4u * uint32_t(i));
            if (o == 5 || o == 6 || o == 10 || o == 12) return true;
        }
        return false;
    }
    st::actions::Screen screen_now() const {
        uint32_t loaded[st::actions::kOverlaySlots];
        for (int i = 0; i < st::actions::kOverlaySlots; i++)
            loaded[i] = rt_->peek32(st::addresses().overlay_manager + 4u * uint32_t(i));
        return st::actions::screen_of(loaded, st::actions::kOverlaySlots);
    }
    bool last_blow_ = false;         // (the debug log's blow on / off)
    bool last_shout_ = false;
    bool last_cutscene_ = false;  // (the debug log's cutscene on / off: in_cutscene)
    bool item_out_was_ = false;   // an item was out the frame before (Single's big map closes as it comes out)
    bool train_screen_ = false;  // on the train, the map or the Collection fills the touch screen
    int last_touch_mode_ = 0;  // (the debug log's touch screen: the game's own number for what it shows)
    bool last_link_free_ = false;
    bool last_dialogue_ = false;  // (the debug log's conversation on / off)
    static constexpr int kSceneSettle = 20;  // frames Link is held with no scene before the pointer comes up by itself
    int scene_quiet_ = 0;                    // ... so far
    bool scene_wait_ = false;                // a scene ended: the pointer waits for the D-pad or the stick
    bool last_wide_ = false;                 // a wide text box was up (the debug log)
    bool scene_box_ = false;                 // ... and its last message box has not gone yet
    ntr::InputMode last_input_mode_ = ntr::InputMode::Unmapped;
    // The debug log (pad-debug.txt): the touch screen's text boxes in a conversation and the answers found among
    // them, each time either changes - to check find_choices against the game's choices.
    void log_choices(const std::vector<ntr::ChoiceBox>& boxes, const std::vector<ntr::ChoiceBox>& lines,
                     const std::vector<ntr::ChoiceBox>& answers, uint64_t f) {
        if (boxes.size() == last_choice_boxes_ && lines.size() == last_choice_lines_ &&
            answers.size() == last_choice_answers_)
            return;
        last_choice_boxes_ = boxes.size(), last_choice_lines_ = lines.size(), last_choice_answers_ = answers.size();
        const auto list = [](const std::vector<ntr::ChoiceBox>& v) {
            std::string s;
            for (const ntr::ChoiceBox& b : v)
                s += " (" + std::to_string(int(b.x0)) + "," + std::to_string(int(b.y0)) + ")-(" + std::to_string(int(b.x1)) +
                     "," + std::to_string(int(b.y1)) + ")";
            return s;
        };
        std::fprintf(stderr, "pad: choices %zu; %zu text boxes:%s; %zu lines:%s (frame %llu)\n", answers.size(),
                     boxes.size(), list(boxes).c_str(), lines.size(), list(lines).c_str(), (unsigned long long)f);
    }
    bool question_ = false;        // a question outside a conversation is up (the save's), its answers the selector's
    uint32_t last_link_vptr_ = 0;  // (the debug log's: link_state)
    int event_hold_ = 0;           // (in_cutscene: the frames an event still goes on)
    static constexpr int kEventHold = 60;
    int map_input_quiet_ = 1000;  // frames since the player last moved Link (the minimap's cutscene check)
    int map_touch_frames_ = 0;    // frames the touch screen has been held (the same check)
    // The Single screen layout: this frame's scene and places.
    uint64_t hold_tick_ = 0;      // (game frames shown: hold_wide's)
    bool halves_joined_ = false;  // the last frame showed 3D as its two halves, joined, in a fight where they wait
    ntr::SingleScene single_scene_ = ntr::SingleScene::Field;
    ntr::SingleViews single_;
    ntr::LayerWants layer_want_;     // the layer renders this frame's scene wants next (single_layers.hpp)
    ntr::LayerRequester layer_req_;
    ntr::Recently title_banner_;     // the title's banner seen lately (the Single layout's title view)
    ntr::SingleMessage message_;     // the other screen's message box, over the field (single_draw.hpp)
    ntr::MessageOverMap map_message_;  // a message over the other screen's map: its words as subtitles
    ntr::CornerItem corner_item_;    // the equipped item, on foot: the field's key hints are kept clear of it
    ntr::UnderItem under_item_;      // ... and the minimap
    bool single_hints_ = false;      // the field's key hints are shown (with the HUD, no message)
    ntr::SingleBoards boards_;       // the menu board and the file select (single_draw.hpp)
    // A selector's highlight, the same for all of them and in every layout (focus_ring.hpp). `place`: the thing chosen,
    // `screen`: the touch screen, as shown.
    void draw_choice(const ntr::Rect& place, const ntr::Rect& screen) {
        ntr::focus_ring(place, ring_h_ > 0 ? ring_h_ : screen.h, double(SDL_GetTicks()) / 1000.0, ring_light_,
                        [this](const ntr::Rect& r, float radius, uint32_t argb, float border) { gl_->round_rect(r, radius, argb, border); });
    }
    float ring_h_ = 0;  // (the window's height in Single, else 0)
    float ring_light_ = 1;  // (the touch screen's own fade: 1 lit, 0 dark)
    ntr::SingleOneCamera one_cam_;   // two-screen 3D as one picture (single_draw.hpp, ntr/seam_camera.h)
    bool union_off_ = false;         // its halves were not one camera: the two halves for now (ntr::UnionLatch)
    ntr::UnionLatch union_latch_;
    int boss_cam_extra_ = 0;         // (exact wide_extra requested for OneCamera's or a joined scene's window aspect ratio)
    ntr::TextLift map_lift_;         // the minimap held up over a text box
    ntr::BlankScreen map_blank_;  // (the hidden screen black: no minimap)
    ntr::MiniMapFade mini_fade_;     // Single: how strongly its minimap shows
    ntr::MiniMapFade hint_fade_;     // ... and its key hints
    bool single_far_ = false;        // ... the opening or the title, one camera from further off
    bool one_cam_up_ = false;         // two-screen 3D is one picture, whatever the layout
    bool single_seam_ = false;       // the Single layout's one camera is up
    ntr::TitleEase title_ease_{ntr::kTitleViewST, ntr::kTitleLogoViewST};      // the opening's view, and the title's once its logo is up
    ntr::SeamFit seam_fit_;          // ...its framing, fitted to the scene
    ntr::SceneWidth scene_width_;    // Single: the width its scene is drawn at
    bool single_width_ = false;      // (boss_cam_extra_ is Single's, 0 too)
    bool plain_page_ = false;        // (Single's file select or a menu page: its sprites stay on it)
    static bool seam_set_by_test() {
        static const bool set = std::getenv("PT_SEAM") != nullptr;
        return set;
    }
    bool joined_wide_ = false;       // (it is a mini-game's or the Tower's: the two screens joined)
    int one_cam_why_ = 0;            // (one camera: last logged reason bits)
    uint64_t one_cam_logged_ = 0;    // (and frame of the last 2s union log)
    int last_wide_layer_ = -1;    // two-screen 3D: the screen engine A was on last frame,
    int dual_run_ = 0;            // frames in a row it changed screens,
    int dual_still_ = 0;          // frames since it last did,
    ntr::TouchHudMoves touch_hud_;  // the HUD pieces moved out on the touch screen's picture as shown
    // Whether a point on that picture is mapped back by them (not in the one-camera scene, OneCameraHud).
    bool touch_hud_moved() const {
        return ntr::touch_hud_moved(s_.wide_layer.load(), s_.wide_extra.load(),
                                    s_.single_now.load() && ntr::SingleScene(s_.single_scene.load()) == ntr::SingleScene::OneCamera);
    }
    bool dual_3d_ = false;        // and whether the game is drawing its 3D on both screens
    ntr::TwoPictures two_pictures_;
    ntr::AutoSettle auto_settle_;
#ifndef __ANDROID__
    bool menu_art_ready_ = false;  // the menu's pictures given to gl_
    ntr::MenuArt menu_art_;
    int latest_slot_ = 0;          // the slot saved last (with times_)
    ntr::MenuMotion menu_motion_;  // what moves in the menu, from frame to frame
    int thumbs_version_ = -1;  // the slot pictures in gl_, or being read (states_version)
    ntr::Background<SlotFiles> slots_read_;
    std::array<std::string, kCards> times_{};
    std::string resume_time_;  // when the resume state was written ("" none)
#endif
};

// Everything the game thread needs to create and run the game.
struct GameThreadArgs {
    Shared* shared;
    SDL_Window* window;
    Host* host;
    std::vector<uint8_t> rom;
    ntr::GameCode code;
    ntr::RuntimeOptions options;
    bool keep_rom = false;  // the dev sandbox may start the game again: the ROM and the options are kept for that
};

int SDLCALL game_thread(void* p) {
    auto* a = static_cast<GameThreadArgs*>(p);
    // The display's OpenGL context lives on this thread: the runtime's GPU renderer draws with it here.
    ntr::GlPresenter gl;
    std::string error;
    const bool have_gl = gl.init(a->window, error);
    if (have_gl) {
        std::fprintf(stderr, "video: OpenGL %s%s\n", gl.version().c_str(), gl.gpu_ok() ? "" : " (no GPU renderer)");
        ntr::log::set_gpu("OpenGL " + gl.version() + (gl.gpu_ok() ? "" : " (no GPU renderer)"));
        a->host->set_gl(&gl);
        if (!gl.gpu_ok()) {
            if (a->options.video.renderer != ntr::Renderer::Software) a->shared->fallback = 1;
            a->options.video = ntr::VideoSettings{}, a->shared->gpu_failed = true;
        }
        a->shared->gl_display = 1;
    } else {
#ifdef __ANDROID__
        // The main thread draws the software renderer's frames with SDL's renderer instead.
        std::fprintf(stderr, "video: %s: the phone's fallback display, software renderer\n", error.c_str());
        ntr::log::set_gpu("no OpenGL ES 3: " + error);
        if (a->options.video.renderer != ntr::Renderer::Software) a->shared->fallback = 1;
        a->options.video = ntr::VideoSettings{};
        a->shared->gpu_failed = true;
        a->shared->gl_display = -1;
#else
        a->shared->start_error = "Cannot start OpenGL 3.3: " + error;
        a->shared->started = -1;
        a->shared->game_done = true;
        return 0;
#endif
    }
    // (More than once only for the dev sandbox, which starts the game again on another save: Shared::restart.)
    for (;;) {
        bool again = false;
        {
            std::vector<uint8_t> rom;
            if (a->keep_rom) rom = a->rom;
            else rom = std::move(a->rom);
            ntr::RuntimeOptions options = a->options;
            std::unique_ptr<ntr::Runtime> rt = ntr::Runtime::create(std::move(rom), a->code, *a->host, std::move(options));
            a->host->attach(rt.get());
            a->shared->started = 1;
            a->shared->exit_code = rt->run();
            again = a->keep_rom && a->shared->restart.load() == 1 && !a->shared->quit.load();
            if (again) a->options.video = rt->video();  // (the settings may have changed it since the start)
            // (rt is destroyed here, on this thread: the GPU renderer's resources need the context)
        }
        if (!again) break;
        a->shared->restart = 2;  // (stopped: the main thread writes its last save and gives the save to start on)
        while (a->shared->restart.load() == 2 && !a->shared->quit.load()) SDL_Delay(2);
        if (a->shared->restart.load() != 3) break;
        {
            std::lock_guard<std::mutex> lock(a->shared->save_mutex);
            a->options.save_data = std::move(a->shared->restart_save);
            a->shared->restart_save.clear();
        }
        a->host->restarted();
        std::fprintf(stderr, "sandbox: the game starts again (%zu bytes of save)\n", a->options.save_data.size());
        a->shared->restart = 0;
    }
    if (have_gl) {
        ntr::second::release();
        gl.shutdown();
    }
    a->shared->game_done = true;
    return 0;
}

// The keyboard and gamepad through the player's button map (the menu's Buttons category; button_map.hpp). The
// numbers it keeps are SDL's own:
static_assert(ntr::kPadSouth == SDL_GAMEPAD_BUTTON_SOUTH && ntr::kPadEast == SDL_GAMEPAD_BUTTON_EAST &&
              ntr::kPadWest == SDL_GAMEPAD_BUTTON_WEST && ntr::kPadNorth == SDL_GAMEPAD_BUTTON_NORTH &&
              ntr::kPadBack == SDL_GAMEPAD_BUTTON_BACK && ntr::kPadGuide == SDL_GAMEPAD_BUTTON_GUIDE &&
              ntr::kPadStart == SDL_GAMEPAD_BUTTON_START && ntr::kPadLeftStick == SDL_GAMEPAD_BUTTON_LEFT_STICK &&
              ntr::kPadRightStick == SDL_GAMEPAD_BUTTON_RIGHT_STICK &&
              ntr::kPadLeftShoulder == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER &&
              ntr::kPadRightShoulder == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER &&
              ntr::kPadUp == SDL_GAMEPAD_BUTTON_DPAD_UP && ntr::kPadDown == SDL_GAMEPAD_BUTTON_DPAD_DOWN &&
              ntr::kPadLeft == SDL_GAMEPAD_BUTTON_DPAD_LEFT && ntr::kPadRight == SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
static_assert(SDL_SCANCODE_X == 27 && SDL_SCANCODE_Z == 29 && SDL_SCANCODE_RSHIFT == 229 && SDL_SCANCODE_BACKSPACE == 42);

static ntr::MouseKeyState g_mouse_keys;

inline bool key_or_mouse_down(const bool* k, int sc) {
    if (ntr::is_mouse_key(sc)) return g_mouse_keys.is_down(sc);
    return sc > 0 && sc < SDL_SCANCODE_COUNT && k[sc];
}

// `train`: on the train, its own keys (vehicle_binds.hpp) are not the DS buttons.
uint32_t keyboard_buttons(const ntr::ButtonMap& m, const ntr::VehicleBinds* train = nullptr) {
    const bool* k = SDL_GetKeyboardState(nullptr);
    const auto down = [&](int sc) {
        return key_or_mouse_down(k, sc) &&
               !(train && ntr::vehicle_key_bits(*train, ntr::VehicleSet::Train, sc));
    };
    uint32_t b = 0;
    for (int i = 0; i < ntr::kDsButtons; i++)
        if (down(m.key[size_t(i)])) b |= ntr::ds_bit(i);
    if (down(m.select_key2)) b |= ntr::KeySelect;
    // (the boost is L and R held, Q and W by default, and W looks up on the train: E is its R there, if E is free)
    if (train && ntr::look_key(*train, ntr::VehicleSet::Train, m.key[size_t(ntr::kDsR)]) && ntr::key_bits(m, SDL_SCANCODE_E) == 0 &&
        !ntr::has_item_key(m, SDL_SCANCODE_E) && down(SDL_SCANCODE_E))
        b |= ntr::KeyR;
    return b;
}

// The "Button names in text" setting (st_dialogue.hpp), as Phantom Hourglass's: which controls the game's text names,
// and each token's name. Touch without Button actions (the stylus's text is right); a controller's buttons when one is
// in use (the first connected; on a phone without one, its on-screen DS buttons); else the keyboard's keys.
// `icons`: the "Button icons" setting, a control's icon (button_icons.hpp) for its name where it has one.
std::string pad_text_name(SDL_Gamepad* pad, int button, bool icons) {
    if (icons)
        if (std::string icon = ntr::icons::button_icon(pad, button); !icon.empty()) return icon;
    if (pad && button >= SDL_GAMEPAD_BUTTON_SOUTH && button <= SDL_GAMEPAD_BUTTON_NORTH)
        switch (SDL_GetGamepadButtonLabel(pad, SDL_GamepadButton(button))) {
            case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
            case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
            case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
            case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
            case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "Cross";
            case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "Circle";
            case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "Square";
            case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "Triangle";
            default: break;
        }
    return ntr::icons::shoulder_name(ntr::icons::pad_family(pad), button);
}

// A key's name, or its icon.
std::string key_text_name(int sc, bool icons) {
    if (icons)
        if (std::string icon = ntr::icons::key_icon(sc); !icon.empty()) return icon;
    if (const char* mn = ntr::mouse_key_name(sc)) return mn;
    const char* n = sc > 0 && sc < SDL_SCANCODE_COUNT ? SDL_GetScancodeName(SDL_Scancode(sc)) : "";
    return n ? n : "";
}

// The Start control's name, for the Single title's "Press <name> to start": the controller's button when one is in use
// (Controls not Touch), else the keyboard's key; "" with touch alone (a phone without a controller, or Controls: Touch on
// a phone): "Tap to start".
// What the player uses, of this event (last_input.hpp). A finger's own mouse click is no mouse's, and the volume keys (a
// handheld's side buttons) are no keyboard's.
void note_input(ntr::LastInput& last, const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: last.pad_button(); break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: last.pad_axis(e.gaxis.which, e.gaxis.axis, e.gaxis.value); break;
        case SDL_EVENT_GAMEPAD_REMOVED: last.pad_removed(e.gdevice.which); break;
        case SDL_EVENT_KEY_DOWN:
            if (!e.key.repeat && e.key.scancode != SDL_SCANCODE_VOLUMEUP && e.key.scancode != SDL_SCANCODE_VOLUMEDOWN &&
                e.key.scancode != SDL_SCANCODE_MUTE)
                last.keyboard();
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e.button.which != SDL_TOUCH_MOUSEID) last.keyboard();
            break;
        default: break;
    }
}

std::string start_control_name(const ntr::ButtonMap& m, int pad_mode, SDL_Gamepad* pad, bool icons) {
    if (pad && pad_mode != 2) return pad_text_name(pad, m.pad[size_t(ntr::kDsStart)], icons);
#ifdef __ANDROID__
    (void)m, (void)icons;
    return "";
#else
    const std::string n = key_text_name(m.key[size_t(ntr::kDsStart)], icons);
    return n.empty() ? "Start" : n;
#endif
}

struct TextControls {
    ntr::bmg::Scheme scheme = ntr::bmg::kTouch;
    std::map<std::string, std::string> names;
    bool operator==(const TextControls&) const = default;
};

TextControls text_controls(const ntr::ButtonMap& m, bool pad_play, bool stick, int pad_mode, SDL_Gamepad* pad,
                           bool icons) {
    TextControls t;
    if (!pad_play) return t;
    static constexpr std::pair<const char*, int> kTokens[] = {{"A", ntr::kDsA}, {"B", ntr::kDsB}, {"X", ntr::kDsX}};
#ifdef __ANDROID__
    if (pad_mode == 2) return t;  // (Touch: the phone's touch screen keeps the DS's own text)
    const bool use_pad = true;    // (a controller, or the phone's own on-screen buttons)
#else
    const bool use_pad = pad && pad_mode != 2;
#endif
    if (use_pad) {
        t.scheme = pad ? ntr::bmg::kPad : ntr::bmg::kPhone;
        for (const auto& [tok, ds] : kTokens) {
            std::string& n = t.names[tok];
            n = pad ? pad_text_name(pad, m.pad[size_t(ds)], icons) : icons ? ntr::icons::ds_button_icon(ds) : "";
            if (n.empty()) n = ntr::kDsButtonNames[ds];
        }
        const bool by_stick = stick || SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);  // (its D-pad does not walk him)
        t.names["MOVE"] = !by_stick ? "the D-pad" : pad ? "the left stick" : "the joystick";
        if (icons && (pad || !by_stick))  // (the phone's joystick: a ring, in words)
            t.names["MOVE"] =
                ntr::icons::pad_icon(pad ? ntr::icons::pad_family(pad) : ntr::icons::Family::Nintendo,
                                     by_stick ? ntr::icons::kStick : ntr::icons::kDpad);
        return t;
    }
    t.scheme = ntr::bmg::kKeyboard;
    const auto key = [&](int ds) {
        const std::string n = key_text_name(m.key[size_t(ds)], icons);
        return n.empty() ? std::string("?") : n;
    };
    for (const auto& [tok, ds] : kTokens) t.names[tok] = key(ds);
    if (!icons && m.key[ntr::kDsUp] == SDL_SCANCODE_UP && m.key[ntr::kDsDown] == SDL_SCANCODE_DOWN &&
        m.key[ntr::kDsLeft] == SDL_SCANCODE_LEFT && m.key[ntr::kDsRight] == SDL_SCANCODE_RIGHT)
        t.names["MOVE"] = "the arrow keys";
    else {  // ("WASD", or the four keys' icons; "I/J/K/Numpad 5" when a name is longer than a letter)
        const std::string k[4] = {key(ntr::kDsUp), key(ntr::kDsLeft), key(ntr::kDsDown), key(ntr::kDsRight)};
        const bool letters = std::all_of(std::begin(k), std::end(k), [](const std::string& s) {
            return s.size() == 1 || ntr::icons::starts_with_icon(s);
        });
        std::string& move = t.names["MOVE"];
        for (int i = 0; i < 4; ++i) move += (i && !letters ? "/" : "") + k[i];
    }
    return t;
}

uint32_t key_bit(const ntr::ButtonMap& m, SDL_Scancode sc) { return ntr::key_bits(m, int(sc)); }

// Gamepad: by position by default (the DS's A is the right face button, as on a Nintendo pad), else as remapped.
uint32_t pad_button_bit(const ntr::ButtonMap& m, int button) { return ntr::pad_bits(m, button); }

// A key the player gave no job of their own.
bool key_unused(const ntr::ButtonMap& m, int sc) {
    return ntr::key_bits(m, sc) == 0 && m.blow_key != sc && m.lid_key != sc && m.zelda_key != sc && m.cursor_key != sc && m.center_key != sc &&
           !ntr::has_item_key(m, sc);
}

// How Zelda is called and told to stay (HintKeys::call, stay and their words; st_zelda_hints.hpp).
void order_hints(ntr::HintKeys& hk, const ntr::ButtonMap& m, SDL_Gamepad* pad, bool lt_key, bool icons) {
    st::zelda::HintControls c;
    c.pad = pad, c.lt = lt_key, c.key = hk.zelda;
    if (pad) {
        c.down = pad_button_bit(m, ntr::kPadDown) == ntr::KeyDown, c.up = pad_button_bit(m, ntr::kPadUp) == ntr::KeyUp;
        if (icons) c.down_icon = ntr::icons::button_icon(pad, ntr::kPadDown), c.up_icon = ntr::icons::button_icon(pad, ntr::kPadUp);
    } else {
        c.g = key_unused(m, SDL_SCANCODE_G), c.shift = key_unused(m, SDL_SCANCODE_LSHIFT);
        c.g_name = key_text_name(SDL_SCANCODE_G, icons);
        c.shift_name = icons ? ntr::icons::key_icon(SDL_SCANCODE_LSHIFT) : std::string();
        if (c.shift_name.empty()) c.shift_name = "Shift";
    }
    const st::zelda::OrderHint call = st::zelda::call_hint(c), stay = st::zelda::stay_hint(c);
    hk.call = call.key, hk.call_word = call.word, hk.stay = stay.key, hk.stay_word = stay.word;
}

// (a controller with sticks: its D-pad is for menus, the left stick walks Link)
bool has_stick(SDL_Gamepad* pad) { return pad && SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_LEFTX); }

// The left stick as D-pad directions.
uint32_t stick_dirs(SDL_Gamepad* pad) {
    const float x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
    const float y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
    uint32_t b = 0;
    if (std::hypot(x, y) > 0.35f) {  // the nearest of eight directions
        const float d = 0.38268343f * std::hypot(x, y);  // sin(22.5 degrees)
        if (x < -d) b |= ntr::KeyLeft;
        if (x > d) b |= ntr::KeyRight;
        if (y < -d) b |= ntr::KeyUp;
        if (y > d) b |= ntr::KeyDown;
    }
    return b;
}

// `stick`: the left stick is the analog stick (st_stick.hpp), not the D-pad. `train`: on the train, its own buttons
// (vehicle_binds.hpp) are not the DS buttons.
uint32_t gamepad_buttons(SDL_Gamepad* pad, bool stick, const ntr::ButtonMap& m, const ntr::VehicleBinds* train = nullptr) {
    if (!pad) return 0;
    uint32_t b = 0;
    for (int i = 0; i < ntr::kPadCount; i++)  // (LT and RT among them)
        if (ntr::pad_down(pad, i) && !(train && ntr::vehicle_pad_bits(*train, ntr::VehicleSet::Train, i)))
            b |= pad_button_bit(m, i);
    return stick ? b : b | stick_dirs(pad);
}

void error_box(const std::string& text, SDL_Window* window = nullptr) {
    std::fprintf(stderr, "%s\n", text.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kTitle, text.c_str(), window);
}

#ifndef __ANDROID__
// The renderer chosen, in short, for a bug report ("Compute 4x").
std::string renderer_text(const Settings& s) {
    const char* const renderers[] = {"Software", "Compute", "OpenGL"};
    return std::string(renderers[!s.gpu ? 0 : s.compute ? 1 : 2]) + " " + std::to_string(s.gpu ? s.scale : 1) + "x";
}
#endif

#ifdef ST_PC_SETUP
// ---- first-run setup (PC): the player's ROM → st_game.dll in the data folder, built here (game_builder.cpp) ----

// The system's open-file dialog; "" when cancelled.
fs::path pick_rom_file() {
#ifdef _WIN32
    std::string error;
    const std::string picked = ntr::win_pick_rom(error);
    if (!error.empty()) error_box(error);
    return picked.empty() ? fs::path() : fs::u8path(picked);
#endif
    struct Pick {
        std::atomic<int> done{0};
        std::string path;
    } pick;
    static const SDL_DialogFileFilter filters[] = {{"Nintendo DS ROM", "nds"}, {"All files", "*"}};
    SDL_ShowOpenFileDialog(
        [](void* user, const char* const* files, int) {
            auto* p = static_cast<Pick*>(user);
            if (files && files[0]) p->path = files[0];
            p->done = 1;
        },
        &pick, nullptr, filters, 2, nullptr, false);
    while (!pick.done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {}
        SDL_Delay(15);
    }
    return pick.path.empty() ? fs::path() : fs::u8path(pick.path);
}

bool build_module(const fs::path& data_dir, const fs::path& rom_path, const fs::path& module);

// ---- Migrate: save states made with another ROM of this game (a patched or clean dump) ----
// A state loads only with the ROM it was made with (its cart id: the header's game code, its CRC above;
// savestate.cpp). The ROM replaced by Change ROM is kept in rom\previous\ (named by SHA-1) for that.

// The cart id the save states of this ROM carry; 0 when it cannot be read.
uint32_t rom_state_id(const fs::path& rom) {
    std::ifstream f(rom, std::ios::binary);
    uint8_t h[0x160] = {};
    if (!f.read(reinterpret_cast<char*>(h), sizeof h)) return 0;
    uint32_t code = 0;
    std::memcpy(&code, h + 0x0C, 4);
    return code ^ (uint32_t(h[0x15E] | (h[0x15F] << 8)) << 16);
}

// The ROM's game code ("AZEE"), "" when it cannot be read.
std::string rom_game_code(const fs::path& rom) {
    std::ifstream f(rom, std::ios::binary);
    char h[16] = {};
    if (!f.read(h, sizeof h)) return {};
    return std::string(h + 12, 4);
}

// The cart id in a save state file's header (magic "NTRS", version, id), 0 when it is not a state.
uint32_t state_file_id(const fs::path& state) {
    std::ifstream f(state, std::ios::binary);
    uint8_t h[12] = {};
    if (!f.read(reinterpret_cast<char*>(h), sizeof h)) return 0;
    uint32_t magic = 0, id = 0;
    std::memcpy(&magic, h, 4);
    std::memcpy(&id, h + 8, 4);
    return magic == 0x5354524Eu ? id : 0;
}

struct ForeignState {
    int slot = 0;
    uint32_t id = 0;
    std::string when;
};

// The save state slots made with another ROM of this game than `current` (the low half of the id: the same game
// code start), newest first.
std::vector<ForeignState> foreign_states(const fs::path& data_dir, uint32_t current) {
    std::vector<std::pair<fs::file_time_type, ForeignState>> found;
    std::error_code ec;
    const fs::path dir = data_dir / "states";
    for (int slot = 1; current && slot <= kSlots; slot++) {
        const fs::path state = slot_file(dir, slot, "state");
        const uint32_t id = state_file_id(state);
        if (!id || id == current || ((id ^ current) & 0xFFFFu) != 0) continue;
        std::string when;
        if (std::ifstream t(slot_file(dir, slot, "txt")); t) std::getline(t, when);
        found.push_back({fs::last_write_time(state, ec), {slot, id, when.empty() ? "saved" : when}});
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<ForeignState> out;
    for (const auto& f : found) out.push_back(f.second);
    return out;
}

// Keeps a copy of `rom` in rom\previous\ (unless its SHA-1 is `skip_sha1`: the ROM replacing it).
void keep_previous_rom(const fs::path& data_dir, const fs::path& rom, const std::string& skip_sha1) {
    std::error_code ec;
    const std::vector<uint8_t> bytes = read_file(rom);
    if (bytes.empty()) return;
    const std::string sha = ntr::to_hex(ntr::sha1(bytes));
    if (sha == skip_sha1) return;
    const fs::path dir = data_dir / "rom" / "previous";
    fs::create_directories(dir, ec);
    if (!fs::exists(dir / (sha + ".nds"), ec)) fs::copy_file(rom, dir / (sha + ".nds"), ec);
}

// The kept previous ROM whose save states carry `id`, or none.
fs::path previous_rom_for(const fs::path& data_dir, uint32_t id) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(data_dir / "rom" / "previous", ec))
        if (e.path().extension() == ".nds" && rom_state_id(e.path()) == id) return e.path();
    return {};
}

// Asks for the ROM (until a supported one or Quit), keeps a copy in the data folder, builds the game with a progress
// window. Returns false when the player quits or the build fails (after saying why).
bool first_run_setup(const fs::path& base, const fs::path& data_dir, fs::path& rom_path, const fs::path& module) {
    std::error_code ec;
    const fs::path kept = data_dir / "rom" / "bkie.nds";
    for (;;) {
        if (!rom_path.empty() && fs::exists(rom_path, ec)) {
            const std::vector<uint8_t> rom = read_file(rom_path);
            const ntr::KnownRom* known = ntr::find_known_rom(ntr::sha1(rom));
            if (!known) known = ntr::find_known_rom(rom);
            if (known && known->supported && st::select_release(known->game_code)) {
                if (rom_path != kept) {
                    fs::create_directories(kept.parent_path(), ec);
                    // (the ROM it replaces: kept in rom\previous\, so states made with it can be migrated)
                    const std::string new_sha1 = ntr::to_hex(ntr::sha1(rom));
                    if (fs::exists(kept, ec)) keep_previous_rom(data_dir, kept, new_sha1);
                    std::ofstream(kept, std::ios::binary).write(reinterpret_cast<const char*>(rom.data()),
                                                                std::streamsize(rom.size()));
                    rom_path = kept;
                }
                break;
            }
            error_box(rom_path.string() + " is not a supported Spirit Tracks dump (USA: clean, D-pad, or D-pad + QoL)."
                      "\nSHA-1 " + ntr::to_hex(ntr::sha1(rom)));
        }
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Select ROM..."},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"}};
        const SDL_MessageBoxData box = {SDL_MESSAGEBOX_INFORMATION, nullptr, kTitle,
            "Welcome! Select your own Spirit Tracks (USA) dump: the clean ROM or the D-pad / D-pad + QoL patch.\n\n"
            "The game is then built on this PC from it, once (about a minute). Nothing is downloaded.",
            2, buttons, nullptr};
        int choice = 0;
        if (!SDL_ShowMessageBox(&box, &choice) || choice != 1) return false;
        rom_path = pick_rom_file();
        if (rom_path.empty()) continue;
    }

    return build_module(data_dir, rom_path, module);
}

// Builds the game from `rom_path` into `module`, with a small progress window; the work files go under `data_dir`
// (build-tools\, build-work\, opt\: removed afterwards). False after saying why when it fails.
bool build_module(const fs::path& data_dir, const fs::path& rom_path, const fs::path& module) {
    // ---- build, with a small progress window ----
    SDL_Window* window = SDL_CreateWindow(kTitle, 520, 120, 0);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    std::atomic<int> progress{0};
    std::atomic<bool> finished{false}, clang_phase{false};
    std::string error;
    std::thread worker([&] {
        const auto u8 = [](const fs::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); };
        // The compiler's files travel inside the exe: unpack them next to the work folder, remove them afterwards.
        const fs::path tools = data_dir / "build-tools";
        error = ntr::unpack_toolchain(u8(tools));
#ifdef ST_PC_CLANG
        // clang first (pc_optimizer.cpp): recompile to C, then clang -O2 compiles it; TinyCC only when that fails.
        if (error.empty()) {
            const fs::path opt = ntr::pc_opt_dir(data_dir);
            std::atomic<int> step{0};
            // (a folder an earlier build left behind holds that version's headers)
            std::string clang_error = ntr::build_folder::clear(opt);
            if (clang_error.empty())
                clang_error = ntr::build_game(u8(rom_path), u8(tools), u8(module), u8(data_dir / "build-work"), step,
                                              u8(opt / "gen"), false);
            if (clang_error.empty()) clang_error = ntr::build_folder::take_headers(tools, opt);
            if (clang_error.empty()) {
                clang_phase = true;
                clang_error = ntr::pc_clang_build(data_dir, module, progress);
            }
            ntr::build_folder::clear(opt);
            if (!clang_error.empty()) {  // (TinyCC: a working, slower game)
                std::fprintf(stderr, "setup: clang failed, TinyCC instead: %s\n", clang_error.c_str());
                clang_phase = false;
                error = ntr::unpack_toolchain(u8(tools));  // (take_headers moved the headers TinyCC needs too)
                if (error.empty())
                    error = ntr::build_game(u8(rom_path), u8(tools), u8(module), u8(data_dir / "build-work"), progress);
            }
        }
#else
        if (error.empty())
            error = ntr::build_game(u8(rom_path), u8(tools), u8(module), u8(data_dir / "build-work"), progress);
#endif
        std::error_code rm_ec;
        fs::remove_all(tools, rm_ec);
        finished = true;
    });
    const uint64_t start = SDL_GetTicks();
    while (!finished) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {}  // (closing the window waits for the build: TinyCC can't be stopped midway)
        const int p = progress;
        if (window) {
            const uint64_t s = (SDL_GetTicks() - start) / 1000;
            char clock[16];
            std::snprintf(clock, sizeof clock, " (%u:%02u)", unsigned(s / 60), unsigned(s % 60));
            const std::string title = std::string(clang_phase ? "Compiling the game with clang (best speed, once)... "
                                                  : p < 20 ? "Recompiling your ROM... " : "Building the game... ") +
                                      std::to_string(p) + "%" + clock;
            SDL_SetWindowTitle(window, title.c_str());
        }
        if (renderer) {
            SDL_SetRenderDrawColor(renderer, 24, 26, 30, 255);
            SDL_RenderClear(renderer);
            const SDL_FRect back = {20, 50, 480, 20}, bar = {20, 50, 480.0f * float(p) / 100.0f, 20};
            SDL_SetRenderDrawColor(renderer, 60, 64, 72, 255);
            SDL_RenderFillRect(renderer, &back);
            SDL_SetRenderDrawColor(renderer, 47, 158, 110, 255);
            SDL_RenderFillRect(renderer, &bar);
            SDL_RenderPresent(renderer);
        }
        SDL_Delay(30);
    }
    worker.join();
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    if (!error.empty()) {
        error_box("The game could not be built:\n" + error);
        return false;
    }
    std::fprintf(stderr, "setup: game built in %.1f s\n", double(SDL_GetTicks() - start) / 1000.0);
    return true;
}

// ---- the launcher (PC): Continue / Start game, Change ROM, Rebuild game, Open data folder and the main settings ----

// Whether `path` is a Spirit Tracks dump this program can build; else `why` says what it is.
bool supported_rom(const fs::path& path, std::string& why) {
    const std::vector<uint8_t> rom = read_file(path);
    if (rom.empty()) return why = "Cannot read " + path.string(), false;
    const ntr::KnownRom* known = ntr::find_known_rom(ntr::sha1(rom));
    if (!known) known = ntr::find_known_rom(rom);  // (a patched ROM, by CRC-32 and size)
    if (known && known->supported && st::select_release(known->game_code)) return true;
    why = path.string() + " is not a supported Spirit Tracks dump (USA: clean, D-pad, or D-pad + QoL).\nSHA-1 " +
          ntr::to_hex(ntr::sha1(rom));
    return false;
}

// The ROM kept in the data folder after setup (rom/bkie.nds); "" when none.
fs::path kept_rom(const fs::path& data_dir) {
    std::error_code ec;
    return fs::exists(data_dir / "rom" / "bkie.nds", ec) ? data_dir / "rom" / "bkie.nds" : fs::path();
}

// "Report a bug" in the launcher (before the game starts): the ROM kept, if there is one, and the settings.
void launcher_bug_report(const fs::path& data_dir, const fs::path& rom, const Settings& s) {
    ntr::BugReportInfo info{data_dir, "none", "(no ROM yet)", "-", renderer_text(s)};
    if (!rom.empty()) {
        const std::vector<uint8_t> bytes = read_file(rom);
        const ntr::Sha1Digest digest = ntr::sha1(bytes);
        const ntr::KnownRom* k = ntr::find_known_rom(digest);
        if (!k) k = ntr::find_known_rom(bytes);  // (a patched ROM, by CRC-32 and size)
        info.rom_sha1 = ntr::to_hex(digest);
        info.rom_code = k ? k->game_code
                          : bytes.size() >= 16 ? std::string(reinterpret_cast<const char*>(&bytes[12]), 4) : "?";
        info.rom_release = k ? k->description : "(not a known dump)";
    }
    std::string error;
    const fs::path report = ntr::write_bug_report(info, error);
    if (!report.empty()) ntr::open_bug_report(report, info, error);
    if (!error.empty()) error_box(error);
}

void info_box(const std::string& text) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, kTitle, text.c_str(), nullptr);
}

// Migrate: a save state made with another ROM of this game opens with that ROM (kept in rom\previous\, else the player
// selects it), built beside the game in migrate\. The player saves in the game, and the in-game save (the same for
// every dump of a release) then plays with the current ROM. `slot` 0: the player picks one (`ask`: the launcher; else
// --migrate, which only uses a kept ROM). True when `m` is ready to run.
bool prepare_migration(const fs::path& data_dir, const fs::path& current_rom, int slot, bool ask, Migration& m) {
    const uint32_t current = rom_state_id(current_rom);
    const std::string code = rom_game_code(current_rom);
    const std::vector<ForeignState> states = foreign_states(data_dir, current);
    if (states.empty()) {
        const std::string none = "There are no save states here made with another ROM of Spirit Tracks.";
        if (ask) info_box(none);
        else error_box(none);
        return false;
    }
    const ForeignState* pick = nullptr;
    if (slot) {
        for (const ForeignState& f : states)
            if (f.slot == slot) pick = &f;
        if (!pick) return error_box("Slot " + std::to_string(slot) + " was not made with another ROM of this game."), false;
    } else {
        const size_t n = std::min<size_t>(states.size(), 6);
        std::vector<std::string> labels;
        for (size_t i = 0; i < n; i++) labels.push_back("Slot " + std::to_string(states[i].slot) + " (" + states[i].when + ")");
        std::vector<SDL_MessageBoxButtonData> buttons;
        for (size_t i = 0; i < n; i++)
            buttons.push_back({i == 0 ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0u, int(i) + 1, labels[i].c_str()});
        buttons.push_back({SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"});
        const std::string text = std::to_string(states.size()) +
            " save state(s) here were made with another ROM of Spirit Tracks (a patched or clean dump), so they "
            "don't load with yours.\n\nPick one: the game opens there with that ROM. Save in the game (Menu, Save), "
            "then close the game. Your progress is then in your save file, and it plays with your current ROM.";
        const SDL_MessageBoxData box = {SDL_MESSAGEBOX_INFORMATION, nullptr, kTitle, text.c_str(), int(buttons.size()),
                                        buttons.data(), nullptr};
        int choice = 0;
        if (!SDL_ShowMessageBox(&box, &choice) || choice <= 0) return false;
        pick = &states[size_t(choice - 1)];
    }
    const std::string slot_name = "slot " + std::to_string(pick->slot);
    fs::path rom = previous_rom_for(data_dir, pick->id);
    if (rom.empty()) {
        if (!ask) return error_box("No kept ROM (rom\\previous\\) matches " + slot_name + "."), false;
        info_box("Select the ROM " + slot_name + " was made with (for example your D-pad + QoL patched dump). A copy is kept for next time.");
        const fs::path picked = pick_rom_file();
        if (picked.empty()) return false;
        std::string why;
        if (!supported_rom(picked, why)) return error_box(why), false;
        if (rom_state_id(picked) != pick->id)
            return error_box(picked.string() + " is not the ROM " + slot_name + " was made with."), false;
        keep_previous_rom(data_dir, picked, "");
        rom = previous_rom_for(data_dir, pick->id);
        if (rom.empty()) rom = picked;
    }
    if (rom_game_code(rom) != code)
        return error_box(slot_name + " is from another region (" + rom_game_code(rom) + ", your ROM is " + code +
                         "): its save would not be yours."), false;
    const fs::path dir = data_dir / "migrate", module = dir / "game" / ntr::default_module_path().filename();
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(module.parent_path(), ec);
    if (!build_module(dir, rom, module)) return false;
    m.slot = pick->slot, m.rom = rom, m.module = module;
    if (ask)
        info_box("The game now opens at " + slot_name + " with that ROM. Save in the game (Menu, Save), then close "
                 "the game: your save file then has that progress, for your current ROM.");
    return true;
}

std::string mib(uintmax_t bytes) { return std::to_string((bytes + (1u << 19)) >> 20) + " MB"; }

std::string u8_string(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

// 0: quit, 1: start the game, 2: continue from the resume state, 3: Migrate (`migration`). `rom_path` becomes the ROM the game was built from
// when the player builds again here; game/st_game.id is written after each build (removed when one fails, so the
// next start builds again). Saves, save states and settings stay.
int run_launcher(const fs::path& base, const fs::path& data_dir, fs::path& rom_path, const fs::path& module, const fs::path& id_path,
                 const std::string& exe_id, Migration& migration) {
    const fs::path settings_path = data_dir / "settings.ini";
    Settings s = load_settings(settings_path);
    bool stored = true;  // (a change that could not be written is tried once more on the way out: the game reads the file)
    ntr::launcher::Window win(kTitle, st::kHdFontData, st::kHdFontSize);
    if (!win.ok()) return 1;  // (no window for it: straight into the game, as before)
    ntr::launcher::RomArt rom_art;  // the game's paintings and logo, from the ROM: another painting each time it opens
    const int art_turn = ntr::launcher::art_turn("st", rom_path.empty() ? kept_rom(data_dir) : rom_path, data_dir);
    const auto build = [&](fs::path rom) {
        std::error_code ec;
        rom_art.stop();  // (it may be reading the ROM)
        win.hide();
        if (first_run_setup(base, data_dir, rom, module)) {
            rom_path = rom;
            if (!exe_id.empty()) std::ofstream(id_path) << exe_id << '\n';
        } else {
            fs::remove(id_path, ec);
        }
        win.show();
    };
    for (;;) {
        std::error_code ec;
        ntr::launcher::View v;
        v.app_name = "Spirit Tracks Recomp";
        v.short_name = "ST";
        v.series = "THE LEGEND OF ZELDA";
        v.title = "Spirit Tracks";
#ifdef ST_BUILD_LABEL
        v.version = ST_BUILD_LABEL;
#endif
        v.art = 1;  // (railway tracks)
        v.accent = 0xF97316;
        const fs::path rom = rom_path.empty() ? kept_rom(data_dir) : rom_path;
        const std::string name = u8_string(rom.filename());
        if (!rom.empty()) {
            v.rom_line = name + (name == "bkie.nds" ? " (USA), " : ", ") + mib(fs::file_size(rom, ec));
            v.rom_note = ntr::rom_note(rom, [](std::span<const uint8_t> b) { return ntr::find_known_rom(b); });
        }
        std::string built_id;
        if (std::ifstream f(id_path); f) std::getline(f, built_id);
        v.can_play = fs::exists(module, ec) && (exe_id.empty() || built_id == exe_id);
        v.game_line = v.can_play ? "Built for this version, " + mib(fs::file_size(module, ec))
                                 : "Not built for this version yet: Rebuild game";
        v.data_dir = u8_string(data_dir);
        v.resume_time = resume_time(data_dir / "states");
        if (const size_t n = rom.empty() ? 0 : foreign_states(data_dir, rom_state_id(rom)).size(); n) {
            v.can_migrate = true;
            v.migrate_line = std::to_string(n) + (n == 1 ? " state" : " states") +
                             " made with another ROM (for example a patched one): open one with it, save in the game";
        }
        constexpr int kWideModes[] = {0, 3, 1, 2};  // the Widescreen row: 4:3 (off), 16:10, 16:9, 21:9
        int wide = 0;
        for (int i = 1; i < 4; i++)
            if (s.wide && s.gpu && kWideModes[i] == s.wide_mode) wide = i;
        int res = 1;
        for (int i = 0; i < 4; i++)
            if (kScales[i] == s.scale) res = i;
        const bool gl = s.gpu && !s.compute;  // (the OpenGL renderer)
        v.options = {
            {"Screen", {"Touch", "Top", "Both", "Single"}, int(s.layout), {true, true, true, true}},
            {"Renderer", {"Software", "OpenGL"}, s.gpu ? 1 : 0, {true, true}},
            {"Resolution", {"2x", "4x", "6x", "8x"}, res, {s.gpu, s.gpu, s.gpu, s.gpu}},
            // (texture filtering: the OpenGL renderer only; with Compute or Software no xBR / HQ choices are shown)
            {gl ? "Texture filter" : "Texture filter (OpenGL)",
             gl ? std::vector<std::string>{"Off", "Smooth", "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"}
                : std::vector<std::string>{"Off", "Smooth"},
             gl ? std::clamp(s.tex_filter, 0, 7) : 0,
             gl ? std::vector<bool>(8, true) : std::vector<bool>{true, false}},
            {s.gpu ? "Link's clothes" : "Link's clothes (GPU)",
             {"Original", "Red", "Blue", "Purple"},
             s.gpu ? ntr::clamp_link_clothes(s.link_clothes, true) : 0,
             {true, s.gpu, s.gpu, s.gpu}},
            {"Widescreen", {"4:3", "16:10", "16:9", "21:9"}, wide, {true, s.gpu, s.gpu, s.gpu}},
            // 3D at 60 fps by blending the game's 30 fps 3D (a test: off until tried; one frame more latency).
            {"3D frame rate", {"Off", "60", "120", "144", "165", "240"}, std::clamp(s.frame_rate, 0, 5),
             {true, true, true, true, true, true}},
            {"Fullscreen", {"Off", "On"}, s.fullscreen ? 1 : 0, {true, true}},
            {"Picture size", {"Fit", "Stretch"}, s.stretch ? 1 : 0, {true, true}},
            ntr::launcher::with_badge({"HD text and menus", {"Off", "On"}, s.hd_text ? 1 : 0, {true, true}}, "BETA"),
            // Developer option, for testing only (gameplay bugs may happen; not saved): no 60 fps limit, no sound.
            {"Developer (testing only)", {"60 fps", "Unpaced"}, ntr::pad::unpaced.load() ? 1 : 0, {true, true}},
            // Developer option: the frame timing log in log.txt, with each slow frame (for slowdown reports).
            {"Performance log (developer)", {"Off", "On"}, s.perf_log ? 1 : 0, {true, true}},
            {"Dev menu (developer)", {"Off", "On"}, s.dev ? 1 : 0, {true, true}},
        };
        std::array<ntr::launcher::RomArt::Want, 2> want;
        want[0] = {"st", rom, data_dir, art_turn, true};
        rom_art.ensure(want, 0);
        v.rom_art = [&rom_art](int) { return rom_art.shown(0); };
        const ntr::launcher::Action action = win.run(v);
        if (!stored) stored = save_settings(settings_path, s);
        switch (action) {
            case ntr::launcher::Action::Quit: return 0;
            case ntr::launcher::Action::Play: return 1;
            case ntr::launcher::Action::Continue: return 2;
            case ntr::launcher::Action::Rebuild: {
                const fs::path from = kept_rom(data_dir);
                build(from.empty() ? rom_path : from);  // (none at all: the setup asks for one)
                break;
            }
            case ntr::launcher::Action::ChangeRom: {
                const fs::path picked = pick_rom_file();
                std::string why;
                if (picked.empty()) break;
                if (!supported_rom(picked, why)) {
                    error_box(why);
                    break;
                }
                build(picked);
                break;
            }
            case ntr::launcher::Action::OpenFolder: {
                fs::create_directories(data_dir, ec);
                const auto u8 = fs::absolute(data_dir, ec).generic_u8string();
                const std::string url = "file:///" + std::string(u8.begin(), u8.end());
                if (!SDL_OpenURL(url.c_str())) error_box("Cannot open " + url + ": " + SDL_GetError());
                break;
            }
            case ntr::launcher::Action::ReportBug: launcher_bug_report(data_dir, rom, s); break;
            case ntr::launcher::Action::Migrate:
                win.hide();
                if (prepare_migration(data_dir, rom, 0, true, migration)) return 3;
                win.show();
                break;
            case ntr::launcher::Action::Changed: {
                const int c = v.options[size_t(win.changed_option)].chosen;
                switch (win.changed_option) {
                    case 0: s.layout = Layout(c); break;
                    case 1: s.gpu = c >= 1, s.compute = false; break;
                    case 2: s.scale = kScales[c]; break;
                    case 3:
                        if (c == 0 || (s.gpu && !s.compute)) s.tex_filter = std::clamp(c, 0, 7);
                        break;
                    case 4:
                        if (c == 0 || s.gpu) s.link_clothes = ntr::clamp_link_clothes(c, true);
                        break;
                    case 5:
                        s.wide = c != 0;
                        if (c) s.wide_mode = kWideModes[c];
                        break;
                    case 6:
                        s.frame_rate = std::clamp(c, 0, 5);
                        s.interp = s.frame_rate > 0;
                        break;
                    case 7: s.fullscreen = c == 1; break;
                    case 8: s.stretch = c == 1; break;
                    case 9: s.hd_text = c == 1; break;
                    case 10: ntr::pad::unpaced = c == 1; break;  // (not saved: the next start is paced)
                    case 11: s.perf_log = c == 1; break;
                    case 12: s.dev = c == 1; break;
                    default: break;
                }
                stored = save_settings(settings_path, s);
                break;
            }
            default: break;
        }
    }
}
#endif

}  // namespace

int main(int argc, char** argv) {
    // ---- arguments ----
    fs::path rom_path, save_path, data_dir, script_path, load_state_arg, module_path = ntr::default_module_path();
    uint64_t exit_after = 0;
    std::string record_opening, record_key;
    int pad_mode_arg = -1;  // --pad-mode
    int zelda_move_arg = -1;  // --zelda-move
    int link_outfit_arg = -1; // --link-outfit
    int virtual_stylus_arg = -1;  // --virtual-stylus
    bool adventure_menu_arg = false;  // --adventure-menu
    bool fullscreen_arg = false, unpaced = false;
    int stretch_arg = -1;
    bool dev_arg = false, read_only_save = false, continue_arg = false, wide_arg = false, wide21_arg = false, wide1610_arg = false;
    int window_arg_w = 0, window_arg_h = 0;  // --window WxH: the window's size at the start
    bool test_settings_arg = false;            // --test-settings: a scripted run reads settings.ini (it never writes it)
    bool fps_probe_arg = false, hd_text_arg = false, setup_arg = false, no_launcher_arg = false;
    int migrate_arg = 0;
    Migration migration;
    bool perf_log_arg = false;
    bool interpolate_arg = false, gx_probe_arg = false, gx_check_arg = false;
    int vsync_arg = -1;        // -1 unset, 0 off, 1 on
    int smooth_cuts_arg = -1;  // -1 unset, 0 off, 1 on
    uint64_t gx_dump_arg = 0;
    std::string renderer_arg, textures_arg, link_clothes_arg, frame_rate_arg, cinema_arg, screen_filter_arg, upscaler_arg;
    bool lighting_arg = false;
    int ao_arg = -1;
    int glow_arg = -1;
    std::string warp_arg;          // --warp SCENE
    int warp_map_arg = 0, warp_entrance_arg = 0;
    int music_volume_arg = -1, sfx_volume_arg = -1, beep_volume_arg = -1, mute_background_arg = -1;
    int scale_arg = 0, fixes_arg = -1, language_arg = -2, filter_strength_arg = -1, upscaler_sharpness_arg = -1, master_volume_arg = -1, audio_mode_arg = -1, audio_rate_arg = -1;
    std::string audio_pack_arg;  // --audio-pack <folder> (audio_pack_dir in settings.ini)
    fs::path music_dir_arg;      // --music-dir <folder>: the player's own music, if not <data dir>/my-music
    int music_arg = -1;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        const bool has = i + 1 < argc;
        if (a == "--save-file" && has) save_path = argv[++i];
        else if (a == "--data-dir" && has) data_dir = argv[++i];
        else if (a == "--input-script" && has) script_path = argv[++i];
        else if (a == "--exit-after-frames" && has) exit_after = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--module" && has) module_path = argv[++i];
        else if (a == "--renderer" && has) renderer_arg = argv[++i];
        else if (a == "--scale" && has) scale_arg = std::atoi(argv[++i]);
        else if (a == "--fullscreen") fullscreen_arg = true;
        else if (a == "--stretch" && has) {
            const std::string v = argv[++i];
            stretch_arg = (v == "1" || v == "on" || v == "true") ? 1 : 0;
        }
        else if (a == "--unpaced") unpaced = true;
        else if (a == "--dev") dev_arg = true;
        else if (a == "--load-state" && has) load_state_arg = argv[++i];
        else if (a == "--warp" && has) {
            warp_arg = argv[++i];
            const auto number = [&](int& out) {  // (the optional room, then spawn: plain numbers)
                if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9') out = std::atoi(argv[++i]);
            };
            number(warp_map_arg);
            number(warp_entrance_arg);
        }
        else if (a == "--read-only-save") read_only_save = true;
        else if (a == "--record-opening" && has)  // (the launcher's video of the opening, in a hidden window: opening_video.hpp)
            record_opening = argv[++i], exit_after = ntr::opening_video::kRangeST.last + 2;
        else if (a == "--record-key" && has) record_key = argv[++i];
        else if (a == "--window" && has) std::sscanf(argv[++i], "%dx%d", &window_arg_w, &window_arg_h);  // (tests: WxH)
        else if (a == "--test-settings") test_settings_arg = true;
        else if (a == "--continue") continue_arg = true;
        else if (a == "--start-slot" && has) migration.slot = std::atoi(argv[++i]);  // (Android Migrate: ROM, --module given)
        else if (a == "--migrate" && has) migrate_arg = std::atoi(argv[++i]);  // (PC: Migrate that slot, no launcher)
        else if (a == "--wide") wide_arg = true;
        else if (a == "--wide21") wide_arg = wide21_arg = true;
        else if (a == "--wide1610") wide_arg = wide1610_arg = true;
        else if (a == "--fps-probe") fps_probe_arg = true;
        else if (a == "--interpolate") interpolate_arg = true;
        else if (a == "--vsync") vsync_arg = 1;
        else if (a == "--no-vsync") vsync_arg = 0;
        else if (a == "--smooth-cuts") smooth_cuts_arg = 1;
        else if (a == "--no-smooth-cuts") smooth_cuts_arg = 0;
        else if (a == "--frame-rate" && has) frame_rate_arg = argv[++i];
        else if (a == "--cinema" && has) cinema_arg = argv[++i];
        else if (a == "--lighting") lighting_arg = true;
        else if (a == "--contact-shadows" && i + 1 < argc) ao_arg = std::clamp(std::atoi(argv[++i]), 0, 2);
        else if (a == "--glow" && i + 1 < argc) glow_arg = std::clamp(std::atoi(argv[++i]), 0, 2);
        else if (a == "--screen-filter" && has) screen_filter_arg = argv[++i];
        else if (a == "--filter-strength" && has) filter_strength_arg = std::atoi(argv[++i]);
        else if (a == "--upscaler" && has) upscaler_arg = argv[++i];
        else if (a == "--upscaler-sharpness" && has) upscaler_sharpness_arg = std::atoi(argv[++i]);
        else if (a == "--volume" && has) master_volume_arg = std::atoi(argv[++i]);
        else if (a == "--music-volume" && has) music_volume_arg = std::atoi(argv[++i]);
        else if (a == "--sfx-volume" && has) sfx_volume_arg = std::atoi(argv[++i]);
        else if (a == "--beep-volume" && has) beep_volume_arg = std::atoi(argv[++i]);
        else if (a == "--mute-background" && has) mute_background_arg = std::atoi(argv[++i]);
        else if (a == "--audio-mode" && has) audio_mode_arg = std::atoi(argv[++i]);
        else if (a == "--audio-rate" && has) audio_rate_arg = std::atoi(argv[++i]);
        else if (a == "--audio-pack" && has) audio_pack_arg = argv[++i];
        else if (a == "--music" && has) music_arg = std::atoi(argv[++i]);
        else if (a == "--music-dir" && has) music_dir_arg = argv[++i];
        else if (a == "--perf-log") perf_log_arg = true;
        else if (a == "--gx-probe") gx_probe_arg = true;
        else if (a == "--gx-check") gx_check_arg = true;
        else if (a == "--gx-dump-at-frame" && has) gx_dump_arg = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--textures" && has) textures_arg = argv[++i];
        else if (a == "--link-clothes" && has) link_clothes_arg = argv[++i];
        else if (a == "--adventure-menu") adventure_menu_arg = true;
        else if (a == "--virtual-stylus" && has) {
            const std::string m = argv[++i];
            virtual_stylus_arg = m == "off" ? 0 : m == "fallback" ? 1 : m == "always" ? 2 : -2;
            if (virtual_stylus_arg == -2) {
                std::fprintf(stderr, "--virtual-stylus takes off, fallback or always, not %s\n", m.c_str());
                return 2;
            }
        }
        else if (a == "--pad-mode" && has) {
            const std::string m = argv[++i];
            pad_mode_arg = m == "auto" ? 0 : m == "controller" ? 1 : m == "touch" ? 2 : -2;
            if (pad_mode_arg == -2) {
                std::fprintf(stderr, "--pad-mode takes auto, controller or touch, not %s\n", m.c_str());
                return 2;
            }
        }
        else if (a == "--zelda-move" && has) {
            const std::string m = argv[++i];
            zelda_move_arg = m == "path" ? 0 : m == "free" ? 1 : m == "direct" ? 2 : -2;
            if (zelda_move_arg == -2) {
                std::fprintf(stderr, "--zelda-move takes path, free or direct, not %s\n", m.c_str());
                return 2;
            }
        }
        else if (a == "--link-outfit" && has) {
            const std::string m = argv[++i];
            link_outfit_arg = (m == "story" || m == "0") ? 0 : (m == "green" || m == "1") ? 1 : (m == "uniform" || m == "2") ? 2 : -2;
            if (link_outfit_arg == -2) {
                std::fprintf(stderr, "--link-outfit takes story, green or uniform, not %s\n", m.c_str());
                return 2;
            }
        }
        else if (a == "--fixes" && has) fixes_arg = std::atoi(argv[++i]);
        else if (a == "--hd-text") hd_text_arg = true;
        else if (a == "--no-launcher") no_launcher_arg = true;
        else if (a == "--setup") setup_arg = true;  // (PC: build the game again from the kept ROM, or a new one)
        else if (a == "--language" && has) {
            language_arg = parse_language(argv[++i]);
            if (language_arg < kLangAuto) {
                std::fprintf(stderr, "unknown language %s (expected auto, en, fr, es, ja, de or it)\n", argv[i]);
                return 2;
            }
        }
        else if (a == "--no-settings") {}  // (accepted: tests never write settings anyway, see below)
        else if (ntr::boss_rush_host::is_boss_rush_cli_arg(a)) {}  // parsed by parse_cli_args below
        else if (!a.empty() && a[0] != '-' && rom_path.empty()) rom_path = a;
        else {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    const bool testing = !script_path.empty() || exit_after != 0;

    // Fingers are handled as fingers (the touch screen), not as a pretend mouse.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
#ifdef __ANDROID__
    // A phone's pen (S Pen) is a finger here. SDL also makes it a mouse with its left button held, and on the ship and the
    // train that mouse aims the cannon: the pen could not turn the camera there.
    SDL_SetHint(SDL_HINT_PEN_MOUSE_EVENTS, "0");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    const fs::path base = SDL_GetBasePath() ? fs::path(SDL_GetBasePath()) : fs::path(".");

    // ---- where settings and saves live: --data-dir, else data\ next to the program (portable.txt), else per user ----
    std::error_code ec;
    if (data_dir.empty()) {
        if (fs::exists(base / "portable.txt", ec)) {
            data_dir = base / "data";
        } else if (char* pref = SDL_GetPrefPath("ST-Recomp", ST_DATA_NAME)) {
            data_dir = pref;
            SDL_free(pref);
        }
    }
    // Everything printed from here on also goes to <data>/log.txt (log_file.hpp), for bug reports.
    if (!testing) {
        ntr::log::start(data_dir);
        std::fprintf(stderr, "%s, %s\n", kTitle, SDL_GetPlatform());
        if (const std::string cpu = ntr::cpu_model(); !cpu.empty())
            std::fprintf(stderr, "cpu: %s, %d threads\n", cpu.c_str(), SDL_GetNumLogicalCPUCores());
    }
#ifdef __ANDROID__
    // A shell APK (built with -PstShell) carries no game: the recompiled game is copied beside the ROM instead
    // (game/libst_game.so in the app's files), so a change to the program needs only the small APK reinstalled. A
    // module there is used in either APK.
    // (SDL_GetBasePath is not the files dir on Android: use the internal storage path.)
    if (const char* files = SDL_GetAndroidInternalStoragePath();
        files && module_path == ntr::default_module_path() && fs::exists(fs::path(files) / "game" / "libst_game.so", ec))
        module_path = fs::path(files) / "game" / "libst_game.so";
#endif
#ifdef ST_PC_SETUP
    // No st_game next to the program (a release zip): the game lives in the data folder, built here from the player's
    // ROM on the first start (or with --setup); the ROM is kept there too.
    if (module_path == ntr::default_module_path() && !fs::exists(module_path, ec)) {
        module_path = data_dir / "game" / ntr::default_module_path().filename();  // (st_game.dll, libst_game.so)
        // (a migration's build of another ROM, left by the last run: Windows keeps the module it loaded until the
        // program ends, so it is removed here, the next time)
        if (!migrate_arg) fs::remove_all(data_dir / "migrate", ec);
        if (rom_path.empty() && !fs::exists(base / "rom" / "bkie.nds", ec) && fs::exists(data_dir / "rom" / "bkie.nds", ec))
            rom_path = data_dir / "rom" / "bkie.nds";
        // The built game belongs to the exe that built it (its runtime, recompiler and hook lists): a new exe (an
        // update) rebuilds it from the kept ROM, without asking. game/st_game.id holds the builder exe's SHA-1.
        const fs::path id_path = data_dir / "game" / "st_game.id";
        std::string exe_id;
        if (const std::string exe = ntr::win_exe_path(); !exe.empty())
            if (const std::vector<uint8_t> bytes = read_file(fs::u8path(exe)); !bytes.empty())
                exe_id = ntr::to_hex(ntr::sha1(bytes));
        std::string built_id;
        if (std::ifstream f(id_path); f) std::getline(f, built_id);
        const bool stale = !exe_id.empty() && built_id != exe_id;
        if (setup_arg || stale || !fs::exists(module_path, ec)) {
            if (rom_path.empty() && fs::exists(base / "rom" / "bkie.nds", ec)) rom_path = base / "rom" / "bkie.nds";
            if (!first_run_setup(base, data_dir, rom_path, module_path)) return 0;
            if (!exe_id.empty()) std::ofstream(id_path) << exe_id << '\n';
        }
        // The launcher (Change ROM, Rebuild game, settings) before the game; scripted tests and --continue skip it.
        if (!testing && !continue_arg && !no_launcher_arg) {
            const int chosen = run_launcher(base, data_dir, rom_path, module_path, id_path, exe_id, migration);
            if (chosen == 0) return 0;
            continue_arg = chosen == 2;
        }
        if (migrate_arg > 0 && !prepare_migration(data_dir, rom_path.empty() ? kept_rom(data_dir) : rom_path,
                                                  migrate_arg, false, migration))
            return 1;
        // Migrate: the game runs with the state's ROM, built in migrate\ (the save file stays the same one).
        if (migration.slot && !migration.rom.empty())
            rom_path = migration.rom, module_path = migration.module, continue_arg = false;
    }
#endif
    if (rom_path.empty()) rom_path = base / "rom" / "bkie.nds";
    if (save_path.empty()) save_path = data_dir / "saves" / "bkie.sav";
    const fs::path settings_path = data_dir / "settings.ini";

    // ---- the ROM and the recompiled game ----
    std::vector<uint8_t> rom = read_file(rom_path);
    if (rom.empty()) return error_box("Cannot read the game ROM: " + rom_path.string()), 1;
    const ntr::Sha1Digest digest = ntr::sha1(rom);
    const std::string rom_sha1 = ntr::to_hex(digest);
    const ntr::KnownRom* known = ntr::find_known_rom(digest);
    if (!known) known = ntr::find_known_rom(rom);  // (a patched ROM, by CRC-32 and size)
    if (!known || !known->supported || !st::select_release(known->game_code, known->revision))
        return error_box(rom_path.string() + " is not a supported Spirit Tracks dump (USA: clean, D-pad, or D-pad + QoL; "
                         "Europe: Rev 0 or Rev 1).\nSHA-1 " +
                         rom_sha1), 1;
    st::train::set_release(known->game_code, known->revision);
    st::prompt::set_release(known->game_code, known->revision);
    const bool zelda_ok = st::zelda::usable(known->game_code, known->revision);  // (Phantom Zelda: the USA release's)
    const bool link_outfit_ok = st::outfit::set_release(known->game_code, known->revision);
    ntr::pad::link_outfit_ok.store(link_outfit_ok);
    const bool flute_buttons_ok = st::flute_buttons::flute_hooks_available(known->game_code, known->revision);
    st::set_ptbr_glyph_remap(known->region && std::strstr(known->region, "PT-BR") != nullptr);
    ntr::GameCode code;
    std::string error, module_rom;
    if (!ntr::load_game_module(module_path, code, module_rom, error)) return error_box(error), 1;
    // The clean, D-pad and D-pad + QoL ROMs share one recompiled game (known_roms.cpp): the module's ARM9 code decides
    // the D-pad controls (a module built from a patched ROM has them, with any of the three), the ROM gives the files
    // and the ARM7 (the QoL changes). A module made from another game or an unlisted ROM is still refused.
    const ntr::KnownRom* module_known = nullptr;
    for (const ntr::KnownRom& r : ntr::known_roms())
        if (*r.sha1_hex && module_rom == r.sha1_hex) module_known = &r;
    if (!module_known || std::string(module_known->game_code) != known->game_code ||
        module_known->revision != known->revision)
        return error_box(module_path.string() + " was built from a ROM this program does not know (SHA-1 " + module_rom +
                         "): rebuild it (python scripts/build.py build) from a Spirit Tracks (USA) dump."), 1;
    SDL_Log("ROM: %s (%s); game built from %s", known->region, rom_sha1.c_str(), module_known->region);
    // A game built from a patched ROM: Button actions take over from the patch's own code where every place it
    // changes has a hook (st_actions.hpp, patch_takes_over: the USA D-pad and D-pad + QoL patches; st_pad.cpp). A game
    // built from another patched dump plays Link with the patch's own code: then no Button actions here (the menu says
    // why). For testing them on such a dump anyway, PC and phone, as in Phantom Hourglass: pad-hooks-on-patched.txt in
    // the data folder (or ST_PAD_HOOKS_ON_PATCHED=1).
    const bool module_patched = std::strstr(module_known->region, "patch") != nullptr;
    const bool takes_over = module_patched && st::actions::patch_takes_over(module_known->sha1_hex);
    std::error_code test_ec;
    const bool force_hooks =
        std::getenv("ST_PAD_HOOKS_ON_PATCHED") || fs::exists(data_dir / "pad-hooks-on-patched.txt", test_ec);
    const bool rom_patched = module_patched && !takes_over && !force_hooks;
    st::set_pad_patched(takes_over);
    if (module_patched)
        SDL_Log("pad: game built from a patched ROM (%s): Button actions %s", module_known->region,
                rom_patched ? "off (its own controls)" : takes_over ? "on (they take over)" : "on (testing)");
    std::vector<ScriptStep> script;
    if (!script_path.empty() && !load_script(script_path, script, error)) return error_box(error), 1;

    Settings settings = testing && !test_settings_arg ? Settings{} : load_settings(settings_path);
    // (the Single layout's seam camera, another framing to try in game: PT_SEAM="s,cy,k", single_screen.hpp)
    if (const char* seam = std::getenv("PT_SEAM"); seam && !ntr::parse_seam_view(seam, ntr::seam_view()))
        std::fprintf(stderr, "PT_SEAM=%s: not s,cy,k (s 1-4, cy 0-2, k 0 or 1); left as it was\n", seam);
    int flute_song_pick = 0;  // (the menu's "play a song" row: the song chosen)
#ifndef __ANDROID__
#ifndef __ANDROID__
    ntr::pad::flute_auto_duet.store(settings.auto_duet);  // (the menu's Auto Duet; the phone has its own switch)
    ntr::pad::flute_auto_blow.store(settings.auto_blow);  // (the menu's Auto Blow; the phone sends its own)
    ntr::pad::flute_buttons.store(settings.flute_buttons && flute_buttons_ok);
    ntr::pad::button_text_rules.store(st::dialogue::has_rules());  // (the phone's Button names in text: none without)
#endif  // (the phone sends its own, kept as "auto_duet", before the game starts: DsPad.setAutoDuet)
#endif
    if (testing) settings.language = kLangEn;  // scripted tests stay deterministic unless --language overrides it
    if (testing) settings.adventure_menu = false;  // (and their Start is the game's own, unless --adventure-menu)
    if (fullscreen_arg) settings.fullscreen = true;
    if (stretch_arg >= 0) settings.stretch = stretch_arg != 0;
    if (wide_arg) settings.wide = true;
    if (pad_mode_arg >= 0) settings.pad_mode = pad_mode_arg;
    if (zelda_move_arg >= 0) settings.zelda_move = zelda_move_arg;
    if (virtual_stylus_arg >= 0) settings.virtual_stylus = virtual_stylus_arg;
    if (adventure_menu_arg) settings.adventure_menu = true;
    if (wide21_arg) settings.wide_mode = 2;
    if (wide1610_arg) settings.wide_mode = 3;
    if (textures_arg == "pixels" || textures_arg == "off" || textures_arg == "0") settings.tex_filter = 0;
    else if (textures_arg == "smooth" || textures_arg == "sharp" || textures_arg == "1") settings.tex_filter = 1;
    else if (textures_arg == "xbr" || textures_arg == "xbr2" || textures_arg == "2") settings.tex_filter = 2;
    else if (textures_arg == "xbr3" || textures_arg == "3") settings.tex_filter = 3;
    else if (textures_arg == "xbr4" || textures_arg == "4") settings.tex_filter = 4;
    else if (textures_arg == "hq2" || textures_arg == "5") settings.tex_filter = 5;
    else if (textures_arg == "hq3" || textures_arg == "6") settings.tex_filter = 6;
    else if (textures_arg == "hq4" || textures_arg == "7") settings.tex_filter = 7;
    if (!link_clothes_arg.empty())
        settings.link_clothes = ntr::parse_link_clothes(link_clothes_arg, /*allow_purple=*/true);
    if (fixes_arg >= 0 && fixes_arg <= 3) settings.fixes = fixes_arg;
    if (hd_text_arg) settings.hd_text = true;
    if (interpolate_arg) settings.frame_rate = 1;
    if (vsync_arg >= 0) settings.vsync = vsync_arg != 0;
    if (smooth_cuts_arg >= 0) settings.smooth_cuts = smooth_cuts_arg != 0;
    if (frame_rate_arg == "off" || frame_rate_arg == "0") settings.frame_rate = 0;
    else if (frame_rate_arg == "60" || frame_rate_arg == "1") settings.frame_rate = 1;
    else if (frame_rate_arg == "120" || frame_rate_arg == "2") settings.frame_rate = 2;
    else if (frame_rate_arg == "144" || frame_rate_arg == "3") settings.frame_rate = 3;
    else if (frame_rate_arg == "165" || frame_rate_arg == "4") settings.frame_rate = 4;
    else if (frame_rate_arg == "240" || frame_rate_arg == "5") settings.frame_rate = 5;
    settings.interp = settings.frame_rate > 0;
    if (lighting_arg) settings.rt_light = true;
    if (ao_arg >= 0) settings.contact_shadows = ao_arg;
    if (glow_arg >= 0) settings.glow = glow_arg;
    if (!cinema_arg.empty()) {
        const size_t colon = cinema_arg.find(':');
        settings.cinema_bars = std::clamp(std::atoi(cinema_arg.substr(0, colon).c_str()), 0, 2);
        if (colon != std::string::npos)
            settings.cinema_dof = std::clamp(std::atoi(cinema_arg.substr(colon + 1).c_str()), 0, 2);
    }
    if (!screen_filter_arg.empty()) settings.screen_filter = int(ntr::parse_screen_filter(screen_filter_arg));
    if (filter_strength_arg >= 0) settings.filter_strength = std::clamp(filter_strength_arg, 0, 100);
    if (!upscaler_arg.empty()) settings.upscaler = int(ntr::parse_upscaler(upscaler_arg));
    if (upscaler_sharpness_arg >= 0)
        settings.upscaler_sharpness = ntr::clamp_upscaler_sharpness(upscaler_sharpness_arg);
    if (link_outfit_arg >= 0) settings.link_outfit = link_outfit_arg;
    st::outfit::set_mode(st::outfit::from_index(settings.link_outfit));
    if (master_volume_arg >= 0) settings.master_volume = std::clamp(master_volume_arg, 0, 100);
    if (music_volume_arg >= 0) settings.music_volume = std::clamp(music_volume_arg, 0, 100);
    if (sfx_volume_arg >= 0) settings.sfx_volume = std::clamp(sfx_volume_arg, 0, 100);
    if (beep_volume_arg >= 0) settings.beep_volume = std::clamp(beep_volume_arg, 0, 100);
    if (mute_background_arg >= 0) settings.mute_background = mute_background_arg == 1;
    if (audio_mode_arg >= 0) pt::remaster::audio::setAudioMode(settings.audio, audio_mode_arg);
    if (audio_rate_arg >= 0) settings.audio.outputSampleRate = audio_rate_arg >= 96000 ? 96000 : 48000;
    if (!audio_pack_arg.empty()) settings.audio.packDirectory = audio_pack_arg;
    if (music_arg >= 0 && music_arg < pt::remaster::audio::kMusicChoices)
        settings.audio.music = pt::remaster::audio::MusicChoice(music_arg);
    // The frame timing log (perf_log.hpp): always the summaries in perf.txt; the developer option (or --perf-log)
    // also writes them to the log, with every slow frame and melonDS's render time.
    // (--perf-log is for this run only, not saved. On Android the launcher's switch passes it: settings.ini's is not used.)
#ifdef __ANDROID__
    const bool perf_on = perf_log_arg;
#else
    const bool perf_on = perf_log_arg || settings.perf_log;
#endif
    ntr::perf::set_enabled(perf_on);
    ntr::set_render_timing(perf_on);
    if (!testing) {
        ntr::perf::start(data_dir, std::string(kTitle) + " on " + SDL_GetPlatform() + ", " +
                                      std::to_string(SDL_GetNumLogicalCPUCores()) + " CPU threads");
    }
    if (language_arg >= kLangAuto) settings.language = language_arg;
    {  // (--renderer compute: developers only, for this run; renderer_choice.hpp)
        const auto c = ntr::renderer_choice::from_arg(renderer_arg, {settings.gpu, settings.compute});
        settings.gpu = c.gpu, settings.compute = c.compute;
    }
    if (std::find(std::begin(kScales), std::end(kScales), scale_arg) != std::end(kScales)) settings.scale = scale_arg;
#ifdef __ANDROID__
    settings.layout = Layout::Bottom;  // (on the phone the on-screen pad chooses the screens: it starts on the touch screen)
#endif
    ntr::pad::fps = settings.fps;
    ntr::pad::fps_corner = settings.fps_corner;
    st::set_hd_text_enabled(settings.hd_text, settings.subtitles);
    ntr::load_hd_art(data_dir, settings.hd_text);

    // ---- window: the largest whole multiple of the DS screen that fits the desktop with room to spare ----
    SDL_Rect usable{0, 0, 1280, 720};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable);
    const int scale = std::max(1, std::min(int(usable.w * 0.9) / kW, int(usable.h * 0.85) / kH));
    ntr::set_gl_attributes();
#ifdef __ANDROID__
    const SDL_WindowFlags window_flags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_OPENGL;
#else
    const SDL_WindowFlags window_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_OPENGL |
                                         (record_opening.empty() ? 0 : SDL_WINDOW_HIDDEN);
#endif
    SDL_Window* window = SDL_CreateWindow(kTitle, window_arg_w > 0 ? window_arg_w : kW * scale,
                                          window_arg_h > 0 ? window_arg_h : kH * scale, window_flags);
    if (!window) return error_box(std::string("Cannot open a window: ") + SDL_GetError()), 1;
    SDL_SetWindowMinimumSize(window, kW, kH);
    if (settings.fullscreen) SDL_SetWindowFullscreen(window, true);


    // ---- sound: 48 kHz stereo, as the runtime makes it, or enhanced audio (game_audio.hpp) ----
    ntr::GameAudio audio;
    audio.set_music_folders(music_dir_arg.empty() ? data_dir / "my-music" : music_dir_arg, data_dir / "made-music");
    audio.open();

    // ---- the game, on its own thread with a large stack (the recompiled code nests deeply) ----
    const bool is_europe = std::strcmp(known->game_code, "BKIP") == 0;  // (German and Italian too)
    Shared shared;
    shared.zelda_ok = zelda_ok, shared.zelda_move = settings.zelda_move;
    shared.link_outfit_ok = link_outfit_ok;
    shared.flute_buttons_ok = flute_buttons_ok;
    shared.flute_buttons = settings.flute_buttons && flute_buttons_ok;
    ntr::pad::flute_buttons_ok.store(flute_buttons_ok);
    shared.shop_ok = st::shop::usable(known->game_code, known->revision);
    shared.rail_ok = st::rail::known_release(known->game_code);
    shared.menus_ok = st::menus::usable(known->game_code, known->revision);
    shared.view = settings;
    shared.europe = is_europe;
    shared.rom_patched = rom_patched;
    // The menu's pictures and the action prompt's bubble, from this ROM (nothing of the game's art is in the program:
    // rom_art.hpp).
    shared.menu_pictures = ntr::menu_pictures(rom, ntr::MenuGame::SpiritTracks);
    {
        std::string lc_err;
        shared.link_clothes_ok = ntr::global_link_costumes().load_from_rom(rom, /*spirit_tracks=*/true, &lc_err);
        if (!shared.link_clothes_ok && !lc_err.empty())
            std::fprintf(stderr, "st: Link's clothes unavailable (%s)\n", lc_err.c_str());
        ntr::pad::link_clothes_ok.store(shared.link_clothes_ok);
        ntr::set_link_costume_swap(shared.link_clothes_ok ? &ntr::link_costume_swap_callback : nullptr);
        ntr::set_link_sprites(shared.link_clothes_ok ? ntr::link_costume_sprites() : nullptr);
    }
    if (!is_europe) shared.adventure_art.build(rom);  // (the USA release's file names)
#ifndef __ANDROID__
    shared.rom_name = std::string(known->region ? known->region : "") + " (" + known->game_code + ")";
#endif
#ifdef __ANDROID__
    ntr::publish_menu_pictures(shared.menu_pictures);  // (the phone's menu: GameMenu.java)
#endif
    if (std::error_code ec; fs::exists(data_dir / "pad-debug.txt", ec)) st::set_pad_debug(true);  // (testing)
    // (testing a graphics reset: gpu-reset.txt holds the frame it comes at, then "hang" for a real one)
    if (std::ifstream reset(data_dir / "gpu-reset.txt"); reset) {
        std::string how;
        reset >> shared.gpu_reset_at >> how;
        shared.gpu_reset_hang = how == "hang";
    }
    shared.shot_dir = data_dir / "screenshots";
    shared.state_dir = data_dir / "states";
    shared.dev_state_dir = ntr::dev::dev_states_dir(data_dir);
    shared.dev_states = int(ntr::dev::list_dev_states(shared.dev_state_dir).size());
    // Developer: the Dev rows on the menu (--dev, or dev=1), and a state to start from.
    bool dev = dev_arg || settings.dev;  // (INFO's Developer tab can turn it on or off)
    ntr::game::dev_tools()->set_on(dev);
    st::dialogue::set_page_log(dev);  // (--dev: each message's page CRCs in the log, to write Button names rules)
    std::vector<ntr::dev::TestState> test_states = dev ? ntr::dev::list_test_states(data_dir)
                                                       : std::vector<ntr::dev::TestState>{};
    std::vector<ntr::dev::DevState> dev_state_list;  // (the Dev category's list of dev states, newest first)
    // The story save library (dev/saves/, dev_save.hpp; the launcher imports a save pack into it), and the save the
    // dev sandbox starts on next: one of them, or (empty) the 100% dev save.
    std::vector<ntr::dev::SandboxSave> sandbox_list = dev ? ntr::dev::list_sandbox_saves(data_dir)
                                                          : std::vector<ntr::dev::SandboxSave>{};
    std::filesystem::path sandbox_file;
    std::string sandbox_label;
    const auto sandbox_image = [&] {
        return sandbox_file.empty() ? ntr::dev::sandbox_save(data_dir) : ntr::dev::read_save_image(sandbox_file);
    };
    [[maybe_unused]] ntr::dev::State dev_pick;  // (the Dev category's choices: the test state, the dev state)
    ntr::pad::dev_enabled.store(dev);
    if (dev) {  // (the Android menu's list of test states)
        std::lock_guard<std::mutex> lock(ntr::pad::dev_data_mutex);
        ntr::pad::test_states_list.clear();
        for (const ntr::dev::TestState& t : test_states) ntr::pad::test_states_list.push_back(t.label);
    }
    shared.debug_about = std::string(known->game_code) + " " + known->description + "  build " +
#ifdef ST_BUILD_LABEL
                         ST_BUILD_LABEL;
#else
                         "dev";
#endif
    if (!load_state_arg.empty()) {
        const fs::path f = ntr::dev::find_test_state(load_state_arg, data_dir);
        if (f.empty()) return error_box("--load-state: no such state: " + load_state_arg.string()), 2;
        shared.test_state_load = f;  // (taken by the game thread once it runs)
    }
    if (!warp_arg.empty()) {  // (st_warp.hpp: the first scene change Link makes leads there; no --dev needed)
        ntr::dev::Adapter& dev_tools = *ntr::game::dev_tools();
        const int to = dev_tools.find_warp(warp_arg);
        std::string why;
        if (to < 0) return error_box("--warp: no such scene: " + warp_arg + " (0-120 or a name such as f_htown)"), 2;
        if (!dev_tools.warp(to, warp_map_arg, warp_entrance_arg, ntr::dev::WarpMode::Armed, why))
            return error_box("--warp: " + why), 2;
        dev_pick.warp = to, dev_pick.warp_room = warp_map_arg, dev_pick.warp_entrance = warp_entrance_arg;
    }
    Host host(shared, window, audio, std::move(script), exit_after, unpaced);
    host.set_start_slot(migration.slot);
    // (a benchmark, --exit-after-frames without a script, may start from the resume state: --continue)
    // (Migrate writes no resume state: it would be one of the other ROM)
    if (!record_opening.empty()) host.record_opening(record_opening, record_key);
    host.set_resume(continue_arg && script_path.empty(), !testing && !migration.slot);
#ifdef __ANDROID__
    const bool lifecycle_watch_registered = SDL_AddEventWatch(watch_android_lifecycle, &shared);
    if (!lifecycle_watch_registered) std::fprintf(stderr, "android: could not register SDL lifecycle event watch: %s\n", SDL_GetError());
#endif
    GameThreadArgs args{&shared, window, &host, std::move(rom), code, {}};
    args.keep_rom = dev || !script_path.empty();  // (developers and test scripts: the dev sandbox)
    shared.can_restart = args.keep_rom;
    args.options.save_data = read_file(save_path);
    args.options.console_name = "Link";
    args.options.language = resolve_language(settings.language, is_europe);
    ntr::set_ui_spanish(args.options.language == kLangEs);
    args.options.clock = testing ? ntr::Runtime::kClockLeft : settings.clock;
    args.options.clock_days = settings.clock_days;
    host.set_clock(args.options.clock, settings);
    // Elad's performance patches (#138, #139, #140, #141), on by default:
    args.options.spi_instant = true;  // touchscreen/mic SPI transfers complete at once
    args.options.rtc_batch = 32, args.options.spu_batch = 8;  // fewer RTC/SPU scheduler events a frame
    args.options.sync_cycles = 256, args.options.sync_after_frame = 1200;  // CPU sync interval, after boot
    args.options.mic_fast = true;  // the silent mic auto-sampler natively (the real one on any mismatch)
    args.options.fps_probe = fps_probe_arg;
#ifdef __ANDROID__
    if (fs::exists(data_dir / "interp_census", ec))
        args.options.interp_census_path = (data_dir / "interp_census.txt").string();
    if (fs::exists(data_dir / "arm7_recomp", ec))
        args.options.arm7_recomp = true;
    if (std::error_code ec; fs::exists(data_dir / "sched_native", ec)) args.options.sched_mode = "native";
    else if (fs::exists(data_dir / "sched_compare", ec)) args.options.sched_mode = "compare";
    if (std::error_code ec; fs::exists(data_dir / "spi_native", ec)) args.options.spi_mode = "native";
    else if (fs::exists(data_dir / "spi_compare", ec)) args.options.spi_mode = "compare";
#endif
    args.options.gx_probe = gx_probe_arg;
    args.options.gx_check = gx_check_arg;
    args.options.gx_dump_at_frame = gx_dump_arg;
    args.options.master_volume = settings.master_volume;
    args.options.music_volume = settings.music_volume;
    args.options.sfx_volume = settings.sfx_volume;
    args.options.beep_volume = settings.beep_volume;
    args.options.sound_rules = st::sound_rules();
    args.options.audio = audio.fit(settings.audio);
    args.options.video = video_for(settings);
    st::set_wide_extra(args.options.video.wide_extra);
    std::fprintf(stderr, "save: %s (%zu bytes), language: %s\n", save_path.string().c_str(), args.options.save_data.size(),
                 language_name(args.options.language));
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, reinterpret_cast<void*>(&game_thread));
    SDL_SetStringProperty(props, SDL_PROP_THREAD_CREATE_NAME_STRING, "game");
    SDL_SetNumberProperty(props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 64 * 1024 * 1024);
    SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, &args);
    SDL_Thread* thread = SDL_CreateThreadWithProperties(props);
    SDL_DestroyProperties(props);
    if (!thread) return error_box(std::string("Cannot start the game: ") + SDL_GetError(), window), 1;

#ifdef __ANDROID__
    // The phone's fallback when the game thread has no OpenGL ES: this thread draws with SDL's renderer.
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    while (shared.gl_display.load() == 0 && !shared.game_done) SDL_Delay(5);
    if (shared.gl_display.load() < 0) {
        renderer = SDL_CreateRenderer(window, nullptr);
        if (!renderer) return error_box(std::string("Cannot draw to the window: ") + SDL_GetError(), window), 1;
        SDL_SetRenderVSync(renderer, 1);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kW, kH * 2);
        if (!texture) return error_box(std::string("Cannot create the screen texture: ") + SDL_GetError(), window), 1;
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);  // (the DS pictures' alpha byte is not opacity)
    }
#endif

    // ---- main loop: events, input, the menu, saving (and on Android, drawing) ----
    std::vector<SDL_Gamepad*> pads;
    ntr::LastInput last_input;  // whose buttons the hints name
    TextControls text_shown = {ntr::bmg::kPad, {{"", ""}}};  // (none yet: the first frame sets them)
    std::string title_key_shown = "Start";
    ntr::HintKeys hint_keys_shown = {"?", "?", "?", "?", "?", "?"};
    ntr::CannonMouse cannon_mouse;  // on a vehicle: whose the mouse's press is, the cannon's or the stylus's
    bool hint_press = false, hint_was_down = false;  // a press on a Single key hint: not the touch screen's
    auto open_pad = [&](SDL_JoystickID id) {
        for (SDL_Gamepad* p : pads)
            if (SDL_GetGamepadID(p) == id) return;
#ifdef __ANDROID__
        if (char* m = SDL_GetGamepadMappingForID(id)) {  // (L2 / R2 that are plain buttons: triggers too)
            const std::string was = m, now = ntr::with_button_triggers(was);
            SDL_free(m);
            if (now != was) SDL_SetGamepadMapping(id, now.c_str());
        }
#endif
        if (SDL_Gamepad* p = SDL_OpenGamepad(id)) pads.push_back(p);
    };
    int pad_count = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&pad_count)) {
        for (int i = 0; i < pad_count; i++) open_pad(ids[i]);
        SDL_free(ids);
    }
    // Every write of the cartridge's save goes through this: the player's file, or the dev sandbox's (never both).
    ntr::SaveSink save_sink(save_path, data_dir / "dev" / "sandbox.sav", read_only_save,
                            [](const fs::path& file, const std::vector<uint8_t>& bytes) { return write_file_atomic(file, bytes); });
    // Boss Rush host (OFF by default: zero per-frame work until started).
    // Uses StBossStateAdapter with verified DTCM symbols.
    st::boss_rush::StBossStateAdapter st_boss_state;
    st_boss_state.set_scene_resolver([](const std::string& s) { return st::warp::parse_course(s); });
    st_boss_state.set_in_game_callback([&] {
        return st_boss_state.is_in_game_for_course(st::warp::current_course());
    });
    shared.boss_rush_adapter.store(&st_boss_state, std::memory_order_release);
    ntr::boss_rush_host::BossRushHost boss_rush(
        ntr::remaster::boss_rush::BossGame::SpiritTracks, save_sink, *ntr::game::dev_tools(), data_dir,
        {},
        [&](bool enter) -> bool {
            if (!shared.can_restart || shared.restart.load() != 0 || shared.started.load() != 1) return false;
            shared.sandbox_req.store(enter ? 1 : 2);
            return true;
        },
        &st_boss_state);
    {
        ntr::boss_rush_host::HostHooks br_hooks;
        br_hooks.region_supported = false;
        br_hooks.region_refusal = "Boss Rush is coming soon for Spirit Tracks";
        br_hooks.region_supported = true;
        br_hooks.prepare_sandbox_save = [&](fs::path& copy_path_out, std::string& error_out) -> bool {
            std::error_code ec;
            if (!fs::exists(save_path, ec) || !fs::is_regular_file(save_path, ec)) {
                error_out = "no player save found";
                return false;
            }
            const fs::path dev_dir = data_dir / "dev";
            fs::create_directories(dev_dir, ec);
            const fs::path copy_path = dev_dir / "boss_rush_save.sav";
            fs::copy_file(save_path, copy_path, fs::copy_options::overwrite_existing, ec);
            if (ec) {
                error_out = ec.message();
                return false;
            }
            {
                std::lock_guard<std::mutex> lock(shared.boss_rush_sandbox_mutex);
                shared.boss_rush_sandbox_file = copy_path;
            }
            copy_path_out = copy_path;
            return true;
        };
        br_hooks.can_request_restart = [&] {
            return shared.can_restart && shared.restart.load() == 0 && shared.started.load() == 1;
        };
        br_hooks.restart_state = [&] { return shared.restart.load(); };
        br_hooks.sandbox_req_state = [&] { return shared.sandbox_req.load(); };
        br_hooks.is_in_game = [&] { return st_boss_state.is_in_game_for_course(st::warp::current_course()); };
        br_hooks.clear_defeated_flag = [&](const std::string& id) {
            return st_boss_state.clear_boss_defeated_flag(id);
        };
        br_hooks.on_arena_arrive = [&] { st_boss_state.reapply_health(); };
        br_hooks.notify = [&](const std::string& msg, int ms) { shared.say(msg, ms); };
        boss_rush.set_hooks(std::move(br_hooks));
    }
    {
        std::string br_err;
        if (!boss_rush.load_default_manifest(base, br_err)) {
            std::fprintf(stderr, "boss_rush: %s\n", br_err.c_str());
        }
    }
    shared.boss_rush.store(&boss_rush, std::memory_order_release);
    ntr::boss_rush_ui::BossRushUi boss_rush_ui;
    shared.boss_rush_ui.store(&boss_rush_ui, std::memory_order_release);
    const auto br_cli = ntr::boss_rush_host::parse_cli_args(
        argc, argv, ntr::remaster::boss_rush::BossGame::SpiritTracks);
    if (!br_cli.disabled_message.empty()) {
        std::fprintf(stderr, "%s\n", br_cli.disabled_message.c_str());
    }
    bool br_cli_started = false;
#ifdef __ANDROID__
#endif
    auto flush_save = [&] {
        std::vector<uint8_t> data;
        bool backup = false;
        {
            std::lock_guard<std::mutex> lock(shared.save_mutex);
            if (!shared.save_dirty) return;
            data = shared.save;
            backup = shared.save_backup_pending;
        }
        // (the player's file, or the dev sandbox's; `backup`: the first save since a state was loaded keeps the
        // file as it was. save_sink.hpp)
        // The dirty flag is cleared only once the write has landed: a failed write (a full disk, a transient
        // error) stays dirty and is retried at the next poll, instead of losing the save without a word.
        if (!save_sink.write(data, backup)) {
            std::fprintf(stderr, "save: cannot write %s (still dirty, will retry)\n", save_sink.path().string().c_str());
            return;
        }
        std::lock_guard<std::mutex> lock(shared.save_mutex);
        if (shared.save == data) shared.save_dirty = false;  // (the game may have saved again while we wrote)
        if (backup) shared.save_backup_pending = false;
    };
    // Quitting: first the resume state (for Continue), at the game's next moment; quit without it after a while.
    uint64_t quit_deadline = 0;
    auto request_quit = [&] {
        if (testing || migration.slot || shared.started.load() != 1 || quit_deadline || shared.resume_done.load()) {
            shared.quit = true;
            return;
        }
        quit_deadline = SDL_GetTicks() + 7000;  // (the runtime gives up after about five seconds)
        shared.state_save = kResumeSlot;
    };
#ifndef __ANDROID__
    // (On the phone the start screen has a Continue button.)
    if (migration.slot)
        shared.say("Migrating slot " + std::to_string(migration.slot) +
                       ": save in the game (Menu, Save), then close the game", 24 * 3600 * 1000);
    else if (!testing && !continue_arg && !resume_time(shared.state_dir).empty())
        {
        const std::string icon = settings.button_icons ? ntr::icons::key_icon(SDL_SCANCODE_F9) : "";
        shared.say((icon.empty() ? "F9" : icon) + ": continue from where you quit", 8000);
    }
#endif
#ifndef __ANDROID__
    ntr::Menu menu;
    // The minimap (minimap.hpp): the mouse on it, and its edit mode (the menu's "Move and resize minimap"), which holds
    // the game's input back as the open menu does.
    ntr::MapMouse map_mouse;
    ntr::MapFingers map_fingers;  // (a touch PC: the same with fingers)
    bool map_edit = false;
    ntr::MapPlace map_before;        // the place when the edit mode began (B puts it back)
    ntr::Rect map_hit;               // where it is shown, window pixels (empty: not shown)
    float map_aspect = 4.0f / 3.0f;  // the hidden screen's shape
    uint32_t map_hold_back = 0;      // DS buttons held when the edit mode ended: the game gets them once let go
    uint64_t map_tick = 0;
#endif
    bool map_capture = false;  // a left press began on the minimap (PC): the game's touch screen does not get it
    bool menu_open = false;
    ntr::Stylus stylus;
    ntr::MouseCursor mouse_cursor;
    ntr::PointRect last_mouse_rect;
    // Sends the settings (and the menu) to the game thread; `video`: the renderer changed too.
    auto publish = [&](bool video) {
        std::lock_guard<std::mutex> lock(shared.view_mutex);
        shared.view = settings;
#ifndef __ANDROID__
        shared.menu_open = menu.open;
        ntr::pad::menu_hold = menu.open && settings.menu_pause;  // (the game waits: Pause in this menu)
        if (menu.open && shared.debug_hold.load()) shared.debug_hold = false;
        shared.menu = menu;
        shared.menu_flute_song = flute_song_pick;
        menu_open = menu.open || map_edit;  // (the game's input held back)
        g_mouse_keys.on_menu_open(menu_open);
#endif
        if (video) shared.video_dirty = true;
    };
#ifndef __ANDROID__
    bool center_mouse = false;  // the "Recenter mouse" button or key: done below, where the screens' places are known
    // The "Show / hide mouse cursor" button or key: the Mouse cursor setting, kept.
    auto flip_mouse_cursor = [&] {
        settings.mouse_cursor = settings.mouse_cursor ? 0 : 1;
        std::fprintf(stderr, "state: mouse cursor %s\n", settings.mouse_cursor ? "hidden while playing" : "shown");
        save_settings(settings_path, settings);
        publish(false);
    };
#endif
    auto set_fullscreen = [&](bool on) {
        settings.fullscreen = on;
        SDL_SetWindowFullscreen(window, on);
    };
#ifndef __ANDROID__
    // The menu: what it shows, and what a key or click in it did.
    auto menu_state = [&] {
        ntr::MenuState ms{settings.layout, settings.gpu, settings.scale, settings.smooth, settings.fps,
                         settings.fullscreen, shared.gpu_failed.load(),
                         settings.autosave_card ? kSlots + settings.autosave_card : settings.slot, slot_times(shared.state_dir)};
        ms.fps_corner = settings.fps_corner;
        ms.stretch = settings.stretch;
        ms.resume_time = resume_time(shared.state_dir);
        ms.stick = settings.stick;
        ms.wide = settings.wide;
        ms.wide_mode = settings.wide_mode;
        ms.textures = settings.tex_filter;
        ms.link_clothes = settings.link_clothes;
        ms.link_clothes_ok = shared.link_clothes_ok;
        ms.fixes = settings.fixes;
        ms.frame_rate = settings.frame_rate;
        ms.interp = settings.frame_rate > 0 || settings.interp;
        ms.vsync = settings.vsync;
        ms.smooth_cuts = settings.smooth_cuts;
        ms.cinema_bars = settings.cinema_bars;
        ms.cinema_dof = settings.cinema_dof;
        ms.rt_light = settings.rt_light;
        ms.contact_shadows = settings.contact_shadows;
        ms.glow = settings.glow;
        ms.screen_filter = settings.screen_filter;
        ms.filter_strength = settings.filter_strength;
        ms.upscaler = settings.upscaler;
        ms.upscaler_sharpness = settings.upscaler_sharpness;
        ms.link_outfit = settings.link_outfit;
        ms.link_outfit_ok = link_outfit_ok;
        ms.master_volume = settings.master_volume;
        ms.music_volume = settings.music_volume;
        ms.sfx_volume = settings.sfx_volume;
        ms.beep_volume = settings.beep_volume;
        ms.mute_background = settings.mute_background;
        ms.audio_mode = pt::remaster::audio::audioMode(settings.audio);
        ms.audio_quality = pt::remaster::audio::audioQuality(settings.audio);
        ms.music = int(settings.audio.music);
        ms.compute = settings.compute;
        ms.hd_text = settings.hd_text;
        ms.subtitles = settings.subtitles;
        ms.button_text = settings.button_text;
        ms.button_icons = settings.button_icons;
        ms.button_text_rules = st::dialogue::has_rules();  // (no rules yet: no row; st_dialogue_rules.cpp)
        ms.action_prompt = settings.action_prompt;
        ms.prompt_style = settings.prompt_style;
        ms.minimap = settings.minimap, ms.minimap_hints = settings.minimap_hints, ms.vehicle_hints = settings.vehicle_hints;
        ms.one_camera = settings.one_camera, ms.single_one_camera = settings.single_one_camera;
        ms.buttons = settings.buttons;
        ms.pad_face = menu.pad_face, ms.pad_family = menu.pad_family;
        ms.pad_play = settings.pad_play;
        ms.lock_on = settings.lock_on;
        ms.train = settings.train;
        ms.train_speed = settings.train_speed;
        ms.auto_duet = settings.auto_duet;
        ms.auto_blow = settings.auto_blow;
        ms.flute_buttons = settings.flute_buttons;
        ms.flute_buttons_ok = flute_buttons_ok;
        ms.zelda_move = settings.zelda_move;
        ms.zelda_ok = zelda_ok;
        ms.flute_song = flute_song_pick;
        ms.pad_mode = settings.pad_mode;
        ms.pointer_speed = settings.pointer_speed;
        ms.virtual_stylus = settings.virtual_stylus;
        ms.choice_select = settings.choice_select;
        ms.start_hold = settings.start_hold;
        ms.free_cam = settings.free_cam;
        ms.adventure_menu = settings.adventure_menu;
        ms.aim_mode = settings.aim_mode;
        ms.aim_speed = settings.aim_speed;
        ms.item_hold = settings.item_hold;
        ms.text_speed = settings.text_speed;
        ms.dizziness = settings.dizziness;
        ms.cannon_assist = settings.cannon_assist;
        ms.quick_cycle = settings.quick_cycle;
        ms.wheel_cycle = settings.wheel_cycle;
        ms.rom_patched = rom_patched;
        ms.unpaced = ntr::pad::unpaced.load();
        ms.language = settings.language;
        ms.clock = settings.clock;
        ms.clock_days = settings.clock_days;
        ms.menu_pause = settings.menu_pause;
        ms.autosave = settings.autosave;
        ms.mouse = settings.mouse;
        ms.mouse_cursor = settings.mouse_cursor;
        ms.europe = is_europe;
        ms.dev.on = dev;
        ms.dev_tab = settings.dev;
        if (dev) {
            // (files added while it runs show up)
            if (menu.on_tab(ntr::MenuTab::Dev)) test_states = ntr::dev::list_test_states(data_dir);
            for (const ntr::dev::TestState& t : test_states) ms.dev.test_states.push_back(t.label);
            ms.dev.test_state = dev_pick.test_state;
            ms.dev.overlay = shared.debug_overlay.load();
            ms.dev.speed = shared.debug_speed.load();
            ms.dev.sandbox = shared.sandboxed.load();
            ms.dev.sandbox_save = ntr::dev::has_sandbox_save(data_dir);
            if (menu.on_tab(ntr::MenuTab::Dev)) sandbox_list = ntr::dev::list_sandbox_saves(data_dir);
            for (const ntr::dev::SandboxSave& sv : sandbox_list) {
                ms.dev.sandbox_saves.push_back(sv.label);
                ms.dev.sandbox_save_files.push_back({sv.file1, sv.file2});
            }
            ms.dev.sandbox_pick = dev_pick.sandbox_pick;
            ms.dev.dev_states = shared.dev_states.load();
            if (menu.on_tab(ntr::MenuTab::Dev)) dev_state_list = ntr::dev::list_dev_states(shared.dev_state_dir);
            for (const ntr::dev::DevState& d : dev_state_list) ms.dev.dev_state_labels.push_back(ntr::dev::dev_state_label(d.info));
            ms.dev.dev_state = dev_pick.dev_state;
            ms.dev.warps = ntr::dev::warp_labels(ntr::game::dev_tools()->warps());
            ms.dev.warp = dev_pick.warp, ms.dev.warp_room = dev_pick.warp_room, ms.dev.warp_entrance = dev_pick.warp_entrance;
            ms.dev.warp_armed = ntr::game::dev_tools()->warp_armed();
            ms.dev.warp_now = ntr::game::dev_tools()->can_warp_now();
            ms.dev.flag_diff = ntr::game::dev_tools()->has_flag_diff();
            ms.dev.flag_changes = dev_pick.flag_changes;
        }
        ms.game = ntr::MenuGame::SpiritTracks;
#ifdef ST_BUILD_LABEL
        ms.build = ST_BUILD_LABEL;
#endif
        ms.rom_name = shared.rom_name;
        {  // (for the game thread, which draws the menu; off too, so it drops the DEV tab)
            std::lock_guard<std::mutex> lock(shared.dev_menu_mutex);
            if (dev) shared.dev_menu = ms;
            else shared.dev_menu.dev.on = false;
        }
        return ms;
    };
    auto menu_done = [&](const ntr::MenuState& ms, ntr::MenuResult r) {
        const bool video = ms.gpu != settings.gpu || ms.compute != settings.compute || ms.scale != settings.scale ||
                           ms.wide != settings.wide || (ms.wide && ms.wide_mode != settings.wide_mode) ||
                           ((ms.layout == Layout::Both) != (settings.layout == Layout::Both) && (settings.wide || ms.wide)) ||
                           ms.textures != settings.tex_filter || ms.link_clothes != settings.link_clothes ||
                           ms.fixes != settings.fixes || ms.hd_text != settings.hd_text ||
                           ms.frame_rate != settings.frame_rate || ms.interp != settings.interp ||
                           ms.smooth_cuts != settings.smooth_cuts;
        const bool lang_changed = ms.language != settings.language;
        if (r == ntr::MenuResult::Quit) request_quit();
        settings.layout = ms.layout, settings.gpu = ms.gpu, settings.scale = ms.scale;
        settings.smooth = ms.smooth, settings.stretch = ms.stretch, settings.fps = ms.fps;
        // (an autosave chosen in States is not the slot F5 saves to)
        settings.autosave_card = std::clamp(ms.slot - kSlots, 0, ntr::kAutosaves);
        if (!settings.autosave_card) settings.slot = ms.slot;
        settings.fps_corner = ms.fps_corner;
        settings.stick = ms.stick;
        settings.buttons = ms.buttons;
        if (ms.vehicle_reset) settings.train_binds = ntr::default_vehicle_binds(ntr::VehicleSet::Train);
        settings.pad_play = ms.pad_play;
        settings.lock_on = ms.lock_on;
        settings.train = ms.train;
        settings.train_speed = std::clamp(ms.train_speed, 0, 2);
        flute_song_pick = ms.flute_song;
#ifndef __ANDROID__  // (the phone's SONGS drawer has its own Auto Duet switch)
        if (settings.auto_duet != ms.auto_duet) ntr::pad::flute_auto_duet.store(ms.auto_duet);
#endif
        settings.auto_duet = ms.auto_duet;
#ifndef __ANDROID__
        if (settings.auto_blow != ms.auto_blow) ntr::pad::flute_auto_blow.store(ms.auto_blow);
#endif
        settings.auto_blow = ms.auto_blow;
#ifndef __ANDROID__
        if (settings.flute_buttons != ms.flute_buttons) ntr::pad::flute_buttons.store(ms.flute_buttons && flute_buttons_ok);
#endif
        settings.flute_buttons = ms.flute_buttons;
        shared.flute_buttons = ntr::pad::flute_buttons.load() && flute_buttons_ok;
        settings.zelda_move = ms.zelda_move;
        if (r == ntr::MenuResult::FluteSong) {  // (played while the flute is out: back to the game to hear it)
            ntr::pad::flute_song.store(std::clamp(flute_song_pick, 0, 4));
            menu.open = false;
        }
        settings.pad_mode = ms.pad_mode;
        settings.pointer_speed = ms.pointer_speed;
        settings.virtual_stylus = ms.virtual_stylus;
        settings.choice_select = ms.choice_select;
        settings.start_hold = ms.start_hold;
        settings.free_cam = ms.free_cam;
        settings.adventure_menu = ms.adventure_menu;
        settings.aim_mode = ms.aim_mode;
        settings.aim_speed = ms.aim_speed;
        settings.item_hold = ms.item_hold;
        settings.text_speed = ms.text_speed;
        settings.dizziness = ms.dizziness;
        settings.cannon_assist = ms.cannon_assist;
        settings.quick_cycle = ms.quick_cycle;
        settings.wheel_cycle = ms.wheel_cycle;
        settings.wide = ms.wide;
        if (ms.wide) settings.wide_mode = ms.wide_mode;
        settings.tex_filter = std::clamp(ms.textures, 0, 7);
        settings.link_clothes = ntr::clamp_link_clothes(ms.link_clothes, /*allow_purple=*/true);
        settings.fixes = ms.fixes;
        settings.frame_rate = std::clamp(ms.frame_rate, 0, 5);
        settings.interp = settings.frame_rate > 0;
        settings.vsync = ms.vsync;
        settings.smooth_cuts = ms.smooth_cuts;
        settings.cinema_bars = std::clamp(ms.cinema_bars, 0, 2);
        settings.cinema_dof = std::clamp(ms.cinema_dof, 0, 2);
        settings.rt_light = ms.rt_light;
        settings.contact_shadows = ms.contact_shadows;
        settings.glow = ms.glow;
        settings.screen_filter = std::clamp(ms.screen_filter, 0, ntr::kScreenFilterCount - 1);
        settings.filter_strength = std::clamp(ms.filter_strength, 0, 100);
        settings.upscaler = std::clamp(ms.upscaler, 0, ntr::kUpscalerCount - 1);
        settings.upscaler_sharpness = ntr::clamp_upscaler_sharpness(ms.upscaler_sharpness);
        settings.link_outfit = std::clamp(ms.link_outfit, 0, 2);
        st::outfit::set_mode(st::outfit::from_index(settings.link_outfit));
        settings.master_volume = std::clamp(ms.master_volume, 0, 100);
        settings.music_volume = std::clamp(ms.music_volume, 0, 100);
        settings.sfx_volume = std::clamp(ms.sfx_volume, 0, 100);
        settings.beep_volume = std::clamp(ms.beep_volume, 0, 100);
        settings.mute_background = ms.mute_background;
        pt::remaster::audio::setAudioMode(settings.audio, ms.audio_mode);
        pt::remaster::audio::setAudioQuality(settings.audio, ms.audio_quality);
        settings.audio.music = pt::remaster::audio::MusicChoice(std::clamp(ms.music, 0, pt::remaster::audio::kMusicChoices - 1));
        settings.compute = ms.compute;
        settings.language = ms.language;
        if (lang_changed) ntr::set_ui_spanish(resolve_language(settings.language, is_europe) == kLangEs);
        settings.clock = ms.clock;
        settings.clock_days = ms.clock_days;
        settings.clock_moved |= ms.clock_days > 0;
        settings.menu_pause = ms.menu_pause;
        settings.autosave = ms.autosave;
        settings.mouse = ms.mouse;
        settings.mouse_cursor = ms.mouse_cursor;
        settings.dev = ms.dev_tab;
        if (const bool now = dev_arg || settings.dev; now != dev) {  // (INFO: Developer tab)
            dev = now;
            ntr::game::dev_tools()->set_on(dev);
        }
        ntr::pad::unpaced = ms.unpaced;  // (not saved: every start is paced again)
        settings.minimap = ms.minimap, settings.minimap_hints = ms.minimap_hints, settings.vehicle_hints = ms.vehicle_hints;
        settings.one_camera = ms.one_camera, settings.single_one_camera = ms.single_one_camera;
        settings.button_text = ms.button_text;
        settings.button_icons = ms.button_icons;
        settings.action_prompt = ms.action_prompt;
        settings.prompt_style = ms.prompt_style;
        if (r == ntr::MenuResult::PulseLid) {  // "Close the DS": back to the game, the DS shut for a moment
            menu.open = false;
            ntr::pulse_lid_close();
        }
        if (r == ntr::MenuResult::MinimapEdit && settings.minimap && settings.layout != Layout::Both) {
            menu.open = false;  // (back to the game, held, the minimap lit: minimap_draw.hpp)
            map_before = settings.map_place;
            map_edit = true;
            ntr::pad::map_hot = 2;
        }
        if (ms.hd_text != settings.hd_text || ms.subtitles != settings.subtitles) {
            settings.hd_text = ms.hd_text;
            settings.subtitles = ms.subtitles;
            ntr::load_hd_art({}, settings.hd_text);  // (switched on: our drawings, read the first time only)
            st::set_hd_text_enabled(settings.hd_text, settings.subtitles);
        }
        if (ms.fullscreen != settings.fullscreen) set_fullscreen(ms.fullscreen);
        ntr::pad::fps = settings.fps;
        ntr::pad::fps_corner = settings.fps_corner;
        // Kept at once, as in Phantom Hourglass: a program that dies without a clean exit loses no menu change. (A slider being dragged: when it is let go.)
        if (!testing && menu.slider < 0) save_settings(settings_path, settings);
        if (lang_changed) {
            shared.say("Language applies on next launch (not Continue)", 5000);
        }
        if (r == ntr::MenuResult::SaveState && !settings.autosave_card) shared.state_save = settings.slot;
        if (r == ntr::MenuResult::LoadState) {  // (back to the game to see it)
            shared.state_load = settings.autosave_card ? ntr::kAutosaveSlot + settings.autosave_card - 1 : settings.slot;
            menu.open = false;
        }
        if (r == ntr::MenuResult::Continue) {
            shared.state_load = kResumeSlot;
            menu.open = false;
        }
        // Developer (dev_menu.hpp): the choices kept, then what a row asked for.
        const ntr::dev::Action act = r == ntr::MenuResult::Dev && dev ? ms.dev.action : ntr::dev::Action::None;
        // The flag diff (the inspector): a copy of the game's flag words, then the bits changed since, to the log.
        if (act == ntr::dev::Action::FlagSnapshot) {
            ntr::game::dev_tools()->flag_snapshot();
            dev_pick.flag_changes = -1;
            shared.say("Flags copied. Play, then Compare");
        }
        if (act == ntr::dev::Action::FlagCompare) {
            const std::vector<std::string> changes = ntr::game::dev_tools()->flag_compare();
            dev_pick.flag_changes = int(changes.size());
            std::fprintf(stderr, "dev: flag diff: %zu bits changed\n", changes.size());
            for (const std::string& c : changes) std::fprintf(stderr, "dev:   %s\n", c.c_str());
            shared.say(std::to_string(changes.size()) + " flag bits changed (in the log)");
        }
        if (dev) {
            dev_pick.test_state = ms.dev.test_state;
            dev_pick.sandbox_pick = ms.dev.sandbox_pick;
            dev_pick.dev_state = ms.dev.dev_state;
            dev_pick.warp = ms.dev.warp, dev_pick.warp_room = ms.dev.warp_room, dev_pick.warp_entrance = ms.dev.warp_entrance;
            shared.debug_overlay = ms.dev.overlay;
            shared.debug_speed = ms.dev.speed;
        }
        if (act == ntr::dev::Action::WarpArm) {
            std::string why;
            if (ntr::game::dev_tools()->warp(dev_pick.warp, dev_pick.warp_room, dev_pick.warp_entrance,
                                             ntr::dev::WarpMode::Armed, why))
                menu.open = false;  // (back to the game: take any exit)
            else
                shared.say("Warp: " + why);
        }
        if (act == ntr::dev::Action::WarpNow) {  // (the game's own warp at once, as a door: st_warp.hpp's go)
            std::string why;
            if (ntr::game::dev_tools()->warp(dev_pick.warp, dev_pick.warp_room, dev_pick.warp_entrance,
                                             ntr::dev::WarpMode::Now, why))
                menu.open = false;
            else
                shared.say("Warp: " + why);
        }
        if (act == ntr::dev::Action::WarpCancel) ntr::game::dev_tools()->cancel_warp();
        if (dev) {
            menu_state();  // (the rows as changed, for the menu drawn next)
        }
        if (act == ntr::dev::Action::LoadSandboxSave && !sandbox_list.empty()) {  // (a story save: the game starts again)
            const ntr::dev::SandboxSave& sv =
                sandbox_list[size_t(std::clamp(dev_pick.sandbox_pick, 0, int(sandbox_list.size()) - 1))];
            sandbox_file = sv.file, sandbox_label = sv.label;
            shared.sandbox_req = 1;
            menu.open = false;
        }
        if (act == ntr::dev::Action::SandboxOn) sandbox_file.clear(), sandbox_label.clear();  // (the 100% dev save)
        if (act == ntr::dev::Action::SandboxOn || act == ntr::dev::Action::SandboxOff) {  // (the game starts again)
            shared.sandbox_req = act == ntr::dev::Action::SandboxOn ? 1 : 2;
            menu.open = false;
        }
        if (act == ntr::dev::Action::DevQuickSave) shared.dev_state_req = 1;
        if (act == ntr::dev::Action::DevQuickLoad) {  // (back to the game to see it)
            shared.dev_state_req = 2;
            menu.open = false;
        }
        if (act == ntr::dev::Action::DebugSave) shared.state_save = kDebugSlot;
        if (act == ntr::dev::Action::DebugLoad) {
            shared.state_load = kDebugSlot;
            menu.open = false;
        }
        if (act == ntr::dev::Action::OpenLog) {
            std::error_code ec;
            const auto u8 = fs::absolute(data_dir / "log.txt", ec).generic_u8string();
            const std::string url = "file:///" + std::string(u8.begin(), u8.end());
            if (!SDL_OpenURL(url.c_str())) shared.say("Cannot open " + url);
        }
        if (act == ntr::dev::Action::LoadTestState && !test_states.empty()) {  // (back to the game to see it)
            const size_t at = size_t(std::clamp(ms.dev.test_state, 0, int(test_states.size()) - 1));
            std::lock_guard<std::mutex> lock(shared.test_state_mutex);
            shared.test_state_load = test_states[at].file;
            menu.open = false;
        }
        // A dev state from the list (dev_states.hpp): loaded as a test state is (the state's own mark refuses one taken
        // on the other save), kept (no longer one of the quick saves replaced) or deleted.
        if (act == ntr::dev::Action::LoadDevState && !dev_state_list.empty()) {  // (back to the game to see it)
            const size_t at = size_t(std::clamp(ms.dev.dev_state, 0, int(dev_state_list.size()) - 1));
            std::lock_guard<std::mutex> lock(shared.test_state_mutex);
            shared.test_state_load = dev_state_list[at].file;
            menu.open = false;
        }
        if ((act == ntr::dev::Action::KeepDevState || act == ntr::dev::Action::DeleteDevState) && !dev_state_list.empty()) {
            const size_t at = size_t(std::clamp(ms.dev.dev_state, 0, int(dev_state_list.size()) - 1));
            const ntr::dev::DevState d = dev_state_list[at];
            if (act == ntr::dev::Action::KeepDevState) {
                const bool quick = d.info.name == ntr::dev::kQuickStateName;
                shared.say(!ntr::dev::keep_dev_state(d.file) ? "Dev state " + d.info.id + " not kept: cannot write its .json"
                           : quick ? "Dev state " + d.info.id + " kept (quick saves no longer replace it)"
                                   : "Dev state " + d.info.id + " is kept already");
            } else {
                shared.say(ntr::dev::delete_dev_state(d.file) ? "Dev state " + d.info.id + " deleted"
                                                               : "Dev state " + d.info.id + " not deleted");
            }
            dev_state_list = ntr::dev::list_dev_states(shared.dev_state_dir);
            shared.dev_states = int(dev_state_list.size());
            dev_pick.dev_state = std::clamp(dev_pick.dev_state, 0, std::max(0, int(dev_state_list.size()) - 1));
            menu_state();  // (the list as it is now, for the menu drawn next)
        }
        if (r == ntr::MenuResult::ReportBug) {
            // The report file in the data folder, then the folder and GitHub's new-issue page (the browser over a
            // windowed game).
            if (!testing) save_settings(settings_path, settings);
            ntr::perf::flush();  // (the report has the frame timing too)
            ntr::BugReportInfo info{data_dir, known->game_code, known->description, rom_sha1, renderer_text(settings)};
            std::string report_error;
            const fs::path report = ntr::write_bug_report(info, report_error);
            if (!report.empty()) {
                if (settings.fullscreen) set_fullscreen(false);
                menu.open = false;
                ntr::open_bug_report(report, info, report_error);
            }
            if (!report_error.empty()) error_box(report_error, window);
            else shared.say("Bug report saved: attach " + report.filename().string() + " to the GitHub page", 8000);
        }
        publish(video);
    };
    // The minimap's edit mode ends: kept (A: saved) or not (B: back where it was). The buttons then held are held back.
    auto map_edit_end = [&](bool keep) {
        if (!map_edit) return;
        if (map_capture) map_mouse.up(), map_capture = false;
        map_fingers.cancel(settings.map_place);
        if (!keep) settings.map_place = map_before;
        map_edit = false;
        map_hold_back = ~0u;
        ntr::pad::map_hot = 0;
        if (keep && !testing) save_settings(settings_path, settings);
        publish(false);
    };
    auto map_swap = [&] {  // a click on the minimap: the screens swap, as L3 and Tab do (it never shows in Both)
        settings.layout = settings.layout == Layout::Top ? Layout::Bottom : Layout::Top;
        publish(false);
    };
#endif
    uint64_t last_flush = SDL_GetTicks();
    uint64_t fps_since = SDL_GetTicks(), fps_frames = 0;
    // The finger on the touch screen (phones, touch PCs): the first one down is the stylus.
    SDL_FingerID finger = 0;
    bool finger_down = false;
    // A press made in the menu (a click or a finger on a row): the menu acts on the press and may close at once,
    // so that press stays out of the game until it is let go, not a tap on the touch screen under the row.
    bool press_from_menu = false;
    bool touch_latched = false;  // a press on the touch screen: kept, clamped to its edges, until let go (as PH)
    // In a vehicle (ntr::pad::vehicle_mode) the touch zones take every finger instead (touch_zones.hpp): drawn
    // controls and the game's view. On a PC once a finger has touched the window (a mouse alone needs none).
    ntr::TouchZones zones;
    bool zones_on = false;
    int zones_mode = 0;
#ifdef __ANDROID__
    bool touch_seen = true;
#else
    bool touch_seen = false;
#endif
    // A finger tap on the Single minimap (or its Map / Back pill, single_screen.hpp's HintTap): offered every finger
    // first, phone and touch PC alike, because a vehicle's touch zones would otherwise take it and the polled press
    // below would never see it. A tap swaps to the map peek (and Back swaps back), exactly as that polled press does.
    ntr::HintTap hint_tap;
    auto single_hint_finger = [&](uint32_t type, uint64_t id, float x, float y, float h) {
        if (type == SDL_EVENT_FINGER_DOWN) {
            if (testing || menu_open || !shared.single_now.load() || ntr::second::active()) return false;
            ntr::HintHits hits;
            {
                std::lock_guard<std::mutex> lock(shared.hint_mutex);
                hits = shared.hint_hits;
            }
            return hint_tap.down(id, x, y, hits);
        }
        if (!hint_tap.holds(id)) return false;
        if (type == SDL_EVENT_FINGER_MOTION) {
            hint_tap.move(id, x, y, h);
        } else if (type == SDL_EVENT_FINGER_UP) {
            if (hint_tap.up(id, x, y, h)) {
                const bool peek = ntr::SingleScene(shared.single_scene.load()) == ntr::SingleScene::Peek;
                shared.single_peek = !peek && !shared.single_peek.load();
            }
        } else {
            hint_tap.cancel();
        }
        return true;
    };
    uint64_t map_key_at = 0;  // when Tab went down on the Single layout's map peek (0: not)
    uint64_t start_closed_menu_at = 0;  // when a gamepad's Start (alone) last closed this menu
    // L3, let go within kL3Hold: swaps the screen shown (Single: the map peek); held that long: the minimap on / off.
    // When it went down (0: none waiting) and on which gamepad. R3 while it waits makes it a shout, neither.
#ifndef __ANDROID__
    uint64_t l3_down_at = 0;
    SDL_JoystickID l3_pad = 0;
    constexpr uint64_t kL3Hold = 500;
    uint64_t load_down_at = 0;  // the Load state button, held (0: not)
    SDL_JoystickID load_pad_id = 0;
#endif
    // DS buttons this menu took (its Select + Start chord, or Start closing it): the game doesn't get them until they
    // are let go.
    uint32_t menu_hold_back = 0;
    // When this menu last opened or closed from a gamepad (the chord or Guide). Some pads and drivers also report
    // Guide for Select + Start (or the chord for Guide), so a second toggle this soon is the same press, not a new one.
    uint64_t menu_toggled_at = 0;
    ntr::TriggerPresses trigger_presses;
    // The train's actions pressed: held a moment even if let go at once, so a tap between two looks at the buttons counts.
    uint32_t train_tap = 0;
    uint64_t train_tap_until = 0;
    // The keyboard's Select: the same wait as a gamepad's, so Select + a direction does not open the Collection first.
    ntr::MenuChord key_chord;
    uint32_t key_taken = 0;  // DS keys that were part of a hotkey (Alt + Enter, Shift + F7): the game's again once let go
    ntr::MenuChord menu_chord;  // a gamepad's Select and Start: held back from the game while they may be the chord
    ntr::VehicleOwnButtons vehicle_own;
    static_assert(ntr::MenuChord::kSelect == ntr::KeySelect && ntr::MenuChord::kStart == ntr::KeyStart &&
                  ntr::MenuChord::kDpad == (ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight));
    int menu_tap = 0;  // a gamepad's Start: main-loop turns left of a tap on the game's Menu button
#ifndef __ANDROID__
    ntr::MenuRepeat menu_repeat;  // the menu: a direction held on a gamepad repeats
    uint64_t menu_hover_at = 0;   // ...when the mouse last chose a row in it
    int menu_dpad_tap = 0;        // ...and a D-pad press since the last look (1 up, 2 down, 3 left, 4 right)
#endif
    float finger_x = 0, finger_y = 0;  // window pixels
#ifndef __ANDROID__
    // A finger on the minimap (before the touch zones, so a vehicle's minimap still taps, drags and pinches). True:
    // it is the minimap's, not the stylus.
    auto map_finger = [&](uint32_t type, uint64_t id, float x, float y, float w, float h) {
        if (type == SDL_EVENT_FINGER_DOWN)
            return !testing && !menu.open && !map_capture &&
                   map_fingers.down(id, x, y, map_hit, settings.map_place, w, h, map_aspect);
        if (!map_fingers.holds(id)) return false;
        if (type == SDL_EVENT_FINGER_MOTION) {
            map_fingers.move(id, x, y, settings.map_place, w, h, map_aspect);
        } else if (type == SDL_EVENT_FINGER_UP) {
            const ntr::MapAction a = map_fingers.up(id, settings.map_place, w, h, map_aspect);
            if (a == ntr::MapAction::Swap) map_swap();
            else if (a == ntr::MapAction::Commit && !map_edit) save_settings(settings_path, settings);
        } else {
            map_fingers.cancel(settings.map_place);
        }
        return true;
    };
#endif

    // The Single minimap's own drag (minimap.hpp, PlacedMap), phone and PC alike: a tap or click opens the map
    // peek, a drag moves it, a second finger pinches it, a mouse corner or the wheel sizes it. Offered every
    // finger first, so a vehicle's touch zones do not take it; the Map and Hide pills beside it are not in it.
    ntr::PlacedMap single_map;
    bool single_map_capture = false;  // a left press began on it (PC): the touch screen does not get it
    auto single_mini_shown = [&] {
        std::lock_guard<std::mutex> lock(shared.hint_mutex);
        return shared.single_mini;
    };
    auto single_map_done = [&](ntr::MapAction a) {
        if (a == ntr::MapAction::Swap) shared.single_peek = true;
        else if (a == ntr::MapAction::Commit && !testing) save_settings(settings_path, settings);
        if (a != ntr::MapAction::None) publish(false);
    };
    auto single_map_finger = [&](uint32_t type, uint64_t id, float x, float y, float w, float h) {
        if (type == SDL_EVENT_FINGER_DOWN) {
            if (testing || menu_open || !shared.single_now.load() || ntr::second::active()) return false;
            {  // (a Hide pill over the minimap still wins over the drag)
                std::lock_guard<std::mutex> lock(shared.hint_mutex);
                if (shared.hint_hits.at(x, y) == ntr::HintAction::Hide) return false;
            }
            return single_map.finger_down(id, x, y, single_mini_shown(), settings.single_map_place, w, h,
                                          ntr::kSingleMapAspect);
        }
        if (!single_map.holds(id)) return false;
        if (type == SDL_EVENT_FINGER_MOTION) {
            if (single_map.finger_move(id, x, y, settings.single_map_place, w, h, ntr::kSingleMapAspect) ==
                ntr::MapAction::Changed)
                publish(false);
        } else if (type == SDL_EVENT_FINGER_UP) {
            single_map_done(single_map.finger_up(id, settings.single_map_place, w, h, ntr::kSingleMapAspect));
        } else {
            single_map.finger_cancel(settings.single_map_place);
            publish(false);
        }
        return true;
    };
    std::vector<uint32_t> pixels(size_t(kW) * kH * 2);
    uint64_t refresh_check = 0;
    while (!shared.game_done) {
        shared.has_focus = SDL_GetKeyboardFocus() != nullptr;
#ifdef __ANDROID__
        if (shared.background_event.exchange(false)) {
            audio.pause();
            flush_save();
        }
        if (shared.foreground_event.exchange(false)) {
            audio.resume();
        }
#endif
        SDL_Event e;
        int win_pw = 1, win_ph = 1;
        SDL_GetWindowSizeInPixels(window, &win_pw, &win_ph);
        const float density = std::max(0.1f, SDL_GetWindowPixelDensity(window));
        // The monitor's rate, for VSync (the window may have moved to another, or the player changed it).
        if (const uint64_t now = SDL_GetTicks(); now >= refresh_check) {
            refresh_check = now + 500;
            const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
            shared.refresh_hz = mode ? mode->refresh_rate : 0.0f;
            shared.window_focus = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
        }
#ifndef __ANDROID__
        const float ui = std::max(1.0f, SDL_GetWindowDisplayScale(window));
#endif
        // On the train (the game thread says, ntr::pad::vehicle_mode): its own buttons and keys are the train's.
        // (not while the adventure menu, its Save question or the game's menu bar is up: they are the menu's)
        const bool on_train = vehicle_own.update(ntr::pad::vehicle_mode.load() == int(ntr::VehicleMode::Train),
                                                shared.adventure_open.load() || shared.save_dialog.load() || shared.menu_bar_open.load(),
                                                shared.held_buttons.load());
        const ntr::ButtonMap play = on_train ? ntr::driving_buttons(settings.buttons, settings.train_binds, ntr::VehicleSet::Train)
                                             : settings.buttons;  // (the map as it is while playing; the menus' is settings.buttons)
        ntr::pad::swap_taken = play.swap_pad != settings.buttons.swap_pad;  // (the phone's activity: its screen swap)
        const bool br_was_blocking = boss_rush_ui.blocks_gameplay();
        boss_rush_ui.sync_with_host(boss_rush);
        shared.br_ui_blocks.store(boss_rush_ui.blocks_gameplay(), std::memory_order_relaxed);
        if (br_cli.enabled && !br_cli_started && shared.started.load() == 1) {
            br_cli_started = true;
            std::string br_err;
            if (!boss_rush.start_run(br_cli.config, br_err)) {
                shared.say("Boss Rush: " + br_err, 5000);
            }
        }
        while (SDL_PollEvent(&e)) {
            if (boss_rush_ui.blocks_gameplay()) {
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                    boss_rush_ui.handle_key(e.key.scancode, boss_rush);
                    if (!boss_rush_ui.blocks_gameplay()) {
                        shared.br_ui_blocks.store(false, std::memory_order_relaxed);
                    }
                    continue;
                }
                if (e.type == SDL_EVENT_KEY_UP) continue;
                if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
                    boss_rush_ui.handle_click(e.button.x, e.button.y, boss_rush);
                    if (!boss_rush_ui.blocks_gameplay()) {
                        shared.br_ui_blocks.store(false, std::memory_order_relaxed);
                    }
                    continue;
                }
                if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) continue;
                if (e.type == SDL_EVENT_FINGER_DOWN) {
                    int ww = 0, wh = 0;
                    SDL_GetWindowSize(window, &ww, &wh);
                    if (ww > 0 && wh > 0) {
                        boss_rush_ui.handle_click(e.tfinger.x * float(ww), e.tfinger.y * float(wh), boss_rush);
                        if (!boss_rush_ui.blocks_gameplay()) {
                            shared.br_ui_blocks.store(false, std::memory_order_relaxed);
                        }
                    }
                    continue;
                }
                if (e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_UP) continue;
                if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                    const auto b = SDL_GamepadButton(e.gbutton.button);
                    const int pb = ntr::pad_of_sdl(int(b));
                    int ds = -1;
                    for (int i = 0; i < ntr::kDsButtons; ++i) {
                        if (settings.buttons.pad[size_t(i)] == pb) {
                            ds = i;
                            break;
                        }
                    }
                    SDL_Scancode sc = SDL_SCANCODE_UNKNOWN;
                    if (ds == ntr::kDsUp || b == SDL_GAMEPAD_BUTTON_DPAD_UP) sc = SDL_SCANCODE_UP;
                    else if (ds == ntr::kDsDown || b == SDL_GAMEPAD_BUTTON_DPAD_DOWN) sc = SDL_SCANCODE_DOWN;
                    else if (ds == ntr::kDsLeft || b == SDL_GAMEPAD_BUTTON_DPAD_LEFT) sc = SDL_SCANCODE_LEFT;
                    else if (ds == ntr::kDsRight || b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) sc = SDL_SCANCODE_RIGHT;
                    else if (ds == ntr::kDsA || b == SDL_GAMEPAD_BUTTON_SOUTH) sc = SDL_SCANCODE_RETURN;
                    else if (ds == ntr::kDsB || ds == ntr::kDsStart || b == SDL_GAMEPAD_BUTTON_EAST ||
                             b == SDL_GAMEPAD_BUTTON_START) sc = SDL_SCANCODE_ESCAPE;
                    if (sc != SDL_SCANCODE_UNKNOWN) {
                        boss_rush_ui.handle_key(sc, boss_rush);
                        if (!boss_rush_ui.blocks_gameplay()) {
                            menu_hold_back |= pad_button_bit(settings.buttons, pb);
                            shared.br_ui_blocks.store(false, std::memory_order_relaxed);
                        }
                    }
                    continue;
                }
                if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) continue;
                if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
                    static int br_stick_dir_x = 0;
                    static int br_stick_dir_y = 0;
                    constexpr int kDead = 18000;
                    constexpr int kRel = 10000;
                    if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
                        const int v = e.gaxis.value;
                        if (v < -kDead && br_stick_dir_x != -1) {
                            br_stick_dir_x = -1;
                            boss_rush_ui.handle_key(SDL_SCANCODE_LEFT, boss_rush);
                        } else if (v > kDead && br_stick_dir_x != 1) {
                            br_stick_dir_x = 1;
                            boss_rush_ui.handle_key(SDL_SCANCODE_RIGHT, boss_rush);
                        } else if (v > -kRel && v < kRel) {
                            br_stick_dir_x = 0;
                        }
                    } else if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
                        const int v = e.gaxis.value;
                        if (v < -kDead && br_stick_dir_y != -1) {
                            br_stick_dir_y = -1;
                            boss_rush_ui.handle_key(SDL_SCANCODE_UP, boss_rush);
                        } else if (v > kDead && br_stick_dir_y != 1) {
                            br_stick_dir_y = 1;
                            boss_rush_ui.handle_key(SDL_SCANCODE_DOWN, boss_rush);
                        } else if (v > -kRel && v < kRel) {
                            br_stick_dir_y = 0;
                        }
                    }
                    continue;
                }
            }
            note_input(last_input, e);
            trigger_presses.take(e);  // (LT and RT, as buttons)
            switch (e.type) {
                case SDL_EVENT_QUIT: request_quit(); break;
                case SDL_EVENT_WINDOW_FOCUS_LOST: g_mouse_keys.on_focus_lost(); break;
                case SDL_EVENT_TERMINATING: shared.quit = true; break;  // (no time left for anything)
                case SDL_EVENT_FINGER_DOWN:
                case SDL_EVENT_FINGER_MOTION:
                case SDL_EVENT_FINGER_UP:
                case SDL_EVENT_FINGER_CANCELED: {
                    const float fx = e.tfinger.x * float(win_pw), fy = e.tfinger.y * float(win_ph);
                    touch_seen = true;
                    if (ntr::panel_takes_tap(shared.adventure_open.load(), shared.save_dialog.load(), menu_open)) {  // (the adventure menu: a finger is its tap)
                        if (e.type == SDL_EVENT_FINGER_DOWN) {
                            shared.adventure_tap_x = int(fx), shared.adventure_tap_y = int(fy);
                            shared.adventure_tap = true;
                        }
                        if (!finger_down || e.tfinger.fingerID != finger) break;
                    }
                    if (single_map_finger(e.type, uint64_t(e.tfinger.fingerID), fx, fy, float(win_pw),
                                          float(win_ph)))
                        break;
                    if (single_hint_finger(e.type, uint64_t(e.tfinger.fingerID), fx, fy, float(win_ph))) break;
#ifndef __ANDROID__
                    if (map_finger(e.type, uint64_t(e.tfinger.fingerID), fx, fy, float(win_pw), float(win_ph))) break;
#endif
                    if (zones_on) {  // (a vehicle: every finger, each the zone's it went down on)
                        const uint64_t id = uint64_t(e.tfinger.fingerID), ms = e.tfinger.timestamp / 1000000;
                        if (e.type == SDL_EVENT_FINGER_DOWN) zones.down(id, fx, fy, ms);
                        else if (e.type == SDL_EVENT_FINGER_MOTION) zones.move(id, fx, fy, ms);
                        else if (e.type == SDL_EVENT_FINGER_UP) zones.up(id, fx, fy, ms);
                        else zones.cancel(id);
                    }
                    // (else the first finger down is the stylus; none new while the zones have the fingers)
                    if (e.type == SDL_EVENT_FINGER_DOWN && !finger_down && !zones_on)
                        finger = e.tfinger.fingerID, finger_down = true;
                    if (!finger_down || e.tfinger.fingerID != finger) break;
                    finger_x = fx;
                    finger_y = fy;
                    if (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) finger_down = false;
                    break;
                }
                case SDL_EVENT_GAMEPAD_ADDED:
                    open_pad(e.gdevice.which);
                    break;
                case SDL_EVENT_GAMEPAD_REMOVED:
                    for (auto it = pads.begin(); it != pads.end(); ++it) {
                        if (SDL_GetGamepadID(*it) == e.gdevice.which) {
                            SDL_CloseGamepad(*it);
                            pads.erase(it);
                            break;
                        }
                    }
                    break;
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
                    const int b = e.gbutton.button;
                    SDL_Gamepad* event_pad = SDL_GetGamepadFromID(e.gbutton.which);
#ifndef __ANDROID__
                    if (event_pad)  // (the menu names its buttons)
                        menu.pad_face = ntr::menu_pad_face(event_pad), menu.pad_family = ntr::icons::pad_family(event_pad);
                    if (map_edit) {  // the minimap's edit mode (its sticks, D-pad and L / R are read below)
                        const int ds = ntr::ds_of_pad(settings.buttons, b);
                        if (ds == ntr::kDsA) map_edit_end(true);
                        else if (ds == ntr::kDsB || ds == ntr::kDsStart) map_edit_end(false);
                        else if (ds == ntr::kDsY) settings.map_place = ntr::MapPlace{};
                        break;
                    }
                    if (menu.open && menu.capture >= 0) {  // the pad editor waits for this button
                        // (a key's binding takes no gamepad button: B cancels it)
                        if (menu.page == ntr::MenuPage::KeyboardKeys && ntr::ds_of_pad(settings.buttons, b) == ntr::kDsB) {
                            menu.capture = -1;
                            publish(false);
                            break;
                        }
                        ntr::MenuState ms = menu_state();
                        menu_done(ms, menu.bind_input(b, 0, ms));
                        break;
                    }
                    if (!menu.open && shared.flute_active.load() && shared.flute_buttons.load() && !shared.flute_text_box.load() && b >= 0 && b < ntr::kPadCount) {
                        const int fp = st::flute_buttons::pipe_from_pad_mask(1u << uint32_t(b), settings.buttons, true, true, st::flute_buttons::kDefaultLayout, false);
                        if (fp >= 0) shared.pipe_pressed = fp;
                    }
                    const int ds = ntr::ds_of_pad(settings.buttons, b);  // (the DS button it is, -1: none)
                    // Select + Start, either one first: opens or closes this menu (issue #24).
                    const auto held_ds = [&](int d) {
                        const int other = settings.buttons.pad[size_t(d)];
                        return other >= 0 && ntr::pad_down(event_pad, other);
                    };
                    const bool combo = event_pad && ((ds == ntr::kDsStart && held_ds(ntr::kDsSelect)) ||
                                                     (ds == ntr::kDsSelect && held_ds(ntr::kDsStart)));
                    if (combo && !testing) {
                        // (Start first, then Select: Start alone already closed the menu - the chord is the same press)
                        if (!menu.open && SDL_GetTicks() - start_closed_menu_at < 500) break;
                        if (SDL_GetTicks() - menu_toggled_at < 400) break;
                        menu.open = !menu.open;
                        menu.reset();
                        menu.pad_hints = true;
                        menu_toggled_at = SDL_GetTicks();
                        std::fprintf(stderr, "menu: %s (Select + Start)\n", menu.open ? "opened" : "closed");
                        // (The chord is this menu's, not the game's: neither button reaches the game until both are let
                        // go, a press of either still waiting for the game is taken back, and so is the tap on the
                        // game's Menu button. The first of the two waited in menu_chord.hpp: the game never had it, but
                        // for a Start held for longer than its wait.)
                        menu_hold_back |= ntr::KeyStart | ntr::KeySelect;
                        shared.pressed &= ~(ntr::KeyStart | ntr::KeySelect);
                        menu_tap = 0;
                        publish(false);
                        break;
                    }
                    // The Guide button (where the system leaves it to games): opens or closes this menu on its own. No
                    // DS button can be put on it (button_map.hpp's reserved buttons), so the game never sees it.
                    if (b == SDL_GAMEPAD_BUTTON_GUIDE && !testing) {
                        // (Not with Select or Start held, nor right after the chord: then it is the chord's own echo.)
                        if (held_ds(ntr::kDsSelect) || held_ds(ntr::kDsStart) || SDL_GetTicks() - menu_toggled_at < 400) {
                            std::fprintf(stderr, "menu: Guide ignored (part of Select + Start)\n");
                            break;
                        }
                        menu.open = !menu.open;
                        menu.reset();
                        menu.pad_hints = true;
                        menu_toggled_at = SDL_GetTicks();
                        std::fprintf(stderr, "menu: %s (Guide)\n", menu.open ? "opened" : "closed");
                        menu_tap = 0;
                        publish(false);
                        break;
                    }
                    if (menu.open) {  // the gamepad drives the menu as the keyboard does
                        menu.pad_hints = true;  // (the footer names the gamepad's buttons)
                        SDL_Scancode k = SDL_SCANCODE_UNKNOWN;
                        switch (ds) {  // (by the map: the DS's A chooses wherever the player put it)
                            // (the D-pad: read with the left stick below, so a held one repeats)
                            case ntr::kDsUp: menu_dpad_tap = 1; break;
                            case ntr::kDsDown: menu_dpad_tap = 2; break;
                            case ntr::kDsLeft: menu_dpad_tap = 3; break;
                            case ntr::kDsRight: menu_dpad_tap = 4; break;
                            case ntr::kDsA: k = SDL_SCANCODE_RETURN; break;
                            case ntr::kDsB: k = SDL_SCANCODE_ESCAPE; break;   // back (at the top: close)
                            case ntr::kDsStart: k = SDL_SCANCODE_F1; break;   // close
                            case ntr::kDsL: k = SDL_SCANCODE_PAGEUP; break;   // tabs
                            case ntr::kDsR: k = SDL_SCANCODE_PAGEDOWN; break;
                            case ntr::kDsX: k = SDL_SCANCODE_S; break;        // save states: save; trophies: the filter
                            case ntr::kDsY: k = SDL_SCANCODE_L; break;        // ...load
                            case ntr::kDsSelect: k = SDL_SCANCODE_DELETE; break;  // trophies: Icons & reset
                            default: break;
                        }
                        if (k != SDL_SCANCODE_UNKNOWN) {
                            ntr::MenuState ms = menu_state();
                            menu_done(ms, menu.key(k, ms));
                            if (ds == ntr::kDsStart && !menu.open) start_closed_menu_at = SDL_GetTicks();
                            // (the button that closed it is not also the game's, until it is let go)
                            if (!menu.open) menu_hold_back |= pad_button_bit(settings.buttons, b);
                        }
                        break;
                    }
                    if (b == play.cursor_pad && !testing) {
                        flip_mouse_cursor();
                        break;
                    }
                    if (b == play.center_pad && !testing) {
                        center_mouse = true;
                        break;
                    }
                    // The player's own buttons for a save state, the lid and a shout (none at first; the shout's and the
                    // lid's while held: below, with the keys).
                    if (b == play.save_pad && !testing) {
                        shared.state_save = settings.slot;
                        break;
                    }
                    if (b == play.load_pad && !testing) {  // (held for a moment: a stray press loses nothing)
                        load_down_at = SDL_GetTicks(), load_pad_id = e.gbutton.which;
                        shared.say("Keep holding: load state " + std::to_string(settings.slot));
                        break;
                    }
                    if (b == play.lid_pad && !testing) {
                        ntr::pulse_lid_close();
                        break;
                    }
                    if (b == play.shout_pad && !testing) break;
                    // (L3 and R3 here and below: the buttons they are in the player's map, button_map.hpp)
                    // R3 with L3 held: the two together are a shout, so the L3 press waiting is neither a tap nor a hold.
                    if (b == play.blow_pad && l3_down_at) l3_down_at = 0;
                    if (b == play.swap_pad && !testing) {  // L3: a tap or a hold (below, after the events)
                        // (not with R3 held: L3 + R3 is a shout)
                        if (ntr::pad_down(event_pad, play.blow_pad)) break;
                        l3_down_at = SDL_GetTicks(), l3_pad = e.gbutton.which;
                        break;
                    }
#endif
                    if (b == play.blow_pad && !menu_open && !testing && !ntr::pad_down(event_pad, play.swap_pad))
                        shared.blow_pressed = true;  // (L3 + R3 is a shout, not a blow)
                    if (const uint32_t v = on_train ? ntr::vehicle_pad_bits(settings.train_binds, ntr::VehicleSet::Train, b) : 0)
                        train_tap |= v, train_tap_until = SDL_GetTicks() + 50;
                    if (!(on_train && ntr::vehicle_pad_bits(settings.train_binds, ntr::VehicleSet::Train, b))) {  // (on the train: the train's)
                        uint32_t bits = pad_button_bit(play, b);
                        if (!menu_open && shared.flute_active.load() && shared.flute_buttons.load() && !shared.flute_text_box.load())
                            bits = st::flute_buttons::flute_pad_bits(b, bits, settings.buttons);
                        shared.pressed |= bits & ~ntr::MenuChord::kBoth;
                        menu_chord.press(bits);  // (Select and Start: the game's once they are not the menu's)
                    }
                    break;
                }
#ifndef __ANDROID__
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    if (testing) break;  // (a test run's input is its script's alone)
                    if (menu.open && menu.capture >= 0) {
                        if (const int mcode = ntr::mouse_key_of_sdl_button(e.button.button)) {
                            ntr::MenuState ms = menu_state();
                            menu_done(ms, menu.bind_input(-1, mcode, ms));
                            break;
                        }
                        if (e.button.button == SDL_BUTTON_RIGHT) break;  // (left click still works as a click)
                    }
                    if (!menu.open) {
                        if (const int mcode = ntr::mouse_key_of_sdl_button(e.button.button)) {
                            g_mouse_keys.set_button(e.button.button, true);
                            if (play.cursor_key > 0 && mcode == play.cursor_key) {
                                flip_mouse_cursor();
                                break;
                            }
                            if (play.center_key > 0 && mcode == play.center_key) {
                                center_mouse = true;
                                break;
                            }
                            if (const uint32_t v = on_train ? ntr::vehicle_key_bits(settings.train_binds, ntr::VehicleSet::Train, mcode) : 0)
                                train_tap |= v, train_tap_until = SDL_GetTicks() + 50;
                            if (!(on_train && ntr::vehicle_key_bits(settings.train_binds, ntr::VehicleSet::Train, mcode))) {
                                const uint32_t kbits = ntr::key_bits(play, mcode);
                                shared.pressed |= kbits & ~uint32_t(ntr::KeySelect), key_chord.press(kbits & ~uint32_t(ntr::KeyStart));
                                if ((kbits & ntr::KeyStart) && !settings.start_hold) menu_tap = 6;
                            }
                            if (play.blow_key > 0 && mcode == play.blow_key) shared.blow_pressed = true;
                            if (play.lid_key > 0 && mcode == play.lid_key) ntr::pulse_lid_close();
                            for (int i = 0; i < ntr::kMaxItemKeys; i++)
                                if (play.item_key[size_t(i)] == mcode) {
                                    shared.item_equip_slot.store(i);
                                    break;
                                }
                            break;
                        }
                    }
                    if (e.button.button == SDL_BUTTON_LEFT &&
                        ntr::panel_takes_tap(shared.adventure_open.load(), shared.save_dialog.load(), menu_open)) {
                        if (e.button.which == SDL_TOUCH_MOUSEID) break;  // (a finger is its own tap, above)
                        int ww = 0, wh = 0, lw = 0, lh = 0;
                        SDL_GetWindowSizeInPixels(window, &ww, &wh);
                        SDL_GetWindowSize(window, &lw, &lh);
                        const float sx = lw > 0 ? float(ww) / float(lw) : 1.0f;
                        const float sy = lh > 0 ? float(wh) / float(lh) : 1.0f;
                        shared.adventure_tap_x = int(e.button.x * sx);
                        shared.adventure_tap_y = int(e.button.y * sy);
                        shared.adventure_tap = true;
                        break;
                    }
                    if (menu.open && e.button.button == SDL_BUTTON_LEFT) {
                        // (marked here: a row that closes the menu publishes it closed before the stylus is read)
                        press_from_menu = true;
                        menu.pad_hints = false;
                        ntr::MenuState ms = menu_state();
                        menu_done(ms, menu.click(e.button.x * density, e.button.y * density, float(win_pw), float(win_ph),
                                                 ui, ms));
                    } else if (!menu.open && e.button.button == SDL_BUTTON_LEFT && shared.single_now.load() &&
                               !single_map_capture) {  // on the Single minimap?
                        single_map_capture = single_map.mouse_down(e.button.x * density, e.button.y * density,
                                                                   single_mini_shown(), settings.single_map_place,
                                                                   float(win_pw), float(win_ph), ntr::kSingleMapAspect);
                    } else if (!menu.open && e.button.button == SDL_BUTTON_LEFT && !map_capture && !map_fingers.active()) {  // on the minimap?
                        map_capture = map_mouse.down(e.button.x * density, e.button.y * density, map_hit,
                                                     settings.map_place, float(win_pw), float(win_ph), map_aspect);
                        if (!map_capture && settings.layout == Layout::Auto && !shared.aim_active.load() &&
                            shared.auto_mode.load() == int(ntr::AutoView::BigSmall)) {
                            const int we = settings.wide ? shared.wide_extra.load() : 0;
                            const ntr::Views av = ntr::auto_views(float(win_pw), float(win_ph), shared.auto_view(),
                                                                  settings.stretch, we, shared.wide_layer.load());
                            const float bx = e.button.x * density, by = e.button.y * density;
                            if ((av.small_layer == 0 && av.top.contains(bx, by)) ||
                                (av.small_layer == 1 && av.bottom.contains(bx, by))) {
                                shared.auto_swapped = !shared.auto_swapped.load();
                                hint_press = true;
                            }
                        }
                    } else if (!menu.open && e.button.button == SDL_BUTTON_RIGHT &&
                               settings.layout == Layout::Auto &&
                               shared.auto_mode.load() == int(ntr::AutoView::BigSmall) &&
                               !shared.aim_active.load() && !shared.cannon_active.load() && !shared.zelda_mouse.load()) {
                        shared.auto_swapped = !shared.auto_swapped.load();
                    }
                    break;
                case SDL_EVENT_MOUSE_BUTTON_UP:  // (a slider let go: kept now)
                    g_mouse_keys.set_button(e.button.button, false);
                    if (!testing && e.button.button == SDL_BUTTON_LEFT && menu.slider >= 0) {
                        ntr::MenuState ms = menu_state();
                        const ntr::MenuResult r = menu.drag(e.button.x * density, float(win_pw), float(win_ph), ms);
                        menu.release();
                        if (r != ntr::MenuResult::None) menu_done(ms, r);
                        save_settings(settings_path, settings);
                    }
                    break;
                case SDL_EVENT_MOUSE_MOTION:  // (the menu: the row under the mouse is chosen; a look every 30 ms at most)
                    if (!testing && !menu.open && shared.wheel_open.load()) {  // (the quick wheel: the picture under it is chosen)
                        shared.wheel_x = int(e.motion.x * density), shared.wheel_y = int(e.motion.y * density);
                        shared.wheel_moved = true;
                    }
                    if (!testing && menu.open && menu.slider >= 0) {  // (a slider held: it follows the mouse)
                        if (SDL_GetTicks() - menu_hover_at < 15) break;  // (where it is let go counts, whatever was skipped)
                        menu_hover_at = SDL_GetTicks();
                        ntr::MenuState ms = menu_state();
                        if (const ntr::MenuResult r = menu.drag(e.motion.x * density, float(win_pw), float(win_ph), ms); r != ntr::MenuResult::None)
                            menu_done(ms, r);
                        break;
                    }
                    if (testing || !menu.open || SDL_GetTicks() - menu_hover_at < 30) break;
                    menu_hover_at = SDL_GetTicks();
                    menu.pad_hints = false;
                    {
                        const ntr::MenuState ms = menu_state();
                        menu.hover(e.motion.x * density, e.motion.y * density, float(win_pw), float(win_ph), ui, ms);
                    }
                    publish(false);
                    break;
                case SDL_EVENT_MOUSE_WHEEL: {
                    if (testing) break;
                    static ntr::WheelCycle wheel_cycle_state;
                    if (menu.open) {
                        wheel_cycle_state.reset();
                        ntr::MenuState ms = menu_state();
                        menu.wheel(e.wheel.y, ms);
                        publish(false);
                    } else if (!menu.open && map_hit.contains(e.wheel.mouse_x * density, e.wheel.mouse_y * density)) {
                        wheel_cycle_state.reset();
                        const float y = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
                        settings.map_place = ntr::minimap::scaled(settings.map_place, std::pow(1.08f, y), float(win_pw),
                                                                  float(win_ph), map_aspect);
                        if (!map_edit) save_settings(settings_path, settings);  // (the edit mode saves on A)
                    } else if (!menu.open && shared.single_now.load() &&
                               single_mini_shown().contains(e.wheel.mouse_x * density, e.wheel.mouse_y * density)) {
                        wheel_cycle_state.reset();
                        const float y = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
                        settings.single_map_place = ntr::PlacedMap::wheeled(
                            single_mini_shown(), settings.single_map_place, std::pow(1.08f, y), float(win_pw),
                            float(win_ph), ntr::kSingleMapAspect);
                        save_settings(settings_path, settings);
                        publish(false);
                    } else if (const int dir = wheel_cycle_state.step(e.wheel.y, e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED,
                                                                      settings.wheel_cycle, false, false)) {
                        shared.wheel_cycle_step.store(dir);
                    }
                    break;
                }
#endif
                case SDL_EVENT_KEY_DOWN: {
                    if (testing) break;  // (a test run's input is its script's alone)
                    const SDL_Scancode k = e.key.scancode;
#ifndef __ANDROID__
                    // (a held key repeats in the menu: its arrows; nowhere else)
                    if (e.key.repeat && !(menu.open && menu.capture < 0 &&
                                          (k == SDL_SCANCODE_UP || k == SDL_SCANCODE_DOWN || k == SDL_SCANCODE_LEFT ||
                                           k == SDL_SCANCODE_RIGHT)))
                        break;
                    if (menu.open) menu.pad_hints = false;
#else
                    if (e.key.repeat) break;
#endif
#ifndef __ANDROID__
                    if (map_edit) {  // the minimap's edit mode has the keyboard (the arrows, - and = are read below)
                        const uint32_t bit = key_bit(settings.buttons, k);
                        if (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER) map_edit_end(true);
                        else if (k == SDL_SCANCODE_ESCAPE || k == SDL_SCANCODE_F1) map_edit_end(false);
                        else if (k == SDL_SCANCODE_R) settings.map_place = ntr::MapPlace{};
                        else if (bit & ntr::KeyA) map_edit_end(true);
                        else if (bit & (ntr::KeyB | ntr::KeyStart)) map_edit_end(false);
                        else if (bit & ntr::KeyY) settings.map_place = ntr::MapPlace{};
                        break;
                    }
                    if (menu.open && menu.capture >= 0) {  // the pad editor waits for this key
                        ntr::MenuState ms = menu_state();
                        menu_done(ms, menu.bind_input(-1, int(k), ms));
                        break;
                    }
                    if (menu.open) {  // the menu has the keyboard
                        ntr::MenuState ms = menu_state();
                        menu_done(ms, menu.key(k, ms));
                        // (the key that closed it is not also the game's: Enter on Load is Start, the Adventure menu)
                        if (!menu.open) map_hold_back |= key_bit(settings.buttons, k);
                        break;
                    }
                    // (Esc over the port's own menu: back, as B, the game thread's to take; F1 still opens this one)
                    if (k == SDL_SCANCODE_ESCAPE && (shared.adventure_open.load() || shared.save_dialog.load())) {
                        ntr::pad::overlay_back = true;
                        break;
                    }
                    if (k == SDL_SCANCODE_F1 || k == SDL_SCANCODE_ESCAPE) {
                        menu.open = true;
                        menu.reset();
                        menu.pad_hints = false;
                        publish(false);
                        break;
                    }
                    if (play.cursor_key > 0 && int(k) == play.cursor_key) {
                        flip_mouse_cursor();
                        break;
                    }
                    if (play.center_key > 0 && int(k) == play.center_key) {
                        center_mouse = true;
                        break;
                    }
#endif
                    const bool alt_enter = k == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT);
                    const uint32_t key_bits = alt_enter ? 0 : key_bit(play, k);
                    if (alt_enter) key_taken |= key_bit(play, k);
                    if (const uint32_t v = on_train && !menu_open && !alt_enter ? ntr::vehicle_key_bits(settings.train_binds, ntr::VehicleSet::Train, k) : 0)
                        train_tap |= v, train_tap_until = SDL_GetTicks() + 50;
                    if (!(on_train && ntr::vehicle_key_bits(settings.train_binds, ntr::VehicleSet::Train, k)))
                        shared.pressed |= key_bits & ~uint32_t(ntr::KeySelect), key_chord.press(key_bits & ~uint32_t(ntr::KeyStart));  // (on the train: the train's)
                    if (play.blow_key > 0 && int(k) == play.blow_key && !menu_open) shared.blow_pressed = true;
                    if (!menu_open && !alt_enter)
                        for (int i = 0; i < ntr::kMaxItemKeys; i++)
                            if (play.item_key[size_t(i)] == int(k)) {
                                shared.item_equip_slot.store(i);
                                break;
                            }
                    if (!menu_open && shared.flute_active.load() && !shared.flute_text_box.load()) {
                        const int fp = st::flute_buttons::pipe_from_keys([&](int sc) { return sc == int(k); }, settings.buttons, true, st::flute_buttons::kDefaultLayout, false);
                        if (fp >= 0) shared.pipe_pressed = fp;
                    }
                    if ((key_bits & ntr::KeyStart) && !menu_open && !settings.start_hold) menu_tap = 6;  // (keyboard Start: Menu too)
                    // The Lid key: a tap closes and opens the DS (a tap shorter than a frame would be lost to the
                    // held-key check below); held longer, it stays shut until let go.
                    if (play.lid_key > 0 && int(k) == play.lid_key && !menu_open)
                        ntr::pulse_lid_close();
                    bool layout_video = false;
                    if (k == SDL_SCANCODE_F11 || alt_enter) {
                        set_fullscreen(!settings.fullscreen);
                    } else if (k == SDL_SCANCODE_TAB && settings.layout == Layout::Single) {  // Single: the map peek
                        shared.single_peek = !shared.single_peek.load();
                        map_key_at = SDL_GetTicks();  // (held: the map until it is let go)
                    } else if (k == SDL_SCANCODE_TAB) {  // swap the screen shown
                        const bool was_both = settings.layout == Layout::Both;
                        settings.layout = settings.layout == Layout::Bottom ? Layout::Top : Layout::Bottom;
                        layout_video = settings.wide && was_both;
                    } else if (k == SDL_SCANCODE_F2) {  // both screens, stacked
                        settings.layout = settings.layout == Layout::Both ? Layout::Bottom : Layout::Both;
                        layout_video = settings.wide;
                    } else if (k == SDL_SCANCODE_F3) {  // sharp pixels / smooth
                        settings.smooth = !settings.smooth;
                    } else if (k == SDL_SCANCODE_F4) {  // FPS counter
                        settings.fps = !settings.fps;
                        ntr::pad::fps = settings.fps;
#ifndef __ANDROID__
                    } else if (k == SDL_SCANCODE_F6) {  // the minimap on / off
                        settings.minimap = !settings.minimap;
                        std::fprintf(stderr, "state: minimap %s\n", settings.minimap ? "on" : "off");
                        save_settings(settings_path, settings);
#endif
                    } else if (k == SDL_SCANCODE_F12) {  // screenshot of both screens
                        shared.shot_request = true;
                    } else if (k == SDL_SCANCODE_F5) {  // save state, to the slot chosen in the menu
                        shared.state_save = settings.slot;
                    } else if (k == SDL_SCANCODE_F8) {  // load it
                        shared.state_load = settings.slot;
                    } else if (k == SDL_SCANCODE_F9) {  // continue from where the game was quit
                        shared.state_load = kResumeSlot;
                    } else if (k == SDL_SCANCODE_F10 && dev) {  // developer: pause / run
                        shared.debug_hold = !shared.debug_hold.load();
                        shared.say(shared.debug_hold.load() ? "Paused (F7: one frame, F10: run)" : "Running");
                    } else if (k == SDL_SCANCODE_F7 && dev && shared.debug_hold.load()) {  // developer: one frame
                        shared.debug_step = true;
                    } else if (k == SDL_SCANCODE_F7) {  // the next save state slot (Shift: the one before), for F5 / F8
                        const int step = (e.key.mod & SDL_KMOD_SHIFT) ? kSlots - 1 : 1;
                        key_taken |= ntr::KeySelect;  // (the right Shift is Select)
                        settings.slot = (settings.slot - 1 + step) % kSlots + 1;
                        save_settings(settings_path, settings);
                        shared.say("State slot " + std::to_string(settings.slot));
                    }
                    publish(layout_video);
                    break;
                }
                default: break;
            }
        }

#ifndef __ANDROID__
        if (map_key_at && !SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_TAB]) {  // (the map key held to look: let go)
            if (SDL_GetTicks() - map_key_at >= 250) shared.single_peek = false;
            map_key_at = 0;
        }
        if (load_down_at) {  // the Load state button: held long enough, or let go
            if (menu_open || testing || !ntr::pad_down(SDL_GetGamepadFromID(load_pad_id), play.load_pad)) {
                load_down_at = 0;
            } else if (SDL_GetTicks() - load_down_at >= 500) {
                load_down_at = 0;
                shared.state_load = settings.slot;
            }
        }
        if (l3_down_at) {  // L3 (issue #28): a tap swaps the screen shown, a hold turns the minimap on or off
            SDL_Gamepad* p = SDL_GetGamepadFromID(l3_pad);
            const bool held = ntr::pad_down(p, play.swap_pad);
            if (menu_open || testing) {
                l3_down_at = 0;
            } else if (held && SDL_GetTicks() - l3_down_at >= kL3Hold) {
                l3_down_at = 0;
                settings.minimap = !settings.minimap;
                std::fprintf(stderr, "state: minimap %s\n", settings.minimap ? "on" : "off");
                save_settings(settings_path, settings);
                publish(false);
            } else if (!held) {
                l3_down_at = 0;
                if (settings.layout == Layout::Single) {  // (Single: the map peek, as Tab)
                    shared.single_peek = !shared.single_peek.load();
                } else {
                    const bool was_both = settings.layout == Layout::Both;
                    settings.layout = settings.layout == Layout::Top ? Layout::Bottom : Layout::Top;
                    publish(settings.wide && was_both);
                }
            }
        }
#endif

        // Buttons held (the keyboard's only while the menu is closed), fast-forward on the ` key.
        const bool* keys = SDL_GetKeyboardState(nullptr);
        shared.pad_connected = !pads.empty();
#ifdef __ANDROID__
        const bool chord_taken = ntr::pad::menu_chord.exchange(false);  // (before the buttons are read: it came after them)
#endif
        uint32_t pad_held = 0, pad_buttons = 0;
        // (driving, an action the player put on D-pad Up keeps it: by default the triggers drive, vehicle_binds.hpp)
        const bool up_is_vehicles = on_train && ntr::vehicle_pad_bits(settings.train_binds, ntr::VehicleSet::Train, ntr::kPadUp) != 0;
        const ntr::VehicleBinds* train_binds = on_train ? &settings.train_binds : nullptr;
        for (SDL_Gamepad* p : pads) {
            pad_held |= gamepad_buttons(p, settings.stick, play, train_binds);
            pad_buttons |= gamepad_buttons(p, true, play, train_binds);  // (its buttons, never its stick)
        }
        if (!menu_open && shared.flute_active.load() && shared.flute_buttons.load() && !shared.flute_text_box.load()) {
            // (as in the button's event: a pipe's button is no face button, the back button is B)
            constexpr uint32_t kFace = ntr::KeyA | ntr::KeyB | ntr::KeyX | ntr::KeyY;
            uint32_t face = 0;
            for (SDL_Gamepad* p : pads)
                for (int b = 0; b < ntr::kPadCount; b++)
                    if (ntr::pad_down(p, b)) face |= st::flute_buttons::flute_pad_bits(b, pad_button_bit(play, b), settings.buttons) & kFace;
            pad_held = (pad_held & ~kFace) | face, pad_buttons = (pad_buttons & ~kFace) | face;
        }
        {  // the train's actions held: its own buttons and keys (vehicle_binds.hpp)
            uint32_t tb = 0;
            if (on_train && !menu_open) {
                const bool* kb = SDL_GetKeyboardState(nullptr);
                for (int a = 0; a < ntr::vehicle_action_count(ntr::VehicleSet::Train); a++) {
                    const int sc = settings.train_binds.key[size_t(a)], pb = settings.train_binds.pad[size_t(a)];
                    bool on = key_or_mouse_down(kb, sc);
                    for (SDL_Gamepad* p : pads)
                        if (pb >= 0 && SDL_GetGamepadButton(p, SDL_GamepadButton(pb))) on = true;
                    if (on) tb |= ntr::vehicle_action(ntr::VehicleSet::Train, a).bit;
                }
            }
            if (menu_open || !on_train) train_tap = 0;
            if (SDL_GetTicks() >= train_tap_until) train_tap = 0;
            shared.train_buttons = tb | train_tap;
        }
        uint32_t kb_held = keyboard_buttons(play, train_binds);
        {
            const ntr::MenuChord::Out sel = key_chord.update(kb_held & ~uint32_t(ntr::KeyStart),
                                                             menu_open ? ntr::MenuChord::kBoth : key_taken, false, SDL_GetTicks());
            key_taken &= kb_held;
            kb_held = (kb_held & ~(key_taken | ntr::KeySelect)) | (sel.held & ntr::KeySelect);
            shared.pressed |= sel.pressed & ntr::KeySelect;
        }
#ifdef __ANDROID__
        if (chord_taken) menu_hold_back |= ntr::KeyStart | ntr::KeySelect;
#endif
        // Select and Start: the game's only once they are not the chord that opens the menu (menu_chord.hpp).
        const ntr::MenuChord::Out chord = menu_chord.update(
            pad_held, menu_open ? ntr::MenuChord::kBoth : menu_hold_back, settings.start_hold, SDL_GetTicks());
        if (boss_rush_ui.blocks_gameplay()) {
            menu_hold_back |= pad_held;
            key_taken |= kb_held;
        } else if (br_was_blocking) {
            menu_hold_back |= pad_held;
            key_taken |= kb_held;
        }
        menu_hold_back &= pad_held;  // (each button the menu took is the game's again once it is let go)
        pad_held = (pad_held & ~ntr::MenuChord::kBoth) | chord.held;
        pad_buttons = (pad_buttons & ~ntr::MenuChord::kBoth) | chord.held;
        shared.pressed |= chord.pressed & ~(settings.start_hold ? uint32_t(ntr::KeyStart) : 0u);
        // Start: also a tap on the game's Menu button, which is on the touch screen (issue #24).
        // (With "Hold Start for menu" on, below: when it turns out to be a tap.)
        if ((chord.pressed & ntr::KeyStart) && !settings.start_hold && !testing) menu_tap = 6;
#ifndef __ANDROID__
        // The menu: a direction held on a gamepad (the D-pad by the map, or the left stick) moves its choice, again and
        // again while it is held (a press let go between two looks still counts once).
        if (menu.open && !testing) {
            uint32_t dirs = 0;
            for (SDL_Gamepad* p : pads) dirs |= gamepad_buttons(p, false, settings.buttons);
            const int want = (dirs & ntr::KeyUp) ? 1 : (dirs & ntr::KeyDown) ? 2 : (dirs & ntr::KeyLeft) ? 3
                           : (dirs & ntr::KeyRight) ? 4 : menu_dpad_tap;
            menu_dpad_tap = 0;
            if (const SDL_Scancode k = menu_repeat.step(want, SDL_GetTicks()); k != SDL_SCANCODE_UNKNOWN && menu.capture < 0) {
                ntr::MenuState ms = menu_state();
                menu_done(ms, menu.key(k, ms));
            }
        } else {
            menu_repeat = {};
            menu_dpad_tap = 0;
        }
#endif
        {
            // A controller's own D-pad Up (never its stick, nor the arrow keys) opens the adventure menu on the train
            // (on foot DpadHold has the D-pad, from pad_dpad below): the sticks
            // move Link and the view, the D-pad is for menus. Driving, a player's own binding on it comes first.
            bool up = false;
            // (nor when the player made it another DS button than Up, the screen swap or the blow)
            const int up_slot = ntr::slot_of_pad(play, ntr::kPadUp);
            if (!menu_open && !up_is_vehicles && (up_slot < 0 || up_slot == ntr::kDsUp))
                for (SDL_Gamepad* p : pads) up |= has_stick(p) && SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_DPAD_UP);
            shared.pad_up = up;
            // (V on the keyboard, unless the player gave V another job)
            const ntr::ButtonMap& m = play;
            // (F: the quick wheel, the same way)
            shared.wheel_key = !menu_open && keys[SDL_SCANCODE_F] && key_bit(m, SDL_SCANCODE_F) == 0 && m.blow_key != SDL_SCANCODE_F &&
                               m.lid_key != SDL_SCANCODE_F && m.zelda_key != SDL_SCANCODE_F && m.cursor_key != SDL_SCANCODE_F && m.center_key != SDL_SCANCODE_F &&
                               !ntr::has_item_key(m, SDL_SCANCODE_F);
            shared.adventure_key = !menu_open && keys[SDL_SCANCODE_V] && key_bit(m, SDL_SCANCODE_V) == 0 && m.blow_key != SDL_SCANCODE_V &&
                                   m.lid_key != SDL_SCANCODE_V && m.zelda_key != SDL_SCANCODE_V && m.cursor_key != SDL_SCANCODE_V && m.center_key != SDL_SCANCODE_V &&
                                   !ntr::has_item_key(m, SDL_SCANCODE_V) &&
                                   !(on_train && ntr::vehicle_key_bits(settings.train_binds, ntr::VehicleSet::Train, SDL_SCANCODE_V));
        }
        // The directions held on a controller's own D-pad and nowhere else: they do not walk Link (a controller with no
        // stick has only its D-pad, which does).
        uint32_t pad_dpad = 0;
        if (!menu_open) {
            uint32_t other = kb_held | ntr::pad::held.load();
            for (SDL_Gamepad* p : pads) {
                if (!has_stick(p)) {
                    other |= gamepad_buttons(p, true, play, train_binds);
                    continue;
                }
                for (int i = SDL_GAMEPAD_BUTTON_DPAD_UP; i <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT; i++)
                    if (SDL_GetGamepadButton(p, SDL_GamepadButton(i))) pad_dpad |= pad_button_bit(play, i) & ntr::Pointer::kDpad;
                if (!settings.stick) other |= stick_dirs(p);
            }
            pad_dpad &= ~other;
        }
        shared.pad_dpad |= pad_dpad;  // (known before the game sees them held, and until after)
        shared.lt_mapped = pad_button_bit(settings.buttons, ntr::kPadLeftTrigger) != 0;
        shared.rt_mapped = pad_button_bit(settings.buttons, ntr::kPadRightTrigger) != 0;
        shared.pad_mode = settings.pad_mode;
        shared.pointer_speed = settings.pointer_speed;
        shared.virtual_stylus = settings.virtual_stylus;
        shared.choice_select = settings.choice_select;
        shared.free_cam = settings.free_cam;
        shared.aim_mode = settings.aim_mode;
        shared.aim_speed = settings.aim_speed;
        shared.item_hold = settings.item_hold;
        ntr::text_speed::g_setting = settings.text_speed;
        shared.dizziness = settings.dizziness;
        shared.cannon_assist = settings.cannon_assist;
        shared.quick_cycle = settings.quick_cycle;
        shared.wheel_cycle = settings.wheel_cycle;
        shared.held = (menu_open ? 0u : kb_held | pad_held) | ntr::pad::held.load();
        // (the same, the buttons alone - the keyboard's, the pads', the on-screen pad's, whose stick holds no buttons)
        shared.held_buttons =
            (menu_open ? 0u : kb_held | pad_buttons) | ntr::pad::held.load();
        shared.pad_dpad = pad_dpad;
        if (const uint32_t p = ntr::pad::pressed.exchange(0); p && !menu_open) shared.pressed |= p;
        if (menu_hold_back)
            shared.held = shared.held & ~menu_hold_back, shared.held_buttons &= ~menu_hold_back,
            shared.pressed &= ~menu_hold_back;  // (on-screen presses)
#ifndef __ANDROID__
        // (The minimap's edit mode closed by A, B or Start: the game does not see that press until it is let go.)
        map_hold_back &= keyboard_buttons(settings.buttons) | pad_held;
        if (map_hold_back)
            shared.held = shared.held & ~map_hold_back, shared.held_buttons &= ~map_hold_back,
            shared.pressed &= ~map_hold_back;
#endif
        static ntr::StartHold start_hold_state;
        static bool start_hold_was = false;
        if (settings.start_hold) {
            const bool start_down = (shared.held.load() & ntr::KeyStart) != 0;
#ifdef __ANDROID__
            const bool mine = !menu_open && !(menu_hold_back & ntr::KeyStart);
#else
            const bool mine = !menu_open && !(menu_hold_back & ntr::KeyStart) && !(map_hold_back & ntr::KeyStart);
#endif
            const ntr::StartHold::Out sh = start_hold_state.update(start_down, mine, SDL_GetTicks());
            const uint32_t sbit = sh.start ? uint32_t(ntr::KeyStart) : 0u;
            if (sh.start && !start_hold_was && !testing) menu_tap = 6;  // (and the Menu button's tap)
            start_hold_was = sh.start;
            shared.held = (shared.held.load() & ~uint32_t(ntr::KeyStart)) | sbit;
            shared.held_buttons = (shared.held_buttons.load() & ~uint32_t(ntr::KeyStart)) | sbit;
            shared.pressed &= ~uint32_t(ntr::KeyStart);
            if (sh.menu && !testing) {
                menu_hold_back |= ntr::KeyStart;
#ifdef __ANDROID__
                ntr::pad::start_menu_request.store(true);
#else
                menu.open = true;
#endif
            }
        } else {
            start_hold_state.update(false, false, SDL_GetTicks());
        }
        // The analog stick: the gamepad's left stick or the phone's on-screen one, whichever is pushed farther.
        if (const int want = ntr::pad::stick_mode.exchange(-1); want >= 0) settings.stick = want != 0;
        shared.stick_on = settings.stick && !menu_open;
        shared.pad_play = settings.pad_play && !rom_patched && !menu_open;
        shared.train = settings.train;
        shared.train_speed = rom_patched ? -1 : settings.train_speed;
        shared.action_prompt = settings.action_prompt;
        shared.adventure_menu = settings.adventure_menu;
        shared.europe = is_europe;
        shared.prompt_style = settings.prompt_style;
        {  // "Button names in text": the controls the game's text names (st_dialogue.hpp)
            st::dialogue::set_enabled(settings.button_text && !rom_patched);
#ifdef __ANDROID__
            constexpr bool phone = true;
#else
            // (the hints name the keyboard's keys, a controller plugged in or not, until the player uses it: last_input.hpp)
            constexpr bool phone = false;
#endif
            SDL_Gamepad* hint_pad = ntr::hint_device(phone, !pads.empty(), last_input.pad()) == ntr::HintDevice::Pad ? pads.front() : nullptr;
            {
#ifdef __ANDROID__
                const auto fdev = hint_pad ? st::flute_buttons::InputDevice::Pad : st::flute_buttons::InputDevice::Touch;
                shared.flute_input_device = int(fdev);
                shared.flute_pad_family = int(hint_pad ? ntr::icons::pad_family(hint_pad) : ntr::icons::Family::Xbox);
                const auto pf = hint_pad ? ntr::menu_pad_face(hint_pad) : std::array<int, 4>{1, 2, 3, 4};
#else
                const auto fdev = hint_pad ? st::flute_buttons::InputDevice::Pad : st::flute_buttons::InputDevice::Keyboard;
                shared.flute_input_device = int(fdev);
                shared.flute_pad_family = int(hint_pad ? ntr::icons::pad_family(hint_pad) : menu.pad_family);
                const auto pf = hint_pad ? ntr::menu_pad_face(hint_pad) : menu.pad_face;
#endif
                shared.flute_pad_face = uint32_t(pf[0] & 0xFF) | (uint32_t(pf[1] & 0xFF) << 8) |
                                        (uint32_t(pf[2] & 0xFF) << 16) | (uint32_t(pf[3] & 0xFF) << 24);
            }
            TextControls tc = text_controls(settings.buttons, settings.pad_play && !rom_patched, settings.stick,
                                            settings.pad_mode, hint_pad, settings.button_icons);
            if (!(tc == text_shown)) text_shown = tc, st::dialogue::set_controls(tc.scheme, tc.names);
            {  // (the Single layout's key hints: the controls they name)
                ntr::HintKeys hk;
                SDL_Gamepad* pad = hint_pad;
#ifdef __ANDROID__
                hk.map = hk.hide = "";  // (touch: the hints are tapped; L3 and F6 are the PC's)
                // (Direct's badge names a connected controller's Zelda button; the on-screen ZELDA button says its own)
                shared.touch_only = !pad || settings.pad_mode == 2;
                if (!shared.touch_only.load())
                    hk.zelda = pad_text_name(pad, shared.zelda_lt.load() && has_stick(pad) ? ntr::kPadLeftTrigger : ntr::kPadUp, settings.button_icons),
                    order_hints(hk, settings.buttons, pad, shared.zelda_lt.load() && has_stick(pad), settings.button_icons);
#else
                const bool pad_used = pad && settings.pad_mode != 2;
                const bool icons = settings.button_icons;
                hk.map = pad ? (play.swap_pad < 0 ? std::string() : pad_text_name(pad, play.swap_pad, icons)) : key_text_name(SDL_SCANCODE_TAB, icons);
                hk.hide = pad ? hk.map : key_text_name(SDL_SCANCODE_F6, icons);
                hk.hide_hold = pad;  // (with a controller: "Hold: Show", L3 held)
                ntr::icons::PlaceIcons pi;
                if (pad_used) {
                    const auto of = [&](int ds) { return pad_text_name(pad, settings.buttons.pad[size_t(ds)], icons); };
                    pi = {icons ? ntr::icons::pad_icon(ntr::icons::pad_family(pad), ntr::icons::kStick) : "", of(ntr::kDsL), of(ntr::kDsR),
                          of(ntr::kDsA), of(ntr::kDsB), of(ntr::kDsY)};
                }
                hk.place = ntr::icons::place_hint(pad_used, icons, pi);
                // (Phantom Zelda's key, beside the game's view icon; with a controller in use its LT, or D-pad up: see zelda_lt)
                hk.zelda = key_text_name(settings.buttons.zelda_key, icons);
                if (pad) hk.zelda = pad_text_name(pad, shared.zelda_lt.load() && has_stick(pad) ? ntr::kPadLeftTrigger : ntr::kPadUp, icons);
                order_hints(hk, settings.buttons, pad, shared.zelda_lt.load() && has_stick(pad), icons);
#endif
#ifdef __ANDROID__
                const bool pad_names = pad, key_names = false;
#else
                const bool pad_names = pad, key_names = !pad;
#endif
                {  // (the Adventure menu's and the quick wheel's buttons, in Input mode Touch too: they work
                   // there; a phone without a controller: the DS's letters)
                    const auto set = [&](std::string& s, int ds) {
                        std::string n = pad_names ? pad_text_name(pad, settings.buttons.pad[size_t(ds)], false)
                                        : key_names ? key_text_name(settings.buttons.key[size_t(ds)], false) : "";
                        if (!n.empty()) s = std::move(n);
                    };
                    set(hk.menu.a, ntr::kDsA), set(hk.menu.b, ntr::kDsB), set(hk.menu.l, ntr::kDsL), set(hk.menu.r, ntr::kDsR);
                }
                hk.act = tc.scheme == ntr::bmg::kTouch ? "" : tc.names["A"];
                hk.back = tc.scheme == ntr::bmg::kTouch ? "" : tc.names["B"];
                if (tc.scheme != ntr::bmg::kTouch && (pad_names || key_names)) {  // (the train's own controls: vehicle_binds.hpp)
                    const bool icons_on = settings.button_icons;
                    const auto of = [&](uint32_t bit) {
                        constexpr auto set = ntr::VehicleSet::Train;
                        for (int i = 0; i < ntr::vehicle_action_count(set); i++) {
                            if (ntr::vehicle_action(set, i).bit != bit) continue;
                            if (!pad_names) return key_text_name(settings.train_binds.key[size_t(i)], icons_on);
                            // (the lever: the triggers, always)
                            const int b = bit == ntr::kVbGearUp ? ntr::kPadRightTrigger : bit == ntr::kVbGearDown ? ntr::kPadLeftTrigger
                                                                                        : settings.train_binds.pad[size_t(i)];
                            return b == ntr::kPadNone ? std::string() : pad_text_name(pad, b, icons_on);
                        }
                        return std::string();
                    };
                    hk.vehicle.up = of(ntr::kVbGearUp), hk.vehicle.down = of(ntr::kVbGearDown), hk.vehicle.map = of(ntr::kVbMap);
                    hk.vehicle.act = of(ntr::kVbWhistle), hk.vehicle.left = of(ntr::kVbSwitchLeft), hk.vehicle.right = of(ntr::kVbSwitchRight);
                    // (a rabbit's net: the cannon's button, or the keyboard's A)
                    hk.vehicle.net = pad_names ? of(ntr::kVbFire) : key_text_name(settings.buttons.key[size_t(ntr::kDsA)], icons_on);
                    // (the boost is the DS's L or R held, the first of them that is no train action)
                    if (settings.pad_play && !rom_patched)
                        for (const int ds : {int(ntr::kDsL), int(ntr::kDsR)}) {
                            const int b = settings.buttons.pad[size_t(ds)], k = settings.buttons.key[size_t(ds)];
                            if (pad_names ? b == ntr::kPadNone || ntr::vehicle_pad_bits(settings.train_binds, ntr::VehicleSet::Train, b)
                                          : !k || ntr::vehicle_key_bits(settings.train_binds, ntr::VehicleSet::Train, k))
                                continue;
                            hk.vehicle.boost = pad_names ? pad_text_name(pad, b, icons_on) : key_text_name(k, icons_on);
                            hk.vehicle.boost_word = ntr::tr("Boost", "Turbo");
                            break;
                        }
                    hk.vehicle.menu = pad_names ? pad_text_name(pad, settings.buttons.pad[size_t(ntr::kDsStart)], icons_on)
                                                : key_text_name(settings.buttons.key[size_t(ntr::kDsStart)], icons_on);
                }
                {  // (a boomerang aimed at several targets: aim_hint.hpp; a phone without a controller: its on-screen buttons)
                    const bool icons_on = settings.button_icons;
                    const bool rt_free = pad_button_bit(settings.buttons, ntr::kPadRightTrigger) == 0;
                    const auto of = [&](int ds) {
                        return pad_names   ? pad_text_name(pad, settings.buttons.pad[size_t(ds)], icons_on)
                               : key_names ? key_text_name(settings.buttons.key[size_t(ds)], icons_on)
                               : icons_on  ? ntr::icons::ds_button_icon(ds)
                                           : std::string(ntr::kDsButtonNames[ds]);
                    };
                    ntr::AimHintNames an;
                    an.a = of(ntr::kDsA), an.b = of(ntr::kDsB), an.r = of(ntr::kDsR), an.l = of(ntr::kDsL), an.rt_free = rt_free;
                    if (pad_names) an.rt = pad_text_name(pad, ntr::kPadRightTrigger, icons_on);
                    if (pad_names && icons_on) an.stick = ntr::icons::pad_icon(ntr::icons::pad_family(pad), ntr::icons::kStick);
                    if (key_names) {
                        const auto& key = settings.buttons.key;
                        an.arrows = key[ntr::kDsUp] == SDL_SCANCODE_UP && key[ntr::kDsDown] == SDL_SCANCODE_DOWN &&
                                    key[ntr::kDsLeft] == SDL_SCANCODE_LEFT && key[ntr::kDsRight] == SDL_SCANCODE_RIGHT;
                        for (int i = 0; i < 4; i++) an.ways[i] = of(ntr::kDsUp + i);
                    }
                    hk.aim = ntr::aim_hint_keys(pad_names ? ntr::HintDevice::Pad : key_names ? ntr::HintDevice::Keys : ntr::HintDevice::Screen, an);
                }
                if (!(hk == hint_keys_shown)) {
                    hint_keys_shown = hk;
                    std::lock_guard<std::mutex> lock(shared.hint_mutex);
                    shared.hint_keys = hk;
                }
            }
            // (the Single title's prompt: the Start control's name)
            if (std::string k = start_control_name(settings.buttons, settings.pad_mode,
                                                   hint_pad, settings.button_icons);
                k != title_key_shown) {
                title_key_shown = k;
                std::lock_guard<std::mutex> lock(shared.title_mutex);
                shared.title_key = std::move(k);
            }
        }
        {
            float sx = float(ntr::pad::stick_x.load()) / 1000.0f, sy = float(ntr::pad::stick_y.load()) / 1000.0f;
            if (settings.stick) {
                for (SDL_Gamepad* p : pads) {
                    const float gx = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
                    const float gy = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
                    if (std::hypot(gx, gy) > std::hypot(sx, sy)) sx = gx, sy = gy;
                }
            }
            shared.stick_x = int(std::clamp(sx, -1.0f, 1.0f) * 1000.0f);
            shared.stick_y = int(std::clamp(sy, -1.0f, 1.0f) * 1000.0f);
            // (the pointer on the game's screens takes the stick whatever the analog stick setting)
            float px = float(ntr::pad::stick_x.load()) / 1000.0f, py = float(ntr::pad::stick_y.load()) / 1000.0f;
            for (SDL_Gamepad* p : pads) {
                const float gx = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
                const float gy = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
                if (std::hypot(gx, gy) > std::hypot(px, py)) px = gx, py = gy;
            }
            shared.pointer_stick_x = menu_open ? 0 : int(std::clamp(px, -1.0f, 1.0f) * 1000.0f);
            shared.pointer_stick_y = menu_open ? 0 : int(std::clamp(py, -1.0f, 1.0f) * 1000.0f);
        }
        {  // (the vehicle controls': nothing reads them on foot)
            float rx = 0, ry = 0, tl = 0, tr = 0;
            for (SDL_Gamepad* p : pads) {
                const float gx = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.0f;
                const float gy = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0f;
                if (std::hypot(gx, gy) > std::hypot(rx, ry)) rx = gx, ry = gy;
                tl = std::max(tl, SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) / 32767.0f);
                tr = std::max(tr, SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) / 32767.0f);
            }
            shared.right_x = menu_open ? 0 : int(std::clamp(rx, -1.0f, 1.0f) * 1000.0f);
            shared.right_y = menu_open ? 0 : int(std::clamp(ry, -1.0f, 1.0f) * 1000.0f);
            shared.trigger_l = menu_open ? 0 : int(std::clamp(tl, 0.0f, 1.0f) * 1000.0f);
            shared.trigger_r = menu_open ? 0 : int(std::clamp(tr, 0.0f, 1.0f) * 1000.0f);
            float mdx = 0, mdy = 0;
            SDL_GetRelativeMouseState(&mdx, &mdy);  // (since the last call: taken every loop, kept while playing)
            shared.mouse_right = !menu_open && (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK) != 0;
            if (!menu_open) {
                shared.mouse_dx.fetch_add(int(std::lround(mdx * 256.0f)));
                shared.mouse_dy.fetch_add(int(std::lround(mdy * 256.0f)));
            }
        }
        shared.fast_forward = !menu_open && keys[SDL_SCANCODE_GRAVE];
        // The microphone, two sounds (mic_input.hpp: each fails the other's check). A blow: the Blow key (M by
        // default, the bundled blow sample), the right stick's click (R3, generated noise), the pad's BLOW. A shout:
        // N, L3 + R3 together, the pad's MIC.
        bool pad_blow = false, pad_shout = false;
        if (!menu_open)
            for (SDL_Gamepad* p : pads)
                if (ntr::pad_down(p, play.blow_pad)) {
                    (ntr::pad_down(p, play.swap_pad) ? pad_shout : pad_blow) = true;
                    break;
                }
        bool pad_lid = false;
        if (!menu_open)
            for (SDL_Gamepad* p : pads)
                pad_shout = pad_shout || ntr::pad_down(p, play.shout_pad), pad_lid = pad_lid || ntr::pad_down(p, play.lid_pad);
        const bool key_blow = !menu_open && play.blow_key > 0 && key_or_mouse_down(keys, play.blow_key);
        // (N shouts unless the player gave N another job)
        const bool key_shout = !menu_open && play.blow_key != SDL_SCANCODE_N &&
                               key_bit(play, SDL_SCANCODE_N) == 0 &&
                               play.lid_key != SDL_SCANCODE_N && play.cursor_key != SDL_SCANCODE_N && play.center_key != SDL_SCANCODE_N && keys[SDL_SCANCODE_N];
        shared.blow = key_blow || pad_blow;
        shared.blow_sample = key_blow || pad_blow || ntr::pad::blow_sample.load();
        shared.shout = key_shout || pad_shout || ntr::pad::blow.load();
        uint32_t raw_pad_mask = 0;
        if (!menu_open) {
            for (SDL_Gamepad* p : pads) {
                for (int b = 0; b < ntr::kPadCount; b++) {
                    if (ntr::pad_down(p, b)) raw_pad_mask |= (1u << uint32_t(b));
                }
            }
        }
        shared.flute_pad_mask = raw_pad_mask;
        const bool fb_active = ntr::pad::flute_buttons.load() && flute_buttons_ok;
        shared.flute_buttons = fb_active;
        const bool fb_text_box = shared.flute_text_box.load();
        int pipe = ntr::pad::flute_pipe.load();
        if (pipe < 0 && shared.flute_active.load() && !menu_open) {
            pipe = st::flute_buttons::pipe_from_pad_mask(raw_pad_mask, settings.buttons, fb_active, true,
                                                         st::flute_buttons::kDefaultLayout, fb_text_box);
        }
        if (pipe < 0 && shared.flute_active.load() && !menu_open) {
            pipe = st::flute_buttons::pipe_from_keys(
                [&](int sc) { return sc > 0 && sc < SDL_SCANCODE_COUNT && keys[sc]; }, settings.buttons, true,
                st::flute_buttons::kDefaultLayout, fb_active && fb_text_box);
        }
        shared.flute_pipe = pipe;
        // The lid: closed while the Lid key is held (or the pad's Lid button is on); a tap's pulse is the runtime's.
        ntr::set_lid_closed((!menu_open && play.lid_key > 0 && key_or_mouse_down(keys, play.lid_key)) || pad_lid ||
                            ntr::pad::lid.load());
        // Phantom Zelda's key (st_zelda.hpp): the keyboard's (R by default), the phone's ZELDA button, a controller's
        // LT, or its D-pad Up if it has no stick or its LT is a DS button (the game thread takes it only while she is there).
        if (const int want = ntr::pad::zelda_move.exchange(-1); want >= 0) settings.zelda_move = std::clamp(want, 0, 2);
        shared.zelda_move = settings.zelda_move;
        {  // (her own keys, where the player gave them no other job; G with a Shift that has one is neither call nor stay)
            const auto own = [&](SDL_Scancode k) { return !menu_open && keys[k] && key_unused(settings.buttons, k); };
            const bool shift = own(SDL_SCANCODE_LSHIFT);
            shared.zelda_shift = shift, shared.zelda_call = own(SDL_SCANCODE_G) && (shift || !keys[SDL_SCANCODE_LSHIFT]);
            shared.zelda_no_down = pad_button_bit(play, ntr::kPadDown) != ntr::KeyDown;
        }
        shared.zelda_key = !menu_open && ((settings.buttons.zelda_key > 0 && key_or_mouse_down(keys, settings.buttons.zelda_key)) ||
                                          ntr::pad::zelda_key.load());
        {
            const bool lt_free = pad_button_bit(settings.buttons, ntr::kPadLeftTrigger) == 0;
            bool up = false;
            if (!menu_open && play.swap_pad != ntr::kPadUp && play.blow_pad != ntr::kPadUp)
                for (SDL_Gamepad* p : pads)
                    up |= !(lt_free && has_stick(p)) && SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_DPAD_UP);
            shared.zelda_pad_up = up, shared.zelda_lt = lt_free;
            shared.lock_on = settings.lock_on && lt_free;
        }
        // Choices from the Android app's on-screen pad and menu.
        bool changed = false;
        bool video = false;
        if (const int want = ntr::pad::show.exchange(-1); want >= 0 && want <= 4) {  // (3: Single, 4: Auto)
            const bool was_both = settings.layout == Layout::Both;
            settings.layout = Layout(want);
            changed = true;
            if (settings.wide && was_both != (settings.layout == Layout::Both)) video = true;
        }
        if (const int want = ntr::pad::smooth.exchange(-1); want >= 0) settings.smooth = want != 0, changed = true;
        if (const int want = ntr::pad::stretch.exchange(-1); want >= 0) settings.stretch = want != 0, changed = true;
        if (const int want = ntr::pad::dual_boss.exchange(-1); want >= 0) settings.dual_boss = want != 0, changed = true;
        if (const int want = ntr::pad::screen_filter.exchange(-1);
            want >= 0 && want < ntr::kScreenFilterCount && want != settings.screen_filter)
            settings.screen_filter = want, changed = true;
        if (const int want = ntr::pad::filter_strength.exchange(-1);
            want >= 0 && want <= 100 && want != settings.filter_strength)
            settings.filter_strength = want, changed = true;
        if (const int want = ntr::pad::upscaler.exchange(-1);
            want >= 0 && want < ntr::kUpscalerCount && want != settings.upscaler)
            settings.upscaler = want, changed = true;
        if (const int want = ntr::pad::upscaler_sharpness.exchange(-1);
            want >= 0 && want <= 100 && want != settings.upscaler_sharpness)
            settings.upscaler_sharpness = want, changed = true;
        if (const int want = ntr::pad::link_outfit.exchange(-1);
            want >= 0 && want <= 2 && want != settings.link_outfit) {
            settings.link_outfit = want;
            st::outfit::set_mode(st::outfit::from_index(settings.link_outfit));
            changed = true;
        }
        if (const int want = ntr::pad::master_volume.exchange(-1);
            want >= 0 && want <= 100 && want != settings.master_volume)
            settings.master_volume = want, changed = true;
        if (const int want = ntr::pad::mix_volumes.exchange(-1); want >= 0) {  // (three bytes: pad_input.hpp)
            settings.music_volume = std::clamp(want & 0xFF, 0, 100);
            settings.sfx_volume = std::clamp(want >> 8 & 0xFF, 0, 100);
            settings.beep_volume = std::clamp(want >> 16 & 0xFF, 0, 100);
            changed = true;
        }
        if (const int want = ntr::pad::audio_mode.exchange(-1);
            want >= 0 && want != pt::remaster::audio::audioMode(settings.audio))
            pt::remaster::audio::setAudioMode(settings.audio, want), changed = true;
        if (const int want = ntr::pad::audio_quality.exchange(-1);
            want >= 0 && want != pt::remaster::audio::audioQuality(settings.audio))
            pt::remaster::audio::setAudioQuality(settings.audio, want), changed = true;
        if (const int want = ntr::pad::music.exchange(-1); want >= 0 && want != int(settings.audio.music))
            settings.audio.music = pt::remaster::audio::MusicChoice(want), changed = true;
        if (const int want = ntr::pad::hd_text.exchange(-1); want >= 0) {
            video |= (want != 0) != settings.hd_text;  // (its hearts, icons and menus)
            settings.hd_text = want != 0;
            ntr::load_hd_art({}, settings.hd_text);  // (switched on: our drawings, read the first time only)
            st::set_hd_text_enabled(settings.hd_text, settings.subtitles);
            changed = true;
        }
        if (const int want = ntr::pad::minimap.exchange(-1); want >= 0) settings.minimap = want != 0, changed = true;
        if (const int want = ntr::pad::minimap_hints.exchange(-1); want >= 0) settings.minimap_hints = want != 0, changed = true;
        if (const int want = ntr::pad::vehicle_hints.exchange(-1); want >= 0) settings.vehicle_hints = want != 0, changed = true;
        if (const int want = ntr::pad::one_camera.exchange(-1); want >= 0) settings.one_camera = want != 0, changed = true;
        if (const int want = ntr::pad::single_one_camera.exchange(-1); want >= 0) settings.single_one_camera = want != 0, changed = true;
        if (const int want = ntr::pad::subtitles.exchange(-1); want >= 0) {
            settings.subtitles = want != 0;
            ntr::load_hd_art({}, settings.hd_text);  // (switched on: our drawings, read the first time only)
            st::set_hd_text_enabled(settings.hd_text, settings.subtitles);
            changed = true;
        }
        if (const int want = ntr::pad::lock_on.exchange(-1); want >= 0) settings.lock_on = want != 0, changed = true;
        if (const int want = ntr::pad::pad_play.exchange(-1); want >= 0) settings.pad_play = want != 0, changed = true;
        if (const int want = ntr::pad::button_text.exchange(-1); want >= 0 && (want != 0) != settings.button_text)
            settings.button_text = want != 0, changed = true;
        if (const int want = ntr::pad::button_icons.exchange(-1); want >= 0 && (want != 0) != settings.button_icons)
            settings.button_icons = want != 0, changed = true;
        if (const int want = ntr::pad::action_prompt.exchange(-1); want >= 0 && (want != 0) != settings.action_prompt)
            settings.action_prompt = want != 0, changed = true;
        if (const int want = ntr::pad::prompt_style.exchange(-1); want >= 0 && want != settings.prompt_style)
            settings.prompt_style = want, changed = true;
        if (const int want = ntr::pad::train_speed.exchange(-1); want >= 0 && want <= 2 && want != settings.train_speed)
            settings.train_speed = want, changed = true;
        if (const int want = ntr::pad::train_opts.exchange(-1); want >= 0) settings.train = want & 7, changed = true;
        if (const int want = ntr::pad::pad_mode.exchange(-1); want >= 0) settings.pad_mode = want, changed = true;
        if (const int want = ntr::pad::aim_mode.exchange(-1); want >= 0 && want < ntr::kAimModeCount) settings.aim_mode = want, changed = true;
        if (const int want = ntr::pad::aim_speed.exchange(-1); want >= 0 && want <= 4) settings.aim_speed = want, changed = true;
        if (const int want = ntr::pad::item_hold.exchange(-1); want >= 0 && want <= 1) settings.item_hold = want, changed = true;
        if (const int want = ntr::pad::text_speed.exchange(-1); want >= 0 && want <= 2) settings.text_speed = want, changed = true;
        if (const int want = ntr::pad::dizziness.exchange(-1); want >= 0) settings.dizziness = want != 0, changed = true;
        if (const int want = ntr::pad::cannon_assist.exchange(-1); want >= 0) settings.cannon_assist = want != 0, changed = true;
        if (const int want = ntr::pad::quick_cycle.exchange(-1); want >= 0) settings.quick_cycle = want != 0, changed = true;
        if (const int want = ntr::pad::pointer_speed.exchange(-1); want >= 0 && want <= 2)
            settings.pointer_speed = want, changed = true;
        if (const int want = ntr::pad::virtual_stylus.exchange(-1); want >= 0 && want <= 2)
            settings.virtual_stylus = want, changed = true;
        if (const int want = ntr::pad::choice_select.exchange(-1); want >= 0) settings.choice_select = want != 0, changed = true;
        if (const int want = ntr::pad::start_hold.exchange(-1); want >= 0) settings.start_hold = want != 0, changed = true;
        if (const int want = ntr::pad::adventure_menu.exchange(-1); want >= 0 && (want != 0) != settings.adventure_menu)
            settings.adventure_menu = want != 0, changed = true;
        if (const int want = ntr::pad::clock_hour.exchange(-3); want >= -1 && want <= 23) {
            settings.clock = want, settings.clock_days = want < 0 ? 0 : ntr::pad::clock_days.load();
            settings.clock_moved |= settings.clock_days > 0, changed = true;
        }
        if (const int want = ntr::pad::free_cam.exchange(-1); want >= 0 && (want != 0) != settings.free_cam)
            settings.free_cam = want != 0, changed = true;
        if (ntr::pad::pad_map_new.exchange(false)) {
            std::lock_guard<std::mutex> lock(ntr::pad::pad_map_mutex);
            ntr::parse_pad_map(ntr::pad::pad_map_text, settings.buttons);
            changed = true;
        }
        if (ntr::pad::vehicle_map_new[int(ntr::VehicleSet::Train)].exchange(false)) {
            std::lock_guard<std::mutex> lock(ntr::pad::pad_map_mutex);
            ntr::parse_vehicle_binds(ntr::pad::vehicle_map_text[int(ntr::VehicleSet::Train)], ntr::VehicleSet::Train,
                                     settings.train_binds);
            changed = true;
        }
        if (ntr::pad::key_map_new.exchange(false)) {
            std::lock_guard<std::mutex> lock(ntr::pad::key_map_mutex);
            ntr::parse_key_map(ntr::pad::key_map_text, settings.buttons);
            changed = true;
        }
        // Pick up a sandbox save copy queued by Boss Rush (thread-safe across game/main threads).
        {
            std::lock_guard<std::mutex> lock(shared.boss_rush_sandbox_mutex);
            if (!shared.boss_rush_sandbox_file.empty()) {
                sandbox_file = std::move(shared.boss_rush_sandbox_file);
                shared.boss_rush_sandbox_file.clear();
                sandbox_label = "Boss Rush";
            }
        }
        // The dev sandbox (save_sink.hpp), asked for by the developer menu or a test script: the game stops, its last
        // save is written where it belongs, saves go to the other file from here, and the game starts again on that
        // file's save.
        if (const int want = shared.sandbox_req.load(); want && shared.restart.load() == 0 && shared.started.load() == 1) {
            if (!shared.can_restart) {
                shared.sandbox_req = 0;
            } else if (want != 1 && !save_sink.sandboxed()) {
                shared.sandbox_req = 0;  // (off already)
            } else if (want == 1 && sandbox_image().empty()) {
                shared.sandbox_req = 0;
                if (!sandbox_file.empty()) {
                    shared.say("Cannot read that story save: " + sandbox_file.filename().string(), 5000);
                    sandbox_file.clear(), sandbox_label.clear();
                } else
                shared.say("No dev save: this build has none, and the data folder has no dev/base.sav", 5000);
            } else {
                shared.restart = 1;
            }
        }
        if (shared.restart.load() == 2) {
            const bool on = shared.sandbox_req.exchange(0) == 1;
            flush_save();  // (the stopped game's last save, to the file it belongs to)
            std::vector<uint8_t> image;
            if (on) {
                image = sandbox_image();
                if (!sandbox_file.empty()) std::fprintf(stderr, "sandbox: story save %s (%s)\n", sandbox_label.c_str(), sandbox_file.string().c_str());
                save_sink.enter_sandbox();
                std::fprintf(stderr, "sandbox: on; saves go to %s\n", save_sink.path().string().c_str());
            } else {
                std::string detail;
                const bool same = save_sink.exit_sandbox(&detail);
                std::fprintf(stderr, "sandbox: off; %s%s\n", same ? "" : "WARNING: ", detail.c_str());
                image = read_file(save_path);
            }
            {
                std::lock_guard<std::mutex> lock(shared.save_mutex);
                shared.save_dirty = false;
                shared.save_backup_pending = false;
                shared.restart_save = std::move(image);
            }
            shared.sandboxed = save_sink.sandboxed();
            shared.say(on ? (sandbox_file.empty() ? std::string("Dev sandbox on: the dev save (your own save is not touched)")
                                                : "Dev sandbox on: " + sandbox_label + " (pick File 1 or 2)")
                          : "Dev sandbox off: back on your own save", 4000);
            shared.restart = 3;
        }
        if (dev) {
            ntr::pad::dev_enabled.store(true);
            if (const int want = ntr::pad::debug_overlay_req.exchange(-1); want >= 0) shared.debug_overlay = (want != 0);
            if (const int want = ntr::pad::debug_speed_req.exchange(-1); want >= 0 && want <= 3) shared.debug_speed = want;
            if (const int want = ntr::pad::debug_hold_req.exchange(-1); want >= 0) shared.debug_hold = (want != 0);
            if (ntr::pad::debug_step_req.exchange(0) > 0 && shared.debug_hold.load()) shared.debug_step = true;
            if (const int want = ntr::pad::sandbox_req.exchange(0)) shared.sandbox_req = want;  // (the phone's menu)
            ntr::pad::sandbox_state.store(shared.sandboxed.load());
            static uint64_t sandbox_check = 0;  // (it asks the disk: not at every turn)
            if (const uint64_t now = SDL_GetTicks(); now >= sandbox_check) {
                sandbox_check = now + 500;
                ntr::pad::sandbox_available.store(ntr::dev::has_sandbox_save(data_dir));
            }
            if (const int want = ntr::pad::dev_state_req.exchange(0)) shared.dev_state_req = want;
            ntr::pad::dev_states_count.store(shared.dev_states.load());
            if (ntr::pad::debug_save_req.exchange(false)) shared.state_save = kDebugSlot;
            if (ntr::pad::debug_load_req.exchange(false)) shared.state_load = kDebugSlot;
            if (ntr::pad::warp_cancel_req.exchange(false)) st::warp::disarm();
            if (const int wc = ntr::pad::warp_arm_course_req.exchange(-1); wc >= 0) {
                const int we = std::max(0, ntr::pad::warp_arm_exit_req.exchange(-1));
                // (the phone's "Go now": the game's own warp at once, when Link is in a scene; else armed)
                if (ntr::pad::warp_now_req.exchange(false) && st::warp::current_course() >= 0)
                    st::warp::go(wc, we >> 8, we & 0xFF);
                else
                    st::warp::arm(wc, we >> 8, we & 0xFF);
            }
            ntr::pad::warp_now_supported.store(true);
            {
                std::lock_guard<std::mutex> lock(ntr::pad::dev_data_mutex);
                // The phone's story saves (dev/saves/): the list for its Dev page, and the one it asks to start on.
                if (const int want = ntr::pad::load_sandbox_save_req; want >= 0) {
                    ntr::pad::load_sandbox_save_req = -1;
                    sandbox_list = ntr::dev::list_sandbox_saves(data_dir);
                    if (size_t(want) < sandbox_list.size()) {
                        sandbox_file = sandbox_list[size_t(want)].file, sandbox_label = sandbox_list[size_t(want)].label;
                        shared.sandbox_req = 1;
                    }
                }
                if (ntr::pad::sandbox_saves_list.size() != sandbox_list.size()) {
                    ntr::pad::sandbox_saves_list.clear();
                    for (const ntr::dev::SandboxSave& sv : sandbox_list) {  // (the phone's label wraps: the files on lines)
                        std::string line = sv.label;
                        if (!sv.file1.empty()) line += "\n" + sv.file1;
                        if (!sv.file2.empty()) line += "\n" + sv.file2;
                        ntr::pad::sandbox_saves_list.push_back(line);
                    }
                }
                if (!ntr::pad::load_test_state_req.empty()) {
                    const std::string req = std::move(ntr::pad::load_test_state_req);
                    ntr::pad::load_test_state_req.clear();
                    test_states = ntr::dev::list_test_states(data_dir);
                    for (const auto& t : test_states) {
                        if (t.label == req || t.file.filename().string() == req) {
                            std::lock_guard<std::mutex> sl(shared.test_state_mutex);
                            shared.test_state_load = t.file;
                            break;
                        }
                    }
                }
                if (ntr::pad::test_states_list.empty()) {
                    for (const auto& t : test_states) ntr::pad::test_states_list.push_back(t.label);
                }
                if (ntr::pad::warp_courses_list.empty()) {  // (the phone menu's warp rows)
                    for (int c = 0; c < st::warp::kCourseCount; c++)
                        ntr::pad::warp_courses_list.push_back(st::warp::course_label(c));
                }
                ntr::pad::warp_armed_text = st::warp::armed() ? "Armed" : "";
            }
            ntr::pad::debug_overlay_state.store(shared.debug_overlay.load());
            ntr::pad::debug_speed_state.store(shared.debug_speed.load());
            ntr::pad::debug_hold_state.store(shared.debug_hold.load());
        }
        if (const int want = ntr::pad::wide_mode.exchange(-1); want >= 0 && want <= 3) {
            const bool on = want != 0;
            const int mode = on ? want : settings.wide_mode;
            if (settings.wide != on || (on && settings.wide_mode != mode))
                settings.wide = on, settings.wide_mode = mode, changed = video = true;
        }
        if (const int want = ntr::pad::textures.exchange(-1); want >= 0 && want <= 7 && want != settings.tex_filter)
            settings.tex_filter = want, changed = video = true;
        if (const int want = ntr::pad::link_clothes.exchange(-1); want >= 0 && want <= 3) {
            const int clamped = ntr::clamp_link_clothes(want, /*allow_purple=*/true);
            if (clamped != settings.link_clothes)
                settings.link_clothes = clamped, changed = video = true;
        }
        if (const int want = ntr::pad::fixes.exchange(-1); want >= 0 && want <= 3 && want != settings.fixes)
            settings.fixes = want, changed = video = true;
        if (const int want = ntr::pad::smooth_cuts.exchange(-1); want >= 0 && (want != 0) != settings.smooth_cuts)
            settings.smooth_cuts = want != 0, changed = video = true;
        if (const int want = ntr::pad::cinema_bars.exchange(-1); want >= 0 && want <= 2 && want != settings.cinema_bars)
            settings.cinema_bars = want, changed = true;
        if (const int want = ntr::pad::cinema_dof.exchange(-1); want >= 0 && want <= 2 && want != settings.cinema_dof)
            settings.cinema_dof = want, changed = true;
        if (const int want = ntr::pad::rt_light.exchange(-1); want >= 0 && (want != 0) != settings.rt_light)
            settings.rt_light = want != 0, changed = true;
        if (const int want = ntr::pad::contact_shadows.exchange(-1); want >= 0 && want != settings.contact_shadows)
            settings.contact_shadows = std::clamp(want, 0, 2), changed = true;
        if (const int want = ntr::pad::glow.exchange(-1); want >= 0 && want != settings.glow)
            settings.glow = std::clamp(want, 0, 2), changed = true;
        if (const int want = ntr::pad::frame_rate.exchange(-1); want >= 0 && want <= 5) {
            ntr::pad::interpolate.exchange(-1);
            if (want != settings.frame_rate || (want > 0) != settings.interp) {
                settings.frame_rate = want;
                settings.interp = want > 0;
                changed = video = true;
            }
        } else if (const int want = ntr::pad::interpolate.exchange(-1); want >= 0) {
            const int fr = want != 0 ? 1 : 0;
            if (fr != settings.frame_rate || (want != 0) != settings.interp) {
                settings.frame_rate = fr;
                settings.interp = want != 0;
                changed = video = true;
            }
        }
        if (const int want = ntr::pad::compute.exchange(-1); want >= 0 && (want != 0) != settings.compute)
            settings.compute = want != 0, changed = video = true;
        ntr::pad::compute_failed = shared.compute_failed.load();
        if (const int want = ntr::pad::video.exchange(-1); want >= 0) {  // (gpu << 8) | scale
            settings.gpu = (want >> 8) != 0;
            if (std::find(std::begin(kScales), std::end(kScales), want & 0xFF) != std::end(kScales)) settings.scale = want & 0xFF;
            changed = video = true;
        }
        ntr::pad::gpu_failed = shared.gpu_failed.load();
        // A renderer that could not start: say so once, and remember Software so later launches do not try OpenGL
        // and fail again (a driver update is the cue to pick OpenGL again in the menu). Compute -> OpenGL needs no
        // memory: Compute is only ever asked for by --renderer compute.
        if (const int fb = shared.fallback.exchange(0)) {
            shared.say(ntr::renderer_choice::fallback_note(fb == 2), 6000);
            if (fb == 1 && settings.gpu) {
                settings.gpu = settings.compute = false;
                if (!testing) {
                    save_settings(settings_path, settings);
#ifdef __ANDROID__
                    std::ofstream(data_dir / "renderer_fallback") << "software\n";  // (NtrGameActivity reads it)
#endif
                }
            }
        }
        if (ntr::pad::resume_request.exchange(false)) {  // (the phone's Quit, before it ends the app)
            shared.resume_done = false;
            if (testing || migration.slot || shared.started.load() != 1) shared.resume_done = true;
            else shared.state_save = kResumeSlot;
        }
        ntr::pad::resume_done = shared.resume_done.load();
        if (const int slot = ntr::pad::state_save.exchange(0); slot >= 1 && slot <= kSlots) shared.state_save = slot;
        if (const int slot = ntr::pad::state_load.exchange(0); (slot >= 1 && slot <= kSlots) || ntr::is_autosave(slot)) shared.state_load = slot;
        if (changed) publish(video);

#ifndef __ANDROID__
        // The minimap (minimap.hpp): the screen not shown, small, where the player put it. Its rectangle goes to the
        // game thread, which draws it (ntr::pad::map_*, as the phone's pad does). The mouse moves it (a drag), sizes it
        // (a corner, the wheel) and swaps the screens (a click); the edit mode moves it with a controller or the keys.
        {
            const Layout shown = settings.layout == Layout::Top && shared.pointer_shown ? Layout::Bottom : settings.layout;
            const bool map_flute = shared.flute_active.load() && ntr::pad::flute_single.load() != 0;  // (no minimap there)
            const bool map_on = settings.minimap && shown != Layout::Both && shown != Layout::Single &&
                                shown != Layout::Auto && !ntr::second::active() && !map_flute;
            const int hidden = shown == Layout::Top ? 1 : 0;
            const int extra = settings.wide ? shared.wide_extra.load() : 0, layer = shared.wide_layer.load();
            map_aspect = (256.0f + 2.0f * float(extra > 0 && (layer == 2 || layer == hidden) ? extra : 0)) / 192.0f;
            const float W = float(win_pw), H = float(win_ph);
            if (!map_on && map_capture) map_mouse.cancel(settings.map_place), map_capture = false;
            if (!map_on || menu.open) map_fingers.cancel(settings.map_place);  // (the zones keep off its finger)
            if (!map_on) map_edit_end(true);
            float px = 0, py = 0;
            const bool left = (SDL_GetMouseState(&px, &py) & SDL_BUTTON_LMASK) != 0;
            px *= density, py *= density;
            if (map_capture && left) {
                map_mouse.move(px, py, settings.map_place, W, H, map_aspect);
            } else if (map_capture) {
                map_capture = false;
                const ntr::MapAction a = map_mouse.up();
                if (a == ntr::MapAction::Swap) map_swap();
                else if (a == ntr::MapAction::Commit && !map_edit) save_settings(settings_path, settings);
            }
            const uint64_t now = SDL_GetTicks();
            const float dt = std::min(0.1f, float(now - map_tick) / 1000.0f);
            map_tick = now;
            if (map_edit) {  // the sticks, the D-pad (as mapped), L / R, the triggers, the arrows, - and =
                const uint32_t b = keyboard_buttons(settings.buttons) | pad_held;
                float ax = float((b & ntr::KeyRight) || keys[SDL_SCANCODE_RIGHT]) - float((b & ntr::KeyLeft) || keys[SDL_SCANCODE_LEFT]);
                float ay = float((b & ntr::KeyDown) || keys[SDL_SCANCODE_DOWN]) - float((b & ntr::KeyUp) || keys[SDL_SCANCODE_UP]);
                float grow = float((b & ntr::KeyR) || keys[SDL_SCANCODE_EQUALS] || keys[SDL_SCANCODE_KP_PLUS]) -
                             float((b & ntr::KeyL) || keys[SDL_SCANCODE_MINUS] || keys[SDL_SCANCODE_KP_MINUS]);
                for (SDL_Gamepad* p : pads) {
                    const auto axis = [&](SDL_GamepadAxis a) {
                        const float v = float(SDL_GetGamepadAxis(p, a)) / 32767.0f;
                        return std::fabs(v) > 0.2f ? v : 0.0f;
                    };
                    ax += axis(SDL_GAMEPAD_AXIS_LEFTX), ay += axis(SDL_GAMEPAD_AXIS_LEFTY);
                    grow += axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) - axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) - axis(SDL_GAMEPAD_AXIS_RIGHTY);
                }
                settings.map_place = ntr::minimap::nudged(settings.map_place, std::clamp(ax, -1.0f, 1.0f),
                                                          std::clamp(ay, -1.0f, 1.0f), std::clamp(grow, -1.0f, 1.0f), dt,
                                                          W, H, map_aspect);
            }
            ntr::Rect r;
            if (map_on) r = ntr::minimap::rect(settings.map_place, W, H, map_aspect);
            ntr::pad::map_x = int(std::lround(r.x)), ntr::pad::map_y = int(std::lround(r.y));
            ntr::pad::map_w = int(std::lround(r.w)), ntr::pad::map_h = int(std::lround(r.h));
            map_hit = r;
            map_hit.y += float(ntr::pad::map_dy.load());  // (drawn higher: a text box under it)
            if (!map_on || ntr::pad::map_hidden.load()) map_hit = ntr::Rect{};  // (a cutscene: not drawn, not there)
            // (an item aimed: a press there is the aim's, as in Single - the screens changed places under it)
            if (shared.aim_active.load() && !map_edit) map_hit = ntr::Rect{};
            const bool over = !menu.open && SDL_GetMouseFocus() == window && map_hit.contains(px, py);
            ntr::pad::map_hot = map_edit ? 2 : (map_capture || map_fingers.active() || over) ? 1 : 0;
        }
#endif

#ifndef __ANDROID__
        if (single_map_capture) {  // the mouse on the Single minimap, as the other minimap's above
            float px = 0, py = 0;
            const bool left = (SDL_GetMouseState(&px, &py) & SDL_BUTTON_LMASK) != 0;
            if (menu_open || !shared.single_now.load()) {
                single_map.cancel(settings.single_map_place);
                single_map_capture = false;
                publish(false);
            } else if (left) {
                if (single_map.mouse_move(px * density, py * density, settings.single_map_place, float(win_pw),
                                          float(win_ph), ntr::kSingleMapAspect) == ntr::MapAction::Changed)
                    publish(false);
            } else {
                single_map_capture = false;
                single_map_done(single_map.mouse_up(settings.single_map_place));
            }
        }
#endif
        // The stylus: the mouse's left button or the finger, where the touch screen is shown. (Not a press that began
        // on the minimap: that one is the minimap's. With the item-aware aiming on, the mouse is the item's aim and its
        // buttons the item's - published below - and a finger is still the stylus.)
        float mx = 0, my = 0;
        const SDL_MouseButtonFlags mouse_buttons = SDL_GetMouseState(&mx, &my);
        const bool mouse_here = !menu_open && !map_capture && !single_map_capture && SDL_GetMouseFocus() == window;
        bool down = mouse_here && (mouse_buttons & SDL_BUTTON_LMASK) && !shared.aim_active.load();
        mx *= density, my *= density;  // (window coordinates to pixels)
        const float hover_x = mx, hover_y = my;
        {
            const bool pressed_now = (mouse_buttons & SDL_BUTTON_LMASK) || finger_down;
            if (menu_open) press_from_menu = press_from_menu || pressed_now;
            if (!pressed_now) press_from_menu = false;
        }
        if (press_from_menu) down = false;
        if (finger_down && !menu_open && !press_from_menu && !map_capture && !zones_on)
            down = true, mx = finger_x, my = finger_y;
        const int wide_extra = settings.wide || shared.single_now.load() ? shared.wide_extra.load() : 0, wide_layer = shared.wide_layer.load();
        const float bend = shared.touch_bend.load();  // (a touch is on what the bent picture shows: screen_bend.hpp)
        ntr::Views views;
        ntr::Rect touch_rect;  // the touch screen where the stylus is on it
        bool on_touch = false;
        const bool flute_single = !ntr::second::active() && shared.flute_active.load() &&
                                  (ntr::pad::flute_single.load() != 0) && settings.layout != Layout::Both &&
                                  wide_layer != 2;
        // (Single: the layout, or a boss fight's one camera in another layout, as the game thread laid the frame out)
        const bool dual_active = ntr::second::active();
        const bool dual_boss_now = dual_active && shared.dual_boss_active.load();
        const bool single_now = shared.single_now.load() && (!dual_active || dual_boss_now);
        if (dual_active) {  // (two displays: as the game thread laid them out)
            int sw = 0, sh = 0;
            ntr::second::size(sw, sh);
            const int sl_want = ntr::dual_second_layer(ntr::second::layer(), dual_boss_now);
            const ntr::DualViews d = ntr::compute_views_dual(float(win_pw), float(win_ph), float(sw), float(sh),
                                                           sl_want, settings.stretch, wide_extra, wide_layer);
            views = dual_boss_now
                        ? ntr::compute_single_views(float(win_pw), float(win_ph), ntr::SingleScene::Stitched,
                                                    wide_extra, wide_layer, false, false, false, settings.stretch).views
                        : d.views;
            float sx = 0, sy = 0;  // a finger on the second display, when it shows the touch screen (the AYN Thor)
            if (d.second_layer == 1 && !menu_open && ntr::second::finger(sx, sy) && d.second.w > 0 && d.second.contains(sx, sy))
                on_touch = true, touch_rect = d.second, mx = sx, my = sy;
        } else if (flute_single) {
            views = ntr::compute_flute_views(float(win_pw), float(win_ph), settings.stretch, wide_extra, wide_layer);
        } else if (single_now) {  // (the scene the game thread laid the frame out as)
            views = ntr::compute_single_views(float(win_pw), float(win_ph), ntr::SingleScene(shared.single_scene.load()),
                                              wide_extra, wide_layer, true, false, false, settings.stretch).views;
        } else {
            const Layout shown = settings.layout == Layout::Top && shared.pointer_shown ? Layout::Bottom : settings.layout;
            views = shown == Layout::Auto
                        ? ntr::auto_views(float(win_pw), float(win_ph), shared.auto_view(), settings.stretch, wide_extra, wide_layer)
                        : ntr::compute_views(float(win_pw), float(win_ph), shown, settings.stretch, wide_extra, wide_layer);
        }
#ifndef __ANDROID__
        // Recenter mouse: back to the middle of the touch screen's picture (else the window's), from outside the window
        // too. Not with a mouse button held: the jump would be a stroke of the stylus or a turn of the camera.
        if (std::exchange(center_mouse, false) && !menu_open && !mouse_buttons && SDL_GetKeyboardFocus() == window && density > 0) {
            const ntr::MousePoint c = ntr::mouse_middle(views.bottom_shown, views.bottom.x, views.bottom.y, views.bottom.w,
                                                        views.bottom.h, float(win_pw), float(win_ph));
            SDL_WarpMouseInWindow(window, c.x / density, c.y / density);
        }
#endif
        std::array<ntr::HudMove, 32> hud{};
        int hud_count = 0;
        if (ntr::touch_hud_moved(wide_layer, wide_extra,
                                 single_now && ntr::SingleScene(shared.single_scene.load()) == ntr::SingleScene::OneCamera)) {
            std::lock_guard<std::mutex> lock(shared.hud_mutex);
            hud = shared.hud;
            hud_count = shared.hud_count;
        }
        // The vehicle's touch zones (touch_zones.hpp): while the game is in a vehicle, with the touch screen shown in
        // the window, and touch in use (Controls not set to Controller). Their stylus ("Classic stylus") is the stylus.
        {
            const int vmode = ntr::pad::vehicle_mode.load(), vflags = ntr::pad::vehicle_flags.load();
            // (no touch picture - Top, Single peek -: not in use, so the phone's own pad shows there)
            const bool want = (vflags & 1) && touch_seen && settings.pad_mode != 1 && !menu_open &&
                              !ntr::second::active() && !flute_single &&
                              (vmode == int(ntr::VehicleMode::Train) || vmode == int(ntr::VehicleMode::Map)) &&
                              views.bottom_shown && views.bottom.w > 0;
            if (want != zones_on || vmode != zones_mode) zones.clear();
            zones_mode = vmode;
            zones_on = want;
            // (the adventure menu up: the fingers are its own, their lifting too, so none stays down here - left on the
            // Menu button, it would drag the next gesture's pen there: the train's lever down to reverse)
            if (shared.adventure_open.load()) zones.lift();
            ntr::TouchOutput out;
            ntr::VehicleTouchLink::TapDs tap_ds{};
            if (zones_on) {
                ntr::VehicleOverlay o;
                o.scale = float(ntr::pad::vehicle_scale.load()) / 100.0f;
                o.opacity = float(ntr::pad::vehicle_opacity.load()) / 100.0f;
                o.classic_stylus = (vflags & 2) != 0;
                o.throttle_left = (vflags & 4) != 0;
                zones.set_layout(ntr::vehicle_layout(ntr::VehicleMode(vmode), float(win_pw), float(win_ph),
                                                     views.bottom_shown ? views.bottom : ntr::Rect{}, o));
                out = zones.take();
                for (int i = 0; i < out.taps; i++) {
                    float px = out.tap_points[size_t(i)].first, py = out.tap_points[size_t(i)].second;
                    ntr::bend_point(views.bottom, bend, px, py);
                    ntr::to_ds(views.bottom, wide_layer != 0 ? wide_extra : 0, px, py, tap_ds[size_t(i)].first, tap_ds[size_t(i)].second,
                               hud.data(), hud_count);
                }
                if (out.stylus && !menu_open) down = true, mx = out.stylus_x, my = out.stylus_y;
                finger_down = false;  // (the old stylus finger: the zones' now)
            }
            shared.vtouch.publish(zones_on, zones, out, tap_ds);
            ntr::pad::vehicle_zones_on.store(zones_on);
        }
        {  // (the mouse for the item-aware aiming: where it is over the touch screen, a button down or not; any window
            // shape, layout or widescreen width - the margins included, for the direction)
            // (one view over both screens, joined: over the top one too, as a point above the touch screen)
            const bool joined = single_now && wide_layer == 2 && views.top_shown &&
                                ntr::SingleScene(shared.single_scene.load()) == ntr::SingleScene::Stitched;
            float ax = 0, ay = 0;
            // An item or the cannon aimed: beside the picture is its nearest edge, but for what is drawn over the bars (a
            // hint, a HUD piece), which keeps its own clicks. So does the other screen for the cannon; an item is aimed
            // over it too: the map there takes no clicks meanwhile, and the aim stopped dead on it.
            bool bars = (shared.aim_active.load() || shared.cannon_active.load()) && !hint_press &&
                        (shared.aim_active.load() || !(views.top_shown && views.top.contains(hover_x, hover_y)));
            if (bars && single_now) {
                int x = 0, y = 0;
                std::lock_guard<std::mutex> lock(shared.hint_mutex);
                bars = shared.hint_hits.at(hover_x, hover_y) == ntr::HintAction::None &&
                       !shared.single_moved.to_ds(hover_x, hover_y, x, y) && !shared.single_hud.to_ds(hover_x, hover_y, x, y);
            }
            float px = hover_x, py = hover_y;
            const bool over = mouse_here && !flute_single && views.bottom_shown && ntr::aim_at(views.bottom, joined ? &views.top : nullptr, bars, px, py);
            if (over) {
                ntr::bend_point(views.bottom, bend, px, py);
                ntr::to_ds_aim(views.bottom, wide_layer != 0 ? wide_extra : 0, px, py, ax, ay);
            }
            shared.aim_mouse_x = int(std::lround(ax * 16.0f)), shared.aim_mouse_y = int(std::lround(ay * 16.0f));
            shared.aim_mouse_valid = over;
            shared.aim_mouse_l = mouse_here && !press_from_menu && (mouse_buttons & SDL_BUTTON_LMASK);
            shared.aim_mouse_r = mouse_here && (mouse_buttons & SDL_BUTTON_RMASK);
            // The keyboard's own direction keys (as the player mapped them) aim an item too, unless the mouse does.
            static ntr::KeyAim key_aim;
            static float last_mx = mx, last_my = my;
            const uint32_t kb = menu_open ? 0u : keyboard_buttons(settings.buttons);
            const auto way = [kb](uint32_t less, uint32_t more) { return ((kb & more) ? 1 : 0) - ((kb & less) ? 1 : 0); };
            const bool mouse_used = mouse_here && ntr::KeyAim::mouse_aims(mouse_buttons, std::hypot(mx - last_mx, my - last_my));
            last_mx = mx, last_my = my;
            shared.aim_key_a = (kb & ntr::KeyA) != 0;
            key_aim.step(shared.aim_active.load() || shared.rabbit_field.load(), way(ntr::KeyLeft, ntr::KeyRight), way(ntr::KeyUp, ntr::KeyDown), mouse_used,
                         SDL_GetTicks());
            shared.aim_key_x = key_aim.x(), shared.aim_key_y = key_aim.y();
        }
        {  // (on a vehicle: the cannon's, but for a press that begins on the game's own controls, a hint or a HUD piece
            // drawn elsewhere, or the small screen, which is the stylus's until let go - cannon_aim.hpp)
            const bool over = shared.aim_mouse_valid.load();
            const float ax = float(shared.aim_mouse_x.load()) / 16.0f, ay = float(shared.aim_mouse_y.load()) / 16.0f;
            const int up = shared.cannon_controls.load();
            // (the map peek open: a press closes it and is not a shot, held on after it neither)
            const bool peek_open = single_now && ntr::SingleScene(shared.single_scene.load()) == ntr::SingleScene::Peek;
            bool control = hint_press || peek_open || ntr::control_shown_at(int(std::floor(ax)), int(ay), hud.data(), hud_count, [up](int x, int y) {
                return st::train::control_at(x, y, (up & 1) != 0, (up & 2) != 0);
            });
            if (single_now && !control) {
                int x = 0, y = 0;
                std::lock_guard<std::mutex> lock(shared.hint_mutex);
                control = shared.hint_hits.at(hover_x, hover_y) != ntr::HintAction::None ||
                          shared.single_moved.to_ds(hover_x, hover_y, x, y) || shared.single_hud.to_ds(hover_x, hover_y, x, y);
            }
            cannon_mouse.update(shared.aim_mouse_l.load(), shared.cannon_active.load(), over, control);
            if (cannon_mouse.fires() && mx == hover_x && my == hover_y) down = false;  // (a finger is still the stylus)
            shared.cannon_mouse_valid = cannon_mouse.aims();
            shared.cannon_mouse_l = cannon_mouse.fires();
        }
        // The Single layout's key hints (single_draw.hpp): a press that begins on one is the hint's (the mouse or a
        // finger, PC and phone alike), not the touch screen's; in the map peek a press anywhere closes it.
        if (single_now && !menu_open && down && !hint_was_down) {
            ntr::HintAction a;
            {
                std::lock_guard<std::mutex> lock(shared.hint_mutex);
                a = shared.hint_hits.at(mx, my);
            }
            const bool peek = ntr::SingleScene(shared.single_scene.load()) == ntr::SingleScene::Peek;
            if (a == ntr::HintAction::Map || (peek && a == ntr::HintAction::None)) {
                shared.single_peek = !peek && !shared.single_peek.load();
                hint_press = true;
            } else if (a == ntr::HintAction::Hide) {
                settings.minimap = !settings.minimap;
                ntr::pad::minimap_told = settings.minimap ? 1 : 0;  // (the phone's own switch follows)
                std::fprintf(stderr, "state: minimap %s\n", settings.minimap ? "on" : "off");
                save_settings(settings_path, settings);
                publish(false);
                hint_press = true;
            }
        }
        hint_was_down = down;
        if (!down) hint_press = false;
        if (hint_press) down = false;
        if (!down || !views.bottom_shown) touch_latched = false;
        // (the menu board's corner buttons, drawn away from the touch screen: a press there is on their place on it)
        bool moved_touch = false;
        int moved_x = 0, moved_y = 0;
        if (single_now && !menu_open && !on_touch && down && !touch_latched) {
            std::lock_guard<std::mutex> lock(shared.hint_mutex);
            moved_touch = shared.single_moved.to_ds(mx, my, moved_x, moved_y) ||
                          shared.single_hud.to_ds(mx, my, moved_x, moved_y);  // (the one-camera scene's HUD)
        }
        if (moved_touch) down = false;
        const ntr::Rect* touch_view = ntr::touch_screen(views);
        // (a mini-game's two screens as one picture: the upper one is pressed too, st_warp.hpp joined_touch)
        const bool joined_touch = touch_view && single_now && wide_layer == 2 && views.top_shown &&
                                  st::warp::joined_minigame(st::warp::current_course()) &&
                                  ntr::SingleScene(shared.single_scene.load()) == ntr::SingleScene::Stitched;
        const ntr::Rect joined_view = joined_touch ? ntr::Rect{touch_view->x, touch_view->y - touch_view->h, touch_view->w, touch_view->h * 2}
                                                   : ntr::Rect{};
        if (!on_touch && stylus.update(down, joined_touch ? &joined_view : touch_view, mx, my))
            on_touch = touch_latched = true, touch_rect = *touch_view;
#ifndef __ANDROID__
        {
            const ntr::PointRect want = ntr::mouse_frame(
                ntr::mouse_mode(ntr::MouseFrame(settings.mouse), false), views, density,
                !menu_open && !map_capture && SDL_GetMouseFocus() == window && !shared.aim_active.load() &&
                    !shared.cannon_active.load(),
                stylus.dragging());
            if (want != last_mouse_rect) {
                last_mouse_rect = want;
                const SDL_Rect r{want.x, want.y, want.w, want.h};
                SDL_SetWindowMouseRect(window, want.w > 0 ? &r : nullptr);
            }
        }
        {  // (the Mouse cursor setting)
            const bool focused = SDL_GetKeyboardFocus() == window && SDL_GetMouseFocus() == window;
            ntr::MouseCursor::Input ci;
            ci.hide = settings.mouse_cursor == 1, ci.playing = focused && !menu_open && shared.started.load() == 1 && !shared.adventure_open.load();
            ci.not_needed = shared.cursor_not_needed.load(), ci.said_ms = shared.cursor_ms.load(), ci.now_ms = SDL_GetTicks();
            ci.press = (mouse_buttons & (SDL_BUTTON_LMASK | (shared.zelda_mouse.load() ? SDL_BUTTON_RMASK : 0u))) != 0;
            ci.aiming = shared.aim_active.load() || shared.cannon_active.load();
            if (const bool was = mouse_cursor.hidden(); mouse_cursor.step(ci) != was) {
                if (was) SDL_ShowCursor();
                else SDL_HideCursor();
            }
        }
#endif
        bool touching = false;
        if (on_touch) {
            touching = true;
            int tx = 0, ty = 0;
            ntr::bend_point(touch_rect, bend, mx, my);  // (CRT Plus: the point seen there)
            if (flute_single)
                ntr::to_ds_crop(touch_rect, wide_layer != 0 ? wide_extra : 0, mx, my, ntr::kFluteCropY, kH - 1, tx, ty,
                                hud.data(), hud_count);
            else if (joined_touch && my < touch_rect.y) {
                float dx = 0, dy = 0;
                ntr::to_ds_aim(touch_rect, wide_layer != 0 ? wide_extra : 0, mx, my, dx, dy);
                st::warp::joined_touch(dx, dy, float(shared.link_x.load()), float(shared.link_y.load()));
                tx = std::clamp(int(dx), 0, 255), ty = std::clamp(int(dy), 0, 191);
            } else
                ntr::to_ds(touch_rect, wide_layer != 0 ? wide_extra : 0, mx, my, tx, ty, hud.data(), hud_count);
            shared.touch_x = tx;
            shared.touch_y = ty;
        }
        if (menu_open || shared.adventure_usable.load()) menu_tap = 0;  // (a Start's tap still to come when the menu opened is not saved for its close)
        if (moved_touch) {
            touching = true;
            shared.touch_x = moved_x;
            shared.touch_y = moved_y;
        }
        if (menu_tap > 0 && !menu_open) {  // a gamepad's Start: the stylus on the game's Menu button for a moment
            menu_tap--;
            touching = true;
            const ntr::TouchPoint button = st::menus::menu_button(shared.left_handed.load());  // (on the hand's side)
            shared.touch_x = button.x;
            shared.touch_y = button.y;
        }
        shared.touching = touching;

#ifdef __ANDROID__
        if (!renderer) {  // (the game thread draws)
            SDL_Delay(4);  // (this loop only reads input: four looks a DS frame; each asks SDL for every pad's buttons)
        } else {
        // The fallback: draw the newest frame (vsync paces this loop to the display).
        bool fresh = false;
        {
            std::lock_guard<std::mutex> lock(shared.frame_mutex);
            if (shared.frame_new) {
                pixels = shared.frame;
                shared.frame_new = false;
                fresh = true;
            }
        }
        if (fresh) SDL_UpdateTexture(texture, nullptr, pixels.data(), kW * int(sizeof(uint32_t)));
        SDL_SetTextureScaleMode(texture, settings.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        const SDL_FRect top{0, 0, float(kW), float(kH)};
        const SDL_FRect bottom{0, float(kH + (flute_single ? ntr::kFluteCropY : 0)), float(kW),
                               float(kH - (flute_single ? ntr::kFluteCropY : 0))};
        const SDL_FRect top_at{views.top.x, views.top.y, views.top.w, views.top.h};
        const SDL_FRect bottom_at{views.bottom.x, views.bottom.y, views.bottom.w, views.bottom.h};
        if (views.top_shown) SDL_RenderTexture(renderer, texture, &top, &top_at);
        if (views.bottom_shown) SDL_RenderTexture(renderer, texture, &bottom, &bottom_at);
        // Frames per second: the game's frames that reached the screen, counted over a second.
        if (fresh) fps_frames++;
        if (const uint64_t now = SDL_GetTicks(); now - fps_since >= 1000) {
            ntr::pad::game_fps10 = int(fps_frames * 10000 / (now - fps_since));
            fps_frames = 0;
            fps_since = now;
        }
        if (ntr::pad::fps.load()) {
            char text[16];
            std::snprintf(text, sizeof text, "%d.%d", ntr::pad::game_fps10.load() / 10, ntr::pad::game_fps10.load() % 10);
            const float k = std::max(1.0f, float(win_ph) / 360.0f);  // (8x8 text, scaled to the screen)
            SDL_SetRenderScale(renderer, k, k);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 160);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            const SDL_FRect box{2, 2, 8.0f * float(std::strlen(text)) + 4, 12};
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderDebugText(renderer, 4, 4, text);
            SDL_SetRenderScale(renderer, 1, 1);
        }
        if (const std::string note = shared.current_note(); !note.empty()) {  // "Saved to slot 3"
            const float k = std::max(1.0f, float(win_ph) / 360.0f);
            const float tw = 8.0f * float(note.size()), lw = float(win_pw) / k, lh = float(win_ph) / k;
            SDL_SetRenderScale(renderer, k, k);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 74, 44, 28, 240);
            const SDL_FRect box{(lw - tw) / 2 - 6, lh - 26, tw + 12, 16};
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 222, 170, 76, 255);
            SDL_RenderRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderDebugText(renderer, (lw - tw) / 2, lh - 22, note.c_str());
            SDL_SetRenderScale(renderer, 1, 1);
        }
        {  // the train controls too: hit-tested zones are never invisible in the fallback
            ntr::VehicleDraw d;
            if (shared.vtouch.drawn(d)) {
                ntr::VehicleHud hud;
                hud.valid = ntr::pad::vehicle_mode.load() == int(ntr::VehicleMode::Train);
                hud.gear = shared.train_hud_gear.load(), hud.target_gear = shared.train_hud_target.load();
                hud.queued_switch = shared.train_hud_queued.load(), hud.reverse_armed = shared.train_hud_armed.load();
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                auto colour = [&](uint32_t argb) {
                    SDL_SetRenderDrawColor(renderer, Uint8(argb >> 16), Uint8(argb >> 8), Uint8(argb), Uint8(argb >> 24));
                };
                // Plainer here (SDL's renderer has no rounded corners and only its debug letters), but the
                // same rectangles, colours and words, all inside the control that is hit.
                auto box = [&](const ntr::Rect& r, uint32_t argb) {
                    colour(argb);
                    const SDL_FRect b{r.x, r.y, r.w, r.h};
                    SDL_RenderFillRect(renderer, &b);
                };
                ntr::draw_vehicle_layout(
                    d, hud,
                    {box,
                     [&](const ntr::Rect& r, float, uint32_t argb, float border) {
                         if (border <= 0) return box(r, argb);
                         colour(argb);
                         for (int i = 0; i < std::max(1, int(std::lround(border))); i++) {
                             const SDL_FRect b{r.x + float(i), r.y + float(i), r.w - 2.0f * float(i),
                                               r.h - 2.0f * float(i)};
                             if (b.w > 0 && b.h > 0) SDL_RenderRect(renderer, &b);
                         }
                     },
                     [&](const ntr::Rect& r, float px, const std::string& t, uint32_t argb) {
                         colour(argb);
                         float size = px * 0.8f;  // the debug letters are as wide as they are tall
                         if (!t.empty()) size = std::min(size, r.w * 0.84f / float(t.size()));
                         const float k = std::max(0.25f, size / 8.0f);
                         SDL_SetRenderScale(renderer, k, k);
                         SDL_RenderDebugText(renderer, (r.x + (r.w - size * float(t.size())) / 2) / k,
                                             (r.y + (r.h - size) / 2) / k, t.c_str());
                         SDL_SetRenderScale(renderer, 1, 1);
                     }});
            }
        }
        SDL_RenderPresent(renderer);
        if (!fresh) SDL_Delay(1);
        }
#else
        (void)fps_since, (void)fps_frames;
        SDL_Delay(2);  // (the game thread draws; this loop only reads input)
#endif

        if (SDL_GetTicks() - last_flush > 2000) {
            flush_save();
            last_flush = SDL_GetTicks();
        }
        if (shared.quit_asked.exchange(false)) request_quit();  // (the Adventure menu's Quit)
        if (quit_deadline && (shared.resume_done.load() || SDL_GetTicks() > quit_deadline)) shared.quit = true;
    }

    shared.quit = true;
    SDL_WaitThread(thread, nullptr);
#ifdef __ANDROID__
    if (lifecycle_watch_registered) SDL_RemoveEventWatch(watch_android_lifecycle, &shared);
#endif
    flush_save();
    if (migration.slot) {  // (the other ROM's game, built for this; the ROM itself stays in rom\previous\)
        std::error_code mec;
        fs::remove_all(data_dir / "migrate", mec);
#ifndef __ANDROID__
        if (!testing)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, kTitle,
                                     "Migration finished. If you saved in the game, start it again and load your "
                                     "file from the title screen (Start game, not Continue).", window);
#endif
    }
    if (shared.started == -1) error_box(shared.start_error, window);
    if (!testing) save_settings(settings_path, settings);
    ntr::perf::flush();
    const int rc = shared.started == -1 ? 1 : shared.exit_code;
    if (rc != 0 && ntr::last_fatal()[0]) error_box(std::string("The game stopped: ") + ntr::last_fatal(), window);
    for (SDL_Gamepad* p : pads) SDL_CloseGamepad(p);
    audio.close();
#ifdef __ANDROID__
    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
#endif
    SDL_DestroyWindow(window);
    shared.boss_rush.store(nullptr, std::memory_order_release);
    shared.boss_rush_ui.store(nullptr, std::memory_order_release);
    shared.boss_rush_adapter.store(nullptr, std::memory_order_release);
#ifdef __ANDROID__
#endif
    boss_rush.abort();
    SDL_Quit();
    return rc;
}
