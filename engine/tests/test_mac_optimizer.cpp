// The Mac app's game build (frontend/src/mac_optimizer.cpp) with a small made-up game: test_mac_optimizer <clang folder>
// compiles it twice with the app's packed clang, loads the result and calls it.
#include <dlfcn.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "mac_optimizer.hpp"
#include "pc_optimizer.hpp"

namespace fs = std::filesystem;

static void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

static int build_and_call(const fs::path& root, const std::string& answer) {
    const fs::path opt = ntr::pc_opt_dir(root), out = root / "game" / "libtest_game.dylib";
    write(opt / "inc" / "string.h", "void *memcpy(void *, const void *, __SIZE_TYPE__);\nvoid *memset(void *, int, __SIZE_TYPE__);\n");
    write(opt / "rt" / "rt.h", "int other(int);\n");
    write(opt / "gen" / "a.c", "#include <string.h>\n#include \"rt.h\"\n"
          "int answer(int n) { char big[70000]; memset(big, n, sizeof big); char two[70000]; memcpy(two, big, sizeof two);\n"
          "  return two[n] - n + other(n); }\n");
    write(opt / "gen" / "b.c", "#include \"rt.h\"\nstatic int (*volatile f)(int);\nstatic int g(int n) { return n + " + answer +
          "; }\nint other(int n) { f = g; return f(n); }\n");
    std::atomic<int> progress{0};
    const std::string err = ntr::pc_clang_build(root, out, progress);
    if (!err.empty()) return std::fprintf(stderr, "build failed: %s\n", err.c_str()), -1;
    void* lib = dlopen(out.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib) return std::fprintf(stderr, "dlopen: %s\n", dlerror()), -1;
    auto f = reinterpret_cast<int (*)(int)>(dlsym(lib, "answer"));
    const int r = f ? f(2) : -1;
    dlclose(lib);
    return r;
}

int main(int argc, char** argv) {
    if (argc < 2) return std::fprintf(stderr, "usage: test_mac_optimizer <clang folder>\n"), 2;
    ntr::set_mac_clang_dir(argv[1]);
    const fs::path root = fs::temp_directory_path() / "ntr test mac optimizer";  // (a space, as in Application Support)
    fs::remove_all(root);
    const int a = build_and_call(root, "40"), b = build_and_call(root, "50");  // (the second: one object from the cache)
    std::printf("answers: %d (42), %d (52)\n", a, b);
    fs::remove_all(root);
    return a == 42 && b == 52 ? 0 : 1;
}
