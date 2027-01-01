#include "hd_art.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "ntr/hd_art.hpp"

namespace ntr_hd_art {  // (generated: cmake/HdArt.cmake)
extern const unsigned char kSheet[];
extern const size_t kSheetSize;
extern const unsigned char kPieces[];
extern const size_t kPiecesSize;
}  // namespace ntr_hd_art

namespace ntr {
namespace {
HdArtSheet g_sheet;
std::atomic<const HdArtSheet*> g_ready{nullptr};  // (the sheet, once it is read)
std::vector<uint32_t> g_rgba;
std::vector<HdArtPiece> g_pieces, g_maps;

std::string file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

// `list`: "up <texels to a DS pixel>", then a line per piece: id (hex), w, h, x, y, mean r, g, b; # starts a comment.
// "map", id, w, h, mean: a picture that is on a map only, by which the renderer knows one (HdArtSheet::maps).
bool read(const std::string& png, const std::string& list) {
    SDL_IOStream* io = SDL_IOFromConstMem(png.data(), png.size());
    SDL_Surface* raw = io ? SDL_LoadPNG_IO(io, true) : nullptr;
    SDL_Surface* s = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32) : nullptr;
    if (raw) SDL_DestroySurface(raw);
    if (!s) return false;
    std::vector<uint32_t> rgba(size_t(s->w) * size_t(s->h));
    for (int y = 0; y < s->h; y++) {
        const uint8_t* in = static_cast<const uint8_t*>(s->pixels) + size_t(y) * size_t(s->pitch);
        for (int x = 0; x < s->w; x++, in += 4) {
            const uint32_t a = in[3];
            const uint8_t out[4] = {uint8_t((in[0] * a + 127) / 255), uint8_t((in[1] * a + 127) / 255), uint8_t((in[2] * a + 127) / 255), in[3]};
            std::memcpy(&rgba[size_t(y) * size_t(s->w) + size_t(x)], out, 4);
        }
    }
    const int width = s->w, height = s->h;
    SDL_DestroySurface(s);

    int up = 0;
    std::vector<HdArtPiece> pieces, maps;
    std::istringstream in(list);
    for (std::string line; std::getline(in, line);) {
        unsigned id, r, g, b;
        int w, h, x, y;
        if (std::sscanf(line.c_str(), "up %d", &up) == 1) continue;
        if (std::sscanf(line.c_str(), "map %x %d %d %u %u %u", &id, &w, &h, &r, &g, &b) == 6) {
            maps.push_back({id, int16_t(w), int16_t(h), 0, 0, {uint8_t(r), uint8_t(g), uint8_t(b)}});
            continue;
        }
        if (std::sscanf(line.c_str(), "%x %d %d %d %d %u %u %u", &id, &w, &h, &x, &y, &r, &g, &b) != 8) continue;
        if (up < 1 || w < 8 || h < 8 || w > 64 || h > 64 || x < 0 || y < 0 || x + w * up > width || y + h * up > height) return false;
        pieces.push_back({id, int16_t(w), int16_t(h), x, y, {uint8_t(r), uint8_t(g), uint8_t(b)}});
    }
    if (pieces.empty()) return false;
    g_rgba = std::move(rgba);
    g_pieces = std::move(pieces);
    g_maps = std::move(maps);
    g_sheet = {width, height, up, g_rgba.data(), g_pieces.data(), int(g_pieces.size()), g_maps.data(), int(g_maps.size())};
    return true;
}
}  // namespace

void load_hd_art(const std::filesystem::path& folder, bool wanted) {
    static std::filesystem::path from;
    static bool loaded = false;
    if (!folder.empty()) from = folder;
    if (!wanted || loaded) return;
    loaded = true;
    std::error_code ec;
    bool ok = false;
    if (std::filesystem::exists(from / "hd_art.png", ec)) {
        ok = read(file(from / "hd_art.png"), file(from / "hd_art.txt"));
        if (!ok) std::fprintf(stderr, "hd_art: the folder's drawings could not be read, using our own\n");
    }
    if (!ok)
        ok = read(std::string(reinterpret_cast<const char*>(ntr_hd_art::kSheet), ntr_hd_art::kSheetSize),
                  std::string(reinterpret_cast<const char*>(ntr_hd_art::kPieces), ntr_hd_art::kPiecesSize));
    if (!ok) return;
    g_ready.store(&g_sheet, std::memory_order_release);
    set_hd_art(&g_sheet);
}

const HdArtSheet* hd_art() { return g_ready.load(std::memory_order_acquire); }
}  // namespace ntr
