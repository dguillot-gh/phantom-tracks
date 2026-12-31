// The launcher continue picture (continue_capture.hpp): canvas scale,
// exact menu scales, blank/oversize refusal, the widescreen fallback crop,
// and the clear-before-state / atomic-write staleness rule. Synthetic
// pixels only, no game data.
#include "continue_capture.hpp"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace ntr::continue_capture;

static Picture patterned(int w, int h) {
    Picture p;
    p.w = w, p.h = h;
    p.px.resize(size_t(w) * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            p.px[size_t(y) * w + x] =
                0xFF000000u | uint32_t((x * 7 + y * 3) & 255) << 16 | uint32_t((x * 5) & 255) << 8 | uint32_t((y * 11) & 255);
    return p;
}

int main() {
    // Canvas: a 4x floor for the vector text, the renderer's own scale at
    // and above it (no invented renderer detail, no decimation).
    assert(canvas_scale(1) == 4 && canvas_scale(2) == 4 && canvas_scale(4) == 4);
    assert(canvas_scale(6) == 6 && canvas_scale(8) == 8 && canvas_scale(0) == 4);

    // Every menu scale on its canvas is kept exactly, pixels included.
    for (int s : {4, 6, 8}) {
        Picture p = patterned(256 * s, 192 * s);
        const uint32_t corner = p.px.back();
        assert(prepare(p) && p.w == 256 * s && p.h == 192 * s && p.px.back() == corner);
    }
    {  // a wide bottom screen at 4x stays whole and under the reader limit
        Picture p = patterned((256 + 170) * 4, 192 * 4);
        assert(prepare(p) && p.w == 1704 && p.h == 768);
    }
    {  // only a hand-edited scale above 8x comes down, to 8x height
        Picture p = patterned(256 * 12, 192 * 12);
        assert(prepare(p) && p.h == 192 * 8 && p.w == 256 * 8);
    }
    // Blank, fade, short and tiny: no picture, the launcher falls back.
    { Picture p; p.w = 1024, p.h = 768, p.px.assign(size_t(1024) * 768, 0xFF101018u); assert(!prepare(p) && p.empty()); }
    { Picture p = patterned(1024, 768); p.px.resize(100); assert(!prepare(p)); }
    { Picture p = patterned(32, 24); assert(!prepare(p)); }
    { Picture p = patterned(5000, 768); assert(prepare(p) && p.w == 4096); }  // box-averaged to the reader bound

    // Fallback bottom half: plain, and the widescreen middle crop.
    {
        std::vector<uint32_t> both(size_t(256) * 384, 0xFF000000u);
        for (size_t i = size_t(256) * 192; i < both.size(); i++) both[i] = 0xFF336699u;
        const Picture p = bottom_half(both, 256, 384, 0, 0);
        assert(p.w == 256 && p.h == 192 && p.px[0] == 0xFF336699u);
    }
    {
        const int w = (256 + 170) * 4, h = 192 * 4 * 2;  // top wide, bottom in the middle
        std::vector<uint32_t> both(size_t(w) * h, 0xFF000000u);
        for (int y = h / 2; y < h; y++)
            for (int x = 85 * 4; x < 85 * 4 + 256 * 4; x++) both[size_t(y) * w + x] = 0xFFAA5522u;
        const Picture p = bottom_half(both, w, h, 85, 0);
        assert(p.w == 1024 && p.h == 768 && p.px[0] == 0xFFAA5522u && p.px.back() == 0xFFAA5522u);
        const Picture wide = bottom_half(both, w, h, 85, 1);  // the bottom is the wide one: whole
        assert(wide.w == w && wide.h == 768);
        assert(bottom_half(both, w, 1, 85, 0).empty());
    }

    // Staleness and atomicity in a scratch states folder.
    const fs::path dir = fs::temp_directory_path() / "ntr-continue-capture-test";
    fs::create_directories(dir);
    auto writer = [](const fs::path& path, const uint32_t*, int w, int h) {
        std::ofstream f(path, std::ios::binary);
        f << w << "x" << h;
        return bool(f);
    };
    Picture p = patterned(1024, 768);
    assert(prepare(p));
    clear(dir);
    assert(write(dir, p, writer) && fs::exists(dir / "resume_bottom.png") &&
           !fs::exists(dir / "resume_bottom.png.part"));
    clear(dir);  // before a new state: the old picture is gone first
    assert(!fs::exists(dir / "resume_bottom.png"));
    auto failing = [](const fs::path& path, const uint32_t*, int, int) {
        std::ofstream(path) << "half";
        return false;
    };
    assert(!write(dir, p, failing) && !fs::exists(dir / "resume_bottom.png") &&
           !fs::exists(dir / "resume_bottom.png.part"));
    assert(!write(dir, Picture{}, writer));
    std::error_code ec;
    fs::remove_all(dir, ec);
    std::printf("continue capture ok\n");
}
