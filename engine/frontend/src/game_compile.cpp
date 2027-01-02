#include "game_compile.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <vector>

#ifdef __APPLE__
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "libtcc.h"
#include "obj_cache.hpp"

namespace fs = std::filesystem;

namespace ntr {
namespace {

using obj_cache::utf8_path;

std::string g_tcc_error;

void on_tcc_error(void*, const char* msg) {
    if (g_tcc_error.size() < 2000) g_tcc_error += std::string(msg) + "\n";
}

// The options every object is compiled with. They are part of the cache's keys (options_text), so one list serves both.
constexpr const char* kOptions = "-nostdlib -w";
constexpr const char* kDefines[][2] = {
    {"NTR_GAME_MODULE", "1"},
    {"__builtin_memcpy", "memcpy"},  // (TinyCC's PE target leaves the builtin unresolved)
};

std::string options_text() {
    std::string t = kOptions;
    for (const auto& d : kDefines) t += std::string(" -D") + d[0] + "=" + d[1];
    return t;
}

TCCState* new_tcc(const std::string& tcc_dir, int type) {
    TCCState* s = tcc_new();
    if (!s) return nullptr;
    tcc_set_error_func(s, nullptr, on_tcc_error);
    tcc_set_lib_path(s, tcc_dir.c_str());
    tcc_set_options(s, kOptions);
    tcc_set_output_type(s, type);
    return s;
}

std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

#ifdef __APPLE__
// Freestanding LP64 libc primitives linked into the generated Mach-O dylib so end users do not need
// Xcode Command Line Tools / libSystem.tbd to compile the game module.
constexpr const char* kMacLibcSrc =
    "void *memcpy(void *dst, const void *src, unsigned long n) {\n"
    "    unsigned char *d = (unsigned char *)dst;\n"
    "    const unsigned char *s = (const unsigned char *)src;\n"
    "    for (unsigned long i = 0; i < n; i++) d[i] = s[i];\n"
    "    return dst;\n"
    "}\n"
    "void *memmove(void *dst, const void *src, unsigned long n) {\n"
    "    unsigned char *d = (unsigned char *)dst;\n"
    "    const unsigned char *s = (const unsigned char *)src;\n"
    "    if (d < s) { for (unsigned long i = 0; i < n; i++) d[i] = s[i]; }\n"
    "    else if (d > s) { for (unsigned long i = n; i > 0; i--) d[i - 1] = s[i - 1]; }\n"
    "    return dst;\n"
    "}\n"
    "void *memset(void *dst, int c, unsigned long n) {\n"
    "    unsigned char *d = (unsigned char *)dst;\n"
    "    unsigned char v = (unsigned char)c;\n"
    "    for (unsigned long i = 0; i < n; i++) d[i] = v;\n"
    "    return dst;\n"
    "}\n"
    "int memcmp(const void *a, const void *b, unsigned long n) {\n"
    "    const unsigned char *pa = (const unsigned char *)a;\n"
    "    const unsigned char *pb = (const unsigned char *)b;\n"
    "    for (unsigned long i = 0; i < n; i++) {\n"
    "        if (pa[i] != pb[i]) return (int)pa[i] - (int)pb[i];\n"
    "    }\n"
    "    return 0;\n"
    "}\n"
    "unsigned long strlen(const char *s) {\n"
    "    unsigned long n = 0;\n"
    "    while (s[n]) n++;\n"
    "    return n;\n"
    "}\n";

bool adhoc_codesign(const std::string& path, std::string& err) {
    int fds[2];
    if (pipe(fds) != 0) {
        err = "pipe() failed";
        return false;
    }
    const pid_t pid = fork();
    if (pid == 0) {
        dup2(fds[1], STDERR_FILENO);
        close(fds[0]);
        close(fds[1]);
        char* const argv[] = {
            const_cast<char*>("codesign"),
            const_cast<char*>("-f"),
            const_cast<char*>("-s"),
            const_cast<char*>("-"),
            const_cast<char*>(path.c_str()),
            nullptr,
        };
        execvp("/usr/bin/codesign", argv);
        _exit(127);
    }
    close(fds[1]);
    std::string output;
    char buf[512];
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof(buf))) > 0) {
        if (output.size() < 2000) output.append(buf, size_t(n));
    }
    close(fds[0]);
    if (pid < 0) {
        err = "fork() failed";
        return false;
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        err = "waitpid() failed";
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        err = output.empty() ? "codesign exited with status " + std::to_string(WEXITSTATUS(status)) : output;
        return false;
    }
    return true;
}
#endif

}  // namespace

std::string tcc_identity() {
#ifdef NTR_TCC_ID
    std::string target =
#if defined(_WIN32)
        "windows";
#elif defined(__ANDROID__)
        "android";
#elif defined(__APPLE__)
        "macos";
#else
        "linux";
#endif
#if defined(__aarch64__)
    target += "-aarch64";
#elif defined(__x86_64__) || defined(_M_X64)
    target += "-x86_64";
#endif
    return std::string("tinycc ") + NTR_TCC_ID + " " + target;
#else
    return "";
#endif
}

