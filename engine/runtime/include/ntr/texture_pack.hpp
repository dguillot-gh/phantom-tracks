// Replacement pictures for the game's 3D textures, from a folder of PNGs, and the game's own written out as PNGs for the
// people who make them. OpenGL renderer only (VideoSettings::texture_source).
//
// A texture's name is a hash of its picture as the DS draws it, so it is the same wherever in VRAM the game puts it, and
// in every run. A file replaces the texture whose 16 hex digits end its name: "64x64_0123456789abcdef.png", or
// "grass_0123456789abcdef.png". It can be any size and in any folder under the pack's, or in a .zip there. A file on its
// own goes before one in a .zip.
//
// Files are read on a thread of its own: until a picture is there, the game's own texture is drawn.
#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ntr/texture_source.h"

namespace ntr {

// A picture's place: a file, or an entry of a .zip.
struct TextureFile {
    std::filesystem::path file;
    std::string entry;  // its path in the .zip (UTF-8); empty: `file` is the picture
    uint64_t at = 0;    // where in the .zip, as list_zip gave it
};

struct TexturePackOptions {
    std::filesystem::path replace;  // the pack's folder (empty: replaces nothing)
    std::filesystem::path dump;     // where the game's textures are written (empty: they are not)
    uint32_t max_side = 1024;       // a larger picture is halved until it fits
    size_t memory = size_t(256) << 20;  // pictures kept read, in bytes; the ones used longest ago go first
    // What a .zip holds, added to the list (`file`, `entry` and `at` set).
    std::function<void(const std::filesystem::path& zip, std::vector<TextureFile>&)> list_zip;
    // RGBA, 4 bytes a pixel, rows top to bottom. Called on the pack's thread.
    std::function<bool(const TextureFile&, std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h)> load;
    std::function<bool(const std::filesystem::path&, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h)> save;
};

// The texture's name (0 is never one).
uint64_t texture_id(const uint8_t* rgb6a5, uint32_t width, uint32_t height);
// "64x64_0123456789abcdef.png"
std::string texture_file_name(uint64_t id, uint32_t width, uint32_t height);
// The id at the end of a file's name (UTF-8, with or without its folders); 0: none.
uint64_t texture_id_of(const std::string& file);

// How the DS draws the texture's transparency, which its replacement keeps: a solid one stays solid whatever the PNG's
// alpha, a cut-out stays on / off.
enum class TextureAlpha { Solid, CutOut, Soft };
TextureAlpha texture_alpha(const uint8_t* rgb6a5, uint32_t width, uint32_t height);
// The picture for the renderer with its smaller levels (colours weighted by alpha, so a cut-out's edge gets no halo).
TexturePicture make_texture_picture(std::vector<uint8_t> rgba, uint32_t w, uint32_t h, TextureAlpha alpha, uint32_t max_side);

class TexturePack final : public TextureSource {
public:
    explicit TexturePack(TexturePackOptions options);
    ~TexturePack() override;
    TexturePack(const TexturePack&) = delete;
    TexturePack& operator=(const TexturePack&) = delete;

    // Reads the pack's folder again (files added, changed or taken away). How many textures it replaces.
    size_t rescan();
    size_t size() const;

    const TexturePicture* get(const uint8_t* rgb6a5, uint32_t width, uint32_t height, bool changing, uint64_t& waiting) override;
    bool poll() override;
    bool arrived(uint64_t waiting) const override { return fresh_.count(waiting) != 0; }

private:
    struct Kept {
        std::shared_ptr<const TexturePicture> picture;  // null: being read
        size_t bytes = 0;
        uint64_t used = 0;
        bool taken = false;  // the renderer had it: it can go when memory is short
    };
    void job(std::function<void()> f);
    void work();
    void write_out(uint64_t id, const uint8_t* rgb6a5, uint32_t width, uint32_t height);
    void make_room(uint64_t keep);

    const TexturePackOptions o_;
    mutable std::mutex mutex_;  // files_, kept_, bytes_, came_, scan_
    std::unordered_map<uint64_t, TextureFile> files_;
    std::unordered_map<uint64_t, Kept> kept_;
    size_t bytes_ = 0;
    std::vector<uint64_t> came_;
    uint32_t scan_ = 0;  // (a picture read for a folder read again since is dropped)

    std::unordered_set<uint64_t> fresh_, dumped_;  // (the render thread's)
    uint64_t clock_ = 0;
    std::shared_ptr<const TexturePicture> current_;  // what get() returned last

    std::mutex job_mutex_;
    std::condition_variable job_cv_;
    std::deque<std::function<void()>> jobs_;
    bool closing_ = false;
    std::thread thread_;
};

}  // namespace ntr
