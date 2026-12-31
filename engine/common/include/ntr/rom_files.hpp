#pragma once

#include "ntr/install_lock.hpp"
#include "ntr/rom.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ntr::rom_files {
namespace fs = std::filesystem;

inline std::string filename(const KnownRom& rom) {
    std::string code = rom.game_code;
    for (char& c : code)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return code + ".nds";
}

// Preserve table order, once per code even when several patches share its file.
inline std::vector<std::string> names(std::span<const KnownRom> table, bool supported) {
    std::vector<std::string> result;
    for (const auto& rom : table) {
        if (rom.supported != supported || !rom.game_code || !*rom.game_code) continue;
        auto name = filename(rom);
        if (std::find(result.begin(), result.end(), name) == result.end()) result.push_back(name);
    }
    return result;
}

// A misplaced unsupported dump must not take precedence over a playable one.
// Read just the header here, never use it to authorise a build.
inline bool unsupported_header(const fs::path& path, std::span<const KnownRom> table) {
    std::ifstream in(path, std::ios::binary);
    char code[4];
    if (!in.seekg(12).read(code, 4)) return false;
    bool recognised = false;
    for (const auto& rom : table) {
        if (!rom.game_code || std::string_view(code, 4) != rom.game_code) continue;
        if (rom.supported) return false;
        recognised = true;
    }
    return recognised;
}

// Only return an unsupported candidate for diagnosis after checking ALL roots.
// A filename is a hint only. The caller still validates the dump by digest.
inline fs::path discover(std::span<const KnownRom> table, std::initializer_list<fs::path> roots,
                         bool diagnostics = false) {
    std::error_code ec;
    fs::path rejected;
    for (bool supported : {true, false}) {
        if (!supported && !diagnostics) break;
        const auto files = names(table, supported);
        for (const auto& root : roots)
            for (const auto& name : files) {
                const auto path = root / "rom" / name;
                if (!fs::is_regular_file(path, ec)) continue;
                if (supported && !unsupported_header(path, table)) return path;
                if (rejected.empty()) rejected = path;
            }
    }
    return diagnostics ? rejected : fs::path{};
}

// The whole file, false when it cannot be read. An empty file reads as true with no bytes.
inline bool read_bytes(const fs::path& path, std::vector<uint8_t>& bytes) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    bytes.resize(size_t(size));
    if (!size) return true;
    return bool(in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(size)));
}

// Makes sure rom/previous holds an exact copy of `rom` (true without one when its SHA-1 is `skip_sha1`).
// A file already there with other contents (a cut-short copy) is kept as it is; the copy goes beside it.
inline bool keep_previous(const fs::path& root, const fs::path& rom, const std::string& skip_sha1) {
    std::vector<uint8_t> bytes, have;
    if (!read_bytes(rom, bytes)) return false;
    const std::string sha = to_hex(sha1(bytes));
    if (sha == skip_sha1) return true;
    const auto dir = root / "rom" / "previous";
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (int i = 0; i < 100; ++i) {
        const auto path = dir / (sha + (i ? "." + std::to_string(i) : std::string()) + ".nds");
        const bool there = fs::exists(path, ec);
        if (ec) return false;
        if (!there) return fs::copy_file(rom, path, ec) && read_bytes(path, have) && have == bytes;
        if (read_bytes(path, have) && have == bytes) return true;
    }
    return false;
}

// The kept previous ROM that `matches`; "" when none. A cut-short copy has the whole ROM's header, so the
// largest match is taken.
template<class Matches>
fs::path find_previous(const fs::path& root, Matches matches) {
    std::error_code ec;
    fs::path best;
    uintmax_t best_size = 0;
    for (const auto& e : fs::directory_iterator(root / "rom" / "previous", ec)) {
        if (e.path().extension() != ".nds" || !matches(e.path())) continue;
        const auto size = e.file_size(ec);
        if (!ec && (best.empty() || size > best_size)) best = e.path(), best_size = size;
    }
    return best;
}

// The bytes have already been identified. Stage them before retiring any old file. The lock keeps a second
// install out; what an interrupted install left behind is not touched. Either the new ROM replaces the old
// ones, or (false) the old ones stay where they were.
template<class Backup>
bool install(const fs::path& root, std::span<const KnownRom> table, const KnownRom& rom,
             std::span<const uint8_t> bytes, Backup backup) {
    if (!rom.supported || bytes.empty()) return false;
    const auto dir = root / "rom";
    const auto target = dir / filename(rom);
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) return false;
    const InstallLock lock(dir / ".install.lock");
    if (!lock) return false;
    fs::path stage;  // a new folder: never one an interrupted install left
    for (int i = 0; stage.empty() && i < 100; ++i) {
        const auto path = dir / (i ? ".install-" + std::to_string(i) : std::string(".install"));
        if (fs::create_directory(path, ec) && !ec) stage = path;
    }
    if (stage.empty()) return false;
    const auto part = stage / target.filename();
    const auto save = [&] {
        std::ofstream out(part, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        out.close();
        if (!out) return false;
        std::vector<fs::path> old;
        for (const auto& name : names(table, true)) {
            const auto path = dir / name;
            if (fs::exists(path, ec)) {
                if (!fs::is_regular_file(path, ec)) return false;
                if (unsupported_header(path, table)) {
                    if (path == target) return false;
                    continue;
                }
                if (!backup(path)) return false;
                old.push_back(path);
            }
            if (ec) return false;
        }
        // Move the old ROMs aside first: one that is in use fails here, before anything has changed.
        std::vector<std::pair<fs::path, fs::path>> aside;  // from, to
        const auto restore = [&] {
            for (const auto& [from, to] : aside) fs::rename(to, from, ec);  // (a failure leaves it in `to`)
            return false;
        };
        for (const auto& path : old) {
            const auto to = stage / ("old-" + path.filename().string());
            fs::rename(path, to, ec);
            if (ec) return restore();
            aside.emplace_back(path, to);
        }
        fs::rename(part, target, ec);
        if (ec) return restore();
        for (const auto& moved : aside) fs::remove(moved.second, ec);  // (backed up; no longer found as a ROM)
        return true;
    };
    const bool ok = save();
    fs::remove(part, ec);
    fs::remove(stage, ec);  // (only when empty)
    return ok;
}
}  // namespace ntr::rom_files