std::string compile_game_module(const std::string& gen_dir, const std::string& tcc_dir, const std::string& rt,
                                const std::string& out_module, const std::string& compiler, std::atomic<int>& progress,
                                CompileReport* report) {
    const auto t0 = std::chrono::steady_clock::now();
    std::error_code ec;
    const fs::path gen = utf8_path(gen_dir);
    const fs::path obj = gen.parent_path() / "obj";
    fs::create_directories(obj, ec);
    std::vector<fs::path> sources;
    for (const auto& e : fs::directory_iterator(gen, ec))
        if (e.path().extension() == ".c") sources.push_back(e.path());
    if (sources.empty()) return "Recompiling wrote no C files.";
#ifdef _WIN32
    // No CRT: the DLL's entry point and __chkstk (TinyCC calls it for big stack frames) are compiled with the game.
    sources.push_back(utf8_path(tcc_dir) / "lib" / "dllstart.c");
    sources.push_back(utf8_path(tcc_dir) / "lib" / "chkstk.S");
#endif

    // Objects a build before this one compiled from the same C with the same headers are copied, not compiled again.
    const std::string ctx = compiler.empty() ? ""
        : obj_cache::context(gen, {utf8_path(rt), utf8_path(tcc_dir + "/include")}, compiler + " " + options_text());
    obj_cache::Cache cache(utf8_path(out_module).parent_path() / "objcache" / "tcc");

    std::vector<std::string> objects;
    const auto compile_all = [&](bool use_cache) -> std::string {
        objects.clear();
        for (size_t i = 0; i < sources.size(); i++) {
            const std::string o = u8(obj / sources[i].stem()) + ".o";
            const std::string k = use_cache ? obj_cache::key(ctx, sources[i]) : "";
            if (!cache.fetch(k, utf8_path(o))) {
                g_tcc_error.clear();
                TCCState* s = new_tcc(tcc_dir, TCC_OUTPUT_OBJ);
                if (!s) return "Out of memory starting the compiler.";
                tcc_add_include_path(s, u8(gen).c_str());
                tcc_add_include_path(s, rt.c_str());
                tcc_add_include_path(s, (tcc_dir + "/include").c_str());
                for (const auto& d : kDefines) tcc_define_symbol(s, d[0], d[1]);
                const bool ok = tcc_add_file(s, u8(sources[i]).c_str()) == 0 && tcc_output_file(s, o.c_str()) == 0;
                tcc_delete(s);
                if (!ok) return "Compiling " + u8(sources[i].filename()) + " failed:\n" + g_tcc_error;
                cache.store(k, utf8_path(o));
            }
            objects.push_back(o);
            progress = 20 + int(75 * (i + 1) / sources.size());
        }
        return "";
    };
    const auto link = [&]() -> std::string {
        g_tcc_error.clear();
        TCCState* s = new_tcc(tcc_dir, TCC_OUTPUT_DLL);
        if (!s) return "Out of memory starting the linker.";
        bool ok = true;
        for (const auto& o : objects) ok = ok && tcc_add_file(s, o.c_str()) == 0;
#ifdef _WIN32
        tcc_add_library_path(s, (tcc_dir + "/lib").c_str());
        ok = ok && tcc_add_library(s, "msvcrt") == 0;  // memcpy and friends
#elif defined(__ANDROID__)
        ok = ok && tcc_add_file(s, "/system/lib64/libc.so") == 0;  // memcpy and friends
#elif defined(__APPLE__)
        ok = ok && tcc_compile_string(s, kMacLibcSrc) == 0;
#else
        // Desktop Linux: memcpy and friends from the system's C library (its path differs between distros).
        for (const char* libc : {"/lib/x86_64-linux-gnu/libc.so.6", "/usr/lib/x86_64-linux-gnu/libc.so.6",
                                 "/usr/lib64/libc.so.6", "/lib64/libc.so.6", "/usr/lib/libc.so.6"})
            if (fs::exists(libc, ec)) {
                ok = ok && tcc_add_file(s, libc) == 0;
                break;
            }
#endif
        const std::string tmp = out_module + ".tmp";
        fs::create_directories(utf8_path(out_module).parent_path(), ec);
        ok = ok && tcc_output_file(s, tmp.c_str()) == 0;
        tcc_delete(s);
        if (!ok) {
            fs::remove(utf8_path(tmp), ec);
            return "Linking the game failed:\n" + g_tcc_error;
        }
#ifdef __APPLE__
        std::string sign_err;
        if (!adhoc_codesign(tmp, sign_err)) {
            fs::remove(utf8_path(tmp), ec);
            return "Signing the game failed:\n" + sign_err;
        }
#endif
        fs::remove(utf8_path(out_module), ec);
        fs::rename(utf8_path(tmp), utf8_path(out_module), ec);
        if (ec) return "Cannot store the game: " + ec.message();
        return "";
    };

    std::string err = compile_all(!ctx.empty());
    if (err.empty()) err = link();
    bool retried = false;
    if (!err.empty() && cache.hits() > 0) {
        // A cached object should never break the link, but a damaged cache must not stop the game from building:
        // drop it and build everything from the C.
        std::fprintf(stderr, "tcc build: the link failed with %d cached objects; building them all again\n", cache.hits());
        cache.clear();
        retried = true;
        err = compile_all(!ctx.empty());
        if (err.empty()) err = link();
    }
    if (!err.empty()) return err;

    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::string line;
    if (!ctx.empty()) {
        line = cache.finish(ctx, "TinyCC", sources.size(), secs);  // (only after a build that worked)
        if (retried) line += " (the link failed with cached objects once, so they were all compiled again)";
    } else {
        char buf[96];
        std::snprintf(buf, sizeof buf, "TinyCC: compiled and linked in %.1f s (this build keeps no cache)", secs);
        line = buf;
    }
    std::fprintf(stderr, "%s\n", line.c_str());
    if (report) {
        report->objects = sources.size();
        report->from_cache = cache.hits();
        report->retried = retried;
        report->seconds = secs;
        report->line = line;
    }
    return "";
}

}  // namespace ntr
