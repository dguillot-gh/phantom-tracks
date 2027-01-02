// Phantom Tracks Universal PC Launcher.
// One app for Phantom Hourglass and Spirit Tracks, with unified All-games vs per-game settings,
// GitHub release updater, test-state launching, and isolated per-game runtime processes.
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "boss_rush_launcher.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "bug_report.hpp"
#include "build_folder.hpp"
#include "button_map.hpp"
#include "embedded_toolchain.hpp"
#include "game_builder.hpp"
#include "game_id.hpp"
#include "launch_options.hpp"
#include "launcher_cli.hpp"
#include "ntr/game_registry.hpp"
#include "ntr/rom.hpp"
#include "pc_launcher.hpp"
#include "launcher_background.hpp"
#include "launcher_ux_logic.hpp"
#include "launcher_tracks.hpp"
#include "pc_launcher_art.hpp"
#include "pc_launcher_music.hpp"
#include "pc_launcher_openings.hpp"
#include "title_music.hpp"
#include "rom_note.hpp"
#ifdef NTR_RUNTIME_PACK
#include "runtime_pack.hpp"
#endif
#include "vehicle_binds.hpp"
#include "pc_updater.hpp"
#include "save_pack.hpp"
#include "renderer_choice.hpp"
#include "suite_paths.hpp"
#include "setting_defaults.hpp"
#include "suite_settings.hpp"
#ifdef NTR_PC_CLANG
#include "pc_optimizer.hpp"
#endif

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace suite_text { extern const unsigned char kHdFontData[]; }  // RocknRoll One (the trial pages)
namespace suite {
extern const unsigned char kHdFontData[];
extern const size_t kHdFontSize;
extern const unsigned char kSuiteIconData[];
extern const size_t kSuiteIconDataSize;
extern const unsigned char kMarkData[];
extern const size_t kMarkDataSize;
}  // namespace suite

namespace fs = std::filesystem;

#ifdef _WIN32
namespace ntr {
std::string win_pick_rom(std::string& error);
std::string win_pick_zip(std::string& error);
std::string win_pick_picture(std::string& error);
std::string win_exe_path();
}  // namespace ntr
#endif

#ifndef NTR_BUILD_LABEL
#define NTR_BUILD_LABEL "dev"
#endif

namespace {

constexpr const char* kGitHubUrl = "https://github.com/dguillot-gh/phantom-tracks";
constexpr int64_t kUpdateThrottleSec = 6 * 3600;

std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

fs::path suite_default_data_root() {
#ifdef _WIN32
    if (const char* appdata = std::getenv("APPDATA"); appdata && *appdata)
        return fs::u8path(appdata) / "PhantomTracks";
    return fs::current_path() / "PhantomTracksData";
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home && *home)
        return fs::u8path(home) / "Library" / "Application Support" / "PhantomTracks";
    return fs::current_path() / "PhantomTracksData";
#else
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg)
        return fs::u8path(xdg) / "PhantomTracks";
    if (const char* home = std::getenv("HOME"); home && *home)
        return fs::u8path(home) / ".local" / "share" / "PhantomTracks";
    return fs::current_path() / "PhantomTracksData";
#endif
}

fs::path legacy_pc_data_dir(const ntr::GameDescriptor& g) {
#ifdef _WIN32
    if (const char* appdata = std::getenv("APPDATA"); appdata && *appdata)
        return fs::u8path(appdata) / g.legacy_pc_vendor / g.legacy_pc_folder;
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home && *home)
        return fs::u8path(home) / "Library" / "Application Support" / g.legacy_pc_vendor / g.legacy_pc_folder;
#else
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg)
        return fs::u8path(xdg) / g.legacy_pc_vendor / g.legacy_pc_folder;
    if (const char* home = std::getenv("HOME"); home && *home)
        return fs::u8path(home) / ".local" / "share" / g.legacy_pc_vendor / g.legacy_pc_folder;
#endif
    return {};
}

std::string module_filename(const ntr::GameDescriptor& g) {
#ifdef _WIN32
    return std::string(g.module_stem) + ".dll";
#elif defined(__APPLE__)
    return std::string("lib") + g.module_stem + ".dylib";
#else
    return std::string("lib") + g.module_stem + ".so";
#endif
}

std::string exe_filename(const char* stem) {
#ifdef _WIN32
    return std::string(stem) + ".exe";
#else
    return std::string(stem);
#endif
}

fs::path current_exe_dir() {
#ifdef _WIN32
    const std::string p = ntr::win_exe_path();
    if (!p.empty()) return fs::u8path(p).parent_path();
#elif defined(__linux__)
    std::error_code ec;
    const fs::path p = fs::read_symlink("/proc/self/exe", ec);
    if (!ec && !p.empty()) return p.parent_path();
#endif
    return fs::current_path();
}

// The program to start again after Make portable: the .AppImage file itself on Linux (not the mount it runs from).
fs::path current_exe_path() {
#ifdef _WIN32
    const std::string p = ntr::win_exe_path();
    if (!p.empty()) return fs::u8path(p);
#elif defined(__linux__)
    if (const char* appimage = std::getenv("APPIMAGE"); appimage && *appimage) return fs::u8path(appimage);
    std::error_code ec;
    const fs::path p = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) return p;
#endif
    return {};
}

std::string current_exe_sha1() {
    std::error_code ec;
    fs::path exe;
#ifdef _WIN32
    const std::string p = ntr::win_exe_path();
    if (!p.empty()) exe = fs::u8path(p);
#elif defined(__linux__)
    exe = fs::read_symlink("/proc/self/exe", ec);
#endif
    if (exe.empty() || !fs::is_regular_file(exe, ec)) return "";
    std::ifstream f(exe, std::ios::binary);
    if (!f) return "";
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return ntr::to_hex(ntr::sha1(buf));
}

std::vector<uint8_t> read_bytes(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

fs::path kept_rom(const fs::path& game_dir, const ntr::GameDescriptor& g) {
    std::error_code ec;
    const fs::path rom_dir = game_dir / "rom";
    if (!fs::is_directory(rom_dir, ec)) return {};
    const fs::path primary = rom_dir / g.rom_filename;
    if (fs::is_regular_file(primary, ec)) return primary;
    for (const auto& e : fs::directory_iterator(rom_dir, ec)) {
        if (e.is_regular_file(ec) && e.path().extension() == ".nds") return e.path();
    }
    return {};
}

std::vector<std::string> list_test_states(const fs::path& game_dir) {
    std::vector<std::string> out;
    std::error_code ec;
    const fs::path dir = game_dir / "teststates";
    if (!fs::is_directory(dir, ec)) return out;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (e.is_regular_file(ec)) out.push_back(u8(e.path().filename()));
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string format_mtime(const fs::path& p) {
    std::error_code ec;
    const auto ft = fs::last_write_time(p, ec);
    if (ec) return "";
    const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::time_t tt = std::chrono::system_clock::to_time_t(sctp);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm);
    return buf;
}

std::string pick_rom_dialog(std::string& error) {
#ifdef _WIN32
    return ntr::win_pick_rom(error);
#else
    FILE* pipe = popen("zenity --file-selection --title=\"Select Nintendo DS ROM\" --file-filter=\"NDS ROMs (*.nds) | *.nds\" 2>/dev/null", "r");
    if (!pipe) {
        error = "No file picker available (install zenity or drag and drop the .nds file onto the window).";
        return "";
    }
    char buf[4096] = {};
    std::string out;
    if (fgets(buf, sizeof(buf), pipe)) out = buf;
    pclose(pipe);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
#endif
}

// The dev sandbox's save pack (Settings > Advanced > Dev saves, save_pack.hpp): a .zip; "" when cancelled.
std::string pick_save_pack_dialog(std::string& error) {
#ifdef _WIN32
    return ntr::win_pick_zip(error);
#else
    FILE* pipe = popen("zenity --file-selection --title=\"Select a save pack (.zip)\" --file-filter=\"Save pack (*.zip) | *.zip\" 2>/dev/null", "r");
    if (!pipe) {
        error = "No file picker available (install zenity).";
        return "";
    }
    char buf[4096] = {};
    std::string out;
    if (fgets(buf, sizeof(buf), pipe)) out = buf;
    pclose(pipe);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
#endif
}

// The player's own launcher background (launcher_background.hpp): a .png or .jpg; "" when cancelled.
std::string pick_picture_dialog(std::string& error) {
#ifdef _WIN32
    return ntr::win_pick_picture(error);
#else
    FILE* pipe = popen("zenity --file-selection --title=\"Choose a picture for the launcher background\" --file-filter=\"Pictures (*.png, *.jpg) | *.png *.jpg *.jpeg *.PNG *.JPG *.JPEG\" 2>/dev/null", "r");
    char buf[4096] = {};
    std::string out;
    if (pipe && fgets(buf, sizeof(buf), pipe)) out = buf;
    const int status = pipe ? pclose(pipe) : -1;
    if (status == -1 || (WIFEXITED(status) && WEXITSTATUS(status) == 127)) error = "No file picker available (install zenity).";
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
#endif
}

void open_folder_in_os(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
#ifdef _WIN32
    ShellExecuteW(nullptr, L"open", dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
    std::string cmd = "open \"" + u8(dir) + "\" &";
    std::system(cmd.c_str());
#else
    std::string cmd = "xdg-open \"" + u8(dir) + "\" >/dev/null 2>&1 &";
    std::system(cmd.c_str());
#endif
}

// The first-run build itself, with no window: unpack the toolchain, recompile, compile (Clang where it can, TinyCC
// otherwise), then note which launcher built it. Shared by the launcher's progress screen and --install / --rebuild in
// a terminal. Returns "" on success, else what went wrong.
std::string build_game_core(const ntr::GameDescriptor& g, const fs::path& game_dir, const fs::path& rom_path,
                            const fs::path& mod_path, const std::string& exe_id, std::atomic<int>& stage,
                            std::atomic<int>& sub_prog, std::atomic<bool>& using_clang) {
    std::error_code ec;
    const fs::path assets_dir = game_dir / "toolchain_tmp";
    const fs::path work_dir = game_dir / "build_work";
    std::string build_err;
    [&] {
        stage = 0;
        sub_prog = 0;
        const std::string unpack_err = ntr::unpack_toolchain(u8(assets_dir));
        if (!unpack_err.empty()) {
            build_err = unpack_err;
            return;
        }
        sub_prog = 100;

#ifdef NTR_PC_CLANG
        if (ntr::pc_opt_available()) {
            stage = 1;
            sub_prog = 0;
            const fs::path opt = ntr::pc_opt_dir(game_dir);
            const fs::path gen = opt / "gen";
            // (a folder an earlier build left behind holds that version's headers)
            std::string clang_err = ntr::build_folder::clear(opt);
            if (clang_err.empty())
                build_err = ntr::build_game_for(g.id, u8(rom_path), u8(assets_dir), u8(mod_path), u8(work_dir), sub_prog,
                                                u8(gen), false);
            if (build_err.empty()) {
                if (clang_err.empty()) clang_err = ntr::build_folder::take_headers(assets_dir, opt);
                if (clang_err.empty()) {
                    using_clang = true;
                    stage = 2;
                    sub_prog = 0;
                    clang_err = ntr::pc_clang_build(game_dir, mod_path, sub_prog);
                }
                if (!clang_err.empty()) {  // (TinyCC: a working, slower game)
                    std::fprintf(stderr, "clang failed, TinyCC instead: %s\n", clang_err.c_str());
                    build_err = ntr::unpack_toolchain(u8(assets_dir));  // (take_headers moved the headers TinyCC needs too)
                    if (!build_err.empty()) return;
                    using_clang = false;
                    stage = 1;
                    sub_prog = 0;
                    build_err = ntr::build_game_for(g.id, u8(rom_path), u8(assets_dir), u8(mod_path), u8(work_dir),
                                                    sub_prog, "", true);
                }
            }
        } else
#endif
        {
            stage = 1;
            sub_prog = 0;
            build_err = ntr::build_game_for(g.id, u8(rom_path), u8(assets_dir), u8(mod_path), u8(work_dir), sub_prog,
                                            "", true);
        }
        if (build_err.empty()) {
            stage = 3;
            sub_prog = 100;
        }
    }();
    fs::remove_all(assets_dir, ec);
    fs::remove_all(work_dir, ec);
    if (build_err.empty() && !exe_id.empty()) {
        const fs::path id_path = ntr::game_id_path(mod_path);
        fs::create_directories(id_path.parent_path(), ec);
        std::ofstream(id_path) << exe_id << '\n';
    }
    return build_err;
}

bool build_game_with_progress(ntr::launcher::Window& win, const ntr::launcher::View& view, const ntr::GameDescriptor& g,
                              const fs::path& game_dir, const fs::path& rom_path, const fs::path& mod_path,
                              const std::string& exe_id) {
    std::atomic<int> stage{0};       // 0=Unpack, 1=Recompile, 2=Compile, 3=Link
    std::atomic<int> sub_prog{0};
#ifdef NTR_PC_CLANG
    std::atomic<bool> using_clang{ntr::pc_opt_available()};
#else
    std::atomic<bool> using_clang{false};
#endif
    std::atomic<bool> done{false};
    std::string build_err;

    std::thread worker([&]() {
        build_err = build_game_core(g, game_dir, rom_path, mod_path, exe_id, stage, sub_prog, using_clang);
        done = true;
    });

    const uint64_t t0 = SDL_GetTicks();
    while (!done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                e.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
                win.on_resize_event();
            }
        }

        const int st = stage.load();
        const int sp = std::clamp(sub_prog.load(), 0, 100);
        const bool clang = using_clang.load();

        int display_stage = st;
        int pct = 0;
        std::string stage_label;

        if (st == 0) {
            display_stage = 0;
            pct = sp * 4 / 100;
            stage_label = "Unpacking build toolchain...";
        } else if (clang) {
            if (st == 1) {
                display_stage = 1;
                pct = 4 + sp * 16 / 100;
                stage_label = "Recompiling ROM to C...";
            } else if (sp >= 95 || st == 3) {
                display_stage = 3;
                pct = st == 3 ? 100 : 96;
                stage_label = "Linking optimized game module...";
            } else {
                display_stage = 2;
                pct = 20 + sp * 75 / 95;
                stage_label = "Compiling with Clang (-O2)...";
            }
        } else {
            if (sp < 20) {
                display_stage = 1;
                pct = 4 + sp * 16 / 20;
                stage_label = "Recompiling ROM to C...";
            } else if (sp < 95) {
                display_stage = 2;
                pct = 20 + (sp - 20) * 75 / 75;
                stage_label = "Compiling C modules with TinyCC...";
            } else {
                display_stage = 3;
                pct = (st == 3) ? 100 : 96;
                stage_label = "Linking game module...";
            }
        }

        ntr::launcher::BuildProgress bp;
        bp.title = "Building " + std::string(g.title);
        bp.stage_label = stage_label;
        bp.compiler_tag = clang ? "Clang -O2" : "TinyCC";
        bp.footer_note = "Built once on this device. Your saves and settings are preserved.";
        bp.stage_index = display_stage;
        bp.percent = std::clamp(pct, 0, 100);
        bp.elapsed_sec = (SDL_GetTicks() - t0) / 1000;
        bp.accent = g.accent_rgb;
        bp.game = std::strcmp(g.id, "st") == 0;
        win.render_build_progress(view, bp);
        SDL_Delay(16);
    }
    worker.join();

    if (!build_err.empty()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Build failed", build_err.c_str(), nullptr);
        return false;
    }
    return true;
}

