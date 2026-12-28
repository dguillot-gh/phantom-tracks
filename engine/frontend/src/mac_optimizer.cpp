#include "mac_optimizer.hpp"

#include <fcntl.h>
#include <spawn.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include <vector>

#include "build_folder.hpp"
#include "game_compile.hpp"
#include "mac_app.hpp"
#include "obj_cache.hpp"
#include "pc_optimizer.hpp"

extern char** environ;

namespace fs = std::filesystem;

namespace ntr {
namespace {

#if defined(__aarch64__)
constexpr const char* kArch = "arm64";
#else
constexpr const char* kArch = "x86_64";
#endif

fs::path g_clang_dir;
std::string g_last_error;  // why clang failed, for the TinyCC build that does not exist here

fs::path clang_dir() { return g_clang_dir.empty() ? mac_app::clang_folder() : g_clang_dir; }

// Runs a program, its output to `log`; returns the exit code.
int run(const std::vector<std::string>& cmd, const fs::path& log) {
    std::vector<char*> argv;
    for (const std::string& a : cmd) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, STDOUT_FILENO, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&fa, STDOUT_FILENO, STDERR_FILENO);
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, argv[0], &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) return -1;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string tail(const fs::path& log) {
    std::ifstream f(log, std::ios::binary);
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return s.size() > 1500 ? s.substr(s.size() - 1500) : s;
}

uint64_t memory_bytes() {
    uint64_t bytes = 0;
    size_t len = sizeof bytes;
    return sysctlbyname("hw.memsize", &bytes, &len, nullptr, 0) == 0 ? bytes : 0;
}

}  // namespace

void set_mac_clang_dir(const fs::path& dir) { g_clang_dir = dir; }

std::string mac_system_tbd(const std::string& arch) {
    const std::string target = "[ " + arch + "-macos ]";
    return "--- !tapi-tbd\ntbd-version: 4\ntargets: " + target +
           "\ninstall-name: '/usr/lib/libSystem.B.dylib'\nexports:\n  - targets: " + target +
           "\n    symbols: [ _memcpy, _memmove, _memset, _memset_pattern16, _memcmp, _bzero, ___bzero, _strlen, _abort,\n"
           "               ___chkstk_darwin, dyld_stub_binder ]\n...\n";
}

bool pc_opt_available() { return true; }  // (without its clang the build says what is missing)

fs::path pc_opt_dir(const fs::path& data_dir) { return data_dir / "opt"; }

