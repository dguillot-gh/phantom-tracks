// The clang build's folder (frontend/src/build_folder.hpp): one that another version left behind is cleared, and its
// headers are never used for this version's C.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "build_folder.hpp"

namespace fs = std::filesystem;
namespace bf = ntr::build_folder;

// (not assert: the tests run in Release builds too, where NDEBUG turns assert off)
static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

static void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

static std::string read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static void unpack(const fs::path& tools) {
    write(tools / "tcc" / "include" / "stddef.h", "new");
    write(tools / "rt" / "ntr" / "recomp.h", "new");
}

int main() {
    const fs::path tmp = fs::temp_directory_path() /
        ("ntr_build_folder_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path opt = tmp / "opt", tools = tmp / "tools";

    // Nothing there: nothing to do.
    CHECK(bf::clear(opt).empty());

    // An older version's folder: its headers are refused while it is there, and gone once it is cleared.
    write(opt / "rt" / "ntr" / "recomp.h", "old");
    write(opt / "inc" / "stddef.h", "old");
    write(opt / "gen" / "funcs_000.c", "old");
    fs::create_directories(opt / "clang");
    unpack(tools);
    CHECK(!bf::take_headers(tools, opt).empty());
    CHECK(bf::clear(opt).empty());
    CHECK(!fs::exists(opt));
    CHECK(bf::take_headers(tools, opt).empty());
    CHECK(read(opt / "rt" / "ntr" / "recomp.h") == "new");
    CHECK(read(opt / "inc" / "stddef.h") == "new");
    CHECK(!fs::exists(opt / "gen"));

    // Headers that are not there are an error, not a build without them.
    fs::remove_all(tools);
    CHECK(bf::clear(opt).empty());
    CHECK(!bf::take_headers(tools, opt).empty());

#ifdef _WIN32
    // A file in use (Windows does not remove one): cleared once it is let go, and said when it never is.
    write(opt / "clang" / "clang.exe", "x");
    {
        std::ifstream hold(opt / "clang" / "clang.exe", std::ios::binary);
        CHECK(!bf::clear(opt, std::chrono::milliseconds(150)).empty());
        std::thread later([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            hold.close();
        });
        CHECK(bf::clear(opt, std::chrono::milliseconds(10000)).empty());
        later.join();
    }
    CHECK(!fs::exists(opt));
#endif

    std::error_code ec;
    fs::remove_all(tmp, ec);
    if (failures) return 1;
    std::printf("build_folder: all passed\n");
    return 0;
}
