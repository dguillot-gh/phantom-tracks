// The Legend of Zelda: Phantom Hourglass -- native recomp, the program (PC and Android).
//
// One window showing one DS screen at a time (the touch screen by default), scaled to fit at the DS's aspect ratio
// (black bars, never cropped). The mouse or a finger is the stylus. Microphone: hold M (or click the right stick) for
// generated noise, or N / BLOW for the bundled blow sample. Lid: tap C to close and open the DS (hold it to keep it shut). F1 or Esc opens the menu (PC);
// the Android app has its own (PhMenu).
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
//   PhantomHourglass.exe <rom.nds> [--save-file F] [--data-dir D] [--input-script S] [--exit-after-frames N]
//                        [--fullscreen] [--stretch 0|1] [--unpaced] [--module M] [--read-only-save] [--renderer software|gpu|compute]
//                        [--scale 2|4|6|8] [--continue] [--wide] [--wide21] [--wide1610] [--textures off|smooth|xbr2|xbr3|xbr4|hq2|hq3|hq4]
//                        [--fixes 0-3] [--language auto|en|fr|de|it|es] [--hd-text] [--setup] [--no-launcher]
//                        [--pad-mode auto|controller|touch] [--virtual-stylus off|fallback|always] [--interpolate] [--frame-rate off|60|120|144|165|240] [--fps-probe] [--gx-probe] [--gx-check] [--gx-dump-at-frame N]
//                        [--dev] [--load-state FILE] [--warp COURSE [MAP [ENTRANCE]]] [--join-screens] [--goron-direct]
// --dev (or dev=1 in settings.ini): the developer-only test state library on the menu's Dev category ("Jump to": the
// *.state files in the data folder's teststates/, each labelled by a .txt beside it or its file name). Never shown
// otherwise. --load-state FILE: loads that state as the game starts (a path, or a name in teststates/), for scripted
// tests; it needs no --dev. --warp COURSE [MAP [ENTRANCE]]: arms the developer warp (course id or internal name from
// zeldaret/ph docs/courses.md, e.g. 28 or dngn_flame): the first exit Link takes leads there (ph_warp.hpp); no --dev
// needed. The Dev category's "Warp to" rows do the same (with --dev). The Dev category's rows and the debug overlay are
// the engine's, shared with Spirit Tracks (dev_menu.hpp); this game's side is ph_dev.cpp.
// --join-screens (a test, off by default; join_screens=1 in settings.ini): two-screen 3D shown joined (ffcc_join_screens).
// --virtual-stylus: the Virtual stylus setting for this run (input_mode.hpp).
// --pad-mode: the Controls setting for this run (a scripted test starts from the defaults, Auto, which uses Button
// actions' pointer only while a controller is connected; controller: the script's D-pad and A drive the pointer).
// --interpolate: the 3D at 60 fps, blended between the game's 30 Hz scenes (runtime/src/gx_stream.cpp). The probes
// (testing, docs/TESTING.md) log how often a new 3D scene comes, how well consecutive scenes match and how many were
// interpolated or cut (--gx-probe), whether replaying a scene gives the real polygon list (--gx-check, which turns
// interpolation off), and write one scene's commands to gx_scene.txt (game data: keep it local).
// PC release builds (PH_PC_SETUP) open the launcher first (pc_launcher.cpp), unless a test, --continue or --no-launcher.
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
#include <thread>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "cpu_info.hpp"
#include "achievements.hpp"
#include "autosave.hpp"
#include "dev_menu.hpp"
#include "hold_back.hpp"
#include "boss_rush_host.hpp"
#include "boss_rush_ui.hpp"
#include "ph_boss_rush.hpp"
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
#include "cameras.hpp"
#include "single_layers.hpp"
#include "focus_ring.hpp"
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
#include "touch_turns.hpp"
#include "game_audio.hpp"
#include "perf_log.hpp"
#include "sound_queue.hpp"
#include "ph_fast_travel.hpp"
#include "ph_stick.hpp"
#include "fast_cores.hpp"
#include "perf_hint.hpp"
#include "second_display.hpp"
#ifdef PH_PC_CLANG
#include "build_folder.hpp"
#include "pc_optimizer.hpp"
#endif
// The PC data folder's name (%APPDATA%\PH-Recomp\<name>): test builds get their own (-DPH_DATA_NAME=...).
#ifndef PH_DATA_NAME
#define PH_DATA_NAME "PhantomHourglass"
#endif
#include "ph_hooks.hpp"
#include "ph_fog.hpp"
#include "ph_freecam.hpp"
#include "ph_mapobj.hpp"
#include "ph_prompt.hpp"
#include "ntr/clock_date.hpp"
#include "ph_clock.hpp"
#include "ph_chart_rub.hpp"
#include "ph_crest.hpp"
#include "ph_temple.hpp"
#include "ph_temple_map.hpp"
#include "ph_torch_map.hpp"
#include "ph_warp.hpp"
#include "../../../engine/remaster/realtime_light.hpp"  // (the Android menu's warp rows)
#include "ph_text.hpp"
#include "ph_dialogue.hpp"
#include "continue_capture.hpp"
#include "opening_video.hpp"
#include "png.hpp"
#include "gl_present.hpp"
#include "button_map.hpp"
#include "ph_boat_hints.hpp"
#include "vehicle_binds.hpp"
#include "vehicle_hints_draw.hpp"
#include "vsync.hpp"
#include "panel_clock.hpp"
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
#include "ph_shop.hpp"
#include "ph_sounds.hpp"
#include "menu_select.hpp"
#include "overlay_tap.hpp"
#include "ph_menus.hpp"
#include "ph_adventure.hpp"
#include "ph_adventure_draw.hpp"
#include "ph_pause.hpp"
#include "settings_file.hpp"
#include "vehicle_input.hpp"
#include "ph_actions.hpp"
#include "ph_chu_drive.hpp"
#include "ph_chu_map.hpp"
#include "item_aim.hpp"
#include "item_targets.hpp"
#include "one_button.hpp"
#include "text_speed.hpp"
#include "ph_aim.hpp"
#include "ph_boat.hpp"
#include "ph_minigames.hpp"
#include "ph_sailing.hpp"
#include "ph_sea_chart.hpp"
#include "ph_sea_calls.hpp"
#include "ph_assist.hpp"
#include "ph_lock.hpp"
#include "ph_pad_hooks.hpp"
#include "gongoron_ph.hpp"
#include "rom_art.hpp"
#include "link_costume.hpp"
#include "ph_rub.hpp"
#include "ph_sphere.hpp"
#include "background.hpp"
#include "trophy_icons.hpp"  // (on Android too: the unlock banner reads the icons the launcher imported)
#ifndef __ANDROID__
#include "background.hpp"
#include "bug_report.hpp"
#include "menu.hpp"
#include "minimap_draw.hpp"
#ifdef PH_PC_SETUP
#include <thread>

#include "embedded_toolchain.hpp"
#include "game_builder.hpp"
#include "pc_launcher.hpp"
#include "pc_launcher_art.hpp"
#include "rom_note.hpp"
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

namespace {

#ifndef __ANDROID__
// The trophy icons' download (trophy_icons.hpp; the Trophies tab): its progress, a count that goes up each time new
// icons are saved (the game thread reads them again), and whether a key is saved. The key itself is kept in its own
// file in the data folder (not settings.ini, which bug reports include).
constexpr int kRaGame = 14323;  // (the RetroAchievements set the trophies follow)
ntr::TrophyDownload g_trophy_dl;
std::atomic<int> g_trophy_icons_gen{0};
std::atomic<bool> g_trophy_key{false};
#endif

#ifdef PH_BUILD_LABEL
constexpr char kTitle[] = "The Legend of Zelda: Phantom Hourglass - " PH_BUILD_LABEL;
#else
constexpr char kTitle[] = "The Legend of Zelda: Phantom Hourglass";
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
// Phantom Hourglass's Menu button on the touch screen (DS pixels, the HUD's bottom band, at the left): a gamepad's
// Start taps it, since the game opens its menu only by touch (issue #24).
constexpr int kMenuButtonX = 20, kMenuButtonY = 182;
constexpr float kMenuButtonW = 56, kMenuButtonH = 28;  // (its size in the touch screen's bottom-left corner, in DS pixels)
constexpr int kBossRushSlot = 95;  // (while Boss Rush keeps its run's start point, or goes back to it: in memory, no file)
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
            // Pick the first preferred locale carried by this release: AZEE (USA) has EN/FR/ES; AZEP (Europe) adds DE/IT.
            if (code == kLangEn || code == kLangFr || code == kLangEs || (europe && (code == kLangDe || code == kLangIt)))
                picked = code;
        }
        SDL_free(locales);
        if (picked >= 0) return uint8_t(picked);
    }
    return uint8_t(kLangEn);
}

// melonDS (engine/third_party/CMakeLists.txt): two-screen 3D shown joined (a projection offset clamp; Spirit Tracks')
extern "C" int ffcc_join_screens;
#include "ntr/seam_camera.h"  // (the seam camera: ffcc_seam_k, _s, _cy, read by melonDS)
#include "ntr/seam_union.h"   // (the union: ffcc_seam_union, ffcc_union_bad)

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
    int link_clothes = 0; // Link's multiplayer costume (GPU/Compute): 0 Original, 1 Red, 2 Blue
    int fixes = 0;        // 3D fixes, bits: 1 fewer seams (GPU renderer's better polygons), 2 stable textures (no warp)
    int language = kLangAuto;  // DS firmware language: -1 auto (system locale), 0-5 explicit DS code
    int clock = -1;            // DS clock (Runtime::set_clock): -1 Real (local time), 0-23 at that hour
    int clock_days = 0;        // that many days after today (with an hour only)
    bool clock_moved = false;  // days were ever chosen: the game's dates may be ahead of the real one (kept)
    int autosave = ntr::kAutosaveDefault;  // minutes of play between autosaves (autosave.hpp; 0: off)
    int autosave_card = 0;     // States: the autosave chosen in the menu (1-3), not a slot to save to (not kept)
    bool menu_pause = true;    // the game waits while the menu is open (Pause in this menu)
    int mouse_cursor = 0;      // the system's cursor over the game (mouse_cursor.hpp): 0 shown, 1 hidden while playing
    int mouse = 0;             // where the mouse may go during play (MouseFrame): 0 free, 1 drag, 2 always
    bool hd_text = false; // HD text and menus: the dialogue in a vector font; with OpenGL, hearts, icons and menus as our own drawings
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
    int master_volume = 100;   // host master audio volume percent (0..100)
    int music_volume = 100, sfx_volume = 100, beep_volume = 100;  // the same for the songs, the effects, the low health beep
    bool mute_background = false;  // no sound while another program has the keyboard (PC)
    pt::remaster::audio::AudioRemasterConfig audio;  // enhanced audio (audio_* keys; default off)
    int sail_speed = 0;   // PH enhancement: Sailing speed (0 Normal, 1 1.5x, 2 2x)
    bool sea_cam_invert = false;  // PH enhancement: invert sea camera rotation
    bool fishing_assist = false;  // A held plays the hooked fish (ph_minigames.hpp)
    bool auto_hourglass = false;  // the Phantom Sphere's drawing, by itself (ph_sphere.hpp)
    bool auto_puzzles = ntr::kAutoPuzzlesDefault;  // Auto Puzzle Solve (setting_defaults.hpp)
    bool goron_direct = false;    // Gongoron on buttons: LT or R swaps, B rolls at an enemy (gongoron_ph.hpp)
    bool free_sailing = true;     // PH enhancement: free sailing (ph_sailing.hpp)
    bool sailing_calls = false;   // Linebeck's sailing calls with it on (ph_sea_calls.hpp)
    bool free_cam = false;        // PH enhancement: free land camera
    bool adventure_menu = true;  // PH enhancement: one menu with tabs (ph_adventure.hpp)
    bool rumble = false;          // PH enhancement: controller rumble
    bool action_prompt = false;   // PH enhancement: action prompt HUD
    int prompt_style = 0;  // ... its look (prompt::Style, action_prompt.hpp)
    bool button_text = false;     // the game's text names the bound keys or buttons (ph_dialogue.hpp)
    bool button_icons = true;  // the buttons and keys shown as icons, not their names (button_icons.hpp)
    bool subtitles = false; // mirror top screen dialogue text as a styled balloon on touch screen
    int pad_mode = 0;      // the Controls: 0 Auto, 1 Controller, 2 Touch (menu.hpp)
    int pointer_speed = 1;  // the controller's pointer (pointer.hpp): 0 Slow, 1 Normal, 2 Fast
    int virtual_stylus = 1; // when the controller's pointer comes up (input_mode.hpp): 0 Off, 1 Fallback, 2 Always
    bool choice_select = true;  // a conversation's choices with the D-pad / stick and A (choice_select.hpp)
    bool start_hold = false;    // holding Start for 1.5 s opens the menu; a tap passes Start to the game
    int aim_mode = 0;  // an item held ready (L / R): 0 Item-aware (item_aim.hpp), 1 Classic pointer, 2 Targets (item_targets.hpp), 3 One button (one_button.hpp)
    int aim_speed = 2;  // the item-aware aiming's speed (drawing a path, moving the reticle): 0..4, 2 the middle
    int bombchu_mode = 0;  // Bombchu: 0 its map, a route drawn (as the game), 1 driven with the stick (ph_chu_drive.hpp)
    int item_hold = 0;  // L / R and the item: 0 held while they are held, 1 a press holds it ready until the next (ItemHold)
    int text_speed = 0;     // the game's messages: 0 as on the DS, 1 Fast, 2 Faster (text_speed.hpp)
    bool dizziness = true;  // rolls or spins in a row leave Link dazed, as on the DS
    bool hero_mode = false;  // Hero Mode (ph_hero_mode.hpp): double damage, no recovery-heart drops
    bool cannon_assist = false;  // Cannon aim assist (cannon_aim.hpp)
    bool lock_on = false;     // LT held keeps Link facing an enemy (ph_lock.hpp)
    bool quick_cycle = true;  // D-pad Left/Right tapped quick-cycle unlocked items on foot (quick_wheel.hpp)
    int wheel_cycle = 0;      // Mouse wheel picks items on foot: 0 Off, 1 On, 2 Reversed (quick_wheel.hpp)
    bool pad_play = true;  // Button actions: Link's sword, roll and talk on the buttons (ph_actions.hpp)
    ntr::ButtonMap buttons = ntr::default_button_map();  // the pad editor's map (button_map.hpp)
    // The ship's own buttons and keys (vehicle_binds.hpp; the launcher's Controller Mapping, Boat): while it sails
    // they are the ship's (ph_boat.hpp), not the DS buttons the On foot map makes them.
    ntr::VehicleBinds boat_binds = ntr::default_vehicle_binds(ntr::VehicleSet::Boat);
    ntr::VehicleBinds salvage_binds = ntr::default_vehicle_binds(ntr::VehicleSet::Salvage);  // (its salvage arm's)
    int boat = 1;  // the ship's controls (ph_boat.hpp), bits: 1 on ("ship_controls")
    bool perf_log = false;  // developer option: the frame timing log in log.txt too (perf_log.hpp)
    bool dev = false;       // developer only, by hand (dev=1): the test state library on the menu (--dev for one run)
    bool join_screens = false;  // a test, off by default: two-screen 3D joined as in Spirit Tracks (join_screens=1)
    bool minimap = true;      // PC: the screen not shown, small in a corner (minimap.hpp; the phone has its own)
    bool minimap_hints = true;  // Single: the hints beside it ("Map", "Hide")
    bool vehicle_hints = true;  // the buttons' names beside the ship's own controls (vehicle_hints.hpp)
    bool trophy_popups = true;  // the banner as an achievement is unlocked
    bool one_camera = false;  // boss fights as one picture in the Touch and Top layouts ("Two-screen scenes", single_screen.hpp)
    bool single_one_camera = true;  // ...and every two-screen scene in Single (on unless turned off there)
    ntr::MapPlace map_place;  // ...where, and how big (minimap_place=side,mx,my,scale; absent: the default place)
    ntr::MapPlace single_map_place;  // the Single minimap, once dragged (single_minimap_place=...; absent: the scene's own)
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
        else if (k == "link_clothes") s.link_clothes = ntr::parse_link_clothes(v, /*allow_purple=*/false);
        else if (k == "fixes") s.fixes = std::clamp(std::atoi(v.c_str()), 0, 3);
        else if (k == "autosave") s.autosave = ntr::kAutosaveMinutes[ntr::autosave_choice(std::atoi(v.c_str()))];
        else if (k == "menu_pause") s.menu_pause = v != "0";
        else if (k == "mouse") s.mouse = v == "lock" ? 2 : v == "drag" ? 1 : 0;  // ("screen": the old default, free now)
        else if (k == "mouse_cursor") s.mouse_cursor = v == "1";
        else if (k == "cursor_key") cursor_key = v;
        else if (k == "center_key") center_key = v;
        else if (k == "item_keys") item_keys = v;
        else if (const int slot = ntr::optional_slot(k); slot >= 0) optional_pads[size_t(slot)] = v;
        else if (k == "language") {
            const int parsed = parse_language(v);
            if (parsed >= kLangAuto) s.language = parsed;
        } else if (k == "clock") {
            s.clock = v == "real" ? -1 : std::clamp(std::atoi(v.c_str()), 0, 23);
        } else if (k == "clock_days") {
            s.clock_days = std::clamp(std::atoi(v.c_str()), 0, 36524);
        } else if (k == "clock_moved") {
            s.clock_moved = v == "1";
        }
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
        else if (k == "sail_speed") s.sail_speed = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "sea_cam_invert") s.sea_cam_invert = v == "1";
        else if (k == "fishing_assist") s.fishing_assist = v == "1";
        else if (k == "auto_hourglass") s.auto_hourglass = v == "1";
        else if (k == "auto_puzzles") s.auto_puzzles = v == "1";
        else if (k == "goron_direct") s.goron_direct = v == "1";
        else if (k == "free_sailing") s.free_sailing = v != "0";
        else if (k == "sailing_calls") s.sailing_calls = v == "1";
        else if (k == "free_cam") s.free_cam = v == "1";
        else if (k == "adventure_menu") s.adventure_menu = v != "0";
        else if (k == "rumble") s.rumble = v == "1";
        else if (k == "action_prompt") s.action_prompt = v == "1";
        else if (k == "prompt_style") s.prompt_style = std::clamp(std::atoi(v.c_str()), 0, ntr::prompt::kStyles - 1);
        else if (k == "button_text") s.button_text = v == "1";
        else if (k == "button_icons") s.button_icons = v != "0";
        else if (k == "perf_log") s.perf_log = v == "1";
        else if (k == "dev") s.dev = v == "1";
        else if (k == "join_screens") s.join_screens = v == "1";
#ifndef __ANDROID__
        else if (k == "minimap") s.minimap = v == "1";
        else if (k == "minimap_hints") s.minimap_hints = v == "1";
        else if (k == "vehicle_hints") s.vehicle_hints = v == "1";
        else if (k == "trophy_popups") s.trophy_popups = v == "1";
        else if (k == "one_camera") s.one_camera = v == "1";
        else if (k == "single_one_camera") s.single_one_camera = v == "1";
        else if (k == "minimap_place") ntr::minimap::parse(v, s.map_place);
#endif
        else if (k == "single_minimap_place") ntr::minimap::parse(v, s.single_map_place);  // (the phone too: its drag is native)
        else if (k == "subtitles") s.subtitles = v == "1";
        else if (k == "pad_play") s.pad_play = v == "1";
        else if (k == "ship_controls") s.boat = (s.boat & ~1) | (v == "1" ? 1 : 0);
        else if (k == "pad_mode") s.pad_mode = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "pointer_speed") s.pointer_speed = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "virtual_stylus") s.virtual_stylus = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "choice_select") s.choice_select = v != "0";
        else if (k == "start_hold") s.start_hold = v != "0";
        else if (k == "aim_mode") s.aim_mode = static_cast<int>(ntr::parse_aim_mode(v));
        else if (k == "aim_speed") s.aim_speed = std::clamp(std::atoi(v.c_str()), 0, 4);
        else if (k == "bombchu_mode") s.bombchu_mode = std::clamp(std::atoi(v.c_str()), 0, 1);
        else if (k == "item_hold") s.item_hold = std::clamp(std::atoi(v.c_str()), 0, 1);
        else if (k == "text_speed") s.text_speed = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "dizziness") s.dizziness = v == "1";
        else if (k == "hero_mode") s.hero_mode = v == "1";
        else if (k == "cannon_assist") s.cannon_assist = v == "1";
        else if (k == "quick_cycle") s.quick_cycle = v != "0";
        else if (k == "wheel_cycle") s.wheel_cycle = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "lock_on") s.lock_on = v == "1";
        else if (k == "pad_map") ntr::parse_pad_map(v, s.buttons);
        else if (k == "key_map") ntr::parse_key_map(v, s.buttons);
        else if (k == "boat_map") ntr::parse_vehicle_binds(v, ntr::VehicleSet::Boat, s.boat_binds);
        else if (k == "salvage_map") ntr::parse_vehicle_binds(v, ntr::VehicleSet::Salvage, s.salvage_binds);
        else if (k == "blow_key") {
            const int sc = std::atoi(v.c_str());
            if (sc == 0 || ntr::is_valid_key_code(sc)) s.buttons.blow_key = sc;
        } else if (k == "lid_key") {
            const int sc = std::atoi(v.c_str());
            if (sc == 0 || ntr::is_valid_key_code(sc)) s.buttons.lid_key = sc;
        }
    }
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
    f << "# Phantom Hourglass recomp settings\n";
    f << "layout=" << (s.layout == Layout::Top ? "top" : s.layout == Layout::Both ? "both" : s.layout == Layout::Single ? "single" : s.layout == Layout::Auto ? "auto" : "bottom") << "\n";
    f << "fullscreen=" << (s.fullscreen ? 1 : 0) << "\n";
    f << "stretch=" << (s.stretch ? 1 : 0) << "\n";
    f << "smooth=" << (s.smooth ? 1 : 0) << "\n";
    f << "fps=" << (s.fps ? 1 : 0) << "\n";
    f << "renderer=" << ntr::renderer_choice::to_setting({s.gpu, s.compute}, "gpu") << "\n";
    f << "scale=" << s.scale << "\n";
    f << "slot=" << s.slot << "\n";
    f << "fps_corner=" << s.fps_corner << "\n";
    f << "stick=" << (s.stick ? 1 : 0) << "\n";
    f << "wide=" << (s.wide ? 1 : 0) << "\n";
    f << "wide_mode=" << s.wide_mode << "\n";
    f << "tex_filter=" << s.tex_filter << "\n";
    f << "link_clothes=" << ntr::link_clothes_name(s.link_clothes, /*allow_purple=*/false) << "\n";
    f << "fixes=" << s.fixes << "\n";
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
    f << "master_volume=" << s.master_volume << "\n";
    f << "music_volume=" << s.music_volume << "\n";
    f << "sfx_volume=" << s.sfx_volume << "\n";
    f << "beep_volume=" << s.beep_volume << "\n";
    f << "mute_background=" << (s.mute_background ? 1 : 0) << "\n";
    f << pt::remaster::audio::writeAudioSettings(s.audio);
    f << "sail_speed=" << s.sail_speed << "\n";
    f << "sea_cam_invert=" << (s.sea_cam_invert ? 1 : 0) << "\n";
    f << "fishing_assist=" << (s.fishing_assist ? 1 : 0) << "\n";
    f << "auto_hourglass=" << (s.auto_hourglass ? 1 : 0) << "\n";
    f << "auto_puzzles=" << (s.auto_puzzles ? 1 : 0) << "\n";
    f << "goron_direct=" << (s.goron_direct ? 1 : 0) << "\n";
    f << "free_sailing=" << (s.free_sailing ? 1 : 0) << "\n";
    f << "sailing_calls=" << (s.sailing_calls ? 1 : 0) << "\n";
    f << "free_cam=" << (s.free_cam ? 1 : 0) << "\n";
    f << "adventure_menu=" << (s.adventure_menu ? 1 : 0) << "\n";
    f << "rumble=" << (s.rumble ? 1 : 0) << "\n";
    f << "action_prompt=" << (s.action_prompt ? 1 : 0) << "\n";
    f << "prompt_style=" << s.prompt_style << "\n";
    f << "button_text=" << (s.button_text ? 1 : 0) << "\n";
    f << "button_icons=" << (s.button_icons ? 1 : 0) << "\n";
    f << "perf_log=" << (s.perf_log ? 1 : 0) << "\n";
    f << "subtitles=" << (s.subtitles ? 1 : 0) << "\n";
    f << "pad_play=" << (s.pad_play ? 1 : 0) << "\n";
    f << "ship_controls=" << (s.boat & 1) << "\n";
    f << "pad_mode=" << s.pad_mode << "\n";
    f << "pointer_speed=" << s.pointer_speed << "\n";
    f << "virtual_stylus=" << s.virtual_stylus << "\n";
    f << "choice_select=" << (s.choice_select ? 1 : 0) << "\n";
    f << "start_hold=" << (s.start_hold ? 1 : 0) << "\n";
    f << "aim_mode=" << ntr::aim_mode_to_ini(ntr::clamp_aim_mode(s.aim_mode)) << "\n";
    f << "aim_speed=" << s.aim_speed << "\n";
    f << "bombchu_mode=" << s.bombchu_mode << "\n";
    f << "item_hold=" << s.item_hold << "\n";
    f << "text_speed=" << s.text_speed << "\n";
    f << "dizziness=" << (s.dizziness ? 1 : 0) << "\n";
    f << "hero_mode=" << (s.hero_mode ? 1 : 0) << "\n";
    f << "cannon_assist=" << (s.cannon_assist ? 1 : 0) << "\n";
    f << "quick_cycle=" << (s.quick_cycle ? 1 : 0) << "\n";
    f << "wheel_cycle=" << s.wheel_cycle << "\n";
    f << "lock_on=" << (s.lock_on ? 1 : 0) << "\n";
    f << "pad_map=" << ntr::pad_map_string(s.buttons) << "\n";
    f << "key_map=" << ntr::key_map_string(s.buttons) << "\n";
    f << "boat_map=" << ntr::vehicle_binds_string(s.boat_binds, ntr::VehicleSet::Boat) << "\n";
    f << "salvage_map=" << ntr::vehicle_binds_string(s.salvage_binds, ntr::VehicleSet::Salvage) << "\n";
    f << "blow_key=" << s.buttons.blow_key << "\n";
    f << "lid_key=" << s.buttons.lid_key << "\n";
#ifndef __ANDROID__
    f << "minimap=" << (s.minimap ? 1 : 0) << "\n";
    f << "minimap_hints=" << (s.minimap_hints ? 1 : 0) << "\n";
    f << "vehicle_hints=" << (s.vehicle_hints ? 1 : 0) << "\n";
    f << "trophy_popups=" << (s.trophy_popups ? 1 : 0) << "\n";
    f << "one_camera=" << (s.one_camera ? 1 : 0) << "\n";
    f << "single_one_camera=" << (s.single_one_camera ? 1 : 0) << "\n";
    if (s.map_place.custom) f << "minimap_place=" << ntr::minimap::format(s.map_place) << "\n";
#endif
    if (s.single_map_place.custom) f << "single_minimap_place=" << ntr::minimap::format(s.single_map_place) << "\n";
    if (s.dev) f << "dev=1\n";  // (developer only: written back only when set by hand)
    if (s.join_screens) f << "join_screens=1\n";  // (a test: written back only when set)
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
    v.hud_sides = v.hud_edges;       // (the rupee count with its icon, the menu bar with the Menu button)
    v.hud_profile.hearts_top_left = true;  // (the Menu button at the left)
    v.tex_filter = ntr::TextureFilter(std::clamp(s.tex_filter, 0, 7));  // (OpenGL only: apply_video)
    v.hd_sprites = s.hd_text;  // (HD text and menus: the 2D sprites with the letters)
    v.link_clothes = ntr::global_link_costumes().ready()
                         ? ntr::clamp_link_clothes(s.link_clothes, /*allow_purple=*/false)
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
//   <frame> shout [frames]   <frame> lid [frames]   (the lid closed for that many frames, default 30, then open)
//   <frame> savestate N   <frame> loadstate N   <frame> audio N (enhanced audio, 0-4)   <frame> music 0|1|2   <frame> quit
//   <frame> devstate save|load   (a dev state, dev_states.hpp: a quick save, and the newest one back)
//   <frame> clock HOUR [DAYS]   (the DS clock setting, as the menu's: -1 Real, or that hour, so many days after today)
//   <frame> autosave SECONDS   (an autosave every so many seconds of play from there on; 0: none)
//   <frame> stick LX,LY,RX,RY,LT,RT [frames]   (the controller's sticks and triggers for the ship: -1..1, y down)
//   <frame> camera DEGREES HEIGHT   (the free camera on, turned that far and at that height, -1..1: ph_freecam.hpp)
constexpr int kNoScene = -2;  // the game's own "no story scene" (0 is the opening)
struct ScriptStep {
    uint64_t frame = 0, frames = 4;
    uint32_t buttons = 0;
    int tx = -1, ty = -1;
    float stick[6] = {};  // left x, y, right x, y, the triggers
    std::string shot;
    // loadto COURSE MAP ENTRANCE [SCENE]: the save file loaded next starts there instead (entrance -1: at sea)
    int load_to[4] = {-1, 0, 0, kNoScene};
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
    int boss_rush = 0;  // bossrush start [BOSS_ID] (1) / stop (2): defaults to ph_blaaz
    std::string boss_rush_id;
    int dev_state = 0;  // devstate save (1) / load (2): a dev state (dev_states.hpp)
    double autosave = -1;  // autosave SECONDS
    int clock = -2, clock_days = 0;  // clock HOUR [DAYS] (-2: none)
    bool camera = false;  // camera: the free camera's view set (cam_yaw degrees, cam_h -1..1)
    float cam_yaw = 0, cam_h = 0;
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

// (a script's "press padup" and so on: a controller's own D-pad, 16 bits up from the DS's)
constexpr uint32_t kScriptPadDpad = (ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight) << 16;

uint32_t button_bit(std::string name) {
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    static const std::map<std::string, uint32_t> kBits = {
        {"a", ntr::KeyA}, {"b", ntr::KeyB}, {"x", ntr::KeyX}, {"y", ntr::KeyY}, {"l", ntr::KeyL}, {"r", ntr::KeyR},
        {"start", ntr::KeyStart}, {"select", ntr::KeySelect}, {"up", ntr::KeyUp}, {"down", ntr::KeyDown},
        {"left", ntr::KeyLeft}, {"right", ntr::KeyRight}, {"padup", ntr::KeyUp << 16}, {"paddown", ntr::KeyDown << 16},
        {"padleft", ntr::KeyLeft << 16}, {"padright", ntr::KeyRight << 16}};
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
        } else if (cmd == "bossrush") {
            ss >> arg;
            if (arg != "start" && arg != "stop")
                return error = p.string() + ":" + std::to_string(n) + ": bossrush needs start or stop", false;
            s.boss_rush = arg == "start" ? 1 : 2;
            if (s.boss_rush == 1) {
                ss >> s.boss_rush_id;
                if (s.boss_rush_id.empty()) s.boss_rush_id = "ph_blaaz";
            }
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
            if (!(ss >> s.cam_yaw >> s.cam_h))
                return error = p.string() + ":" + std::to_string(n) + ": camera needs degrees and a height", false;
            s.camera = true;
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
        } else if (cmd == "stick") {
            ss >> arg;
            float* v = s.stick;
            if (std::sscanf(arg.c_str(), "%f,%f,%f,%f,%f,%f", v, v + 1, v + 2, v + 3, v + 4, v + 5) < 2)
                return error = p.string() + ":" + std::to_string(n) + ": stick needs x,y", false;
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
        } else if (cmd == "loadto") {
            if (!(ss >> s.load_to[0] >> s.load_to[1] >> s.load_to[2]))
                return error = p.string() + ":" + std::to_string(n) + ": loadto needs a course, a map and an entrance", false;
            if (s.load_to[2] < 0) s.load_to[3] = -1, s.load_to[2] = 0;  // (at sea: the game's -1)
            if (int scene; ss >> scene) s.load_to[3] = scene;
        } else if (cmd == "map") {
            s.map = true;
        } else if (cmd == "wshot") {
            std::getline(ss >> std::ws, s.wshot);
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
    // Input, written by the main thread.
    std::atomic<uint32_t> held{0};
    std::atomic<uint32_t> held_buttons{0};  // held, but the buttons alone: no left stick read as the D-pad
    std::atomic<uint32_t> pressed{0};  // went down since the game thread last took them (taps shorter than a frame)
    std::atomic<bool> touching{false};
    std::atomic<bool> stylus_used{false};  // a finger or the mouse was used last, no button (last_input.hpp)
    std::atomic<int> touch_x{0}, touch_y{0};
    std::atomic<float> refresh_hz{0};  // the monitor the window is on (the main thread asks; 0: not known)
    std::atomic<bool> window_focus{false};  // the window has the player's input (as often)
    std::atomic<bool> fast_forward{false};
    std::atomic<bool> range_cam{false};     // the Shooting Range shown as one picture
    std::atomic<bool> join_screens{false};  // two-screen 3D joined (ffcc_join_screens): a test, off by default
    std::atomic<bool> blow{false};         // the player's "blow into the mic" input is held
    std::atomic<bool> blow_sample{false};  // held while playing the recorded blow sample
    std::atomic<bool> shout{false};        // the player's "shout into the mic" input is held (not a blow)
    std::atomic<bool> salvage_arm{false};   // the ship's salvage arm is down (the game thread; the main loop's buttons)
    std::atomic<bool> blow_pressed{false}; // latches a quick press of R3 / M / N for at least one frame
    std::atomic<bool> stick_on{false};       // the analog stick moves Link (ph_stick.hpp)
    std::atomic<bool> pad_play{false};       // the buttons act (ph_actions.hpp): on, and the ROM not patched
    std::atomic<int> stick_x{0}, stick_y{0};  // where it is, -1000..1000 (y down)
    std::atomic<int> pointer_stick_x{0}, pointer_stick_y{0};  // the stick for the pointer (always, -1000..1000)
    // Vehicle controls (vehicle_input.hpp): the pads' other axes and the mouse's motion, read for the vehicle modules.
    std::atomic<int> right_x{0}, right_y{0};      // right stick, -1000..1000 (y down): the farthest pushed of every pad
    std::atomic<int> trigger_l{0}, trigger_r{0};  // 0..1000, the farthest pulled
    std::atomic<int> mouse_dx{0}, mouse_dy{0};    // relative mouse motion not yet taken by the game thread, 1/256 px
    ntr::VehicleTouchLink vtouch;                 // the vehicle's touch zones: the main loop's fingers (touch_zones.hpp)
    std::atomic<bool> mouse_right{false};         // the right mouse button held (the mouse turns the ship's view then)
    std::atomic<int> boat{1};                     // the Ship controls settings (Settings::boat)
    std::atomic<bool> sea_cam_invert{false};      // Settings::sea_cam_invert (ph_boat.hpp)
    std::atomic<bool> fishing_assist{false};      // Settings::fishing_assist (ph_minigames.hpp)
    std::atomic<bool> auto_hourglass{false};      // Settings::auto_hourglass (ph_sphere.hpp)
    std::atomic<bool> auto_puzzles{ntr::kAutoPuzzlesDefault};  // Settings::auto_puzzles (setting_defaults.hpp)
    std::atomic<bool> sphere_key{false}, sphere_lt{false};  // ... its key (R) is down; the controller's LT is no DS button
    std::atomic<bool> goron_direct{false};        // Settings::goron_direct (gongoron_ph.hpp)
    std::atomic<bool> goron_key{false}, goron_lt{true};  // R on the keyboard is held; LT is no DS button
    std::atomic<bool> free_sailing{true};         // Settings::free_sailing (ph_sailing.hpp)
    std::atomic<int> sail_speed{0};               // Settings::sail_speed (ph_assist.hpp)
    std::atomic<bool> free_cam{false};            // Settings::free_cam (ph_freecam.hpp)
    std::atomic<bool> adventure_menu{false};      // Settings::adventure_menu (ph_adventure.hpp)
    // The adventure menu: it could open now (the game thread says, for the main thread's Start); it is open (the main
    // thread's clicks and fingers are its taps then, in window pixels, and the phone's Back closes it).
    std::atomic<bool> adventure_ready{false}, adventure_open{false};
    std::atomic<bool> menu_bar_open{false};  // the game's menu bar is up: A, B and the D-pad are its own (VehicleOwnButtons)
    std::atomic<uint32_t> pad_dpad{0};          // the directions held on a controller's D-pad alone (not the stick, the keys)
    std::atomic<bool> pad_up{false};            // a controller's D-pad Up is held (it opens the adventure menu)
    std::atomic<bool> adventure_key{false};     // ...and V on the keyboard, which closes it too
    // The quick wheel (quick_wheel.hpp): F on the keyboard is held; it is open, and the mouse moved to this window pixel.
    std::atomic<bool> wheel_key{false}, wheel_open{false}, wheel_moved{false};
    std::atomic<int> wheel_x{0}, wheel_y{0};
    std::atomic<bool> quit_asked{false};   // the Adventure menu's Quit, answered yes: leave as the menu's Quit does
    std::atomic<bool> save_dialog{false};  // the Save question is up (save_flow.hpp): a tap is its answer
    std::atomic<bool> adventure_tap{false};
    std::atomic<int> adventure_tap_x{0}, adventure_tap_y{0};
    std::atomic<bool> floor_picker{false};        // the temple hall's floor picker may be shown (ph_temple.hpp)
    std::atomic<bool> action_prompt{false};       // Settings::action_prompt (ph_prompt.hpp)
    std::atomic<bool> pause_screen{false};        // the pause screen or one of its questions is up (Boss Rush looks for it)
    std::atomic<uint32_t> pause_hd{0};            // the pause screen is up and gets these HD buttons (ph_pause.hpp)
    std::atomic<int> prompt_style{0};         // Settings::prompt_style
    std::atomic<uint64_t> rumble{0};  // a pulse for the controllers: lo | hi << 16 | ms << 32 (ph_assist.hpp)
    std::atomic<uint32_t> boat_buttons{0};        // the ship's actions held (VehicleButton bits; the main loop, by boat_map)
    // Button actions' pointer is up (ph_actions.hpp): with the top screen alone shown, the touch screen is shown
    // instead meanwhile (the pointer is there), and the top one again after - one screen, a controller, the whole game.
    std::atomic<bool> pointer_shown{false};
    // The item-aware aiming (item_aim.hpp) is on: the mouse aims and its buttons are the item's (not the stylus; a
    // finger still is). Where it is over the touch screen (DS pixels x16, widescreen margins included) and its buttons.
    std::atomic<bool> aim_active{false};
    // The vehicle's cannon is aimed now (cannon_aim.hpp): the mouse aims and fires, but on the game's own controls it is
    // the stylus. Which of those are up (1 the lever), and the mouse then.
    std::atomic<bool> cannon_active{false};
    std::atomic<int> cannon_controls{0};
    std::atomic<bool> cannon_mouse_valid{false}, cannon_mouse_l{false};
    std::atomic<int> aim_mouse_x{0}, aim_mouse_y{0};
    std::atomic<bool> cursor_not_needed{false};  // the mouse need not point now (mouse_cursor.hpp)...
    std::atomic<uint64_t> cursor_ms{0};          // ...as of this tick
    std::atomic<bool> aim_mouse_valid{false}, aim_mouse_l{false}, aim_mouse_r{false};
    std::atomic<int> aim_key_x{0}, aim_key_y{0};  // the keyboard's direction keys, when they aim (item_aim.hpp, KeyAim)
    std::atomic<bool> pad_connected{false};
    std::atomic<int> pointer_speed{1};  // the Pointer speed setting (pointer.hpp)
    std::atomic<int> virtual_stylus{1}; // the Virtual stylus setting (input_mode.hpp)
    std::atomic<bool> choice_select{true};  // the Choices with D-pad setting (choice_select.hpp)
    std::atomic<int> pad_mode{0};  // the Controls setting: 0 Auto, 1 Controller (always the pointer), 2 Touch (never)  // a controller is connected (the pointer is drawn only then, or once used)
    std::atomic<int> aim_mode{0};  // the Item aiming setting: 0 Item-aware, 1 Classic pointer, 2 Targets, 3 One button
    std::atomic<int> aim_speed{2};  // the Aim speed setting: 0..4 (item_aim.hpp, aim_speed_px)
    std::atomic<int> bombchu_mode{0};  // the Bombchu setting: 0 Draw a route, 1 Drive it
    std::atomic<int> item_hold{0};  // the Item hold setting: 0 Hold, 1 Toggle (item_aim.hpp, ItemHold)
    std::atomic<bool> dizziness{true};  // the Dizziness setting
    std::atomic<bool> cannon_assist{false};  // the Cannon aim assist setting
    std::atomic<bool> lock_on{false};     // LT locks on (Settings::lock_on, and LT is no DS button of the player's)
    std::atomic<bool> quick_cycle{true};  // D-pad quick-cycle (quick_wheel.hpp)
    std::atomic<int> wheel_cycle{0};      // Mouse wheel item cycling mode (0 Off, 1 On, 2 Reversed)
    std::atomic<int> wheel_cycle_step{0};  // Mouse wheel item step (-1 / +1; drained every frame, no queue)
    std::atomic<int> item_equip_slot{-1};  // Direct item key slot (0..kItemSlots-1; drained every frame)
    // Widescreen as drawn: the extra pixels each side of the wide screen (0: none), and its layer (0 top, 1 bottom).
    std::atomic<int> wide_extra{0}, wide_layer{1};
    // The Single screen layout: the scene the frame shown was laid out as (ntr::SingleScene), for input.
    std::atomic<int> single_scene{int(ntr::SingleScene::Field)};
    std::atomic<uint32_t> key_dirs{0};  // the keyboard's direction keys held, whatever they are on the ship
    std::mutex title_mutex;  // the Single title's prompt: the Start control's name ("" on touch: "Tap to start")
    std::string title_key = "Start";
    // The Single layout's key hints (single_draw.hpp): the controls they name (the window's thread), the places a press
    // takes them (the game thread), and the map peek they open (Tab, L3, a press on "Map").
    std::atomic<bool> lt_mapped{false}, rt_mapped{false};  // LT / RT is a DS button: no Quick or Use of an item
    std::mutex hint_mutex;
    ntr::HintKeys hint_keys;
    ntr::HintHits hint_hits;
    ntr::Rect floor_pill;                 // (hint_mutex too) the floor picker as drawn, w 0 while it is not: its halves are pressed
    std::atomic<int> floor_step{0};       // ...one was: 1 the next floor down, -1 back up
    ntr::Rect single_mini;  // the Single minimap as drawn (empty: not shown), for its drag (minimap.hpp)
    ntr::MovedPieces single_moved;  // (the menu board's corner buttons: where a press on them goes)
    ntr::OneCameraHud single_hud;   // (the one-camera scene's HUD, drawn full size: a press on it goes to its piece)
    std::atomic<bool> single_peek{false};
    std::atomic<bool> picture_map{false};  // a picture on a wall is up (or the map opened from it): the map key is its own
    std::atomic<float> touch_bend{0.0f};  // how much the screen filter bends the frame shown (GlPresenter::screen_bend)
    std::atomic<bool> single_now{false};  // the frame was laid out as Single (the layout, or a boss fight's one camera)
    std::atomic<bool> dual_boss_active{false};  // two displays: main display shows joined halves, second display shows touch
    std::atomic<bool> story_view{false};  // the game thread laid out the story view (layout.hpp): touches map to it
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
    bool europe = false;
    bool link_clothes_ok = false;
    bool rom_patched = false;  // (the menu says why Button actions are off)
    // The pictures from the player's ROM (rom_art.hpp): the menu's (PC), the action prompt's bubble. Read once at start;
    // the game thread uploads them.
    ntr::MenuPictures menu_pictures;
    ph::adventure::Art adventure_art;  // the adventure menu's pieces of the game's menus (ph_adventure_draw.hpp)
#ifndef __ANDROID__
    ntr::Menu menu;            // (a copy of the main thread's, for the game thread to draw)
    std::string rom_name;      // ("USA (AZEE)": the menu's Info tab)
#endif
    bool video_dirty = false;
    ph::Achievements achievements;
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
    std::atomic<int> br_start_req{0};   // Boss Rush's start point (HostHooks): keep it (1), back to it (2)
    std::atomic<int> br_start_back{0};  // ...is it back: 0 not yet, 1 yes, -1 there is none
    std::atomic<int> dev_states{0};
    // A test state to load (developer: the menu's Jump to, or --load-state), by the main thread; empty: none.
    std::mutex test_state_mutex;
    fs::path test_state_load;
    // The menu's developer rows (the test states, debug, warp: dev_menu.hpp) as the main thread last built them: the
    // game thread draws the menu from its own state, which has none of them.
#ifndef __ANDROID__
    std::mutex dev_menu_mutex;
    ntr::MenuState dev_menu{};
#endif
    // Developer debug (menu.hpp): the overlay and its fixed lines (ROM, build), the speed, the pause and frame advance.
    std::atomic<bool> debug_overlay{false}, debug_hold{false}, debug_step{false};
    std::atomic<ntr::boss_rush_host::BossRushHost*> boss_rush{nullptr};
    std::atomic<ntr::boss_rush_ui::BossRushUi*> boss_rush_ui{nullptr};
    std::atomic<bool> br_ui_blocks{false};
    std::atomic<ph::boss_rush::PhBossStateAdapter*> boss_rush_adapter{nullptr};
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
            ad->set_activity_callbacks(
                [this] { return in_cutscene(); },
                [rt] {
                    if (!rt) return true;
                    const uint32_t pc = rt->peek32(0x027E0FB8u);
                    return pc >= 0x02000000u && pc < 0x02400000u && (rt->peek32(pc + 0x7Cu) & 0xFFu) != 0;
                });
        }
    }
    void set_clock(int start, const Settings& s) {
        clock_live_ = start != ntr::Runtime::kClockLeft, clock_chosen_ = s.clock, clock_days_ = s.clock_days;
        clock_moved_ = clock_live_ && (s.clock_moved || (s.clock >= 0 && s.clock_days > 0));
        ph::clock_moved(clock_moved_);
    }
    // The course's map files' objects (ph_mapobj.hpp), read from the ROM once at start.
    void set_map_library(ph::mapobj::Library lib) { maplib_ = std::move(lib), types_.set_library(&maplib_); }
    // Continue: load the resume state as soon as the game runs. `resume`: write one when the app quits or goes to the
    // background (not in scripted test runs).
    void record_opening(const std::string& file, const std::string& key) {
        if (!recorder_.start(fs::u8path(file), key, ntr::opening_video::kRangePH)) std::fprintf(stderr, "opening: cannot write %s\n", file.c_str());
    }
    void set_resume(bool continue_at_start, bool resume) { continue_ = continue_at_start, resume_ = resume; }
    void set_start_slot(int slot) { start_slot_ = slot; }  // (Migrate: that slot as soon as the game runs)
    void set_gl(ntr::GlPresenter* gl) { gl_ = gl, ntr::notice::hint_look() = ntr::notice::kSea; }  // (and its colours)
    ~Host() override {
        if (autosave_writer_.joinable()) autosave_writer_.join();  // (its files whole before the program ends)
    }

    // The game was started again (the dev sandbox turned on or off): nothing of the game before is under way.
    void restarted() {
        save_slot_ = load_slot_ = 0;
        resume_pending_ = false;
        have_last_ = false;
        ph::hd_text_reset();
        menu_sel_.reset(), menu_yield_.reset();
        goron_.reset(), goron_game_ = {}, goron_out_ = {};
        if (auto* ad = s_.boss_rush_adapter.load(std::memory_order_acquire)) {
            ad->reset_in_game_tracker();
        }
        s_.achievements.on_state_loaded();
        ph::temple::state_loaded();
    }

    // Android, back from the background: the window has a new surface, and the presenter takes it (its old one is gone:
    // a context still bound to it shows nothing more).
    void retake_window() {
        s_.window_lost = false;
        swap_due_ = false;  // (gone with the surface)
        adv_uploaded_ = false;  // (the presenter's pictures went with its context)
        if (!gl_) return;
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
        adv_uploaded_ = false;  // (the presenter's pictures went with its context)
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
        if (rt_ && !s_.sandboxed.load()) s_.achievements.tick(*rt_, SDL_GetTicks());  // (not on the dev save)
        last_ = frame;
        have_last_ = true;
        if (rt_)  // (the software renderer does not say which screen engine A was drawn on)
            ph::hd_text_frame([this](uint32_t a) { return rt_->video16(a); }, frame, frame.top ? rt_->screen_swap() : frame.wide_layer == 0);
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
        const bool blow_tap = live && s_.blow_pressed.exchange(false);
        bool blow_sample = (live && s_.blow_sample.load()) || blow_tap;
        bool shout = live && s_.shout.load();
        bool quit = false, pad_up = live && s_.pad_up.load();  // (a controller's D-pad Up)
        for (const ScriptStep& st : script_) {
            if (st.frame == f) {
                if (st.quit) quit = true;
                if (st.sandbox) s_.sandbox_req = st.sandbox;
                if (st.boss_rush) {
                    if (auto* br = s_.boss_rush.load(std::memory_order_relaxed)) {
                        if (st.boss_rush == 1) {
                            std::string br_err;
                            br->start_boss(st.boss_rush_id.empty() ? "ph_blaaz" : st.boss_rush_id, br_err);
                        } else {
                            br->stop_run("input script");
                        }
                    }
                }
                if (st.dev_state) s_.dev_state_req = st.dev_state;
                if (st.autosave >= 0) script_autosave_ = st.autosave;
                if (st.clock >= -1) clock_live_ = script_clock_ = true, choose_clock(st.clock, st.clock_days);
                if (!st.shot.empty()) shot(st.shot);
                if (!st.wshot.empty()) window_shot_ = st.wshot;
                if (!st.ram.empty()) write_ram(st.ram);
                if (st.map) s_.single_peek = !s_.single_peek.load();
                if (st.load_to[0] >= 0) load_to_ = &st, load_to_seen_ = rt_->peek32(kLoadRecord);
                if (st.save_slot) s_.state_save = st.save_slot;
                if (st.lid) ntr::pulse_lid_close(int(std::min<uint64_t>(st.frames, 36000)));
                if (st.load_slot) s_.state_load = st.load_slot;
                if (st.audio_mode >= 0) ntr::pad::audio_mode = st.audio_mode;
                if (st.music >= 0) ntr::pad::music = st.music;
                if (st.camera) script_cam_ = true, ph::freecam::state().set_view(st.cam_yaw * 0.0174533f, st.cam_h);
                if (st.wheel_mode >= 0) script_wheel_mode_ = st.wheel_mode, script_wheel_.reset();
                if (st.wheel) {
                    const int mode = script_wheel_mode_ >= 0 ? script_wheel_mode_ : s_.wheel_cycle.load();
                    if (const int dir = script_wheel_.step(st.wheel_y, st.wheel_flipped, mode, false, false))
                        s_.wheel_cycle_step.store(dir);
                }
                if (st.item_key >= 0) s_.item_equip_slot.store(st.item_key);
            }
            if (f >= st.frame && f < st.frame + st.frames) {
                held |= st.buttons, held_buttons |= st.buttons;
                if (f == st.frame) pressed |= st.buttons;
                if (st.tx >= 0) touching = true, tx = st.tx, ty = st.ty;
                if (st.blow) blow = true, blow_sample = true;
                if (st.shout) shout = true;
            }
        }
        if (load_to_) script_load_to();
        // (the directions held on a controller's own D-pad and nowhere else: the stick walks Link, so not those)
        uint32_t pad_dpad = live ? s_.pad_dpad.load() : (held & kScriptPadDpad) >> 16;
        if (!live) {
            pad_up = (pad_dpad & ntr::KeyUp) != 0;
            const auto own = [](uint32_t& b) { b = (b & 0xFFFFu) | (b & kScriptPadDpad) >> 16; };
            own(held), own(held_buttons), own(pressed);
        }
        const bool adv_key = live && s_.adventure_key.load();
        const bool adv_key_down = adv_key && !last_adv_key_ && !travel_.IsWarpInProgress();
        last_adv_key_ = adv_key;
        // A touch sequence in progress (touch_seq.hpp: the vehicle controls' taps and drags) comes first: nothing else
        // touches the screen until it ends, so a finger or the pointer cannot break a drag half way.
        // Fast travel (ph_fast_travel.hpp) is one too: the Slate opened and the frog's symbol drawn, until the ship is there.
        travel_.TickFrame();
        const bool travelling = travel_.IsWarpInProgress();
        bool seq_busy = seq_.busy() || travelling;
        ntr::TouchPoint seq_touch = travelling ? travel_.touch() : seq_.resolve({});
        // Nothing of the player's gets past here on the way: neither to the game nor to a menu, and what is still down
        // as the trip ends is not the game's until it is let go.
        if (travelling) {
            adv_hold_.add(held | pressed);
            held = held_buttons = pressed = pad_dpad = 0;
            pad_up = blow = blow_sample = shout = false;
            s_.single_peek = false;
        } else if (was_travelling_) {
            adv_touch_eaten_ = touching;
        }
        const bool pad_up_down = pad_up && !last_pad_up_;  // (going down)
        last_pad_up_ = pad_up;
        was_travelling_ = travelling;
        if (seq_busy) touching = seq_touch.on, tx = seq_touch.x, ty = seq_touch.y;
        // The RUB! prompt of a sword clash (ph_rub.hpp), and Link frozen, whose rubbing the same sweep answers
        // (ph::padhooks::frozen, USA), or held by an enemy (ph::rub::held_by: a Like Like, Gels, a sandworm): mashing A
        // or B rubs, and the game does not see the presses. It
        // touches here, where the mouse does, so everything below knows of it. The two gates stay apart
        // everywhere else: the clash's other readers below ask rub_clash() alone.
        {
            const bool prompt = live && (ph::padhooks::rub_clash() || ph::padhooks::frozen() ||
                                         ph::rub::held_by([this](uint32_t a) { return rt_->peek32(a); }));
            if (prompt != rub_prompt_ && ph::padhooks::debug())
                std::fprintf(stderr, "pad: rub prompt %s (frame %llu)\n", prompt ? "up" : "gone", (unsigned long long)f);
            rub_prompt_ = prompt;
            constexpr uint32_t kRubKeys = ntr::KeyA | ntr::KeyB;
            // (a button going down counts too: the phone's controller gives buttons as held only, no press of their own)
            const uint32_t down = held & kRubKeys;
            rub_touch_ = rub_.step(prompt, ((pressed & kRubKeys) | (down & ~rub_keys_)) != 0);
            rub_keys_ = down;
            if (prompt) held &= ~kRubKeys, pressed &= ~kRubKeys;
            if (rub_touch_.on) touching = true, tx = rub_touch_.x, ty = rub_touch_.y;  // (DS pixels)
        }
        // The first sea chart, rubbed until the Isle of Ember's mark appears: done for the player unless a finger or the
        // mouse does it (ph_chart_rub.hpp), or, with Auto Puzzle Solve off, by the pointer, which comes up by itself (below).
        bool chart_rubbing = false, chart_by_hand = false, puzzle_hand = false;
        {
            const ph::chart_rub::Seen chart = ph::chart_rub::read([this](uint32_t a) { return rt_->peek32(a); });
            // (a scripted run: its last touch or button)
            if (!live && (touching || held)) script_stylus_ = touching;
            const bool hand = touching || (live ? s_.stylus_used.load() : script_stylus_);
            const bool allowed = ntr::puzzles_automatic(s_.auto_puzzles.load(), hand);
            const ntr::TouchPoint t = seq_busy ? ntr::TouchPoint{} : chart_rub_.step(chart, !allowed);
            if (chart.rubbing != chart_rub_on_)
                std::fprintf(stderr, "chart: %s (mark at %d,%d, frame %llu)\n",
                             chart.rubbing ? "to be rubbed" : "rubbed, or away", chart.x, chart.y, (unsigned long long)f);
            chart_rub_on_ = chart.rubbing, chart_rubbing = chart.rubbing && allowed;
            chart_by_hand = chart.rubbing && !s_.auto_puzzles.load(), puzzle_hand = hand;
            if (t.on) touching = true, tx = t.x, ty = t.y;
        }
        // Astrid's torch map: the three torches marked for the player (ph_torch_map.hpp), or, with the setting off, by the
        // pointer, which comes up by itself (below). A finger or the mouse does it by hand.
        bool torch_map = false, torch_marking = false;
        {
            const ntr::MapTapPuzzle map = ph::torch_map::read(ph::warp::current_course(), ph::warp::current_map(),
                                                              [this](uint32_t a) { return rt_->peek32(a); });
            if (!live && (touching || held)) script_stylus_ = touching;
            const bool hand = touching || (live ? s_.stylus_used.load() : script_stylus_);
            const bool allowed = ntr::puzzles_automatic(s_.auto_puzzles.load(), hand) && !seq_busy;
            const ntr::TouchPoint t = torch_run_.step(map, allowed);
            if (map.open != torch_map_on_ || map.taken != torch_taken_) {
                int right = 0;
                for (int i = 0; i < int(map.count); i++) right += map.targets[i].done;
                std::fprintf(stderr, "torch map: %s, %d marked, %d right (by %s, frame %llu)\n", map.open ? "open" : "closed",
                             map.taken, right, allowed ? "itself" : "hand", (unsigned long long)f);
            }
            torch_map_on_ = torch_map = map.open, torch_taken_ = map.taken, torch_marking = map.open && allowed;
            if (t.on) touching = true, tx = t.x, ty = t.y;
            // (A and B rest meanwhile, and until they are let go: A's own tap, on what stands before Link behind the map,
            // would count as one of the three marks)
            constexpr uint32_t kRest = ntr::KeyA | ntr::KeyB;
            torch_rest_ = torch_marking ? kRest : torch_rest_ & held;
            held &= ~torch_rest_, pressed &= ~torch_rest_;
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
                if (f >= st.frame && f < st.frame + st.frames) {
                    vraw_.lx += st.stick[0], vraw_.ly += st.stick[1], vraw_.rx += st.stick[2], vraw_.ry += st.stick[3];
                    vraw_.lt += st.stick[4], vraw_.rt += st.stick[5];
                }
        }
        if (travelling) vraw_ = {};
        // The Save question and the taps on the game's bar (save_flow.hpp): while one is up the sticks and the buttons are
        // its own - Link, the camera and the pointer rest. (After the quick wheel the right stick rests until it is let
        // go: the push that chose would turn the camera or bring the pointer.)
        const bool overlay_input = save_flow_.active() || errand_.active();
        // The Phantom Sphere (ph_sphere.hpp): a touch sequence too, from the icon's tap to the hourglass taken.
        if (s_.auto_hourglass.load()) {
            // (with Lock-on on, LT held is its own: a tap draws)
            const bool lt = sphere_lt_.step(vraw_.lt, (!live || s_.sphere_lt.load()) && !item_ready_,
                                            s_.lock_on.load() && s_.pad_play.load());
            const bool key = live && s_.sphere_key.load();
            ph::sphere::AutoDraw::In in;
            in.on = true;
            in.view = ph::sphere::read([this](uint32_t a) { return rt_->peek32(a); }, ph::warp::current_course(),
                                       ph::sphere::release(s_.europe));
            in.press = lt || (key && !sphere_last_key_);
            // (nor while the player holds the controller's pointer down on the touch screen: that pen is theirs)
            in.busy = seq_busy || overlay_input || (pointer_.shown() && (held & ntr::KeyA));
            if (in.view.here && (in.view.open || in.press || sphere_.busy())) {
                in.paused = (rt_->peek32(0x027E0C68 + 0x04) & 0xFF) != 0;  // (gMessageManager: a message)
                std::vector<ntr::ObjRect> objs;
                uint32_t objs_seq = 0;
                ph::touch_objs(1, objs, objs_seq);
                in.paused |= ph::pause::stripes(objs);
            }
            sphere_last_key_ = key;
            const bool was = sphere_.busy();
            const ntr::TouchPoint pen = sphere_.step(in);
            if (sphere_.busy()) seq_busy = true, seq_touch = pen, touching = pen.on, tx = pen.x, ty = pen.y;
            if (sphere_.busy() && !was)  // (the log: what began it)
                std::fprintf(stderr, "sphere: begun by %s (frame %llu)\n", !in.press ? "its icon" : lt ? "LT" : "R",
                             (unsigned long long)f);
            if (!sphere_.busy() && was)
                std::fprintf(stderr, "sphere: done, open %d, time stopped %d (frame %llu)\n", int(in.view.open),
                             in.view.stopped, (unsigned long long)f);
        } else if (sphere_.busy()) {
            sphere_.reset();
        }
        const ntr::VehicleRaw overlay_raw = vraw_;
        const uint32_t overlay_held = held, overlay_pressed = pressed | (held & ~overlay_last_held_);
        overlay_last_held_ = held | pressed;
        if (std::hypot(overlay_raw.rx, overlay_raw.ry) < 0.3f) wheel_stick_rest_ = false;
        bool right_rests = overlay_input || wheel_stick_rest_;
        if (overlay_input) vraw_ = {}, held = held_buttons = pressed = 0, pad_up = false;
        if (right_rests) vraw_.rx = vraw_.ry = 0.0f;
        if (save_flow_.dialog_open()) touching = false;
        // The ship (ph_boat.hpp): at sea with its lever on the touch screen, its own buttons and keys (boat_map) go,
        // stop, jump, fire and open the chart, whatever the ROM and without Button actions (the main loop sends them as
        // boat_buttons and keeps them from the DS meanwhile). The sea without the lever (the chart, a scene) is
        // Map: the touch screen is the stylus's, the pointer's on a controller. The mode is published
        // for the main loop (its keys, the touch zones) and drawn from on the next frame.
        // (dev_tools()->frame below reads the course; last frame's is used here)
        const auto sea_peek = [this](uint32_t a) { return rt_->peek32(a); };
        const ph::boat::Readback boat_rb =
            ph::boat::lever_at_sea(ph::sailing::lever_with_route(ph::boat::read(ph::boat::release_addresses(), sea_peek),
                                                                 ph::sailing::read_route(ph::sailing::release_addresses(), sea_peek)),
                                   ph::warp::current_course());
        // (the deck: the touch screen's own sprites, read at sea - ph_boat.hpp deck_from_screen - and kept while the
        // ship's own touches are down and a moment after, as the game slides the Menu button away meanwhile; never with
        // the 3D up top - the chart from Route - nor with a message box open, Linebeck talking)
        const bool at_sea = (s_.boat.load() & 1) && ph::warp::current_course() == 0;
        const bool ship_battle = (s_.boat.load() & 1) && ph::warp::current_course() == ph::boat::kShipBattle;
        // (the Cannon Game: the ship sails itself there too, and the game shows neither its lever nor its Menu button)
        const bool cannon_game = (s_.boat.load() & 1) && ph::warp::current_course() == ph::boat::kCannonGame;
        int deck = -1;
        bool wheel_seen = false;
        ph::boat::Bottom bottom = ph::boat::Bottom::Bar;  // (what stands along the bottom of the deck's screen)
        if (rt_->screen_swap() || (rt_->peek32(0x027E0C68 + 0x04) & 0xFF) != 0) {
            deck = 0;
        } else if (sea_objs_) {
            std::vector<ntr::ObjRect> objs;
            uint32_t objs_seq = 0;
            ph::touch_objs(1, objs, objs_seq);
            deck = cannon_game ? int(ph::boat::jump_shown(objs)) : ph::boat::deck_from_screen(objs);
            if (deck == 0 && last_boat_mode_ == int(ntr::VehicleMode::Boat) && deck_hold_ > 0) deck = 1;
            if (cannon_game && deck == 1) bottom = ph::boat::Bottom::Jump;
            else if (ph::menus::menu_button_at(objs, 16, 180))
                bottom = ph::boat::route_shown(objs) ? ph::boat::Bottom::Buttons : ph::boat::Bottom::NoRoute;
            const uint32_t cams = rt_->peek32(ph::freecam::kCameraManager);
            const auto in_ram = [](uint32_t p) { return p >= 0x02000000u && p < 0x02400000u - 0x200u && !(p & 3); };
            const uint32_t cam = in_ram(cams) ? rt_->peek32(cams + 4) : 0;
            wheel_seen = at_sea && deck == 1 && in_ram(cam) &&
                         ph::minigames::at_wheel(rt_->peek32(cam + ph::freecam::kCameraCtrl), objs);
        }
        ntr::VehicleMode boat_mode = (s_.boat.load() & 1) ? ph::boat::mode(ph::warp::current_course(), boat_rb, deck)
                                                          : ntr::VehicleMode::None;
        // (a conversation's answers up: the buttons are the choice selector's, the game's)
        if (boat_mode == ntr::VehicleMode::Boat && boat_answers_) boat_mode = ntr::VehicleMode::Map;
        ntr::pad::vehicle_mode.store(int(boat_mode));
        const bool left_handed = ph::boat::left_handed(ph::boat::release_addresses(), [this](uint32_t a) { return rt_->peek32(a); });
        ntr::pad::ship_left.store(left_handed);
        const bool boat_on = boat_mode == ntr::VehicleMode::Boat;
        // (the fog before the Ghost Ship, the ship steered by hand - ph_minigames.hpp: the stick, the keys and the mouse
        // turn the wheel, not the cannon's sight nor the view; the lever is as ever)
        const bool wheel_on = boat_on && wheel_seen && !s_.menu_bar_open.load();
        if (wheel_on != wheel_on_ && ph::padhooks::debug())
            std::fprintf(stderr, "pad: ship's wheel %s (frame %llu)\n", wheel_on ? "on" : "off", (unsigned long long)f);
        wheel_on_ = wheel_on;
        ship_hints_ = boat_on && !s_.menu_bar_open.load(), ship_lever_ = boat_rb.lever, ship_left_ = left_handed, ship_bottom_ = bottom;
        // Free sailing (ph_sailing.hpp): the left stick steers the ship, so the crosshair is the right stick's.
        // (not where the ship has a wheel to steer it by, the fog before the Ghost Ship)
        const bool free_sea = at_sea && !wheel_seen && s_.free_sailing.load() && ph::sailing::release_addresses().known();
        // (the fight with the Ghost Ship steers itself; the crosshair is the same stick's as at sea)
        // (the Cannon Game: nothing to steer, so the right stick always, and the left one and the arrow keys as well)
        const bool right_sight = free_sea || cannon_game || (ship_battle && s_.free_sailing.load());
        // (not the game's Collection, whose pages have the screens as the chart has: its Left and Right are the page arrows')
        const bool sea_chart = free_sea && !boat_on && rt_->screen_swap() && (rt_->peek32(0x027E0C68 + 0x04) & 0xFF) == 0 &&
                               !ph::assist::collection_screen(rt_->peek32(ph::freecam::kUiMode));
        float sight_x = 0.0f, sight_y = 0.0f;
        if (cannon_game && boat_on) {
            const uint32_t keys = (held & ~pad_dpad) | (live ? s_.key_dirs.load() : 0u);  // (the arrows are the ship's keys, too)
            sight_x = float((keys & ntr::KeyRight) != 0) - float((keys & ntr::KeyLeft) != 0);
            sight_y = float((keys & ntr::KeyDown) != 0) - float((keys & ntr::KeyUp) != 0);
            held &= ~ntr::Pointer::kDpad, pressed &= ~ntr::Pointer::kDpad;
        }
        // (nor do they move the cannon's sight: the stick's. With the ship's menu bar open they are its selector's)
        if (boat_on && !s_.menu_bar_open.load()) held &= ~pad_dpad, pressed &= ~pad_dpad;
        // (the salvage arm: its lever is the stick's and the keys' - ph_boat.hpp - and no pointer meanwhile)
        ph::boat::Crane::In crane_in =
            (s_.boat.load() & 1) ? ph::boat::read_crane(rt_->peek32(0x027E077Cu), (rt_->peek32(0x027E0C68u + 0x04u) & 0xFFu) != 0,
                                                        [this](uint32_t a) { return rt_->peek32(a); })
                                 : ph::boat::Crane::In{};
        const uint32_t crane_held = held, crane_pressed = pressed;
        if (crane_in.active) {  // (its keys: not the pointer's nor the menus')
            constexpr uint32_t kArmKeys = ntr::KeyLeft | ntr::KeyRight | ntr::KeyUp | ntr::KeyDown | ntr::KeyB;
            held &= ~kArmKeys, pressed &= ~kArmKeys;
        }
        if (int(boat_mode) != last_boat_mode_ && ph::padhooks::debug())
            std::fprintf(stderr, "pad: ship mode %d -> %d (answers %d, deck %d, hold %d, frame %llu)\n", last_boat_mode_,
                         int(boat_mode), int(boat_answers_), deck, deck_hold_, (unsigned long long)f);
        last_boat_mode_ = int(boat_mode);
        if (crane_in.active != salvage_on_ && ph::padhooks::debug())
            std::fprintf(stderr, "pad: salvage arm %s (frame %llu)\n", crane_in.active ? "on" : "off", (unsigned long long)f);
        salvage_on_ = crane_in.active;
        s_.salvage_arm = crane_in.active;  // (its own buttons: the main loop)
        // (widescreen: the lever goes to the edge with the HUD; so do fishing's gauge and back arrow, not a message's box)
        // (Left-handed the gauge is at the right: to that edge, but not under the phone's buttons there.)
        const bool gauge = ph::warp::current_course() == ph::minigames::kCourseFishing && (rt_->peek32(0x027E0C68u + 0x04u) & 0xFFu) == 0;
        const bool phone_buttons = ntr::pad::left_clear.load() > 0 || ntr::pad::top_clear.load() > 0;
        ntr::set_hud_edge_controls(boat_on, !gauge ? 0 : left_handed && !phone_buttons ? 2 : 1, gauge_in_);
        ntr::set_no_letterbox(fishing_wide_ || one_cam_up_ || single_far_);  // (the catch fills the window; so does the one camera, whose two screens have a bar each)
        // Button actions (ph_actions.hpp): the game's own code reads the player's buttons where it reads the stylus
        // (ph_pad_hooks.cpp); the game itself no longer sees them as buttons, but for Select's screens.
        const bool pad_play = s_.pad_play.load();
        // The controller's pointer (pointer.hpp): a stylus, on any ROM and with or without Button actions. Up by
        // itself where Link cannot move (the game's screens, a conversation), not in a cutscene (nothing to touch);
        // the right stick brings it up anywhere, a cutscene too.
        const uint32_t pc = rt_->peek32(0x027E0FB8);  // gPlayerControl; +0x7C: Link moves this frame
        const uint32_t touch_mode = rt_->peek32(ph::freecam::kUiMode);
        // (a picture on a wall up close, or the Cyclone Slate, fills the touch screen, and the game still says he moves:
        // ph_assist.hpp, WallPicture)
        const bool picture = rt_->peek32(ph::freecam::kGameMode) == 2 && ph::assist::WallPicture::up(touch_mode);
        const bool link_free = pc >= 0x02000000 && pc < 0x02400000 && (rt_->peek32(pc + 0x7C) & 0xFF) != 0 && !picture;
        if (!s_.dizziness.load() && pc >= 0x02000000 && pc < 0x02400000)
            ph::assist::no_dizziness([this](uint32_t a) { return rt_->peek32(a); }, [this](uint32_t a, uint32_t v) { return rt_->poke32(a, v); });
        if ((touch_mode != last_touch_mode_ || link_free != last_link_free_) && ph::padhooks::debug())
            std::fprintf(stderr, "pad: touch screen %u -> %u (Link free %d, frame %llu)\n", last_touch_mode_, touch_mode,
                         int(link_free), (unsigned long long)f);
        last_touch_mode_ = touch_mode, last_link_free_ = link_free;
        // Item aiming "One button" (one_button.hpp): L or R (the player's own buttons for them) is the item's alone: it
        // readies it, aims it and, let go, uses it.
        {
            ntr::OneButton::In oi;
            oi.on = pad_play && s_.pad_mode.load() != 2 && s_.aim_mode.load() == int(ntr::AimMode::OneButton);
            if (oi.on) {
                oi.free = link_free, oi.stop = boat_on || last_cutscene_ || (rt_->peek32(0x027E0C68 + 0x04) & 0xFF) != 0;
                one_keys_.take(held, pressed, one_.busy(), oi.held, oi.pressed);
                oi.touch = touching;
                oi.b_held = held & ntr::KeyB, oi.b_pressed = pressed & ntr::KeyB;
                oi.use = (!s_.rt_mapped.load() && vraw_.rt >= 0.5f) || (held & ntr::KeyA) || (live && s_.aim_mouse_valid.load() && s_.aim_mouse_l.load());
                oi.toggle = s_.item_hold.load() == 1;
                oi.busy = aim_.pen_down() || aim_.routing() || targets_.throwing();
                oi.takes_back = targets_.takes_back(), oi.by_hand = targets_.by_hand();
                const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
                const bool lent = ph::aim::range_bow(ph::warp::current_course(), ph::warp::current_map(), peek);
                const int eq = lent ? int(ph::aim::kBow) : ph::aim::equipped(peek);
                // (a Bombchu's route is drawn on the map, which L or R keeps open: they are as ever for it; driven, it is sent off as the button is let go)
                oi.path = ph::aim::profile_of(eq) == ntr::AimProfile::Path;
                const bool drawn = eq == ph::aim::kBombchuBag && s_.bombchu_mode.load() != 1;
                if (!goron_out_.active && !ph::chudrive::running() && !drawn)
                    oi.way = eq == ph::aim::kBombchuBag ? ntr::OneButton::Way::Press
                                                        : ntr::OneButton::way_of(ph::aim::profile_of(eq), eq == ph::aim::kBombBag);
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
        const bool cutscene = in_cutscene();
        if (cutscene != last_cutscene_ && ph::padhooks::debug())
            std::fprintf(stderr, "pad: cutscene %s (frame %llu)\n", cutscene ? "on" : "off", (unsigned long long)f);
        last_cutscene_ = cutscene;
        // (L or R held: an item held ready - its pointer starts on Link)
        // (never at sea: L or R there would pin the pointer, the cannon's sight, on the ship)
        // (the Shooting Range's bow: in his hands without them)
        const bool range_bow = ph::aim::range_bow(ph::warp::current_course(), ph::warp::current_map(),
                                                  [this](uint32_t a) { return rt_->peek32(a); });
        // "Bombchu: Drive it" (ph_chu_drive.hpp): L or R held, RT or A sends it off - no map, so the game does not see L or R;
        // then the stick (or the direction keys) is its, and RT or A explodes it. Controls: Touch keeps the map.
        {
            const bool mine = s_.bombchu_mode.load() == 1 && pad_play && s_.pad_mode.load() != 2 && link_free && !boat_on && !touching &&
                              ph::aim::equipped([this](uint32_t a) { return rt_->peek32(a); }) == ph::aim::kBombchuBag;
            const bool drives = ph::chudrive::running() && link_free;
            const bool ready = mine && (held & (ntr::KeyL | ntr::KeyR));
            const bool rt_now = !s_.rt_mapped.load() && vraw_.rt >= 0.5f;
            const bool rt_use = (rt_now && !chu_rt_) || (pressed & ntr::KeyA);
            chu_rt_ = rt_now;
            const bool one_now = one_.use() || (s_.aim_mode.load() == int(ntr::AimMode::OneButton) && drives && (held & (ntr::KeyL | ntr::KeyR)));  // (One button: let go sends it off, pressed explodes it)
            const bool use = one_.active() ? one_now && !chu_one_ : rt_use || (one_now && !chu_one_);
            chu_one_ = one_now;
            const auto axis = [&](uint32_t neg, uint32_t pos) { return (held & pos ? 1.0f : 0.0f) - (held & neg ? 1.0f : 0.0f); };
            const float kx = axis(ntr::KeyLeft, ntr::KeyRight), ky = axis(ntr::KeyUp, ntr::KeyDown);
            const bool keys = kx != 0 || ky != 0;
            ph::chudrive::set_input(link_free, ready && use && !drives, drives && use, keys ? kx : vraw_.lx, keys ? ky : vraw_.ly);
            if (ready || drives) {
                const uint32_t gone = ntr::KeyL | ntr::KeyR | ntr::KeyA | (drives ? uint32_t(ntr::KeyB) | ntr::Pointer::kDpad : 0u);
                held &= ~gone, pressed &= ~gone;
            }
        }
        const bool item = pad_play && link_free && !boat_on && ((held & (ntr::KeyL | ntr::KeyR)) || range_bow);
        item_ready_ = item;
        // (the Controls setting: Touch never uses the pointer; Controller always shows it)
        const int mode = s_.pad_mode.load();
        // (Auto: only while a controller is connected - with none, the on-screen buttons and touch alone, as in Touch;
        // the pointer, hidden, would otherwise still take the on-screen A and D-pad)
        const bool pointer_on = mode == 1 || (mode == 0 && s_.pad_connected.load());
        // (the buttons' own ways of playing the touch screen - answers, wares, menu bars, blocks - are the keyboard's too)
        const bool buttons_on = ntr::buttons_play(mode, s_.pad_connected.load(), kHasKeyboard);
        // Item-aware aiming (item_aim.hpp, ph_aim.hpp): the item held ready used its own way, by the gamepad or the
        // mouse, instead of the pointer - unless the setting is Classic, the Controls are Touch, or the item has no
        // way of its own (then the pointer, as before).
        ntr::AimCtx actx = ph::aim::context([this](uint32_t a) { return rt_->peek32(a); },
                                                  held | (range_bow ? uint32_t(ntr::KeyR) : 0u), pad_play && link_free);
        if (range_bow && range_cam_) actx.sight_y = ph::minigames::kRangeSight;
        if (lock_.on()) actx.lock = true, actx.lock_x = lock_.middle_x(), actx.lock_y = lock_.middle_y();  // (just off the picture too)
        const bool aiming = item && mode != 2 && s_.aim_mode.load() != 1 && ntr::ItemAim::supports(actx.profile);
        // (The right stick that aimed rests until it is let go: it would turn the free camera as the item is put away.)
        if (item) aim_stick_rest_ = std::hypot(overlay_raw.rx, overlay_raw.ry) >= 0.3f;
        else if (std::hypot(overlay_raw.rx, overlay_raw.ry) < 0.3f) aim_stick_rest_ = false;
        else if (aim_stick_rest_) right_rests = true, vraw_.rx = vraw_.ry = 0.0f;
        ntr::AimOut aim;
        // (seed_hold: the pen waits a frame or two for a fresh anchor rather than draw from a stale one -
        // while it waits the aim is not stepped, and not reset either)
        if (aiming && !ph::aim::seed_hold()) {
            ntr::AimRaw ar;
            ar.lx = vraw_.lx, ar.ly = vraw_.ly, ar.rx = vraw_.rx, ar.ry = vraw_.ry, ar.lt = lock_lt_ || s_.lt_mapped.load() ? 0.0f : vraw_.lt, ar.rt = s_.rt_mapped.load() ? 0.0f : vraw_.rt;  // (LT held to stay locked on is not its quick action)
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
        } else if (!aiming && aim_.profile() != ntr::AimProfile::None) {
            aim_.reset();
        }
        // (the direction keys aim, or the bow is out: they do not walk Link)
        if (aim_.by_keys() || targets_.by_keys() || (aiming && actx.stand)) held &= ~ntr::Pointer::kDpad, pressed &= ~ntr::Pointer::kDpad;
        if (ph::padhooks::debug()) {
            // (after the step, so want/pen/on/seeded/am are this frame's: a neutral Path press must show
            // on 0 seeded 1 with the anchor still, and the deflection on 1 seeded 0 down on Link)
            char extra[128];
            std::snprintf(extra, sizeof extra, " want %.0f,%.0f pen %.0f,%.0f on %d seeded %d am %.2f age %llu",
                          double(aim_.want_x()), double(aim_.want_y()), double(aim_.pen_x()), double(aim_.pen_y()),
                          aim_.pen_down() ? 1 : 0, aim_.seeded() ? 1 : 0, double(aim_.stick_am()),
                          (unsigned long long)ph::padhooks::link_anchor_age());
            const std::string line = ph::aim::debug_text() + extra + " profile " +
                                     ntr::aim_profile_name(actx.profile) + (aiming ? " (aimed)" : "");
            if (line != aim_debug_) std::fprintf(stderr, "aim: %s (frame %llu)\n", line.c_str(), (unsigned long long)f);
            aim_debug_ = line;
        }
        if (!aiming && aim_.profile() == ntr::AimProfile::None) targets_.reset();
        if (!aiming) aim_targeted_ = false;
        aim_hud_ = aim.hud, aim_active_ = aiming;
        s_.aim_active = aiming;
        // (An item taken out closes Single's big map: it would hide what is aimed at. The map's key opens it again.)
        if (item && !item_out_was_) s_.single_peek = false;
        item_out_was_ = item;
        // (Also on the frame the item comes out, shown or not - a pointer already up for another
        // errand (the map, a menu) otherwise keeps the place it rested at, and a draw from there runs off
        // across the screen. On Link is where an item's pointer starts.)
        if (item && (!pointer_.shown() || !item_was_))
            if (int lx = 0, ly = 0; ph::padhooks::link_on_screen(lx, ly)) pointer_.place(float(lx), float(ly));
        item_was_ = item;
        const int wide_extra = s_.wide_extra.load();
        const int wide_layer = s_.wide_layer.load();
        const int bot_extra = wide_layer != 0 ? wide_extra : 0;
        // A conversation: a message box open (gMessageManager +0x04). The pointer stays away then, as in a cutscene;
        // the choice selector has its messages and choices.
        const bool message = (rt_->peek32(0x027E0C68 + 0x04) & 0xFF) != 0;
        const bool dialogue = message;
        // A page of things to tap that a conversation holds up (ph_assist.hpp): the shipyard's, the Treasure Teller's.
        // (not a shop's screen, the same number: there the choices are the selectors')
        bool talk_page = false;
        {
            const bool talk = dialogue && !cutscene && rt_->peek32(ph::freecam::kGameMode) == 2;
            std::vector<ntr::ObjRect> objs;
            std::vector<ph::padhooks::ShopWareSpot> spots;
            uint32_t seq = 0;
            int seller = -1;
            talk_screen_ = talk && touch_mode == ph::assist::kTalkScreen;
            if (talk_screen_) ph::touch_objs(1, objs, seq);
            talk_page = talk_page_.step(talk, touch_mode, objs, talk_screen_ && ph::padhooks::shop_wares(spots, seller));
        }
        if (dialogue != last_dialogue_ && ph::padhooks::debug())
            std::fprintf(stderr, "pad: dialogue %s (frame %llu)\n", dialogue ? "on" : "off", (unsigned long long)f);
        last_dialogue_ = dialogue;
        // (the phone's floating joystick: a drag over the picture is the stylus's anywhere but here)
        const bool walking = link_free && !cutscene && !message && !item && boat_mode == ntr::VehicleMode::None &&
                             !ph::aim::using_item() && !ph::padhooks::rub_clash();
        if (walking != ntr::pad::walking.exchange(walking) && ph::padhooks::debug())
            std::fprintf(stderr, "pad: walking %s (frame %llu)\n", walking ? "on" : "off", (unsigned long long)f);
        // (...and a menu, a map or a conversation, where its buttons may hide: DsPad waits until it has lasted a moment)
        const bool stylus_only = (message || !link_free) && !item && !crane_in.active &&
                             boat_mode == ntr::VehicleMode::None && !ph::aim::using_item() && !ph::padhooks::rub_clash();
        if (stylus_only != ntr::pad::stylus_screen.exchange(stylus_only) && ph::padhooks::debug())
            std::fprintf(stderr, "pad: stylus screen %s (frame %llu)\n", stylus_only ? "on" : "off", (unsigned long long)f);
        // A map the player opened in the conversation (ph_assist.hpp, MapInTalk): B or A taps its back arrow and the
        // talk goes on. Every input alike (a controller, the keyboard, the phone's on-screen buttons): the pointer
        // stays away in a conversation, so nothing else would. (The map key as the game sees it: Select + Down with
        // Button actions, Down or B without.)
        {
            ph::assist::MapInTalk::In mi;
            mi.talking = dialogue;
            mi.engine_a_top = rt_->engine_a_on_top();
            mi.map_key = ((pressed & ntr::KeyDown) && (!pad_play || (held & ntr::KeySelect))) ||
                         (!pad_play && (pressed & ntr::KeyB));
            mi.busy = touching || choice_.active || shop_.active;  // (the selectors as of last frame)
            mi.map_ready = (rt_->peek32(ph::assist::MapInTalk::kTouchMode) & 0xFF) == ph::assist::MapInTalk::kMapOpen;
            mi.held = held, mi.pressed = pressed;
            const bool was_open = map_talk_.opened();
            map_talk_out_ = map_talk_.step(mi);
            held &= ~map_talk_out_.keys, pressed &= ~map_talk_out_.keys;
            if (ph::padhooks::debug() && (map_talk_.opened() != was_open || (map_talk_out_.touch && map_talk_out_.keys)))
                std::fprintf(stderr, "pad: map in a conversation %s (frame %llu)\n",
                             map_talk_out_.touch ? "closed (back arrow)" : map_talk_.opened() ? "opened" : "gone",
                             (unsigned long long)f);
        }
        // A scene's "Skip" (scene_skip.hpp): Start brings it up, Start again taps it.
        ntr::SceneSkip::Out skip;
        {
            std::vector<ntr::ObjRect> objs;
            uint32_t skip_seq = 0;
            if (cutscene)
                objs = ntr::skip_objs([&](int layer, std::vector<ntr::ObjRect>& o) { ph::touch_objs(layer, o, skip_seq); });
            skip = scene_skip_.step(cutscene, objs, held, pressed);
            held &= ~skip.keys, pressed &= ~skip.keys;
        }
        bool screen_b = false, screen_map = false;  // (B or the map key went down: the log's line, below)
        // The number sign or a symbol door taking the pen (ph_assist.hpp; both only up in a scene the game plays).
        const ph::assist::DrawSpot draw_spot =
            !s_.europe && rt_->peek32(ph::freecam::kGameMode) == 2 && cutscene && !message
                ? ph::assist::draw_spot([this](uint32_t a) { return rt_->peek32(a); }) : ph::assist::DrawSpot::None;
        // A picture on a wall, or the slate (ph_assist.hpp, WallPicture): B taps its back arrow, the map key its Map button.
        {
            std::vector<ntr::ObjRect> objs;
            uint32_t objs_seq = 0;
            if (picture) ph::touch_objs(1, objs, objs_seq);
            ph::assist::WallPicture::In wi;
            wi.mode = rt_->peek32(ph::freecam::kGameMode) == 2 ? touch_mode : 0u;
            wi.objs = &objs;
            // (Select + Down, or Down without Button actions; and L3 or Tab, the Single layout's "Map")
            wi.map_key = (pressed & ntr::KeyDown) && ((held & ntr::KeySelect) || (!pad_play && picture));
            if ((picture || wall_picture_.active()) && s_.single_peek.exchange(false)) wi.map_key = true;
            wi.busy = message || touching;
            wi.no_map = draw_spot == ph::assist::DrawSpot::Sign;
            wi.held = held, wi.pressed = pressed;
            screen_b = (pressed & ntr::KeyB) != 0, screen_map = wi.map_key;
            picture_out_ = wall_picture_.step(wi);
            held &= ~picture_out_.keys, pressed &= ~picture_out_.keys;
            s_.picture_map = wall_picture_.active();
            if (ph::padhooks::debug() && picture_out_.touch && !last_picture_touch_)
                std::fprintf(stderr, "pad: wall picture: tap %d,%d (frame %llu)\n", picture_out_.x, picture_out_.y,
                             (unsigned long long)f);
            last_picture_touch_ = picture_out_.touch;
        }
        // The selector for a conversation's choices (choice_select.hpp): with a controller, Up / Down (the D-pad or
        // the stick) highlight an answer and A chooses it - the game sees a tap on it. While a message box is open,
        // the answers on the touch screen. Its keys are neither the pointer's nor the game's meanwhile; the pointer
        // stays for the rest (B, the right stick). In a cutscene, where the pointer stays away, A also turns a
        // message's page (a tap on it: the same on every ROM). A finger or the mouse on the touch screen still comes
        // first.
        // The free camera (the Free camera setting, ph_freecam.hpp): in plain play on land the right stick turns the
        // camera round Link instead of bringing up the pointer. Both releases.
        bool free_cam_steer = false;
        {
            const bool enabled = s_.free_cam.load() || script_cam_;
            const char* course = ph::warp::course_name(ph::warp::current_course());
            const auto is = [course](const char* name) { return course && std::strcmp(course, name) == 0; };
            const bool on = enabled && rt_->peek32(ph::freecam::kGameMode) == 2 && !is("sea") && !is("boss_last2") &&
                            !is("demo_title") && !boat_on && rt_->peek32(ph::freecam::kUiMode) == 1;
            free_cam_steer = on && live && !message && !cutscene && link_free && !aiming;
            const uint32_t cam =
                free_cam_steer ? ph::freecam::active_camera([this](uint32_t a) { return rt_->peek32(a); },
                                                             ph::freecam::camera_table(s_.europe))
                               : 0;
            ph::freecam::set_enabled(enabled);
            ph::freecam::state().frame(enabled, on, cam != 0, float((right_rests ? 0 : s_.right_x.load())) / 1000.0f,
                                       float((right_rests ? 0 : s_.right_y.load())) / 1000.0f, cam ? rt_->peek32(cam + 0x160) : 0, message || cutscene,
                                       ph::freecam::limits_for(course));
            // (3D between the game's pictures: a quick turn by the player is no camera cut)
            const ntr::freecam::FreeCam& turned = ph::freecam::state();
            if (turned.yaw() != cam_yaw_was_ || turned.height() != cam_height_was_) rt_->camera_by_hand();
            cam_yaw_was_ = turned.yaw(), cam_height_was_ = turned.height();
        }
        // Lock-on (ph_lock.hpp): a controller's LT, pulled with no item out (then it is the item's quick action), on foot
        // with Button actions. It stays while he takes an item out, and aims it. Link's only: not while Gongoron is played.
        {
            const bool lt = vraw_.lt >= (lock_lt_was_ ? 0.3f : 0.5f);
            const bool able = s_.lock_on.load() && !goron_out_.active && pad_play && !message && !cutscene && !overlay_input &&
                              boat_mode == ntr::VehicleMode::None && rt_->peek32(ph::freecam::kGameMode) == 2 &&
                              !ph::minigames::menus_closed(ph::warp::current_course(), ph::warp::current_map(),
                                                           ph::aim::bow_in_hand([this](uint32_t a) { return rt_->peek32(a); }));
            if (!lt) lock_lt_ = false;
            else if (!lock_lt_was_) lock_lt_ = able && link_free && !item;
            lock_lt_was_ = lt;
            const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
            ph::lock::In li;
            li.held = lock_lt_, li.able = able;
            if (li.held || lock_.on())
                li.cam = ph::freecam::active_camera(peek, ph::freecam::camera_table(s_.europe)), li.margin = float(bot_extra);
            li.item = item;
            const uint32_t was = lock_.actor();
            lock_.frame(peek, li, f);
            if (lock_.actor() != was && ph::padhooks::debug())
                std::fprintf(stderr, "pad: lock %08x (frame %llu)\n", lock_.actor(), (unsigned long long)f);
            const ph::padhooks::Locked to{lock_.angle(), lock_.distance()};
            ph::padhooks::set_lock(lock_.on() ? &to : nullptr);
        }
        // The action prompt and the Mercay number sign's "Read" (ph_prompt.hpp, ph_mapobj.hpp). The number sign is read
        // whatever the setting; its drawing panel, a symbol door and the postman's slip get a guide while the controller's
        // pointer is up.
        prompt_ = {};
        draw_panel_ = draw_spot == ph::assist::DrawSpot::Sign ? 2 : draw_spot == ph::assist::DrawSpot::Door ? 1 : 0;
        link_seen_ = false;
        {
            const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
            types_.frame(peek);
            ph::padhooks::set_map_types(&types_);  // (A's map-object stage reads them from the game's side)
            const bool plain = rt_->peek32(ph::freecam::kGameMode) == 2 && !message && !cutscene && link_free &&
                               !boat_on && !aiming;
            if (plain) {
                // (the way the stick steers Link in the world: the free camera's turn in it)
                float way_x = float((overlay_input ? 0 : s_.pointer_stick_x.load())) / 1000.0f, way_z = float((overlay_input ? 0 : s_.pointer_stick_y.load())) / 1000.0f;
                ph::freecam::turn_stick(way_x, way_z, ph::freecam::applied_yaw());
                const uint32_t scene_cam = ph::freecam::active_camera(peek, ph::freecam::camera_table(s_.europe));
                const ph::prompt::Shown sh = chooser_.frame(peek, types_, way_x, way_z, scene_cam, s_.pad_play.load());
                link_seen_ = ph::prompt::link_at(peek, scene_cam, link_at_[0], link_at_[1]);
                if (sh.on && (s_.action_prompt.load() || sh.map_type == ph::prompt::kNumberSign)) prompt_ = sh;
            } else {
                chooser_.reset();
            }
        }
        const float stick_x = live ? float((overlay_input ? 0 : s_.pointer_stick_x.load())) / 1000.0f : 0.0f;
        const float stick_y = live ? float((overlay_input ? 0 : s_.pointer_stick_y.load())) / 1000.0f : 0.0f;
        // The postman's slip (ph_assist.hpp): no page to turn there, a tap would be a dot on it.
        const bool slip = !s_.europe && rt_->peek32(ph::freecam::kGameMode) == 2 && message &&
                          ph::assist::letter_slip([this](uint32_t a) { return rt_->peek32(a); });
        {
            std::vector<ntr::ChoiceBox> answers;
            std::vector<ntr::ShopWare> wares;
            ntr::ChoiceBox page;
            bool turn_page = false;
            if (buttons_on && s_.choice_select.load() && message && !talk_page) {
                // (the answers: their own boxes, or lines of one box beside the question's - Yes / No)
                std::vector<ph::TextBox> top, bottom, bottom_lines;
                ph::text_boxes(0, top);
                ph::text_boxes(1, bottom);
                ph::text_lines(1, bottom_lines);
                std::vector<ntr::ChoiceBox> boxes, lines;
                for (const ph::TextBox& b : bottom) boxes.push_back({b.x0, b.y0, b.x1, b.y1});
                for (const ph::TextBox& b : bottom_lines) lines.push_back({b.x0, b.y0, b.x1, b.y1});
                answers = ntr::find_answers(boxes, lines, int(top.size()), true);
                // (A turns the page only with no pointer up: the pointer brought up by the right stick taps where
                // it is - a shop's wares, a map - and its A is its own)
                if ((cutscene || dialogue) && !pointer_.shown() && !slip) page = ntr::message_box(boxes), turn_page = true;
                if (ph::padhooks::debug()) log_choices(boxes, lines, answers, f);
            } else {
                last_choice_boxes_ = last_choice_lines_ = last_choice_answers_ = 0;
            }
            boat_answers_ = !answers.empty();
            // (a shop's wares to choose from, no answers up: A picks one up, it does not also turn a page. The Single
            // layout's shop page names its keys, so they work on it with no controller too, whatever the settings)
            if (((buttons_on && s_.choice_select.load()) || shop_page_) && answers.empty()) wares = shop_wares(f);
            if (!wares.empty()) turn_page = false;
            choice_ = choice_sel_.step(answers, held, pressed, stick_x, stick_y, turn_page ? &page : nullptr, false,
                                        !pointer_.shown());
            held &= ~choice_.keys, pressed &= ~choice_.keys;
            // The shop's selector (shop_select.hpp): in a shop, the D-pad or the stick moves a highlight between the
            // wares and A picks the highlighted one up (a tap on it); the shop's question after it is the choice
            // selector's again.
            shop_ = shop_sel_.step(choice_.active ? std::vector<ntr::ShopWare>{} : wares, held, pressed, stick_x, stick_y,
                                   shop_page_);
            held &= ~shop_.keys, pressed &= ~shop_.keys;
            if (shop_.active != last_shop_ && ph::padhooks::debug())
                std::fprintf(stderr, "pad: shop selector %s (%d wares, frame %llu)\n", shop_.active ? "on" : "off",
                             shop_sel_.count(), (unsigned long long)f);
            last_shop_ = shop_.active;
            if (choice_.active || shop_.active) vraw_.lx = vraw_.ly = 0.0f;
        }
        // Gongoron on buttons (goron_step): not with an item, a menu, a scene or the pointer up. Rolling, the right stick
        // rests - the pointer it brings up is a touch, and would end the roll - but for the free camera, which is none.
        goron_step(pad_play && link_free && !message && !cutscene && !item && !aiming && !boat_on && !seq_busy &&
                       !overlay_input && !choice_.active && !shop_.active && !menu_.active && !pointer_.shown() &&
                       !s_.adventure_open.load() && rt_->peek32(ph::freecam::kGameMode) == 2 &&
                       rt_->peek32(ph::freecam::kUiMode) == 1,
                   stick_x, stick_y, pad_dpad, held, pressed);
        const bool no_summon = right_rests || goron_out_.takes_camera;
        // The selector for the touch screen's menu bars (menu_select.hpp, ph_menus.hpp): with a controller and Choices
        // with D-pad on, while the Menu bar (land or boat) or the Items bar is open - known by its sprites, as measured
        // - the D-pad moves a highlight between its buttons, A taps the button, B taps the bar's close arrow. Link
        // still walks with the stick (he does with a bar open; a stick set to the D-pad does not move the highlight
        // either: the selector has the buttons' own directions only); the D-pad, A and B are the selector's, and
        // Select + D-pad still opens the game's screens. The right stick brings the pointer instead; the selector takes
        // the bar back when the pointer is put away (B, or a while unused), when the D-pad is pressed (not Select +
        // D-pad), or when a bar opens - the pointer's own tap on Menu or Items: the highlight comes up at once, or once
        // the right stick is let go (MenuYield). Off in a cutscene or a conversation, in a shop, with an item held
        // ready or a block held, and during a touch sequence; nothing but a measured bar turns it on.
        // (the Virtual stylus setting, input_mode.hpp: may the right stick bring the pointer up on foot?)
        const ntr::VirtualStylusMode vstylus = ntr::virtual_stylus_mode(s_.virtual_stylus.load());
        const ph::assist::Sphere sphere_state =
            !s_.europe && rt_->peek32(ph::freecam::kGameMode) == 2 && link_free
                ? ph::assist::phantom_sphere([this](uint32_t a) { return rt_->peek32(a); }) : ph::assist::Sphere::None;
        const bool sphere = sphere_state != ph::assist::Sphere::None && sphere_.by_hand(s_.auto_hourglass.load());
        const bool field_stylus = ntr::field_needs_stylus(pad_play, s_.choice_select.load()) || sphere;
        const bool field_summon = ntr::pointer_policy(ntr::InputMode::Field, vstylus, field_stylus).allow_summon;
        bool menu_put_away = false;  // (the pointer goes this frame: the selector has the bar)
        {
            const bool look = buttons_on && s_.choice_select.load();
            // (at sea: the deck is told by its sprites, above; the adventure menu: the Menu bar's Collection)
            // (the pause screen's HD buttons: HD text on, in play - its stripes are sprites)
            // (and Boss Rush's panel of times goes while it is up, HD text or not)
            const auto* rush = s_.boss_rush.load(std::memory_order_relaxed);
            const bool pause_look = (ph::hd_text_enabled() || (rush && rush->is_active())) &&
                                    rt_->peek32(ph::freecam::kGameMode) == 2;
            ph::set_touch_objs(look || pointer_on || picture || at_sea || ship_battle || cannon_game || fishing_on_ || s_.adventure_ready.load() || wheel_free_ || wheel_button_ || pause_look || cutscene || talk_page || talk_screen_ || (single_hints_ && s_.single_now.load()) || timer_touch_);
            sea_objs_ = at_sea || ship_battle || cannon_game;
            {
                bool paused = false, pause_up = false;
                uint32_t buttons = 0;
                if (pause_look) {
                    std::vector<ntr::ObjRect> objs;
                    uint32_t pseq = 0;
                    ph::touch_objs(1, objs, pseq);
                    const char* course = ph::warp::course_name(ph::warp::current_course());
                    const bool title = course && std::strcmp(course, "demo_title") == 0;
                    std::vector<ph::TextBox> boxes;  // ("Save your progress?": the game's message box, kept clear)
                    ph::text_boxes(1, boxes);
                    pause_up = ph::pause::paused(2, title, rt_->peek32(s_.europe ? ph::pause::kFlagEurope : ph::pause::kFlagUsa), objs);
                    paused = pause_up && boxes.empty() && ph::hd_text_enabled();
                    if (paused) buttons = ph::pause::shown_buttons(objs);
                }
                s_.pause_screen = pause_up;
                // (on after it has stayed up a few frames: between the game's questions and on the way back to play
                // the stripes stay a frame or four with no message box, and the buttons would flash)
                pause_frames_ = paused ? pause_frames_ + 1 : 0;
                if (pause_frames_ < ph::pause::kSettleFrames) buttons = 0;
                if ((buttons != 0) != (s_.pause_hd.load() != 0))
                    std::fprintf(stderr, "pause screen: HD buttons %s (frame %llu)\n", buttons ? "on" : "off",
                                 (unsigned long long)f);
                s_.pause_hd = buttons;
            }
            // (a shop's wares are the shop selector's; a block held: the D-pad pushes and pulls it. L or R held is
            // an item held ready with Button actions off too - the selector's own gate, not `item`: that one also
            // brings the pointer and the aiming. Never at sea, where they are not an item; in the temple's hall
            // they choose the floor, and the selector waits while they are held, as with Button actions on)
            const bool lr_ready = link_free && !boat_on && (held & (ntr::KeyL | ntr::KeyR));
            const bool can = look && link_free && !cutscene && !message && !item && !lr_ready && !aiming && !seq_busy &&
                             !shop_.active && !ph::padhooks::holding_block() && !ph::padhooks::holding_lever();
            ntr::MenuMatch match;
            uint32_t seq = 0;
            const bool debug = ph::padhooks::debug();
            if (can || (look && debug)) {  // (the debug log: the sprites of every screen, to measure new bars)
                std::vector<ntr::ObjRect> objs;
                ph::touch_objs(1, objs, seq);
                if (can) ntr::find_panel(objs, ph::menus::all(), match);
                if (debug) log_menu(objs, seq, match, f);
            }
            ntr::MenuYield::In yi;
            if (live && field_summon && !boat_on && !free_cam_steer)  // (at sea the right stick is the view's, and the pointer the
                                                      // cannon's sight; the free camera's on land)
                yi.right_x = float((no_summon ? 0 : s_.right_x.load())) / 1000.0f, yi.right_y = float((no_summon ? 0 : s_.right_y.load())) / 1000.0f;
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
                std::fprintf(stderr, "pad: menu look %s (look %d free %d cutscene %d message %d item %d aim %d seq %d "
                             "yield %d) (frame %llu)\n", mi.wanted ? "on" : "off", int(look), int(link_free),
                             int(cutscene), int(message), int(item), int(aiming), int(seq_busy), int(yo.yield),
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
            s_.menu_bar_open = menu_.active;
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
        // Fishing (ph_minigames.hpp): the stick or the arrows pull, A held reels, B leaves; no pointer meanwhile.
        ph::minigames::FishingIn fish;
        // (not only with a controller, as the pointer: the keyboard fishes too; a finger or the mouse still comes first)
        fish.active = mode != 2 && !message && !cutscene && ph::warp::current_course() == ph::minigames::kCourseFishing;
        if (fish.active) {
            const auto axis = [&](uint32_t neg, uint32_t pos) { return float(!!(held & pos)) - float(!!(held & neg)); };
            fish.x = std::clamp(stick_x + axis(ntr::KeyLeft, ntr::KeyRight), -1.0f, 1.0f);
            fish.y = std::clamp(stick_y + axis(ntr::KeyUp, ntr::KeyDown), -1.0f, 1.0f);
            fish.reel = (held & ntr::KeyA) != 0;
            fish.leave_pressed = (pressed & ntr::KeyB) != 0;
            fish.assist = s_.fishing_assist.load();
            for (int layer = 0; layer < 2 && !fish.hud.gauge; layer++) {
                std::vector<ntr::ObjRect> objs;
                uint32_t objs_seq = 0;
                ph::touch_objs(layer, objs, objs_seq);
                fish.hud = ph::minigames::read_fishing(objs);
            }
            constexpr uint32_t kFishKeys = ntr::Pointer::kDpad | ntr::KeyA | ntr::KeyB;
            held &= ~kFishKeys, pressed &= ~kFishKeys;
        }
        if (fish.active != fishing_on_ && ph::padhooks::debug())
            std::fprintf(stderr, "pad: fishing %s (frame %llu)\n", fish.active ? "on" : "off", (unsigned long long)f);
        fishing_on_ = fish.active;
        const ntr::TouchPoint fish_touch = fishing_.step(fish);
        // The ship's wheel: the stick or the arrows, taken before the pointer would have them.
        float wheel_x = 0.0f;
        if (wheel_on) {
            constexpr uint32_t kTurnKeys = ntr::KeyLeft | ntr::KeyRight;
            // (Left and Right are also the ship's own steering keys, free sailing's: vehicle_binds.cpp)
            const uint32_t steer = live ? s_.boat_buttons.load() : 0u;
            const bool right = (held & ntr::KeyRight) || (steer & ntr::kVbSteerRight);
            const bool left = (held & ntr::KeyLeft) || (steer & ntr::kVbSteerLeft);
            wheel_x = std::clamp(stick_x + float(right) - float(left), -1.0f, 1.0f);
            held &= ~kTurnKeys, pressed &= ~kTurnKeys;
        }
        ntr::Pointer::Input pin;
        // Scenes are the choice selector's (Choices with D-pad on): no pointer in a cutscene or a conversation, nor in
        // the moments around them where Link still cannot move (between two pages, a conversation's last words, the
        // frames before he is free again). It comes up by itself only once Link has been held a moment with no
        // scene (a game screen: the menu, the map, the Collection), or at once with an item out, or the right stick.
        // (but a page of things to tap in a conversation - the shipyard's parts, the Treasure Teller's - is such a screen)
        const bool scene = cutscene || (dialogue && !talk_page && s_.choice_select.load());
        // (a block or a pull lever held with the buttons: Link cannot walk, but the D-pad and the stick work it - no
        // pointer, which coming up would take the direction from the hook that pulls it)
        const bool at_block = ph::padhooks::holding_block() || ph::padhooks::holding_lever();
        scene_quiet_ = scene || link_free || at_block ? 0 : std::min(scene_quiet_ + 1, kSceneSettle);
        // After a scene it waits for the player: hidden until the D-pad or the stick is pushed (a scene the checks
        // above do not know - the train pulling out of a station - is played on with no pointer in the way).
        if (scene && s_.choice_select.load()) scene_wait_ = true;
        else if ((pressed & ntr::Pointer::kDpad) || std::hypot(stick_x, stick_y) > 0.5f || link_free || item || talk_page)
            scene_wait_ = false;
        else if ((pressed & ntr::KeyB) && rt_->peek32(ph::freecam::kGameMode) == 2 && ph::assist::back_arrow(touch_mode))
            scene_wait_ = false;  // (B is the back arrow's: a controller leaves a screen with no stick pushed first)
        // (Through a door the pointer stays away, a stick held or not, until he is the player's again there.)
        const uint32_t exits = ph::warp::exits_asked();
        const bool door = door_.step(exits != door_asked_, link_free, boat_on || talk_page || (rt_->peek32(ph::freecam::kGameMode) == 2 && ph::assist::back_arrow(touch_mode)));
        door_asked_ = exits;
        if (door) scene_quiet_ = 0;
        const bool settled = !s_.choice_select.load() || (scene_quiet_ >= kSceneSettle && !scene_wait_);
        // What the player is doing, and whether the pointer may come up for it (input_mode.hpp, the Virtual stylus setting).
        // (at sea, CannonAim owns the cannon reticle; pointer_ stays off while boat_rb.valid tells deck from chart)
        ntr::InputModeSignals msig;
        const char* course_now = ph::warp::course_name(ph::warp::current_course());
        msig.main_menu = ph::assist::main_menu(rt_->peek32(ph::assist::kGameMode),
                                               course_now && std::strcmp(course_now, "demo_title") == 0);
        msig.overlay_menu = s_.adventure_open.load();  // (the quick wheel too)
        if (pointer_on || cutscene || !game_over_.ended()) {  // (the pause screen and Game Over: played as the title is)
            std::vector<ntr::ObjRect> objs;
            uint32_t pause_seq = 0;
            ph::touch_objs(1, objs, pause_seq);
            // (followed with no controller too: one may be connected at its questions)
            msig.main_menu |= game_over_.step(cutscene, ph::warp::current_course(), objs) ||
                              (pointer_on && !cutscene &&
                               ph::pause::needs_pointer(rt_->peek32(ph::assist::kGameMode), msig.main_menu, message, objs));
        }
        msig.save_screen = save_flow_.active();
        msig.cutscene = cutscene;
        msig.minigame = crane_in.active;
        msig.shop = shop_.active;
        msig.dialogue = scene || choice_.active;
        msig.menu_bar = menu_.active;
        msig.map_chart = boat_mode == ntr::VehicleMode::Map;
        msig.vehicle = boat_on && boat_rb.valid;
        msig.link_free = link_free;
        msig.at_block = at_block;
        msig.item_aiming = aiming;
        msig.item_unmapped = item && !aiming;
        ntr::PointerGate gate;
        gate.pointer_on = pointer_on, gate.scene = scene || door, gate.settled = settled, gate.live = live;
        gate.right_stick_taken = aiming || boat_on;
        gate.field_needs_stylus = field_stylus;
        const ntr::PointerWant want = ntr::keyboard_want(ntr::pointer_want(msig, gate, vstylus), pointer_on, buttons_on, vstylus,
                                                         talk_page || ph::assist::back_arrow(touch_mode),
                                                         talk_page || game_over_.up || (rt_->peek32(ph::freecam::kGameMode) == 2 && ph::assist::collection_screen(touch_mode)));
        pin.needed = want.needed, pin.can_summon = want.can_summon && (!door || msig.main_menu), pin.back_only = want.back_only;
        // (Link's stick puts a pointer brought up on demand away; not from the hourglass drawn over a battle, or at the wheel)
        pin.walks = link_free && !cutscene && !at_block && !boat_on && sphere_state != ph::assist::Sphere::Open;
        // The postman's slip (ph_assist.hpp): the pointer is the pen, up at once whatever Virtual stylus says - there is
        // no other way to sign with a controller, and none on without signing.
        if (slip) {
            pin.needed = pointer_on, pin.can_summon = pin.back_only = false;
            pin.draw = pin.no_back = true, pin.draw_ready = slip_frames_ >= ph::assist::kSlipOpens, draw_panel_ = 1;
            if (slip_frames_ == 0) pointer_.place(float(ph::assist::kSlipX), float(ph::assist::kSlipY));
        } else if (draw_spot != ph::assist::DrawSpot::None) {
            // A symbol door: the same. The number sign can be left (B, WallPicture's), so there the setting's Off holds.
            pin.needed = pointer_on && (draw_spot == ph::assist::DrawSpot::Door || vstylus != ntr::VirtualStylusMode::Off);
            pin.can_summon = pin.back_only = false;
            pin.draw = pin.no_back = true;
            if (draw_spot_was_ == ph::assist::DrawSpot::None)
                pointer_.place(float(ph::assist::kDrawX), float(ph::assist::kDrawY));
        } else if (torch_map) {
            // Astrid's torch map: the game has no way back from it but the three marks, so here too whatever the setting.
            // (draw: the A that closed the text before it marks nothing)
            // (with no controller too: the keys move it, unless the mouse was used last)
            pin.needed = pointer_on || (buttons_on && !puzzle_hand), pin.can_summon = pin.back_only = false;
            pin.draw = pin.no_back = true;
            if (!torch_map_was_) pointer_.place(float(ph::assist::kDrawX), float(ph::assist::kDrawY));
            draw_panel_ = 6;
        } else if (chart_by_hand) {
            // The first sea chart, by hand: the same, the pointer is what rubs it.
            pin.needed = pointer_on || (buttons_on && !puzzle_hand), pin.can_summon = pin.back_only = false;
            pin.draw = pin.no_back = true;
            if (!chart_hand_was_) pointer_.place(float(ph::assist::kDrawX), float(ph::assist::kDrawY));
            draw_panel_ = 7;
        } else if (ph::assist::draw_page(touch_mode)) {
            pin.draw = true;
        } else if (talk_page || (rt_->peek32(ph::freecam::kGameMode) == 2 && ph::assist::collection_screen(touch_mode))) {
            std::vector<ntr::ObjRect> objs;
            uint32_t objs_seq = 0;
            ph::touch_objs(1, objs, objs_seq);
            ph::assist::page_exit(touch_mode, objs, pin.back_x, pin.back_y);  // (else the back arrow)
        }
        // (a Phantom Sphere: its guide too, before the pointer is up as well, where the right stick would bring it)
        const bool sphere_icon = sphere && sphere_state == ph::assist::Sphere::Ready;
        if (sphere) draw_panel_ = pointer_.shown() ? (sphere_icon ? 5 : 3) : want.can_summon && !free_cam_steer ? 4 : 0;
        if (sphere_icon && !pointer_.shown())  // (on the sphere's icon as it comes up)
            pointer_.place(float(ph::assist::kSphereX), float(ph::assist::kSphereY));
        if (slip != (slip_frames_ > 0) && ph::padhooks::debug())
            std::fprintf(stderr, "pad: signature slip %s (frame %llu)\n", slip ? "up" : "gone", (unsigned long long)f);
        if (draw_spot != draw_spot_was_ && ph::padhooks::debug())
            std::fprintf(stderr, "pad: drawing spot %d (frame %llu)\n", int(draw_spot), (unsigned long long)f);
        slip_frames_ = slip ? slip_frames_ + 1 : 0, draw_spot_was_ = draw_spot, torch_map_was_ = torch_map, chart_hand_was_ = chart_by_hand;
        const ntr::InputMode input_mode = ntr::classify_input_mode(msig);
        if (input_mode != last_input_mode_ && ph::padhooks::debug())
            std::fprintf(stderr, "pad: mode %s -> %s (virtual stylus %s, needed %d, summon %d, frame %llu)\n",
                         ntr::input_mode_name(last_input_mode_), ntr::input_mode_name(input_mode),
                         ntr::virtual_stylus_mode_name(vstylus), int(want.needed), int(want.can_summon),
                         (unsigned long long)f);
        last_input_mode_ = input_mode;
        {  // (the system's mouse cursor, hidden while playing: whether the mouse has to point at something)
            const bool points = (field_stylus && !s_.rom_patched) || mode == 2 || dialogue || slip || draw_spot != ph::assist::DrawSpot::None ||
                                ph::assist::draw_page(touch_mode) || chart_rub_on_ || torch_map || wheel_on || (aiming && aim_.mouse_unmarked());
            s_.cursor_not_needed = ntr::cursor_not_needed(input_mode, (aiming && !aim_.mouse_unmarked()) || (s_.cannon_active.load() && !wheel_on), points);
            s_.cursor_ms = SDL_GetTicks();
        }
        if (menu_put_away) pin.can_summon = false;  // (the menu selector took the bar: the pointer goes)
        if (crane_in.active || fish.active || wheel_on || chart_rubbing || torch_marking) pin.needed = pin.can_summon = pin.back_only = false;
        // (the torch map and the chart end at the DS picture's edge: beyond it a mark would not be where the pointer is)
        pin.held = held, pin.pressed = pressed, pin.item = item;
        pin.wide_extra = torch_map || chart_by_hand ? 0 : bot_extra;
        if (!pointer_on && pin.needed && !pointer_.visible(false)) pin.held &= ~ntr::KeyA, pin.pressed &= ~ntr::KeyA;  // (no touch before it is seen)
        // (at sea A is the ship's: a short tap where the sight points - below - not the pointer's touch held with A,
        // which the game takes for the view's drag)
        // (A going down: the phone's controller gives A as held only, no press of its own)
        // (only where the lever is read - USA so far, ph_boat.cpp: elsewhere boat_on cannot tell the chart from the
        // deck, so A stays the pointer's plain touch - a quick press still fires, held it draws the route on the chart)
        const bool sea_a = boat_on && boat_rb.valid;
        const bool a_down = (held & ntr::KeyA) != 0;
        const bool sea_fire = sea_a && ((pressed & ntr::KeyA) || (a_down && !sea_a_held_));
        sea_a_held_ = a_down;
        if (sea_a) pin.held &= ~ntr::KeyA, pin.pressed &= ~ntr::KeyA;
        if (live) {
            if (!choice_.active && !shop_.active) pin.stick_x = stick_x, pin.stick_y = stick_y;
            if (!boat_on && !free_cam_steer)  // (the free camera's right stick is not the pointer's)
                pin.right_x = float((no_summon ? 0 : s_.right_x.load())) / 1000.0f, pin.right_y = float((no_summon ? 0 : s_.right_y.load())) / 1000.0f;
        }
        // (the chart, free sailing: the D-pad's Left and Right go from harbour to harbour - ph_sea_chart.hpp)
        if (sea_chart && pointer_.shown()) {
            constexpr uint32_t kSides = ntr::KeyLeft | ntr::KeyRight;
            if (const uint32_t side = pressed & kSides; side && !launch_.busy()) {
                const int h = ph::seachart::next_harbour(ph::warp::current_map(), pointer_.x(), pointer_.y(),
                                                         side & ntr::KeyRight ? 1 : -1);
                if (h >= 0) pointer_.place(float(ph::seachart::harbours()[size_t(h)].x),
                                           float(ph::seachart::harbours()[size_t(h)].y));
            }
            pin.held &= ~kSides, pin.pressed &= ~kSides, held &= ~kSides, pressed &= ~kSides;
        }
        {  // (the Bombchu's map: the pointer starts on Link, RT draws too, the D-pad goes to GO! - ph_chu_map.hpp)
            ph::chumap::ChuMap::In ci;
            ci.on = live && pointer_on && !boat_on && ph::chumap::up(touch_mode);
            ci.open = touch_mode == ph::chumap::kOpen;
            if (ci.on) {
                std::vector<ntr::ObjRect> objs;
                uint32_t objs_seq = 0;
                ph::touch_objs(1, objs, objs_seq);
                ci.seen = ph::chumap::look(objs);
                ci.held = pin.held, ci.pressed = pin.pressed, ci.rt = s_.rt_mapped.load() ? 0.0f : vraw_.rt;
                ci.stick = std::hypot(pin.stick_x + pin.right_x, pin.stick_y + pin.right_y);
            }
            const ph::chumap::ChuMap::Out co = chu_map_.step(ci);
            if (ci.seen.asks != chu_asks_ && ph::padhooks::debug())
                std::fprintf(stderr, "pad: Bombchu map %s (frame %llu)\n", ci.seen.asks ? "asks GO! or CANCEL" : "asks no more",
                             (unsigned long long)f);
            chu_asks_ = ci.seen.asks;
            if (co.move) pointer_.jump(co.x, co.y);
            if (co.a) pin.held |= ntr::KeyA;
            if (co.a_pressed) pin.pressed |= ntr::KeyA;
            pin.held &= ~co.keys, pin.pressed &= ~co.keys;
        }
        pointer_.set_speed(s_.pointer_speed.load());
        const bool was_pointing = pointer_.shown();
        const ph::actions::Pointer::Touch pt = pointer_.step(pin);
        const bool pointing = pointer_.shown();
        if (pin.back_only && !pin.item) held &= ~ntr::KeyB, pressed &= ~ntr::KeyB;  // (B is the back arrow's, with no pointer)
        // (B put the pointer away: that B is not also the sword's)
        if (was_pointing && !pointing && (pressed & ntr::KeyB)) held &= ~ntr::KeyB, pressed &= ~ntr::KeyB;
        if (pointing != was_pointing && ph::padhooks::debug())
            std::fprintf(stderr, "pad: pointer %s%s (link_free %d needed %d ship mode %d lever %d/%d, frame %llu)\n",
                         pointing ? "on" : "off", pointer_.summoned() ? " (right stick)" : "", int(link_free),
                         int(pin.needed), int(boat_mode), int(boat_rb.valid), int(boat_rb.lever), (unsigned long long)f);
        // (the Cannon Game: the game counts Link as free to act there, so his A was a second shot, straight ahead)
        ph::padhooks::set_active(pad_play && !pointing && !(cannon_game && boat_on));
        ph::padhooks::set_placing(pad_play);
        ph::padhooks::set_clean_keys(pad_play);  // (Layout below gives the game its buttons: a patch's own checks aside)
        // (aiming: Link walks while the pen is up, stands while it is down; A and B are the item's, not his)
        const bool walk = !choice_.active && !shop_.active && !aim.suppress_move && !ph::chudrive::running();  // (Link stands while he drives a Bombchu)
        ph::padhooks::set_stick(walk ? stick_x : 0.0f, walk ? stick_y : 0.0f);
        // A controller's D-pad is for menus: it does not walk Link (a block or a lever held still takes it, and Select's screens).
        if (link_free && !pointing && !choice_.active && !shop_.active && !at_block && !(held & ntr::KeySelect))
            held &= ~pad_dpad, pressed &= ~pad_dpad;
        constexpr uint32_t kItemKeys = ntr::KeyA | ntr::KeyB;
        ph::padhooks::set_buttons(aiming ? held & ~kItemKeys : held, aiming ? pressed & ~kItemKeys : pressed);
        if (pad_play) play_.step(held, pressed);
        else play_.reset();
        // (the pointer up: the game does not also see its buttons - Button actions' Layout already takes them away)
        if (pointing && !pad_play) held &= ~ntr::Pointer::kKeys, pressed &= ~ntr::Pointer::kKeys;
        s_.pointer_shown = pointer_.visible(pointer_on) || aiming;
        if ((screen_b || screen_map) && rt_->peek32(ph::freecam::kGameMode) == 2 && touch_mode != 1) {  // (for a player's log: input_mode.hpp)
            ntr::ScreenPress sp;
            sp.b = screen_b, sp.map = screen_map, sp.screen = int(touch_mode), sp.link_free = link_free;
            sp.pad = s_.pad_connected.load(), sp.pointer = pointing, sp.controls = mode, sp.stylus = int(vstylus), sp.finger = touching;
            sp.tap = !touching && (picture_out_.touch || (pt.on && pt.is_ds));
            sp.x = picture_out_.touch ? picture_out_.x : pt.x, sp.y = picture_out_.touch ? picture_out_.y : pt.y;
            std::fprintf(stderr, "%s (frame %llu)\n", ntr::screen_press_line(sp).c_str(), (unsigned long long)f);
        }
        if (map_talk_out_.touch && !touching)  // (the map opened in a conversation: its back arrow, DS pixels)
            touching = true, tx = ph::assist::MapInTalk::kBackX, ty = ph::assist::MapInTalk::kBackY;
        if (picture_out_.touch && !touching) touching = true, tx = picture_out_.x, ty = picture_out_.y;  // (DS pixels)
        if (live) {
            // (the left stick or the direction keys move the arm; the right stick, the triggers or up and down set its speed)
            const auto key = [&](uint32_t less, uint32_t more) { return float((crane_held & more) != 0) - float((crane_held & less) != 0); };
            const float up_down = std::fabs(vraw_.ry) > std::fabs(stick_y) ? vraw_.ry : stick_y;
            crane_in.along = std::fabs(stick_x) > crane_in.dead ? stick_x : key(ntr::KeyLeft, ntr::KeyRight);
            crane_in.speed = std::fabs(up_down) > crane_in.dead ? up_down : vraw_.rt - vraw_.lt + key(ntr::KeyUp, ntr::KeyDown);
            const ntr::TouchPoint lever = crane_.step(crane_in);
            if (!crane_in.active) crane_back_ = 0;
            else if (crane_pressed & ntr::KeyB) crane_back_ = 4;
            if (crane_back_ > 0) {
                crane_back_--, crane_.reset();
                if (!touching) touching = true, tx = ph::boat::Crane::kBackX, ty = ph::boat::Crane::kBackY;
            } else if (lever.on && !touching) {
                touching = true, tx = lever.x, ty = lever.y;  // (DS pixels)
            }
        }
        if (fish_touch.on && !touching) touching = true, tx = fish_touch.x, ty = fish_touch.y;  // (DS pixels)
        if (choice_.touch && !touching) touching = true, tx = choice_.x, ty = choice_.y;  // (DS pixels already)
        if (skip.touch && !touching) touching = true, tx = skip.x, ty = skip.y;           // (a scene's "Skip")
        if (shop_.touch && !touching) touching = true, tx = shop_.x, ty = shop_.y;        // (the game's own pixels)
        if (menu_.touch && !touching) touching = true, tx = menu_.x, ty = menu_.y;        // (DS pixels already)
        if (aim.touch.on && !touching) touching = true, tx = aim.touch.x, ty = aim.touch.y;  // (DS pixels)
        if (aim.blow) blow_sample = true;
        if (pt.on && !touching) {
            int px = pt.x;
            if (!pt.is_ds && touch_hud_moved()) {
                std::lock_guard<std::mutex> lock(s_.hud_mutex);
                px = ntr::unmove_hud_x(pt.x, pt.y, s_.hud.data(), s_.hud_count);
            }
            touching = true, tx = px, ty = pt.y;
        }
        if (int x = 0, y = 0; ph::padhooks::tap(x, y) && !touching && !torch_marking) touching = true, tx = x, ty = y;  // (A: a tap)
        const bool player_touch = touching && !seq_busy;  // (free sailing: before the ship's own touches)
        ntr::VehicleIntent sea_in;
        if (boat_on) {
            vraw_.buttons |= live ? s_.boat_buttons.load() : 0u;
            if (sight_x != 0.0f || sight_y != 0.0f) vraw_.buttons &= ~ntr::kVbLook;  // (W, A, S, D aiming there: not the view as well)
            if (wheel_on) {  // (Go and Stop only: no Jump, no chart, and a touch for a shot or the view would steer)
                vraw_.buttons &= ntr::kVbGearUp | ntr::kVbGearDown;
                vraw_.lx = vraw_.ly = vraw_.rx = vraw_.ry = 0.0f;
                vraw_.mouse_right = false;
            }
            if (ship_battle) vraw_.buttons &= ~(ntr::kVbJump | ntr::kVbMap);  // (the game shows neither there: a tap would be a shot)
            if (cannon_game) {
                vraw_.buttons &= ~ntr::kVbMap;  // (no Route there: a tap would be a shot)
                if (std::hypot(vraw_.lx, vraw_.ly) > std::hypot(vraw_.rx, vraw_.ry)) vraw_.rx = vraw_.lx, vraw_.ry = vraw_.ly;
                vraw_.lx = vraw_.ly = 0.0f;
            }
            if (!vraw_.mouse_right) vraw_.mouse_dx = vraw_.mouse_dy = 0;  // (the mouse turns the view only with its right button)
            if (live) s_.vtouch.take(vraw_);  // (the touch zones: Go, Stop, Jump, the view's taps and drags)
            int lx = 128, ly = 125;  // (Link on the deck, as the aim log shows it at sea, until known)
            ph::padhooks::link_on_screen(lx, ly);
            ntr::CannonRaw craw;
            // (not where the lever is not read: there the chart cannot be told from the deck, so the mouse and the
            // pointer stay the stylus's. Nor before the ship has its cannon)
            craw.use_right_stick = right_sight;
            craw.active = !wheel_on && boat_rb.valid && (cannon_game || ph::boat::has_cannon([this](uint32_t a) { return rt_->peek32(a); }));
            if (std::hypot(vraw_.rx, vraw_.ry) <= ntr::CannonAim::kDeadZone) craw.kb_dx = sight_x, craw.kb_dy = sight_y;  // (the arrow keys)
            craw.show_idle = pointer_on;
            craw.fire_pressed = sea_fire && (pointer_on || cannon_game);
            craw.mouse_valid = live && s_.cannon_mouse_valid.load();
            craw.mouse_x = float(s_.aim_mouse_x.load()) / 16.0f;
            craw.mouse_y = float(s_.aim_mouse_y.load()) / 16.0f;
            craw.mouse_left = live && s_.cannon_mouse_l.load();
            craw.origin_x = float(lx), craw.origin_y = float(ly);
            craw.ahead_x = float(ph::boat::kAheadX), craw.ahead_y = float(ph::boat::kAheadY);
            craw.wide_extra = bot_extra;
            craw.aim_speed = s_.aim_speed.load();
            if (s_.cannon_assist.load() && craw.active && !s_.europe) {
                const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
                ph::boat::cannon_targets(peek, ph::freecam::active_camera(peek, ph::freecam::camera_table(false)), cannon_game,
                                         bot_extra, cannon_targets_);
                craw.targets = &cannon_targets_;
            }
            ntr::CannonOut cout;
            {
                std::lock_guard<std::mutex> lock(s_.hud_mutex);
                const bool moved = touch_hud_moved();
                // (a shot is never a press of the lever, Jump, Menu or Route)
                cout = ntr::cannon_frame(cannon_aim_, craw, vraw_, [&](int x, int y) {
                    return ph::boat::control_at(x, y, boat_rb.lever, boat_rb.left, bottom);
                });
                // (the Fire button there: at the pointer, as ever)
                if (!craw.active && !boat_rb.valid && pointing && (vraw_.buttons & ntr::kVbFire) && !vraw_.aim_valid) {
                    const int sx = int(std::lround(pointer_.x())), sy = int(std::lround(pointer_.y()));
                    int px = ntr::unmove_hud_x(sx, sy, moved ? s_.hud.data() : nullptr, moved ? s_.hud_count : 0), py = sy;
                    if (px == sx) ph::boat::sight_tap(float(lx), float(ly), float(sx), float(sy), px, py);
                    vraw_.aim_valid = true, vraw_.aim_x = float(std::clamp(px, 0, kW - 1)), vraw_.aim_y = float(py);
                }
            }
            cannon_shown_ = cout.shown, cannon_on_target_ = cout.on_target, cannon_x_ = cout.x, cannon_y_ = cout.y;
            s_.cannon_controls = (boat_rb.lever ? (boat_rb.left ? 3 : 1) : 0) | (int(bottom) << 2);
            s_.cannon_active = cout.active || wheel_on;  // (at the wheel too the mouse's press on the view is not the stylus)
            s_.pointer_shown = pointer_.visible(pointer_on) || aiming || cannon_shown_;
            if (ph::padhooks::debug() && cout.fire_pressed)
                std::fprintf(stderr, "pad: ship fires at cannon aim %.0f,%.0f -> tap %.0f,%.0f (src %d, frame %llu)\n",
                             double(cout.x), double(cout.y), double(vraw_.aim_x), double(vraw_.aim_y), int(cout.source),
                             (unsigned long long)f);
            last_vb_ = vraw_.buttons;
            // (free sailing: the right stick is the crosshair's, and turns the view once that is at the screen's edge)
            if (right_sight && cout.active) {
                const float right = 255.0f + float(bot_extra);
                if (!(cout.x <= float(-bot_extra) + 1 && vraw_.rx < 0) && !(cout.x >= right - 1 && vraw_.rx > 0)) vraw_.rx = 0;
                if (!(cout.y <= 1 && vraw_.ry < 0) && !(cout.y >= 190 && vraw_.ry > 0)) vraw_.ry = 0;
            }
            ntr::VehicleIntent in = vehicle_.blend(vraw_, 1.0f / 60.0f);
            if (again_.busy()) in.fire_pressed = false;  // (that shot is still being placed)
            sea_in = in;
            ntr::TouchPoint look;
            boat_.set_invert_view(s_.sea_cam_invert.load());
            boat_.step(in, boat_rb, seq_, look);
            if (boat_.fired()) pulse(ph::assist::kCannonPulse);  // (the Rumble setting: the cannon's shot)
            {   // (the game took no shot at the crosshair: again a little higher)
                const bool shot = boat_.fired() && in.aim_valid && cout.active && cout.source != ntr::CannonSource::Touch;
                if (in.jump_pressed || in.map_pressed || in.throttle >= 0 || in.gear_step || (boat_.fired() && !shot)) again_.cancel();
                int sx = int(in.aim_x), sy = int(in.aim_y);
                const int64_t ball = shot || again_.watching() ? ph::boat::newest_ball([this](uint32_t a) { return rt_->peek32(a); }) : 0;
                if (again_.step(shot, sx, sy, ball, seq_.busy())) {
                    ntr::shot_clear_of(float(lx), float(ly), [&](int x, int y) {
                        return ph::boat::control_at(x, y, boat_rb.lever, boat_rb.left, bottom);
                    }, sx, sy);
                    seq_.tap(sx, sy);
                    if (ph::padhooks::debug()) std::fprintf(stderr, "pad: ship fires again at %d,%d (frame %llu)\n", sx, sy, (unsigned long long)f);
                }
            }
            deck_hold_ = (look.on || seq_.busy()) ? kDeckHold : std::max(deck_hold_ - 1, 0);
            // (debug: the right stick pushed at sea and the view not turning - why, once a second while it lasts)
            if (ph::padhooks::debug() && std::hypot(vraw_.rx, vraw_.ry) > 0.5f && !(look.on && !touching)) {
                if (look_miss_++ % 60 == 0)
                    std::fprintf(stderr,
                                 "pad: view stuck: cam %.2f,%.2f look %d touching %d (%d,%d) seq %d pointing %d "
                                 "answers %d lever %d/%d (frame %llu)\n",
                                 in.cam_dx, in.cam_dy, int(look.on), int(touching), tx, ty, int(seq_.busy()),
                                 int(pointing), int(boat_answers_), int(boat_rb.valid), int(boat_rb.lever),
                                 (unsigned long long)f);
            } else {
                look_miss_ = 0;
            }
            if (look.on && !touching) touching = true, tx = look.x, ty = look.y;
            if (wheel_on && !seq_.busy()) {  // (a tap on the lever comes first)
                ph::minigames::WheelIn wi;
                wi.active = true;
                wi.x = wheel_x;
                wi.mouse = craw.mouse_left, wi.mouse_x = craw.mouse_x;
                const ntr::TouchPoint turn = ph::minigames::Wheel::step(wi);
                if (turn.on != wheel_turning_ && ph::padhooks::debug())
                    std::fprintf(stderr, "pad: wheel %s %d (frame %llu)\n", turn.on ? "held at" : "let go", turn.x,
                                 (unsigned long long)f);
                wheel_turning_ = turn.on;
                if (turn.on && !touching) touching = true, tx = turn.x, ty = turn.y;
            }
            if ((boat_rb.going != boat_going_ || !on_boat_) && ph::padhooks::debug())
                std::fprintf(stderr, "pad: ship %s, lever %s (frame %llu)\n", boat_rb.valid ? "read back" : "not read",
                             !boat_rb.lever ? "not shown" : boat_rb.going ? "go" : "stop", (unsigned long long)f);
            boat_going_ = boat_rb.going;
            on_boat_ = true;
        } else if (on_boat_) {  // (off the ship, or its controls turned off: the next trip starts afresh)
            boat_.reset();
            again_.cancel();
            cannon_aim_.reset();
            cannon_shown_ = false;
            s_.cannon_active = false;
            vehicle_.reset();
            seq_.cancel();
            deck_hold_ = 0;
            on_boat_ = boat_going_ = false;
        }
        if (free_sea) free_sail(f, boat_on, boat_rb, sea_chart, sea_in, player_touch, touching, tx, ty);
        else if (free_map_ >= 0) {
            if (helm_.engaged() || launch_.busy())
                std::fprintf(stderr, "sail: ended (at sea %d, wheel %d, setting %d, course %d; frame %llu)\n", int(at_sea),
                             int(wheel_seen), int(s_.free_sailing.load()), ph::warp::current_course(), (unsigned long long)f);
            helm_.release(), launch_.cancel(), reverse_.reset(), way_.clear();
            free_map_ = -1, free_resume_ = 0, free_auto_ = launch_was_ = helm_logged_ = false;
        }
        ntr::Touch stick_touch;
        if (live && s_.stick_on.load() && !pad_play && !pointing) {  // (a finger on the touch screen comes first; with Button
                                                          // actions the stick is theirs, ph_pad_hooks.cpp)
            const float sx = float(s_.stick_x.load()) / 1000.0f;
            const float sy = float(s_.stick_y.load()) / 1000.0f;
            int x = 0, y = 0;
            if (turns_.stick_free(touching) && stick_.touch_for(*rt_, sx, sy, x, y))
                stick_touch = {true, x, y};
        }
        if (!live || ntr::pad::menu_hold.load()) turns_.drop();
        else {
            const ntr::Touch merged = turns_.frame({touching, tx, ty}, stick_touch);
            touching = merged.down, tx = merged.x, ty = merged.y;
        }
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
        if (s_.br_start_req.load() && !save_slot_ && !load_slot_) {
            if (s_.br_start_req.exchange(0) == 1) br_start_.clear(), start_save(kBossRushSlot);
            else start_load_boss_rush();
        }
        {
            fs::path test;
            {
                std::lock_guard<std::mutex> lock(s_.test_state_mutex);
                if (!load_slot_) test.swap(s_.test_state_load);
            }
            if (!test.empty()) start_load_test(test);
        }
        const bool any_blow = blow || blow_sample;
        if (any_blow != last_blow_ && ph::padhooks::debug())
            std::fprintf(stderr, "pad: blow %s\n", any_blow ? "on" : "off");
        last_blow_ = any_blow;
        if (shout != last_shout_ && ph::padhooks::debug()) std::fprintf(stderr, "pad: shout %s\n", shout ? "on" : "off");
        last_shout_ = shout;
        ph::shout_frame(shout);  // (and Link cries out)
        ntr::set_mic_blow(blow);
        ntr::set_mic_sample(blow_sample);
        ntr::set_mic_shout(shout);  // (a shout comes first: the engine plays nothing else with it)
        // (developer: where Link is, for the debug overlay and the warp; dev_menu.hpp)
        ntr::game::dev_tools()->frame([this](uint32_t a) { return rt_->peek32(a); });
        if (auto* br = s_.boss_rush.load(std::memory_order_relaxed); br && br->is_active()) {
            br->set_host_paused(s_.debug_hold.load() || ntr::pad::menu_hold.load() ||
                                s_.br_ui_blocks.load(std::memory_order_relaxed));
            br->tick_frame();
        }
        // Faster sailing (the Sailing speed setting) and the rumble when Link is hurt (ph_assist.hpp; the
        // same addresses in both releases). Sailing: the ship's lever on the touch screen.
        {
            const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
            sail_.step(boat_rb.valid && boat_rb.lever && !reverse_.on(), ph::assist::sail_percent(s_.sail_speed.load()), peek,
                       [this](uint32_t a, uint32_t v) { return rt_->poke32(a, v); });
            if (const ph::assist::Pulse p = hurt_.step(peek); p.ms) pulse(p);
        }
        // The temple's crest door: the Sea Chart up there takes the crest when the DS is closed (ph_crest.hpp), so the
        // lid is closed and opened for the player once a chart is fully in view.
        if (crest_.step(ph::crest::read([this](uint32_t a) { return rt_->peek32(a); }, ph::warp::current_course(),
                                        ph::warp::current_map()))) {
            std::fprintf(stderr, "crest: a sea chart is open at the crest door: closing the lid (frame %llu)\n",
                         (unsigned long long)f);
            ntr::pulse_lid_close(ph::crest::kLidFrames);
        }
        // The temple hall's floors (ph_temple.hpp): the button that opens the Adventure menu (a controller's D-pad Up, V)
        // opens it on them there (below); with no Adventure menu (switched off) it steps to the
        // next floor, round to B1 after the last. Its line's halves, pressed, step too.
        s_.floor_picker = link_free && !cutscene && !message;  // (its text: not on the stairs, nor in the hourglass's scene)
        {
            int step = s_.floor_step.exchange(0);
            const bool menu = s_.adventure_menu.load() && gl_ && s_.adventure_art.ok();
            if (!menu && s_.floor_picker.load() && !item && !pointing && ph::temple::choosing()) {
                if (adv_key_down || (pad_up_down && !(held & ntr::KeySelect))) step = 1;
                if (pad_up && !(held & ntr::KeySelect)) held &= ~ntr::KeyUp, pressed &= ~ntr::KeyUp;
            }
            ph::temple::frame([this](uint32_t a) { return rt_->peek32(a); }, [this](uint32_t a, uint32_t v) { rt_->poke32(a, v); }, step);
        }
        // The quick wheel (quick_wheel.hpp): on foot, a controller's own D-pad Right held a moment or F on the keyboard opens it
        // (a finger on the game's own button, below, too); Left / Right tapped take the item before or after without it
        // (the D-pad quick-cycle setting). Never the stick or the keys that walk, nor where the D-pad is a selector's.
        // It opens after this frame's input, and the game waits meanwhile (wheel_run()).
        // Nor in a mini-game: fishing's D-pad pulls and eases the line, though Link counts as walking there.
        const bool minigame = ph::minigames::menus_closed(ph::warp::current_course(), ph::warp::current_map(),
                                                          ph::aim::bow_in_hand([this](uint32_t a) { return rt_->peek32(a); }));
        bool wheel_open = false, wheel_tapped = false;
        ntr::DpadHold::Out dpad_did;
        {
            wheel_last_dpad_ = pad_dpad;
            const bool key = live && s_.wheel_key.load(), key_down = key && !wheel_last_key_;
            wheel_last_key_ = key;
            const bool may = gl_ && !save_flow_.active() && !errand_.active() && walking && !minigame && !seq_busy &&
                             !choice_.active && !menu_.active && !shop_.active && !ph::padhooks::holding_block() &&
                             !ph::padhooks::holding_lever() && rt_->peek32(ph::adventure::kGameModeId) == 2;
            wheel_free_ = pad_play && may && !(overlay_held & ntr::KeySelect) && !pointing;
            // With the Adventure menu on, the game's Items button is the wheel's: one tap, whatever Button actions is set
            // to, and by the pointer too.
            wheel_button_ = may && s_.adventure_menu.load() && (pad_play || !s_.rom_patched);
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
            message_box |= message;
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
                if (!save_open_from_bar_) seq_.tap(kMenuButtonX, kMenuButtonY), seq_.wait(24);
                seq_.tap(44, 177, 3);
                errand_.start(ntr::BarErrand::Kind::Save);
                save_open_from_bar_ = false;
            }
            if (sfout.cancel_seq) seq_.cancel(), errand_.cancel();
            if (sfout.quit) std::fprintf(stderr, "menu: quit\n"), s_.quit_asked = true;
            if (sfout.finished || sfout.failed) std::fprintf(stderr, "save: %s (frame %llu)\n", save_flow_.toast_text(), (unsigned long long)f);
            if (was_dialog && !save_flow_.dialog_open()) {  // (closed: what is still down is not the game's)
                s_.save_dialog = false;
                ntr::pad::overlay_open = false;
                adv_hold_.add(overlay_held), adv_touch_eaten_ = true;
                sea_a_held_ = true;  // (nor does the A that answered fire the cannon)
            }
        }
        // The adventure menu (ph_adventure.hpp): with its setting on, where the game's own Menu bar
        // is the player's - Link free on land, or the ship at sea; no scene, conversation, item held ready, shop or
        // touch sequence. Start opens it at the tab it was last on, Select (the game's own check: ph_pad_hooks.cpp)
        // and a tap on the Menu bar's Collection on the Collection; the game does not see them. It opens below, after
        // this frame's input, and the game waits while it is open.
        int adv_open = -1;
        {
            namespace adv = ph::adventure;
            // (the buttons held as it closed: not the game's until let go - B would swing the sword, Start open it again)
            adv_hold_.step(held, pressed);
            const bool can = s_.adventure_menu.load() && gl_ && s_.adventure_art.ok() &&
                             (link_free || boat_on) && !minigame && !cutscene && !message && !item && !aiming &&
                             !seq_busy && !shop_.active && !ph::padhooks::holding_block() && !ph::padhooks::holding_lever() &&
                             rt_->peek32(adv::kGameModeId) == 2 && ph::warp::current_course() >= 0;
            s_.adventure_ready = can;
            travel_.set_now({boat_on && at_sea,
                             (link_free || boat_on) && !cutscene && !message && !item && !aiming && !shop_.active && !save_flow_.active(),
                             travelling && boat_bar_up(), ph::warp::current_course() == ph::boat::kShipBattle});
            ph::padhooks::set_adventure_select(can && (pad_play || !s_.rom_patched));
            if (ph::padhooks::take_adventure_select() && can) adv_open = int(adv::Tab::Collection);
            // (the phone's buttons come as held only: a press is a button going down)
            const bool start_down = ((pressed | (held & ~adv_last_held_)) & ntr::KeyStart) != 0;
            adv_last_held_ = held;
            if (can && start_down && !(held & ntr::KeySelect)) adv_open = int(adv_last_tab_);
            // (a controller's D-pad Left held too, at sea and with Button actions off its Up: not where it moves something on
            // the screen, nor Select's screens; Up and Down on foot its Map and Travel tabs - in the temple's hall Up, too, the
            // floors, as its line says)
            const bool pad_menu = boat_on || !pad_play ? pad_up_down : dpad_did.menu || dpad_did.map || dpad_did.travel;
            const adv::Tab quick_tab = ph::temple::choosing() ? adv::Tab::Travel : adv_last_tab_;
            if (can && adv_key_down) adv_open = int(quick_tab);
            if (can && adv_open < 0 && pad_menu && !(held & ntr::KeySelect) && (boat_on || !pointing) && !choice_.active && !menu_.active)  // (at sea the pointer is the cannon's sight: the stick's)
                adv_open = int(dpad_did.menu                                  ? adv_last_tab_
                               : dpad_did.travel                              ? adv::Tab::Travel
                               : dpad_did.map && !ph::temple::choosing()      ? adv::Tab::Map
                                                                              : quick_tab);
            if (can && adv_open >= 0 && pad_menu) held &= ~pad_dpad, pressed &= ~pad_dpad;
            if (!can && start_down && s_.adventure_menu.load())  // (why not: the log)
                std::fprintf(stderr, "adventure menu: not now (art %d free %d boat %d cutscene %d message %d item %d "
                             "aim %d seq %d shop %d mode %u course %d) (frame %llu)\n", int(s_.adventure_art.ok()),
                             int(link_free), int(boat_on), int(cutscene), int(message), int(item), int(aiming),
                             int(seq_busy), int(shop_.active), rt_->peek32(ph::adventure::kGameModeId),
                             ph::warp::current_course(), (unsigned long long)f);
            if (can) held &= ~ntr::KeyStart, pressed &= ~ntr::KeyStart;
        }
        if (travelling) held = 0, pressed = 0, seq_.cancel();  // (nor a gesture queued meanwhile, later)
        rt_->set_buttons(held, pressed);
        if (seq_busy && !rub_touch_.on) touching = seq_touch.on, tx = seq_touch.x, ty = seq_touch.y;  // (whatever came after)
        {
            // A touch on the game's Items button opens the quick wheel in place of the game's bar, which has the same items
            // and potions. With the Adventure menu off a held one does, and let go sooner it is the game's. With nothing
            // for the wheel yet the button is the game's.
            const bool begun = touching && !wheel_last_touch_ && !seq_busy;
            wheel_last_touch_ = touching;
            bool on = false;
            if (begun && (wheel_free_ || wheel_button_)) {
                std::vector<ntr::ObjRect> objs;
                uint32_t seq = 0;
                ph::touch_objs(1, objs, seq);
                on = ph::menus::items_button_at(objs, tx, ty) && (!wheel_button_ || wheel_has_any());
                wheel_touch_x_ = tx, wheel_touch_y_ = ty;
            }
            const ntr::QuickWheelHold::Out held_on = wheel_hold_.step(touching && !seq_busy, on, wheel_button_);
            if (held_on == ntr::QuickWheelHold::Out::Tap) seq_.tap(wheel_touch_x_, wheel_touch_y_, 3);
            if (held_on == ntr::QuickWheelHold::Out::Open && (wheel_free_ || wheel_button_)) wheel_open = wheel_tapped = true;
            if (held_on == ntr::QuickWheelHold::Out::Eat || held_on == ntr::QuickWheelHold::Out::Open) touching = false;
        }
        {
            // A touch begun on the Menu button, or on the Menu bar's Collection (land or ship), opens the adventure menu instead, and the game
            // does not see that touch (nor a touch that was down as the menu closed) until it is let go.
            const bool begun = touching && !adv_last_touch_;
            adv_last_touch_ = touching;
            if (begun && s_.adventure_ready.load() && adv_open < 0) {
                std::vector<ntr::ObjRect> objs;
                uint32_t seq = 0;
                ph::touch_objs(1, objs, seq);
                if (ph::menus::menu_button_at(objs, tx, ty)) adv_open = int(adv_last_tab_);
                for (const ntr::MenuPanel& bar : {ph::menus::land_menu(), ph::menus::boat_menu()}) {
                    ntr::MenuMatch m;
                    if (!ntr::match_panel(objs, bar, m)) continue;
                    const ntr::ChoiceBox& b = bar.buttons[2].box;  // (Collection)
                    if (tx >= b.x0 && tx < b.x1 && ty >= b.y0 && ty < b.y1) {
                        adv_open = int(ph::adventure::Tab::Collection);
                        adv_from_bar_ = true;
                    }
                    break;
                }
            }
            if (adv_open >= 0) adv_touch_eaten_ = touching;
            if (seq_busy) adv_touch_eaten_ = false;  // (the touch sequence's own taps: the game's screen asked for)
            if (adv_touch_eaten_) {
                if (touching) touching = false;
                else adv_touch_eaten_ = false;
            }
        }
        // Link walks by a held touch: the game slides its Menu and Items tabs away meanwhile, so the minimap's cutscene
        // check does not go by a missing HUD then (nor for a second after, as they slide back). A quarter second first:
        // a tap is not a walk. It only keeps the minimap: where the HUD was gone already (the pause screen) it stays away.
        map_touch_frames_ = touching && link_free && !cutscene && !message ? std::min(map_touch_frames_ + 1, 1000) : 0;
        if (map_touch_frames_ >= 15 && !hud_missing(frame)) map_walk_frames_ = 60;
        else if (!link_free || cutscene || message) map_walk_frames_ = 0;
        else if (map_walk_frames_ > 0) --map_walk_frames_;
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
        if (adv_open >= 0) adventure_run(ph::adventure::Tab(adv_open), at_sea);
        else if (wheel_open) wheel_run(wheel_tapped);
        pace();
        return !s_.quit.load();
    }

    // The wheel would have something in it now.
    bool wheel_has_any() {
        const ph::adventure::Inventory inv = ph::adventure::read([this](uint32_t a) { return rt_->peek32(a); });
        if (!inv.valid) return false;
        wheel_slots(inv);
        return !quick_wheel_slots_.empty();
    }

    // The quick wheel's slots: only what Link has.
    void wheel_slots(const ph::adventure::Inventory& inv) {
        namespace adv = ph::adventure;
        quick_wheel_slots_.clear();
        const auto add = [this](int id, bool potion, int bottle, int count, bool equipped, const char* name) {
            ntr::QuickWheelSlot s;
            s.id = id, s.is_potion = potion, s.potion_slot = bottle, s.count = count, s.equipped = equipped, s.name = name;
            quick_wheel_slots_.push_back(s);
        };
        for (const int it : adv::kItemSlots)
            if (inv.has(it)) add(it, false, -1, inv.max_ammo(it) > 0 ? inv.ammo[size_t(it)] : -1, inv.equipped == it, adv::item_name(it));
        for (int b = 0; b < 2; b++)
            if (const int kind = inv.potions[size_t(b)]; kind > 0) add(kind, true, b, -1, false, adv::potion_name(kind));
    }

    // An item in hand from the quick wheel, as the adventure menu does it.
    void wheel_equip(const ph::adventure::Inventory& inv, int item) {
        namespace adv = ph::adventure;
        if (item < 0 || item == inv.equipped) return;
        int n = 0;
        const auto w = adv::equip_writes(inv, item, n);
        for (int i = 0; i < n; i++) rt_->poke32(w[size_t(i)].address, w[size_t(i)].value);
        if (n) ph::padhooks::load_item_picture(item);
        if (n) std::fprintf(stderr, "quick wheel: %s in hand (frame %llu)\n", adv::item_name(item), (unsigned long long)frames_);
    }

    // D-pad Left / Right, tapped: the item before or after.
    void quick_cycle(int dir) {
        namespace adv = ph::adventure;
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const adv::Inventory inv = adv::read(peek);
        if (!inv.valid) return;
        wheel_slots(inv);
        wheel_equip(inv, ntr::QuickWheel::quick_cycle(quick_wheel_slots_, inv.equipped, dir));
    }

    // Direct item key: puts that item in hand if owned and not already equipped.
    void equip_item_slot(int slot) {
        namespace adv = ph::adventure;
        if (slot < 0 || slot >= int(adv::kItemSlots.size())) return;
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const adv::Inventory inv = adv::read(peek);
        if (!inv.valid) return;
        wheel_slots(inv);
        wheel_equip(inv, ntr::QuickWheel::item_key_equip(quick_wheel_slots_, inv.equipped, adv::kItemSlots[size_t(slot)]));
    }

    // The quick wheel, open (quick_wheel.hpp): as the adventure menu, the game waits here, between frames, its last
    // picture drawn again with the wheel over it. `tapped`: opened by a finger.
    void wheel_run(bool tapped) {
        namespace adv = ph::adventure;
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const adv::Inventory inv = adv::read(peek);
        if (!inv.valid || !have_last_) return;
        wheel_slots(inv);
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
        adv_hold_.set(last & ~kWalk);  // (what is held now is not the game's until let go; the keys that walk are)
        adv_touch_eaten_ = true;    // (nor a touch still down)
        next_ = {}, perf_end_ = {};  // (the time open is not a slow frame)
        std::fprintf(stderr, "quick wheel: closed (frame %llu)\n", (unsigned long long)frames_);
        if (out.action == ntr::QuickWheelAction::Equip) wheel_equip(inv, out.item_id);
        if (out.action == ntr::QuickWheelAction::DrinkPotion) drink_potion(out.potion_slot, inv.hearts >= inv.max_hearts, false);
    }

    // The adventure menu, open (ph_adventure.hpp): the game waits here, between frames, its last picture drawn again
    // with the menu over it, until the menu closes; then the game's own screen asked for, if any, by a touch sequence
    // on the Menu bar (its Menu button first unless the bar is up already: the menu was opened from it). Putting an
    // item in hand is ItemManager::SetEquippedItem's writes, done here between frames.
    // The ship's Menu bar is on the touch screen, all the way in.
    bool boat_bar_up() const {
        std::vector<ntr::ObjRect> objs;
        uint32_t seq = 0;
        ph::touch_objs(1, objs, seq);
        ntr::MenuMatch m;
        return ntr::match_panel(objs, ph::menus::boat_menu(), m);
    }

    void adventure_run(ph::adventure::Tab tab, bool at_sea) {
        namespace adv = ph::adventure;
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        adv_inv_ = adv::read(peek);
        if (!adv_inv_.valid || !have_last_) {
            adv_from_bar_ = false;
            return;
        }
        adv_scene_.at_sea = at_sea;
        const int course = ph::warp::current_course();
        adv_scene_.place = at_sea ? std::string("The Great Sea") : course >= 0 ? std::string(ph::warp::course_label(course)) : "";
        adv_.set_travel(ph::temple::in_temple() ? ph::temple::travel_view(peek(adv_inv_.im + adv::kImFlags + 4)) : ntr::travel::view(travel_));
        adv_.open(tab);
        s_.adventure_open = true;
        ntr::pad::overlay_open = true;
        s_.adventure_tap = false, ntr::pad::overlay_back = false;
        s_.pressed.exchange(0);
        // (Start or Select, held still from opening it, close it only once let go and pressed again)
        uint32_t last_held = s_.held_buttons.load() | ntr::KeyStart | ntr::KeySelect;
        constexpr uint32_t kDirs = ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight;
        uint32_t opener = kDirs;
        int potion_slot = -1;  // (DrinkPotion: which)
        int destination = -1;  // (Travel: where)
        adv::Action done = adv::Action::Close;
        std::fprintf(stderr, "adventure menu: open on %s (frame %llu)\n", adv::tab_name(tab), (unsigned long long)frames_);
        const auto busy = [this] {
            return s_.quit.load() || s_.paused.load() || s_.restart.load() || s_.state_save.load() || s_.state_load.load() ||
                   (gl_ && gl_->lost());  // (made again between two frames of the game)
        };
        const bool scripted = !script_.empty();
        while (!busy()) {
            adv::Menu::In in;
            uint32_t held = s_.held_buttons.load();
            if (scripted) {
                // A scripted run (--input-script): its frames go on while the game waits, a step's buttons are the
                // menu's, a touch is a tap on the menu (its canvas pixels), a shot is the window, menu and all.
                const uint64_t vf = ++frames_;
                held = 0;
                for (const ScriptStep& st : script_) {
                    if (vf >= st.frame && vf < st.frame + st.frames) held |= st.buttons;
                    if (st.frame != vf) continue;
                    if (st.tx >= 0) in.tap = true, in.tap_x = st.tx, in.tap_y = st.ty;
                    if (!st.shot.empty()) adv_shot_ = st.shot;
                    if (st.quit) s_.quit = true;
                }
                held = (held & 0xFFFFu) | (held & kScriptPadDpad) >> 16;
                s_.pressed.exchange(0);
            }
            in.pressed = (scripted ? 0u : s_.pressed.exchange(0)) | (held & ~last_held);
            last_held = held | in.pressed;  // (a press seen before its button reads as held is not a second one)
            if (const bool k = !scripted && s_.adventure_key.load(); k != last_adv_key_)  // (V again: closed)
                last_adv_key_ = k, in.pressed |= k ? uint32_t(ntr::KeyStart) : 0u;
            opener &= held;  // (what was down as it opened moves nothing until it is let go)
            in.held = held & ~opener, in.pressed &= ~opener;
            if (!scripted)
                in.stick_x = float(s_.pointer_stick_x.load()) / 1000.0f, in.stick_y = float(s_.pointer_stick_y.load()) / 1000.0f;
            in.back = ntr::pad::overlay_back.exchange(false);
            if (!scripted && s_.adventure_tap.exchange(false)) {
                int w = 0, h = 0;
                SDL_GetWindowSizeInPixels(window_, &w, &h);
                const adv::Fit fit = adv::fit(w, h);
                in.tap = true;
                in.tap_x = fit.to_canvas_x(s_.adventure_tap_x.load());
                in.tap_y = fit.to_canvas_y(s_.adventure_tap_y.load());
            }
            const adv::Menu::Out out = adv_.step(in, adv_inv_, at_sea);
            if (out.action == adv::Action::Equip) {
                int n = 0;
                const auto writes = adv::equip_writes(adv_inv_, out.item, n);
                for (int i = 0; i < n; i++) rt_->poke32(writes[size_t(i)].address, writes[size_t(i)].value);
                if (n) ph::padhooks::load_item_picture(out.item);
                if (n) std::fprintf(stderr, "adventure menu: %s in hand\n", adv::item_name(out.item));
                adv_inv_ = adv::read(peek);
            } else if (out.action != adv::Action::None) {
                done = out.action, potion_slot = out.potion_slot, destination = out.destination;
                break;
            }
            if (gl_) draw(last_, false);
            SDL_Delay(gl_ && !scripted ? 1 : 16);
        }
        adv_last_tab_ = adv_.tab();
        adv_.close();
        s_.adventure_open = false;
        ntr::pad::overlay_open = false;
        // (what is held now, or was just pressed, is not the game's until let go)
        wheel_last_dpad_ = s_.pad_dpad.load();
        dpad_hold_.seen(scripted ? kDirs : wheel_last_dpad_);  // (a direction still down does nothing more)
        adv_hold_.set(s_.held.load() | (last_held & (ntr::KeyStart | ntr::KeySelect | ntr::KeyA | ntr::KeyB | ntr::KeyUp)));
        adv_touch_eaten_ = true;     // (nor a touch still down)
        sea_a_held_ = true;          // (nor does the A that chose here fire the cannon, until it is let go)
        next_ = {}, perf_end_ = {};  // (the time open is not a slow frame)
        // The game's own screen: the Menu bar's button for it (ph_menus.hpp).
        const auto [bx, by] = adv::bar_spot(done, at_sea);
        switch (done) {
            case adv::Action::OpenSave: ask_save(adv_from_bar_); break;
            case adv::Action::AskQuit: ask_save(false, true); break;
            case adv::Action::Travel: {
                if (ph::temple::choosing()) {
                    ph::temple::choose(destination);
                    break;
                }
                ph::travel::FrogTravel::Now now = travel_.now();
                now.bar_up = adv_from_bar_ || boat_bar_up();
                travel_.set_now(now);
                travel_.StartWarp(destination);
                break;
            }
            case adv::Action::DrinkPotion: drink_potion(potion_slot, adv_inv_.hearts >= adv_inv_.max_hearts, items_bar_up()); break;
            default: break;
        }
        std::fprintf(stderr, "adventure menu: closed%s (frame %llu)\n", bx >= 0 ? ", opening the game's screen" : "",
                     (unsigned long long)frames_);
        if (bx >= 0) {
            // (Salvage and Fish are the last to slide in with the bar)
            const bool late = done == adv::Action::Salvage || done == adv::Action::Fish;
            if (!adv_from_bar_) seq_.tap(kMenuButtonX, kMenuButtonY), seq_.wait(late ? 50 : 24);
            seq_.tap(bx, by, 3);
        }
        adv_from_bar_ = false;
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
        std::vector<ph::TextBox> top, bottom, bottom_lines;
        ph::text_boxes(0, top);
        ph::text_boxes(1, bottom);
        ph::text_lines(1, bottom_lines);
        std::vector<ntr::ChoiceBox> boxes, lines;
        for (const ph::TextBox& b : bottom) boxes.push_back({b.x0, b.y0, b.x1, b.y1}), message |= b.x1 - b.x0 >= 160.0f;
        for (const ph::TextBox& b : bottom_lines) lines.push_back({b.x0, b.y0, b.x1, b.y1});
        answers = ntr::find_answers(boxes, lines, int(top.size()), true);
    }

    // The Items bar is open (ph_menus.hpp).
    bool items_bar_up() {
        std::vector<ntr::ObjRect> objs;
        uint32_t seq = 0;
        ph::touch_objs(1, objs, seq);
        ntr::MenuMatch m;
        return ntr::match_panel(objs, ph::menus::items(), m);
    }

    // The game's own potion, on its bar of items: it asks, drinks and heals. With full hearts its question is left to
    // the player. `bar_up`: that bar is open already.
    void drink_potion(int slot, bool full, bool bar_up) {
        if (slot < 0 || slot > 1) return;
        seq_.cancel();
        if (!bar_up) seq_.tap(230, 181, 3), seq_.wait(40);  // (Items)
        seq_.tap(slot ? 40 : 16, 178, 3);                    // (ph_menus.hpp, items())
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
        if (slot == kBossRushSlot) {  // (none taken: a retry goes by way of another room)
            br_start_ = std::move(state), br_start_text_ = ph::hd_text_save();
            return (void)std::fprintf(stderr, "state: Boss Rush start point kept (%zu KB)\n", br_start_.size() / 1024);
        }
        if (state.empty()) return s_.say("Could not save now: try again in a moment");
        if (slot == kDevSlot) return save_dev_state(state);
        // The old continue picture goes before the new state replaces the old one, so a blank frame or a failed
        // write leaves none, never an old picture beside a newer state (continue_capture.hpp).
        if (slot == kResumeSlot) ntr::continue_capture::clear(s_.state_dir);
        if (!write_file_atomic(slot_file(s_.state_dir, slot, "state"), state))
            return s_.say("Could not write slot " + std::to_string(slot));
        if (!thumb_.empty()) ntr::write_png(slot_file(s_.state_dir, slot, "png").string(), thumb_.data(), kW, kH * 2);
        // The HD text shown in its boxes (never drawn into the DS's memory: ph_text.hpp), beside the state.
        write_file_atomic(slot_file(s_.state_dir, slot, "hdtext"), ph::hd_text_save());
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
        if (ok) shop_pictures_.reset(), shop_order_.reset(), in_shop_.reset();
        if (ok) ph::hd_text_reset(), ph::dialogue::reset(), menu_sel_.reset(), menu_yield_.reset(), talk_page_.reset(), door_.reset(), goron_.reset(), goron_out_ = {};
        if (ok) {  // (the ship's controls start afresh: no tap, lever ask or view touch from before the load)
            boat_.reset(), again_.cancel(), cannon_aim_.reset(), vehicle_.reset(), seq_.cancel(), travel_.cancel(), crane_.reset();
            sphere_.reset();
            cannon_shown_ = false, s_.cannon_active = false;
            on_boat_ = boat_going_ = sea_a_held_ = false;
            if (!load_hd_text_.empty()) ph::hd_text_restore(load_hd_text_);
        }
        if (ok && clock_live_) set_game_clock();  // (the state's own time is that of when it was taken)
        load_hd_text_.clear();
        if (ok) s_.achievements.on_state_loaded(), ph::temple::state_loaded();
        std::string why = error;
#ifdef PH_PC_SETUP
        if (!ok && why.rfind("made with another ROM", 0) == 0)
            why += ". Migrate in the launcher (Settings, Game files) brings its progress over";
#endif
        if (slot == kBossRushSlot) {
            if (!ok) std::fprintf(stderr, "state: Boss Rush start point not loaded: %s\n", why.c_str());
            return (void)(s_.br_start_back = ok ? 1 : -1);
        }
        if (slot == kResumeSlot) return s_.say(ok ? "Continued from where you left off" : "Could not continue: " + why);
        if (ntr::is_autosave(slot)) return s_.say(ok ? "Autosave loaded" : "Autosave not loaded: " + why);
        if (slot == kDebugSlot) return s_.say(ok ? "Debug state loaded" : "Debug state not loaded: " + why);
        if (slot == kTestSlot && test_is_dev_)
            return s_.say(ok ? "Dev state " + test_name_ + " loaded" : "Dev state " + test_name_ + " not loaded: " + why);
        if (slot == kTestSlot) return s_.say(ok ? "Test state " + test_name_ : "Test state " + test_name_ + " not loaded: " + why);
        s_.say(ok ? "Loaded slot " + std::to_string(slot) : "Slot " + std::to_string(slot) + " not loaded: " + why);
    }

private:
    // Niko's picture story (the opening, course demo_op, ph_warp.cpp): shown as a story view when one screen is shown
    // (layout.hpp, compute_story_views), from the first picture to the last. The scene on the ship after it, on the same
    // course, is a cutscene as any other: the game has its black bars on from there (bit 1 of the cutscene handler).
    // (The words on the top screen cannot tell the two apart: the narration is a text box to text_boxes, on every
    // release it reads, and the view would leave as the words come.) Ported from LinkFarore's PH-PC-Recomp (single.c,
    // ph_story).
    static constexpr int kCourseDemoOp = 52;
    bool story_now() const {
        if (ph::warp::current_course() != kCourseDemoOp) return false;
        if (ntr::second::active() && ntr::second::layer() == 0) return false;  // (the words are on the other display)
        const uint32_t handler = cutscene_handler();
        return handler && (rt_->peek32(handler) & 3) == 1;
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
                                        hd = ph::hd_text_save()] {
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
    // The vehicle's touch controls (touch_zones.hpp), as the main loop laid them out for the fingers.
    void draw_vehicle_zones() {
        ntr::VehicleDraw d;
        if (!s_.vtouch.drawn(d)) return;
        ntr::draw_vehicle_layout(d, ntr::VehicleHud{}, {[this](const ntr::Rect& r, uint32_t argb) { gl_->fill(r, argb); },
             [this](const ntr::Rect& r, float radius, uint32_t argb, float border) {
                 gl_->round_rect(r, radius, argb, border);
             },
             [this](const ntr::Rect& r, float px, const std::string& s, uint32_t argb) {
                 if (const float w = ntr::ui_text_width(px, s); w > r.w * 0.84f && w > 0) px *= r.w * 0.84f / w;
                 gl_->ui_text(r.x + r.w / 2, r.y + r.h / 2, px, s, argb, 1);
             }});
    }

    void start_save(int slot) {
        if (s_.sandboxed.load() && slot != kDebugSlot && slot != kDevSlot && slot != kBossRushSlot) {  // (a dev state is marked as the sandbox's)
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

    // Whether the course is the sea (0): gMapManager -> Course +0, both releases.
    bool course_at_sea() const {
        const auto ram = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; };
        const uint32_t mm = rt_->peek32(ph::kMapManager);
        if (!ram(mm)) return false;
        const uint32_t c = rt_->peek32(mm);
        return rt_->peek32(ram(c) ? c : mm) == 0;
    }
    // Free sailing for one frame at sea (ph_sailing.hpp, ph_sea_chart.hpp): the helm, setting off, the autopilot and
    // sailing on into the next sea. `touching`, `tx`, `ty`: the touch screen, where nothing else has it.
    void free_sail(uint64_t f, bool deck, const ph::boat::Readback& rb, bool chart, const ntr::VehicleIntent& in,
                   bool player, bool& touching, int& tx, int& ty) {
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const auto poke = [this](uint32_t a, uint32_t v) { return rt_->poke32(a, v); };
        const ph::sailing::Addresses& at = ph::sailing::release_addresses();
        const ph::sailing::Point ship =
            ph::sailing::to_chart(int32_t(peek(at.player_pos)), int32_t(peek(at.player_pos + 8)));
        const int sea = std::clamp(ph::warp::current_map(), 0, 3);
        const bool lever = deck && rb.valid && rb.lever;
        const uint32_t cam = ph::freecam::active_camera(peek);
        const bool cam_ok = cam && peek(cam + 0x160) == kSeaCamera;
        const float view = cam_ok ? ph::sailing::camera_heading(cam, peek) : helm_.course();

        // Another sea: the game puts the ship at its edge with the chart up, for a new route. Steered, it sails on.
        if (sea != free_map_) {
            if (free_map_ >= 0 && helm_.engaged()) free_resume_ = kFreeResume;
            way_.clear(), launch_.cancel();
            free_map_ = sea;
        }
        if (lever) free_resume_ = 0;
        else if (free_resume_ > 0) {
            free_resume_--;
            if (chart && !launch_.busy()) launch_.ask(), free_resume_ = 0;
        }
        // The trip ends with the route (its end, or another one begun on the chart) - not with the lever, which goes for
        // a while when an enemy hits the ship, or while the chart is looked at.
        const ph::sailing::Route route = ph::sailing::read_route(at, peek);
        if ((!route.ok || route.next < 0) && !launch_.busy() && !free_resume_) helm_.release(), free_auto_ = false;

        const auto water = [this, sea](int x, int y) {
            const ph::seachart::Water& w = sea_water(sea);
            return !w.known() || w.open(x, y);
        };
        // Setting off: Go with no route, on the deck (the way the view looks) or the chart.
        const bool rt = vraw_.rt >= 0.5f, rt_down = rt && !free_rt_;
        free_rt_ = rt;
        if (!lever && !launch_.busy() && ((deck && rb.valid && in.gear_step > 0) || (chart && rt_down))) {
            way_.clear();
            helm_.set_course(view);
            launch_.ask();
        }
        // The autopilot: a harbour picked on the chart.
        const int pick = chart_click_.step(sea, chart && player && !launch_.busy(), tx, ty);
        if (pick >= 0 && chart) {
            const ph::seachart::Harbour& h = ph::seachart::harbours()[size_t(pick)];
            way_ = sea_water(sea).way(ship, {float(h.x), float(h.y)});
            if (way_.empty()) {
                s_.say(std::string("No way to ") + h.name + " from here");
            } else {
                s_.say(std::string("Sailing to ") + h.name);
                helm_.release();
                helm_.set_course(std::atan2(way_[1].x - ship.x, way_[1].y - ship.y));
                launch_.ask();
            }
        }
        const bool was = launch_.busy();
        const bool asked = was && !launch_was_;
        const ntr::TouchPoint pen =
            launch_.step({deck, chart, lever, ship, helm_.course(), player && !seq_.busy(), water});
        if (pen.on && !touching) touching = true, tx = pen.x, ty = pen.y;
        if (was && !launch_.busy() && ph::padhooks::debug())
            std::fprintf(stderr, "sail: set off %s (lever %d chart %d deck %d, frame %llu)\n", lever ? "yes" : "no",
                         int(lever), int(chart), int(deck), (unsigned long long)f);
        // (always in the log, a line or two a trip: a ship that stops where its short line ends never got the helm - why)
        const auto sail_log = [&](const char* what) {
            std::fprintf(stderr,
                         "sail: %s (sea %d at %.0f,%.0f; route %d %d/%d; lever %d/%d%s; deck %d chart %d camera %d; touched %d at "
                         "%d,%d; LT %.2f RT %.2f stick %.2f,%.2f; input %s; frame %llu)\n",
                         what, sea, double(ship.x), double(ship.y), int(route.ok), route.next, route.last, int(rb.lever),
                         int(rb.going), rb.left ? " left" : "", int(deck), int(chart), int(cam_ok), int(player), tx, ty,
                         double(vraw_.lt), double(vraw_.rt), double(vraw_.lx), double(vraw_.ly),
                         ntr::input_mode_name(last_input_mode_), (unsigned long long)f);
        };
        if (asked) sail_log("setting off");
        if (was && !launch_.busy()) sail_log(lever ? "set off, the helm takes over" : "setting off FAILED");
        if (launch_.started()) {
            if (way_.empty()) helm_.engage();
            else free_auto_ = ph::sailing::write_route(route, way_.data(), int(way_.size()), poke);
            way_.clear();
        }

        // Stop held with the ship standing: it backs up. (Not at the Ghost Ship's wheel, which has a camera of its own.)
        const bool stop = vraw_.lt >= 0.5f || (vraw_.buttons & ntr::kVbGearDown);
        const ph::sailing::Reverse::Out back = reverse_.step(
            {deck && cam_ok && rb.valid && !(rb.lever && rb.going) && !launch_.busy(), stop, in.steer_x, ship,
             ph::sailing::ship_heading(at, peek), [this, sea](ph::sailing::Point a, ph::sailing::Point b) {
                 return ph::seachart::may_back_up(sea, sea_water(sea), a, b);
             }});
        if (back.move) {
            poke(at.player_pos, uint32_t(ph::sailing::world_x(back.ship.x)));
            poke(at.player_pos + 8, uint32_t(ph::sailing::world_z(back.ship.y)));
            ph::sailing::turn_ship(at, back.heading, peek, poke);
            ph::fog::gates().backed();
            backed_ = true;
            // (steering takes over from a drawn route or the autopilot, whose next point the game turns the ship to)
            if (std::fabs(in.steer_x) > ph::sailing::Helm::kDead) helm_.engage();
        }
        if (lever && rb.going) backed_ = false;
        if (backed_) helm_.set_course(ph::sailing::ship_heading(at, peek));  // (the view behind the ship, and Go ahead)

        const ph::sailing::Helm::Out out = helm_.step(
            {lever && route.ok, back.move ? 0 : in.steer_x, back.move ? 0 : in.steer_y, ship, view, in.cam_dx != 0 || in.cam_dy != 0, free_auto_});
        if (helm_.engaged()) free_auto_ = false;
        launch_was_ = launch_.busy();
        // (not while it backs up: there the helm comes and goes with the stick)
        if (!back.move && helm_.engaged() != helm_logged_)
            helm_logged_ = helm_.engaged(), sail_log(helm_logged_ ? "helm on" : "helm off");
        if (out.steer) ph::sailing::write_route(route, out.route, ph::sailing::Helm::kPoints, poke);
        if (out.turn_view && cam_ok) ph::sailing::turn_camera(cam, out.view, peek, poke);
        if (ph::padhooks::debug() && f % 15 == 0)
            std::fprintf(stderr, "sail: sea %d ship %.1f,%.1f course %.0f view %.0f helm %d lever %d/%d back %d chart %d launch %d "
                         "route %d/%d stick %.1f,%.1f (frame %llu)\n", sea, double(ship.x), double(ship.y),
                         double(helm_.course()) * 57.29578, double(view) * 57.29578, int(helm_.engaged()), int(lever),
                         int(rb.going), int(back.move), int(chart), int(launch_.busy()), route.next, route.last, double(in.steer_x),
                         double(in.steer_y), (unsigned long long)f);
    }
    const ph::seachart::Water& sea_water(int sea) {
        ph::seachart::Water& w = water_[size_t(sea)];
        const ph::adventure::Art& art = s_.adventure_art;
        const ph::adventure::Art::Piece& p = art.piece(ph::adventure::kPicChart0 + sea);
        if (!w.known() && p.w == 256 && p.h == 192) w.build(art.pixels().data() + p.y * art.width() + p.x, art.width());
        return w;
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
        load_hd_text_ = read_file(slot_file(s_.state_dir, slot, "hdtext"));  // (none for a state from before this)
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
        write_file_atomic(fs::path(file).replace_extension(".hdtext"), ph::hd_text_save());  // (as beside a slot)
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

    void start_load_boss_rush() {
        if (br_start_.empty() || !state_fits(br_start_)) return (void)(s_.br_start_back = -1);
        load_slot_ = kBossRushSlot;
        load_hd_text_ = br_start_text_;
        auto_settle_.loaded();
        rt_->request_load_state(br_start_);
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

    // A script's loadto: the game writes where a save file starts and reads it a few frames later; it is changed in between
    // (LinkFarore's PH-PC-Recomp, control.c warp_check, GPL-2.0-or-later). The USA release only. It is an Exit record, as
    // FindExit's (ph_temple.cpp): the course, +0x0C the story scene to play there, +0x12 the map, +0x13 the entrance (the
    // scene -2, entrance 0xFF: "where it was saved"). The scene stays "none" unless
    // the script names one: 0 is the opening, whose message window is overlay 40's; made in a boss's room, where the boss's
    // overlay is loaded over it, it crashed the game when Link left (Eox).
    static constexpr uint32_t kLoadRecord = 0x021B2E54u;
    void script_load_to() {
        const uint32_t course = rt_->peek32(kLoadRecord);
        if (course == load_to_seen_ || course >= 71 || rt_->peek32(kLoadRecord + 12) != 0xFFFFFFFEu) return;
        rt_->poke32(kLoadRecord, uint32_t(load_to_->load_to[0]));
        rt_->poke32(kLoadRecord + 0x0C, uint32_t(load_to_->load_to[3]));
        const uint32_t place = (rt_->peek32(kLoadRecord + 0x10) & 0xFFFFu) | uint32_t(load_to_->load_to[1] & 0xFF) << 16 |
                               uint32_t(load_to_->load_to[2] & 0xFF) << 24;
        rt_->poke32(kLoadRecord + 0x10, place);
        load_to_ = nullptr;
        std::fprintf(stderr, "script: the file starts at course %u\n", rt_->peek32(kLoadRecord));
    }

    // Both screens of the frame being shown, stacked, as a PNG (at the renderer's resolution).
    void shot(const std::string& path) {
        std::vector<uint32_t> pixels;
        int w = kW, h = kH * 2;
        screens(pixels, w, h);
        if (!ntr::write_png(path, pixels.data(), w, h)) std::fprintf(stderr, "screenshot: cannot write %s\n", path.c_str());
    }

    // The settings' video, as wide as the scene wants (boss_cam_extra_). Fishing's screens are drawn wider by the game's
    // own camera, so it is told the width, and their sprites go to the edges, Widescreen on or off.
    void set_scene_video(const Settings& view) {
        ntr::VideoSettings vs = video_for(view);
        const int set_extra = vs.wide_extra;
        if ((boss_cam_extra_ > 0 || single_width_) && view.gpu) vs.wide_extra = boss_cam_extra_;
        if ((fishing_wide_ || range_cam_) && view.gpu) vs.hud_edges = vs.hud_sides = true;
        if (narrow_scene_) vs.wide_extra = 0, vs.hud_edges = vs.hud_sides = false;
        ph::set_wide_extra(fishing_wide_ || (view.layout == Layout::Single && view.wide) || narrow_scene_ ? vs.wide_extra : set_extra);
        rt_->set_video(vs);
    }

    // Gongoron on buttons, one frame: LT or R swaps, B is his strike. Off, or with nothing to control, the buttons and the
    // sticks are left as they are. `free`: the player may act in the field.
    // (LT and R are the Phantom Sphere's too, ph_sphere.hpp: never on one course, so one press never does both)
    static_assert(ph::gongoron::kGoronTemple != ph::sphere::kBellum && ph::gongoron::kGoronTemple != ph::sphere::kBellumbeck &&
                  ph::gongoron::kDongorongo != ph::sphere::kBellum && ph::gongoron::kDongorongo != ph::sphere::kBellumbeck);
    void goron_step(bool free, float stick_x, float stick_y, uint32_t pad_dpad, uint32_t& held, uint32_t& pressed) {
        const bool on = s_.goron_direct.load();
        if (on) {
            ph::gongoron::GongoronAdapter::Frame f;
            f.build_ok = true;  // (the USA and Europe releases, the only ones started: ph_game.cpp)
            f.free = free, f.course = ph::warp::current_course(), f.camera = ph::padhooks::last_camera(), f.refused = ph::padhooks::strike_refused();
            goron_game_.begin({[this](uint32_t a) { return rt_->peek32(a); }, [this](uint32_t a, uint32_t v) { rt_->poke32(a, v); }}, f);
        }
        ntr::remaster::CompanionInput in;
        in.swap = (vraw_.lt > 0.5f && s_.goron_lt.load()) || s_.goron_key.load();
        in.attack = (held & ntr::KeyB) != 0;
        // (the arrow keys walk as the stick does; a controller's D-pad does not)
        const uint32_t way = held & ~pad_dpad;
        const auto keys = [&](uint32_t less, uint32_t more) { return float((way & more) != 0) - float((way & less) != 0); };
        in.lx = std::clamp(stick_x + keys(ntr::KeyLeft, ntr::KeyRight), -1.0f, 1.0f);
        in.ly = std::clamp(stick_y + keys(ntr::KeyUp, ntr::KeyDown), -1.0f, 1.0f);
        in.rx = vraw_.rx, in.ry = vraw_.ry;
        const ntr::remaster::CompanionOutput was = goron_out_;
        goron_out_ = goron_.step(goron_game_, in, on);
        if (goron_out_.striking) ph::padhooks::set_strike(goron_game_.strike_angle(), goron_game_.strike_target(), goron_game_.strike_fresh());
        else ph::padhooks::set_strike(-1);
        if (goron_out_.takes_attack) held &= ~ntr::KeyB, pressed &= ~ntr::KeyB;
        const auto& o = goron_out_;
        if (ph::padhooks::debug() && (o.kind != was.kind || o.active != was.active || o.takes_camera != was.takes_camera || o.striking != was.striking))
            std::fprintf(stderr, "pad: companion %s, %s has the controls%s%s (frame %llu)\n", ntr::remaster::companion_kind_name(o.kind),
                         o.active ? "he" : "Link", o.striking ? ", strikes" : "", o.takes_camera ? ", right stick rests" : "",
                         (unsigned long long)frames_);
    }

    // Shows the frame (and the FPS counter, a note, the PC's menu) and applies a renderer change asked for in the menu.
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
        if (const bool narrow = in_dream(); narrow != narrow_scene_)
            narrow_scene_ = narrow, video_dirty = true;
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

        // Two-screen 3D (as Spirit Tracks): the title screen (the seagulls) draws its 3D on both screens, the top one
        // frame and the bottom the next, engine A moving between them (POWCNT1); each screen meanwhile shows engine B's
        // copy of its last picture, 256 pixels wide. In widescreen with a GPU renderer each screen went from the wide
        // picture to a 4:3 one every frame, the layout with it: 3D on alternate screens and the framing jumping.
        // While engine A changes screens every frame, each screen shows engine A's own (wide) picture from the frame it
        // was last there, kept by the presenter, and both screens are wide (wide_layer 2).
        // (Spirit Tracks also sets ffcc_join_screens, a projection fix for the gap its tall split view leaves between
        // the screens; left off here until a recording shows Phantom Hourglass needs it.)
        const int extra = (view.wide || boss_cam_extra_ > 0) ? frame.wide_extra : 0;  // (0 until the renderer has made the change)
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
                    ntr::remaster::is_indoors_ph(ph::warp::course_name(ph::warp::current_course()), ph::warp::current_map()));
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
        ph::set_dual_screen_3d(dual_3d_);
        // (Off by default: Spirit Tracks' fix for the gap its tall split view leaves between the screens. On with
        // --join-screens / join_screens=1 to see whether Phantom Hourglass's opening needs it.)
        ffcc_join_screens = dual_3d_ && s_.join_screens.load() ? 1 : 0;
        if (count_game_frame && frame.gl_texture && (extra > 0 ? moved || dual_3d_ : display_hz_ > 0 && dual_3d_))
            gl_->hold_wide(frame, dual_3d_ && halves_joined_ && display_hz_ <= 0);  // (at the display's rate both halves are of one moment already)
        const auto layer_wide = [&](int layer) { return extra > 0 && (dual_3d_ || layer == frame.wide_layer); };
        const auto layer_held = [&](int layer) { return dual_3d_ && (layer != frame.wide_layer || (layer == 1 && gl_->waiting())) && (extra > 0 || display_hz_ > 0); };

        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        const float ui = std::max(1.0f, SDL_GetWindowDisplayScale(window_));
        // (touches and the pointer: none on a board drawn as the DS's 256 across)
        const int touch_extra = s_.single_now.load() && ntr::plain_screens(single_scene_) ? 0 : extra;
        s_.wide_extra = touch_extra;
        s_.wide_layer = dual_3d_ ? 2 : frame.wide_layer;
        std::array<ntr::HudMove, 32> frame_hud{};
        int frame_hud_count = 0;
        {
            std::lock_guard<std::mutex> lock(s_.hud_mutex);
            touch_hud_.frame(dual_3d_, frame.wide_layer, extra, frame.hud_move, frame.hud_moves);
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
        bool story = false;  // the story view (story_now)
        bool timer_touch = false, timer_hud = false;  // the touch screen in the temple, outside Single; its timer up
        // The temple's sand and time at the top centre of the touch screen (as in Single below) in every layout that shows
        // that screen, and not as the small one beside a large map: the map screen then has none.
        const auto temple_timer = [&](bool touch_seen) {
            timer_touch = touch_seen && !story && !dual_3d_ && rt_ && ph::temple::in_temple() && rt_->peek32(0x027E0618u) == 2;
            timer_hud = timer_touch && rt_->peek32(0x027E077Cu) == 1 && (rt_->peek32(0x027E0C68u + 0x04u) & 0xFFu) == 0 &&
                        !hud_missing(frame) && !in_cutscene();
            if (!timer_hud) sand_timer_ = {};
            else if (count_game_frame) sand_timer_ = ph::map_timer();
        };
        const auto draw_temple_timer = [&](const ntr::Rect& picture) {
            ph::adventure::draw_timer(*gl_, s_.adventure_art, adv_uploaded_, sand_timer_, picture, picture.h / 192.0f,
                                      ntr::master_fade(frame, ntr::engine_of_screen(1, frame.wide_layer)), view.hd_text,
                                      sand_known_ ? &sand_look_ : nullptr, frames_);
        };
        if (count_game_frame) {  // (how the hourglass's sand is: by the game's frames, so it stands still with the game)
            ph::temple::Sand sand;
            if (rt_ && ph::temple::in_temple()) sand = ph::temple::read_sand([this](uint32_t a) { return rt_->peek32(a); });
            sand_known_ = sand.ok;
            if (sand.ok) sand_look_ = sand_motion_.frame(sand.left, sand.owned, frames_ * 1000 / 60);
            else sand_motion_ = {};
        }
        int second_w = 0, second_h = 0;
        const bool two_displays = ntr::second::begin(second_w, second_h);
        // In a shop (its wares are there, ph_pad_hooks.hpp) the Single layout's page shows the game's own message box, so
        // the game draws its letters (HD text would leave the box empty); and no Top text on touch, in any layout. With
        // only that setting on, the letters it would have replaced are the game's again too.
        if (count_game_frame) {
            std::vector<ph::padhooks::ShopWareSpot> spots;
            int seller = -1;
            in_shop_.frame(rt_->peek32(0x027E0618u) == 2 && ph::padhooks::shop_wares(spots, seller));
        }
        const bool in_shop = in_shop_.on(30);
        ph::set_hd_text_paused(in_shop && ((view.layout == Layout::Single && !two_displays) || !view.hd_text));
        // Two-screen 3D as one picture (the "Two-screen scenes" setting: One camera; LinkFarore's seam camera,
        // ntr/seam_camera.h): in a boss fight (ntr::boss_course_ph: not Crayk's lair) in play (gGame.mModeId 2, DTCM
        // 0x027E0618, both releases), with a GPU renderer (layer renders), whatever the Screen setting but Both: the
        // Single layout's one-camera scene then fills the window. With the union (ntr/seam_union.h: what only the top
        // screen's list has, a boss high up, added): halves that are not one camera (the fit says so a few times in a
        // row: a boss's opening cutscene) are the Screen setting's view until play begins again or the course changes.
        bool boss_cam = false, want_boss_cam = false, dual_boss_now = false;
        {
            const char* course = ph::warp::course_name(ph::warp::current_course());
            // (in play: the touch-screen UI, data_027e077c, DTCM 0x027E077C, both releases, is the field's, 1, and no
            // cutscene plays: in_cutscene)
            const bool play = rt_->peek32(0x027E0618u) == 2 && rt_->peek32(0x027E077Cu) == 1 && !in_cutscene();
            const bool boss = rt_->peek32(0x027E0618u) == 2 && ntr::boss_course_ph(course);
            if (union_latch_.course != (course ? course : "")) ffcc_union_have_good = 0;  // (a new course: a new fit)
            // (a boss fight in play: both lists are the one camera, a weak fit keeps the last good map: seam_union.h)
            // (Single: every two-screen scene in play, not a boss fight alone)
            const bool single_cam = view.layout == Layout::Single && dual_3d_ && rt_->peek32(0x027E0618u) == 2 &&
                                    ntr::single_one_camera_ph(course, in_shop) &&
                                    ph::minigames::wide_view(ph::warp::current_course(), ph::warp::current_map()) == ph::minigames::WideView::None;
            // (LinkFarore's: a scene that fitted once stays one camera through frames that do not, a cut or fast parts)
            ffcc_union_keep = (boss && play) || single_cam ? 1 : 0;
            union_off_ = union_latch_.update(course ? course : "", play, ffcc_union_good, ffcc_union_bad,
                                              single_cam && !play && ffcc_union_have_good);
            if (union_off_) ffcc_union_have_good = 0;  // (fell back to halves: don't reuse an older phase's map on resume)
            const bool wide_view = extra > 0 || (h > 0 && float(w) * 3.0f > float(h) * 4.0f + 0.5f);
            const bool in_single = view.layout == Layout::Single;
            want_boss_cam = ntr::one_camera_on(in_single ? view.single_one_camera : view.one_camera,
                                               in_single ? single_cam : boss, dual_3d_, frame.gl_texture,
                                               view.layout == Layout::Both, two_displays, false, wide_view || in_single);
            boss_cam = want_boss_cam && !union_off_;
            // (fishing: the two screens joined, as wide as the window (ntr::fishing_wide_extra) - in Single, and as a boss
            // fight can be whatever the Screen setting but Both: on the phone too, which starts on the touch screen)
            const bool fishing = view.gpu && frame.gl_texture && !two_displays &&
                                 (view.layout == Layout::Single ||
                                  (dual_3d_ && view.layout != Layout::Both)) &&
                                 ph::minigames::wide_view(ph::warp::current_course(), ph::warp::current_map()) != ph::minigames::WideView::None &&
                                 (dual_3d_ || ph::warp::current_course() != ph::minigames::kCourseMolida);  // (the range: only once the game is on)
            // (the Shooting Range: one hut the two halves show from two places, its walls broken at the join; always one
            // picture, whatever the setting and the union's fit)
            range_cam_ = fishing && dual_3d_ && ph::warp::current_course() == ph::minigames::kCourseMolida &&
                         float(w) * 3.0f >= float(h) * 4.0f - 8.0f;  // (a taller window: the two halves, one above the other)
            s_.range_cam = range_cam_;
            if (range_cam_) boss_cam = true;
            const bool dive = fishing && ph::minigames::wide_view(ph::warp::current_course(), ph::warp::current_map()) == ph::minigames::WideView::Touch;
            const bool dual_boss_scene = play && (ntr::single_one_camera_ph(course, in_shop) ||
                                                  ph::minigames::wide_view(ph::warp::current_course(), ph::warp::current_map()) == ph::minigames::WideView::Joined);
            dual_boss_now = ntr::dual_boss_on(view.dual_boss, dual_boss_scene, dual_3d_, view.gpu && frame.gl_texture != 0, two_displays);
            // (Single: as wide as the window for every scene, SceneWidth; the scene is the last frame's)
            const bool single_width = in_single && view.gpu && frame.gl_texture && !two_displays;
            if (!single_width && !dual_boss_now) scene_width_.reset();
            const int want_cam_extra =
                boss_cam && !single_width ? ntr::one_camera_wide_extra(w, h)
                : boss_cam                ? scene_width_.frame(ntr::SingleScene::OneCamera, w, h, view.wide)
                : dual_boss_now           ? scene_width_.frame(ntr::SingleScene::Stitched, w, h, view.wide)
                : dive                    ? (view.wide ? ntr::touch_wide_extra(w, h) : 0)
                : fishing                 ? ntr::fishing_wide_extra(w, h, view.wide)
                : single_width            ? scene_width_.frame(single_scene_, w, h, view.wide)
                                          : 0;
            const bool want_fishing = fishing && !boss_cam && want_cam_extra > 0;
            if (want_cam_extra != boss_cam_extra_ || want_fishing != fishing_wide_ || single_width != single_width_) {
                boss_cam_extra_ = want_cam_extra, fishing_wide_ = want_fishing, single_width_ = single_width;
                set_scene_video(view);
                video_asked_ = frames_;
            }
            // (the log: why a boss fight is or is not one picture, each time that changes; logcat on the phone)
            const int why = (boss ? 1 : 0) | (play ? 2 : 0) | (dual_3d_ ? 4 : 0) | (frame.gl_texture ? 8 : 0) |
                            (union_off_ ? 16 : 0) | (boss_cam ? 32 : 0) | (view.one_camera ? 64 : 0);
            // (and every 2 seconds while the union is on: the fit, the map it took, the polygons it added)
            const bool tick = boss_cam && ffcc_seam_union && frames_ - one_cam_logged_ >= 120;
            if (boss && (why != one_cam_why_ || tick)) {
                one_cam_logged_ = frames_;
                std::fprintf(stderr,
                             "one camera: %s course %s play %d dual_3d %d gpu %d setting %d layout %d union_off %d "
                             "(fit good %d model %d bad %d matched %d inliers %d added %d kept %d) frame %llu\n",
                             boss_cam ? "on" : "off", course ? course : "-", play, int(dual_3d_),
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
                temple_timer(true);  // (one of the two shows it)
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
            if (sl == 1 && layer_wide(1) && dual_3d_ && ph::warp::current_course() == ph::minigames::kCourseSalvage)
                gl_->continue_sides(frame, 1, d.second, layer_held(1), ph::minigames::kSeaHalf, ph::minigames::kDeepSea);
            const bool hud_here = extra > 0 && frame.wide_layer == sl;
            gl_->draw_hd_text(sl, d.second, layer_wide(sl) ? extra : 0, hud_here ? frame_hud.data() : nullptr,
                              hud_here ? frame_hud_count : 0);
            draw_pause_buttons(sl, d.second, layer_wide(sl) ? extra : 0);
            if (sl == 1 && timer_hud) draw_temple_timer(d.second);
            if (sl == 1) {
                const ntr::GlPresenter::BentOver bent(*gl_, d.second);
                draw_chosen(d.second, d.second, layer_wide(1) ? extra : 0, touch_moves, touch_move_count);
            }
            ntr::second::end();
            }
        } else if (view.layout == Layout::Single || boss_cam || fishing_wide_) {
            // The Single screen layout (single_screen.hpp; LinkFarore's single-screen design): the scene from the
            // frame and the game's mode (gGame.mModeId 2: Adventure; DTCM 0x027E0618, the same in USA and Europe).
            layer_want_.clear();
            ntr::SingleFrame sf;
            sf.dual_3d = dual_3d_;
            // (the story view, SingleScene::Story, only without layer renders: with them the picture fills the window and
            // the narration is in a box over it, MessageBox; a page's end, with no words, must not change the view)
            sf.story = !dual_3d_ && !frame.gl_texture && story_now();
            const uint32_t mode = rt_->peek32(0x027E0618u);
            sf.playing = mode == 2 ? 1 : 0;
            sf.wide_layer = frame.wide_layer;
            // A two-screen menu in play (engine A's 2D over the top screen, both screens' backdrops whole) and the file
            // select (mode 3, its wooden board whole): one board each (single_draw.hpp, his single.c).
            boards_.want(layer_want_, frame, mode == 2 && frame.wide_layer == 0 && !dual_3d_ && frame.gl_texture,
                         mode == 3 && !dual_3d_ && frame.gl_texture, true);
            boards_.judge(frame, count_game_frame);
            sf.board = boards_.board();
            sf.file_select = mode == 3 && boards_.file_select();
            // A shop's counter (two-screen 3D, its wares seen by the shop hooks, ph_pad_hooks.hpp): the monitor layout
            // (single_draw.hpp, his ledger). Each ware's item: ActorShopItemBase::mShopItemId (+0x158); the wallet:
            // gItemManager (DTCM 0x027E0FB4, both releases) -> mNumRupees (+0x22); a message: gMessageManager +4
            // (zeldaret-ph). Each price: the shop hook asks the ware (ActorShopItem::vfunc_c0, ph_pad_hooks.cpp).
            if (mode == 2 && dual_3d_ && frame.gl_texture) {
                std::vector<ph::padhooks::ShopWareSpot> spots;
                int seller = -1;
                ntr::ShopState st;
                std::vector<ntr::ShopPictures::Ware> counter;
                if (ph::padhooks::shop_wares(spots, seller)) {
                    ntr::ChoiceBox hb;
                    const bool hl = shop_.active && shop_sel_.highlighted(hb);
                    std::vector<std::pair<int, int>> buttons;  // (x, y of each of the game's buttons)
                    for (const auto& w : spots) {
                        const int cx = (w.x0 + w.x1 - 1) / 2, cy = (w.y0 + w.y1 - 1) / 2;
                        if (w.button) {
                            if (w.x1 > w.x0) buttons.push_back({cx, cy});
                            continue;
                        }
                        ntr::ShopRow r;
                        r.item = w.item, r.price = w.price;
                        if (w.x1 > w.x0) r.box = {float(w.x0), float(w.y0), float(w.x1), float(w.y1)}, r.tap_x = cx, r.tap_y = cy;
                        r.focus = w.raised || (hl && w.x1 > w.x0 && hb.x0 == r.box.x0 && hb.y0 == r.box.y0);
                        st.picked |= w.raised;
                        if (r.box.w() > 0) counter.push_back({w.actor, w.item, r.box});
                        r.id = w.actor;
                        st.wares.push_back(r);
                    }
                    shop_order_.sort(st.wares, seller == 2 && !st.picked);
                    std::sort(buttons.begin(), buttons.end());
                    if (!buttons.empty()) st.back_x = buttons.back().first, st.back_y = buttons.back().second;
                    if (st.picked && buttons.size() >= 2) st.buy_x = buttons.front().first, st.buy_y = buttons.front().second;
                    if (const uint32_t im = rt_->peek32(0x027E0FB4u); im >= 0x02000000u && im < 0x02400000u)
                        st.rupees = int(rt_->peek32(im + 0x20u) >> 16);
                    st.talking = (rt_->peek32(0x027E0C68u + 0x04u) & 0xFFu) != 0;
                }
                const bool shop_now = !st.wares.empty();
                // The wares' pictures: from one of the counter at rest (the player choosing, none held up).
                st.resting = seller == 2 && !st.picked;
                if (count_game_frame && shop_pictures_.frame(st.resting, counter, gl_->has_kept_screen()) &&
                    !gl_->keep_screen(frame, 1, layer_held(1)))
                    shop_pictures_.reset();
                for (ntr::ShopRow& r : st.wares)
                    if (const ntr::ChoiceBox* p = shop_pictures_.find(r.id, r.item)) r.kept = true, r.picture = *p;
                if (shop_now) shop_state_ = st;
                if (count_game_frame) shop_seen_.frame(shop_now);
                if (!shop_seen_.on(10)) shop_pictures_.reset(), shop_order_.reset();
                // The message box: the 2D of the engine that was on the top screen in the frame the pictures are of (they
                // come a frame late or more), no captures; cut out on the CPU.
                for (int e = 0; e < 2; e++) {
                    shop_text_[e] = ntr::LayerJob{e, uint8_t(e == 0 ? ntr::LayerJob::ALL & ~ntr::LayerJob::BG0
                                                                     : ntr::LayerJob::ALL),
                                                  false, true, true};
                    layer_want_.add(shop_text_[e]);
                }
                shop_box_new_ = false;
                if (count_game_frame) {
                    const ntr::Frame::LayerPicture* p = nullptr;
                    for (int e = 0; e < 2 && !p; e++) {
                        p = ntr::find_layer_read(frame, shop_text_[e]);
                        if (p && (!p->pixels_new || ntr::engine_of_screen(0, p->from->wide_layer) != e)) p = nullptr;
                    }
                    if (p) {
                        const bool got = ntr::cut_text_box(p->pixels, p->pixels_width, shop_finder_, shop_box_, &shop_box_w_, &shop_box_h_);
                        shop_box_seen_.frame(got);
                        shop_box_new_ = got;
                    }
                }
            } else if (count_game_frame) {
                shop_seen_.reset(), shop_box_seen_.reset(), shop_pictures_.reset(), shop_order_.reset();
            }
            sf.shop = shop_seen_.on(10) && dual_3d_ && !shop_state_.wares.empty();
            // The title (mode 1, StartupScreen, with two-screen 3D: the seagulls): the logo over its sky, covering the
            // window (LinkFarore's title view). The logo is engine A's 2D layers on the top screen: asked for each frame
            // (read back later, so judged when engine A was on top in the frame it is of), seen when it covers a part of
            // the screen, not none of it nor all of it (a fade). Until then, and after it, the stitched view.
            // (the opening and the title are the course demo_title, in play as far as the mode says)
            const char* const course_here = ph::warp::course_name(ph::warp::current_course());
            const bool title_course = course_here && std::strcmp(course_here, "demo_title") == 0;
            if ((mode == 1 || title_course) && dual_3d_ && frame.gl_texture) {
                const ntr::LayerJob logo{0, ntr::LayerJob::BG1 | ntr::LayerJob::BG2 | ntr::LayerJob::BG3 | ntr::LayerJob::OBJ,
                                         false, false, true};
                layer_want_.add(logo);
                if (count_game_frame) {
                    const ntr::Frame::LayerPicture* p = ntr::find_layer_read(frame, logo);
                    if (p && p->pixels_new && p->from->wide_layer == 0) {
                        title_logo_.frame(ntr::title_logo_share(ntr::opaque_share(p->pixels, p->pixels_width)));
                    } else {
                        title_logo_.skip();
                    }
                }
                if (title_logo_.on(8)) sf.title = 1;
            } else if (count_game_frame) {
                title_logo_.reset();
            }
            // The opening at sea before it (his "one view"), and where the game says the title is up, that (the title's
            // object, gs_title_object: its type's table and a byte that is 0 while the opening plays; the USA and Europe
            // releases), so it is there before the logo has faded in.
            if (title_course && dual_3d_ && frame.gl_texture) {
                const uint32_t t = rt_->peek32(0x027E0E20u);
                const bool up = t >= 0x02000000u && t < 0x02400000u &&
                                rt_->peek32(t) == (s_.europe ? 0x02189858u : 0x021897D8u) && (rt_->peek32(t + 0x14) & 0xFFu) != 0;
                if (up) sf.title = 1;
                sf.opening = !sf.title;
            }
            // Crayk's lair: gPlayerControl (0x027E0FB8) +0x7C, the room (0x027E09A4 +0x0A), the camera manager's top
            // camera (0x027E0F64 +8; its height, +0x264).
            {
                if (mode == 2 && dual_3d_ && course_here && std::strcmp(course_here, "boss_pluck") == 0) {
                    const auto in_ram = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; };
                    const uint32_t pc = rt_->peek32(0x027E0FB8u), at = rt_->peek32(0x027E09A4u), cams = rt_->peek32(0x027E0F64u);
                    const uint32_t cam = in_ram(cams) ? rt_->peek32(cams + 8) : 0;
                    const int room = in_ram(at) ? int(rt_->peek32(at + 8) >> 16 & 0xFFu) : 0;
                    const bool control = in_ram(pc) && (rt_->peek32(pc + 0x7C) & 0xFFu) != 0;
                    const float height = in_ram(cam) ? float(int32_t(rt_->peek32(cam + 0x264))) / 4096.0f : 100.0f;
                    if (count_game_frame) eye_scene_.frame(room, control, height);
                    sf.eye = eye_scene_.now();
                } else if (count_game_frame) {
                    eye_scene_.reset();
                }
            }
            // Two-screen 3D as one picture: boss_cam (above).
            // Fishing: the two screens joined (the stitched scene, widened above), the touch screen alone at the catch.
            if (mode == 2 && dual_3d_ && ph::warp::current_course() == ph::minigames::kCourseFishing)
                sf.fish_catch = fish_view_.frame((rt_->peek32(0x027E0C68u + 0x04u) & 0xFFu) != 0 || in_cutscene(), count_game_frame);
            else fish_view_.reset();
            // (the salvage dive: the arm's view alone; the ship above it is another view, not more of the same)
            if (mode == 2 && dual_3d_ && ph::minigames::wide_view(ph::warp::current_course(), ph::warp::current_map()) == ph::minigames::WideView::Touch)
                sf.fish_catch = true;
            one_cam_.want(layer_want_, boss_cam || sf.title == 1 || sf.opening || sf.eye == 1);
            one_cam_.judge(frame, count_game_frame);
            sf.one_camera = boss_cam;
            sf.peek = s_.single_peek.load();
            if (s_.picture_map.load()) sf.peek = false;  // (the map key is the wall picture's: ph_assist.hpp)
            else if (ntr::single_scene_of(sf) != ntr::SingleScene::Field) s_.single_peek = false;  // (the peek is the field's)
            const ntr::SingleScene scene = ntr::single_scene(sf);
            if (scene != single_scene_ && ph::padhooks::debug())
                std::fprintf(stderr, "single: %s (frame %llu)\n", ntr::single_scene_name(scene), (unsigned long long)frames_);
            single_scene_ = scene;
            s_.single_scene = int(scene);
            // The minimap: not while a message halts the game (gMessageManager +4, DTCM 0x027E0C68, both releases)
            // when its words can be shown as subtitles (HD text: GPU renderers, HD text or Top text on touch on;
            // without them the minimap stays, as it is the top screen and its words), nor without the HUD (a cutscene). At sea (course 0, gMapManager
            // 0x027E0E60 -> Course +0, both releases) the top-right corner is free and it goes up.
            single_message_ = (rt_->peek32(0x027E0C68u + 0x04u) & 0xFFu) != 0;
            const bool at_sea = course_at_sea();
            // Only in play itself: the touch-screen UI (data_027e077c, DTCM 0x027E077C, both releases) is the field's,
            // 1, not a panel over it (the Collection, the pause screen) - PH-PC-Recomp single.c's "play".
            single_at_sea_ = at_sea;
            const bool field_ui = rt_->peek32(0x027E077Cu) == 1;
            // A message on the other screen (single_draw.hpp, his message_box): its box over the field, the minimap away.
            message_.update(layer_want_, frame, scene == ntr::SingleScene::Field, count_game_frame);
            // A message over the map without halting the game (single_layers.hpp, MessageOverMap): HD text only, whose
            // letters the corner map lacks.
            if (scene == ntr::SingleScene::Field && ph::hd_text_enabled()) {
                std::vector<ph::TextBox> top_boxes;
                std::vector<ntr::HdGlyph> top_letters;
                ph::text_boxes(0, top_boxes);
                ph::hd_text_draw_list(0, top_letters);
                ph::TextBox bubble;
                map_message_.update(top_boxes, top_letters, count_game_frame,
                                    ph::top_speech_bubble(bubble) || ph::message_left_out());
            } else {
                map_message_.reset();
            }
            // (What a Phantom shouts on a temple floor is such a message: its words go to the box, but the map one flees by and
            // the time stay.)
            const bool over_map = map_message_.on() && !temple_floor();
            const bool hud_ok = !(single_message_ && (ph::hd_text_enabled() || ph::subtitles_recorded())) && !hud_missing(frame) && field_ui &&
                                !message_.shown && !over_map && (at_sea || !in_cutscene());
            // (At sea the DS keeps the chart up through talk, his "field": Ciela marks what is found on it.)
            const bool sea_talk = at_sea && (single_message_ || map_message_.on()) && field_ui && !hud_missing(frame) && !message_.shown;
            const bool map_ok = (hud_ok || sea_talk) && view.minimap && !message_.empty;  // (the minimap setting: F6, the "Hide" key hint)
            single_hints_ = hud_ok && scene == ntr::SingleScene::Field;
            // (the equipped item, for the hints to keep clear of: on foot, that corner is something else's on a vehicle)
            if (!single_hints_ || at_sea) {
                corner_item_.reset();
                sand_timer_ = {};
            } else if (count_game_frame) {
                std::vector<ntr::ObjRect> objs;
                uint32_t objs_seq = 0;
                ph::touch_objs(1, objs, objs_seq);
                if (temple_floor()) ph::temple::leave_out_shout(objs);
                corner_item_.frame(objs);
                sand_timer_ = ph::map_timer();
            }
            // (Left-handed, the hearts are in that corner at sea: the minimap stays under them, as on land.)
            const bool corner_free = at_sea && !ntr::pad::ship_left.load();
            single_ = ntr::compute_single_views(float(w), float(h), scene, extra, dual_3d_ ? 2 : frame.wide_layer, map_ok,
                                                corner_free, false, view.stretch);
            if (scene == ntr::SingleScene::Field && temple_floor())  // (ph_temple_map.hpp)
                single_.mini = single_.mini_home = ph::temple::small_map(single_.mini, single_.picture);
            // Dragged before: where the player put it, not the scene corner (minimap.hpp, PlacedMap).
            ntr::place_single_minimap(single_, view.single_map_place, float(w), float(h));
            v = single_.views;
            story = scene == ntr::SingleScene::Story;
        } else {
            const Layout shown = view.layout == Layout::Top && s_.pointer_shown.load() ? Layout::Bottom : view.layout;
            if (shown == Layout::Auto) {
                const bool engine_a_top = frame.wide_layer == 0;
                const uint32_t bcnt = frame.dispcnt[1];
                const bool b_blank = ((bcnt >> 16) & 3) == 0 ||
                                     (((bcnt >> 8) & 0x0F) == 0 && (!(bcnt & 0x1000) || frame.obj_count[1] == 0));
                const auto two_views = [&] {
                    if (!rt_) return false;
                    if (s_.europe) return rt_->peek32(0x027E0618u) == 2 && ntr::boss_course_ph(ph::warp::course_name(ph::warp::current_course()));
                    const uint32_t mode = rt_->peek32(0x027E0618u), scene = rt_->peek32(0x027E0F64u);
                    if ((mode != 1 && mode != 55 && mode != 59) || scene < 0x02000000u || scene >= 0x02400000u) return false;
                    ntr::Camera cameras[2];
                    for (uint32_t i = 0; i < 2; i++) {
                        const uint32_t cam = rt_->peek32(scene + 4 + 4 * i);
                        if (cam < 0x02000000u || cam >= 0x02400000u) return false;
                        for (uint32_t k = 0; k < 12; k++) cameras[i].m[k] = int32_t(rt_->peek32(cam + 0x1C + 4 * k));
                    }
                    return !ntr::one_picture(cameras[0], cameras[1]);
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
            story = shown != Layout::Both && shown != Layout::Auto && !dual_3d_ && story_now();
            v = story ? ntr::compute_story_views(float(w), float(h))
                      : shown == Layout::Auto ? ntr::auto_views(float(w), float(h), s_.auto_view(), view.stretch, extra,
                                                                dual_3d_ ? 2 : frame.wide_layer)
                                              : ntr::compute_views(float(w), float(h), shown, view.stretch, extra,
                                                                   dual_3d_ ? 2 : frame.wide_layer);
            temple_timer(v.bottom_shown && v.small_layer != 1);
        }
        s_.story_view = story;
        // (fishing's gauge, the salvage arm's marks and back arrow beside the phone's buttons, in every layout: Both joins the two screens by itself)
        gauge_in_ = v.bottom_shown && ph::warp::current_course() == ph::minigames::kCourseFishing
                        ? ntr::gauge_inset(ntr::pad::left_clear.load(), v.bottom, extra)
                    : v.bottom_shown && ph::warp::current_course() == ph::minigames::kCourseSalvage
                        ? ntr::gauge_inset(std::max(ntr::pad::left_clear.load(), ntr::pad::top_clear.load()), v.bottom, extra)
                        : 0;
        const bool single = dual_boss_now || ((view.layout == Layout::Single || boss_cam || fishing_wide_) && !two_displays);
        s_.single_now = single;
        {  // (the phone's buttons step aside over the file list, DsPad)
            const ntr::Rect list = single && single_.scene == ntr::SingleScene::FileSelect ? single_.views.bottom : ntr::Rect{};
            ntr::pad::list_x = int(list.x), ntr::pad::list_y = int(list.y), ntr::pad::list_w = int(list.w), ntr::pad::list_h = int(list.h);
        }
        // The seam camera's view for the geometry engine (melonDS; from the next 3D on): only in the one-camera scene.
        const bool seam = single && single_.scene == ntr::SingleScene::OneCamera;
        one_cam_up_ = seam;
        single_seam_ = seam && view.layout == Layout::Single && !range_cam_;  // (the range has its own framing: its walls)
        if (!single_seam_) seam_fit_.reset();
        else if (count_game_frame && ffcc_union_have_good && !seam_set_by_test()) seam_fit_.frame(ffcc_union_ytop);
        // (the opening and the title: one screen's camera from a little further off)
        ntr::SeamView fixed;
        const bool far_view = single && dual_3d_ && frame.gl_texture && ntr::single_fixed_view(single_.scene, fixed);
        static const char* const title_test = std::getenv("PT_TITLE_VIEW");  // ("s,cy,k": another framing, a test)
        if (far_view) {
            if (count_game_frame) title_ease_.frame(single_.scene == ntr::SingleScene::Title);
            fixed = title_ease_.view(ntr::cover_title(single_, float(w), float(h)));
            v = single_.views;
            if (single_.scene == ntr::SingleScene::Title) ntr::parse_seam_view(title_test, fixed);
        } else {
            title_ease_.reset();
        }
        // (Crayk's entrance: the other screen's name for him goes over it, and no cutscene bar)
        const bool eye_intro = single && single_.scene == ntr::SingleScene::EyeIntro;
        // (nor as the fight begins: the bars close on the touch screen's view a moment before the player has Link)
        single_far_ = far_view || eye_intro || (single && single_.scene == ntr::SingleScene::Eye);
        const ntr::SeamView cam_view = far_view ? fixed : ntr::seam_view_now();
        if (seam || far_view) ffcc_seam_s = cam_view.fixed_s(), ffcc_seam_cy = cam_view.fixed_cy();
        ffcc_seam_k = seam || far_view ? cam_view.k : -1;
        ntr::set_even_veil(single && view.layout == Layout::Single);
        ntr::set_full_bars(single && view.layout == Layout::Single);
        ring_h_ = single && view.layout == Layout::Single ? float(h) : 0.0f;
        // (Gleeok's heads are placed from what the game reads: without this the two lists have them in two places; in every
        // layout with the one camera, not only Single; the Shooting Range has its own framing)
        ffcc_seam_raw_read = (seam && !range_cam_) || far_view ? 1 : 0;
        // (the union: from the touch screen's list only, k 1; PT_UNION=0 leaves it out, a test)
        static const bool union_test_off = [] { const char* e = std::getenv("PT_UNION"); return e && e[0] == '0'; }();
        ffcc_seam_union = seam && ntr::seam_view().k == 1 && !union_test_off ? (range_cam_ ? 3 : 1) : 0;  // (3: the range's targets, all alike)
        if (far_view && single_.scene == ntr::SingleScene::Title && cam_view.k == 1) ffcc_seam_union = 2;  // (with the logo)
        // (when the latch fell back to the halves, keep fitting in the background so a returning single camera re-arms it)
        ffcc_union_probe =
            !ffcc_seam_union && union_off_ && want_boss_cam && ntr::seam_view().k == 1 && !union_test_off ? 1 : 0;
        // The layer renders the scene draws from (single_layers.hpp), asked for the next frame, once a game frame; none
        // with the software renderer. Outside Single only Top text on touch's, the top screen without its sprites,
        // so a minimap there can leave out a dialogue box whose words are the subtitles.
        // (Single: also for a talk over the minimap, only while it lasts: that picture is a whole screen more to draw)
        if (!single) layer_want_.clear();
        if ((view.subtitles || (single && (single_message_ || map_message_.on()))) && view.layout != Layout::Both && frame.gl_texture && !two_displays && !ph::message_left_out())
            layer_want_.add(ntr::top_without_sprites(frame));
        if (count_game_frame) {
            if ((single || layer_want_.count() > 0) && frame.gl_texture) layer_req_.send(*rt_, layer_want_);
            else layer_req_.stop(*rt_);
        }
        halves_joined_ = dual_3d_ && !split_displays && !seam && !far_view && v.top_shown && v.bottom_shown &&
                         (!single || single_.scene == ntr::SingleScene::Stitched) &&
                         ntr::halves_wait_ph(ph::warp::course_name(ph::warp::current_course()));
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
            ntr::OneCameraRoom hut;
            std::array<ntr::OneCameraRoom::Point, std::size(ph::minigames::kHutLeft)> hut_l{};
            std::array<ntr::OneCameraRoom::Point, std::size(ph::minigames::kHutRight)> hut_r{};
            if (range_cam_) {
                for (size_t i = 0; i < hut_l.size(); i++) hut_l[i] = {ph::minigames::kHutLeft[i].x, ph::minigames::kHutLeft[i].y};
                for (size_t i = 0; i < hut_r.size(); i++) hut_r[i] = {ph::minigames::kHutRight[i].x, ph::minigames::kHutRight[i].y};
                hut.left = hut_l.data(), hut.left_count = int(hut_l.size());
                hut.right = hut_r.data(), hut.right_count = int(hut_r.size());
                if (ntr::pad::left_clear.load() > 0 || ntr::pad::top_clear.load() > 0) hut.hud = ph::minigames::kHutHud;
            }
            if (!one_cam_.draw(*gl_, frame, single_, view.smooth, &cam_hud, single_seam_, range_cam_ ? &hut : nullptr))
                gl_->screen(frame, ntr::seam_view().k, single_.picture, view.smooth, extra > 0,
                            layer_held(ntr::seam_view().k));
        } else if (far_view) {
            far_drawn = one_cam_.draw_view(*gl_, frame, single_, view.smooth);
            if (far_drawn && single_.title_words)  // (the words over the water, under Link)
                single_.words_y = float(h) * 0.80f, single_.copyright_y = float(h) * 0.915f;
        } else {
            one_cam_.not_drawn();
        }
        shop_page_ = single && single_.scene == ntr::SingleScene::Shop;
        if (shop_page_) {  // (the shop monitor)
            const bool box = shop_box_seen_.on(6) && shop_box_w_ > 0;
            ntr::draw_shop(*gl_, frame, single_, shop_state_, hint_keys, box ? shop_box_.data() : nullptr, shop_box_w_,
                           shop_box_h_, shop_box_new_ || !shop_box_drawn_, view.smooth, layer_held(0), layer_held(1),
                           s_.menu_pictures.rupee, board_moved);
            shop_box_drawn_ = box;
        } else {
            shop_box_drawn_ = false;
        }
        // (the panes, his single.c: the scene out of focus and darkened behind them, the 3D's a framed panel; the map
        // drawn on at full height, plain)
        const bool panes = single && single_.framed, map_pane = panes && single_.scene == ntr::SingleScene::Map;
        if (panes) {
            const int behind = frame.wide_layer == 1 ? 1 : 0;
            gl_->backdrop(frame, behind, {0, 0, float(w), float(h)}, 106.0f / 256.0f, layer_wide(behind), layer_held(behind));
        }
        if (story) {
            // The story view (layout.hpp): the picture alone (its 256 pixels), the narration's band of the top screen
            // under it, sharp; the narration's HD letters placed on the whole top screen and kept to the band.
            gl_->screen(frame, 1, v.bottom, view.smooth, false, false);
            gl_->draw_hd_text(1, v.bottom, 0);
            gl_->screen(frame, 0, v.top, false, false, false, ntr::kStoryBandV0, ntr::kStoryBandV1);
            const float px = v.top.h / float(ntr::kStoryBandY1 - ntr::kStoryBandY0);  // (one DS line, in pixels)
            const ntr::Rect whole{v.top.x, v.top.y - float(ntr::kStoryBandY0) * px, v.top.w, 192.0f * px};
            gl_->draw_hd_text(0, whole, 0, nullptr, 0, &v.top);
        }
        // (the one camera, in every layout: the touch screen's 2D is over the whole window, OneCameraHud, and what goes on
        // it too, a boss's name on its banner)
        const ntr::Rect& flat = seam && !range_cam_ ? single_.hud : v.bottom;
        const int text_extra = single && ntr::plain_screens(single_.scene) ? 0 : extra;
        if (v.top_shown && !story && !single_seam_ && !far_drawn) {
            if (panes) gl_->framed_screen(frame, 0, v.top, float(h), 1.0f, extra > 0 && !map_pane, layer_held(0));
            else if (!(single && single_.custom)) gl_->screen(frame, 0, v.top, view.smooth, extra > 0, layer_held(0));
            const bool wide_top = text_extra > 0 && frame.wide_layer == 0;
            gl_->draw_hd_text(0, v.top, layer_wide(0) && !map_pane ? text_extra : 0, wide_top ? frame_hud.data() : nullptr,
                              wide_top ? frame_hud_count : 0);
            if (eye_intro) {
                one_cam_.draw_touch_2d(*gl_, frame, v.bottom, view.smooth);
                gl_->draw_hd_text(1, v.bottom, layer_wide(1) ? extra : 0);
            }
        }
        if (v.bottom_shown && !story && !(single && single_.touch_unseen) && !far_drawn) {
            if (!(single && single_.custom)) gl_->screen(frame, 1, v.bottom, view.smooth, extra > 0, layer_held(1));
            // (the salvage dive: its sea ends within the wide picture. In every layout, not Single's view of it alone)
            if (extra > 0 && (single ? single_.scene == ntr::SingleScene::Catch : layer_wide(1)) && dual_3d_ &&
                ph::warp::current_course() == ph::minigames::kCourseSalvage)
                gl_->continue_sides(frame, 1, v.bottom, layer_held(1), ph::minigames::kSeaHalf, ph::minigames::kDeepSea);
            const ntr::HudMove* const hud_moves = text_extra > 0 ? touch_moves : nullptr;
            const int hud_move_count = text_extra > 0 ? touch_move_count : 0;
            const int bot_extra = layer_wide(1) ? text_extra : 0;
            gl_->draw_hd_text(1, flat, bot_extra, hud_moves, hud_move_count);
            draw_pause_buttons(1, flat, bot_extra);
            if (view.vehicle_hints && ship_hints_ && ntr::vehicle_hints_lit(ntr::screen_fade(frame, 1))) {  // (the buttons' names beside the ship's own controls)
                const float sx = v.bottom.w / (256.0f + 2.0f * float(bot_extra)), sy = v.bottom.h / 192.0f;
                const ntr::Rect keep[3] = {
                    single ? (single_.mini_shown ? single_.mini : ntr::Rect{})
                           : ntr::Rect{float(ntr::pad::map_x.load()), float(ntr::pad::map_y.load()), float(ntr::pad::map_w.load()), float(ntr::pad::map_h.load())},
                    cannon_shown_ ? ntr::Rect{v.bottom.x + (cannon_x_ + float(bot_extra)) * sx - 9 * sy, v.bottom.y + (cannon_y_ - 9) * sy, 18 * sy, 18 * sy} : ntr::Rect{},
                    s_.pointer_shown.load() && !cannon_shown_ ? ntr::Rect{v.bottom.x + (pointer_.x() + float(bot_extra)) * sx - 9 * sy, v.bottom.y + (pointer_.y() - 9) * sy, 18 * sy, 18 * sy} : ntr::Rect{}};
                ntr::draw_vehicle_hints(*gl_, ph::boat::hint_spots(hint_keys.vehicle, ship_lever_, ship_left_, ship_bottom_, wheel_on_), v.bottom, bot_extra,
                                        hud_moves, hud_move_count, keep, 3);
            }
            // (Single's file select: the top screen's words in the part of it drawn beside the list, not over the list)
            ntr::Rect fs_top, fs_shown;
            const bool fs_words = single && single_.scene == ntr::SingleScene::FileSelect && boards_.top_screen(fs_top, fs_shown);
            if (fs_words) gl_->draw_hd_text(0, fs_top, 0, nullptr, 0, &fs_shown);
            // (Single: the top screen's words while the minimap is away for a message; HD text, GPU renderers.)
            if (!v.top_shown && !fs_words && !(single && message_.shown) && !in_shop &&
                (view.subtitles || (single && (single_message_ || map_message_.on())))) {
                // (Single: a remark over the scene - Linebeck's at sea - in a box of its own, above the compass)
                gl_->draw_top_subtitles_on_bottom(v.bottom, bot_extra, ui,
                                                  single && single_.scene == ntr::SingleScene::Field ? 0.86f : 0.0f);
            }
            const ntr::AimHint aim_hint = !aim_active_ ? ntr::AimHint::None
                                          : one_.aiming() ? !aim_targeted_ ? ntr::AimHint::OneFree : targets_.chaining() ? ntr::AimHint::OneChain : ntr::AimHint::OneMark
                                          : !one_.active() && aim_targeted_ && targets_.chaining() ? ntr::AimHint::Chain : ntr::AimHint::None;
            if (view.vehicle_hints && aim_hint != ntr::AimHint::None)  // (what the buttons do: a boomerang's targets, the one button)
                ntr::draw_aim_hint(*gl_, v.bottom, ntr::aim_hint_parts(aim_hint, one_.active() && one_keys_.left() ? hint_keys.aim.with_left() : hint_keys.aim, s_.item_hold.load() == 1),
                                   single ? (single_.mini_shown ? single_.mini : ntr::Rect{})
                                          : ntr::Rect{float(ntr::pad::map_x.load()), float(ntr::pad::map_y.load()), float(ntr::pad::map_w.load()), float(ntr::pad::map_h.load())});
            draw_vehicle_zones();
            {
                const ntr::GlPresenter::BentOver bent(*gl_, v.bottom);
                if (draw_chosen(flat, v.bottom, bot_extra, hud_moves, hud_move_count)) {  // a selector's highlight
                } else if (aim_active_) {  // the item-aware aiming's marks, else cannon crosshair, else pointer (aim_hud.hpp)
                    if (aim_targeted_) ntr::draw_target_hud(*gl_, v.bottom, bot_extra, targets_.hud());
                    ntr::draw_aim_hud(*gl_, v.bottom, bot_extra, aim_hud_);
                } else if (cannon_shown_) {
                    ntr::draw_cannon_reticle(*gl_, v.bottom, bot_extra, cannon_x_, cannon_y_, cannon_on_target_);
                } else if (s_.pointer_shown.load()) {
                    ntr::draw_reticle(*gl_, v.bottom, bot_extra, pointer_.x(), pointer_.y());
                }
            }
            if (lock_.shown()) {  // (locked on: its mark)
                float x = lock_.middle_x(), y = lock_.middle_y(), tx = lock_.top_x(), ty = lock_.top_y();
                ntr::unbend_ds(v.bottom, bot_extra, gl_->screen_bend(), x, y);
                ntr::unbend_ds(v.bottom, bot_extra, gl_->screen_bend(), tx, ty);
                ntr::draw_lock_mark(*gl_, v.bottom, bot_extra, x, y, tx, ty, 0.5f + 0.5f * std::sin(float(frames_ % 60) * 0.10472f));
            }
            // The action prompt (ph_prompt.hpp): a label above its target, pointing down at it; "A" in front of it
            // with Button actions (A acts in front of Link), else a touch on it does.
            if (prompt_.on && !s_.pointer_shown.load()) {  // (the label and its look: the same in both games)
                float x = prompt_.x, y = prompt_.y;
                ntr::unbend_ds(v.bottom, bot_extra, gl_->screen_bend(), x, y);
                ntr::prompt::draw_label(*gl_, v.bottom, bot_extra, ui, x, y,
                                        ntr::prompt::label_key(s_.pad_play.load(), hint_keys.act),
                                        ph::prompt::verb_name(prompt_.verb),
                                        s_.prompt_style.load(), s_.menu_pictures.bubble, prompt_bubble_);
            }
            // A page drawn on in a scene (the number sign, a symbol door, the postman's slip) with the controller's pointer up:
            // what its buttons do, along the top of the touch screen.
            // (a Phantom Sphere: over the battle, and how to bring the pointer there)
            if (draw_panel_ != 0 && (draw_panel_ == 4 || s_.pointer_shown.load())) {
                const auto named = [](const std::string& key, const char* name) {  // (its icon, with Button icons)
                    return ntr::icons::starts_with_icon(key) ? key : std::string(name);
                };
                const std::string guide =
                    draw_panel_ == 4   ? std::string("Right stick: pen, to draw an hourglass")
                    : draw_panel_ == 5 ? named(hint_keys.act, "A") + ": tap the hourglass, to draw one"
                    : draw_panel_ == 6 ? "D-pad / stick: move   " + named(hint_keys.act, "A") + ": mark the place"
                    : draw_panel_ == 7 ? "D-pad / stick: move   " + named(hint_keys.act, "A") + " (hold): rub"
                                     : "D-pad / stick: pen   " + named(hint_keys.act, "A") + " (hold): draw" +
                                           (draw_panel_ >= 2 ? "   " + named(hint_keys.back, "B") + ": back" : std::string());
                // (readable on a handheld, and no wider than the touch screen - which a battle may show small, inside the picture)
                const bool battle = draw_panel_ >= 3 && draw_panel_ <= 5;
                const float room = battle ? float(w) : v.bottom.w, tall = battle ? float(h) : v.bottom.h;
                const float cells = ntr::icons::cells(guide);
                const float size = std::min(std::max(9 * ui, tall * 0.027f), (room - 12 * ui) / cells);
                const float bw = size * cells + 12 * ui, bh = size + 8 * ui;
                const float x = v.bottom.x + (v.bottom.w - bw) / 2, y = v.bottom.y + 4 * ui;
                gl_->fill({x, y, bw, bh}, 0xC0000000u);
                gl_->text(x + 6 * ui, y + 4 * ui, size, guide, 0xFFFFFFFFu);
            }
        }
        if (single && single_.scene == ntr::SingleScene::Eye)  // (what Crayk sees)
            gl_->round_glass(frame, 0, single_.mini, float(h), layer_wide(0), layer_held(0));
        // (the minimap then without them; the map looked at has them)
        timer_touch_ = timer_touch;
        ph::set_map_timer_off((timer_touch || (single && single_.scene == ntr::SingleScene::Field)) && s_.adventure_art.ok());
        ntr::Rect timer_at;  // (where it is on the window, for the achievement banner)
        if ((timer_hud && v.bottom_shown) || (single && single_hints_)) {  // (the temple's sand and time, which the DS has on the map screen)
            draw_temple_timer(v.bottom);
            if (sand_timer_.shown) timer_at = ph::adventure::timer_rect(v.bottom, v.bottom.h / 192.0f);
        }
        // (the key hints beside the minimap: "Map", "Hide"; not where its screen shows nothing: the pause screen as it opens,
        // a boss's lair before the fight)
        if (single && single_hints_ && !message_.empty && !s_.menu_bar_open.load())
            ntr::draw_mini_hints(*gl_, single_, view.minimap, hint_keys, hint_hits,
                                  (single_.mini_shown ? hint_fade_.shown() : 1.0f) * ntr::mini_hints_light(frame, single_.mini_shown),
                                  view.minimap_hints, corner_item_.rect(v.bottom, layer_wide(1) ? text_extra : 0, touch_moves, touch_move_count),
                                  mini_fade_.aside());
        if (single && single_.scene == ntr::SingleScene::Peek) {  // (the map peek: the big map over the darkened scene)
            gl_->fill({0, 0, float(w), float(h)}, 0x6E000000u);
            ntr::draw_single_minimap(*gl_, frame, single_.mini, view.subtitles, float(h), 1.0f);
            // ("Back", in its corner)
            const float uh = std::min(float(h), float(w) * 0.75f), hh = uh * 0.062f, m = uh * 0.02f;  // (a phone held upright)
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
        if (single && single_.title_words) {  // (the title: "Press <Start> to start" under the logo, the copyright)
            ntr::TitlePrompt prompt;
            {
                std::lock_guard<std::mutex> lock(s_.title_mutex);
                prompt.key = s_.title_key;
            }
            if (prompt.key.empty()) prompt = {"Tap to start", "", ""};
            ntr::draw_title_words(*gl_, single_, prompt, ntr::kTitleColoursPH, "\xC2\xA9 2007 Nintendo",
                                  double(SDL_GetTicks()) / 1000.0);
        }
        if (save_flow_.dialog_open() || save_flow_.toast_visible()) ntr::draw_save_overlay(*gl_, w, h, save_flow_);
        // The minimap: the screen not shown, small, where the phone's pad put it (ntr::pad::map_*), like a game's
        // corner map. The same picture as that screen would show, kept to its own shape inside the rectangle.
        // (Hidden while the game shows no HUD for half a second: cutscenes. DsPad hides its frame too.)
        // (Two-screen 3D: both screens are shown, joined.)
        // (PC: the edit mode keeps it shown, map_hot 2: it cannot vanish while it is moved. The phone never sets it.)
        const bool map_editing = ntr::pad::map_hot.load() == 2;
        // (Not while engine A - the screen with the 3D, wide_layer - is the one the minimap shows: the HUD check reads
        // engine A's sprites, so with engine A moved to the screen not shown it finds no hearts there and takes any
        // such scene for a cutscene. The fishing log's catches page does this: its list runs over both screens, engine
        // A on the top one, and in the Touch layout the top half was gone with a GPU renderer (the software one has no
        // HUD check). A cutscene drawn on that screen is better shown small than not at all.)
        // (dual_still_: engine A has stayed there. Two-screen 3D moves it every frame, and without widescreen dual_3d_
        // does not see that: the minimap would flicker.)
        const int map_layer = v.top_shown == v.bottom_shown ? -1 : v.top_shown ? 1 : 0;
        const bool a_on_map = !dual_3d_ && dual_still_ >= 4 && map_layer >= 0 && frame.wide_layer == map_layer;
        // (Nor while Link walks by a held touch: hud_missing.)
        // (Nor over a scene's "Skip" - scene_skip.hpp - where that screen is the one shown.)
        const bool hud_gone = ((hud_missing(frame) && !a_on_map) || (scene_skip_.up() && v.bottom_shown)) && !map_editing;
        // (Single: the phone's pad draws no minimap of its own; the layout's is drawn below.)
        ntr::pad::map_hidden.store(hud_gone || dual_3d_ || two_displays || story || single);  // (two displays: each shows its screen)
        if (single && single_.scene == ntr::SingleScene::Field) {
            // The Single layout's minimap (single_draw.hpp, its HD text with it), at the top
            // right of the picture, under the item icon; it makes room for Link, the aim and answers (MiniMapFade).
            if (count_game_frame) {
                const float px = v.bottom.w / (256.0f + 2.0f * float(extra)), py = v.bottom.h / 192.0f;
                const auto at = [&](float x, float y, float above, float below) {
                    return ntr::MiniMapFade::hides(single_.mini, float(h), v.bottom.x + (x + float(extra)) * px,
                                                   v.bottom.y + y * py, above, below);
                };
                auto over = ntr::MiniMapFade::Clear;
                if (!single_at_sea_ && link_seen_ && at(link_at_[0], link_at_[1], 2.0f, 0.5f)) over = ntr::MiniMapFade::Under;
                if (prompt_.on && at(prompt_.x, prompt_.y, 1.0f, 2.0f)) over = ntr::MiniMapFade::Under;
                if (aim_active_ || choice_.active) over = ntr::MiniMapFade::Aside;
                // (a place's or a boss's name, an answer: the map and its key hints step aside for the words)
                std::vector<ph::TextBox> words;
                ph::text_boxes(1, words);
                const bool named = ntr::text_over_map(single_, v.bottom, float(extra), words);
                if (named) over = ntr::MiniMapFade::Aside;
                if (temple_floor() && over == ntr::MiniMapFade::Clear) mini_fade_.frame(temple_map_look(single_.mini, v.bottom, extra, float(h)));
                else mini_fade_.frame(over);
                // (the hints go and come back with the map)
                if (over != ntr::MiniMapFade::Aside && temple_floor())
                    hint_fade_.frame(temple_hints_look(ph::temple::beside_map(single_.mini, single_.picture), v.bottom, extra));
                else hint_fade_.frame(over == ntr::MiniMapFade::Aside ? over : ntr::MiniMapFade::Clear);
            }
            const int map_engine = ntr::engine_of_screen(0, frame.wide_layer);
            if (single_.mini_shown)
                ntr::draw_single_minimap(*gl_, frame, single_.mini, view.subtitles || single_message_ || map_message_.on(), float(h),
                                         mini_fade_.now() * ntr::master_fade(frame, map_engine), ph::message_left_out(),
                                         temple_floor() ? ph::temple::kMapLabels : 0.5f);
        }
        if (!single && v.top_shown != v.bottom_shown && !two_displays && ntr::pad::map_w.load() > 0 && ntr::pad::map_h.load() > 0 && !hud_gone && !dual_3d_) {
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
                std::vector<ph::TextBox> boxes;
                ph::text_boxes(main_layer, boxes);
                float bottom = r.y + r.h;
                for (const ph::TextBox& b : boxes) {
                    const float x0 = main_r.x + (b.x0 + float(main_extra)) * mx, x1 = main_r.x + (b.x1 + float(main_extra)) * mx;
                    const float y0 = main_r.y + b.y0 * my, y1 = main_r.y + b.y1 * my;
                    if (x0 < r.x + r.w && x1 > r.x && y0 < bottom && y1 > r.y) bottom = std::min(bottom, y0 - 6.0f);
                }
                const float dy = map_lift_.frame(std::min(0.0f, std::max(bottom - r.h, 0.0f) - r.y), count_game_frame);
                r.y += dy;
                ntr::pad::map_dy.store(int(std::lround(dy)));
            }
            // (the Touch layout on a temple floor: as see-through as Single's, ph_temple_map.hpp; not while it is moved)
            const bool see = temple_floor() && layer == 0 && !map_editing;
            if (!see) touch_fade_ = {};
            else if (count_game_frame) touch_fade_.frame(temple_map_look(r, v.bottom, layer_wide(1) ? extra : 0, float(h)));
            if (see && touch_fade_.shown() < 1.0f) gl_->fade_next(touch_fade_.shown());
            gl_->screen(frame, layer, r, view.smooth, extra > 0, layer_held(layer));
            if (see) gl_->fade_next(0);
            const bool hud = layer_extra && layer == frame.wide_layer;
            // (Top text on touch, the top screen here: its dialogue box taken out, its words being the subtitles;
            // else its text, so no speech bubble is left empty. The atlas only grows, so two sizes cost no rebuild.
            // The box's place is in the screen's DS 256 pixels, the middle of a wide picture.)
            const float ds_w = r.w * 256.0f / (256.0f + 2.0f * float(layer_extra));
            const ntr::Rect ds{r.x + (r.w - ds_w) / 2, r.y, ds_w, r.h};
            if (!(layer == 0 && (ph::message_left_out() || (view.subtitles && ntr::hide_relocated_boxes(*gl_, frame, ds, view.smooth, &r)))))
                gl_->draw_hd_text(layer, r, layer_extra, hud ? frame_hud.data() : nullptr, hud ? frame_hud_count : 0);
            draw_pause_buttons(layer, r, layer_extra);
#ifndef __ANDROID__
            ntr::minimap_frame(*gl_, r, ntr::pad::map_hot.load(), float(w), float(h), ui,
                               hint_keys.place);  // (the phone's pad draws its own)
#endif
        }
        // A message at sea is left out of the chart (the game does not draw it there: ph_text.hpp) while the chart is the
        // small map beside a scene that shows its words. Asked all along, not from its first word: no frame has the box.
        ph::set_message_left_out(course_at_sea() && !v.top_shown && v.bottom_shown && !two_displays && !in_shop && frame.gl_texture &&
                                 (single ? single_.mini_shown && single_.scene == ntr::SingleScene::Field && !message_.shown
                                         : view.subtitles));
        // Frames per second: the game's frames shown, counted over a second.
        if (count_game_frame) fps_frames_++;
        fps_pictures_++;
        if (count_game_frame) if (const uint64_t now = SDL_GetTicks(); now - fps_since_ >= 1000) {
            ntr::pad::game_fps10 = int(fps_frames_ * 10000 / (now - fps_since_));
            ntr::pad::picture_fps10 = int(fps_pictures_ * 10000 / (now - fps_since_));
            fps_frames_ = fps_pictures_ = 0;
            fps_since_ = now;
        }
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
        // The temple hall's floor picker, on the screen Link walks on, under the hearts: a key hint like the minimap's.
        if (const std::string pick = s_.floor_picker.load() ? ph::temple::picker_text() : std::string();
            pick.empty() || (single && single_.scene != ntr::SingleScene::Field)) {
            std::lock_guard<std::mutex> lock(s_.hint_mutex);
            s_.floor_pill = {};
        } else {
            const ntr::Rect pic = v.bottom_shown ? v.bottom : v.top;
            float bh = std::max(20 * ui, std::min(pic.h, pic.w * 0.75f) * 0.07f), y = pic.y + pic.h * 0.11f;
            // (touch: arrows; a press on either half works everywhere, choice_pill_at)
            const std::string key = hint_keys.floors.empty() ? "<" : hint_keys.floors, key2 = hint_keys.floors.empty() ? ">" : "";
            ntr::Rect pill;
            float pw = ntr::hint_pill(*gl_, 0, 0, bh, key, pick, 1, false, key2);
            if (pw > pic.w * 0.94f) bh *= pic.w * 0.94f / pw, pw = pic.w * 0.94f;
            if (pw > 0) {
                pill = {pic.x + (pic.w - pw) / 2, y, pw, bh};
                ntr::hint_pill(*gl_, pill.x, y, bh, key, pick, 0.95f, true, key2);
            } else {  // (no HD font)
                const float size = std::min(bh * 0.6f, pic.w * 0.9f / float(pick.size())), tw = size * float(pick.size());
                const float x = pic.x + (pic.w - tw) / 2;
                pill = {x - size / 2, y - size / 2, tw + size, size * 2};
                gl_->fill(pill, 0xC0000000);
                gl_->text(x, y, size, pick, 0xFFFFFFFF);
            }
            std::lock_guard<std::mutex> lock(s_.hint_mutex);
            s_.floor_pill = pill;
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
            const char* const renderers[] = {"Software", "GPU", "Compute"};
            const char* const wides[] = {"", "16:9", "21:9", "16:10"};
            const char* const speeds[] = {"1x", "2x", "4x", "max"};
            char line[160];
            std::vector<std::string> lines;
            std::snprintf(line, sizeof line, "%s %dx  wide %s  layer %s", renderers[!view.gpu ? 0 : view.compute ? 2 : 1],
                          view.gpu ? view.scale : 1, extra > 0 ? wides[std::clamp(view.wide_mode, 1, 3)] : "off",
                          !extra ? "-" : frame.wide_layer == 0 ? "top" : "bottom");
            lines.push_back(line);
            std::snprintf(line, sizeof line, "%d.%d fps  frame %.1f ms  game %.1f ms  speed %s%s", ntr::pad::game_fps10.load() / 10,
                          ntr::pad::game_fps10.load() % 10, debug_total_ms_, debug_game_ms_, speeds[std::clamp(s_.debug_speed.load(), 0, 3)],
                          s_.debug_hold.load() ? "  PAUSED" : "");
            lines.push_back(line);
            ntr::game::dev_tools()->overlay_lines(lines);  // (the game's course and map, a warp armed)
            lines.push_back(s_.debug_about);
            ntr::dev::draw_overlay(*gl_, lines, float(w), float(h), ui);  // (wrapped to fit the window)
            const auto outline = [&](const ntr::Rect& r, uint32_t argb) {
                const float t = 2 * ui;
                gl_->fill({r.x, r.y, r.w, t}, argb);
                gl_->fill({r.x, r.y + r.h - t, r.w, t}, argb);
                gl_->fill({r.x, r.y, t, r.h}, argb);
                gl_->fill({r.x + r.w - t, r.y, t, r.h}, argb);
            };
            // (Outline: the wide screen. With ph-title-flicker merged, both while it holds two-screen 3D, orange when held.)
            if (v.top_shown && extra > 0 && frame.wide_layer == 0) outline(v.top, 0xC000C0FFu);
            if (v.bottom_shown && extra > 0 && frame.wide_layer == 1) outline(v.bottom, 0xC000C0FFu);
        }
        if (auto* br = s_.boss_rush.load(std::memory_order_relaxed)) {
            if (auto* brui = s_.boss_rush_ui.load(std::memory_order_relaxed)) {
                brui->set_minimap(s_.single_mini);  // (written by this thread, above)
                brui->set_times_hidden(s_.pause_screen.load());
                brui->draw(*gl_, *br, float(w), float(h), v.top_shown && v.bottom_shown, SDL_GetTicks());
            }
        }
        if (const std::string note = s_.current_note(); !note.empty())  // "Saved to slot 3"
            ntr::notice::draw(*gl_, float(w), float(h), ui, note, ntr::notice::kSea);
        // The player's trophy icons, if they put some in the data folder (trophy_icons.hpp; on Android the launcher's
        // import puts them there): at first, and again after a download. Read whether or not the menu is open, since
        // the unlock banner below shows them too.
#ifndef __ANDROID__
        const int icons_gen = g_trophy_icons_gen.load();
#else
        const int icons_gen = 0;  // (no download on the phone: read once)
#endif
        if (trophy_icons_gen_ != icons_gen && !icons_read_.busy()) {
            trophy_icons_gen_ = icons_gen;
            icons_read_.start([dir = s_.state_dir.parent_path() / "trophy-icons", n = s_.achievements.snapshot().total_count] {
                return ntr::load_trophy_icons(dir, n);
            });
        }
        if (ntr::TrophyIcons icons; icons_read_.take(icons) && !icons.empty()) {
            gl_->set_ui_image(kTrophyIconsSlot, icons.cols * ntr::TrophyIcons::kCell, icons.rows * ntr::TrophyIcons::kCell,
                              icons.argb.data());
            toast_icon_cols_ = icons.cols, toast_icon_rows_ = icons.rows, toast_icon_cell_ = icons.cell;
#ifndef __ANDROID__
            menu_art_.trophy_cols = icons.cols, menu_art_.trophy_rows = icons.rows;
            menu_art_.trophy_cell = icons.cell, menu_art_.trophy_lock_cell = icons.lock_cell;
#endif
            std::fprintf(stderr, "trophy icons from %s\n", (s_.state_dir.parent_path() / "trophy-icons").string().c_str());
        }
        s_.achievements.draw_toast(*gl_, w, h, ui, SDL_GetTicks(), timer_at, [this](int number, float x, float y, float size) {
            const int cell = number >= 0 && size_t(number) < toast_icon_cell_.size() ? toast_icon_cell_[size_t(number)] : -1;
            if (cell < 0 || toast_icon_cols_ <= 0 || toast_icon_rows_ <= 0) return false;
            // (half a pixel in from the cell's edges, so the next cell's never show when it is scaled)
            constexpr float in = 0.5f / float(ntr::TrophyIcons::kCell);
            const float cu = 1.0f / float(toast_icon_cols_), cv = 1.0f / float(toast_icon_rows_);
            const float cx = float(cell % toast_icon_cols_), cy = float(cell / toast_icon_cols_);
            gl_->ui_image_part(kTrophyIconsSlot, {std::round(x), std::round(y), std::round(size), std::round(size)},
                               (cx + in) * cu, (cy + in) * cv, (cx + 1 - in) * cu, (cy + 1 - in) * cv);
            return true;
        });
        if (quick_wheel_.is_open()) {
            ph::adventure::draw_wheel(*gl_, s_.adventure_art, adv_uploaded_, quick_wheel_, quick_wheel_slots_, w, h, hint_keys.menu);
            if (!wheel_shot_.empty()) {  // (a scripted run's picture of it: the window)
                std::vector<uint32_t> px;
                int sw = 0, sh = 0;
                if (gl_->read_window(px, sw, sh) && !ntr::write_png(wheel_shot_, px.data(), sw, sh))
                    std::fprintf(stderr, "screenshot: cannot write %s\n", wheel_shot_.c_str());
                wheel_shot_.clear();
            }
        }
        if (adv_.is_open()) {
            ph::adventure::draw(*gl_, s_.adventure_art, adv_uploaded_, adv_, adv_inv_, adv_scene_, w, h, hint_keys.menu);
            if (!adv_shot_.empty()) {  // (a scripted run's picture of it: the window)
                std::vector<uint32_t> px;
                int sw = 0, sh = 0;
                if (gl_->read_window(px, sw, sh) && !ntr::write_png(adv_shot_, px.data(), sw, sh))
                    std::fprintf(stderr, "screenshot: cannot write %s\n", adv_shot_.c_str());
                adv_shot_.clear();
            }
        }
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
            ms.master_volume = view.master_volume;
            ms.music_volume = view.music_volume;
            ms.sfx_volume = view.sfx_volume;
            ms.beep_volume = view.beep_volume;
            ms.mute_background = view.mute_background;
            ms.audio_mode = pt::remaster::audio::audioMode(view.audio);
            ms.audio_quality = pt::remaster::audio::audioQuality(view.audio);
            ms.music = int(view.audio.music);
            ms.music_made = ntr::pad::music_made, ms.music_all = ntr::pad::music_all;
            ms.sail_speed = view.sail_speed;
            ms.sea_cam_invert = view.sea_cam_invert;
            ms.fishing_assist = view.fishing_assist;
            ms.auto_hourglass = view.auto_hourglass;
            ms.auto_puzzles = view.auto_puzzles;
            ms.goron_direct = view.goron_direct;
            ms.free_sailing = view.free_sailing;
            ms.sailing_calls = view.sailing_calls;
            ms.free_cam = view.free_cam;
            ms.adventure_menu = view.adventure_menu;
            ms.rumble = view.rumble;
            ms.action_prompt = view.action_prompt;
            ms.prompt_style = view.prompt_style;
            ms.button_text = view.button_text;
            ms.button_icons = view.button_icons;
            ms.compute = view.compute;
            ms.language = view.language;
            ms.clock = view.clock;
            ms.clock_days = view.clock_days;
            ms.menu_pause = view.menu_pause;
            ms.autosave = view.autosave;
            ms.mouse = view.mouse;
            ms.mouse_cursor = view.mouse_cursor;
            ms.dev_tab = view.dev;
            ms.europe = s_.europe;
            ms.hd_text = view.hd_text;
            ms.unpaced = ntr::pad::unpaced.load();
            ms.subtitles = view.subtitles;
            ms.minimap = view.minimap, ms.minimap_hints = view.minimap_hints, ms.vehicle_hints = view.vehicle_hints;
            ms.trophy_popups = view.trophy_popups;
            ms.one_camera = view.one_camera, ms.single_one_camera = view.single_one_camera;
            ms.buttons = view.buttons;
            ms.pad_face = menu.pad_face, ms.pad_family = menu.pad_family;
            ms.trophy_key = g_trophy_key.load(), ms.trophy_icons_ok = ntr::http_available();
            ms.icons_state = g_trophy_dl.state.load(), ms.icons_done = g_trophy_dl.done.load();
            ms.icons_total = g_trophy_dl.total.load(), ms.icons_missing = g_trophy_dl.missing.load();
            ms.pad_play = view.pad_play;
            ms.boat = view.boat;
            ms.pad_mode = view.pad_mode;
            ms.pointer_speed = view.pointer_speed;
            ms.virtual_stylus = view.virtual_stylus;
            ms.choice_select = view.choice_select;
            ms.start_hold = view.start_hold;
            ms.aim_mode = view.aim_mode;
            ms.aim_speed = view.aim_speed;
            ms.bombchu_mode = view.bombchu_mode;
            ms.item_hold = view.item_hold;
            ms.text_speed = view.text_speed;
            ms.dizziness = view.dizziness;
            ms.hero_mode = view.hero_mode;
            ms.cannon_assist = view.cannon_assist;
            ms.quick_cycle = view.quick_cycle;
            ms.wheel_cycle = view.wheel_cycle;
            ms.lock_on = view.lock_on;
            ms.rom_patched = s_.rom_patched;
            {
                std::lock_guard<std::mutex> lock(s_.dev_menu_mutex);
                ms.dev = s_.dev_menu.dev;
            }
            if (menu.on_tab(ntr::MenuTab::Trophies)) ms.achievements = s_.achievements.snapshot();
            ms.game = ntr::MenuGame::PhantomHourglass;
#ifdef PH_BUILD_LABEL
            ms.build = PH_BUILD_LABEL;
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

    // The Single screen layout: this frame's scene and places, and whether a message halts the game (its words shown
    // as subtitles while the minimap is away).
    bool halves_joined_ = false;  // the last frame showed 3D as its two halves, joined, in a fight where they wait
    ntr::SingleScene single_scene_ = ntr::SingleScene::Field;
    ntr::SingleViews single_;
    ntr::LayerWants layer_want_;     // the layer renders this frame's scene wants next (single_layers.hpp)
    ntr::LayerRequester layer_req_;
    ntr::Recently title_logo_;       // the title's logo seen lately (the Single layout's title view)
    ntr::SingleMessage message_;     // the other screen's message box, over the field (single_draw.hpp)
    ntr::MessageOverMap map_message_;  // a message over the other screen's map: its words as subtitles
    ph::sand_timer::Timer sand_timer_;  // the temple's sand and time, on the map screen (at the touch screen's top centre)
    // A world point in the window, the touch screen's picture at `p`.
    auto in_window(const ntr::Rect& p, int extra) {
        const uint32_t cam = ph::freecam::active_camera([this](uint32_t a) { return rt_->peek32(a); }, ph::freecam::camera_table(s_.europe));
        return [this, p, extra, cam](float x, float y, float z, float& sx, float& sy) {
            if (!ph::prompt::project([this](uint32_t a) { return rt_->peek32(a); }, cam, x, y, z, sx, sy)) return false;
            return sx = p.x + (sx + float(extra)) * p.w / (256.0f + 2.0f * float(extra)), sy = p.y + sy * p.h / 192.0f, true;
        };
    }
    // On a floor of the temple; how its minimap at `map` is to show, of the touch screen's picture `p` (ph_temple_map.hpp).
    static bool temple_floor() { return ph::warp::current_course() == ph::temple::kFloorsCourse; }
    float temple_map_look(const ntr::Rect& map, const ntr::Rect& p, int extra, float unit) {
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const auto q12 = [&](uint32_t a) { return float(int32_t(peek(a))) / 4096.0f; };
        return temple_map_.frame(ph::temple::phantoms(peek), {q12(ph::prompt::kPlayerPos), q12(ph::prompt::kPlayerPos + 4), q12(ph::prompt::kPlayerPos + 8)},
                                 map, p, unit * 0.012f, in_window(p, extra));
    }
    float temple_hints_look(const ntr::Rect& hints, const ntr::Rect& p, int extra) {
        const auto all = ph::temple::phantoms([this](uint32_t a) { return rt_->peek32(a); });
        return ph::temple::covers_phantom(all, hints, 0, in_window(p, extra)) ? ph::temple::kHintsCover : 1.0f;
    }
    ph::temple::MapLook temple_map_;
    ntr::MiniMapFade touch_fade_;          // (the Touch layout's minimap there)
    ph::SandMotion sand_motion_;           // the temple's hourglass: its sand and how it falls, once a game frame
    ph::SandMotion::Look sand_look_;
    bool sand_known_ = false;
    bool timer_touch_ = false;             // (the touch screen's timer, in the temple: its sprites are read)
    ntr::CornerItem corner_item_;    // the equipped item, on foot: the field's key hints are kept clear of it
    bool single_hints_ = false;      // the field's key hints are shown (with the HUD, no message)
    ntr::SingleBoards boards_;       // the menu board and the file select (single_draw.hpp)
    ntr::FishView fish_view_;        // fishing in Single: the catch (single_screen.hpp)
    bool range_cam_ = false;         // the Shooting Range drawn as one picture
    // A selector's highlight, the same for all of them and in every layout (focus_ring.hpp). `place`: the thing chosen,
    // `screen`: the touch screen, as shown.
    void draw_choice(const ntr::Rect& place, const ntr::Rect& screen) {
        ntr::focus_ring(place, ring_h_ > 0 ? ring_h_ : screen.h, double(SDL_GetTicks()) / 1000.0, ring_light_,
                        [this](const ntr::Rect& r, float radius, uint32_t argb, float border) { gl_->round_rect(r, radius, argb, border); });
    }
    // The highlight of the selector that is up: a question's answer or a menu bar's button (on `flat`, the 2D picture), or
    // a shop's ware (on `bottom`, the touch screen's picture). False: none is up.
    bool draw_chosen(const ntr::Rect& flat, const ntr::Rect& bottom, int extra, const ntr::HudMove* moves, int count) {
        ntr::ChoiceBox b;
        if ((choice_.active && choice_sel_.highlighted_bubble(b)) || (menu_.active && menu_sel_.highlighted(b))) {
            draw_choice(ntr::choice_place(b, flat, extra, moves, count), flat);
            return true;
        }
        if (!shop_.active || !shop_sel_.highlighted(b)) return false;
        const bool button = shop_sel_.highlighted_flat();  // (a 2D button: goes with the wide HUD's moves)
        draw_choice(ntr::choice_place(b, bottom, extra, button ? moves : nullptr, button ? count : 0), bottom);
        return true;
    }
    float ring_h_ = 0;  // (the window's height in Single, else 0)
    float ring_light_ = 1;  // (the touch screen's own fade: 1 lit, 0 dark)
    ntr::SingleOneCamera one_cam_;   // two-screen 3D as one picture (single_draw.hpp, ntr/seam_camera.h)
    int gauge_in_ = 0;                // fishing's gauge this far in, clear of the phone's buttons (DS pixels)
    bool fishing_wide_ = false;       // (boss_cam_extra_ is fishing's: the two screens joined)
    bool union_off_ = false;          // its halves were not one camera: the two halves for now (ntr::UnionLatch)
    ntr::UnionLatch union_latch_;
    // (PT_SEAM, a test's framing: not fitted)
    static bool seam_set_by_test() {
        static const bool set = std::getenv("PT_SEAM") != nullptr;
        return set;
    }
    ntr::TextLift map_lift_;         // the minimap held up over a text box
    ntr::MiniMapFade mini_fade_;      // Single: how strongly its minimap shows
    ntr::MiniMapFade hint_fade_;     // ... and its key hints
    bool single_at_sea_ = false;
    ntr::EyeScene eye_scene_;         // Single: Crayk's lair
    bool single_far_ = false;         // ... the opening or the title, one camera from further off, or Crayk's lair
    bool one_cam_up_ = false;         // two-screen 3D is one picture, whatever the layout
    bool single_seam_ = false;        // the Single layout's one camera is up
    ntr::TitleEase title_ease_{ntr::SeamView{1.35f, 0.0f, 1}, ntr::SeamView{2.0f, 1.0f, 1}};  // the opening's view to the title's
    ntr::SeamFit seam_fit_;           // ...its framing, fitted to the scene
    ntr::SceneWidth scene_width_;     // Single: the width its scene is drawn at
    bool narrow_scene_ = false;       // (4:3 with Widescreen on: ph_minigames.hpp's kCourseDream)
    bool single_width_ = false;       // (boss_cam_extra_ is Single's, 0 too)
    int boss_cam_extra_ = 0;         // (exact wide_extra requested for OneCamera's or fishing's window aspect ratio)
    int one_cam_why_ = 0;             // (the one camera's log: what it was last decided from)
    uint64_t one_cam_logged_ = 0;     // (... and when it last said so)
    // The shop monitor (single_draw.hpp): what the shop shows, its message box cut out of the top screen.
    ntr::ShopState shop_state_;
    bool shop_page_ = false;           // the Single layout's shop page is shown
    ntr::Recently shop_seen_, shop_box_seen_;
    ntr::WareOrder shop_order_;        // the list's order (shop_select.hpp)
    ntr::ShopPictures shop_pictures_;  // where each ware is in the kept picture of the counter (shop_select.hpp)
    ntr::Recently in_shop_;            // a shop's wares seen lately, whatever the layout
    ntr::LayerJob shop_text_[2];
    ntr::MessageBoxFinder shop_finder_;
    std::vector<uint32_t> shop_box_;
    int shop_box_w_ = 0, shop_box_h_ = 0;
    bool shop_box_new_ = false, shop_box_drawn_ = false;
    bool single_message_ = false;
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
    std::vector<uint8_t> br_start_, br_start_text_;  // Boss Rush's start point (kBossRushSlot), and the HD text with it
    std::string test_name_;  // the developer test state loading (kTestSlot)
    bool test_is_dev_ = false;  // ...is a dev state (from dev_states/: it is announced as one)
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
    // The DS clock setting into the game's own time, which it keeps itself once started (ph_clock.hpp).
    void set_game_clock() {
        const std::time_t now = std::time(nullptr);
        const std::tm* local = std::localtime(&now);
        if (!local) return;
        const std::tm t = ntr::ds_clock::wanted(clock_chosen_, clock_days_, *local);
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const bool other_day = !ph::clock::same_day(t, peek);
        if (!ph::clock::set(t, peek, [this](uint32_t a, uint32_t v) { rt_->poke32(a, v); })) return;
        ph::clock_moved(clock_moved_);
        if (other_day && clock_moved_) ph::clock_new_day();  // (the game itself looks at the day only as a file starts)
    }
    void choose_clock(int hour, int days) {
        clock_chosen_ = hour, clock_days_ = hour < 0 ? 0 : days, clock_moved_ |= clock_days_ > 0;
        rt_->set_clock(clock_chosen_, clock_days_);
        set_game_clock();
    }
    int save_next_ = 0;             // a slot the player asked for while an autosave was under way
    std::atomic<bool> autosave_writing_{false};
    std::thread autosave_writer_;
    int save_slot_ = 0, load_slot_ = 0;  // a save or load under way
    bool continue_ = false, resume_ = false;  // (set_resume)
    int start_slot_ = 0;                     // (set_start_slot)
    std::vector<uint8_t> load_hd_text_;  // the HD text saved beside the state being loaded (ph_text.hpp)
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
    ph::Stick stick_;
    ntr::TouchTurns turns_;
    ph::actions::Layout play_;    // Button actions (ph_actions.hpp)
    ntr::VehicleRaw vraw_;  // the vehicle controls' input this frame (on_frame)
    ntr::TouchSeq seq_;  // the vehicle controls' taps and drags, first in the touch chain (on_frame)
    // The adventure menu (ph_adventure.hpp): its state, what it shows, the atlas taken by the presenter; the buttons
    // held when it closed (kept from the game until let go) and a touch begun on the bar's Collection (the same).
    ph::adventure::Menu adv_;
    ph::adventure::Inventory adv_inv_;
    ph::adventure::Scene adv_scene_;
    ph::travel::FrogTravel travel_{[this](uint32_t a) { return rt_->peek32(a); }};  // fast travel, by the Cyclone Slate
    ph::adventure::Tab adv_last_tab_ = ph::adventure::Tab::Items;
    bool was_travelling_ = false;  // (a trip was under way last frame)
    bool adv_uploaded_ = false, adv_from_bar_ = false, adv_touch_eaten_ = false, adv_last_touch_ = false;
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
    bool wheel_free_ = false;               // it can open now
    bool wheel_button_ = false;             // a tap on the game's Items button opens it (the Adventure menu is on)
    bool wheel_last_key_ = false, wheel_last_touch_ = false;
    int wheel_touch_x_ = 0, wheel_touch_y_ = 0;
    std::string wheel_shot_;                // (a scripted run's picture)
    const ScriptStep* load_to_ = nullptr;  // (a script's loadto, not done yet)
    uint32_t load_to_seen_ = 0;
    std::string window_shot_;               // (the same, of the window: wshot)
    ntr::opening_video::Recorder recorder_;  // --record-opening
    bool record_now_ = false;
    ntr::HoldBack adv_hold_;
    uint32_t adv_last_held_ = 0;
    bool last_pad_up_ = false, last_adv_key_ = false;
    std::string adv_shot_;  // (a scripted run: the window's picture to write, with the menu)
    ntr::VehicleInput vehicle_;     // ...blended into one intent a frame
    ph::rub::Rub rub_;              // the RUB! prompt's rubbing, on A / B (ph_rub.hpp)
    ph::sphere::AutoDraw sphere_;   // the Phantom Sphere's drawing (ph_sphere.hpp), its button last frame
    bool sphere_last_key_ = false, item_ready_ = false;  // ... and an item was held ready then (LT is its)
    ph::sphere::LtPress sphere_lt_;                      // ... LT as that button
    ntr::TouchPoint rub_touch_;
    bool rub_prompt_ = false;
    bool script_cam_ = false;  // a script's camera step turned the free camera on (a test starts from the defaults)
    float cam_yaw_was_ = 0, cam_height_was_ = 0;  // the free camera in the frame before
    ntr::WheelCycle script_wheel_;
    int script_wheel_mode_ = -1;
    uint32_t rub_keys_ = 0;         // A and B as held last frame
    ph::boat::Boat boat_;           // the ship's controls (ph_boat.hpp)
    ph::sailing::Helm helm_;        // free sailing (ph_sailing.hpp)
    ph::sailing::Reverse reverse_;  // backing up
    bool backed_ = false;           // it has, and has not sailed since
    ph::sailing::Launch launch_;
    ph::seachart::Water water_[4];  // each sea's open water (ph_sea_chart.hpp), made when first asked for
    ph::seachart::Click chart_click_;
    std::vector<ph::sailing::Point> way_;  // the autopilot's route, for when the ship has set off
    static constexpr uint32_t kSeaCamera = 8;   // the camera's controller at sea (ph_freecam.hpp +0x160)
    static constexpr int kFreeResume = 900;
    int free_map_ = -1;     // the sea the ship is on
    int free_resume_ = 0;   // frames left to sail on after changing seas
    bool free_rt_ = false;  // RT was down (the chart: set off)
    bool free_auto_ = false;  // the autopilot's route is under way
    bool launch_was_ = false, helm_logged_ = false;  // as the log last had them (free_sail)
    ph::boat::ShotAgain again_;     // a shot the game did not take
    ntr::CannonAim cannon_aim_;     // decoupled cannon crosshair (cannon_aim.hpp)
    bool cannon_shown_ = false, cannon_on_target_ = false;
    std::vector<ntr::CannonTarget> cannon_targets_;  // (Cannon aim assist: this frame's)
    float cannon_x_ = 128.0f, cannon_y_ = 80.0f;
    ph::assist::SailBoost sail_;    // the Sailing speed setting (ph_assist.hpp)
    ph::assist::HurtRumble hurt_;   // the Rumble setting: Link hurt
    ph::mapobj::Library maplib_;    // the map files' objects (set_map_library)
    ph::mapobj::Typer types_;       // ... matched to the objects in play
    ph::prompt::Chooser chooser_;   // the Action prompt's target (ph_prompt.hpp)
    bool link_seen_ = false;        // where Link is on the touch screen this frame (USA, on foot)
    float link_at_[2] = {0, 0};
    ph::lock::LockOn lock_;         // Lock-on (ph_lock.hpp)
    bool lock_lt_ = false, lock_lt_was_ = false;  // LT is held for it; ... is down
    ph::prompt::Shown prompt_;      // ... shown this frame
    ntr::prompt::Bubble prompt_bubble_;
    bool ship_hints_ = false, ship_lever_ = false, ship_left_ = false;  // the ship's controls are up, for their buttons' names
    ph::boat::Bottom ship_bottom_ = ph::boat::Bottom::Bar;
    int draw_panel_ = 0;            // a page drawn on is up, its guide shown: 1, 2 with a way back; 3 to 5 a Phantom Sphere, 6 the torch map, 7 the first sea chart
    ph::assist::MapInTalk map_talk_;           // the map opened in a conversation: B or A closes it
    ph::assist::WallPicture wall_picture_;       // a picture on a wall, up close
    ph::assist::WallPicture::Out picture_out_;
    bool last_picture_touch_ = false;
    ph::assist::MapInTalk::Out map_talk_out_;  // ... this frame
    void pulse(const ph::assist::Pulse& p) {  // (for the main loop's controllers)
        s_.rumble.store(uint64_t(p.lo) | uint64_t(p.hi) << 16 | uint64_t(p.ms) << 32);
    }
    ph::chart_rub::AutoRub chart_rub_;  // the first sea chart rubbed for the player (ph_chart_rub.hpp)
    bool chart_rub_on_ = false, chart_hand_was_ = false, script_stylus_ = false;
    ntr::MapTapRunner torch_run_;   // Astrid's torch map marked for the player (ph_torch_map.hpp)
    bool torch_map_on_ = false, torch_map_was_ = false;  // ...it takes taps now; last frame, for the pointer
    int torch_taken_ = 0;
    uint32_t torch_rest_ = 0;  // ...A and B, kept from the game while it is marked
    ph::crest::AutoLid crest_;      // the crest door's lid (ph_crest.hpp)
    bool on_boat_ = false;          // the ship's controls ran last frame
    bool boat_going_ = false;       // ...the lever as last read (for the debug log)
    uint32_t last_vb_ = 0;     // the ship's buttons last frame (the debug log: one line a Fire press)
    bool sea_a_held_ = false;  // A held last frame (at sea A fires at the sight on going down)
    ph::boat::Crane crane_;         // the salvage arm's lever, on the sticks and the keys
    int crane_back_ = 0;            // (B there: frames left of the tap on the game's Back button)
    bool salvage_on_ = false;
    ph::minigames::Fishing fishing_;  // fishing's strokes, on the stick and A
    bool fishing_on_ = false;
    bool wheel_on_ = false, wheel_turning_ = false;  // (the debug log)
    int look_miss_ = 0;
    bool sea_objs_ = false;         // (the touch screen's sprites read at sea last frame: the deck told by them)
    static constexpr int kDeckHold = 45;  // (frames the deck is kept after the ship's own touches: its buttons slide back)
    int deck_hold_ = 0;
    int last_boat_mode_ = 0;        // (debug: the ship's mode changes logged)             // frames the right stick asked for the view in vain (debug)
    bool boat_answers_ = false;     // a conversation's answers were up last frame (the ship's buttons give way)
    ph::actions::Pointer pointer_;  // ... and its pointer on the game's screens
    ph::chumap::ChuMap chu_map_;    // ... on the Bombchu's map
    bool chu_asks_ = false;
    // The item-aware aiming (item_aim.hpp): on while an item is held ready, its marks drawn instead of the pointer.
    ntr::ItemAim aim_;
    ntr::OneButton one_;  // Item aiming "One button"
    ntr::ItemButtons one_keys_{ntr::KeyL, ntr::KeyR};  // ... either of them
    bool aim_touched_ = false;  // (its pen was down last frame; how far this touch went to clear a moved HUD piece)
    int aim_shift_x_ = 0, aim_shift_y_ = 0;
    bool chu_one_ = false;  // (the one button's use of it, last frame)
    bool chu_rt_ = false;  // (RT was down last frame: "Bombchu: Drive it")
    ntr::ItemHold hold_;  // (the Item hold setting's Toggle)
    ntr::AimHud aim_hud_;
    // Item aiming "Targets" (item_targets.hpp): what the item in hand can be aimed at, and the one chosen, given to ItemAim.
    ntr::TargetAim targets_;
    bool aim_targeted_ = false;
    std::vector<ph::PhWorldEntity> target_things_;
    ntr::TargetMotion target_motion_;
    bool aim_at_target(ntr::AimCtx& ctx, ntr::AimRaw& raw, bool touching) {
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const ntr::TargetItemKind item = ph::ph_item_to_target_kind(ctx.item);
        ntr::TargetList list;
        ph::prompt::Here link;
        const uint32_t cam = ph::freecam::active_camera(peek, ph::freecam::camera_table(s_.europe));
        ph::prompt::world_entities(peek, types_, cam,
                                   s_.wide_layer.load() != 0 ? s_.wide_extra.load() : 0, target_things_, link,
                                   &target_motion_, ph::ph_item_lead(item), ctx.sight_y < 0 ? ctx.sight_y : 4.0f);
        const char* course = ph::warp::course_name(ph::warp::current_course());
        // (a boss has its own weak points: only the parts ph_targets.cpp knows, the rest is aimed at by the player)
        ph::ph_build_target_list(item, link.x, link.z, lock_.actor(), target_things_.data(), int(target_things_.size()), list,
                                 course && std::strncmp(course, "boss", 4) == 0);
        if (!aim_targeted_) list.only_locked(lock_.actor());  // (what is aimed at already stays)
        list.facing_x = std::sin(link.facing), list.facing_z = std::cos(link.facing);
        list.link_x = link.x, list.link_z = link.z;
        list.ground = [peek, cam, y = link.y + ph::prompt::kThrowLevel](float x, float z, float& sx, float& sy) { return ph::prompt::project(peek, cam, x, y, z, sx, sy); };
        return targets_.step(item, list, touching, aim_.routing(), aim_.pen_down(), aim_tuning(), ctx, raw);
    }
    bool aim_active_ = false;
    std::string aim_debug_;  // (the PH_PAD_DEBUG line last written)
    ntr::AimTuning aim_tuning() const {
        ntr::AimTuning t;
        t.trace_speed = t.reticle_speed = ntr::aim_speed_px(s_.aim_speed.load());
        return t;
    }
    ntr::ChoiceSelect choice_sel_;   // the selector for a conversation's choices (choice_select.hpp)
    ntr::SceneSkip scene_skip_;      // a scene's "Skip", by Start (scene_skip.hpp)
    ntr::SceneChange door_;          // Link goes through a door (scene_change.hpp)
    uint32_t door_asked_ = 0;        // ... the exits asked for so far
    ntr::ChoiceSelect::Out choice_;  // ... this frame
    ntr::ShopSelect shop_sel_;       // the selector for a shop's wares (shop_select.hpp)
    ntr::ShopSelect::Out shop_;      // ... this frame
    bool last_shop_ = false;
    size_t last_choice_boxes_ = 0, last_choice_lines_ = 0, last_choice_answers_ = 0;  // (the debug log's: log_choices)
    ntr::MenuSelect menu_sel_;   // the selector for the touch screen's menu bars (menu_select.hpp, ph_menus.hpp)
    ntr::MenuSelect::Out menu_;  // ... this frame
    // Gongoron on buttons (companion_control.hpp, gongoron_ph.hpp).
    ntr::remaster::CompanionControlController goron_;
    ph::gongoron::GongoronAdapter goron_game_;
    ntr::remaster::CompanionOutput goron_out_;
    ntr::MenuYield menu_yield_;  // the pointer brought by the right stick has the bar meanwhile (menu_select.hpp)
    bool last_menu_wanted_ = false;
    int last_menu_focus_ = -1;
    bool last_menu_touch_ = false;
    const ntr::MenuPanel* last_menu_panel_ = nullptr;
    uint32_t last_menu_hash_ = 0;
    uint64_t last_menu_dump_ = 0;
    // The pause screen's buttons in HD (ph_pause.hpp), over the touch screen (`layer` 1) drawn at `r` (`extra`: its
    // widescreen pixels each side; the buttons are centred in the wide picture), after its HD text.
    int pause_frames_ = 0;  // frames the pause screen has been seen up in a row
    void draw_pause_buttons(int layer, const ntr::Rect& r, int extra) {
        const uint32_t buttons = s_.pause_hd.load();
        if (layer != 1 || !buttons || r.w <= 0.0f || r.h <= 0.0f) return;
        namespace pp = ph::pause;
        const float sx = r.w / (256.0f + 2.0f * float(extra)), sy = r.h / 192.0f, u = std::min(sx, sy);
        for (int i = 0; i < 2; i++) {
            pp::Button b;
            if (!pp::button_of(buttons, i, b)) continue;
            const auto [x, y, w, h] = ntr::unbend_box(r, gl_->screen_bend(), {r.x + float(b.x0 + extra) * sx,
                r.y + float(b.y0) * sy, float(b.x1 - b.x0) * sx, float(b.y1 - b.y0) * sy});
            // (a dark edge a pixel round and three below: the game's own button's outline and shadow stay under it)
            gl_->round_box({x - u, y - u, w + 2 * u, h + 4 * u}, h * 0.16f, pp::kEdge);
            gl_->round_box({x, y, w, h}, h * 0.18f, pp::kRim);
            gl_->round_box({x + 2 * u, y + 2 * u, w - 4 * u, h - 4 * u}, h * 0.14f, pp::kPlate);
            gl_->round_box({x + 3 * u, y + 3 * u, w - 6 * u, (h - 6 * u) * 0.45f}, h * 0.12f, pp::kPlateTop);
            const float cap = h * 0.34f, tw = gl_->label(0, 0, cap, b.word, 0, 0, 0, 0, 1, false);
            const float tx = x + (w - tw) * 0.5f, ty = y + (h - cap) * 0.5f;
            gl_->label(tx + u, ty + u, cap, b.word, pp::kWordDrop);
            gl_->label(tx, ty, cap, b.word, pp::kWord);
        }
    }
    // The debug log (pad-debug.txt): the bar found (or none) each time that changes, and the touch screen's sprites
    // (raw attributes, box, palette, priority, mode) each time they change, at most once a second - to measure bars
    // that ph_menus.hpp does not know yet, and to check the ones it does.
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
    // A cutscene (the controller's pointer stays away; zeldaret/ph): the event bit, CutsceneHandler::mFlags1 bit 0
    // (gAdventureFlags +0x40; the game's AdventureFlags::func_ov00_02097738). Its messages and choices are the choice
    // selector's (choice_select.hpp: A turns a page, Up / Down and A pick an answer). Data only: the same on a patched
    // ROM.
    bool in_cutscene() const {
        const uint32_t handler = cutscene_handler();
        return handler && (rt_->peek32(handler) & 1);
    }
    uint32_t cutscene_handler() const {  // 0: none (not in the game yet: the title, the file select)
        const auto ram = [](uint32_t a) { return a >= 0x02000000 && a < 0x02400000; };
        const uint32_t adv = rt_->peek32(0x027E0F74);  // gAdventureFlags
        if (!ram(adv)) return 0;
        const uint32_t handler = rt_->peek32(adv + 0x40);  // mCutsceneHandler
        return ram(handler) ? handler : 0;
    }
    // Tetra's call for help (ph_minigames.hpp, kDream...).
    bool in_dream() const {
        if (!in_cutscene() || ph::warp::current_course() != ph::minigames::kCourseDream ||
            ph::warp::current_map() != ph::minigames::kMapDream)
            return false;
        const uint32_t handler = cutscene_handler(), scene = rt_->peek32(handler + 0xEC);
        return rt_->peek32(handler + 0x24) >> 16 == ph::minigames::kSceneDream &&
               (scene == ph::minigames::kDreamNewGame || scene == ph::minigames::kDreamLoaded);
    }
    bool last_blow_ = false;        // (the debug log's blow on / off)
    bool last_shout_ = false;
    // No HUD for half a second, and not because Link walks by a held touch: a cutscene, to the minimap.
    bool hud_missing(const ntr::Frame& frame) const { return frame.hud_absent >= 30 && map_walk_frames_ == 0; }
    int map_touch_frames_ = 0;    // frames a touch has been held while Link can walk
    int map_walk_frames_ = 0;     // frames left in which a missing HUD is no cutscene
    bool last_cutscene_ = false;  // (the debug log's cutscene on / off: in_cutscene)
    bool item_out_was_ = false;   // an item was out the frame before (Single's big map closes as it comes out)
    bool last_dialogue_ = false;  // (the debug log's conversation on / off)
    ph::assist::TalkPage talk_page_;  // the shipyard's or the Treasure Teller's page in a talk (ph_assist.hpp)
    bool talk_screen_ = false;        // ...or a shop: the touch screen they share
    uint32_t last_touch_mode_ = 0;  // (the debug log's touch screen: the game's own number for what it shows)
    bool last_link_free_ = false;
    bool item_was_ = false;       // (an item held ready last frame: the pointer goes on Link as it comes out)
    static constexpr int kSceneSettle = 20;  // frames Link is held with no scene before the pointer comes up by itself
    int scene_quiet_ = 0;                    // ... so far
    int slip_frames_ = 0;                    // frames the postman's slip has been up (ph_assist.hpp, letter_slip)
    ph::assist::DrawSpot draw_spot_was_ = ph::assist::DrawSpot::None;  // the number sign or a symbol door, last frame
    ph::pause::GameOver game_over_;          // Game Over is up: its buttons and questions are the pointer's
    bool scene_wait_ = false;                // a scene ended: the pointer waits for the D-pad or the stick
    ntr::InputMode last_input_mode_ = ntr::InputMode::Unmapped;
    // The shop's wares and buttons to choose from (ph_pad_hooks.hpp's shop_wares), for the shop selector: only while
    // the shopkeeper waits for the player (its state 2), and no pointer up (the right stick brought it: its A is its
    // own, as in a conversation). The wares and the Quit button; once one is held up to look at, its Buy and Quit
    // buttons. Each box is where the game takes a touch on it (its own checks): a ware on the 3D picture, a button on
    // the 2D one, which the wide HUD's moves move.
    std::vector<ntr::ShopWare> shop_wares(uint64_t f) {
        std::vector<ntr::ShopWare> out;
        std::vector<ph::padhooks::ShopWareSpot> spots;
        int seller = -1;
        if (pointer_.shown() || !ph::padhooks::shop_wares(spots, seller)) return out;
        bool raised = false;
        for (const auto& w : spots) raised |= w.raised;
        if (ph::padhooks::debug() && (seller != last_seller_ || raised != last_raised_))
            std::fprintf(stderr, "pad: shop: %u wares, seller state %d%s (frame %llu)\n", unsigned(spots.size()), seller,
                         raised ? ", one held up" : "", (unsigned long long)f);
        last_seller_ = seller, last_raised_ = raised;
        // A purchase turned down (ph_shop.hpp): only the button at the bottom middle goes on, so it is the one thing
        // offered, whatever the shopkeeper's own state.
        const auto peek = [this](uint32_t a) { return rt_->peek32(a); };
        const bool refused =
            !raised && ph::shop::refused(rt_->peek32(ph::shop::manager_address(s_.europe)), peek);
        if (refused) {
            std::vector<ph::shop::Button> buttons;
            std::vector<const ph::padhooks::ShopWareSpot*> from;
            for (const auto& w : spots)
                if (w.button) buttons.push_back({w.x0, w.y0, w.x1, w.y1}), from.push_back(&w);
            const int b = ph::shop::continue_button(buttons);
            if (refused != last_refused_ && ph::padhooks::debug())
                std::fprintf(stderr, "pad: shop: a purchase turned down, %s (frame %llu)\n",
                             b >= 0 ? "A taps the button below" : "no button found", (unsigned long long)f);
            last_refused_ = refused;
            if (b >= 0) {
                const auto& w = *from[size_t(b)];
                ntr::ShopWare s;
                s.box = {float(w.x0), float(w.y0), float(w.x1), float(w.y1)};
                s.tap_x = (w.x0 + w.x1 - 1) / 2, s.tap_y = (w.y0 + w.y1 - 1) / 2, s.id = w.actor, s.flat = true;
                out.push_back(s);
            }
            return out;
        }
        last_refused_ = false;
        if (seller != 2) return out;
        for (const auto& w : spots) {
            if (w.raised || (raised && !w.button) || w.x1 <= w.x0) continue;
            ntr::ShopWare s;
            s.box = {float(w.x0), float(w.y0), float(w.x1), float(w.y1)};
            s.tap_x = (w.x0 + w.x1 - 1) / 2, s.tap_y = (w.y0 + w.y1 - 1) / 2, s.id = w.actor, s.flat = w.button;
            out.push_back(s);
        }
        return out;
    }
    int last_seller_ = -1;
    bool last_raised_ = false;
    bool last_refused_ = false;

    // The debug log (pad-debug.txt): the touch screen's text boxes while a message box is open and the answers found
    // among them, each time either changes - to check find_choices against the game's choices.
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
    // The trophy icons (trophy_icons.hpp), read on a thread of their own, for the menu and the unlock banner: the
    // presenter's picture slot (the menu's MenuArt::kArtTrophyIcons), and each trophy's cell in it by number.
    static constexpr int kTrophyIconsSlot = 7;
    int trophy_icons_gen_ = -1;  // the read done for this g_trophy_icons_gen (-1: none yet)
    ntr::Background<ntr::TrophyIcons> icons_read_;
    int toast_icon_cols_ = 0, toast_icon_rows_ = 0;
    std::vector<int> toast_icon_cell_;
#ifndef __ANDROID__
    bool menu_art_ready_ = false;  // the menu's pictures given to gl_
    ntr::MenuArt menu_art_;
    static_assert(kTrophyIconsSlot == ntr::MenuArt::kArtTrophyIcons, "the menu and the banner share one picture");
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
    // The action prompt's map objects (ph_mapobj.hpp): each course's map files' object lists, read from the ROM once
    // (only their types and tiles are kept).
    if (!a->rom.empty()) {
        try {
            const ntr::Rom r = ntr::Rom::from_bytes(a->rom);
            std::vector<std::string> paths;
            for (const ntr::NitroFile& nf : r.files()) paths.push_back(nf.path);
            a->host->set_map_library(ph::mapobj::build_library(paths, [&r](size_t i) {
                return r.fat_file(r.files()[i].id);
            }));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "action prompt: the ROM's map files could not be read (%s)\n", e.what());
        }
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
              ntr::kPadLeft == SDL_GAMEPAD_BUTTON_DPAD_LEFT && ntr::kPadRight == SDL_GAMEPAD_BUTTON_DPAD_RIGHT &&
              ntr::sdl_of_pad(ntr::kPadPaddle1) == SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1 &&
              ntr::sdl_of_pad(ntr::kPadPaddle4) == SDL_GAMEPAD_BUTTON_LEFT_PADDLE2 &&
              ntr::ButtonMap{}.blow_key == SDL_SCANCODE_M && ntr::ButtonMap{}.lid_key == SDL_SCANCODE_C);
static_assert(SDL_SCANCODE_X == 27 && SDL_SCANCODE_Z == 29 && SDL_SCANCODE_RSHIFT == 229 && SDL_SCANCODE_BACKSPACE == 42);

static ntr::MouseKeyState g_mouse_keys;

inline bool key_or_mouse_down(const bool* k, int sc) {
    if (ntr::is_mouse_key(sc)) return g_mouse_keys.is_down(sc);
    return sc > 0 && sc < SDL_SCANCODE_COUNT && k[sc];
}

// `boat`: on the ship, its own keys (vehicle_binds.hpp) are not the DS buttons.
uint32_t keyboard_buttons(const ntr::ButtonMap& m, const ntr::VehicleBinds* boat = nullptr) {
    const bool* k = SDL_GetKeyboardState(nullptr);
    const auto down = [&](int sc) {
        return key_or_mouse_down(k, sc) && !(boat && ntr::vehicle_key_bits(*boat, ntr::VehicleSet::Boat, sc));
    };
    uint32_t b = 0;
    for (int i = 0; i < ntr::kDsButtons; i++)
        if (down(m.key[size_t(i)])) b |= ntr::ds_bit(i);
    if (down(m.select_key2)) b |= ntr::KeySelect;
    return b;
}

// The "Button names in text" setting (ph_dialogue.hpp): which controls the game's text names, and each token's name.
// Touch without Button actions (the stylus's text is right); a controller's buttons when one is in use (the first
// connected; on a phone without one, its on-screen DS buttons); else the keyboard's keys.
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
            if (e.button.which != SDL_TOUCH_MOUSEID) last.mouse();
            break;
        case SDL_EVENT_FINGER_DOWN: last.finger(); break;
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

// `stick`: the left stick is the analog stick (ph_stick.hpp), not the D-pad. `boat`: on the ship, its own buttons
// (vehicle_binds.hpp) are not the DS buttons.
uint32_t gamepad_buttons(SDL_Gamepad* pad, bool stick, const ntr::ButtonMap& m, const ntr::VehicleBinds* boat = nullptr) {
    if (!pad) return 0;
    uint32_t b = 0;
    for (int i = 0; i < ntr::kPadCount; i++)  // (LT and RT among them)
        if (ntr::pad_down(pad, i) && !(boat && ntr::vehicle_pad_bits(*boat, ntr::VehicleSet::Boat, i)))
            b |= pad_button_bit(m, i);
    return stick ? b : b | stick_dirs(pad);
}

void error_box(const std::string& text, SDL_Window* window = nullptr) {
    std::fprintf(stderr, "%s\n", text.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kTitle, text.c_str(), window);
}

#ifndef __ANDROID__
// The renderer chosen, in short, for a bug report ("GPU 4x").
std::string renderer_text(const Settings& s) {
    const char* const renderers[] = {"Software", "GPU", "Compute"};
    return std::string(renderers[!s.gpu ? 0 : s.compute ? 2 : 1]) + " " + std::to_string(s.gpu ? s.scale : 1) + "x";
}
#endif

#ifdef PH_PC_SETUP
// ---- first-run setup (PC): the player's ROM → ph_game.dll in the data folder, built here (game_builder.cpp) ----

// The system's open-file dialog; "" when cancelled.
fs::path pick_rom_file() {
#ifdef _WIN32
    std::string error;
    const std::string picked = ntr::win_pick_rom(error);
    if (!error.empty()) error_box(error);
    return picked.empty() ? fs::path() : fs::u8path(picked);
#else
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
#endif
}

// The ROM kept in the data folder after setup: rom/azee.nds (USA) or rom/azep.nds (Europe); "" when none.
fs::path kept_rom(const fs::path& data_dir) {
    std::error_code ec;
    for (const char* name : {"azee.nds", "azep.nds"})
        if (fs::exists(data_dir / "rom" / name, ec)) return data_dir / "rom" / name;
    return {};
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
bool first_run_setup(const fs::path& data_dir, fs::path& rom_path, const fs::path& module) {
    std::error_code ec;
    for (;;) {
        if (!rom_path.empty() && fs::exists(rom_path, ec)) {
            const std::vector<uint8_t> rom = read_file(rom_path);
            const ntr::KnownRom* known = ntr::find_known_rom(ntr::sha1(rom));
            if (known && known->supported && ph::select_release(known->game_code)) {
                std::string lower_code = known->game_code;
                for (char& ch : lower_code)
                    if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
                const fs::path kept = data_dir / "rom" / (lower_code + ".nds");
                if (rom_path != kept) {
                    fs::create_directories(kept.parent_path(), ec);
                    // (the ROM it replaces: kept in rom\previous\, so states made with it can be migrated)
                    const std::string new_sha1 = ntr::to_hex(ntr::sha1(rom));
                    if (const fs::path old = kept_rom(data_dir); !old.empty()) keep_previous_rom(data_dir, old, new_sha1);
                    for (const char* name : {"azee.nds", "azep.nds"})  // (one kept ROM: a new region replaces the old)
                        fs::remove(data_dir / "rom" / name, ec);
                    std::ofstream(kept, std::ios::binary).write(reinterpret_cast<const char*>(rom.data()),
                                                                std::streamsize(rom.size()));
                    rom_path = kept;
                }
                break;
            }
            error_box(rom_path.string() + " is not a supported Phantom Hourglass dump (USA or Europe, clean or "
                      "patched).\nSHA-1 " + ntr::to_hex(ntr::sha1(rom)));
        }
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Select ROM..."},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"}};
        const SDL_MessageBoxData box = {SDL_MESSAGEBOX_INFORMATION, nullptr, kTitle,
            "Welcome! Select your own Phantom Hourglass dump: USA or Europe, the clean ROM or the D-pad / button "
            "controls patch.\n\nThe game is then built on this PC from it, once (about a minute). Nothing is downloaded.",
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
#ifdef PH_PC_CLANG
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

// Whether `path` is a Phantom Hourglass dump this program can build; else `why` says what it is.
bool supported_rom(const fs::path& path, std::string& why) {
    const std::vector<uint8_t> rom = read_file(path);
    if (rom.empty()) return why = "Cannot read " + path.string(), false;
    const ntr::KnownRom* known = ntr::find_known_rom(ntr::sha1(rom));
    if (known && known->supported && ph::select_release(known->game_code)) return true;
    why = path.string() + " is not a supported Phantom Hourglass dump (USA or Europe, clean or patched).\nSHA-1 " +
          ntr::to_hex(ntr::sha1(rom));
    return false;
}

// "Report a bug" in the launcher (before the game starts): the ROM kept, if there is one, and the settings.
void launcher_bug_report(const fs::path& data_dir, const fs::path& rom, const Settings& s) {
    ntr::BugReportInfo info{data_dir, "none", "(no ROM yet)", "-", renderer_text(s)};
    if (!rom.empty()) {
        const std::vector<uint8_t> bytes = read_file(rom);
        const ntr::Sha1Digest digest = ntr::sha1(bytes);
        const ntr::KnownRom* k = ntr::find_known_rom(digest);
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
        const std::string none = "There are no save states here made with another ROM of Phantom Hourglass.";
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
            " save state(s) here were made with another ROM of Phantom Hourglass (a patched or clean dump), so they "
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
        info_box("Select the ROM " + slot_name + " was made with (for example your D-pad patched dump). A copy is kept for next time.");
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
// when the player builds again here; game/ph_game.id is written after each build (removed when one fails, so the
// next start builds again). Saves, save states and settings stay.
int run_launcher(const fs::path& data_dir, fs::path& rom_path, const fs::path& module, const fs::path& id_path,
                 const std::string& exe_id, Migration& migration) {
    const fs::path settings_path = data_dir / "settings.ini";
    Settings s = load_settings(settings_path);
    bool stored = true;  // (a change that could not be written is tried once more on the way out: the game reads the file)
    ntr::launcher::Window win(kTitle, ph::kHdFontData, ph::kHdFontSize);
    if (!win.ok()) return 1;  // (no window for it: straight into the game, as before)
    ntr::launcher::RomArt rom_art;  // the game's paintings and logo, from the ROM: another painting each time it opens
    const int art_turn = ntr::launcher::art_turn("ph", rom_path.empty() ? kept_rom(data_dir) : rom_path, data_dir);
    const auto build = [&](fs::path rom) {
        std::error_code ec;
        rom_art.stop();  // (it may be reading the ROM)
        win.hide();
        if (first_run_setup(data_dir, rom, module)) {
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
        v.app_name = "Phantom Hourglass Recomp";
        v.short_name = "PH";
        v.series = "THE LEGEND OF ZELDA";
        v.title = "Phantom Hourglass";
#ifdef PH_BUILD_LABEL
        v.version = PH_BUILD_LABEL;
#endif
        v.art = 0;  // (the sea)
        v.accent = 0xF5A524;
        const fs::path rom = rom_path.empty() ? kept_rom(data_dir) : rom_path;
        const std::string name = u8_string(rom.filename());
        if (!rom.empty()) {
            v.rom_line = name + (name == "azep.nds" ? " (Europe), " : name == "azee.nds" ? " (USA), " : ", ") +
                         mib(fs::file_size(rom, ec));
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
             {"Original", "Red", "Blue"},
             s.gpu ? ntr::clamp_link_clothes(s.link_clothes, false) : 0,
             {true, s.gpu, s.gpu}},
            {"Widescreen", {"4:3", "16:10", "16:9", "21:9"}, wide, {true, s.gpu, s.gpu, s.gpu}},
            // 3D frame rate (Phase 0 placeholder: Off or 60..240).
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
        v.has_controls = true;
        v.buttons = s.buttons;
        std::array<ntr::launcher::RomArt::Want, 2> want;
        want[0] = {"ph", rom, data_dir, art_turn, true};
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
                        if (c == 0 || s.gpu) s.link_clothes = ntr::clamp_link_clothes(c, false);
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
            case ntr::launcher::Action::ControlsChanged:
                s.buttons = v.buttons;
                stored = save_settings(settings_path, s);
                break;
            default: break;
        }
    }
}
#endif

}  // namespace

int main(int argc, char** argv) {
    // ---- arguments ----
    fs::path rom_path, save_path, data_dir, script_path, module_path = ntr::default_module_path();
    uint64_t exit_after = 0;
    std::string record_opening, record_key;
    int pad_mode_arg = -1;  // --pad-mode
    int virtual_stylus_arg = -1;  // --virtual-stylus
    bool adventure_arg = false;  // --adventure-menu: the Adventure menu setting on (a scripted run's too)
    bool hourglass_arg = false;  // --auto-hourglass: Auto hourglass on (a scripted run's too)
    bool lock_on_arg = false;    // --lock-on: Lock-on on, likewise
    bool dev_arg = false;
    fs::path load_state_arg;
    std::string warp_arg;          // --warp COURSE
    bool goron_direct_arg = false;  // --goron-direct: Gongoron on buttons, for this run (a scripted test starts with it off)
    int warp_map_arg = 0, warp_entrance_arg = 0;
    bool join_screens_arg = false;
    bool fullscreen_arg = false, unpaced = false;
    int stretch_arg = -1;
    bool read_only_save = false, continue_arg = false, wide_arg = false, wide21_arg = false, wide1610_arg = false;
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
        else if (a == "--goron-direct") goron_direct_arg = true;
        else if (a == "--dev") dev_arg = true;
        else if (a == "--load-state" && has) load_state_arg = argv[++i];
        else if (a == "--warp" && has) {
            warp_arg = argv[++i];
            const auto number = [&](int& out) {  // (the optional map, then entrance: plain numbers)
                if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9') out = std::atoi(argv[++i]);
            };
            number(warp_map_arg);
            number(warp_entrance_arg);
        }
        else if (a == "--read-only-save") read_only_save = true;
        else if (a == "--record-opening" && has)  // (the launcher's video of the opening, in a hidden window: opening_video.hpp)
            record_opening = argv[++i], exit_after = ntr::opening_video::kRangePH.last + 2;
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
        else if (a == "--adventure-menu") adventure_arg = true;
        else if (a == "--auto-hourglass") hourglass_arg = true;
        else if (a == "--lock-on") lock_on_arg = true;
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
        else if (a == "--fixes" && has) fixes_arg = std::atoi(argv[++i]);
        else if (a == "--language" && has) {
            language_arg = parse_language(argv[++i]);
            if (language_arg < kLangAuto) {
                std::fprintf(stderr, "unknown language %s (expected auto, en, fr, es, ja, de or it)\n", argv[i]);
                return 2;
            }
        }
        else if (a == "--hd-text") hd_text_arg = true;
        else if (a == "--showcase") {}  // (the Showcase panel is gone: a launcher from before still passes it)
        else if (a == "--join-screens") join_screens_arg = true;
        else if (a == "--setup") setup_arg = true;
        else if (a == "--no-launcher") no_launcher_arg = true;  // (PC: build the game again from the kept ROM, or a new one)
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
        } else if (char* pref = SDL_GetPrefPath("PH-Recomp", PH_DATA_NAME)) {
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
    // A shell APK (built with -PphShell) carries no game: the game is built on the phone from the player's ROM into
    // game/libph_game.so in the app's files (LauncherActivity + GameBuilder), so a change to the program needs only the
    // small APK reinstalled. A module there is used in either APK.
    // (SDL_GetBasePath is not the files dir on Android: use the internal storage path.)
    if (const char* files = SDL_GetAndroidInternalStoragePath();
        files && module_path == ntr::default_module_path() && fs::exists(fs::path(files) / "game" / "libph_game.so", ec))
        module_path = fs::path(files) / "game" / "libph_game.so";
#endif
#ifdef PH_PC_SETUP
    // No ph_game next to the program (a release download): the game lives in the data folder, built here from the
    // player's ROM on the first start (or with --setup); the ROM is kept there too.
    if (module_path == ntr::default_module_path() && !fs::exists(module_path, ec)) {
        module_path = data_dir / "game" / ntr::default_module_path().filename();  // (ph_game.dll, libph_game.so)
        // (a migration's build of another ROM, left by the last run: Windows keeps the module it loaded until the
        // program ends, so it is removed here, the next time)
        if (!migrate_arg) fs::remove_all(data_dir / "migrate", ec);
        const bool rom_beside = fs::exists(base / "rom" / "azee.nds", ec) || fs::exists(base / "rom" / "azep.nds", ec);
        if (rom_path.empty() && !rom_beside) rom_path = kept_rom(data_dir);
        // The built game belongs to the exe that built it (its runtime, recompiler and hook lists): a new exe (an
        // update) rebuilds it from the kept ROM, without asking. game/ph_game.id holds the builder exe's SHA-1.
        const fs::path id_path = data_dir / "game" / "ph_game.id";
        std::string exe_id;
        if (const std::string exe = ntr::win_exe_path(); !exe.empty())
            if (const std::vector<uint8_t> bytes = read_file(fs::u8path(exe)); !bytes.empty())
                exe_id = ntr::to_hex(ntr::sha1(bytes));
        std::string built_id;
        if (std::ifstream f(id_path); f) std::getline(f, built_id);
        const bool stale = !exe_id.empty() && built_id != exe_id;
        if (setup_arg || stale || !fs::exists(module_path, ec)) {
            if (rom_path.empty() && rom_beside)
                rom_path = fs::exists(base / "rom" / "azee.nds", ec) ? base / "rom" / "azee.nds" : base / "rom" / "azep.nds";
            if (!first_run_setup(data_dir, rom_path, module_path)) return 0;
            if (!exe_id.empty()) std::ofstream(id_path) << exe_id << '\n';
        }
        // The launcher (Change ROM, Rebuild game, settings) before the game; scripted tests and --continue skip it.
        if (!testing && !continue_arg && !no_launcher_arg) {
            const int chosen = run_launcher(data_dir, rom_path, module_path, id_path, exe_id, migration);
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
    if (rom_path.empty()) {
        if (fs::exists(base / "rom" / "azep.nds", ec) && !fs::exists(base / "rom" / "azee.nds", ec))
            rom_path = base / "rom" / "azep.nds";
        else
            rom_path = base / "rom" / "azee.nds";
    }
    const fs::path settings_path = data_dir / "settings.ini";
    ph::temple::set_dir(data_dir);
#ifndef __ANDROID__
    const fs::path ra_key_path = data_dir / "retroachievements-key.txt";  // (Trophies: the icons' download)
    std::string ra_key;
    {
        std::ifstream f(ra_key_path);
        std::getline(f, ra_key);
        g_trophy_key = ntr::trophy_key_valid(ra_key);
    }
#endif

    // ---- the ROM and the recompiled game ----
    std::vector<uint8_t> rom = read_file(rom_path);
    if (rom.empty()) return error_box("Cannot read the game ROM: " + rom_path.string()), 1;
    const ntr::Sha1Digest rom_digest = ntr::sha1(rom);
    const ntr::KnownRom* known = ntr::find_known_rom(rom_digest);
    if (!known || !known->supported || !ph::select_release(known->game_code))
        return error_box(rom_path.string() + " is not a supported Phantom Hourglass dump (USA or Europe, clean or patched)."), 1;
    ph::set_ptbr_glyph_remap(known->region && std::strstr(known->region, "PT-BR") != nullptr);
    if (save_path.empty()) {
        std::string lower_code = known->game_code;
        for (char& ch : lower_code)
            if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
        save_path = data_dir / "saves" / (lower_code + ".sav");
    }
    ntr::GameCode code;
    std::string error, module_rom;  // (module_rom: the module's ROM SHA-1; PH checks the game code, below)
    if (!ntr::load_game_module(module_path, code, module_rom, error)) return error_box(error), 1;
    if (!code.game_code.empty() && code.game_code != known->game_code)
        return error_box("The recompiled game module (" + module_path.string() + ") was built for " + code.game_code +
                         ", not " + known->game_code + ": rebuild it (python scripts/build.py build) with the matching ROM."),
               1;
    std::vector<ScriptStep> script;
    if (!script_path.empty() && !load_script(script_path, script, error)) return error_box(error), 1;

    Settings settings = testing && !test_settings_arg ? Settings{} : load_settings(settings_path);
    // (the Single layout's seam camera, another framing to try in game: PT_SEAM="s,cy,k", single_screen.hpp)
    if (const char* seam = std::getenv("PT_SEAM"); seam && !ntr::parse_seam_view(seam, ntr::seam_view()))
        std::fprintf(stderr, "PT_SEAM=%s: not s,cy,k (s 1-4, cy 0-2, k 0 or 1); left as it was\n", seam);
    if (testing) settings.language = kLangEn;  // scripted tests stay deterministic unless --language overrides it
    if (testing) settings.adventure_menu = false;  // (and their Start is the game's own, unless --adventure-menu)
    if (hourglass_arg) settings.auto_hourglass = true;
    if (lock_on_arg) settings.lock_on = true;
    if (fullscreen_arg) settings.fullscreen = true;
    if (stretch_arg >= 0) settings.stretch = stretch_arg != 0;
    if (wide_arg) settings.wide = true;
    if (goron_direct_arg) settings.goron_direct = true;
    if (pad_mode_arg >= 0) settings.pad_mode = pad_mode_arg;
    if (virtual_stylus_arg >= 0) settings.virtual_stylus = virtual_stylus_arg;
    if (adventure_arg) settings.adventure_menu = true;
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
        settings.link_clothes = ntr::parse_link_clothes(link_clothes_arg, /*allow_purple=*/false);
    if (fixes_arg >= 0 && fixes_arg <= 3) settings.fixes = fixes_arg;
    if (language_arg >= kLangAuto) settings.language = language_arg;
    if (hd_text_arg) settings.hd_text = true;
    if (join_screens_arg) settings.join_screens = true;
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
    // "opengl" = "gpu" (melonDS's OpenGL renderer), the name ST and phoneperf use.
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
    ph::set_hd_text_enabled(settings.hd_text, settings.subtitles);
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
    const bool is_europe = std::strcmp(known->game_code, "AZEP") == 0;
    ph::boat::set_release(known->game_code, known->revision);
    ph::chudrive::set_release(is_europe);
    ph::sailing::set_release(known->game_code);
    // A patched ROM: Button actions take over from the patch's own code where every place it changes has a hook
    // (ph_pad_hooks.hpp, patch_takes_over: the USA D-pad patch). Another patched dump plays Link with its own code:
    // then no Button actions here (the menu says why). For testing them on such a dump anyway, PC and phone:
    // pad-hooks-on-patched.txt in the data folder (or PH_PAD_HOOKS_ON_PATCHED=1).
    std::error_code test_ec;
    const bool force_hooks = std::getenv("PH_PAD_HOOKS_ON_PATCHED") || fs::exists(data_dir / "pad-hooks-on-patched.txt", test_ec);
    const bool rom_patched = std::strstr(known->region, "patch") != nullptr &&
                             !ph::padhooks::patch_takes_over(known->sha1_hex) && !force_hooks;
    if (std::error_code ec; fs::exists(data_dir / "pad-debug.txt", ec)) ph::padhooks::set_debug(true);  // (testing)
    if (std::strstr(known->region, "patch"))
        std::fprintf(stderr, "pad: patched ROM (%s): Button actions %s\n", known->region,
                     rom_patched ? "off (its own controls)" : force_hooks ? "on (testing)" : "on (they take over)");
    Shared shared;
    shared.view = settings;
    shared.europe = is_europe;
    shared.rom_patched = rom_patched;
    // The menu's pictures and the action prompt's bubble, from this ROM (nothing of the game's art is in the program:
    // rom_art.hpp).
    shared.menu_pictures = ntr::menu_pictures(rom, ntr::MenuGame::PhantomHourglass);
    {
        std::string lc_err;
        shared.link_clothes_ok = ntr::global_link_costumes().load_from_rom(rom, /*spirit_tracks=*/false, &lc_err);
        if (!shared.link_clothes_ok && !lc_err.empty())
            std::fprintf(stderr, "ph: Link's clothes unavailable (%s)\n", lc_err.c_str());
        ntr::pad::link_clothes_ok.store(shared.link_clothes_ok);
        ntr::set_link_costume_swap(shared.link_clothes_ok ? &ntr::link_costume_swap_callback : nullptr);
        ntr::set_link_sprites(shared.link_clothes_ok ? ntr::link_costume_sprites() : nullptr);
    }
    shared.adventure_art.build(rom);  // (the same files in both releases)
#ifndef __ANDROID__
    shared.rom_name = std::string(known->region ? known->region : "") + " (" + known->game_code + ")";
#endif
#ifdef __ANDROID__
    ntr::publish_menu_pictures(shared.menu_pictures);  // (the phone's menu: GameMenu.java)
#endif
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
    // Developer: the test state library on the menu (--dev, or dev=1 by hand), and a state to start from.
    bool dev = dev_arg || settings.dev;  // (INFO's Developer tab can turn it on or off)
    ntr::game::dev_tools()->set_on(dev);
    ntr::dev::Adapter& dev_tools = *ntr::game::dev_tools();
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
    [[maybe_unused]] ntr::dev::State dev_pick;  // (the Dev category's choices: test state, dev state, warp destination)
    shared.debug_about = std::string(known->game_code) + " " + known->description + "  build " +
#ifdef PH_BUILD_LABEL
                         PH_BUILD_LABEL;
#else
                         "dev";
#endif  // (the PC menu; Android: --load-state only for now)
    if (!load_state_arg.empty()) {
        const fs::path f = ntr::dev::find_test_state(load_state_arg, data_dir);
        if (f.empty()) return error_box("--load-state: no such state: " + load_state_arg.string()), 2;
        shared.test_state_load = f;  // (taken by the game thread once it runs)
    }
    if (!warp_arg.empty()) {
        const int to = dev_tools.find_warp(warp_arg);
        std::string why;
        if (to < 0) return error_box("--warp: no such course: " + warp_arg + " (0-70 or a name such as isle_main)"), 2;
        if (!dev_tools.warp(to, warp_map_arg, warp_entrance_arg, ntr::dev::WarpMode::Armed, why))
            return error_box("--warp: " + why), 2;
        dev_pick.warp = to, dev_pick.warp_room = warp_map_arg, dev_pick.warp_entrance = warp_entrance_arg;
    }
    shared.join_screens = settings.join_screens;
    shared.achievements.load(data_dir / "saves" / "achievements.txt", read_only_save || testing);
    ph::live_achievements.store(&shared.achievements);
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
    const auto br_cli = ntr::boss_rush_host::parse_cli_args(
        argc, argv, ntr::remaster::boss_rush::BossGame::PhantomHourglass);
    // (developers and test scripts: the dev sandbox; Boss Rush, which plays on a copy of the save: for every player)
    args.keep_rom = dev || !script_path.empty() || br_cli.enabled;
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
    args.options.sound_rules = ph::sound_rules();
    args.options.audio = audio.fit(settings.audio);
    args.options.video = video_for(settings);
    ph::set_wide_extra(args.options.video.wide_extra);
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
    // Sandbox entry/exit routes through the real game-thread restart path (flush_save -> switch SaveSink -> restart).
    // Real PH USA/AZEE guest-memory adapter (Europe stays disabled until verified).
    ph::boss_rush::PhBossStateAdapter ph_boss_state;
    ph_boss_state.set_region_supported(!is_europe);
    shared.boss_rush_adapter.store(&ph_boss_state, std::memory_order_release);
    ntr::boss_rush_host::BossRushHost boss_rush(
        ntr::remaster::boss_rush::BossGame::PhantomHourglass, save_sink, *ntr::game::dev_tools(), data_dir,
        [&](bool suppressed) { shared.achievements.set_suppressed(suppressed); },
        [&](bool enter) -> bool {
            if (!shared.can_restart || shared.restart.load() != 0 || shared.started.load() != 1) return false;
            shared.sandbox_req.store(enter ? 1 : 2);
            return true;
        },
        &ph_boss_state);
    {
        ntr::boss_rush_host::HostHooks br_hooks;
        br_hooks.region_supported = !is_europe;
        br_hooks.region_refusal = "USA ROM only";
        br_hooks.prepare_sandbox_save = [&](fs::path& copy_path_out, std::string& error_out) -> bool {
            std::error_code ec;
            if (!fs::exists(save_path, ec) || !fs::is_regular_file(save_path, ec)) {
                error_out = "player save file not found: " + save_path.string();
                return false;
            }
            const fs::path dev_dir = data_dir / "dev";
            fs::create_directories(dev_dir, ec);
            if (ec) {
                error_out = "cannot create dev directory: " + ec.message();
                return false;
            }
            const fs::path copy_path = dev_dir / "boss_rush_save.sav";
            fs::copy_file(save_path, copy_path, fs::copy_options::overwrite_existing, ec);
            if (ec) {
                error_out = "cannot copy player save: " + ec.message();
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
        br_hooks.is_in_game = [&] { return ph_boss_state.is_in_game_for_course(ph::warp::current_course()); };
        br_hooks.clear_defeated_flag = [&](const std::string& id) {
            return ph_boss_state.clear_boss_defeated_flag(id);
        };
        br_hooks.on_arena_arrive = [&] { ph_boss_state.reapply_health(); };
        br_hooks.keep_start = [&] { shared.br_start_req = 1; };
        br_hooks.back_to_start = [&] { shared.br_start_back = 0, shared.br_start_req = 2; };
        br_hooks.start_is_back = [&] { return shared.br_start_back.load(); };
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
        ms.master_volume = settings.master_volume;
        ms.music_volume = settings.music_volume;
        ms.sfx_volume = settings.sfx_volume;
        ms.beep_volume = settings.beep_volume;
        ms.mute_background = settings.mute_background;
        ms.audio_mode = pt::remaster::audio::audioMode(settings.audio);
        ms.audio_quality = pt::remaster::audio::audioQuality(settings.audio);
        ms.music = int(settings.audio.music);
        ms.sail_speed = settings.sail_speed;
        ms.sea_cam_invert = settings.sea_cam_invert;
        ms.fishing_assist = settings.fishing_assist;
        ms.auto_hourglass = settings.auto_hourglass;
        ms.auto_puzzles = settings.auto_puzzles;
        ms.goron_direct = settings.goron_direct;
        ms.free_sailing = settings.free_sailing;
        ms.sailing_calls = settings.sailing_calls;
        ms.free_cam = settings.free_cam;
        ms.adventure_menu = settings.adventure_menu;
        ms.rumble = settings.rumble;
        ms.action_prompt = settings.action_prompt;
        ms.prompt_style = settings.prompt_style;
        ms.button_text = settings.button_text;
        ms.button_icons = settings.button_icons;
        ms.compute = settings.compute;
        ms.language = settings.language;
        ms.clock = settings.clock;
        ms.clock_days = settings.clock_days;
        ms.menu_pause = settings.menu_pause;
        ms.autosave = settings.autosave;
        ms.mouse = settings.mouse;
        ms.mouse_cursor = settings.mouse_cursor;
        ms.europe = is_europe;
        ms.hd_text = settings.hd_text;
        ms.unpaced = ntr::pad::unpaced.load();
        ms.subtitles = settings.subtitles;
        ms.minimap = settings.minimap, ms.minimap_hints = settings.minimap_hints, ms.vehicle_hints = settings.vehicle_hints;
        ms.trophy_popups = settings.trophy_popups;
        ms.one_camera = settings.one_camera, ms.single_one_camera = settings.single_one_camera;
        ms.buttons = settings.buttons;
        ms.pad_face = menu.pad_face, ms.pad_family = menu.pad_family;
        ms.trophy_key = g_trophy_key.load(), ms.trophy_icons_ok = ntr::http_available();
        ms.icons_state = g_trophy_dl.state.load(), ms.icons_done = g_trophy_dl.done.load();
        ms.icons_total = g_trophy_dl.total.load(), ms.icons_missing = g_trophy_dl.missing.load();
        ms.pad_play = settings.pad_play;
        ms.boat = settings.boat;
        ms.pad_mode = settings.pad_mode;
        ms.pointer_speed = settings.pointer_speed;
        ms.virtual_stylus = settings.virtual_stylus;
        ms.choice_select = settings.choice_select;
        ms.start_hold = settings.start_hold;
        ms.aim_mode = settings.aim_mode;
        ms.aim_speed = settings.aim_speed;
        ms.bombchu_mode = settings.bombchu_mode;
        ms.item_hold = settings.item_hold;
        ms.text_speed = settings.text_speed;
        ms.dizziness = settings.dizziness;
        ms.hero_mode = settings.hero_mode;
        ms.cannon_assist = settings.cannon_assist;
        ms.quick_cycle = settings.quick_cycle;
        ms.wheel_cycle = settings.wheel_cycle;
        ms.lock_on = settings.lock_on;
        ms.rom_patched = rom_patched;
        ms.dev.on = dev;
        ms.dev.boss_rush_active = boss_rush.is_active();  // (Quit says what it does then)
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
            ms.dev.warps = ntr::dev::warp_labels(dev_tools.warps());
            ms.dev.warp = dev_pick.warp, ms.dev.warp_room = dev_pick.warp_room, ms.dev.warp_entrance = dev_pick.warp_entrance;
            ms.dev.warp_armed = dev_tools.warp_armed();
            ms.dev.flag_diff = dev_tools.has_flag_diff();
            ms.dev.flag_changes = dev_pick.flag_changes;
            ms.dev.boss_rush = true;
            for (const auto& b : ph::boss_rush::foot_bosses()) ms.dev.boss_rush_bosses.push_back(b.label);
            ms.dev.boss_rush_pick = dev_pick.boss_rush_pick;
            ms.dev.boss_rush_supported = !is_europe;
            ms.dev.boss_rush_reason = is_europe ? "USA ROM only" : "";
        }
        if (menu.on_tab(ntr::MenuTab::Trophies)) ms.achievements = shared.achievements.snapshot();
        ms.game = ntr::MenuGame::PhantomHourglass;
#ifdef PH_BUILD_LABEL
        ms.build = PH_BUILD_LABEL;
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
        if (ms.vehicle_reset) settings.boat_binds = ntr::default_vehicle_binds(ntr::VehicleSet::Boat),
                              settings.salvage_binds = ntr::default_vehicle_binds(ntr::VehicleSet::Salvage);
        settings.pad_play = ms.pad_play;
        settings.boat = ms.boat;
        settings.pad_mode = ms.pad_mode;
        settings.pointer_speed = ms.pointer_speed;
        settings.virtual_stylus = ms.virtual_stylus;
        settings.choice_select = ms.choice_select;
        settings.start_hold = ms.start_hold;
        settings.aim_mode = ms.aim_mode;
        settings.aim_speed = ms.aim_speed;
        settings.bombchu_mode = ms.bombchu_mode;
        settings.item_hold = ms.item_hold;
        settings.text_speed = ms.text_speed;
        settings.dizziness = ms.dizziness;
        settings.hero_mode = ms.hero_mode;
        settings.cannon_assist = ms.cannon_assist;
        settings.quick_cycle = ms.quick_cycle;
        settings.wheel_cycle = ms.wheel_cycle;
        settings.lock_on = ms.lock_on;
        settings.wide = ms.wide;
        if (ms.wide) settings.wide_mode = ms.wide_mode;
        settings.tex_filter = std::clamp(ms.textures, 0, 7);
        settings.link_clothes = ntr::clamp_link_clothes(ms.link_clothes, /*allow_purple=*/false);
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
        settings.master_volume = std::clamp(ms.master_volume, 0, 100);
        settings.music_volume = std::clamp(ms.music_volume, 0, 100);
        settings.sfx_volume = std::clamp(ms.sfx_volume, 0, 100);
        settings.beep_volume = std::clamp(ms.beep_volume, 0, 100);
        settings.mute_background = ms.mute_background;
        pt::remaster::audio::setAudioMode(settings.audio, ms.audio_mode);
        pt::remaster::audio::setAudioQuality(settings.audio, ms.audio_quality);
        settings.audio.music = pt::remaster::audio::MusicChoice(std::clamp(ms.music, 0, pt::remaster::audio::kMusicChoices - 1));
        settings.sail_speed = std::clamp(ms.sail_speed, 0, 2);
        settings.sea_cam_invert = ms.sea_cam_invert;
        settings.fishing_assist = ms.fishing_assist;
        settings.auto_hourglass = ms.auto_hourglass;
        settings.auto_puzzles = ms.auto_puzzles;
        settings.goron_direct = ms.goron_direct;
        settings.free_sailing = ms.free_sailing;
        settings.sailing_calls = ms.sailing_calls;
        settings.free_cam = ms.free_cam;
        settings.adventure_menu = ms.adventure_menu;
        settings.rumble = ms.rumble;
        settings.action_prompt = ms.action_prompt;
        settings.prompt_style = ms.prompt_style;
        settings.button_text = ms.button_text;
        settings.button_icons = ms.button_icons;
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
        settings.trophy_popups = ms.trophy_popups;
        settings.one_camera = ms.one_camera, settings.single_one_camera = ms.single_one_camera;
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
            ph::set_hd_text_enabled(settings.hd_text, settings.subtitles);
        }
        if (ms.fullscreen != settings.fullscreen) set_fullscreen(ms.fullscreen);
        ntr::pad::fps = settings.fps;
        ntr::pad::fps_corner = settings.fps_corner;
        // Write-through: persist the committed menu state at once. Settings otherwise reach settings.ini
        // only at the end of main(), so a process that dies without a clean exit loses every menu change
        // but a language one; on Android the OS killing the app is the ordinary case. menu_done is the
        // menu's single commit point and runs on every menu input, so each applied change is durable here. (A slider being dragged: when it is let go.)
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
            dev_pick.boss_rush_pick = ms.dev.boss_rush_pick;
            shared.debug_overlay = ms.dev.overlay;
            shared.debug_speed = ms.dev.speed;
        }
        if (act == ntr::dev::Action::WarpArm) {
            std::string why;
            if (dev_tools.warp(dev_pick.warp, dev_pick.warp_room, dev_pick.warp_entrance, ntr::dev::WarpMode::Armed, why))
                menu.open = false;  // (back to the game: take any exit)
            else
                shared.say("Warp: " + why);
        }
        if (act == ntr::dev::Action::WarpCancel) dev_tools.cancel_warp();
        if (act == ntr::dev::Action::BossRush) {
            if (boss_rush.is_active()) {
                boss_rush.stop_run("developer menu");
            } else if (is_europe) {
                shared.say("Boss Rush: USA ROM only", 4000);
            } else {
                const auto bosses = ph::boss_rush::foot_bosses();
                const int idx = std::clamp(dev_pick.boss_rush_pick, 0, int(bosses.size()) - 1);
                std::string br_err;
                if (!boss_rush.start_boss(bosses[size_t(idx)].boss_id, br_err)) {
                    shared.say("Boss Rush: " + br_err, 5000);
                }
            }
            menu.open = false;
        }
        if (dev) menu_state();  // (the rows as changed, for the menu drawn next)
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
        if (r == ntr::MenuResult::ResetAchievements) {
            shared.achievements.reset_all();
            shared.say("Achievements reset");
        }
        if (r == ntr::MenuResult::TrophyKey) {  // the RetroAchievements key, from the clipboard (never logged)
            std::string key;
            if (char* c = SDL_GetClipboardText()) key = c, SDL_free(c);
            while (!key.empty() && std::isspace(static_cast<unsigned char>(key.back()))) key.pop_back();
            while (!key.empty() && std::isspace(static_cast<unsigned char>(key.front()))) key.erase(key.begin());
            if (ntr::trophy_key_valid(key)) {
                ra_key = key;
                std::ofstream(ra_key_path, std::ios::trunc) << ra_key << "\n";
                g_trophy_key = true;
                shared.say("RetroAchievements key saved");
            } else {
                shared.say("No key on the clipboard: copy your Web API key first");
            }
        }
        if (r == ntr::MenuResult::TrophyIcons && g_trophy_dl.state.load() != ntr::TrophyDownload::Running) {
            std::vector<std::pair<int, std::string>> ours;
            for (const ntr::AchievementView& v : shared.achievements.snapshot().items) ours.emplace_back(v.number, v.title);
            g_trophy_dl.state = ntr::TrophyDownload::Running;
            std::thread([key = ra_key, ours = std::move(ours), dir = data_dir / "trophy-icons"] {
                ntr::download_trophy_icons(kRaGame, key, ours, dir, g_trophy_dl);
                std::fprintf(stderr, "trophies: icons download finished (state %d, %d without a badge)\n",
                             g_trophy_dl.state.load(), g_trophy_dl.missing.load());
                g_trophy_icons_gen++;
            }).detach();
        }
        if (r == ntr::MenuResult::ReportBug) {
            // The report file in the data folder, then the folder and GitHub's new-issue page (the browser over a
            // windowed game).
            if (!testing) save_settings(settings_path, settings);
            ntr::perf::flush();  // (the report has the frame timing too)
            ntr::BugReportInfo info{data_dir, known->game_code, known->description, ntr::to_hex(rom_digest),
                                   renderer_text(settings)};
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
    bool touch_latched = false;  // a press on the touch screen: kept, clamped to its edges, until let go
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
    // A finger on the temple hall's floor line (choice_pill_at), any layout: taken as it goes down, because one that is
    // up again by the next look is never seen by the polled press below (the mouse's). True: it is the line's.
    uint64_t floor_finger_id = 0;
    bool floor_finger_on = false;
    auto floor_finger = [&](uint32_t type, uint64_t id, float x, float y) {
        if (type == SDL_EVENT_FINGER_DOWN) {
            if (testing || menu_open || floor_finger_on) return false;
            std::lock_guard<std::mutex> lock(shared.hint_mutex);
            const int step = ntr::choice_pill_at(shared.floor_pill, x, y);
            if (!step) return false;
            shared.floor_step = step, floor_finger_id = id, floor_finger_on = true;
            return true;
        }
        if (!floor_finger_on || id != floor_finger_id) return false;
        if (type != SDL_EVENT_FINGER_MOTION) floor_finger_on = false;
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
    // The ship's actions pressed: held a moment even if let go at once, so a tap between two looks at the buttons counts.
    uint32_t boat_tap = 0;
    uint64_t boat_tap_until = 0;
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
        // On the ship (the game thread says, ntr::pad::vehicle_mode): its own buttons and keys are the ship's.
        // (not while the adventure menu, its Save question or the game's menu bar is up: they are the menu's)
        // The salvage arm down: its own buttons and keys, once the player gave it any (vehicle_binds.hpp), in the DS's.
        const bool arm = shared.salvage_arm.load();
        const bool on_boat = vehicle_own.update(ntr::pad::vehicle_mode.load() == int(ntr::VehicleMode::Boat),
                                                arm || shared.adventure_open.load() || shared.save_dialog.load() || shared.menu_bar_open.load(),
                                                shared.held_buttons.load());
        const ntr::ButtonMap play = arm ? ntr::salvage_buttons(settings.salvage_binds, settings.buttons)
                                  : on_boat ? ntr::driving_buttons(settings.buttons, settings.boat_binds, ntr::VehicleSet::Boat)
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
                    if (floor_finger(e.type, uint64_t(e.tfinger.fingerID), fx, fy)) break;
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
                    if (b == play.blow_pad && !menu_open && !testing) {
                        const bool l3 = ntr::pad_down(event_pad, play.swap_pad);
                        if (!l3) shared.blow_pressed = true;  // (L3 + R3 is a shout, not a blow)
                    }
                    if (const uint32_t v = on_boat ? ntr::vehicle_pad_bits(settings.boat_binds, ntr::VehicleSet::Boat, b) : 0)
                        boat_tap |= v, boat_tap_until = SDL_GetTicks() + 50;
                    if (!(on_boat && ntr::vehicle_pad_bits(settings.boat_binds, ntr::VehicleSet::Boat, b))) {  // (on the ship: the ship's)
                        const uint32_t bits = pad_button_bit(play, b);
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
                            if (const uint32_t v = on_boat ? ntr::vehicle_key_bits(settings.boat_binds, ntr::VehicleSet::Boat, mcode) : 0)
                                boat_tap |= v, boat_tap_until = SDL_GetTicks() + 50;
                            if (!(on_boat && ntr::vehicle_key_bits(settings.boat_binds, ntr::VehicleSet::Boat, mcode))) {
                                const uint32_t kbits = ntr::key_bits(play, mcode);
                                shared.pressed |= kbits & ~uint32_t(ntr::KeySelect), key_chord.press(kbits & ~uint32_t(ntr::KeyStart));
                            }
                            if (play.lid_key > 0 && mcode == play.lid_key) ntr::pulse_lid_close();
                            if (play.blow_key > 0 && mcode == play.blow_key) shared.blow_pressed = true;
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
                        if (e.button.which != SDL_TOUCH_MOUSEID) {  // (a finger is its own tap, above)
                            shared.adventure_tap_x = int(e.button.x * density), shared.adventure_tap_y = int(e.button.y * density);
                            shared.adventure_tap = true;
                        }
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
                            const int we = settings.wide && !shared.story_view.load() ? shared.wide_extra.load() : 0;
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
                               !shared.aim_active.load() && !shared.cannon_active.load()) {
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
                    if (const uint32_t v = on_boat && !menu_open && !alt_enter ? ntr::vehicle_key_bits(settings.boat_binds, ntr::VehicleSet::Boat, k) : 0)
                        boat_tap |= v, boat_tap_until = SDL_GetTicks() + 50;
                    if (!(on_boat && ntr::vehicle_key_bits(settings.boat_binds, ntr::VehicleSet::Boat, k)))
                        shared.pressed |= key_bits & ~uint32_t(ntr::KeySelect), key_chord.press(key_bits & ~uint32_t(ntr::KeyStart));  // (on the ship: the ship's)
                    // The Lid key: a tap closes and opens the DS (a tap shorter than a frame would be lost to the
                    // held-key check below); held longer, it stays shut until let go.
                    if (play.lid_key > 0 && int(k) == play.lid_key && !menu_open)
                        ntr::pulse_lid_close();
                    const bool is_blow_key = play.blow_key > 0 && int(k) == play.blow_key;
                    if (is_blow_key && !menu_open) shared.blow_pressed = true;
                    if (!menu_open && !alt_enter)
                        for (int i = 0; i < ntr::kMaxItemKeys; i++)
                            if (play.item_key[size_t(i)] == int(k)) {
                                shared.item_equip_slot.store(i);
                                break;
                            }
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
        const bool up_is_vehicles = on_boat && ntr::vehicle_pad_bits(settings.boat_binds, ntr::VehicleSet::Boat, ntr::kPadUp) != 0;
        const ntr::VehicleBinds* boat_binds = on_boat ? &settings.boat_binds : nullptr;
        for (SDL_Gamepad* p : pads) {
            pad_held |= gamepad_buttons(p, settings.stick, play, boat_binds);
            pad_buttons |= gamepad_buttons(p, true, play, boat_binds);  // (its buttons, never its stick)
        }
        {  // the ship's actions held: its own buttons and keys (vehicle_binds.hpp)
            uint32_t bb = 0;
            if (on_boat && !menu_open) {
                for (int a = 0; a < ntr::vehicle_action_count(ntr::VehicleSet::Boat); a++) {
                    const int sc = settings.boat_binds.key[size_t(a)], pb = settings.boat_binds.pad[size_t(a)];
                    bool on = key_or_mouse_down(keys, sc);
                    for (SDL_Gamepad* p : pads)
                        if (pb >= 0 && SDL_GetGamepadButton(p, SDL_GamepadButton(pb))) on = true;
                    if (on) bb |= ntr::vehicle_action(ntr::VehicleSet::Boat, a).bit;
                }
            }
            if (menu_open || !on_boat) boat_tap = 0;
            if (SDL_GetTicks() >= boat_tap_until) boat_tap = 0;
            shared.boat_buttons = bb | boat_tap;
        }
        uint32_t kb_held = keyboard_buttons(play, boat_binds);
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
        if ((chord.pressed & ntr::KeyStart) && !settings.start_hold && !testing && !shared.adventure_ready.load()) menu_tap = 6;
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
            // A controller's own D-pad Up (never its stick, nor the arrow keys) opens the adventure menu at the helm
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
                                   !(on_boat && ntr::vehicle_key_bits(settings.boat_binds, ntr::VehicleSet::Boat, SDL_SCANCODE_V));
            // (R: the Phantom Sphere, Auto hourglass; as in Spirit Tracks, where R and LT are Phantom Zelda's)
            shared.sphere_key = !menu_open && keys[SDL_SCANCODE_R] && key_bit(m, SDL_SCANCODE_R) == 0 && m.blow_key != SDL_SCANCODE_R &&
                                m.lid_key != SDL_SCANCODE_R && m.cursor_key != SDL_SCANCODE_R && m.center_key != SDL_SCANCODE_R &&
                                !ntr::has_item_key(m, SDL_SCANCODE_R);
            shared.sphere_lt = pad_button_bit(m, ntr::kPadLeftTrigger) == 0;
        }
        // The directions held on a controller's own D-pad and nowhere else: they do not walk Link (a controller with no
        // stick has only its D-pad, which does).
        uint32_t pad_dpad = 0;
        if (!menu_open) {
            uint32_t other = kb_held | ntr::pad::held.load();
            for (SDL_Gamepad* p : pads) {
                if (!has_stick(p)) {
                    other |= gamepad_buttons(p, true, play, boat_binds);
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
        shared.aim_mode = settings.aim_mode;
        shared.aim_speed = settings.aim_speed;
        shared.bombchu_mode = settings.bombchu_mode;
        shared.item_hold = settings.item_hold;
        ntr::text_speed::g_setting = settings.text_speed;
        shared.dizziness = settings.dizziness;
        shared.cannon_assist = settings.cannon_assist;
        shared.quick_cycle = settings.quick_cycle;
        shared.wheel_cycle = settings.wheel_cycle;
        shared.lock_on = settings.lock_on && pad_button_bit(settings.buttons, ntr::kPadLeftTrigger) == 0;
        shared.held = (menu_open ? 0u : kb_held | pad_held) | ntr::pad::held.load();
        // (the same, the buttons alone - the keyboard's, the pads', the on-screen pad's, whose stick holds no buttons)
        shared.held_buttons =
            (menu_open ? 0u : kb_held | pad_buttons) | ntr::pad::held.load();
        shared.pad_dpad = pad_dpad;
        shared.key_dirs = menu_open ? 0u : keyboard_buttons(play) & ntr::Pointer::kDpad;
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
            if (sh.start && !start_hold_was && !testing && !shared.adventure_ready.load()) menu_tap = 6;  // (and the Menu button's tap)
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
        {  // "Button names in text": the controls the game's text names (ph_dialogue.hpp)
            ph::dialogue::set_enabled(settings.button_text && !rom_patched);
#ifdef __ANDROID__
            constexpr bool phone = true;
#else
            // (the hints name the keyboard's keys, a controller plugged in or not, until the player uses it: last_input.hpp)
            constexpr bool phone = false;
#endif
            SDL_Gamepad* hint_pad = ntr::hint_device(phone, !pads.empty(), last_input.pad()) == ntr::HintDevice::Pad ? pads.front() : nullptr;
            TextControls tc = text_controls(settings.buttons, settings.pad_play && !rom_patched, settings.stick,
                                            settings.pad_mode, hint_pad, settings.button_icons);
            if (!(tc == text_shown)) text_shown = tc, ph::dialogue::set_controls(tc.scheme, tc.names);
            {  // (the Single layout's key hints: the controls they name)
                ntr::HintKeys hk;
                SDL_Gamepad* pad = hint_pad;
#ifdef __ANDROID__
                (void)pad;
                hk.map = hk.hide = "";  // (touch: the hints are tapped; L3 and F6 are the PC's)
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
                // (what opens the Adventure menu on the temple's floors: a controller's own D-pad Up, V on the keyboard)
                if (pad && settings.pad_mode != 2) hk.floors = pad_text_name(pad, SDL_GAMEPAD_BUTTON_DPAD_UP, settings.button_icons);
#ifndef __ANDROID__
                else hk.floors = key_text_name(SDL_SCANCODE_V, settings.button_icons);
#endif
                hk.back = tc.scheme == ntr::bmg::kTouch ? "" : tc.names["B"];
                if (tc.scheme != ntr::bmg::kTouch && (pad_names || key_names)) {  // (the ship's own controls: vehicle_binds.hpp)
                    const bool icons_on = settings.button_icons;
                    const auto of = [&](uint32_t bit) {
                        constexpr auto set = ntr::VehicleSet::Boat;
                        for (int i = 0; i < ntr::vehicle_action_count(set); i++) {
                            if (ntr::vehicle_action(set, i).bit != bit) continue;
                            if (!pad_names) return key_text_name(settings.boat_binds.key[size_t(i)], icons_on);
                            // (the lever: the triggers, always)
                            const int b = bit == ntr::kVbGearUp ? ntr::kPadRightTrigger : bit == ntr::kVbGearDown ? ntr::kPadLeftTrigger
                                                                                        : settings.boat_binds.pad[size_t(i)];
                            return b == ntr::kPadNone ? std::string() : pad_text_name(pad, b, icons_on);
                        }
                        return std::string();
                    };
                    hk.vehicle.up = of(ntr::kVbGearUp), hk.vehicle.down = of(ntr::kVbGearDown), hk.vehicle.map = of(ntr::kVbMap);
                    hk.vehicle.act = of(ntr::kVbJump);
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
        shared.boat = settings.boat;
        shared.sea_cam_invert = settings.sea_cam_invert;
        shared.fishing_assist = settings.fishing_assist;
        shared.auto_hourglass = settings.auto_hourglass;
        shared.auto_puzzles = settings.auto_puzzles;
        shared.goron_direct = settings.goron_direct;
        shared.free_sailing = settings.free_sailing;
        ph::seacalls::set_quiet(ph::seacalls::left_out(settings.free_sailing, settings.sailing_calls));
        ph::set_hero_mode(settings.hero_mode);
        shared.sail_speed = settings.sail_speed;
        shared.free_cam = settings.free_cam;
        shared.adventure_menu = settings.adventure_menu;
        shared.action_prompt = settings.action_prompt;
        shared.prompt_style = settings.prompt_style;
        // The Rumble setting: the game thread's pulse, on every controller (PC and Android alike, through SDL).
        if (const uint64_t r = shared.rumble.exchange(0); r && settings.rumble)
            for (SDL_Gamepad* p : pads) SDL_RumbleGamepad(p, uint16_t(r), uint16_t(r >> 16), uint32_t(r >> 32));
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
            {  // (the swap to Gongoron: LT and the keyboard's R, where the player gave them no other job)
                const ntr::ButtonMap& m = settings.buttons;
                shared.goron_lt = pad_button_bit(m, ntr::kPadLeftTrigger) == 0;
                shared.goron_key = !menu_open && keys[SDL_SCANCODE_R] && key_bit(m, SDL_SCANCODE_R) == 0 &&
                                   m.blow_key != SDL_SCANCODE_R && m.lid_key != SDL_SCANCODE_R && m.cursor_key != SDL_SCANCODE_R && m.center_key != SDL_SCANCODE_R;
            }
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
        // The microphone, two sounds (mic_input.hpp: each fails the other's check). A blow, the clean blow sample from
        // its attack: the Blow key (M by default), the right stick's click (R3), the pad's BLOW. A shout: N, L3 + R3
        // together, the pad's MIC.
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
        // The lid: closed while the Lid key is held (or the pad's Lid button is on); a tap's pulse is the runtime's.
        ntr::set_lid_closed((!menu_open && play.lid_key > 0 && key_or_mouse_down(keys, play.lid_key)) || pad_lid ||
                            ntr::pad::lid.load());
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
            ph::set_hd_text_enabled(settings.hd_text, settings.subtitles);
            changed = true;
        }
        if (const int want = ntr::pad::minimap.exchange(-1); want >= 0) settings.minimap = want != 0, changed = true;
        if (const int want = ntr::pad::minimap_hints.exchange(-1); want >= 0) settings.minimap_hints = want != 0, changed = true;
        if (const int want = ntr::pad::vehicle_hints.exchange(-1); want >= 0) settings.vehicle_hints = want != 0, changed = true;
        if (const int want = ntr::pad::trophy_popups.exchange(-1); want >= 0) settings.trophy_popups = want != 0, changed = true;
        shared.achievements.set_popups(settings.trophy_popups);
        if (const int want = ntr::pad::one_camera.exchange(-1); want >= 0) settings.one_camera = want != 0, changed = true;
        if (const int want = ntr::pad::single_one_camera.exchange(-1); want >= 0) settings.single_one_camera = want != 0, changed = true;
        if (const int want = ntr::pad::subtitles.exchange(-1); want >= 0) {
            settings.subtitles = want != 0;
            ntr::load_hd_art({}, settings.hd_text);  // (switched on: our drawings, read the first time only)
            ph::set_hd_text_enabled(settings.hd_text, settings.subtitles);
            changed = true;
        }
        if (const int want = ntr::pad::pad_play.exchange(-1); want >= 0) settings.pad_play = want != 0, changed = true;
        if (const int want = ntr::pad::pad_mode.exchange(-1); want >= 0) settings.pad_mode = want, changed = true;
        if (const int want = ntr::pad::train_opts.exchange(-1); want >= 0) settings.boat = want & 1, changed = true;
        if (ntr::pad::vehicle_map_new[int(ntr::VehicleSet::Boat)].exchange(false)) {
            std::lock_guard<std::mutex> lock(ntr::pad::pad_map_mutex);
            ntr::parse_vehicle_binds(ntr::pad::vehicle_map_text[int(ntr::VehicleSet::Boat)], ntr::VehicleSet::Boat,
                                     settings.boat_binds);
            changed = true;
        }
        if (ntr::pad::vehicle_map_new[int(ntr::VehicleSet::Salvage)].exchange(false)) {
            std::lock_guard<std::mutex> lock(ntr::pad::pad_map_mutex);
            ntr::parse_vehicle_binds(ntr::pad::vehicle_map_text[int(ntr::VehicleSet::Salvage)], ntr::VehicleSet::Salvage,
                                     settings.salvage_binds);
            changed = true;
        }
        if (const int want = ntr::pad::aim_mode.exchange(-1); want >= 0 && want < ntr::kAimModeCount) settings.aim_mode = want, changed = true;
        if (const int want = ntr::pad::aim_speed.exchange(-1); want >= 0 && want <= 4) settings.aim_speed = want, changed = true;
        if (const int want = ntr::pad::bombchu_mode.exchange(-1); want >= 0 && want <= 1) settings.bombchu_mode = want, changed = true;
        if (const int want = ntr::pad::item_hold.exchange(-1); want >= 0 && want <= 1) settings.item_hold = want, changed = true;
        if (const int want = ntr::pad::text_speed.exchange(-1); want >= 0 && want <= 2) settings.text_speed = want, changed = true;
        if (const int want = ntr::pad::dizziness.exchange(-1); want >= 0) settings.dizziness = want != 0, changed = true;
        if (const int want = ntr::pad::hero_mode.exchange(-1); want >= 0) settings.hero_mode = want != 0, changed = true;
        if (const int want = ntr::pad::cannon_assist.exchange(-1); want >= 0) settings.cannon_assist = want != 0, changed = true;
        if (const int want = ntr::pad::lock_on.exchange(-1); want >= 0) settings.lock_on = want != 0, changed = true;
        if (const int want = ntr::pad::quick_cycle.exchange(-1); want >= 0) settings.quick_cycle = want != 0, changed = true;
        if (const int want = ntr::pad::pointer_speed.exchange(-1); want >= 0 && want <= 2)
            settings.pointer_speed = want, changed = true;
        if (const int want = ntr::pad::virtual_stylus.exchange(-1); want >= 0 && want <= 2)
            settings.virtual_stylus = want, changed = true;
        if (const int want = ntr::pad::choice_select.exchange(-1); want >= 0) settings.choice_select = want != 0, changed = true;
        if (const int want = ntr::pad::start_hold.exchange(-1); want >= 0) settings.start_hold = want != 0, changed = true;
        if (const int want = ntr::pad::clock_hour.exchange(-3); want >= -1 && want <= 23) {
            settings.clock = want, settings.clock_days = want < 0 ? 0 : ntr::pad::clock_days.load();
            settings.clock_moved |= settings.clock_days > 0, changed = true;
        }
        if (ntr::pad::pad_map_new.exchange(false)) {
            std::lock_guard<std::mutex> lock(ntr::pad::pad_map_mutex);
            ntr::parse_pad_map(ntr::pad::pad_map_text, settings.buttons);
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
            // (the temple floors reached belong to the save: the sandbox's are kept apart from the player's)
            ph::temple::set_dir(on ? data_dir / "dev" : data_dir, on);  // (the sandbox: every floor on offer)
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
            if (ntr::pad::warp_cancel_req.exchange(false)) ph::warp::disarm();
            if (const int wc = ntr::pad::warp_arm_course_req.exchange(-1); wc >= 0) {
                const int we = std::max(0, ntr::pad::warp_arm_exit_req.exchange(-1));
                ph::warp::arm(wc, we >> 8, we & 0xFF);
            }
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
                if (ntr::pad::warp_courses_list.empty()) {
                    for (int c = 0; c < ph::warp::kCourseCount; c++)
                        ntr::pad::warp_courses_list.push_back(ph::warp::course_label(c));
                }
                ntr::pad::warp_armed_text = ph::warp::armed() ? "Armed" : "";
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
            const int clamped = ntr::clamp_link_clothes(want, /*allow_purple=*/false);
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
        if (const int want = ntr::pad::sail_speed.exchange(-1); want >= 0 && want <= 2 && want != settings.sail_speed)
            settings.sail_speed = want, changed = true;
        if (const int want = ntr::pad::sea_cam_invert.exchange(-1); want >= 0 && (want != 0) != settings.sea_cam_invert)
            settings.sea_cam_invert = want != 0, changed = true;
        if (const int want = ntr::pad::fishing_assist.exchange(-1); want >= 0 && (want != 0) != settings.fishing_assist)
            settings.fishing_assist = want != 0, changed = true;
        if (const int want = ntr::pad::auto_hourglass.exchange(-1); want >= 0 && (want != 0) != settings.auto_hourglass)
            settings.auto_hourglass = want != 0, changed = true;
        if (const int want = ntr::pad::auto_puzzles.exchange(-1); want >= 0 && (want != 0) != settings.auto_puzzles)
            settings.auto_puzzles = want != 0, changed = true;
        if (const int want = ntr::pad::goron_direct.exchange(-1); want >= 0 && (want != 0) != settings.goron_direct)
            settings.goron_direct = want != 0, changed = true;
        if (const int want = ntr::pad::free_sailing.exchange(-1); want >= 0 && (want != 0) != settings.free_sailing)
            settings.free_sailing = want != 0, changed = true;
        if (const int want = ntr::pad::sailing_calls.exchange(-1); want >= 0 && (want != 0) != settings.sailing_calls)
            settings.sailing_calls = want != 0, changed = true;
        if (const int want = ntr::pad::free_cam.exchange(-1); want >= 0 && (want != 0) != settings.free_cam)
            settings.free_cam = want != 0, changed = true;
        if (const int want = ntr::pad::adventure_menu.exchange(-1); want >= 0 && (want != 0) != settings.adventure_menu)
            settings.adventure_menu = want != 0, changed = true;
        if (const int want = ntr::pad::rumble.exchange(-1); want >= 0 && (want != 0) != settings.rumble)
            settings.rumble = want != 0, changed = true;
        if (const int want = ntr::pad::action_prompt.exchange(-1); want >= 0 && (want != 0) != settings.action_prompt)
            settings.action_prompt = want != 0, changed = true;
        if (const int want = ntr::pad::prompt_style.exchange(-1); want >= 0 && want != settings.prompt_style)
            settings.prompt_style = want, changed = true;
        if (const int want = ntr::pad::button_text.exchange(-1); want >= 0 && (want != 0) != settings.button_text)
            settings.button_text = want != 0, changed = true;
        if (const int want = ntr::pad::button_icons.exchange(-1); want >= 0 && (want != 0) != settings.button_icons)
            settings.button_icons = want != 0, changed = true;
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
            const bool map_on = settings.minimap && shown != Layout::Both && shown != Layout::Single &&
                                shown != Layout::Auto && !ntr::second::active();
            const int hidden = shown == Layout::Top ? 1 : 0;
            const int extra = settings.wide ? shared.wide_extra.load() : 0, layer = shared.wide_layer.load();
            map_aspect = (256.0f + 2.0f * float(extra > 0 && (layer == 2 || layer == hidden) ? extra : 0)) / 192.0f;
            const float W = float(win_pw), H = float(win_ph);
            {  // (its default place is off the game's Menu button, also while the screens are swapped: it does not jump)
                const ntr::Rect p = ntr::compute_views(W, H, Layout::Bottom, settings.stretch, extra, layer).bottom;
                const float px_ds_x = p.w / (256.0f + 2.0f * float(layer != 0 ? extra : 0)), px_ds_y = p.h / 192.0f;
                const ntr::Rect button{p.x, p.y + p.h - kMenuButtonH * px_ds_y, kMenuButtonW * px_ds_x, kMenuButtonH * px_ds_y};
                settings.map_place.lift = ntr::minimap::lift_over(button, W, H, map_aspect);
            }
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
        const bool story = shared.story_view.load() && !ntr::second::active();
        // (Single: the layout, or a boss fight's one camera in another layout, as the game thread laid the frame out)
        const bool dual_active = ntr::second::active();
        const bool dual_boss_now = dual_active && shared.dual_boss_active.load();
        const bool single_now = shared.single_now.load() && (!dual_active || dual_boss_now);
        const int wide_extra = (settings.wide || single_now) && !story ? shared.wide_extra.load() : 0, wide_layer = shared.wide_layer.load();
        const float bend = shared.touch_bend.load();  // (a touch is on what the bent picture shows: screen_bend.hpp)
        ntr::Views views;
        ntr::Rect touch_rect;  // the touch screen where the stylus is on it
        bool on_touch = false;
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
        } else if (story) {  // (the story view: the picture is the touch screen's 256 pixels, no widescreen sides)
            views = ntr::compute_story_views(float(win_pw), float(win_ph));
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
            const bool want = ntr::vehicle_touch_controls(ntr::VehicleMode(vmode)) && (vflags & 1) && touch_seen && settings.pad_mode != 1 && !menu_open &&
                              !ntr::second::active() && views.bottom_shown && views.bottom.w > 0;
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
                zones.set_layout(ntr::vehicle_layout(ntr::VehicleMode(vmode), float(win_pw), float(win_ph), views.bottom, o));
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
            const auto joined_scene = ntr::SingleScene(shared.single_scene.load());
            const bool joined = single_now && wide_layer == 2 && views.top_shown &&
                                (joined_scene == ntr::SingleScene::Stitched || joined_scene == ntr::SingleScene::OneCamera);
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
            const bool over = mouse_here && views.bottom_shown && ntr::aim_at(views.bottom, joined ? &views.top : nullptr, bars, px, py);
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
            key_aim.step(shared.aim_active.load(), way(ntr::KeyLeft, ntr::KeyRight), way(ntr::KeyUp, ntr::KeyDown), mouse_used,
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
                return ph::boat::control_at(x, y, (up & 1) != 0, (up & 2) != 0, ph::boat::Bottom(up >> 2 & 3));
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
        if (!menu_open && down && !hint_was_down) {  // (the temple hall's floor picker, any layout)
            std::lock_guard<std::mutex> lock(shared.hint_mutex);
            if (const int step = ntr::choice_pill_at(shared.floor_pill, mx, my)) shared.floor_step = step, hint_press = true;
        }
        if (single_now && !menu_open && down && !hint_was_down && !hint_press) {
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
        // (the Shooting Range as one picture: the hut above the touch screen is pressed too, ph_minigames.hpp range_touch)
        const bool range_touch = touch_view && single_now && shared.range_cam.load() &&
                                 ntr::SingleScene(shared.single_scene.load()) == ntr::SingleScene::OneCamera;
        const ntr::Rect range_view = range_touch ? ntr::Rect{touch_view->x, touch_view->y - touch_view->h, touch_view->w, touch_view->h * 2}
                                                 : ntr::Rect{};
        if (!on_touch && stylus.update(down, range_touch ? &range_view : touch_view, mx, my))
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
            ci.press = (mouse_buttons & SDL_BUTTON_LMASK) != 0;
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
            if (range_touch) {
                float dx = 0, dy = 0;
                ntr::to_ds_aim(touch_rect, wide_layer != 0 ? wide_extra : 0, mx, my, dx, dy);
                ph::minigames::range_touch(dx, dy);
                tx = std::clamp(int(dx), 0, 255), ty = std::clamp(int(dy), 0, 191);
            } else {
                ntr::to_ds(touch_rect, wide_layer != 0 ? wide_extra : 0, mx, my, tx, ty, hud.data(), hud_count);
            }
            shared.touch_x = tx;
            shared.touch_y = ty;
        }
        if (menu_open) menu_tap = 0;  // (a Start's tap still to come when the menu opened is not saved for its close)
        if (moved_touch) {
            touching = true;
            shared.touch_x = moved_x;
            shared.touch_y = moved_y;
        }
        if (menu_tap > 0 && !menu_open) {  // a gamepad's Start: the stylus on the game's Menu button for a moment
            menu_tap--;
            touching = true;
            shared.touch_x = kMenuButtonX;
            shared.touch_y = kMenuButtonY;
        }
        shared.touching = touching;
        shared.stylus_used = last_input.stylus();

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
        const SDL_FRect top{0, 0, float(kW), float(kH)}, bottom{0, float(kH), float(kW), float(kH)};
        const SDL_FRect top_at{views.top.x, views.top.y, views.top.w, views.top.h};
        const SDL_FRect bottom_at{views.bottom.x, views.bottom.y, views.bottom.w, views.bottom.h};
        const SDL_FRect band{0, float(ntr::kStoryBandY0), float(kW), float(ntr::kStoryBandY1 - ntr::kStoryBandY0)};
        if (views.top_shown) SDL_RenderTexture(renderer, texture, story ? &band : &top, &top_at);  // (the story view's band)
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
            SDL_SetRenderDrawColor(renderer, 22, 92, 58, 240);
            const SDL_FRect box{(lw - tw) / 2 - 6, lh - 26, tw + 12, 16};
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 214, 176, 84, 255);
            SDL_RenderRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderDebugText(renderer, (lw - tw) / 2, lh - 22, note.c_str());
            SDL_SetRenderScale(renderer, 1, 1);
        }
        {
            ph::AchievementToast toast;
            if (shared.achievements.active_toast(SDL_GetTicks(), toast)) {
                const float k = std::max(1.0f, float(win_ph) / 360.0f);
                const std::string line = "TROPHY: " + toast.title + " (+" + std::to_string(toast.points) + " pts)";
                const float tw = 8.0f * float(line.size()), lw = float(win_pw) / k;
                SDL_SetRenderScale(renderer, k, k);
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer, 22, 24, 34, 232);
                const SDL_FRect box{(lw - tw) / 2 - 8, 8, tw + 16, 18};
                SDL_RenderFillRect(renderer, &box);
                SDL_SetRenderDrawColor(renderer, 245, 197, 66, 255);
                SDL_RenderDebugText(renderer, (lw - tw) / 2, 13, line.c_str());
                SDL_SetRenderScale(renderer, 1, 1);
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
    ph::live_achievements.store(nullptr);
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
#ifdef __ANDROID__
#endif
    shared.boss_rush_adapter.store(nullptr, std::memory_order_release);
    ph_boss_state.set_memory_callbacks({}, {});
    boss_rush.abort();
    SDL_Quit();
    return rc;
}
