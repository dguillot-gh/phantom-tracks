// The texture pack's folders (texture_files.hpp).
#include "texture_files.hpp"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#include "ntr/texture_pack.hpp"
#include "zip_file.hpp"

namespace fs = std::filesystem;

namespace ntr::texture_files {
namespace {

std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

void list(const fs::path& zip, std::vector<TextureFile>& out) {
    std::vector<ZipItem> items;
    std::string error;
    if (!list_zip(zip, items, error)) std::fprintf(stderr, "textures: %s: %s\n", u8(zip).c_str(), error.c_str());
    for (ZipItem& z : items) out.push_back({zip, std::move(z.name), z.at});
}

bool load(const TextureFile& f, std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h) {
    SDL_Surface* raw = nullptr;
    if (f.entry.empty()) {
        raw = SDL_LoadPNG(u8(f.file).c_str());
    } else if (std::vector<uint8_t> png; read_zip_item(f.file, f.at, png)) {
        if (SDL_IOStream* io = SDL_IOFromConstMem(png.data(), png.size())) raw = SDL_LoadPNG_IO(io, true);
    }
    if (!raw) return false;
    SDL_Surface* s = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(raw);
    if (!s) return false;
    w = uint32_t(s->w), h = uint32_t(s->h);
    rgba.resize(size_t(w) * h * 4);
    for (uint32_t y = 0; y < h; y++)
        std::memcpy(&rgba[size_t(y) * w * 4], static_cast<const uint8_t*>(s->pixels) + size_t(y) * size_t(s->pitch), size_t(w) * 4);
    SDL_DestroySurface(s);
    return true;
}

bool save(const fs::path& path, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h) {
    SDL_Surface* s = SDL_CreateSurfaceFrom(int(w), int(h), SDL_PIXELFORMAT_RGBA32, const_cast<uint8_t*>(rgba.data()), int(w) * 4);
    if (!s) return false;
    const bool ok = SDL_SavePNG(s, u8(path).c_str());
    SDL_DestroySurface(s);
    return ok;
}

struct State {
    std::mutex mutex;
    fs::path folder;
    bool dump = false;
    bool on = false;
    std::unique_ptr<TexturePack> pack, dump_only;
};
State& state() {
    static State s;
    return s;
}

std::unique_ptr<TexturePack> make(const State& s, bool replace) {
    TexturePackOptions o;
    if (replace) o.replace = s.folder / "pack";
    if (s.dump) o.dump = s.folder / "dump";
    o.list_zip = list, o.load = load, o.save = save;
    return std::make_unique<TexturePack>(std::move(o));
}

}  // namespace

void set_up(const fs::path& data_dir, bool dump) {
#if defined(__ANDROID__) || defined(__SWITCH__)
    (void)data_dir, (void)dump;  // (not there yet: source() stays null)
#else
    State& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.folder = data_dir / "textures", s.dump = dump;
    std::error_code ec;
    fs::create_directories(s.folder / "pack", ec);
    if (dump) std::fprintf(stderr, "textures: writing the game's to %s\n", u8(s.folder / "dump").c_str());
#endif
}

TextureSource* source(bool pack_on) {
    State& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.folder.empty()) return nullptr;
    const bool turned_on = pack_on && !s.on;
    s.on = pack_on;
    if (!pack_on) {
        if (!s.dump) return nullptr;
        if (!s.dump_only) s.dump_only = make(s, false);
        return s.dump_only.get();
    }
    if (!s.pack) s.pack = make(s, true);
    else if (turned_on) s.pack->rescan();
    if (turned_on) std::fprintf(stderr, "textures: %zu in %s\n", s.pack->size(), u8(s.folder / "pack").c_str());
    return s.pack.get();
}

}  // namespace ntr::texture_files
