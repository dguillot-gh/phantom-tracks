// Native macOS optimised game-module compiler (pc_optimizer.hpp interface).
// Uses the system Apple Clang when Xcode Command Line Tools are installed (probed via `xcode-select -p`
// so macOS never triggers a GUI install prompt). Falls back to TinyCC when unavailable or on error.
#include "pc_optimizer.hpp"

#include "build_folder.hpp"
#include "obj_cache.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <mutex>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace ntr {

const ClangPackEntry kClangPack[] = {};
const int kClangPackCount = 0;

namespace {

int run_argv(const char* prog, const std::vector<std::string>& args, const fs::path* log_path = nullptr) {
    const pid_t pid = fork();
    if (pid == 0) {
        if (log_path) {
            const int fd = open(log_path->c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) {
                dup2(fd, STDOUT_FILENO);
                dup2(fd, STDERR_FILENO);
                close(fd);
            }
        } else {
            const int fd = open("/dev/null", O_WRONLY);
            if (fd >= 0) {
                dup2(fd, STDOUT_FILENO);
                dup2(fd, STDERR_FILENO);
                close(fd);
            }
        }
        std::vector<char*> argv;
        argv.reserve(args.size() + 2);
        argv.push_back(const_cast<char*>(prog));
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        execvp(prog, argv.data());
        _exit(127);
    }
    if (pid < 0) return -1;
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string tail(const fs::path& log) {
    std::ifstream f(log, std::ios::binary);
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return s.size() > 1500 ? s.substr(s.size() - 1500) : s;
}

std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

}  // namespace

bool pc_opt_available() {
    static const bool avail = []() -> bool {
        // Check `xcode-select -p` first so invoking /usr/bin/clang never opens an install GUI dialog.
        if (run_argv("/usr/bin/xcode-select", {"-p"}) != 0) return false;
        std::error_code ec;
        return fs::is_regular_file("/usr/bin/clang", ec) && fs::is_regular_file("/usr/bin/codesign", ec);
    }();
    return avail;
}

fs::path pc_opt_dir(const fs::path& data_dir) { return data_dir / "opt"; }

std::string pc_clang_build(const fs::path& data_dir, const fs::path& out_module, std::atomic<int>& progress) {
    std::error_code ec;
    const fs::path opt = pc_opt_dir(data_dir), gen = opt / "gen", obj = opt / "obj";
    std::ofstream log(data_dir / "opt-build.log", std::ios::app);
    progress = 0;
    const auto t0 = std::chrono::steady_clock::now();
    const auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };

    if (!pc_opt_available()) return "Apple Clang / Command Line Tools not installed";

    struct Src { fs::path path; uintmax_t size; };
    std::vector<Src> sources;
    uintmax_t total = 0;
    for (const auto& e : fs::directory_iterator(gen, ec)) {
        if (e.path().extension() == ".c") {
            const uintmax_t sz = e.file_size(ec);
            sources.push_back({e.path(), sz});
            total += sz;
        }
    }
    if (sources.empty()) return "no C to compile in " + u8(gen);
    std::sort(sources.begin(), sources.end(), [](const Src& a, const Src& b) { return a.size > b.size; });
    fs::create_directories(obj, ec);

    const unsigned jobs = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    log << "clang build (macOS): " << sources.size() << " files, " << (total >> 20) << " MB of C, " << jobs
        << " at once, -O2\n";

    const std::string flags = "-O2 -w -c -ffreestanding -fno-stack-protector -nostdinc -fvisibility=hidden";
    const std::string clang_sha1 = obj_cache::file_sha1("/usr/bin/clang");
    const std::string ctx = clang_sha1.empty()
                                ? ""
                                : obj_cache::context(gen, {opt / "inc", opt / "rt"},
                                                     "mac-clang " + clang_sha1 + " " + flags + " -DNTR_GAME_MODULE=1");
    obj_cache::Cache cache(out_module.parent_path() / "objcache" / "clang");

    std::mutex m;
    std::string error;
    double compiled = 0;

