// The game build's TinyCC half (frontend/src/game_compile.cpp) through app updates: each step builds a small game
// module from its own C, loads it and calls it, so a stale object linked after an update would give a wrong answer.
// Linux and macOS only (the Windows link needs TinyCC's lib folder, which the app unpacks from its assets).
#include "game_compile.hpp"

#include <dlfcn.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                  \
        }                                                                \
    } while (0)

static void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

#ifdef __APPLE__
static constexpr const char* kExt = ".dylib";
#else
static constexpr const char* kExt = ".so";
#endif
static const fs::path root = fs::temp_directory_path() / "ntr_test_game_compile";
static const fs::path gen = root / "work" / "gen", rt = root / "rt", game = root / "game";
static const fs::path module = game / (std::string("game") + kExt), cache = game / "objcache" / "tcc";
static int step = 0;

// Builds the module and returns what its answer() gives (-1: the build failed or the module would not load).
static int build(const std::string& compiler, ntr::CompileReport& r) {
    std::atomic<int> progress{0};
    r = {};
    const std::string err = ntr::compile_game_module(gen.string(), NTR_TEST_TCC_DIR, rt.string(), module.string(),
                                                     compiler, progress, &r);
    if (!err.empty()) {
        std::fprintf(stderr, "build failed: %s\n", err.c_str());
        return -1;
    }
    // (a copy per step: the loader would hand back an earlier step's module for the same path)
    const fs::path copy = root / ("load" + std::to_string(step++) + kExt);
    fs::copy_file(module, copy, fs::copy_options::overwrite_existing);
    void* h = dlopen(copy.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        std::fprintf(stderr, "dlopen failed: %s\n", dlerror());
        return -1;
    }
    const auto answer = reinterpret_cast<int (*)()>(dlsym(h, "answer"));
    const int v = answer ? answer() : -1;
    dlclose(h);
    return v;
}

static size_t cached_objects() {
    size_t n = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(cache, ec))
        if (e.path().extension() == ".o") n++;
    return n;
}

static bool has(const std::string& line, const char* text) { return line.find(text) != std::string::npos; }

int main() {
    fs::remove_all(root);
    // The game: three C files like the recompiler's (funcs.h shared, a runtime header from rt/).
    write(rt / "rt.h", "#define BASE 40\n");
    write(gen / "funcs.h", "#include \"rt.h\"\nint part_a(void);\nint part_b(void);\n");
    write(gen / "funcs_000.c",
          "#include \"funcs.h\"\n"
          "void *memcpy(void *, const void *, unsigned long);\n"
          "int part_a(void) { int b = BASE; int out = 0; memcpy(&out, &b, sizeof(out)); return out; }\n");
    write(gen / "funcs_001.c", "#include \"funcs.h\"\nint part_b(void) { return 2; }\n");
    write(gen / "func_table.c", "#include \"funcs.h\"\nint answer(void) { return part_a() + part_b(); }\n");
    ntr::CompileReport r;

    // 1. First build: nothing cached.
    CHECK(build("tinycc A", r) == 42);
    CHECK(r.objects == 3 && r.from_cache == 0 && !r.retried);
    CHECK(has(r.line, "nothing was cached yet"));
    CHECK(cached_objects() == 3);
    CHECK(fs::is_regular_file(cache / "last-build.txt") && fs::is_regular_file(cache / "context.txt"));

    // 2. An update that changed nothing the build reads (the launcher, the renderer): everything is reused.
    CHECK(build("tinycc A", r) == 42);
    CHECK(r.from_cache == 3);
    CHECK(has(r.line, "nothing changed since the last build"));

    // 3. An update that changed a runtime header and nothing else: every object is compiled again. A stale object
    //    would still return BASE 40.
    write(rt / "rt.h", "#define BASE 50\n");
    CHECK(build("tinycc A", r) == 52);
    CHECK(r.from_cache == 0);
    CHECK(has(r.line, "(an app update)"));
    CHECK(cached_objects() == 3);  // (the old generation dropped)

    // 4. An update that brought another TinyCC: nothing is reused.
    CHECK(build("tinycc B", r) == 52);
    CHECK(r.from_cache == 0);
    CHECK(has(r.line, "(an app update)"));

    // 5. An update whose recompiler wrote one file differently: only that file is compiled again.
    write(gen / "funcs_001.c", "#include \"funcs.h\"\nint part_b(void) { return 3; }\n");
    CHECK(build("tinycc B", r) == 53);
    CHECK(r.from_cache == 2);
    CHECK(has(r.line, "1 C file changed"));
    CHECK(cached_objects() == 3);

    // 6. ... and one that changed funcs.h (a function added): every file includes it, so nothing is reused.
    write(gen / "funcs.h", "#include \"rt.h\"\nint part_a(void);\nint part_b(void);\nint part_c(void);\n");
    CHECK(build("tinycc B", r) == 53);
    CHECK(r.from_cache == 0);

    // 7. A damaged cache (a disk fault, a copy cut short by hand): the link fails, everything is compiled again,
    //    and the game is right.
    for (const auto& e : fs::directory_iterator(cache))
        if (e.path().extension() == ".o") write(e.path(), "not an object");
    CHECK(build("tinycc B", r) == 53);
    CHECK(r.retried && r.from_cache == 0);
    CHECK(build("tinycc B", r) == 53);  // (and the cache is good again)
    CHECK(r.from_cache == 3 && !r.retried);

    // 8. A build without TinyCC's identity keeps no cache.
    fs::remove_all(cache);
    CHECK(build("", r) == 53);
    CHECK(r.from_cache == 0 && !fs::exists(cache));

    fs::remove_all(root);
    if (failures == 0) std::printf("game_compile: all passed\n");
    return failures == 0 ? 0 : 1;
}
