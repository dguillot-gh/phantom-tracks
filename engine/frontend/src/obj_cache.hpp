// The game build's object cache (docs/ENGINE-PLAN.md, Phase 2 follow-up 2.10): a C file the recompiler wrote the same
// as last time, compiled with the same headers by the same compiler with the same flags, gives the same object, so it
// is copied from the cache instead of compiled again. Used by TinyCC (game_builder.cpp, PC and Android) and clang on
// the PC (pc_optimizer.cpp); ObjCache.java is the same for clang on Android.
//
// The key of an object: the SHA-1 of the context (the compiler and its flags, and every header the C can include: the
// recompiler's own .h files beside the C, runtime/include and the compiler's include folder) and of the C file. Any
// header that changes changes every key, which is the safe side: a wrong object would be a broken game.
//
// The cache keeps one generation: after a build that worked, objects this build did not use are removed, so the cache
// is about the size of one build's objects. It sits in the game's folder (game/objcache/), which uninstalling removes.
// An app update keeps the folder; whatever the update changed (the compiler, a flag, a runtime header, the C) changes
// the keys it touches, so those objects are compiled again and the old ones are dropped by the next finish().
//
// Beside the objects: context.txt (the last build's context, so the next build can say why nothing was reused) and
// last-build.txt (that build's line for the log: how many objects were reused, why, how long).
#pragma once

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "ntr/rom.hpp"

