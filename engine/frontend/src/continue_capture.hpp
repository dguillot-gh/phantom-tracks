// The launcher continue picture: the bottom screen already in hand when the
// resume state is taken, at the renderer's own resolution, with the
// presenter's vector HD text composited over it (GlPresenter::
// read_continue_screen). No renderer is reconfigured and no emulated frame
// is run for it: a scale change reallocates (blanks) melonDS's sprite,
// display-capture and 3D buffers, its 3D re-render early-outs on an
// identical frame, and the only other route is advancing the game past the
// state being saved. Header only, no game data. The 256x192 thumbnail path
// is untouched; every failure here is "no picture", never a failed save or
// a blocked quit.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

namespace ntr::continue_capture {

struct Picture {
    std::vector<uint32_t> px;  // 0xAARRGGBB rows
    int w = 0, h = 0;
    bool empty() const { return px.empty() || w <= 0 || h <= 0; }
};

// The capture canvas: never below 4x, never below the renderer. Below 4x
// (software 1x, GL 2x) the renderer pixels are shown as exact nearest
// blocks -- no 3D or 2D detail is invented -- and the vector HD text,
// which the renderer picture does not contain at all (HD text on skips the
// DS bitmap letters), is rasterised for real at 4x. At 4x and above the
// canvas is the renderer's own resolution, pixel for pixel.
inline int canvas_scale(int source_scale) { return std::max(4, source_scale); }

// Every scale the menus offer is kept exactly (GL 2/4/6/8x on a 4x-or-more
// canvas). Only a hand-edited scale above 8x is box-averaged down to 8x
// height, so the engine uncompressed PNG stays bounded and the launcher
// reader (4096 a side) always accepts it.
inline constexpr int kMaxHeight = 192 * 8;
inline constexpr int kMaxWidth = 4096;

inline bool blank(const Picture& p) {
    if (p.empty()) return true;
    double sum = 0, sum2 = 0;
    size_t n = 0;
    for (int y = 0; y < p.h; y += 3)
        for (int x = 0; x < p.w; x += 3) {
            const uint32_t v = p.px[size_t(y) * p.w + x];
            const double l = 0.299 * ((v >> 16) & 255) + 0.587 * ((v >> 8) & 255) + 0.114 * (v & 255);
            sum += l, sum2 += l * l, n++;
        }
    if (!n) return true;
    const double mean = sum / double(n);
    return sum2 / double(n) - mean * mean < 64.0;  // the launcher reader rule
}

inline bool prepare(Picture& p) {
    if (p.w < 64 || p.h < 48 || p.w > 8192 || p.h > 8192 ||
        p.px.size() < size_t(p.w) * size_t(p.h))
        return p = {}, false;
    p.px.resize(size_t(p.w) * size_t(p.h));
    if (p.h > kMaxHeight || p.w > kMaxWidth) {
        const double k = std::min(double(kMaxHeight) / p.h, double(kMaxWidth) / p.w);
        const int h = std::max(1, int(p.h * k));
        const int w = std::max(1, int(p.w * k));
        std::vector<uint32_t> out(size_t(w) * h);
        for (int y = 0; y < h; y++) {
            const int y0 = int(int64_t(y) * p.h / h), y1 = std::max(y0 + 1, int(int64_t(y + 1) * p.h / h));
            for (int x = 0; x < w; x++) {
                const int x0 = int(int64_t(x) * p.w / w), x1 = std::max(x0 + 1, int(int64_t(x + 1) * p.w / w));
                uint64_t r = 0, g = 0, b = 0, n = 0;
                for (int sy = y0; sy < y1; sy++)
                    for (int sx = x0; sx < x1; sx++) {
                        const uint32_t v = p.px[size_t(sy) * p.w + sx];
                        r += (v >> 16) & 255, g += (v >> 8) & 255, b += v & 255, n++;
                    }
                out[size_t(y) * w + x] =
                    0xFF000000u | uint32_t(r / n) << 16 | uint32_t(g / n) << 8 | uint32_t(b / n);
            }
        }
        p.px = std::move(out), p.w = w, p.h = h;
    }
    if (p.w > kMaxWidth || blank(p)) return p = {}, false;
    return true;
}

// The fallback when there is no presenter composite: the bottom half of a
// both-screens readback (top then bottom, `h` the two together). A
// widescreen readback is as wide as its wide screen; when the bottom screen
// is not that screen its 256 DS pixels are in the middle, so the middle is
// kept and the blank sides are not.
inline Picture bottom_half(const std::vector<uint32_t>& px, int w, int h, int wide_extra, int wide_layer) {
    if (w <= 0 || h < 2 || px.size() < size_t(w) * size_t(h)) return {};
    const int sh = h / 2;
    const int scale = std::max(1, sh / 192);
    int cw = w, x0 = 0;
    if (wide_extra > 0 && wide_layer != 1 && w > 256 * scale) cw = 256 * scale, x0 = (w - cw) / 2;
    Picture p;
    p.w = cw, p.h = sh;
    p.px.resize(size_t(cw) * sh);
    for (int y = 0; y < sh; y++)
        std::memcpy(p.px.data() + size_t(y) * cw, px.data() + size_t(sh + y) * w + x0, sizeof(uint32_t) * cw);
    return p;
}

// Remove the old picture BEFORE a new resume.state replaces the old one.
// That is the staleness rule: a crash, a blank frame or a failed write can
// leave no resume_bottom.png, but never an old one beside a newer state.
// (The launcher 10-minute check stays as a second layer.)
inline void clear(const std::filesystem::path& states) {
    std::error_code ec;
    std::filesystem::remove(states / "resume_bottom.png", ec);
    ec.clear();
    std::filesystem::remove(states / "resume_bottom.png.part", ec);
}

// writer: bool(const std::filesystem::path&, const uint32_t*, int, int), ntr::write_png.
// Atomic by .part + rename onto the name clear() already vacated (rename
// over an existing file is not portable). False leaves no picture.
template <class Writer>
bool write(const std::filesystem::path& states, const Picture& p, Writer&& writer) {
    if (p.empty()) return false;
    const auto part = states / "resume_bottom.png.part";
    std::error_code ec;
    if (!writer(part, p.px.data(), p.w, p.h)) {
        std::filesystem::remove(part, ec);
        return false;
    }
    std::filesystem::rename(part, states / "resume_bottom.png", ec);
    if (ec) {
        std::error_code e2;
        std::filesystem::remove(part, e2);
        return false;
    }
    return true;
}

}  // namespace ntr::continue_capture