std::string pc_clang_build(const fs::path& data_dir, const fs::path& out_module, std::atomic<int>& progress) {
    std::error_code ec;
    const fs::path opt = pc_opt_dir(data_dir), gen = opt / "gen", obj = opt / "obj", tools = clang_dir();
    std::ofstream log(data_dir / "opt-build.log", std::ios::app);
    progress = 0;
    const auto t0 = std::chrono::steady_clock::now();
    const auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    const auto fail = [&](const std::string& why) {
        log << "failed: " << why << "\n";
        std::fprintf(stderr, "clang build failed: %s\n", why.c_str());
        return g_last_error = why;
    };
    if (!fs::is_regular_file(tools / "clang", ec) || !fs::is_regular_file(tools / "lld", ec))
        return fail("the app's compiler is missing (" + tools.string() + "). Download Phantom Tracks again.");

    struct Src { fs::path path; uintmax_t size; };
    std::vector<Src> sources;
    uintmax_t total = 0;
    for (const auto& e : fs::directory_iterator(gen, ec))
        if (e.path().extension() == ".c") sources.push_back({e.path(), e.file_size(ec)}), total += sources.back().size;
    if (sources.empty()) return fail("no C to compile in " + gen.string());
    // Biggest first, so the last files to finish are small ones.
    std::sort(sources.begin(), sources.end(), [](const Src& a, const Src& b) { return a.size > b.size; });
    fs::create_directories(obj, ec);
    const fs::path tbd = opt / "libSystem.tbd";
    std::ofstream(tbd, std::ios::binary) << mac_system_tbd(kArch);

    // Every core, up to 16 (the player waits for this build), with about 1 GB of the Mac's memory each.
    unsigned jobs = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    if (const uint64_t mem = memory_bytes()) jobs = unsigned(std::max<uint64_t>(1, std::min<uint64_t>(jobs, mem >> 30)));
    log << "clang build: " << sources.size() << " files, " << (total >> 20) << " MB of C, " << jobs << " at once, -O2\n";
    const std::vector<std::string> flags = {"--no-default-config", std::string("--target=") + kArch + "-apple-macos13",
                                            "-O2", "-w", "-c", "-ffreestanding", "-fno-stack-protector",
                                            "-nostdinc"};
    std::string flags_text;
    for (const std::string& f : flags) flags_text += " " + f;
    // Objects a build before this one compiled from the same C with the same headers and the same clang are copied.
    const std::string clang_id = obj_cache::file_sha1(tools / "version.txt");
    const std::string ctx = clang_id.empty() ? ""
        : obj_cache::context(gen, {opt / "inc", opt / "rt"}, "clang " + clang_id + flags_text + " -DNTR_GAME_MODULE=1");
    obj_cache::Cache cache(out_module.parent_path() / "objcache" / "clang");
    std::mutex m;
    std::string error;
    double compiled = 0;
    const auto build = [&](bool use_cache) {
        std::atomic<size_t> next{0};
        std::atomic<uintmax_t> done{0};
        error.clear();
        std::vector<std::thread> pool;
        for (unsigned j = 0; j < jobs; j++)
            pool.emplace_back([&] {
                for (size_t i; (i = next++) < sources.size();) {
                    {
                        std::lock_guard<std::mutex> l(m);
                        if (!error.empty()) return;
                    }
                    const Src& s = sources[i];
                    const std::string stem = s.path.stem().string();
                    const fs::path o = obj / (stem + ".o"), tmp = obj / (stem + ".o.tmp"), lg = obj / (stem + ".log");
                    const std::string k = use_cache ? obj_cache::key(ctx, s.path) : "";
                    if (!cache.fetch(k, o)) {
                        std::vector<std::string> cmd{(tools / "clang").string()};
                        cmd.insert(cmd.end(), flags.begin(), flags.end());
                        cmd.insert(cmd.end(), {"-isystem", (opt / "inc").string(), "-I" + gen.string(),
                                               "-I" + (opt / "rt").string(), "-DNTR_GAME_MODULE=1", s.path.string(), "-o",
                                               tmp.string()});
                        std::error_code rec;
                        if (run(cmd, lg) != 0 || (fs::rename(tmp, o, rec), rec)) {
                            std::lock_guard<std::mutex> l(m);
                            if (error.empty()) error = "compiling " + s.path.filename().string() + " failed:\n" + tail(lg);
                            return;
                        }
                        cache.store(k, o);
                    }
                    progress = int(95 * (done += s.size) / std::max<uintmax_t>(1, total));
                }
            });
        for (auto& t : pool) t.join();
        compiled = secs();
        if (!error.empty()) return;
        const fs::path tmp = out_module.string() + ".tmp", lg = opt / "link.log";
        std::vector<std::string> cmd{(tools / "lld").string(), "-flavor", "darwin", "-dylib", "-arch", kArch,
                                     "-platform_version", "macos", "13.0", "13.0", "-adhoc_codesign", "-install_name",
                                     "@rpath/" + out_module.filename().string(), "-o", tmp.string()};
        for (const Src& s : sources) cmd.push_back((obj / (s.path.stem().string() + ".o")).string());
        cmd.push_back(tbd.string());
        fs::create_directories(out_module.parent_path(), ec);
        if (run(cmd, lg) != 0) {
            error = "linking failed:\n" + tail(lg);
            return;
        }
        // (a new file, never the old one written over: macOS remembers a file's signature)
        fs::remove(out_module, ec);
        fs::rename(tmp, out_module, ec);
        if (ec) error = "cannot store " + out_module.string() + ": " + ec.message();
    };
    build(!ctx.empty());
    if (!error.empty() && cache.hits() > 0) {
        log << "the build failed with " << cache.hits() << " cached objects (" << error << "); compiling them all again\n";
        cache.clear();
        build(!ctx.empty());
    }
    if (!error.empty()) {
        fail(error);
    } else {
        char line[160];
        std::snprintf(line, sizeof line, "done: compile %.1f s (%d of %zu from the cache), link %.1f s, %ju MB\n", compiled,
                      cache.hits(), sources.size(), secs() - compiled, uintmax_t(fs::file_size(out_module, ec) >> 20));
        log << line;
        if (!ctx.empty()) log << cache.finish(ctx, "clang", sources.size(), secs()) << "\n";
        std::fprintf(stderr, "clang build %s", line);
    }
    build_folder::clear(opt);
    progress = 100;
    return error;
}

// game_compile.hpp, whose TinyCC the Mac app does not carry: the launcher asks for it only after clang failed.
std::string tcc_identity() { return ""; }

std::string compile_game_module(const std::string&, const std::string&, const std::string&, const std::string&,
                                const std::string&, std::atomic<int>&, CompileReport*) {
    return "Building the game failed: " + (g_last_error.empty() ? std::string("no compiler") : g_last_error);
}

}  // namespace ntr