// --install / --rebuild: the same build, with its progress as lines in the terminal (a line when the stage or each 10%
// changes, so a log or a slow ssh session is not flooded).
bool build_game_in_terminal(const ntr::GameDescriptor& g, const fs::path& game_dir, const fs::path& rom_path,
                            const fs::path& mod_path, const std::string& exe_id) {
    std::atomic<int> stage{0};
    std::atomic<int> sub_prog{0};
    std::atomic<bool> using_clang{false};
    std::atomic<bool> done{false};
    std::string build_err;
    std::thread worker([&]() {
        build_err = build_game_core(g, game_dir, rom_path, mod_path, exe_id, stage, sub_prog, using_clang);
        done = true;
    });
    static constexpr const char* kStages[] = {"Unpacking the build toolchain", "Recompiling the ROM to C", "Compiling",
                                              "Linking"};
    std::printf("Building %s\n", g.title);
    int shown_stage = -1, shown_tenth = -1;
    const auto t0 = std::chrono::steady_clock::now();
    while (!done) {
        const int st = std::clamp(stage.load(), 0, 3);
        const int tenth = std::clamp(sub_prog.load(), 0, 100) / 10;
        if (st != shown_stage || tenth != shown_tenth) {
            std::printf("  %s%s %d%%\n", kStages[st], st == 2 ? (using_clang ? " (Clang -O2)" : " (TinyCC)") : "",
                        tenth * 10);
            std::fflush(stdout);
            shown_stage = st;
            shown_tenth = tenth;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    worker.join();
    const auto secs = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - t0).count();
    if (!build_err.empty()) {
        std::fprintf(stderr, "Build failed: %s\n", build_err.c_str());
        return false;
    }
    std::printf("%s is built (%lld s).\n", g.title, static_cast<long long>(secs));
    return true;
}

// What Install does with a ROM file, for the launcher and --install alike: check it is a supported release of one of
// the games, then keep a copy in that game's folder. Returns the game, or nullptr with error set.
const ntr::GameDescriptor* keep_rom_copy(const fs::path& picked, const fs::path& data_root, fs::path& kept,
                                         std::string& error, const char* only_game = nullptr) {
    std::error_code ec;
    const std::vector<uint8_t> bytes = read_bytes(picked);
    if (bytes.empty()) {
        error = "Cannot read " + u8(picked);
        return nullptr;
    }
    const auto [matched_game, known] = ntr::game::identify_rom(bytes);
    if (!matched_game || !known || !known->supported) {
        const std::string sha = ntr::to_hex(ntr::sha1(bytes));
        error = "That file is not a supported Phantom Hourglass or Spirit Tracks ROM.\nSHA-1: " + sha;
        return nullptr;
    }
    if (only_game && std::strcmp(matched_game->id, only_game) != 0) {  // (Change ROM: checked before anything is copied)
        error = "That is a " + std::string(matched_game->title) + " ROM. Nothing was changed.";
        return nullptr;
    }
    const fs::path target_dir = data_root / "games" / matched_game->id;
    std::string code = known->game_code ? known->game_code : "";
    for (char& c : code) c = char(std::tolower(static_cast<unsigned char>(c)));
    kept = target_dir / "rom" / (code + ".nds");
    fs::create_directories(kept.parent_path(), ec);
    // (copied beside it first, so a failed copy leaves the old ROM as it was)
    const fs::path part = kept.string() + ".part";
    fs::copy_file(picked, part, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        error = "Copy failed: " + ec.message();
        return nullptr;
    }
    for (const auto& e : fs::directory_iterator(kept.parent_path(), ec))
        if (e.path() != part) fs::remove_all(e.path(), ec);
    fs::rename(part, kept, ec);
    if (ec) {
        error = "Copy failed: " + ec.message();
        return nullptr;
    }
    return matched_game;
}

// Copies the launcher's data into a portable folder (suite_paths.hpp), on a thread, with the build screen's progress bar:
// a ROM and two built games can take a while on a USB stick.
std::string copy_data_with_progress(ntr::launcher::Window& win, const ntr::launcher::View& view, const fs::path& from,
                                    const fs::path& to,
                                    ntr::suite_paths::ExistingFiles existing = ntr::suite_paths::ExistingFiles::Keep) {
    std::atomic<int> pct{0};
    std::atomic<bool> done{false};
    std::string err;
    std::thread worker([&] {
        err = ntr::suite_paths::copy_data(from, to, &pct, existing);
        done = true;
    });
    const uint64_t t0 = SDL_GetTicks();
    while (!done) {
        SDL_Event e;
        while (SDL_PollEvent(&e))
            if (e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                e.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED)
                win.on_resize_event();
        ntr::launcher::BuildProgress bp;
        bp.title = "Making a portable copy";
        bp.stage_label = "Copying games, saves and settings...";
        bp.footer_note = "The copy on this PC stays as it is.";
        bp.stage_index = 2;
        bp.percent = std::clamp(pct.load(), 0, 100);
        bp.elapsed_sec = (SDL_GetTicks() - t0) / 1000;
        bp.cover_png = suite::kSuiteIconData;
        bp.cover_png_size = suite::kSuiteIconDataSize;
        win.render_build_progress(view, bp);
        SDL_Delay(16);
    }
    worker.join();
    return err;
}

// Starts this program again (after Make portable, so it opens on the new data folder) without waiting for it.
bool relaunch_self() {
    const fs::path exe = current_exe_path();
    if (exe.empty()) return false;
    const std::string exe_s = u8(exe);
    const char* argv[] = {exe_s.c_str(), nullptr};
    SDL_Process* p = SDL_CreateProcess(argv, false);
    if (!p) return false;
    SDL_DestroyProcess(p);  // (does not end it: the new launcher runs on its own)
    return true;
}

// Where the game programs packed into this exe are written: <data>/runtime/<this launcher's sha1> (set in main).
fs::path g_runtime_dir;

#ifdef NTR_RUNTIME_PACK
// The one-file Windows release carries PhantomHourglass.exe and SpiritTracks.exe inside PhantomTracks.exe: each is
// written out once per launcher build (a new build gets a new folder, and older builds' folders are removed).
fs::path unpack_runtime_exe(const std::string& name) {
    if (g_runtime_dir.empty()) return {};
    for (int i = 0; i < ntr::kRuntimePackCount; i++) {
        const ntr::RuntimePackEntry& e = ntr::kRuntimePack[i];
        if (name != e.name) continue;
        const fs::path out = g_runtime_dir / name;
        const auto size = uintmax_t(e.end - e.begin);
        std::error_code ec;
        if (fs::is_regular_file(out, ec) && fs::file_size(out, ec) == size) return out;
        fs::create_directories(g_runtime_dir, ec);
        fs::path part = out;
        part += ".part";
        {
            std::ofstream f(part, std::ios::binary | std::ios::trunc);
            f.write(reinterpret_cast<const char*>(e.begin), std::streamsize(size));
            if (!f) return {};
        }
        fs::rename(part, out, ec);
        if (ec) return {};
        for (const auto& d : fs::directory_iterator(g_runtime_dir.parent_path(), ec))
            if (d.path() != g_runtime_dir) fs::remove_all(d.path(), ec);  // (in use: kept, removed next time)
        return out;
    }
    return {};
}
#endif

fs::path find_runtime_exe(const ntr::GameDescriptor& g) {
    const fs::path dir = current_exe_dir();
    const std::string name = exe_filename(g.runtime_exe);
#ifdef NTR_RUNTIME_PACK
    if (const fs::path packed = unpack_runtime_exe(name); !packed.empty()) return packed;
#endif
    std::error_code ec;
    if (fs::is_regular_file(dir / name, ec)) return dir / name;
    const fs::path dev = dir.parent_path() / (std::string("runtime-") + g.id) / name;
    if (fs::is_regular_file(dev, ec)) return dev;
    const fs::path dev_fe = dir.parent_path() / (std::string("runtime-") + g.id) / "frontend" / name;
    if (fs::is_regular_file(dev_fe, ec)) return dev_fe;
    const fs::path dev_rel = dir.parent_path().parent_path() / (std::string("runtime-") + g.id) / name;
    if (fs::is_regular_file(dev_rel, ec)) return dev_rel;
    const fs::path dev_rel_fe = dir.parent_path().parent_path() / (std::string("runtime-") + g.id) / "frontend" / name;
    if (fs::is_regular_file(dev_rel_fe, ec)) return dev_rel_fe;
    return {};
}

int spawn_and_wait(const fs::path& exe, const std::vector<std::string>& args) {
#ifdef _WIN32
    std::wstring cmd = L"\"" + exe.wstring() + L"\"";
    for (const std::string& a : args) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, a.c_str(), -1, nullptr, 0);
        std::wstring wa(n > 0 ? n - 1 : 0, L'\0');
        if (n > 1) MultiByteToWideChar(CP_UTF8, 0, a.c_str(), -1, wa.data(), n);
        cmd += L" \"" + wa + L"\"";
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.wstring().c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        return -1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return int(code);
#else
    const pid_t pid = fork();
    if (pid == 0) {
        std::vector<char*> argv;
        std::string exe_s = u8(exe);
        argv.push_back(exe_s.data());
        std::vector<std::string> copy = args;
        for (auto& s : copy) argv.push_back(s.data());
        argv.push_back(nullptr);
        execvp(exe_s.c_str(), argv.data());
        _exit(127);
    }
    if (pid < 0) return -1;
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

// Starts a game and waits for it, with the player's launch options around its command (launch_options.hpp).
int spawn_game(const fs::path& exe, const std::vector<std::string>& args, const std::string& launch_options) {
    if (ntr::launch_options::kSupported) {
        std::vector<std::string> argv{u8(exe)};
        argv.insert(argv.end(), args.begin(), args.end());
        if (const std::string line = ntr::launch_options::shell_line(launch_options, argv); !line.empty()) {
            std::fprintf(stderr, "launch options: %s\n", ntr::launch_options::clean(launch_options).c_str());
            return spawn_and_wait("/bin/sh", {"-c", line});
        }
    }
    return spawn_and_wait(exe, args);
}

bool copy_legacy_install(const fs::path& src, const fs::path& dst) {
    std::error_code ec;
    if (!fs::is_directory(src, ec)) return false;
    fs::create_directories(dst, ec); if (ec) return false;
    for (const char* sub : {"rom", "saves", "states"}) {
        if (fs::is_directory(src / sub, ec)) {
            fs::create_directories(dst / sub, ec); if (ec) return false;
            fs::copy(src / sub, dst / sub, fs::copy_options::recursive | fs::copy_options::skip_existing, ec);
            if (ec) return false;  // no marker: a failed import can be retried
        }
    }
    if (fs::is_regular_file(src / "settings.ini", ec) && !fs::exists(dst / "settings.ini", ec)) {
        fs::copy_file(src / "settings.ini", dst / "settings.ini", fs::copy_options::skip_existing, ec);
        if (ec) return false;
    }
    std::ofstream(dst / "imported.marker") << "1\n";
    return true;
}

bool is_on(const std::string& v) { return v == "1" || v == "on"; }

int resolve_link_clothes(const std::map<std::string, std::string>& cfg, bool allow_purple) {
    if (auto it = cfg.find("link_clothes"); it != cfg.end() && !it->second.empty()) {
        std::string v = it->second;
        for (char& c : v) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (v == "red" || v == "1") return 1;
        if (v == "blue" || v == "2") return 2;
        if (v == "purple" || v == "3") return allow_purple ? 3 : 0;
    }
    return 0;
}

int resolve_tex_filter(const std::map<std::string, std::string>& cfg) {
    if (auto it = cfg.find("tex_filter"); it != cfg.end() && !it->second.empty()) {
        const std::string& v = it->second;
        if (v == "1" || v == "smooth") return 1;
        if (v == "2" || v == "xbr2") return 2;
        if (v == "3" || v == "xbr3") return 3;
        if (v == "4" || v == "xbr4") return 4;
        if (v == "5" || v == "hq2") return 5;
        if (v == "6" || v == "hq3") return 6;
        if (v == "7" || v == "hq4") return 7;
        return 0;
    }
    if (auto it = cfg.find("textures"); it != cfg.end() && !it->second.empty()) {
        const std::string& v = it->second;
        if (v == "1" || v == "smooth" || v == "2" || v == "sharp") return 1;
        if (v == "3" || v == "xbr") return 2;
    }
    return 0;
}

int resolve_frame_rate(const std::map<std::string, std::string>& cfg) {
    if (auto it = cfg.find("frame_rate"); it != cfg.end() && !it->second.empty()) {
        const std::string& v = it->second;
        if (v == "1" || v == "60") return 1;
        if (v == "2" || v == "120") return 2;
        if (v == "3" || v == "144") return 3;
        if (v == "4" || v == "165") return 4;
        if (v == "5" || v == "240") return 5;
        return 0;
    }
    if (auto it = cfg.find("interpolate"); it != cfg.end() && !it->second.empty()) {
        return is_on(it->second) ? 1 : 0;
    }
    return 0;
}

void erase_scoped_key(const fs::path& shared_ini, const std::vector<fs::path>& game_inis, int scope,
                      const std::string& key) {
    if (scope <= 0) {
        auto sh = ntr::suite_cfg::load_ini(shared_ini);
        if (sh.erase(key) > 0) ntr::suite_cfg::save_ini(shared_ini, sh);
        for (const auto& gp : game_inis) {
            auto gc = ntr::suite_cfg::load_ini(gp);
            if (gc.erase(key) > 0) ntr::suite_cfg::save_ini(gp, gc);
        }
        return;
    }
    const size_t idx = size_t(scope - 1);
    if (idx < game_inis.size()) {
        auto gc = ntr::suite_cfg::load_ini(game_inis[idx]);
        if (gc.erase(key) > 0) ntr::suite_cfg::save_ini(game_inis[idx], gc);
    }
}

std::vector<ntr::launcher::Option> build_options(const std::map<std::string, std::string>& cfg,
                                                 const std::map<std::string, std::string>& shared_cfg,
                                                 bool unpaced_run, int scope,
                                                 const std::string& update_status, const std::string& game_id = "") {
    using ntr::launcher::Category;
    using Kind = ntr::launcher::Option::Kind;
    auto get = [&](const char* k, const char* def) {
        auto it = cfg.find(k);
        return (it != cfg.end() && !it->second.empty()) ? it->second : std::string(def);
    };
    auto get_shared = [&](const char* k, const char* def) {
        auto it = shared_cfg.find(k);
        return (it != shared_cfg.end() && !it->second.empty()) ? it->second : std::string(def);
    };

    const std::string layout = get("layout", "bottom");
    const int layout_idx = layout == "top" ? 1 : layout == "both" ? 2 : layout == "single" ? 3 : layout == "auto" ? 4 : 0;

    // Software or OpenGL: "compute" (the old default) is read as OpenGL; Compute is --renderer compute only.
    const int ren_idx = ntr::renderer_choice::from_setting(get("renderer", "opengl")).gpu ? 1 : 0;
    const bool gpu = ren_idx != 0;
    const std::string scale = get("scale", "4");

    const int scale_idx = scale == "2" ? 0 : scale == "6" ? 2 : scale == "8" ? 3 : 1;

    const int tex_idx = resolve_tex_filter(cfg);
    const bool clothes_purple = game_id != "ph";
    const int clothes_idx = resolve_link_clothes(cfg, clothes_purple);
    const int fr_idx = resolve_frame_rate(cfg);

    const std::string wide = get("wide", "");
    const std::string wide_mode = get("wide_mode", "off");
    int wide_idx = 0;
    if (gpu && (wide.empty() || is_on(wide))) {
        if (wide_mode == "3" || wide_mode == "16:10") wide_idx = 1;
        else if (wide_mode == "1" || wide_mode == "16:9") wide_idx = 2;
        else if (wide_mode == "2" || wide_mode == "21:9") wide_idx = 3;
    }

    const int fps_corner = std::clamp(std::atoi(get("fps_corner", "1").c_str()), 0, 3);
    const int fixes = std::clamp(std::atoi(get("fixes", "0").c_str()), 0, 3);
    const int pad_mode = std::clamp(std::atoi(get("pad_mode", "0").c_str()), 0, 2);

    const std::string lang = get("language", "auto");
    int lang_idx = 0;
    if (lang == "ja") lang_idx = 1;
    else if (lang == "en") lang_idx = 2;
    else if (lang == "fr") lang_idx = 3;
    else if (lang == "de") lang_idx = 4;
    else if (lang == "it") lang_idx = 5;
    else if (lang == "es") lang_idx = 6;

    const int slot_idx = std::clamp(std::atoi(get("slot", "1").c_str()) - 1, 0, 11);
    const int screen_filter_idx = std::clamp(std::atoi(get("screen_filter", "0").c_str()), 0, 10);
    const int filter_strength_idx = std::clamp((std::atoi(get("filter_strength", "100").c_str()) + 5) / 10, 0, 10);
    static constexpr const char* kAudioLayouts[] = {"classic", "stereo", "hrtf", "5.1", "7.1"};
    int audio_mode_idx = 0;  // Off, else audio_layout
    if (get("audio_enhanced", "0") == "1") {
        const std::string layout = get("audio_layout", "stereo");
        audio_mode_idx = layout == "classic" ? 0 : 1;
        for (int i = 1; i < 5; i++)
            if (layout == kAudioLayouts[i]) audio_mode_idx = i;
    }
    const int audio_rate_idx = std::atoi(get("audio_sample_rate", "48000").c_str()) >= 96000 ? 1 : 0;
    const std::string upscaler_val = get("upscaler", "off");
    const int upscaler_idx =
        (upscaler_val == "gsr" || upscaler_val == "GSR" || upscaler_val == "gsr1" || upscaler_val == "2") ? 2
        : (upscaler_val == "fsr" || upscaler_val == "FSR" || upscaler_val == "fsr1" || upscaler_val == "1") ? 1
                                                                                                             : 0;
    const int upscaler_sharpness_idx = std::clamp((std::atoi(get("upscaler_sharpness", "50").c_str()) + 5) / 10, 0, 10);
    const std::string outfit_val = get("link_outfit", "story");
    const int link_outfit_idx = (outfit_val == "green" || outfit_val == "1") ? 1 : (outfit_val == "uniform" || outfit_val == "2") ? 2 : 0;
    static const std::vector<std::string> kPercentSteps = {"0%",  "10%", "20%", "30%", "40%", "50%",
                                                           "60%", "70%", "80%", "90%", "100%"};
    std::vector<std::string> slots;
    for (int s = 1; s <= 12; s++) slots.push_back("Slot " + std::to_string(s));

    (void)get_shared; (void)update_status;

    std::vector<ntr::launcher::Option> opts = {
        // Display
        {"Screen layout", {"Touch", "Top", "Both", "Single", "Auto"}, layout_idx, {true, true, true, true, true}, Kind::Stepper, int(Category::Display), "", "layout"},
        {"Fullscreen", {"Off", "On"}, is_on(get("fullscreen", "0")) ? 1 : 0, {}, Kind::Toggle, int(Category::Display), "", "fullscreen"},
        {"Picture size", {"Fit", "Stretch"}, is_on(get("stretch", "0")) ? 1 : 0, {}, Kind::Stepper, int(Category::Display), "Fill the whole window without black bars", "stretch"},
        {"FPS counter", {"Off", "On"}, is_on(get("fps", "0")) ? 1 : 0, {}, Kind::Toggle, int(Category::Display), "", "fps"},
        {"FPS corner", {"Top left", "Top right", "Bottom left", "Bottom right"}, fps_corner, {}, Kind::Stepper, int(Category::Display), "", "fps_corner"},

        // Graphics
        {"Renderer", {"Software", "OpenGL"}, ren_idx, {true, true}, Kind::Stepper, int(Category::Graphics), "", "renderer"},
        {"Resolution", {"2x", "4x", "6x", "8x"}, scale_idx, {gpu, gpu, gpu, gpu}, Kind::Stepper, int(Category::Graphics), "Internal 3D resolution", "scale"},
        // (texture filtering: the OpenGL renderer only; with Compute or Software no xBR / HQ choices are shown)
        {"Texture filter",
         ren_idx == 1 ? std::vector<std::string>{"Off", "Smooth", "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"}
                      : std::vector<std::string>{"Off", "Smooth"},
         ren_idx == 1 ? tex_idx : 0, ren_idx == 1 ? std::vector<bool>(8, true) : std::vector<bool>{true, false},
         Kind::Stepper, int(Category::Graphics), ren_idx == 1 ? "OpenGL renderer" : "OpenGL renderer only", "tex_filter"},
        {"Link's clothes",
         clothes_purple ? std::vector<std::string>{"Original", "Red", "Blue", "Purple"}
                        : std::vector<std::string>{"Original", "Red", "Blue"},
         gpu ? clothes_idx : 0,
         clothes_purple ? std::vector<bool>{true, gpu, gpu, gpu} : std::vector<bool>{true, gpu, gpu},
         Kind::Stepper, int(Category::Graphics), gpu ? "Multiplayer costume colour" : "OpenGL or Compute renderer only", "link_clothes"},
        {"Picture scaling", {"Sharp pixels", "Smooth"}, is_on(get("smooth", "0")) ? 1 : 0, {}, Kind::Stepper, int(Category::Graphics), "", "smooth"},
        {"Screen filter",
         {"None", "Sharp pixels", "Smooth edges", "CRT", "Scanlines", "LCD Grid", "Handheld Color",
          "LCD + Handheld", "CRT Plus", "Edge Smoothing", "DS Colour"},
         screen_filter_idx, {}, Kind::Stepper, int(Category::Graphics), "Post-process shader on the DS picture", "screen_filter"},
        {"Filter strength", kPercentSteps, filter_strength_idx, {}, Kind::Stepper, int(Category::Graphics),
         "Screen filter effect intensity", "filter_strength"},
        {"Upscaler", {"Off", "FSR", "GSR"}, upscaler_idx, {}, Kind::Stepper, int(Category::Graphics),
         screen_filter_idx != 0 ? "Paused while a Screen filter is active"
                                : "Smooths the jagged edges of a low Resolution. FSR is the one for a PC",
         "upscaler"},
        {"Sharpness", kPercentSteps, upscaler_sharpness_idx, {}, Kind::Stepper, int(Category::Graphics),
         "Upscaler sharpening strength (default 50%)", "upscaler_sharpness"},
        {"3D fixes", {"Off", "Fewer seams", "Stable textures", "Both"}, fixes, {}, Kind::Stepper, int(Category::Graphics), "Reduce polygon seams or texture warp", "fixes"},
        {"Widescreen", {"4:3", "16:10", "16:9", "21:9"}, wide_idx, {true, gpu, gpu, gpu}, Kind::Stepper, int(Category::Graphics), "", "wide"},
        {"3D frame rate", {"Off", "60", "120", "144", "165", "240"}, fr_idx, {}, Kind::Stepper, int(Category::Graphics), "Interpolate 3D motion", "frame_rate"},

        // Controls
        {"Input mode", {"Auto", "Controller", "Touch"}, pad_mode, {}, Kind::Stepper, int(Category::Controls), "Auto is right for keyboard, controller and touch. Touch turns off the pointer and item aiming", "pad_mode"},
        {"Button actions", {"Off", "On"}, get("pad_play", "1") != "0" ? 1 : 0, {}, Kind::Toggle, int(Category::Controls), "Sword, roll, and talk on face buttons", "pad_play"},
        {"Analog stick movement", {"Off", "On"}, is_on(get("stick", "0")) ? 1 : 0, {}, Kind::Toggle, int(Category::Controls), "Move with the left analog stick", "stick"},
        {"Pointer speed", {"Slow", "Normal", "Fast"}, std::clamp(std::atoi(get("pointer_speed", "1").c_str()), 0, 2), {}, Kind::Stepper, int(Category::Controls), "How fast the controller's pointer moves", "pointer_speed"},
        {"Virtual stylus", {"Off", "Fallback", "Always"}, std::clamp(std::atoi(get("virtual_stylus", "1").c_str()), 0, 2), {}, Kind::Stepper, int(Category::Controls), "Controller pointer: never, only where needed, or also by the right stick", "virtual_stylus"},
        {"Choices with D-pad", {"Off", "On"}, get("choice_select", "1") == "0" ? 0 : 1, {}, Kind::Toggle, int(Category::Controls), "Up / Down picks an answer, A chooses it", "choice_select"},
        {"Mouse cursor", {"Show", "Hide while playing"}, is_on(get("mouse_cursor", "0")) ? 1 : 0, {}, Kind::Stepper, int(Category::Controls), "Hide it for a gyro used as a mouse; it stays where you must point", "mouse_cursor"},

        // Game
        {"Firmware language", {"Auto", "Japanese", "English", "French", "German", "Italian", "Spanish"}, lang_idx, {}, Kind::Stepper, int(Category::Game), "", "language"},
        {"Save state slot", slots, slot_idx, {}, Kind::Stepper, int(Category::Game), "", "slot"},

        // Launcher updates live on the Launcher options page, once.

        // Advanced (7)
        {"Dev menu", {"Off", "On"}, is_on(get("dev", "0")) ? 1 : 0, {}, Kind::Toggle, int(Category::Advanced), "Enable in-game Dev menu and test states", "dev"},
        {"Performance log", {"Off", "On"}, is_on(get("perf_log", "0")) ? 1 : 0, {}, Kind::Toggle, int(Category::Advanced), "Write frame timing summary to log", "perf_log"},
        {"Frame pacing (session)", {"60 fps", "Unpaced"}, unpaced_run ? 1 : 0, {}, Kind::Stepper, int(Category::Advanced), "Testing only; not saved across restarts", "unpaced"},
    };
    // The dev sandbox's story saves (save_pack.hpp): only with the Dev menu on; the games list them on their Dev page.
    if (is_on(get("dev", "0")))
        opts.push_back({"Dev saves", {"Import .zip"}, 0, {}, Kind::Action, int(Category::Advanced),
                        "A save pack for the Dev menu's Story saves (both games)", "dev_saves_import"});

    // The vehicles with a controller and the keyboard (vehicle_input.hpp): each game's own; All games shows both.
    if (game_id.empty() || game_id == "st")
        opts.push_back({"Train controls", {"Off", "On"}, get("train_controls", "1") == "0" ? 0 : 1, {}, Kind::Toggle,
                        int(Category::Controls), "Lever, switch and whistle on the controller and keys", "train_controls"});
    if (game_id.empty() || game_id == "st") {  // (the in-game menu's and the phone's train rows too)
        opts.push_back({"Train: stop before reverse", {"Off", "On"}, get("reverse_detent", "1") == "0" ? 0 : 1, {},
                        Kind::Toggle, int(Category::Controls), "Stepping down stops at Stop before reversing", "reverse_detent"});
        opts.push_back({"Train: choose switch ahead", {"Off", "On"}, get("queued_switches", "1") == "0" ? 0 : 1, {},
                        Kind::Toggle, int(Category::Controls), "The switch key picks the next fork's way ahead", "queued_switches"});
    }
    if (game_id.empty() || game_id == "st") {
        opts.push_back({"Link's outfit", {"As in the story", "Green clothes", "Engineer's uniform"},
                        link_outfit_idx, {}, Kind::Stepper, int(Category::Graphics),
                        "Choose what Link wears without changing your save", "link_outfit"});
        opts.push_back({"Phantom Zelda", {"Drawn path (DS)", "Free move", "Direct"},
                        std::clamp(std::atoi(get("zelda_move", "0").c_str()), 0, 2), {}, Kind::Stepper,
                        int(Category::Game), "Draw her path, walk her, or Direct: every order on buttons (USA release)", "zelda_move"});
        opts.push_back({"Train speed", {"Normal", "1.5x", "2x"}, std::clamp(std::atoi(get("train_speed", "0").c_str()), 0, 2),
                        {}, Kind::Stepper, int(Category::Game), "Train speed multiplier while driving (ST)", "train_speed"});
    }
    if (game_id.empty() || game_id == "ph") {
        opts.push_back({"Ship controls", {"Off", "On"}, get("ship_controls", "1") == "0" ? 0 : 1, {}, Kind::Toggle,
                        int(Category::Controls), "Go, stop, jump, cannon and view on the controller and keys", "ship_controls"});
        opts.push_back({"Sailing speed", {"Normal", "1.5x", "2x"}, std::clamp(std::atoi(get("sail_speed", "0").c_str()), 0, 2),
                        {}, Kind::Stepper, int(Category::Game), "Ship speed multiplier while sailing (PH)", "sail_speed"});
        opts.push_back({"Sea camera", {"Normal", "Inverted"}, is_on(get("sea_cam_invert", "0")) ? 1 : 0,
                        {}, Kind::Stepper, int(Category::Game), "Invert sea camera rotation (PH)", "sea_cam_invert"});
        opts.push_back({"Gongoron on buttons", {"Off", "On"}, is_on(get("goron_direct", "0")) ? 1 : 0,
                        {}, Kind::Toggle, int(Category::Game), "LT (R key) swaps with him, B rolls at an enemy (PH)", "goron_direct"});
        opts.push_back({"Rumble", {"Off", "On"}, is_on(get("rumble", "0")) ? 1 : 0,
                        {}, Kind::Toggle, int(Category::Game), "Controller rumble feedback (PH)", "rumble"});
    }
    // (both games: the same rows; Phantom Hourglass's prompt on its USA release only)
    opts.push_back({"Adventure menu", {"Off", "On"}, is_on(get("adventure_menu", "1")) ? 1 : 0,
                    {}, Kind::Toggle, int(Category::Game), "Start opens one menu with tabs (USA)", "adventure_menu"});
    opts.push_back({"Free camera", {"Off", "On"}, is_on(get("free_cam", "0")) ? 1 : 0, {}, Kind::Toggle,
                    int(Category::Game), "On foot, the right stick turns the camera (USA)", "free_cam"});
    // Audio: the in-game tab's rows and order.
    const auto volume = [&](const char* label, const char* key, const char* what) {
        opts.push_back({label, kPercentSteps, std::clamp((std::atoi(get(key, "100").c_str()) + 5) / 10, 0, 10), {},
                        Kind::Slider, int(Category::Audio), what, key});
    };
    volume("Master volume", "master_volume", "Overall game audio volume");
    opts.back().section = "VOLUME";
    volume("Music volume", "music_volume", "The songs only");
    volume("Sound effects volume", "sfx_volume", "Effects, voices, menus, short tunes, the Spirit Flute");
    volume("Low health beep volume", "beep_volume", "The beep while you have few hearts left");
    opts.push_back({"Mute in the background", {"Off", "On"}, is_on(get("mute_background", "0")) ? 1 : 0, {}, Kind::Toggle,
                    int(Category::Audio), "No sound while you use another program", "mute_background"});
    opts.push_back({"Sound output", {"Standard", "Stereo", "Headphones", "5.1", "7.1"}, audio_mode_idx, {}, Kind::Stepper,
                    int(Category::Audio), "Cleaner mixing of the game's own sound; pick what you listen on", "audio_mode"});
    opts.back().section = "MUSIC";
    opts.push_back({"Audio quality", {"48 kHz", "96 kHz"}, audio_rate_idx, {}, Kind::Stepper,
                    int(Category::Audio), "Not with the Standard sound output", "audio_sample_rate"});
    opts.push_back({"Music", {"Original", "Enhanced", "My files"}, std::clamp(std::atoi(get("audio_music", "0").c_str()), 0, 2), {}, Kind::Stepper,
                    int(Category::Audio), "Enhanced: richer songs, made here from your own game while you play. My files: yours, from the my-music folder", "audio_music"});
    // Accessibility: the in-game tab's rows and order.
    if (game_id.empty() || game_id == "ph") {
        opts.push_back({"Auto Puzzle Solve", {"Off", "On"}, is_on(get("auto_puzzles", ntr::kAutoPuzzlesDefault ? "1" : "0")) ? 1 : 0,
                        {}, Kind::Toggle, int(Category::Accessibility), "Touch puzzles solve themselves; off: the pointer (PH)", "auto_puzzles"});
        opts.push_back({"Fishing assist", {"Off", "On"}, is_on(get("fishing_assist", "0")) ? 1 : 0,
                        {}, Kind::Toggle, int(Category::Accessibility), "Hold A to play a hooked fish (PH)", "fishing_assist"});
        opts.push_back({"Auto hourglass", {"Off", "On"}, is_on(get("auto_hourglass", "0")) ? 1 : 0,
                        {}, Kind::Toggle, int(Category::Accessibility), "Draws the Phantom Sphere's hourglass (PH)", "auto_hourglass"});
    }
    if (game_id.empty() || game_id == "st") {
        opts.push_back({"Spirit Flute Auto Blow", {"Off", "On"}, get("auto_blow", "1") == "0" ? 0 : 1, {}, Kind::Toggle,
                        int(Category::Accessibility), "Holding the pipes blows by itself: just slide them", "auto_blow"});
        opts.push_back({"Spirit Flute Auto Duet", {"Off", "On"}, is_on(get("auto_duet", "0")) ? 1 : 0, {}, Kind::Toggle,
                        int(Category::Accessibility), "Plays your part of the Lokomo duets", "auto_duet"});
    }
    opts.push_back({"HD text and menus", {"Off", "On"}, is_on(get("hd_text", "0")) ? 1 : 0, {}, Kind::Toggle, int(Category::Accessibility), "Dialogue in the RocknRoll One font; with OpenGL, also hearts, icons and menus", "hd_text"});
    opts.back().badge = "BETA";
    opts.push_back({"Subtitles", {"Off", "On"}, is_on(get("subtitles", "0")) ? 1 : 0, {}, Kind::Toggle, int(Category::Accessibility), "Mirror top-screen dialogue on touch screen", "subtitles"});
    opts.push_back({"Ship and train hints", {"Off", "On"}, is_on(get("vehicle_hints", "1")) ? 1 : 0, {}, Kind::Toggle, int(Category::Accessibility), "Your buttons beside the ship's and the train's controls", "vehicle_hints"});
    opts.push_back({"Button names in text", {"Off", "On"}, is_on(get("button_text", "0")) ? 1 : 0, {}, Kind::Toggle,
                    int(Category::Accessibility), "The game's stylus instructions name your keys and buttons", "button_text"});
    opts.push_back({"Button icons", {"Off", "On"}, is_on(get("button_icons", "1")) ? 1 : 0, {}, Kind::Toggle,
                    int(Category::Accessibility), "Keys and buttons shown as icons, not names", "button_icons"});
    opts.push_back({"Action prompt", {"Off", "On"}, is_on(get("action_prompt", "0")) ? 1 : 0, {}, Kind::Toggle,
                    int(Category::Accessibility), "Speak / Read / Lift / Open above what A acts on", "action_prompt"});
    opts.push_back({"Prompt style", {"Game bubble", "Smooth bubble", "Dark bubble", "No box"},
                    std::clamp(std::atoi(get("prompt_style", "0").c_str()), 0, 3), {}, Kind::Stepper, int(Category::Accessibility),
                    "How the action prompt looks", "prompt_style"});
    return opts;
}

// The Controller Mapping page's vehicle pages that are a game's own (kept in its settings.ini).
std::vector<ntr::VehicleSet> vehicle_sets(const std::string& game_id) {
    if (game_id == "st") return {ntr::VehicleSet::Train};
    if (game_id == "ph") return {ntr::VehicleSet::Boat, ntr::VehicleSet::Salvage};
    return {};
}

// Settings > Advanced's Launch options row, for the selected game (shared.ini, launch_options.hpp).
ntr::launcher::Option launch_options_row(const std::string& value) {
    ntr::launcher::Option o;
    o.label = "Launch options";
    o.choices = {value.empty() ? "Set..." : "Edit..."};
    o.kind = ntr::launcher::Option::Kind::Text;
    o.category = int(ntr::launcher::Category::Advanced);
    o.sublabel = value.empty() ? "Start the game through another program, e.g. OBS capture" : value;
    o.key = "launch_options";
    o.value = value;
    o.help = "%command% is the game. OBS (obs-vkcapture): obs-gamecapture %command%\n"
             "Run by the shell as typed, each time the game starts. Empty: none.";
    return o;
}

std::vector<std::pair<std::string, std::string>> defaults_for_category(int category, const std::string& game_id = "") {
    using ntr::launcher::Category;
    switch (static_cast<Category>(category)) {
        case Category::Display:
            return {{"layout", "bottom"}, {"fullscreen", "0"}, {"stretch", "0"}, {"fps", "0"}, {"fps_corner", "1"}};
        case Category::Graphics: {
            std::vector<std::pair<std::string, std::string>> defs = {
                {"renderer", "opengl"}, {"scale", "4"}, {"tex_filter", "0"}, {"link_clothes", "original"}, {"smooth", "0"},
                {"screen_filter", "0"}, {"filter_strength", "100"}, {"upscaler", "off"}, {"upscaler_sharpness", "50"},
                {"fixes", "0"}, {"wide", "0"}, {"wide_mode", "1"}, {"frame_rate", "0"},
            };
            if (game_id.empty() || game_id == "st") defs.push_back({"link_outfit", "story"});
            return defs;
        }
        case Category::Audio:
            return {{"master_volume", "100"}, {"music_volume", "100"}, {"sfx_volume", "100"}, {"beep_volume", "100"},
                    {"mute_background", "0"}, {"audio_enhanced", "0"}, {"audio_layout", "stereo"},
                    {"audio_sample_rate", "48000"}, {"audio_music", "0"}};
        case Category::Controls:
            return {{"pad_mode", "0"}, {"pad_play", "1"}, {"stick", "0"}, {"pointer_speed", "1"}, {"virtual_stylus", "1"}, {"choice_select", "1"}, {"mouse_cursor", "0"},
                    {"train_controls", "1"}, {"reverse_detent", "1"}, {"queued_switches", "1"}, {"ship_controls", "1"},
                    {"pad_map", ntr::pad_map_string(ntr::default_button_map())},
                    {"key_map", ntr::key_map_string(ntr::default_button_map())},
                    {"blow_key", "16"}, {"lid_key", "6"}, {"zelda_key", "21"}, {"cursor_key", "0"}, {"center_key", "0"}, {"item_keys", ntr::item_keys_string(ntr::default_button_map())}, {"cursor_pad", "none"}, {"save_pad", "none"}, {"load_pad", "none"}, {"lid_pad", "none"}, {"shout_pad", "none"}, {"center_pad", "none"}};
        case Category::Accessibility: {
            std::vector<std::pair<std::string, std::string>> defs = {
                {"hd_text", "0"}, {"subtitles", "0"}, {"vehicle_hints", "1"}, {"button_text", "0"}, {"button_icons", "1"}, {"action_prompt", "0"},
                {"prompt_style", "0"},
            };
            if (game_id.empty() || game_id == "ph") {
                defs.push_back({"auto_puzzles", ntr::kAutoPuzzlesDefault ? "1" : "0"});
                defs.push_back({"fishing_assist", "0"});
                defs.push_back({"auto_hourglass", "0"});
            }
            if (game_id.empty() || game_id == "st") {
                defs.push_back({"auto_blow", "1"});
                defs.push_back({"auto_duet", "0"});
            }
            return defs;
        }
        case Category::Game: {
            std::vector<std::pair<std::string, std::string>> defs = {
                {"language", "auto"}, {"slot", "1"},
                {"join_screens", "0"},  // (a test without a row: this turns it off where it was left on)
                {"adventure_menu", "1"}, {"free_cam", "0"},
            };
            if (game_id.empty() || game_id == "st") defs.push_back({"zelda_move", "0"}), defs.push_back({"train_speed", "0"});
            if (game_id.empty() || game_id == "ph") {
                defs.push_back({"sail_speed", "0"});
                defs.push_back({"sea_cam_invert", "0"});
                defs.push_back({"goron_direct", "0"});
                defs.push_back({"rumble", "0"});
            }
            return defs;
        }
        case Category::Launcher:
            return {{"update_auto", "1"}};
        case Category::Advanced:
            return {{"dev", "0"}, {"perf_log", "0"}};
        default:
            return {};
    }
}

void build_launch_args(std::vector<std::string>& args, const std::map<std::string, std::string>& cfg,
                       const ntr::GameDescriptor& g, bool unpaced_run, bool continue_flag,
                       const std::string& load_state_path) {
    if (continue_flag) args.push_back("--continue");
    auto it = cfg.find("renderer");
    if (it != cfg.end() && !it->second.empty()) {
        args.push_back("--renderer");
        if (it->second == "software") args.push_back("software");
        else  // (OpenGL, also for a saved "compute")
            args.push_back(std::strcmp(g.id, "st") == 0 ? "opengl" : "gpu");
    }
    it = cfg.find("scale");
    if (it != cfg.end() && (it->second == "2" || it->second == "4" || it->second == "6" || it->second == "8")) {
        args.push_back("--scale");
        args.push_back(it->second);
    }
    const auto wide_it = cfg.find("wide");
    const bool wide_enabled = wide_it == cfg.end() || is_on(wide_it->second);
    it = cfg.find("wide_mode");
    if (wide_enabled && it != cfg.end()) {
        if (it->second == "1" || it->second == "16:9") args.push_back("--wide");
        else if (it->second == "2" || it->second == "21:9") args.push_back("--wide21");
        else if (it->second == "3" || it->second == "16:10") args.push_back("--wide1610");
    }
    if (cfg.count("tex_filter") || cfg.count("textures")) {
        static constexpr const char* kTexArgs[] = {"off", "smooth", "xbr2", "xbr3", "xbr4", "hq2", "hq3", "hq4"};
        const int tf = std::clamp(resolve_tex_filter(cfg), 0, 7);
        args.push_back("--textures");
        args.push_back(kTexArgs[tf]);
    }
    if (cfg.count("link_clothes")) {
        static constexpr const char* kClothesArgs[] = {"original", "red", "blue", "purple"};
        const int lc = std::clamp(resolve_link_clothes(cfg, true), 0, 3);
        args.push_back("--link-clothes");
        args.push_back(kClothesArgs[lc]);
    }
    if (auto sf = cfg.find("screen_filter"); sf != cfg.end() && !sf->second.empty()) {
        args.push_back("--screen-filter");
        args.push_back(sf->second);
    }
    if (auto fs = cfg.find("filter_strength"); fs != cfg.end() && !fs->second.empty()) {
        args.push_back("--filter-strength");
        args.push_back(fs->second);
    }
    if (auto up = cfg.find("upscaler"); up != cfg.end() && !up->second.empty()) {
        args.push_back("--upscaler");
        const std::string& uv = up->second;
        args.push_back((uv == "2" || uv == "gsr" || uv == "GSR" || uv == "gsr1") ? "gsr"
                       : (uv == "1" || uv == "fsr" || uv == "FSR" || uv == "fsr1") ? "fsr"
                                                                                   : "off");
    }
    if (auto us = cfg.find("upscaler_sharpness"); us != cfg.end() && !us->second.empty()) {
        args.push_back("--upscaler-sharpness");
        args.push_back(us->second);
    }
    if (std::strcmp(g.id, "st") == 0) {
        if (auto lo = cfg.find("link_outfit"); lo != cfg.end() && !lo->second.empty()) {
            args.push_back("--link-outfit");
            args.push_back(lo->second);
        }
    }
    if (auto mv = cfg.find("master_volume"); mv != cfg.end() && !mv->second.empty()) {
        args.push_back("--volume");
        args.push_back(mv->second);
    }
    for (const auto& [key, arg] : {std::pair{"music_volume", "--music-volume"}, std::pair{"sfx_volume", "--sfx-volume"},
                                   std::pair{"beep_volume", "--beep-volume"},
                                   std::pair{"mute_background", "--mute-background"}})
        if (auto v = cfg.find(key); v != cfg.end() && !v->second.empty()) args.push_back(arg), args.push_back(v->second);
    if (auto on = cfg.find("audio_enhanced"); on != cfg.end()) {
        const auto layout = cfg.find("audio_layout");
        const std::string l = layout == cfg.end() ? "stereo" : layout->second;
        args.push_back("--audio-mode");
        args.push_back(on->second != "1" || l == "classic" ? "0" : l == "hrtf" ? "2" : l == "5.1" ? "3" : l == "7.1" ? "4" : "1");
    }
    if (auto music = cfg.find("audio_music"); music != cfg.end()) {
        args.push_back("--music");
        args.push_back(music->second);
    }
    if (auto rate = cfg.find("audio_sample_rate"); rate != cfg.end() && !rate->second.empty()) {
        args.push_back("--audio-rate");
        args.push_back(rate->second);
    }
    it = cfg.find("fixes");
    if (it != cfg.end() && !it->second.empty()) {
        args.push_back("--fixes");
        args.push_back(it->second);
    }
    it = cfg.find("language");
    if (it != cfg.end() && !it->second.empty()) {
        args.push_back("--language");
        args.push_back(it->second);
    }
    auto get_on = [&](const char* k) {
        auto f = cfg.find(k);
        return f != cfg.end() && is_on(f->second);
    };
    if (get_on("fullscreen")) args.push_back("--fullscreen");
    if (cfg.count("stretch")) {
        args.push_back("--stretch");
        args.push_back(get_on("stretch") ? "1" : "0");
    }
    if (get_on("hd_text")) args.push_back("--hd-text");
    if (cfg.count("frame_rate") || cfg.count("interpolate")) {
        static constexpr const char* kFrArgs[] = {"off", "60", "120", "144", "165", "240"};
        const int fr = std::clamp(resolve_frame_rate(cfg), 0, 5);
        args.push_back("--frame-rate");
        args.push_back(kFrArgs[fr]);
    }
    if (unpaced_run) args.push_back("--unpaced");
    if (get_on("perf_log")) args.push_back("--perf-log");
    if (g.has_dev_tools && (get_on("dev") || !load_state_path.empty())) args.push_back("--dev");
    if (g.has_dev_tools && !load_state_path.empty()) {
        args.push_back("--load-state");
        args.push_back(load_state_path);
    }
}

// ---- Launcher options (PC-true rows) -------------------
std::vector<std::string> own_wavs(const fs::path& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_regular_file(ec)) continue;
        std::string ext = u8(e.path().extension());
        for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        const std::string name = u8(e.path().filename());
        if (ext != ".wav" || name.empty() || name[0] == '.' || name == "ph.wav" || name == "st.wav") continue;
        gateway::WavInfo info;
        if (gateway::read_wav(e.path(), info) && info.frames) out.push_back(name);
    }
    std::sort(out.begin(), out.end());
    return out;
}
std::string cfg_get(const std::map<std::string, std::string>& m, const std::string& k, const std::string& d = "") {
    auto it = m.find(k);
    return it != m.end() && !it->second.empty() ? it->second : d;
}
// Category 99: drawn by the launcher options screen, never by Settings.
// Music, the continue picture and the background are this game's own; volume and mute shared.
void append_launcher_rows(std::vector<ntr::launcher::Option>& opts,
                          const std::map<std::string, std::string>& shared,
                          const std::map<std::string, std::string>& cfg, const std::string& game,
                          const std::vector<std::string>& files, const std::string& music_help,
                          const std::string& update_status = "", bool two_games = true, bool background = false) {
    using Kind = ntr::launcher::Option::Kind;
    namespace ux = ntr::launcher_ux;
    (void)cfg;
    const auto& tracks = ntr::launcher_tracks::tracks(game);
    const auto choice = ux::parse_music_choice(cfg_get(shared, ux::music_key(game)), tracks, files);
    std::vector<std::string> music = {"Off", "Title theme"};
    for (size_t i = 1; i < tracks.size(); i++)
        music.push_back("Track " + std::to_string(i + 1) + " of " + std::to_string(tracks.size()));
    for (auto& f : files) music.push_back(fs::u8path(f).stem().string());
    std::vector<std::string> volumes;
    for (int i = 0; i <= 10; i++) volumes.push_back(std::to_string(i * 10) + "%");
    const std::string picture = cfg_get(shared, ux::continue_picture_key(game),
                                        cfg_get(shared, "continue_picture", "0"));
    auto row = [&](const std::string& label, std::vector<std::string> choices, int chosen, Kind kind,
                   const std::string& help, const std::string& key, std::vector<bool> enabled = {}) {
        opts.push_back({label, std::move(choices), chosen, std::move(enabled), kind, 99, help, key});
    };
    // Both games first: this page is the launcher's one home, not a per-game
    // menu. Game picture, controls and gameplay are in Game settings only:
    // no second copy here writing a different scope, and no launcher row in
    // the per-game Settings categories.
    if (two_games)  // the same row, key and default as Android; one game stays Original
        row("Home layout", {"Original", "Side by side"},
            ux::clamp_layout(std::atoi(cfg_get(shared, "launcher_layout", std::to_string(ux::kDefaultLayout)).c_str())), Kind::Stepper,
            "Original is the library. Side by side is the two games split by a slanted seam.",
            "launcher_layout");
    if (two_games)
        row("Play the openings (trial)", {"Off", "Logo strip", "Split", "Split, both move"},
            ux::clamp_openings(std::atoi(cfg_get(shared, "launcher_openings", "0").c_str())), Kind::Stepper,
            "Another home page: the opening and the theme of the game you pick. Made once from your own games, in the background.",
            "launcher_openings");
    row("Volume", volumes, std::clamp(std::atoi(cfg_get(shared, "volume", "8").c_str()), 0, 10), Kind::Stepper,
        "Launcher music volume, for both games.", "volume");
    row("Opens on", {"Last played", "Phantom Hourglass", "Spirit Tracks"},
        std::clamp(std::atoi(cfg_get(shared, "start", "0").c_str()), 0, 2), Kind::Stepper,
        "The game chosen when the launcher opens.", "start");
    row("Launch sound", {"Puzzle solved", "Item get", "Small item", "Heart container", "Gem", "Off"},
        ux::launch_row_choice(std::atoi(cfg_get(shared, "launcher_sounds", "0").c_str()),
                              std::atoi(cfg_get(shared, "launch_sound", "0").c_str())),
        Kind::Stepper,
        "On Play, Start and Resume only, from that game's own ROM, in memory only. The game starts when it ends.",
        "launch_sound");
    row("Intro motion", {"Full", "Fade only"}, cfg_get(shared, "splash_fade", "0") != "0" ? 1 : 0, Kind::Stepper,
        "Plays every time the launcher opens. Any button skips it.", "splash_fade");
    row("Replay intro", {"Play it"}, 0, Kind::Action,
        "The opening intro again. The music does not restart.", "replay_intro");
    // This game only: its music, continue picture and background.
    row("Music", music, ux::music_row_index(choice, tracks, files), Kind::Stepper, music_help, "ov_music");
    row("Continue picture", {"Scene", "Picture"}, picture != "0" ? 1 : 0, Kind::Stepper,
        "For this game: where you left off, or its own picture. Anyone who opens this can see it.",
        "ov_continue_picture");
    row("Background", {"The game's own", "Your picture"}, background ? 1 : 0, Kind::Stepper,
        "For this game: a PNG or JPG of your own, shown before the game's own and the continue picture. The game's own removes it.",
        "ov_background");
    // Updates.
    row("Check automatically", {"Off", "On"}, cfg_get(shared, "update_auto", "1") != "0" ? 1 : 0, Kind::Toggle,
        "Check GitHub releases every 6 hours.", "update_auto");
    row("Check for updates", {"Check now"}, 0, Kind::Action, update_status, "check_updates");
}

