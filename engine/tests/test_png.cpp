// The slot pictures must survive a path the Windows ANSI code page cannot represent.
#include "png.hpp"

#include <cstdio>
#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

int main() {
    const fs::path dir = fs::temp_directory_path() / "ntr_png_test" / u8"ë 日本";
    fs::create_directories(dir);
    const fs::path file = dir / "slot-01.png";
    fs::remove(file);
    const std::vector<uint32_t> pixels = {0xFF123456, 0xFFABCDEF, 0xFF000000, 0xFFFFFFFF};
    std::vector<uint32_t> back;
    int w = 0, h = 0;
    const bool ok = ntr::write_png(file, pixels.data(), 2, 2) && fs::exists(file) &&
                    ntr::read_png(file, back, w, h) && w == 2 && h == 2 && back == pixels;
    fs::remove_all(dir);
    if (!ok) return std::fprintf(stderr, "PNG round trip failed\n"), 1;
    return 0;
}
