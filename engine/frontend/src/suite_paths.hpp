// Where the PC launcher keeps its data (pc_suite_main.cpp): --data-dir when given, else data/ beside the program when a
// portable.txt sits next to it (a portable copy on a USB stick or another drive, as the standalone games do), else the
// per-user folder. Header only, so test_suite_paths can check the rules without SDL.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace ntr::suite_paths {

namespace fs = std::filesystem;

inline fs::path utf8_path(std::string_view s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
#else
    return fs::u8path(s);
#endif
}

inline std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

// The marker beside the program, and the folder it turns on.
inline constexpr const char* kMarker = "portable.txt";
inline constexpr const char* kDataFolder = "data";
// Left in the data folder while a copy into it is running, and removed only when the copy finishes: a copy cut short
// (a drive pulled out, a full stick) can then be offered again, instead of looking like a finished one.
inline constexpr const char* kCopyInProgress = ".portable-copy-in-progress";

// The folder the player sees the program in. An AppImage runs from a read-only mount (/tmp/.mount_*), so its own
// folder is the one $APPIMAGE (the .AppImage file) is in, not /proc/self/exe's. A macOS .app bundle keeps its binary
// under <Name>.app/Contents/MacOS/, so portable.txt and data/ live beside the .app bundle.
inline fs::path program_folder(const fs::path& exe_dir, const char* appimage_env) {
    if (appimage_env && *appimage_env) return utf8_path(appimage_env).parent_path();
    if (exe_dir.filename() == "MacOS" && exe_dir.parent_path().filename() == "Contents") {
        const fs::path bundle = exe_dir.parent_path().parent_path();
        if (bundle.extension() == ".app") return bundle.parent_path();
    }
    return exe_dir;
}

inline bool is_portable(const fs::path& program_dir) {
    std::error_code ec;
    return !program_dir.empty() && fs::is_regular_file(program_dir / kMarker, ec);
}

enum class RootKind { CommandLine, Portable, PerUser };

struct DataRoot {
    fs::path path;
    RootKind kind = RootKind::PerUser;
};

// --data-dir wins (the game programs get one from the launcher, and a player may point it anywhere); then portable.txt;
// then the per-user folder.
inline DataRoot resolve(const fs::path& cli_dir, const fs::path& program_dir, const fs::path& per_user) {
    if (!cli_dir.empty()) return {cli_dir, RootKind::CommandLine};
    if (is_portable(program_dir)) return {program_dir / kDataFolder, RootKind::Portable};
    return {per_user, RootKind::PerUser};
}

// What is not worth carrying to a portable copy: the unpacked game programs and downloaded updates (both made again
// from the exe on first use), and a build's scratch folders.
inline bool skip_for_portable(const fs::path& rel) {
    if (rel.empty()) return false;
    const std::string top = rel.begin()->string();
    if (top == "runtime" || top == "updates" || top == kCopyInProgress) return true;
    if (top.rfind("portable-backup", 0) == 0) return true;  // (files a copy set aside, copy_data below)
    for (const auto& part : rel) {
        const std::string p = part.string();
        if (p == "build_work" || p == "toolchain_tmp" || p == "opt") return true;
    }
    return false;
}