// The colour in the middle of the home panel of one screenshot.
std::array<int, 3> centre_of(const fs::path& png) {
    std::array<int, 3> px{-1, -1, -1};
    if (SDL_Surface* raw = SDL_LoadPNG(u8(png).c_str())) {
        if (SDL_Surface* surf = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32)) {
            auto* q = (uint8_t*)surf->pixels + 330 * surf->pitch + 578 * 4;
            px = {q[0], q[1], q[2]};
            SDL_DestroySurface(surf);
        }
        SDL_DestroySurface(raw);
    }
    return px;
}

// Headless screenshots of synthetic states: no data root, updater, music or
// ROM is touched. Run with dummy video and the software renderer.
// With --data-dir as well, both layouts with the art of the ROMs there
// (only read; the art is made in `dir`) in every painting, window shape and
// state, and how long each took, in the terminal.
int run_screenshots(ntr::launcher::Window& win, const fs::path& dir, const fs::path& roms) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    auto make = [&](int sel, bool ph_ready = true) {
        ntr::launcher::View v;
        v.app_name = "Phantom Tracks"; v.version = NTR_BUILD_LABEL;
        v.suite_settings = true; v.selected_game = sel; v.has_controls = true;
        v.mark_png = suite::kMarkData; v.mark_png_size = suite::kMarkDataSize;
        v.suite_icon_png = suite::kSuiteIconData; v.suite_icon_png_size = suite::kSuiteIconDataSize;
        v.music_hint = [] { return 1; };
        const struct { const char* id; const char* title; } games[2] = {
            {"ph", "Phantom Hourglass"}, {"st", "Spirit Tracks"}};
        for (int i = 0; i < 2; i++) {
            ntr::launcher::GameEntry g;
            g.id = games[i].id; g.title = games[i].title;
            g.accent = i == 0 ? 0x22B8CF : 0xF0BE5C;
            g.installed = i == 1 || ph_ready; g.can_play = g.installed; g.has_save = true;
            g.resume_time = i == 0 && ph_ready ? "2026-12-13 21:41" : "";
            g.game_line = g.installed ? "Built (12 MB)" : "Not installed";
            g.rom_path = std::string("C:\\Users\\you\\AppData\\Roaming\\PhantomTracks\\games\\") + g.id +
                         (i == 0 ? "\\rom\\azee.nds" : "\\rom\\bkie.nds");
            g.saves_path = std::string("C:\\Users\\you\\AppData\\Roaming\\PhantomTracks\\games\\") + g.id + "\\saves\\";
            g.rom_line = i == 0 ? "azee.nds, 64 MB" : "bkie.nds, 128 MB";
            v.games.push_back(g);
        }
        v.title = v.games[size_t(sel)].title;
        v.accent = v.games[size_t(sel)].accent;
        v.can_play = v.games[size_t(sel)].can_play;
        v.resume_time = v.games[size_t(sel)].resume_time;
        v.rom_line = v.games[size_t(sel)].rom_line;
        v.game_line = v.games[size_t(sel)].game_line;
        v.data_dir = "C:\\Users\\you\\AppData\\Roaming\\PhantomTracks\\games\\" + v.games[size_t(sel)].id;
        std::map<std::string, std::string> shared, cfg;
        v.options = build_options(cfg, shared, false, 0, "");
        append_launcher_rows(v.options, shared, cfg, games[sel].id, {},
                             "From your ROM. For your own, put 16 bit .wav files in the music folder.");
        return v;
    };
    int ok = 0, n = 0;
    auto shot = [&](ntr::launcher::View v, int page, const char* name, double t = -1, bool fade = false, int cat = -1,
                    int mode = -1, int edit = -1) {
        n++; ok += win.capture(v, page, u8(dir / name), t, fade, cat, 1280, mode, edit) ? 1 : 0;
    };
    shot(make(0), 0, "home-ph.png");
    shot(make(1), 0, "home-st.png");
    shot(make(0, false), 0, "home-no-rom.png");
    { auto v = make(0); v.update_available = true; v.update_banner = "Update available"; shot(v, 0, "home-update.png"); }
    shot(make(0), 4, "game-ph.png");
    shot(make(1), 4, "game-st.png");
    // The longest lines: a D-pad patched ROM's note, a long file name, a long message.
    for (const bool long_name : {false, true}) {
        auto v = make(0);
        v.games[0].rom_note = ntr::kDpadPatchedNote;
        if (long_name) v.games[0].rom_line = "Legend_of_Zelda_The_-_Phantom_Hourglass_(USA)_(En,Fr,Es)_dump_2026.nds, 64 MB";
        v.rom_note = v.games[0].rom_note, v.rom_line = v.games[0].rom_line;
        const std::string end = long_name ? "-long.png" : ".png";
        shot(v, 0, ("note-home" + end).c_str());
        shot(v, 4, ("note-game" + end).c_str());
        shot(v, 1, ("note-files" + end).c_str(), -1, false, int(ntr::launcher::Category::Games));
    }
    { auto v = make(0);
      v.toast = "This is not a ROM of Phantom Hourglass or Spirit Tracks that can be used here: the file's game code and "
                "checksum do not match any known release. Choose your own unpatched dump of the USA or Europe game.";
      shot(v, 1, "message-long.png", -1, false, int(ntr::launcher::Category::Games)); }
    shot(make(0), 5, "options-ph.png");
    shot(make(1), 5, "options-st.png");
    shot(make(0), 1, "settings-display.png", -1, false, int(ntr::launcher::Category::Display));
    shot(make(0), 1, "settings-graphics.png", -1, false, int(ntr::launcher::Category::Graphics));
    shot(make(0), 1, "settings-audio.png", -1, false, int(ntr::launcher::Category::Audio));
    shot(make(0), 1, "settings-controls.png", -1, false, int(ntr::launcher::Category::Controls));
    shot(make(0), 1, "settings-accessibility.png", -1, false, int(ntr::launcher::Category::Accessibility));
    shot(make(0), 1, "settings-gameplay.png", -1, false, int(ntr::launcher::Category::Game));
    shot(make(0), 1, "settings-files.png", -1, false, int(ntr::launcher::Category::Games));
    shot(make(0), 1, "settings-advanced.png", -1, false, int(ntr::launcher::Category::Advanced));
    for (const bool open : {false, true}) {  // Linux's Launch options: its row, and its text field
        auto v = make(1);
        v.options.push_back(launch_options_row("obs-gamecapture %command%"));
        shot(v, 1, open ? "launch-options-edit.png" : "launch-options.png", -1, false, int(ntr::launcher::Category::Games), -1,
             open ? int(v.options.size()) - 1 : -1);
    }
    shot(make(0), 2, "about.png");
    {
        auto v = make(0);
        ntr::launcher::BossRushLauncherModel br;
        br.refresh(dir / "_br_shot_empty", dir / "_br_shot_empty", true, true, true, true);
        v.boss_rush = &br;
        shot(v, 6, "boss-rush.png");
    }
    // The Kenney controller map: both presets on their own pad, a custom map on the pad it is closest to
    // (a letter on the dpad, L unbound and showing its physical fallback), and the two vehicle pages.
    { auto v = make(0); v.buttons = ntr::xbox_button_map(); v.vehicle_pages = true;
      shot(v, 3, "controller-xbox.png", -1, false, -1, 0); }
    { auto v = make(0); v.buttons = ntr::nintendo_button_map(); v.vehicle_pages = true;
      shot(v, 3, "controller-nintendo.png", -1, false, -1, 0); }
    { auto v = make(0); v.vehicle_pages = true;
      v.buttons.pad[ntr::kDsA] = ntr::kPadUp; v.buttons.pad[ntr::kDsUp] = ntr::kPadSouth;
      v.buttons.pad[ntr::kDsL] = ntr::kPadNone; shot(v, 3, "controller-custom.png", -1, false, -1, 0); }
    { auto v = make(0); v.buttons = ntr::nintendo_button_map(); v.vehicle_pages = true;
      v.buttons.pad[ntr::kDsL] = ntr::kPadNone; shot(v, 3, "controller-custom-nintendo.png", -1, false, -1, 0); }
    { auto v = make(1); v.vehicle_pages = true; shot(v, 3, "controller-train.png", -1, false, -1, 1); }
    { auto v = make(0); v.vehicle_pages = true; shot(v, 3, "controller-boat.png", -1, false, -1, 2); }
    { auto v = make(0); v.vehicle_pages = true; shot(v, 3, "controller-salvage.png", -1, false, -1, 3); }
    { auto v = make(0); v.vehicle_pages = true; v.item_keys[0] = {30, 31, 32, 0, 0, 0, 0}; v.item_keys[1][3] = 30;
      shot(v, 3, "controller-items.png", -1, false, -1, 4); }
    { auto v = make(0); v.vehicle_pages = true;  // (the arm with its own buttons; the swap and the blow moved)
      v.vehicle_binds[2] = ntr::salvage_binds(v.vehicle_binds[2], v.buttons);
      ntr::bind_vehicle_pad(v.vehicle_binds[2], ntr::VehicleSet::Salvage, 2, ntr::kPadLeftStick);
      shot(v, 3, "controller-salvage-own.png", -1, false, -1, 3); }
    { auto v = make(0); v.vehicle_pages = true; ntr::bind_pad(v.buttons, ntr::kSlotBlow, ntr::kPadNorth);
      ntr::bind_pad(v.buttons, ntr::kSlotSwap, ntr::kPadUp); shot(v, 3, "controller-moved.png", -1, false, -1, 0); }
    shot(make(0, false), 4, "game-no-rom.png");
    { auto v = make(0); v.launcher_layout = 1; shot(v, 0, "side-by-side-ph.png"); }
    { auto v = make(1); v.launcher_layout = 1; shot(v, 0, "side-by-side-st.png"); }
    { auto v = make(0, false); v.launcher_layout = 1; shot(v, 0, "side-by-side-no-rom.png"); }
    { auto v = make(1, false); v.launcher_layout = 1; shot(v, 0, "side-by-side-one-rom.png"); }
    { auto v = make(0); v.launcher_layout = 1; v.update_available = true; v.update_banner = "Update available";
      shot(v, 0, "side-by-side-update.png"); }
    { auto v = make(1); v.games[1].old_build = true; shot(v, 0, "home-old-build.png"); }
    { auto v = make(0); v.launcher_layout = 1; v.games[0].old_build = true; shot(v, 0, "side-by-side-old-build.png"); }
    { auto v = make(0); v.launcher_layout = 1; shot(v, 0, "side-by-side-splash.png", 2.7); }
    { auto v = make(1); v.launcher_layout = 1; v.games[1].resume_time = "2026-12-13 21:41";
      shot(v, 0, "side-by-side-st-resume.png"); }
    { auto v = make(1); v.launcher_layout = 1; v.games[1].installed = false; v.games[1].can_play = false;
      shot(v, 0, "side-by-side-st-no-rom.png"); }
    { auto v = make(0); v.launcher_layout = 1; n++;
      ok += win.capture(v, 0, u8(dir / "side-by-side-wide.png"), -1, false, -1, 1600) ? 1 : 0; }
    shot(make(0), 0, "splash-0.7.png", 0.7);
    shot(make(0), 0, "splash-1.9.png", 1.9);
    shot(make(0), 0, "splash-2.7.png", 2.7);
    shot(make(0), 0, "splash-reduced.png", 0.6, true);
    // The continue-picture bug, proven on pixels: the same window, the same
    // resume.png path, a new picture written over it (what quitting a game
    // does) must show the new picture with no restart, and a corrupt file
    // must fall back to the scene instead of sticking.
    bool proof = false;
    {
        const fs::path fixture = dir / "continue-fixture.png";
        auto write_fixture = [&](int r, int g, int b, int stamp_s) {
            SDL_Surface* surf = SDL_CreateSurface(256, 384, SDL_PIXELFORMAT_RGBA32);
            if (!surf) return false;
            SDL_FillSurfaceRect(surf, nullptr, SDL_MapSurfaceRGB(surf, Uint8(r), Uint8(g), Uint8(b)));
            const SDL_Rect top{0, 192, 256, 28}, bottom{0, 356, 256, 28};
            SDL_FillSurfaceRect(surf, &top, SDL_MapSurfaceRGB(surf, 245, 245, 245));
            SDL_FillSurfaceRect(surf, &bottom, SDL_MapSurfaceRGB(surf, 10, 10, 16));
            const bool saved = SDL_SavePNG(surf, u8(fixture).c_str());
            SDL_DestroySurface(surf);
            std::error_code e;
            fs::last_write_time(fixture, fs::file_time_type::clock::now() + std::chrono::seconds(stamp_s), e);
            return saved;
        };
        auto centre = [&](const char* name) { return centre_of(dir / name); };
        auto with_picture = [&] {
            auto v = make(0);
            v.games[0].continue_picture = true;
            v.games[0].resume_picture = u8(fixture);
            v.games[0].resume_bottom_half = true;
            return v;
        };
        const bool a = write_fixture(205, 45, 40, 0);
        shot(with_picture(), 0, "continue-before.png");
        const bool b = write_fixture(35, 80, 220, 5);  // same path, new mtime and content
        shot(with_picture(), 0, "continue-after.png");
        { std::ofstream f(fixture, std::ios::binary); f << "not a png"; }
        fs::last_write_time(fixture, fs::file_time_type::clock::now() + std::chrono::seconds(10), ec);
        shot(with_picture(), 0, "continue-corrupt.png");
        const auto p0 = centre("continue-before.png"), p1 = centre("continue-after.png"),
                   p2 = centre("continue-corrupt.png");
        proof = a && b && p0[0] > p0[2] + 80 && p1[2] > p1[0] + 80 && !(p2[2] > p2[0] + 80);
        std::fprintf(stderr, "continue picture proof: before %d,%d,%d after %d,%d,%d corrupt %d,%d,%d -> %s\n",
                     p0[0], p0[1], p0[2], p1[0], p1[1], p1[2], p2[0], p2[1], p2[2], proof ? "PASS" : "FAIL");
    }
    {   // The player's own background: chosen and removed again, in every place that shows a game's picture.
        const fs::path from = dir / "background-source.png", own = dir / "background-game";
        SDL_Surface* surf = SDL_CreateSurface(1920, 1080, SDL_PIXELFORMAT_RGBA32);
        bool made = surf != nullptr;
        for (int x = 0; surf && x < 1920; x += 120) {
            const SDL_Rect band{x, 0, 120, 1080};
            SDL_FillSurfaceRect(surf, &band, SDL_MapSurfaceRGB(surf, 30, Uint8(110 + x / 16), 60));
        }
        made = made && SDL_SavePNG(surf, u8(from).c_str());
        SDL_DestroySurface(surf);
        made = made && ntr::launcher_background::import_picture(from, own).empty();
        auto with_background = [&](int sel, int layout) {
            auto v = make(sel);
            v.launcher_layout = layout;
            v.games[0].background = u8(ntr::launcher_background::file(own));
            for (auto& o : v.options) if (o.key == "ov_background" && sel == 0) o.chosen = 1;
            return v;
        };
        shot(with_background(0, 0), 0, "background-home.png");
        shot(with_background(1, 0), 0, "background-other-card.png");
        shot(with_background(0, 0), 4, "background-game.png");
        shot(with_background(0, 0), 5, "background-options.png");
        shot(with_background(0, 1), 0, "background-side-by-side.png");
        const auto on = centre_of(dir / "background-home.png");
        made = made && ntr::launcher_background::remove(own);
        shot(with_background(0, 0), 0, "background-gone.png");  // the file is missing: the scene again
        const auto gone = centre_of(dir / "background-gone.png");
        const bool good = made && on[1] > on[0] + 50 && on[1] > on[2] + 50 && gone != on;
        std::fprintf(stderr, "background proof: own %d,%d,%d gone %d,%d,%d -> %s\n", on[0], on[1], on[2], gone[0], gone[1],
                     gone[2], good ? "PASS" : "FAIL");
        proof = proof && good;
    }
    if (!roms.empty()) {
        using Clock = std::chrono::steady_clock;
        const auto since = [](Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); };
        std::array<ntr::launcher::RomArt::Want, 2> want;
        const auto games = ntr::game::registry();
        for (size_t i = 0; i < games.size() && i < 2; i++)
            want[i] = {games[i].id, kept_rom(roms / "games" / games[i].id, games[i]), dir / "art" / games[i].id, 0, true};
        struct Shape { const char* name; int w, h; };
        static constexpr Shape kShapes[] = {{"1920x1080", 1920, 1080}, {"1280x800", 1280, 800}, {"1024x768", 1024, 768},
                                            {"2560x1080", 2560, 1080}, {"854x480", 854, 480}};
        const auto art_shot = [&](const ntr::launcher::RomArt& art, int sel, const std::string& name, const Shape& s,
                                  const std::function<void(ntr::launcher::View&)>& change = {}, int page = 0) {
            auto v = make(sel);
            v.launcher_layout = 1;
            v.rom_art = [&art](int game) { return art.shown(game); };
            if (change) change(v);
            n++;
            ok += win.capture(v, page, u8(dir / (name + "-" + s.name + ".png")), -1, false, -1, s.w, -1, -1, s.h) ? 1 : 0;
        };
        // (the worker as the launcher has it: until `ready` says so, at most two minutes)
        const auto wait = [](const std::function<bool()>& ready) {
            for (int i = 0; i < 12000 && !ready(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return ready();
        };
        const auto fine = [&](const ntr::launcher::RomArt& art) {
            return wait([&] { return (want[0].rom.empty() || art.shown(0).fine) && (want[1].rom.empty() || art.shown(1).fine); });
        };
        // Every painting of both games, in their turns (as many openings as the game with the most of them has).
        const auto count = [](const char* game) { return int(ntr::launcher_art::paintings(game).size()); };
        for (int turn = 0; turn < std::max(count("ph"), count("st")); turn++) {
            want[0].turn = turn % count("ph"), want[1].turn = turn % count("st");
            ntr::launcher::RomArt art;
            auto t = Clock::now();
            art.ensure(want, 0);
            if (turn == 0) {  // given up in the middle, then from the start again
                const bool came = wait([&] { return !art.shown(0).empty() || want[0].rom.empty(); });
                std::fprintf(stderr, "art: plain picture after %.2f s%s\n", since(t), came ? "" : " (none)");
                art_shot(art, 0, "art-before", kShapes[0]);
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                t = Clock::now();
                art.stop();
                std::fprintf(stderr, "art: stopped in %.3f s\n", since(t));
                t = Clock::now();
                art.ensure(want, 0);
            }
            proof = fine(art) && proof;
            std::fprintf(stderr, "art: paintings %d of Phantom Hourglass and %d of Spirit Tracks ready after %.2f s\n",
                         want[0].turn + 1, want[1].turn + 1, since(t));
            for (const Shape& s : kShapes) {
                art_shot(art, 0, "art-" + std::to_string(turn + 1) + "-ph", s);
                art_shot(art, 1, "art-" + std::to_string(turn + 1) + "-st", s);
            }
            for (int game = 0; game < 2; game++) {
                const auto original = [](auto& v) { v.launcher_layout = 0; };
                const std::string of = std::to_string(turn + 1) + (game ? "-st" : "-ph");
                art_shot(art, game, "original-" + of, kShapes[0], original);
                art_shot(art, game, "original-details-" + of, kShapes[0], original, 4);
                // A game's own program, without the other: its launcher has one game and no list of them.
                art_shot(art, game, "one-game-" + of, kShapes[0], [&](auto& v) {
                    v.suite_settings = false, v.games.clear(), v.art = game;
                    v.rom_art = [&art, game](int) { return art.shown(game); };
                });
            }
            if (turn) continue;
            for (const Shape& s : kShapes)
                art_shot(art, 0, "original", s, [](auto& v) { v.launcher_layout = 0; });
            art_shot(art, 0, "art-update", kShapes[0], [](auto& v) { v.update_available = true; v.update_banner = "Update available"; });
            art_shot(art, 0, "art-continue-picture", kShapes[0], [&](auto& v) {
                v.games[0].continue_picture = true, v.games[0].resume_picture = u8(dir / "home-ph.png");
            });
            art_shot(art, 0, "art-own-background", kShapes[0], [&](auto& v) { v.games[0].background = u8(dir / "home-st.png"); });
            for (size_t only = 0; only < 2; only++) {
                auto one = want;
                one[1 - only].rom.clear();
                ntr::launcher::RomArt alone;
                alone.ensure(one, 0);
                wait([&] { return alone.shown(int(only)).fine != nullptr; });
                art_shot(alone, int(only), std::string("art-only-") + one[only].game, kShapes[0]);
                art_shot(alone, int(only), std::string("original-only-") + one[only].game, kShapes[0], [](auto& v) { v.launcher_layout = 0; });
            }
        }
        {
            want[0].turn = want[1].turn = 0;
            ntr::launcher::RomArt art;
            const auto t = Clock::now();
            art.ensure(want, 0);
            proof = fine(art) && proof;
            std::fprintf(stderr, "art: kept pictures read after %.3f s\n", since(t));
        }
    }
    std::fprintf(stderr, "screenshots %d/%d\n", ok, n);
    return ok == n && proof ? 0 : 1;
}

