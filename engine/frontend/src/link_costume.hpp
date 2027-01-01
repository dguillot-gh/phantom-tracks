// Link's multiplayer costumes in single-player (PH: Red / Blue, ST: Red / Blue / Purple).
// Reads the game's own NSBTX costume textures from the player's ROM once at startup, decodes them into melonDS's
// RGB6A5 format, and swaps DecodingBuffer in GPU3D_Texcache::GetTexture when normal Link's 64x64 format-5 `main`
// texture is decoded (before the 3D texture filter, so xBR/HQx also upscale costumes).
// The games have such a costume for that one texture only. Link in the train's cab (ST, a small model of his own) and
// his head on the maps and the clothes' pictures get the same colours by LinkColours: what the costume made of each green of `main`.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ntr/link_sprites.hpp"

namespace ntr {

enum class LinkClothes : int {
    Original = 0,
    Red = 1,
    Blue = 2,
    Purple = 3,
};

// Parse settings.ini / --link-clothes value ("original", "red", "blue", "purple", or "0".."3", case-insensitive).
// Unknown values or "purple" when allow_purple is false return 0 (Original).
int parse_link_clothes(std::string_view value, bool allow_purple);

// Clamp a numeric LinkClothes value; Purple (3) becomes 0 (Original) when allow_purple is false.
int clamp_link_clothes(int value, bool allow_purple);

// Canonical settings.ini / CLI name ("original", "red", "blue", "purple").
const char* link_clothes_name(int value, bool allow_purple);

// Extracted format-5 (4x4 compressed) texture slices from an NSBTX (BTX0/TEX0) file.
struct NsbtxTex5 {
    uint32_t width = 0;
    uint32_t height = 0;
    std::span<const uint8_t> texels;
    std::span<const uint8_t> blocks;
    std::span<const uint8_t> palette;
};

// Read a format-5 texture and palette by name from an NSBTX buffer, checking every offset against the file length.
bool read_nsbtx_tex5(std::span<const uint8_t> file, std::string_view tex_name, std::string_view pal_name,
                     NsbtxTex5& out, std::string* error = nullptr);

// Decode a DS format-5 (4x4 compressed) texture into melonDS's RGB6A5 pixel format (u32 per pixel:
// R6 in bits 0..5, G6 in bits 8..13, B6 in bits 16..21, A5 in bits 24..28; transparent pixels are 0).
bool decode_tex5_rgb6a5(std::span<const uint8_t> texels, std::span<const uint8_t> blocks,
                        std::span<const uint8_t> palette, uint32_t width, uint32_t height,
                        std::vector<uint32_t>& out, std::string* error = nullptr);

// 64-bit FNV-1a hash over RGB6A5 pixels.
uint64_t hash_rgb6a5(const uint32_t* pixels, size_t count);

// The greens of Link's clothes in another colour, from the same texture in green and in that colour.
class LinkColours {
public:
    // Two RGB6A5 textures of `count` pixels. False if the first has no greens.
    bool learn(const uint32_t* green, const uint32_t* other, size_t count);
    bool ready() const { return ready_; }
    // r, g, b: 0 to 1. `from`: how much greener than red (g / r) a colour must be to change, `full`: to change wholly
    // (Link's hair is yellow, some of it slightly green; the edges of a drawing are in between).
    // `calm`: no lighter than the clothes mostly are (the heads' small caps are of a brighter green than the texture,
    // and would come out in the pale colour of its collar).
    void apply(float& r, float& g, float& b, float from, float full, bool calm = false) const;

private:
    static constexpr int kSteps = 64;  // (of brightness)
    std::array<std::array<float, 3>, kSteps> step_{};
    int usual_ = 0;  // (the step most of the clothes are in)
    bool ready_ = false;
};

class LinkCostumeBank {
public:
    static constexpr uint32_t kWidth = 64;
    static constexpr uint32_t kHeight = 64;
    static constexpr size_t kPixels = size_t(kWidth) * size_t(kHeight);
    static constexpr uint32_t kFormat5 = 5;

    void clear();

    // Load normal Link + multiplayer costumes from the player's ROM via rom_art::nds_file().
    // If any file, texture, palette, format, or size is missing/invalid, clears the bank and returns false.
    bool load_from_rom(std::span<const uint8_t> rom, bool spirit_tracks, std::string* error = nullptr);

    // Populate directly from pre-decoded 64x64 RGB6A5 buffers (for unit tests).
    bool load_decoded(std::span<const uint32_t> normal, std::span<const uint32_t> red,
                      std::span<const uint32_t> blue, std::span<const uint32_t> purple = {});

    bool ready() const { return ready_; }
    bool allows_purple() const { return allow_purple_; }
    size_t memory_bytes() const;

    // Called from GPU3D_Texcache::GetTexture after decoding and before texfilter_run.
    // Returns true if DecodingBuffer was replaced with the chosen costume.
    // When choice == 0 (Original), returns false immediately without hashing or comparing.
    bool maybe_swap(uint32_t* buf, uint32_t width, uint32_t height, uint32_t fmt, int choice) const;

    // A texture of Link's green clothes that has no costume of its own (RGB6A5): it gets the costumes' colours. After
    // load_decoded(); load_from_rom() does it itself (ST: Link in the train's cab, the clothes as he is given them).
    bool add_texture(std::span<const uint32_t> green, uint32_t width, uint32_t height);

    // ntr::LinkSprites (ntr/link_sprites.hpp).
    bool recolour_sprite(uint32_t* pixels, int w, int h, int choice) const;
    uint32_t recolour_texel(uint32_t rgba, int choice) const;

private:
    std::vector<uint32_t> normal_;
    uint64_t normal_hash_ = 0;
    std::array<std::vector<uint32_t>, 3> costumes_;  // 0: Red, 1: Blue, 2: Purple
    std::array<LinkColours, 3> colours_;
    struct Texture {
        uint32_t width = 0, height = 0;
        std::array<std::vector<uint32_t>, 4> look;  // as LinkClothes
    };
    std::vector<Texture> more_;
    bool ready_ = false;
    bool allow_purple_ = false;
};

// Whether a 2D sprite (HdArtPiece::id) is a picture of Link in his green clothes, or of the clothes, in either game.
bool is_link_sprite(uint32_t id);

// Process-wide bank populated once at startup and used by link_costume_swap_callback.
LinkCostumeBank& global_link_costumes();
void link_costume_swap_callback(uint32_t* buf, uint32_t width, uint32_t height, uint32_t fmt, int choice);
const LinkSprites* link_costume_sprites();

}  // namespace ntr