// Bytes copy_data would copy (for its progress).
inline uintmax_t bytes_to_copy(const fs::path& from) {
    std::error_code ec;
    uintmax_t total = 0;
    for (auto it = fs::recursive_directory_iterator(from, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path rel = it->path().lexically_relative(from);
        if (skip_for_portable(rel)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(ec)) total += it->file_size(ec);
    }
    return total;
}

// A path with "." and ".." taken out and links followed as far as it exists, for comparing folders.
inline fs::path normalized(const fs::path& p) {
    std::error_code ec;
    fs::path abs = fs::absolute(p, ec);
    if (ec) abs = p;
    const fs::path out = fs::weakly_canonical(abs, ec);
    return ec ? abs : out;
}

inline std::vector<std::string> path_parts(const fs::path& p) {
    std::vector<std::string> parts;
    for (const auto& part : normalized(p)) {
        std::string s = utf8(part);
#ifdef _WIN32
        for (char& c : s)  // (Windows folders do not care about case)
            if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
#endif
        if (!s.empty()) parts.push_back(s);
    }
    return parts;
}

// Whether `path` is `folder` itself or inside it, part by part (so data2 is not inside data).
inline bool inside_or_same(const fs::path& path, const fs::path& folder) {
    const auto a = path_parts(path), b = path_parts(folder);
    if (b.empty() || a.size() < b.size()) return false;
    for (size_t i = 0; i < b.size(); i++)
        if (a[i] != b[i]) return false;
    return true;
}

// Why a copy from `from` into `to` must not run, or "". A destination inside the source copies into itself, level
// after level; a source inside the destination can write back into the folder being read. Both are refused.
inline std::string copy_refusal(const fs::path& from, const fs::path& to) {
    if (!inside_or_same(to, from) && !inside_or_same(from, to)) return "";
    return "Nothing was copied: the portable data folder (" + utf8(to) + ") is the folder being copied (" + utf8(from) +
           "), inside it, or around it, so it would copy into itself. Move PhantomTracks to a folder outside it, "
           "then try again.";
}

// Whether a data folder already holds a player's saves or save states, either game.
inline bool has_saves(const fs::path& root) {
    std::error_code ec;
    for (const auto& game : fs::directory_iterator(root / "games", ec)) {
        for (const char* sub : {"saves", "states"}) {
            std::error_code sec;
            for (auto it = fs::recursive_directory_iterator(game.path() / sub, sec);
                 !sec && it != fs::recursive_directory_iterator(); it.increment(sec)) {
                std::error_code fec;
                if (it->is_regular_file(fec)) return true;
            }
        }
    }
    return false;
}

inline bool copy_incomplete(const fs::path& root) {
    std::error_code ec;
    return fs::is_regular_file(root / kCopyInProgress, ec);
}

// Whether first start should offer the per-user copy: a new, empty portable folder, or one whose copy did not
// finish (its games/ may well exist already). A folder the player chose to start empty in has no such marker.
inline bool should_offer_copy(const fs::path& root, const fs::path& per_user) {
    std::error_code ec;
    if (!fs::is_directory(per_user / "games", ec)) return false;
    return copy_incomplete(root) || (!fs::exists(root / "games", ec) && !fs::exists(root / "shared.ini", ec));
}

// What a copy does with a file that is already in the destination. Keep is the quiet default (a retry, a fresh
// folder); ReplaceWithBackup is only for a player who was asked and picked the source copy.
enum class ExistingFiles { Keep, ReplaceWithBackup };

// Copies the launcher's data from `from` into `to` (games, saves, states, settings, ROMs and built games). A file that
// is already in `to` is kept, unless the player picked the source copy (ReplaceWithBackup): then the file it replaces
// is moved into portable-backup/ inside `to` first, so no save is ever overwritten or lost, and files only in `to`
// stay. `from` is left as it is. Overlapping folders are refused before anything is made. A marker stays in `to`
// until the copy finishes, so a copy cut short can be run again. Returns "" or what failed.
inline std::string copy_data(const fs::path& from, const fs::path& to, std::atomic<int>* percent = nullptr,
                             ExistingFiles existing = ExistingFiles::Keep) {
    std::error_code ec;
    if (!fs::is_directory(from, ec)) return "";  // (nothing to carry over)
    if (std::string refusal = copy_refusal(from, to); !refusal.empty()) return refusal;
    fs::create_directories(to, ec);
    if (ec) return "Cannot create " + utf8(to) + ": " + ec.message();
    {
        std::ofstream marker(to / kCopyInProgress);
        marker << "A copy into this folder did not finish. Phantom Tracks offers to run it again.\n";
        if (!marker) return "Cannot write to " + utf8(to);
    }
    fs::path backup;  // (made only if a file is actually replaced)
    const uintmax_t total = bytes_to_copy(from);
    uintmax_t done = 0;
    for (auto it = fs::recursive_directory_iterator(from, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path rel = it->path().lexically_relative(from);
        if (skip_for_portable(rel)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        const fs::path dst = to / rel;
        std::error_code fec;
        if (it->is_directory(fec)) {
            fs::create_directories(dst, fec);
        } else if (it->is_regular_file(fec)) {
            const uintmax_t size = it->file_size(fec);
            const bool there = fs::exists(dst, fec);
            if (!there || existing == ExistingFiles::ReplaceWithBackup) {
                fs::create_directories(dst.parent_path(), fec);
                // (to a .part first: a copy cut short, a drive pulled out, never looks like a whole file next time)
                fs::path part = dst;
                part += ".part";
                if (!fec) fs::copy_file(it->path(), part, fs::copy_options::overwrite_existing, fec);
                fs::path kept;
                if (!fec && there) {  // (the replaced file aside first: rename will not land on it, and it is not lost)
                    if (backup.empty()) {
                        backup = to / "portable-backup";
                        for (int n = 2; fs::exists(backup, fec); n++) backup = to / ("portable-backup-" + std::to_string(n));
                    }
                    kept = backup / rel;
                    fs::create_directories(kept.parent_path(), fec);
                    if (!fec) fs::rename(dst, kept, fec);
                }
                if (!fec) fs::rename(part, dst, fec);
                if (fec) {
                    std::error_code rec;
                    if (!kept.empty() && !fs::exists(dst, rec)) fs::rename(kept, dst, rec);  // (put it back)
                    fs::remove(part, ec);
                    return "Cannot copy " + utf8(rel) + ": " + fec.message();
                }
            }
            done += size;
            if (percent && total) *percent = int(done * 100 / total);
        }
    }
    if (ec) return "Cannot read " + utf8(from) + ": " + ec.message();
    fs::remove(to / kCopyInProgress, ec);  // (finished: no retry to offer)
    if (ec) return "The copy finished, but " + utf8(to / kCopyInProgress) + " could not be removed: " + ec.message();
    if (percent) *percent = 100;
    return "";
}

// Whether the program's folder takes new files (Program Files, a read-only share: no). Returns "" or why not.
inline std::string check_writable(const fs::path& program_dir) {
    std::error_code ec;
    const fs::path probe = program_dir / ".portable-write-test";
    {
        std::ofstream f(probe);
        if (!f) return "This folder does not take new files (" + utf8(program_dir) +
                        "). Copy PhantomTracks to a folder or drive you can write to, then try again.";
    }
    fs::remove(probe, ec);
    return "";
}

// Turns a program folder portable: writes portable.txt.
inline std::string write_marker(const fs::path& program_dir) {
    if (std::string err = check_writable(program_dir); !err.empty()) return err;
    std::ofstream m(program_dir / kMarker);
    m << "Phantom Tracks keeps its games, saves and settings in the data folder beside this file.\n"
         "Delete this file to go back to the per-user folder.\n";
    return m ? "" : "Cannot write " + utf8(program_dir / kMarker);
}

}  // namespace ntr::suite_paths