#ifdef _WIN32
// PhantomTracks.exe is a windowed program, so Windows starts it with no console of its own. When a terminal option has
// something to say, it goes to the console the program was started from (cmd, PowerShell), unless the output was
// redirected to a file or a pipe, which is kept.
void attach_parent_console() {
    static bool attached = false;
    if (attached) return;
    attached = true;
    const auto has = [](DWORD which) {
        const HANDLE h = GetStdHandle(which);
        return h != nullptr && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN;
    };
    const bool out_ok = has(STD_OUTPUT_HANDLE), err_ok = has(STD_ERROR_HANDLE);
    if ((out_ok && err_ok) || !AttachConsole(ATTACH_PARENT_PROCESS)) return;
    FILE* f = nullptr;
    if (!out_ok) freopen_s(&f, "CONOUT$", "w", stdout);
    if (!err_ok) freopen_s(&f, "CONOUT$", "w", stderr);
}
#else
void attach_parent_console() {}
#endif

// --list: each game, and whether it is installed and built for this launcher, for scripts and for bug reports.
int print_game_list(std::span<const ntr::GameDescriptor> games, const fs::path& data_root,
                    const std::string& exe_id) {
    std::printf("Data folder: %s\n", u8(data_root).c_str());
    for (const auto& g : games) {
        const fs::path gdir = data_root / "games" / g.id;
        const fs::path rom = kept_rom(gdir, g);
        const fs::path mod = gdir / "game" / module_filename(g);
        const char* state = rom.empty()                             ? "not installed"
                            : ntr::game_is_current(mod, exe_id)     ? "ready"
                            : fs::exists(mod)                       ? "installed, built by another version (builds on Play)"
                                                                    : "installed, not built yet (builds on Play)";
        std::printf("  %-3s %-22s %s\n", g.id, g.title, state);
    }
    return ntr::launcher_cli::kOk;
}

}  // namespace