    const auto build = [&](bool use_cache) {
        std::atomic<size_t> next{0};
        std::atomic<uintmax_t> done{0};
        error.clear();
        for (const auto& e : fs::directory_iterator(obj, ec))
            if (e.path().extension() == ".o") fs::remove(e.path(), ec);

        std::vector<std::thread> pool;
        for (unsigned j = 0; j < jobs; j++) {
            pool.emplace_back([&] {
                for (size_t i; (i = next++) < sources.size();) {
                    {
                        std::lock_guard<std::mutex> l(m);
                        if (!error.empty()) return;
                    }
                    const Src& s = sources[i];
                    const fs::path o = obj / (u8(s.path.stem()) + ".o");
                    const fs::path tmp = obj / (u8(s.path.stem()) + ".o.tmp");
                    const std::string k = use_cache ? obj_cache::key(ctx, s.path) : "";
                    if (cache.fetch(k, o)) {
                        progress = int(95 * (done += s.size) / std::max<uintmax_t>(1, total));
                        continue;
                    }
                    const std::vector<std::string> cargs = {
                        "-O2", "-w", "-c", "-ffreestanding", "-fno-stack-protector", "-nostdinc",
                        "-fvisibility=hidden", "-isystem", u8(opt / "inc"), "-I", u8(gen), "-I", u8(opt / "rt"),
                        "-DNTR_GAME_MODULE=1", u8(s.path), "-o", u8(tmp),
                    };
                    const fs::path lg = obj / (u8(s.path.stem()) + ".log");
                    std::error_code rec;
                    if (run_argv("/usr/bin/clang", cargs, &lg) != 0 || (fs::rename(tmp, o, rec), rec)) {
                        std::lock_guard<std::mutex> l(m);
                        if (error.empty()) error = "compiling " + u8(s.path.filename()) + " failed:\n" + tail(lg);
                        return;
                    }
                    cache.store(k, o);
                    progress = int(95 * (done += s.size) / std::max<uintmax_t>(1, total));
                }
            });
        }
        for (auto& t : pool) t.join();
        compiled = secs();
        if (!error.empty()) return;

        const fs::path tmp = u8(out_module) + ".tmp";
        // Modern Apple ld requires libSystem.dylib for every Mach-O dylib (also provides SIMD memcpy/memset).
        std::vector<std::string> largs = {
            "-dynamiclib", "-Wl,-exported_symbol,_ntr_game_load", "-nostdlib", "-lSystem", "-o", u8(tmp),
        };
        for (const auto& e : fs::directory_iterator(obj, ec))
            if (e.path().extension() == ".o") largs.push_back(u8(e.path()));

        const fs::path lg = opt / "link.log";
        fs::create_directories(out_module.parent_path(), ec);
        if (run_argv("/usr/bin/clang", largs, &lg) != 0) {
            error = "linking failed:\n" + tail(lg);
            fs::remove(tmp, ec);
            return;
        }
        const fs::path sign_lg = opt / "codesign.log";
        if (run_argv("/usr/bin/codesign", {"-f", "-s", "-", u8(tmp)}, &sign_lg) != 0) {
            error = "codesign failed:\n" + tail(sign_lg);
            fs::remove(tmp, ec);
            return;
        }
        fs::remove(out_module, ec);
        fs::rename(tmp, out_module, ec);
        if (ec) error = "cannot store " + u8(out_module) + ": " + ec.message();
    };

    build(!ctx.empty());
    if (!error.empty() && cache.hits() > 0) {
        log << "the build failed with " << cache.hits() << " cached objects (" << error << "); compiling them all again\n";
        cache.clear();
        build(!ctx.empty());
    }
    std::string cache_line;
    if (error.empty() && !ctx.empty())
        cache_line = cache.finish(ctx, "clang", sources.size(), secs());
    if (error.empty()) {
        char line[160];
        std::snprintf(line, sizeof line, "done: compile %.1f s (%d of %zu from the cache), link %.1f s, %ju MB\n",
                      compiled, cache.hits(), sources.size(), secs() - compiled,
                      uintmax_t(fs::file_size(out_module, ec) >> 20));
        log << line;
        if (!cache_line.empty()) log << cache_line << "\n";
        std::fprintf(stderr, "clang build %s", line);
    } else {
        log << "failed: " << error << "\n";
        std::fprintf(stderr, "clang build failed: %s\n", error.c_str());
    }
    build_folder::clear(opt);
    progress = 100;
    return error;
}

}  // namespace ntr