namespace ntr::obj_cache {

namespace fs = std::filesystem;

inline fs::path utf8_path(std::string_view s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
#else
    return fs::u8path(s);
#endif
}

inline std::string file_sha1(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return "";
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return ntr::to_hex(ntr::sha1(bytes));
}

inline std::string text_sha1(const std::string& s) {
    return ntr::to_hex(ntr::sha1({reinterpret_cast<const uint8_t*>(s.data()), s.size()}));
}

// Part of every context: changing how keys are made changes this, so a newer app never reads an older cache's keys.
inline constexpr const char* kSchema = "ntr-objcache 1";

inline std::string generic(const fs::path& p) {
    const auto s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

// The context every key starts from. `gen`: the recompiler's output (only its .h files count; the .c files are each
// one object's own). `include_dirs`: every other folder the compiler searches, whole. `compiler`: the compiler's
// identity and flags. "" when a folder cannot be read (no cache for that build).
inline std::string context(const fs::path& gen, const std::vector<fs::path>& include_dirs, const std::string& compiler) {
    std::error_code ec;
    std::string text = std::string(kSchema) + "\ncompiler " + compiler + "\n";
    std::vector<std::string> headers;
    for (const auto& e : fs::directory_iterator(gen, ec))
        if (e.is_regular_file(ec) && e.path().extension() != ".c") headers.push_back(generic(e.path().filename()));
    if (ec) return "";
    std::sort(headers.begin(), headers.end());
    for (const std::string& h : headers) text += "gen/" + h + " " + file_sha1(gen / utf8_path(h)) + "\n";
    for (size_t i = 0; i < include_dirs.size(); i++) {
        std::vector<std::string> files;
        for (auto it = fs::recursive_directory_iterator(include_dirs[i], ec); !ec && it != fs::end(it); it.increment(ec))
            if (it->is_regular_file(ec)) files.push_back(generic(fs::relative(it->path(), include_dirs[i], ec)));
        if (ec) return "";
        std::sort(files.begin(), files.end());
        for (const std::string& f : files)
            text += "inc" + std::to_string(i) + "/" + f + " " + file_sha1(include_dirs[i] / utf8_path(f)) + "\n";
    }
    return text_sha1(text);
}

// The key of one C file's object in that context; "" when there is no context or the file cannot be read.
inline std::string key(const std::string& context, const fs::path& source) {
    if (context.empty()) return "";
    const std::string src = file_sha1(source);
    return src.empty() ? "" : text_sha1(context + " " + src);
}

// Safe to share between threads.
class Cache {
public:
    explicit Cache(fs::path dir) : dir_(std::move(dir)) {}

    // Copies the cached object for `k` to `out`; false when there is none (compile it, then store()).
    bool fetch(const std::string& k, const fs::path& out) {
        if (k.empty()) return false;
        std::error_code ec;
        const fs::path cached = dir_ / (k + ".o");
        if (!fs::is_regular_file(cached, ec)) return false;
        fs::remove(out, ec);
        fs::copy_file(cached, out, ec);
        if (ec) return false;
        std::lock_guard<std::mutex> l(m_);
        used_.insert(k);
        hits_++;
        return true;
    }

    // Keeps a freshly compiled object (through a .part file, so a build cut short leaves no half object behind).
    void store(const std::string& k, const fs::path& object) {
        if (k.empty()) return;
        std::error_code ec;
        fs::create_directories(dir_, ec);
        const fs::path part = dir_ / (k + ".o.part");
        fs::copy_file(object, part, fs::copy_options::overwrite_existing, ec);
        if (!ec) fs::rename(part, dir_ / (k + ".o"), ec);
        if (ec) {
            fs::remove(part, ec);
            return;
        }
        std::lock_guard<std::mutex> l(m_);
        used_.insert(k);
    }

    // After a build that worked: removes every object this build did not use (one generation is kept).
    void keep_only_used() {
        std::lock_guard<std::mutex> l(m_);
        std::error_code ec;
        std::vector<fs::path> stale;
        for (const auto& e : fs::directory_iterator(dir_, ec)) {
            const std::string name = generic(e.path().filename());
            if (name == "context.txt" || name == "last-build.txt") continue;
            const bool used = name.size() > 2 && name.compare(name.size() - 2, 2, ".o") == 0 &&
                              used_.count(name.substr(0, name.size() - 2));
            if (!used) stale.push_back(e.path());
        }
        for (const fs::path& p : stale) fs::remove_all(p, ec);
    }

    // Removes every object (a link that failed with cached objects: compile everything again). Hits start over.
    void clear() {
        std::lock_guard<std::mutex> l(m_);
        std::error_code ec;
        fs::remove_all(dir_, ec);
        used_.clear();
        hits_ = 0;
    }

    // After a build that worked: keep_only_used(), then the build's line for the log, also kept in last-build.txt.
    // `compiler` names it in the line ("TinyCC", "clang"); `objects` is how many the build linked.
    std::string finish(const std::string& context, const std::string& compiler, size_t objects, double seconds) {
        keep_only_used();
        std::error_code ec;
        std::string before;
        if (std::ifstream f(dir_ / "context.txt"); f) std::getline(f, before);
        const int reused = hits();
        std::string why;
        if (before.empty())
            why = "nothing was cached yet (a first build, or the cache was cleared)";
        else if (before != context)
            why = "the compiler, its flags or the game's headers changed since the last build (an app update), so "
                  "nothing could be reused";
        else if (size_t(reused) == objects)
            why = "nothing changed since the last build";
        else
            why = std::to_string(objects - size_t(reused)) + (objects - size_t(reused) == 1 ? " C file" : " C files") +
                  " changed since the last build";
        char secs[32];
        std::snprintf(secs, sizeof secs, "%.1f", seconds);
        const std::string line = compiler + ": " + std::to_string(reused) + " of " + std::to_string(objects) +
                                 " objects reused from the cache, compiled and linked in " + secs + " s: " + why;
        fs::create_directories(dir_, ec);
        std::ofstream(dir_ / "context.txt", std::ios::binary) << context << "\n";
        std::ofstream(dir_ / "last-build.txt", std::ios::binary) << line << "\n";
        return line;
    }

    int hits() const {
        std::lock_guard<std::mutex> l(m_);
        return hits_;
    }

private:
    // (fetch and store are called from several compiler threads at once: pc_optimizer.cpp)
    mutable std::mutex m_;
    fs::path dir_;
    std::set<std::string> used_;
    int hits_ = 0;
};

}  // namespace ntr::obj_cache
