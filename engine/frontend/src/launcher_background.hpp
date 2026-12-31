#pragma once
// The player's own picture behind a game in the PC launcher (Launcher options > Background), as on the phone. The
// chosen PNG or JPG is copied into the game's folder as one PNG no larger than the launcher can show, so it stays when
// the original is moved or deleted, and a camera photo does not cost a hundred megabytes of video memory.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace ntr::launcher_background {

inline constexpr const char* kFile = "launcher_bg.png";
inline constexpr int kMaxW = 2560, kMaxH = 1600;   // what is kept
inline constexpr int kMaxSide = 16384;             // what is read at all
inline constexpr size_t kMaxBytes = 64u << 20;

inline std::filesystem::path file(const std::filesystem::path& game_dir) { return game_dir / kFile; }

// Width and height from a JPEG's frame header; {0, 0} when there is none.
inline std::pair<int, int> jpeg_size(const uint8_t* d, size_t n) {
    if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return {0, 0};
    size_t i = 2;
    while (i + 4 <= n) {
        if (d[i] != 0xFF) return {0, 0};
        const uint8_t m = d[i + 1];
        if (m == 0xFF) { i++; continue; }                                     // fill byte
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }      // no length
        if (m == 0xD9 || m == 0xDA) return {0, 0};                            // picture data before any frame header
        const size_t len = size_t(d[i + 2]) << 8 | d[i + 3];
        if (len < 2 || i + 2 + len > n) return {0, 0};
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            if (len < 7) return {0, 0};
            return {int(d[i + 7]) << 8 | d[i + 8], int(d[i + 5]) << 8 | d[i + 6]};
        }
        i += 2 + len;
    }
    return {0, 0};
}
// Width and height from a PNG's first chunk; {0, 0} when it is not a PNG.
inline std::pair<int, int> png_size(const uint8_t* d, size_t n) {
    static constexpr uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (n < 24 || std::memcmp(d, sig, 8) != 0 || std::memcmp(d + 12, "IHDR", 4) != 0) return {0, 0};
    auto be = [&](size_t at) { return uint32_t(d[at]) << 24 | uint32_t(d[at + 1]) << 16 | uint32_t(d[at + 2]) << 8 | d[at + 3]; };
    const uint32_t w = be(16), h = be(20);
    return w > 0x7FFFFFFF || h > 0x7FFFFFFF ? std::pair{0, 0} : std::pair{int(w), int(h)};
}
// The size kept: whole, in its own shape, never made larger.
inline std::pair<int, int> kept_size(int w, int h) {
    if (w <= 0 || h <= 0) return {0, 0};
    const double s = std::min({1.0, double(kMaxW) / w, double(kMaxH) / h});
    return {std::max(1, int(w * s + .5)), std::max(1, int(h * s + .5))};
}

inline SDL_Surface* decode(const uint8_t* d, size_t n) {
    const auto [pw, ph] = png_size(d, n);
    if (pw > 0) {
        if (pw > kMaxSide || ph <= 0 || ph > kMaxSide) return nullptr;
        SDL_IOStream* io = SDL_IOFromConstMem(d, n);
        SDL_Surface* raw = io ? SDL_LoadPNG_IO(io, true) : nullptr;
        SDL_Surface* s = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32) : nullptr;
        SDL_DestroySurface(raw);
        return s;
    }
    const auto [w, h] = jpeg_size(d, n);
    if (w <= 0 || h <= 0 || w > kMaxSide || h > kMaxSide) return nullptr;
    SDL_Surface* s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    // (SDL's own JPEG reader: a "MJPG" picture is one JPEG file, its pitch the file's length)
    if (s && !SDL_ConvertPixels(w, h, SDL_PIXELFORMAT_MJPG, d, int(n), SDL_PIXELFORMAT_RGBA32, s->pixels, s->pitch)) {
        SDL_DestroySurface(s);
        s = nullptr;
    }
    return s;
}

// Copies `from` into the game's folder. "" when done, else what to tell the player; the picture before it is kept then.
inline std::string import_picture(const std::filesystem::path& from, const std::filesystem::path& game_dir) {
    namespace fs = std::filesystem;
    const auto utf8 = [](const fs::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); };
    std::error_code ec;
    const auto bytes = fs::file_size(from, ec);
    if (ec) return "Could not open that file.";
    if (bytes > kMaxBytes) return "That picture is too large (64 MB at most).";
    size_t n = 0;
    void* data = SDL_LoadFile(utf8(from).c_str(), &n);
    if (!data) return "Could not open that file.";
    SDL_Surface* s = decode(static_cast<const uint8_t*>(data), n);
    SDL_free(data);
    if (!s) return "That file is not a PNG or JPG the launcher can read.";
    if (const auto [w, h] = kept_size(s->w, s->h); w != s->w || h != s->h) {
        SDL_Surface* small = SDL_ScaleSurface(s, w, h, SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(s);
        s = small;
    }
    fs::create_directories(game_dir, ec);
    const fs::path to = file(game_dir), tmp = game_dir / (std::string(kFile) + ".tmp");
    const bool saved = s && SDL_SavePNG(s, utf8(tmp).c_str());
    SDL_DestroySurface(s);
    if (saved) {
        fs::rename(tmp, to, ec);
        if (!ec) return "";
    }
    fs::remove(tmp, ec);
    return "Could not save the background.";
}

inline bool remove(const std::filesystem::path& game_dir) {
    std::error_code ec;
    std::filesystem::remove(file(game_dir), ec);
    return !ec;
}

}  // namespace ntr::launcher_background