int main(int argc, char* argv[]) {
    namespace cli = ntr::launcher_cli;
    const auto games = ntr::game::registry();
    if (games.empty()) return 1;

    std::vector<std::string> ids;
    for (const auto& g : games) ids.push_back(g.id);
    const cli::Options opt = cli::parse(std::vector<std::string>(argv + 1, argv + argc), ids);
    const bool terminal_mode = !opt.error.empty() || opt.mode == cli::Mode::Help || opt.mode == cli::Mode::Version ||
                               opt.mode == cli::Mode::List || opt.mode == cli::Mode::Install ||
                               opt.mode == cli::Mode::Rebuild;
    if (terminal_mode) attach_parent_console();
    if (!opt.error.empty()) {
        std::fprintf(stderr, "PhantomTracks: %s\n\n%s", opt.error.c_str(), cli::usage_text());
        return cli::kUsage;
    }
    if (opt.mode == cli::Mode::Help) {
        std::printf("%s", cli::usage_text());
        return cli::kOk;
    }
    if (opt.mode == cli::Mode::Version) {
        std::printf("Phantom Tracks %s\n", NTR_BUILD_LABEL);
        return cli::kOk;
    }

    // --data-dir, else data/ beside the program with portable.txt (a USB stick, another drive), else per user
    const fs::path program_dir = ntr::suite_paths::program_folder(current_exe_dir(), std::getenv("APPIMAGE"));
    // (made absolute: the game is handed these paths, and a shortcut may start the launcher from anywhere)
    const fs::path cli_data_dir = opt.data_dir.empty() ? fs::path{} : fs::absolute(fs::u8path(opt.data_dir));
    const fs::path per_user_root = suite_default_data_root();
    ntr::suite_paths::DataRoot root = ntr::suite_paths::resolve(cli_data_dir, program_dir, per_user_root);
    std::string portable_error;
    if (root.kind == ntr::suite_paths::RootKind::Portable) {
        std::error_code ec;
        fs::create_directories(root.path, ec);
        if (!fs::is_directory(root.path, ec)) {  // (read-only media: say so, and run from the per-user folder)
            portable_error = "portable.txt is beside the program, but " + u8(root.path) +
                             " cannot be created, so this run uses " + u8(per_user_root) + ".";
            root = {per_user_root, ntr::suite_paths::RootKind::PerUser};
        }
    }
    const fs::path data_root = root.path;
    const bool portable = root.kind == ntr::suite_paths::RootKind::Portable;
    const std::string cli_game = opt.game;
    const bool cli_continue = opt.mode == cli::Mode::Continue;
    const std::string cli_shots = opt.screenshots;
    const std::string exe_id = current_exe_sha1();
    if (!exe_id.empty()) g_runtime_dir = data_root / "runtime" / exe_id.substr(0, 12);
    int selected = 0;
    int settings_scope = 0;  // 0 = All games (shared), 1..N = specific game
    bool unpaced_run = false;
    if (!cli_game.empty()) {
        for (size_t i = 0; i < games.size(); i++)
            if (cli_game == games[i].id) selected = int(i);
    }

    // The terminal options that need no window (they also work over ssh, or on a machine with no display).
    if (terminal_mode && !portable_error.empty()) std::fprintf(stderr, "%s\n", portable_error.c_str());
    if (opt.mode == cli::Mode::List) return print_game_list(games, data_root, exe_id);
    if (opt.mode == cli::Mode::Install) {
        fs::path kept;
        std::string err;
        const ntr::GameDescriptor* g = keep_rom_copy(fs::u8path(opt.rom), data_root, kept, err);
        if (!g) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return cli::kCannotStart;
        }
        const fs::path gdir = data_root / "games" / g->id;
        return build_game_in_terminal(*g, gdir, kept, gdir / "game" / module_filename(*g), exe_id) ? cli::kOk
                                                                                                    : cli::kCannotStart;
    }
    if (opt.mode == cli::Mode::Rebuild) {
        const auto& g = games[size_t(selected)];
        const fs::path gdir = data_root / "games" / g.id;
        const fs::path rom = kept_rom(gdir, g);
        if (rom.empty()) {
            std::fprintf(stderr, "%s is not installed (PhantomTracks --install <rom.nds>)\n", g.title);
            return cli::kCannotStart;
        }
        return build_game_in_terminal(g, gdir, rom, gdir / "game" / module_filename(g), exe_id) ? cli::kOk
                                                                                               : cli::kCannotStart;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO)) return 1;

    // Straight into a game (--game <id> --continue or --start), with the player's settings as Play / Continue passes
    // them. A game that is installed but not built for this version is built first, on the usual progress screen. With
    // no ROM installed, or no game program beside the launcher, the launcher opens on that game instead, as before.
    if (opt.mode == cli::Mode::Continue || opt.mode == cli::Mode::Start) {
        const auto& g = games[size_t(selected)];
        const fs::path gdir = data_root / "games" / g.id;
        const fs::path rom = kept_rom(gdir, g);
        const fs::path mod = gdir / "game" / module_filename(g);
        const fs::path exe = find_runtime_exe(g);
        if (!rom.empty() && !exe.empty()) {
            bool ready = ntr::game_is_current(mod, exe_id);
            if (!ready) {
                ntr::launcher::Window bw("Phantom Tracks", suite::kHdFontData, suite::kHdFontSize);
                ntr::launcher::View bv;
                bv.app_name = "Phantom Tracks";
                bv.version = NTR_BUILD_LABEL;
                bv.selected_game = selected;
                ready = bw.ok() && build_game_with_progress(bw, bv, g, gdir, rom, mod, exe_id);
                if (!ready) {
                    SDL_Quit();
                    return cli::kCannotStart;
                }
            }
            const auto merged = ntr::suite_cfg::merged_for_game(data_root / "shared.ini", gdir / "settings.ini");
            std::vector<std::string> args = {u8(rom), "--no-launcher", "--data-dir", u8(gdir), "--module", u8(mod)};
            build_launch_args(args, merged, g, false, cli_continue, "");
            args.insert(args.end(), opt.game_args.begin(), opt.game_args.end());  // (after --: the player's own)
            const auto sh = ntr::suite_cfg::load_ini(data_root / "shared.ini");
            const auto lo = sh.find(ntr::launch_options::key(g.id));
            const int rc = spawn_game(exe, args, lo != sh.end() ? lo->second : std::string());
            SDL_Quit();
            return rc < 0 ? cli::kCannotStart : rc;
        }
    }

    ntr::launcher::Window win("Phantom Tracks", suite::kHdFontData, suite::kHdFontSize);
    if (!win.ok()) {
        SDL_Quit();
        return 1;
    }
    if (!cli_shots.empty()) { const int rc = run_screenshots(win, fs::u8path(cli_shots), cli_data_dir); SDL_Quit(); return rc; }

    if (!portable_error.empty())
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Portable copy", portable_error.c_str(), nullptr);
    // A new portable copy (an empty data folder) on a PC that has the launcher's data: offer to bring it along.
    // A copy that failed partway left its marker behind, so it is offered again even though games/ exists; the
    // files that did arrive are kept and only the missing ones are copied.
    if (portable && ntr::suite_paths::should_offer_copy(data_root, per_user_root)) {
        const bool again = ntr::suite_paths::copy_incomplete(data_root);
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, again ? "Copy again" : "Copy"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, again ? "Not now" : "Start empty"},
        };
        const std::string msg =
            (again ? "The copy into this portable folder did not finish. Copy the missing games, saves and "
                     "settings from this PC again? The files that did arrive are kept."
                   : "This is a portable copy (portable.txt). Copy your games, saves and settings from this PC into it?") +
            std::string("\n\nFrom: ") + u8(per_user_root) + "\nTo: " + u8(data_root) +
            "\n\nThe copy on this PC stays as it is.";
        const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, "Portable copy", msg.c_str(), 2, buttons,
                                     nullptr};
        int choice = 0;
        if (SDL_ShowMessageBox(&box, &choice) && choice == 1) {
            ntr::launcher::View v;
            v.app_name = "Phantom Tracks";
            const std::string err = copy_data_with_progress(win, v, per_user_root, data_root);
            if (!err.empty()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Portable copy", err.c_str(), nullptr);
        }
    }

    const fs::path shared_ini_path = data_root / "shared.ini";
    if (cli_game.empty()) {  // Opens on: last played, or a named game
        const auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
        const int start = std::clamp(std::atoi(cfg_get(sh, "start", "0").c_str()), 0, 2);
        if (start > 0) selected = std::min(start - 1, int(games.size()) - 1);
        else for (size_t i = 0; i < games.size(); i++) if (cfg_get(sh, "last_played") == games[i].id) selected = int(i);
    }
    std::vector<fs::path> game_inis;
    for (const auto& g : games) game_inis.push_back(data_root / "games" / g.id / "settings.ini");

    // Updater shared state
    // (held by the background check / download threads too, which are detached: they may still be running when the
    // launcher exits, so they share it by pointer and copy everything else they use, never main's locals)
    struct UpdateShared {
        std::mutex mtx;
        ntr::updater::Status status;
    };
    const auto upd = std::make_shared<UpdateShared>();
    auto start_update_check = [&](bool force) {
        {
            std::lock_guard<std::mutex> lk(upd->mtx);
            if (upd->status.state == ntr::updater::State::Checking ||
                upd->status.state == ntr::updater::State::Downloading)
                return;
            if (!force) {
                const auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                if (auto it = sh.find("update_auto"); it != sh.end() && it->second == "0") return;
                if (auto it = sh.find("update_last_check"); it != sh.end()) {
                    const int64_t last = std::atoll(it->second.c_str());
                    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                                            std::chrono::system_clock::now().time_since_epoch())
                                            .count();
                    if (now - last < kUpdateThrottleSec) return;
                }
            }
            upd->status.state = ntr::updater::State::Checking;
            upd->status.message = "Checking for updates...";
        }
        std::thread([upd, shared_ini_path]() {
            std::string err;
            const auto rel = ntr::updater::check_now(NTR_BUILD_LABEL, err);
            const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                                    std::chrono::system_clock::now().time_since_epoch())
                                    .count();
            auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
            sh["update_last_check"] = std::to_string(now);
            ntr::suite_cfg::save_ini(shared_ini_path, sh);

            std::lock_guard<std::mutex> lk(upd->mtx);
            if (!err.empty()) {
                upd->status.state = ntr::updater::State::Error;
                upd->status.message = err;
            } else if (rel) {
                upd->status.state = ntr::updater::State::Available;
                upd->status.release = rel;
                upd->status.message = "Update v" + rel->version + " available";
            } else {
                upd->status.state = ntr::updater::State::UpToDate;
                upd->status.release.reset();
                upd->status.message = "Up to date (" + std::string(NTR_BUILD_LABEL) + ")";
            }
        }).detach();
    };

    start_update_check(false);
    std::string toast_msg;
    ntr::launcher::Music music;
    // The games' pictures from the ROMs: another painting each time the launcher opens, in turn.
    ntr::launcher::RomArt rom_art;
    ntr::launcher::Openings openings;  // a trial, off by default: the games' openings as video
    std::array<int, 2> art_turn{};
    {
        auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
        bool turned = false;
        for (size_t i = 0; i < games.size() && i < 2; i++) {
            const std::string key = std::string("art_turn_") + games[i].id;
            const std::string last = cfg_get(sh, key);
            art_turn[i] = ntr::launcher_art::next_turn(games[i].id, last.empty() ? -1 : std::atoi(last.c_str()));
            if (ntr::launcher_art::paintings(games[i].id).size() < 2 || kept_rom(data_root / "games" / games[i].id, games[i]).empty()) continue;
            sh[key] = std::to_string(art_turn[i]);
            turned = true;
        }
        if (turned) ntr::suite_cfg::save_ini(shared_ini_path, sh);
    }
    bool replay_intro = false;
    bool splash_shown = false;

    ntr::launcher::BossRushLauncherModel boss_rush_model;
    const fs::path br_exe_dir = SDL_GetBasePath() ? fs::path(SDL_GetBasePath()) : fs::current_path();
    for (;;) {
        std::error_code ec;
        const auto shared_cfg = ntr::suite_cfg::load_ini(shared_ini_path);

        ntr::launcher::View view;
        view.app_name = "Phantom Tracks";
        view.version = NTR_BUILD_LABEL;
        view.selected_game = selected;
        view.settings_scope = settings_scope;
        view.suite_settings = true;
        view.suite_icon_png = suite::kSuiteIconData;
        view.suite_icon_png_size = suite::kSuiteIconDataSize;
        view.mark_png = suite::kMarkData;
        view.mark_png_size = suite::kMarkDataSize;
        view.toast = toast_msg;
        toast_msg.clear();

        view.refresh_update = [upd](ntr::launcher::View& v) {
            std::lock_guard<std::mutex> lk(upd->mtx);
            v.launcher_update_status = upd->status.message;
            v.update_available = (upd->status.state == ntr::updater::State::Available ||
                                     upd->status.state == ntr::updater::State::Downloading);
            v.update_downloading = (upd->status.state == ntr::updater::State::Downloading);
            v.update_ready = (upd->status.state == ntr::updater::State::ReadyToInstall);
            v.update_progress = upd->status.progress;
            if (upd->status.release) v.update_banner = "Update v" + upd->status.release->version;
            // The Check for updates row's line was copied when the options were built, so it kept saying
            // "Checking for updates..." until the page was left and built again. It follows the status here.
            for (auto& o : v.options)
                if (o.key == "check_updates") o.sublabel = v.launcher_update_status;
        };
        view.refresh_update(view);

        for (size_t i = 0; i < games.size(); i++) {
            const auto& g = games[i];
            const fs::path gdir = data_root / "games" / g.id;
            const fs::path rom = kept_rom(gdir, g);
            const fs::path mod = gdir / "game" / module_filename(g);
            const fs::path legacy = legacy_pc_data_dir(g);
            const bool has_legacy = !legacy.empty() && fs::is_directory(legacy, ec) &&
                                    !fs::exists(gdir / "imported.marker", ec) &&
                                    (!kept_rom(legacy, g).empty() || fs::is_directory(legacy / "saves", ec));

            ntr::launcher::GameEntry ge;
            ge.id = g.id;
            ge.short_name = g.short_name;
            ge.series = g.series;
            ge.title = g.title;
            ge.subtitle = g.subtitle ? g.subtitle : "";
            ge.art = g.art_id;
            ge.accent = g.accent_rgb;
            ge.installed = !rom.empty();
            ge.can_play = ge.installed && fs::is_regular_file(mod, ec);
            ge.old_build = ge.can_play && !ntr::game_is_current(mod, exe_id);
            if (ge.installed) {
                const uintmax_t sz = fs::file_size(rom, ec) / (1024 * 1024);
                ge.rom_line = u8(rom.filename()) + ", " + std::to_string(sz) + " MB";
                ge.rom_note = ntr::rom_note(
                    rom, [&](std::span<const uint8_t> b) { return ntr::game::find_known_rom_in(g.known_roms, b); });
            }
            if (ge.can_play) {
                const uintmax_t msz = fs::file_size(mod, ec) / (1024 * 1024);
                ge.game_line = ge.old_build ? "Old build: updated before you play" : "Built (" + std::to_string(msz) + " MB)";
            } else {
                ge.game_line = ge.installed ? "Ready to build from ROM" : "Not installed";
            }
            const fs::path resume_path = gdir / "states" / "resume.state";
            if (fs::is_regular_file(resume_path, ec)) {
                ge.resume_time = format_mtime(resume_path);
                auto mt = [](const fs::path& q) { std::error_code e; return int64_t(fs::last_write_time(q, e).time_since_epoch().count() / 10000000); };
                // The PC games write resume.png (both screens) with the state at
                // quit; resume_bottom.png is a current-scale capture no PC build
                // produces yet. Newest current picture wins, so a stale bottom
                // file can never shadow a fresh resume.png. This view is rebuilt
                // from disk after every game, and the texture cache is keyed by
                // the file's stamp, so returning from a game shows the new one.
                const fs::path bottom = gdir / "states" / "resume_bottom.png";
                const fs::path both = gdir / "states" / "resume.png";
                const int which = ntr::launcher_ux::choose_continue_picture(
                    mt(resume_path), fs::is_regular_file(bottom, ec) ? mt(bottom) : -1,
                    fs::is_regular_file(both, ec) ? mt(both) : -1);
                if (which == 1) {
                    ge.resume_picture = u8(bottom);
                } else if (which == 2) {
                    ge.resume_picture = u8(both);
                    ge.resume_bottom_half = true;
                }
            }
            if (fs::is_regular_file(ntr::launcher_background::file(gdir), ec)) ge.background = u8(ntr::launcher_background::file(gdir));
            ge.rom_path = u8(ge.installed ? rom : gdir / "rom" / g.rom_filename);
            ge.saves_path = u8(gdir / "saves") + (u8(gdir).find('\\') != std::string::npos ? "\\" : "/");
            ge.continue_picture = cfg_get(shared_cfg, ntr::launcher_ux::continue_picture_key(g.id),
                                          cfg_get(shared_cfg, "continue_picture", "0")) != "0";
            { std::error_code se; for (const auto& e : fs::directory_iterator(gdir / "saves", se))
                  if (e.is_regular_file(se)) ge.has_save = true; }
            ge.can_import_legacy = has_legacy;
            if (has_legacy) ge.legacy_import_line = u8(legacy);
            view.games.push_back(std::move(ge));
        }
        {
            const bool ph_inst = view.games.size() > 0 && view.games[0].installed;
            const bool ph_play = view.games.size() > 0 && view.games[0].can_play;
            const bool st_inst = view.games.size() > 1 && view.games[1].installed;
            const bool st_play = view.games.size() > 1 && view.games[1].can_play;
            boss_rush_model.refresh(data_root / "games", br_exe_dir, ph_inst, ph_play, st_inst, st_play);
            view.boss_rush = &boss_rush_model;
        }

        const auto& active_desc = games[size_t(selected)];
        const auto& active_ge = view.games[size_t(selected)];
        const fs::path active_dir = data_root / "games" / active_desc.id;
        view.short_name = active_ge.short_name;
        view.series = active_ge.series;
        view.title = active_ge.title;
        view.subtitle = active_ge.subtitle;
        view.art = active_ge.art;
        view.accent = active_ge.accent;
        view.rom_line = active_ge.rom_line;
        view.rom_note = active_ge.rom_note;
        view.game_line = active_ge.game_line;
        view.data_dir = u8(active_dir);
        const bool portable_incomplete = portable && ntr::suite_paths::copy_incomplete(data_root);
        view.portable_line = portable_incomplete
                                 ? "The copy from this PC did not finish: copy the missing files again"
                             : portable ? "On: everything is in " + u8(data_root)
                             : root.kind == ntr::suite_paths::RootKind::CommandLine
                                 ? "Off: --data-dir " + u8(data_root)
                                 : "Off: keep games, saves and settings beside the program (USB stick, other drive)";
        view.can_make_portable = root.kind == ntr::suite_paths::RootKind::PerUser || portable_incomplete;
        view.portable_button = portable_incomplete ? "Copy again" : "Make portable";
        view.resume_time = active_ge.resume_time;
        view.can_play = active_ge.can_play, view.old_build = active_ge.old_build;

        const auto active_merged = ntr::suite_cfg::merged_for_game(shared_ini_path, active_dir / "settings.ini");
        const auto scoped_cfg = (settings_scope == 0)
                                    ? shared_cfg
                                    : ntr::suite_cfg::merged_for_game(shared_ini_path, game_inis[size_t(settings_scope - 1)]);

        view.options = build_options(scoped_cfg, shared_cfg, unpaced_run, settings_scope, view.launcher_update_status,
                                     settings_scope == 0 ? std::string() : std::string(games[size_t(settings_scope - 1)].id));
        for (auto& o : view.options)  // Advanced says selected game: show that game
            if (o.key == "dev" || o.key == "perf_log") o.chosen = is_on(cfg_get(active_merged, o.key.c_str(), "0")) ? 1 : 0;
        if (ntr::launch_options::kSupported)
            view.options.push_back(launch_options_row(cfg_get(shared_cfg, ntr::launch_options::key(active_desc.id))));
        view.has_controls = true;
        view.buttons = ntr::default_button_map();
        // On foot is one map for every game (shared.ini; before it had one, the scope's)
        const auto& foot_cfg = shared_cfg.count("pad_map") ? shared_cfg : scoped_cfg;
        if (auto it = foot_cfg.find("pad_map"); it != foot_cfg.end() && !it->second.empty())
            ntr::parse_pad_map(it->second, view.buttons);
        if (auto it = foot_cfg.find("key_map"); it != foot_cfg.end() && !it->second.empty())
            ntr::parse_key_map(it->second, view.buttons);
        if (auto it = foot_cfg.find("blow_key"); it != foot_cfg.end() && !it->second.empty()) {
            const int sc = std::atoi(it->second.c_str());
            if (sc >= 0 && sc < 512) view.buttons.blow_key = sc;
        }
        if (auto it = foot_cfg.find("lid_key"); it != foot_cfg.end() && !it->second.empty()) {
            const int sc = std::atoi(it->second.c_str());
            if (sc >= 0 && sc < 512) view.buttons.lid_key = sc;
        }
        if (auto it = foot_cfg.find("zelda_key"); it != foot_cfg.end() && !it->second.empty()) {
            const int sc = std::atoi(it->second.c_str());
            if (sc >= 0 && sc < 512) view.buttons.zelda_key = sc;
        }
        if (auto it = foot_cfg.find("cursor_key"); it != foot_cfg.end()) ntr::parse_cursor_key(it->second, view.buttons);
        if (auto it = foot_cfg.find("center_key"); it != foot_cfg.end()) ntr::parse_center_key(it->second, view.buttons);
        for (int slot = ntr::kSlotCursor; slot < ntr::kPadSlots; slot++)
            if (auto it = foot_cfg.find(ntr::optional_pad_id(slot)); it != foot_cfg.end()) ntr::parse_optional_pad(slot, it->second, view.buttons);

        // The Controller Mapping page's Train / Boat / Salvage: Spirit Tracks's and Phantom Hourglass's own settings.ini.
        view.vehicle_pages = false;
        view.item_keys = {};
        for (size_t gi = 0; gi < games.size(); gi++) {
            const auto sets = vehicle_sets(games[gi].id);
            if (sets.empty()) continue;
            view.vehicle_pages = true;
            const auto gcfg = ntr::suite_cfg::load_ini(game_inis[gi]);
            if (auto it = gcfg.find("item_keys"); it != gcfg.end()) {  // (the Items page; one a button has is not taken, as in the game)
                ntr::ButtonMap m = view.buttons;
                ntr::parse_item_keys(it->second, m);
                view.item_keys[std::string(games[gi].id) == "st"] = m.item_key;
            }
            for (const ntr::VehicleSet vs : sets) {
                view.vehicle_binds[size_t(vs)] = ntr::default_vehicle_binds(vs);
                if (auto it = gcfg.find(ntr::vehicle_set_key(vs)); it != gcfg.end() && !it->second.empty())
                    ntr::parse_vehicle_binds(it->second, vs, view.vehicle_binds[size_t(vs)]);
            }
        }

        auto dev_it = active_merged.find("dev");
        view.dev_enabled = (dev_it != active_merged.end() && is_on(dev_it->second));
        if (view.dev_enabled) view.test_states = list_test_states(active_dir);

        // Per-game music: focus change retargets it (the view rebuilds), the
        // old track fades out and the new one in, rendering in the background.
        const auto music_files = own_wavs(data_root / "music");
        const auto& tracks = ntr::launcher_tracks::tracks(active_desc.id);
        const auto choice = ntr::launcher_ux::parse_music_choice(
            cfg_get(shared_cfg, ntr::launcher_ux::music_key(active_desc.id)), tracks, music_files);
        const bool playing = cfg_get(shared_cfg, "playing", cfg_get(shared_cfg, "launcher_music", "1")) != "0";
        const fs::path active_rom = kept_rom(active_dir, active_desc);
        int openings_mode = games.size() == 2 ? ntr::launcher_ux::clamp_openings(std::atoi(cfg_get(shared_cfg, "launcher_openings", "0").c_str())) : 0;
        const bool openings_strip = openings_mode == int(ntr::launcher_ux::OpeningMode::Strip);
        if (!openings_strip && ntr::launcher_ux::clamp_layout(std::atoi(  // (Split is a look of Side by side)
                cfg_get(shared_cfg, "launcher_layout", std::to_string(ntr::launcher_ux::kDefaultLayout)).c_str())) != 1) openings_mode = 0;
        music.set_keep(openings_mode && !openings_strip);
        if (!openings_mode) music.set_waiting(false);
        if (!openings_strip) music.set_hold(false);
        else if (!openings.picked(selected)) music.set_hold(true);  // (the theme begins with the opening)
        music.set_volume(ntr::launcher_ux::volume_gain(
            std::clamp(std::atoi(cfg_get(shared_cfg, "volume", "8").c_str()), 0, 10)));
        {
            ntr::launcher::Music::Want want;
            want.key = std::string(active_desc.id) + "|" + ntr::launcher_ux::format_music_choice(choice, tracks) +
                       (playing ? "|on" : "|off");
            want.rom = active_rom;
            want.cache = data_root / "music" / (std::string(active_desc.id) + ".wav");
            if (!choice.file.empty()) want.file = data_root / "music" / fs::u8path(choice.file);
            else if (choice.track >= 0 && choice.track < int(tracks.size())) want.track = tracks[size_t(choice.track)];
            want.enabled = playing && choice.track >= 0;
            music.ensure(want);  // at t=0, before the splash draws; same key never restarts
        }
        const bool music_none = choice.track < 0 || (choice.file.empty() && active_rom.empty());
        view.music_hint = [&music, music_none, playing] {
            if (music_none || music.status() == ntr::launcher::Music::Status::Failed) return 0;
            if (!playing) return 2;
            return music.status() == ntr::launcher::Music::Status::Making ? 3 : 1;
        };
        if (ntr::launcher_ux::launch_jingle_wanted(
                std::atoi(cfg_get(shared_cfg, "launcher_sounds", "0").c_str()),
                std::atoi(cfg_get(shared_cfg, "launch_sound", "0").c_str()), !active_rom.empty()))
            music.preload_launch(active_rom, active_desc.id,
                                 std::atoi(cfg_get(shared_cfg, "launch_sound", "0").c_str()));
        {
            std::string help = music_files.empty()
                ? "From your ROM. For your own, put 16 bit .wav files in the music folder."
                : "From your ROM, or your own 16 bit .wav files in the music folder.";
            if (playing && choice.track >= 0 && choice.file.empty()) {
                if (music.status() == ntr::launcher::Music::Status::Making) help = "Making it from your ROM. This takes a few seconds.";
                else if (active_rom.empty()) help = "No ROM to take it from. Your own .wav files in the music folder play too.";
                else if (music.status() == ntr::launcher::Music::Status::Failed) help = "This one could not be made from your ROM.";
            }
            append_launcher_rows(view.options, shared_cfg, active_merged, active_desc.id, music_files, help, view.launcher_update_status, games.size() == 2,
                                 !active_ge.background.empty());
        }
        {
            view.splash_fade = cfg_get(shared_cfg, "splash_fade", "0") != "0";
            view.launcher_layout = ntr::launcher_ux::clamp_layout(
                std::atoi(cfg_get(shared_cfg, "launcher_layout", std::to_string(ntr::launcher_ux::kDefaultLayout)).c_str()));
            // Every time the launcher is opened, not first launch only: the
            // old splash_seen key is retired and never read for gating (the
            // value is passed only so the tested rule says so). Skip, reduced
            // motion and the t=0 music above are unchanged; Replay stays as a
            // way to preview the motion setting without reopening.
            if (ntr::launcher_ux::intro_on_open(splash_shown, replay_intro,
                                                cfg_get(shared_cfg, "splash_seen", "0") != "0")) {
                view.splash_pending = true;
                splash_shown = true;
                replay_intro = false;
            }
        }
        const auto make_art = [&] {
            std::array<ntr::launcher::RomArt::Want, 2> want;
            for (size_t i = 0; i < games.size() && i < 2; i++) {
                want[i].game = games[i].id;
                want[i].dir = data_root / "games" / games[i].id;
                want[i].rom = kept_rom(want[i].dir, games[i]);
                want[i].turn = art_turn[i];
                want[i].on = view.games[i].background.empty();
            }
            rom_art.ensure(want, selected);
        };
        make_art();
        view.rom_art = [&rom_art](int game) { return rom_art.shown(game); };
        view.openings = openings_mode;
        view.flat_font = suite_text::kHdFontData;
        {
            std::array<ntr::launcher::Openings::Want, 2> want;
            for (size_t i = 0; openings_mode && i < 2; i++) {
                want[i].game = games[i].id;
                want[i].dir = data_root / "games" / games[i].id;
                want[i].rom = kept_rom(want[i].dir, games[i]);
                want[i].module = want[i].dir / "game" / module_filename(games[i]);
                want[i].exe = [g = games[i]] { return find_runtime_exe(g); };
                want[i].on = view.games[i].can_play && !view.games[i].old_build && view.games[i].background.empty();
            }
            openings.ensure(want, openings_mode);
        }
        if (openings_mode) {
            view.opening = [&openings](int game) { return openings.shown(game); };
            view.openings_play = [&openings, &music, selected](bool home, bool in_use, bool seen) {
                openings.play(home && in_use, selected, seen && music.status() != ntr::launcher::Music::Status::Making);
                music.set_hold(!openings.started());
                music.set_waiting(!in_use);
            };
        }
        const ntr::launcher::Action act = win.run(view);
        if (act != ntr::launcher::Action::SelectGame) openings.play(false, selected, false);
        if (act == ntr::launcher::Action::Rebuild || act == ntr::launcher::Action::Uninstall || act == ntr::launcher::Action::Install)
            openings.stop();  // (it may be using the game's files)
        if (act == ntr::launcher::Action::Quit) break;
        if (act == ntr::launcher::Action::SelectGame) {
            selected = std::clamp(view.selected_game, 0, int(games.size()) - 1);
            continue;
        }
        if (act == ntr::launcher::Action::ToggleMusic) {
            auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
            sh["playing"] = cfg_get(sh, "playing", cfg_get(sh, "launcher_music", "1")) == "0" ? "1" : "0";
            ntr::suite_cfg::save_ini(shared_ini_path, sh);
            continue;
        }
        if (act == ntr::launcher::Action::ChangeScope) {
            settings_scope = std::clamp(view.settings_scope, 0, int(games.size()));
            continue;
        }
        if (act == ntr::launcher::Action::OpenGitHub) {
            SDL_OpenURL(kGitHubUrl);
            continue;
        }
        if (act == ntr::launcher::Action::RestoreDefaults) {
            const std::string scope_gid = settings_scope == 0
                                              ? std::string()
                                              : std::string(games[size_t(settings_scope - 1)].id);
            const auto defs = defaults_for_category(win.active_category(), scope_gid);
            if (!defs.empty()) {
                const int target = win.active_category() == int(ntr::launcher::Category::Advanced) ? selected + 1 : settings_scope;
                ntr::suite_cfg::restore_scoped_keys(shared_ini_path, game_inis, target, defs);
                if (win.active_category() == int(ntr::launcher::Category::Advanced)) {
                    auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                    if (sh.erase(ntr::launch_options::key(active_desc.id))) ntr::suite_cfg::save_ini(shared_ini_path, sh);
                }
                if (win.active_category() == int(ntr::launcher::Category::Graphics)) {
                    erase_scoped_key(shared_ini_path, game_inis, settings_scope, "textures");
                    erase_scoped_key(shared_ini_path, game_inis, settings_scope, "interpolate");
                }
                toast_msg = target > 0 ? "Back to the All games settings" : "Defaults restored";
            }
            continue;
        }
        if (act == ntr::launcher::Action::DownloadUpdate) {
            std::optional<ntr::updater::ReleaseInfo> rel;
            {
                std::lock_guard<std::mutex> lk(upd->mtx);
                if (upd->status.state == ntr::updater::State::Available && upd->status.release) {
                    rel = upd->status.release;
                    upd->status.state = ntr::updater::State::Downloading;
                    upd->status.progress = 0.0f;
                    upd->status.message = "Downloading update...";
                }
            }
            if (rel) {
                std::thread([upd, upd_dir = data_root / "updates", rel = *rel]() {
                    std::string err;
                    const bool ok = ntr::updater::download_release(
                        rel, upd_dir,
                        [&](float p) {
                            std::lock_guard<std::mutex> lk(upd->mtx);
                            upd->status.progress = p;
                        },
                        err);
                    std::lock_guard<std::mutex> lk(upd->mtx);
                    if (ok) {
                        upd->status.state = ntr::updater::State::ReadyToInstall;
                        upd->status.downloaded_file = upd_dir / rel.asset_name;
                        upd->status.message = "Update ready to install";
                    } else {
                        upd->status.state = ntr::updater::State::Error;
                        upd->status.message = err.empty() ? "Download failed" : err;
                    }
                }).detach();
            }
            continue;
        }
        if (act == ntr::launcher::Action::ApplyUpdate) {
            std::optional<ntr::updater::ReleaseInfo> rel;
            fs::path file;
            {
                std::lock_guard<std::mutex> lk(upd->mtx);
                rel = upd->status.release;
                file = upd->status.downloaded_file;
            }
            if (rel) {
                std::string err;
                if (ntr::updater::apply_and_relaunch(*rel, file, err)) {
                    break;
                }
                if (!err.empty()) toast_msg = err;
            }
            continue;
        }
        if (act == ntr::launcher::Action::Changed && win.changed_option >= 0 &&
            size_t(win.changed_option) < view.options.size()) {
            const auto& opt = view.options[size_t(win.changed_option)];
            const int chosen = opt.chosen;
            const std::string& key = opt.key;

            if (key == "dev" || key == "perf_log") {
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, selected + 1, key, std::to_string(chosen));
            } else if (key == "launch_options") {
                auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                if (opt.value.empty()) sh.erase(ntr::launch_options::key(active_desc.id));
                else sh[ntr::launch_options::key(active_desc.id)] = opt.value;
                ntr::suite_cfg::save_ini(shared_ini_path, sh);
            } else if (key == "unpaced") {
                unpaced_run = (chosen == 1);
            } else if (key == "dev_saves_import") {
                std::string err;
                const std::string zip = pick_save_pack_dialog(err);
                if (!zip.empty()) {
                    const ntr::dev::ImportResult r = ntr::dev::import_save_pack_zip(fs::u8path(zip), data_root / "games");
                    if (!r.error.empty()) err = "Dev saves: " + r.error;
                    else toast_msg = "Dev saves: " + std::to_string(r.ph) + " PH and " + std::to_string(r.st) + " ST story saves imported";
                    std::fprintf(stderr, "dev saves: %s -> PH %d, ST %d %s\n", zip.c_str(), r.ph, r.st, r.error.c_str());
                }
                if (!err.empty()) toast_msg = err;
            } else if (key == "check_updates") {
                start_update_check(true);
            } else if (key == "replay_intro") {
                replay_intro = true;
            } else if (key == "ov_music") {
                auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                sh[ntr::launcher_ux::music_key(active_desc.id)] = ntr::launcher_ux::format_music_choice(
                    ntr::launcher_ux::music_choice_for_row(chosen, tracks, music_files), tracks);
                sh["playing"] = "1";  // choosing a track unmutes
                ntr::suite_cfg::save_ini(shared_ini_path, sh);
            } else if (key == "ov_continue_picture") {
                auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                sh[ntr::launcher_ux::continue_picture_key(active_desc.id)] = std::to_string(chosen);
                ntr::suite_cfg::save_ini(shared_ini_path, sh);
            } else if (key == "ov_background") {
                // Your picture asks for the file each time (a cancel changes nothing), The game's own removes the copy.
                const fs::path dir = data_root / "games" / active_desc.id;
                std::string err;
                if (chosen == 0) {
                    if (!ntr::launcher_background::remove(dir)) err = "Could not remove the background.";
                } else if (const std::string picked = pick_picture_dialog(err); !picked.empty()) {
                    err = ntr::launcher_background::import_picture(fs::u8path(picked), dir);
                }
                if (!err.empty()) toast_msg = err;
            } else if (key.rfind("ov_", 0) == 0) {  // this game's own settings.ini, whatever Settings' scope
                const int scope = selected + 1;
                auto write = [&](const std::string& k, const std::string& v) {
                    ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, scope, k, v);
                };
                if (key == "ov_layout") write("layout", chosen == 1 ? "top" : chosen == 2 ? "both" : chosen == 3 ? "single" : chosen == 4 ? "auto" : "bottom");
                else if (key == "ov_scale") { static constexpr const char* v[] = {"2", "4", "6", "8"}; write("scale", v[std::clamp(chosen, 0, 3)]); }
                else if (key == "ov_fps") {
                    write("fps", chosen ? "1" : "0");
                    if (chosen) write("fps_corner", std::to_string(std::clamp(chosen - 1, 0, 3)));
                } else {
                    write(key.substr(3), std::to_string(chosen));
                    if (key == "ov_tex_filter") erase_scoped_key(shared_ini_path, game_inis, scope, "textures");
                    if (key == "ov_frame_rate") erase_scoped_key(shared_ini_path, game_inis, scope, "interpolate");
                }
            } else if (key == "launch_sound") {
                // One row, two stored keys (launcher_ux_logic.hpp): a sound
                // turns sounds on, Off turns them off, so the derived row
                // and the launch gate always read back what was chosen.
                auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                const int c = ntr::launcher_ux::clamp_launch_sound(chosen);
                sh["launch_sound"] = std::to_string(c);
                sh["launcher_sounds"] = c == ntr::launcher_ux::kLaunchOff ? "0" : "1";
                ntr::suite_cfg::save_ini(shared_ini_path, sh);
            } else if (key == "volume" || key == "start" || key == "splash_fade" || key == "launcher_layout" ||
                       key == "launcher_openings") {
                auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                sh[key] = std::to_string(chosen);
                ntr::suite_cfg::save_ini(shared_ini_path, sh);
            } else if (key == "update_auto") {
                auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                sh["update_auto"] = (chosen == 1) ? "1" : "0";
                ntr::suite_cfg::save_ini(shared_ini_path, sh);
            } else if (key == "layout") {
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "layout",
                                                 chosen == 1 ? "top" : chosen == 2 ? "both" : chosen == 3 ? "single" : chosen == 4 ? "auto" : "bottom");
            } else if (key == "renderer") {
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "renderer",
                                                 chosen == 0 ? "software" : "opengl");
            } else if (key == "scale") {
                static constexpr const char* kScales[] = {"2", "4", "6", "8"};
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "scale",
                                                 kScales[std::clamp(chosen, 0, 3)]);
            } else if (key == "wide") {
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "wide",
                                                 chosen != 0 ? "1" : "0");
                if (chosen == 1)
                    ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "wide_mode", "3");
                else if (chosen == 2)
                    ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "wide_mode", "1");
                else if (chosen == 3)
                    ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "wide_mode", "2");
            } else if (key == "link_clothes") {
                static constexpr const char* kClothes[] = {"original", "red", "blue", "purple"};
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "link_clothes",
                                                 kClothes[std::clamp(chosen, 0, 3)]);
            } else if (key == "language") {
                static constexpr const char* kLangs[] = {"auto", "ja", "en", "fr", "de", "it", "es"};
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "language",
                                                 kLangs[std::clamp(chosen, 0, 6)]);
            } else if (key == "slot") {
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "slot",
                                                 std::to_string(std::clamp(chosen + 1, 1, 12)));
            } else if (key == "audio_mode") {
                static constexpr const char* kLayouts[] = {"stereo", "stereo", "hrtf", "5.1", "7.1"};
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "audio_enhanced",
                                                 chosen > 0 ? "1" : "0");
                if (chosen > 0)
                    ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "audio_layout",
                                                     kLayouts[std::clamp(chosen, 0, 4)]);
            } else if (key == "audio_sample_rate") {
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, key,
                                                 chosen == 1 ? "96000" : "48000");
            } else if (key == "upscaler") {
                static constexpr const char* kUpscalers[] = {"off", "fsr", "gsr"};
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "upscaler",
                                                 kUpscalers[std::clamp(chosen, 0, 2)]);
            } else if (key == "link_outfit") {
                static constexpr const char* kOutfits[] = {"story", "green", "uniform"};
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, "link_outfit",
                                                 kOutfits[std::clamp(chosen, 0, 2)]);
            } else if (key == "filter_strength" || key == "upscaler_sharpness" || key.ends_with("_volume")) {
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, key,
                                                 std::to_string(std::clamp(chosen, 0, 10) * 10));
            } else if (!key.empty()) {
                ntr::suite_cfg::write_scoped_key(shared_ini_path, game_inis, settings_scope, key,
                                                 std::to_string(chosen));
                if (key == "tex_filter") erase_scoped_key(shared_ini_path, game_inis, settings_scope, "textures");
                if (key == "frame_rate") erase_scoped_key(shared_ini_path, game_inis, settings_scope, "interpolate");
            }
            continue;
        }
        if (act == ntr::launcher::Action::ControlsChanged) {
            for (size_t gi = 0; gi < games.size(); gi++) {  // (the vehicles' buttons: their own game's file)
                for (const ntr::VehicleSet vs : vehicle_sets(games[gi].id)) {
                    auto gcfg = ntr::suite_cfg::load_ini(game_inis[gi]);
                    const std::string want = ntr::vehicle_binds_string(view.vehicle_binds[size_t(vs)], vs);
                    if (gcfg[ntr::vehicle_set_key(vs)] == want) continue;
                    gcfg[ntr::vehicle_set_key(vs)] = want;
                    ntr::suite_cfg::save_ini(game_inis[gi], gcfg);
                }
            }
            {  // On foot: one map for every game, whatever the scope (shared.ini and each game's settings.ini)
                const std::pair<const char*, std::string> foot[] = {
                    {"pad_map", ntr::pad_map_string(view.buttons)},
                    {"key_map", ntr::key_map_string(view.buttons)},
                    {"blow_key", std::to_string(view.buttons.blow_key)},
                    {"lid_key", std::to_string(view.buttons.lid_key)},
                    {"zelda_key", std::to_string(view.buttons.zelda_key)},
                    {"cursor_key", std::to_string(view.buttons.cursor_key)},
                    {"center_key", std::to_string(view.buttons.center_key)},
                    {"cursor_pad", ntr::pad_id(view.buttons.cursor_pad)},
                    {"save_pad", ntr::pad_id(view.buttons.save_pad)},
                    {"load_pad", ntr::pad_id(view.buttons.load_pad)},
                    {"lid_pad", ntr::pad_id(view.buttons.lid_pad)},
                    {"shout_pad", ntr::pad_id(view.buttons.shout_pad)},
                    {"center_pad", ntr::pad_id(view.buttons.center_pad)}};
                auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                for (const auto& [k, v] : foot) sh[k] = v;
                ntr::suite_cfg::save_ini(shared_ini_path, sh);
                for (const auto& gp : game_inis) {
                    auto gc = ntr::suite_cfg::load_ini(gp);
                    for (const auto& [k, v] : foot) gc[k] = v;
                    ntr::suite_cfg::save_ini(gp, gc);
                }
            }
            for (size_t gi = 0; gi < games.size(); gi++) {  // (the item keys: each game's own, without one a button took)
                const std::string id = games[gi].id;
                if (id != "ph" && id != "st") continue;
                ntr::ButtonMap want = view.buttons, m = view.buttons;
                want.item_key = view.item_keys[id == "st"];
                ntr::parse_item_keys(ntr::item_keys_string(want), m);
                auto gcfg = ntr::suite_cfg::load_ini(game_inis[gi]);
                const std::string keys = ntr::item_keys_string(m);
                if (gcfg["item_keys"] == keys) continue;
                gcfg["item_keys"] = keys;
                ntr::suite_cfg::save_ini(game_inis[gi], gcfg);
            }
            continue;
        }
        if (act == ntr::launcher::Action::MakePortable && view.can_make_portable) {
            if (portable) {  // (a copy that did not finish: the missing files only, what arrived is kept)
                std::error_code ec;
                std::string err = fs::is_directory(per_user_root / "games", ec)
                                      ? copy_data_with_progress(win, view, per_user_root, data_root)
                                      : "There is no Phantom Tracks data on this PC to copy from (" +
                                            u8(per_user_root) + ").";
                if (!err.empty()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Portable copy", err.c_str(), nullptr);
                else toast_msg = "Portable copy finished";
                continue;
            }
            const fs::path to = program_dir / ntr::suite_paths::kDataFolder;
            if (const std::string refusal = ntr::suite_paths::copy_refusal(data_root, to); !refusal.empty()) {
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Make portable", refusal.c_str(), nullptr);
                continue;
            }
            // A data folder with saves in it already (portable.txt was deleted, play went on in the per-user
            // folder, Make portable is pressed again): never restart on one copy without asking which. Cancel
            // is the default, the per-user copy stays either way, and replaced files are set aside, not lost.
            ntr::suite_paths::ExistingFiles existing = ntr::suite_paths::ExistingFiles::Keep;
            if (ntr::suite_paths::has_saves(to)) {
                const SDL_MessageBoxButtonData buttons[] = {
                    {0, 1, "Use this PC's"},
                    {0, 2, "Keep portable"},
                    {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
                };
                const std::string msg =
                    "The portable folder already has saves in it. Which copy should Phantom Tracks use?\n\n"
                    "Use this PC's: the games, saves and settings in " +
                    u8(data_root) + " replace the matching files in " + u8(to) +
                    ". The portable files they replace are moved into portable-backup inside it, and files only "
                    "in the portable folder stay.\n\n"
                    "Keep portable: the saves already in " +
                    u8(to) + " stay, and only missing files are copied over.\n\n"
                             "The copy on this PC stays as it is either way.";
                const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, "Make portable", msg.c_str(), 3,
                                             buttons, nullptr};
                int choice = 0;
                if (!SDL_ShowMessageBox(&box, &choice) || choice == 0) continue;
                if (choice == 1) existing = ntr::suite_paths::ExistingFiles::ReplaceWithBackup;
            } else {
                const SDL_MessageBoxButtonData buttons[] = {
                    {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Make portable"},
                    {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
                };
                const std::string msg = "Keep Phantom Tracks' games, saves and settings beside the program from now on?\n\n"
                                        "They are copied to " + u8(to) + " and the launcher starts again from there. "
                                        "The copy in " + u8(data_root) + " stays as it is.";
                const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, "Make portable", msg.c_str(), 2, buttons,
                                             nullptr};
                int choice = 0;
                if (!SDL_ShowMessageBox(&box, &choice) || choice != 1) continue;
            }
            // (the copy first, the marker last: a copy cut short leaves the launcher on the per-user folder)
            std::string err = ntr::suite_paths::check_writable(program_dir);
            if (err.empty()) err = copy_data_with_progress(win, view, data_root, to, existing);
            if (err.empty()) err = ntr::suite_paths::write_marker(program_dir);
            if (!err.empty()) {
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Make portable", err.c_str(), nullptr);
                continue;
            }
            if (relaunch_self()) break;
            toast_msg = "Portable copy ready: start PhantomTracks again to use it";
            continue;
        }
        if (act == ntr::launcher::Action::OpenFolder) {
            open_folder_in_os(active_dir);
            continue;
        }
        if (act == ntr::launcher::Action::ReportBug) {
            const fs::path rom = kept_rom(active_dir, active_desc);
            const auto get_cfg = [&](const char* k, const char* def) {
                auto it = active_merged.find(k);
                return it != active_merged.end() && !it->second.empty() ? it->second : std::string(def);
            };
            ntr::BugReportInfo info{
                active_dir,
                "none",
                "(no ROM yet)",
                "-",
                std::string(ntr::renderer_choice::from_setting(get_cfg("renderer", "opengl")).gpu ? "opengl" : "software") +
                    " " + get_cfg("scale", "4") + "x",
            };
            if (!rom.empty()) {
                const std::vector<uint8_t> bytes = read_bytes(rom);
                const ntr::Sha1Digest digest = ntr::sha1(bytes);
                const ntr::KnownRom* k = ntr::find_known_rom(digest);
                info.rom_sha1 = ntr::to_hex(digest);
                info.rom_code = k && k->game_code ? k->game_code
                                : bytes.size() >= 16 ? std::string(reinterpret_cast<const char*>(&bytes[12]), 4) : "?";
                info.rom_release = k && k->description ? k->description : "(unknown ROM)";
            }
            std::string err;
            const fs::path report = ntr::write_bug_report(info, err);
            if (!report.empty()) ntr::open_bug_report(report, info, err);
            if (!err.empty()) {
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Bug report", err.c_str(), nullptr);
            }
            continue;
        }
        if (act == ntr::launcher::Action::ImportLegacy) {
            const fs::path legacy = legacy_pc_data_dir(active_desc);
            if (copy_legacy_install(legacy, active_dir)) {
                const fs::path rom = kept_rom(active_dir, active_desc);
                if (!rom.empty()) {
                    build_game_with_progress(win, view, active_desc, active_dir, rom,
                                             active_dir / "game" / module_filename(active_desc), exe_id);
                }
                toast_msg = "Legacy saves imported";
            }
            continue;
        }
        if (act == ntr::launcher::Action::Uninstall) {
            const SDL_MessageBoxButtonData buttons[] = {
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
                {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Uninstall (keep saves)"},
            };
            const std::string msg = "Remove ROM and built game for " + std::string(active_desc.title) +
                                    "?\n\nYour saves and save states in " + u8(active_dir) + " will be kept.";
            SDL_MessageBoxData mbd{};
            mbd.flags = SDL_MESSAGEBOX_WARNING;
            mbd.title = "Uninstall game";
            mbd.message = msg.c_str();
            mbd.numbuttons = 2;
            mbd.buttons = buttons;
            int btn = 0;
            if (SDL_ShowMessageBox(&mbd, &btn) && btn == 1) {
                rom_art.stop(), openings.stop();  // (it may be reading the ROM)
                fs::remove_all(active_dir / "rom", ec);
                fs::remove_all(active_dir / "game", ec);
                fs::remove_all(active_dir / "opt", ec);
                fs::remove_all(active_dir / "migrate", ec);
                ntr::launcher_art::remove(active_dir);
                toast_msg = std::string(active_desc.title) + " uninstalled";
            }
            continue;
        }
        if (act == ntr::launcher::Action::Install || act == ntr::launcher::Action::ChangeRom) {
            std::string err;
            std::string picked = view.dropped_rom_path;
            if (picked.empty()) picked = pick_rom_dialog(err);
            if (picked.empty()) {
                if (!err.empty()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ROM selection", err.c_str(), nullptr);
                continue;
            }
            fs::path dst_rom;
            std::string copy_err;
            rom_art.stop(), openings.stop();  // (it may be reading the ROM this one replaces)
            const ntr::GameDescriptor* matched_game =
                keep_rom_copy(fs::u8path(picked), data_root, dst_rom, copy_err,
                              act == ntr::launcher::Action::ChangeRom ? active_desc.id : nullptr);
            if (!matched_game) {
                const char* title = copy_err.rfind("That file", 0) == 0     ? "Unsupported ROM"
                                    : copy_err.rfind("That is a", 0) == 0   ? "Wrong game"
                                                                            : "ROM selection";
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, copy_err.c_str(), nullptr);
                continue;
            }
            for (size_t i = 0; i < games.size(); i++) {
                if (std::strcmp(games[i].id, matched_game->id) == 0) {
                    selected = int(i);
                    break;
                }
            }
            const fs::path target_dir = data_root / "games" / matched_game->id;
            make_art();  // (ready by the time the game is built)
            if (build_game_with_progress(win, view, *matched_game, target_dir, dst_rom,
                                         target_dir / "game" / module_filename(*matched_game), exe_id)) {
                toast_msg = std::string(matched_game->title) + " is ready to play";
            }
            continue;
        }
        if (act == ntr::launcher::Action::Rebuild) {
            const fs::path rom = kept_rom(active_dir, active_desc);
            if (!rom.empty()) {
                if (build_game_with_progress(win, view, active_desc, active_dir, rom,
                                             active_dir / "game" / module_filename(active_desc), exe_id)) {
                    toast_msg = "Rebuilt " + std::string(active_desc.title);
                }
            }
            continue;
        }
        if (act == ntr::launcher::Action::LaunchBossRush) {
            const auto req = boss_rush_model.build_launch_request();
            if (!req.ok) {
                toast_msg = req.error;
                continue;
            }
            const int gi = (req.game_id == "st") ? 1 : 0;
            if (gi >= int(games.size())) continue;
            const auto& br_desc = games[size_t(gi)];
            const fs::path br_dir = data_root / "games" / br_desc.id;
            const fs::path rom = kept_rom(br_dir, br_desc);
            const fs::path mod = br_dir / "game" / module_filename(br_desc);
            const fs::path exe = find_runtime_exe(br_desc);
            if (exe.empty() || rom.empty()) {
                toast_msg = std::string(br_desc.title) + " is not ready to launch";
                continue;
            }
            if (!ntr::game_is_current(mod, exe_id)) {
                if (!build_game_with_progress(win, view, br_desc, br_dir, rom, mod, exe_id)) continue;
            }
            const auto br_cfg = ntr::suite_cfg::load_ini(br_dir / "settings.ini");
            std::vector<std::string> args = {
                u8(rom),
                "--no-launcher",
                "--data-dir", u8(br_dir),
                "--module", u8(mod),
            };
            build_launch_args(args, br_cfg, br_desc, unpaced_run, false, "");
            args.insert(args.end(), req.cli_args.begin(), req.cli_args.end());
            music.stop();
            rom_art.stop(), openings.stop();
            win.hide();
            const std::string launch_options = cfg_get(shared_cfg, ntr::launch_options::key(br_desc.id));
            spawn_game(exe, args, launch_options);
            music.stop();
            win.show();
            win.reopen_pads();
            const bool ph_inst = view.games.size() > 0 && view.games[0].installed;
            const bool ph_play = view.games.size() > 0 && view.games[0].can_play;
            const bool st_inst = view.games.size() > 1 && view.games[1].installed;
            const bool st_play = view.games.size() > 1 && view.games[1].can_play;
            boss_rush_model.refresh(data_root / "games", br_exe_dir, ph_inst, ph_play, st_inst, st_play);
            continue;
        }
        if (act == ntr::launcher::Action::Play || act == ntr::launcher::Action::Continue ||
            act == ntr::launcher::Action::LaunchTestState) {
            const fs::path rom = kept_rom(active_dir, active_desc);
            const fs::path mod = active_dir / "game" / module_filename(active_desc);
            const fs::path exe = find_runtime_exe(active_desc);
            if (exe.empty()) {
                const std::string msg = "Missing game runtime executable (" + exe_filename(active_desc.runtime_exe) +
                                        ") next to PhantomTracks.";
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Launch failed", msg.c_str(), nullptr);
                continue;
            }
            if (rom.empty()) { toast_msg = "Choose a ROM first"; continue; }
            // "Build & Play": a ROM is kept but the game is not built yet (or its module is gone): build it first, as
            // Rebuild does, instead of starting the game without its module (it stops at once: "cannot load the game
            // module"). A game another version of this program built (an update, a data folder copied in) is built
            // again too: it has that version's hooks, so fixes in this one would be missing without a word.
            if (!ntr::game_is_current(mod, exe_id)) {
                if (!build_game_with_progress(win, view, active_desc, active_dir, rom, mod, exe_id)) continue;
            }
            // The chosen jingle, started before anything spawns: music.stop()
            // below used to land a moment after an asynchronous render
            // started, so on PC the puzzle never sounded at all. It gets a
            // short head start here and rings out over the game's first
            // moments rather than making Play wait it out, so a playing
            // jingle is not stopped until the game returns. Play and
            // Continue only, never a test state; Off or any failure
            // delays nothing.
            bool jingle_playing = false;
            if ((act == ntr::launcher::Action::Play || act == ntr::launcher::Action::Continue) &&
                ntr::launcher_ux::launch_jingle_wanted(
                    std::atoi(cfg_get(shared_cfg, "launcher_sounds", "0").c_str()),
                    std::atoi(cfg_get(shared_cfg, "launch_sound", "0").c_str()), !rom.empty()))
                jingle_playing = music.launch_jingle(
                    rom, active_desc.id,
                    std::atoi(cfg_get(shared_cfg, "launch_sound", "0").c_str()));
            std::string load_state_path;
            if (act == ntr::launcher::Action::LaunchTestState && view.selected_test_state >= 0 &&
                size_t(view.selected_test_state) < view.test_states.size()) {
                load_state_path = u8(active_dir / "teststates" / view.test_states[size_t(view.selected_test_state)]);
            }
            std::vector<std::string> args = {
                u8(rom),
                "--no-launcher",
                "--data-dir", u8(active_dir),
                "--module", u8(mod),
            };
            build_launch_args(args, active_merged, active_desc, unpaced_run,
                              act == ntr::launcher::Action::Continue, load_state_path);

            if (act != ntr::launcher::Action::LaunchTestState) {
                auto sh = ntr::suite_cfg::load_ini(shared_ini_path);
                sh["last_played"] = active_desc.id;
                ntr::suite_cfg::save_ini(shared_ini_path, sh);
            }
            // Silence before the game spawns, unless the jingle is ringing
            // out over it; either way the stream stops on return and
            // ensure() restarts the music. A game that exits at once cuts
            // the jingle there, which is right: the launcher is back.
            if (!jingle_playing) music.stop();
            rom_art.stop(), openings.stop();  // (the game has the PC to itself; what is missing is made when it returns)
            win.hide();
            const uint64_t launched = SDL_GetTicks();
            const std::string launch_options = cfg_get(shared_cfg, ntr::launch_options::key(active_desc.id));
            const int rc = spawn_game(exe, args, launch_options);
            music.stop();
            win.show();
            win.reopen_pads();
            if (ntr::launch_options::kSupported && !launch_options.empty() && (rc == 126 || rc == 127))
                toast_msg = "Launch options: command not found. Check them in Settings, Advanced.";
            else if (rc != 0 || SDL_GetTicks() - launched < 1500)
                toast_msg = std::string(active_desc.title) + " exited at once. See its data folder logs.";
        }
    }

    rom_art.stop(), openings.stop();
    SDL_Quit();
    return 0;
}
