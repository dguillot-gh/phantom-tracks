// The launcher's openings (frontend/src/opening_video.hpp), on made-up pictures: what we write as JPEG is what SDL reads,
// the file only opens whole and for its own ROM, the loop's length, and the page's buttons.
#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "launcher_ux_logic.hpp"
#include "opening_video.hpp"

namespace ov = ntr::opening_video;
namespace fs = std::filesystem;
static int failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); failed++; } } while (0)

static std::vector<uint32_t> picture(int w, int h, int t) {
    std::vector<uint32_t> p(size_t(w) * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const int r = int(127 + 120 * std::sin((x + t) * .031)), g = int(127 + 120 * std::sin(y * .023 + t * .1)), b = (x + y + t) / 8 & 255;
            p[size_t(y) * w + x] = 0xFF000000u | uint32_t(r) << 16 | uint32_t(g) << 8 | uint32_t(b);
        }
    return p;
}

int main() {
    {
        const int w = 320, h = 240;
        const auto p = picture(w, h, 3);
        std::vector<uint8_t> jpeg;
        ov::encode_jpeg(p.data(), w, h, w, 90, jpeg);
        std::vector<uint32_t> back(p.size());
        CHECK(SDL_ConvertPixels(w, h, SDL_PIXELFORMAT_MJPG, jpeg.data(), int(jpeg.size()), SDL_PIXELFORMAT_ARGB8888, back.data(), w * 4));
        double e = 0;
        for (size_t i = 0; i < p.size(); i++)
            for (int c = 0; c < 24; c += 8) e += std::pow(double(p[i] >> c & 255) - double(back[i] >> c & 255), 2);
        e = std::sqrt(e / double(p.size() * 3));
        std::printf("jpeg: %zu bytes, error %.2f\n", jpeg.size(), e);
        CHECK(e < 6);
        std::vector<uint8_t> nv12(size_t(w) * h * 3 / 2);
        CHECK(SDL_ConvertPixels(w, h, SDL_PIXELFORMAT_MJPG, jpeg.data(), int(jpeg.size()), SDL_PIXELFORMAT_NV12, nv12.data(), w));
        double ey = 0;
        for (size_t i = 0; i < p.size(); i++) {
            const double y = .299 * (p[i] >> 16 & 255) + .587 * (p[i] >> 8 & 255) + .114 * (p[i] & 255);
            ey += std::abs(y - nv12[i]);
        }
        CHECK(ey / double(p.size()) < 3);
    }
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path() / ("pt-opening-test-" + std::to_string(SDL_GetPerformanceCounter()));
    const fs::path file = dir / "sub" / "a.ptv";
    {
        ov::Recorder r;
        const ov::Range range{100, 200};  // 50 pictures, 15 of them the turn back to the start
        CHECK(r.start(file, "key", range));
        CHECK(!r.wants(99) && r.wants(100) && !r.wants(101) && r.wants(102));
        bool done = false;
        for (uint64_t f = 90; f < 260; f++)
            if (r.wants(f)) { CHECK(!done); done = r.add(picture(1280, 720, int(f)), 1280, 720); }
        CHECK(done && r.on() && fs::exists(file));
        ov::Reader in;
        CHECK(!in.open(file, "another"));
        CHECK(in.open(file, "key") && in.count == 35 && in.w == ov::kW && in.h == ov::kH);
        std::vector<uint8_t> first, j;
        CHECK(in.next(first));
        for (int i = 1; i < 35; i++) CHECK(in.next(j));
        CHECK(in.next(j) && j == first);  // round again
        in.open(dir / "none", "key");
        fs::resize_file(file, fs::file_size(file) / 2, ec);
        CHECK(in.open(file, "key"));
        bool whole = true;
        for (int i = 0; i < 35 && whole; i++) whole = in.next(j);
        CHECK(!whole);
    }
    {
        ov::Recorder r;  // a window that gives nothing but one colour: no file
        CHECK(r.start(dir / "b.ptv", "key", {0, 200}));
        CHECK(r.add(std::vector<uint32_t>(1280 * 720, 0xFF000000u), 1280, 720) && !r.on());
        CHECK(!fs::exists(dir / "b.ptv"));
        ov::Recorder small;
        CHECK(small.start(dir / "c.ptv", "key", {0, 200}) && small.add(picture(640, 480, 0), 640, 480) && !small.on());
    }
    fs::remove_all(dir, ec);
    using namespace ntr::launcher_ux;
    for (double W : {1280.0, 1680.0, 1920.0})
        for (int game = 0; game < 2; game++)
            for (bool resume : {false, true}) {
                const OpeningPage p = opening_page(game, game, resume, true, W);
                const double ox = picker_offset(W), right = p.details.x + p.details.w;
                for (double y : {p.line.y, p.details.y + p.details.h}) {
                    const double seam = picker_seam_x(game, y) + ox;
                    CHECK(game == 0 ? right < seam && p.play.x >= 0 : p.line.x > seam && right < W);
                }
                CHECK(p.play.w > 100 && p.details.y + p.details.h < p.bar.y && p.quit.x + p.quit.w <= W - 39 && p.options.x == p.bar.x);
                CHECK(resume ? p.resume.w > 0 && p.resume.x + p.resume.w < p.play.x : p.resume.w == 0);
            }
    CHECK(clamp_openings(-1) == 0 && clamp_openings(4) == 0 && clamp_openings(1) == 1);
    for (double W : {1280.0, 1680.0})
        for (bool resume : {false, true})
            for (bool boss : {false, true}) {
                const StripPage p = strip_page(resume, boss, W);
                CHECK(p.details.x + p.details.w == W - 40 && p.play.x + p.play.w < p.details.x);
                CHECK(resume ? p.resume.x > kStripW && p.resume.x + p.resume.w < p.play.x : p.resume.w == 0 && p.play.x > kStripW);
                CHECK((p.foot[0].w > 0) == boss && p.foot[1].w > 0 && p.foot[2].y + p.foot[2].h < 720 && p.foot[1].x + p.foot[1].w < kStripW);
            }
    CHECK(flat_scroll(0, 7, 20) == 1 && flat_scroll(5, 2, 20) == 2 && flat_scroll(99, -1, 20) == 13 && flat_scroll(3, 1, 4) == 0);
    if (!failed) std::printf("ok\n");
    return failed ? 1 : 0;
}
