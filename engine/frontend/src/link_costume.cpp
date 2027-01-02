// Link's multiplayer costumes in single-player (link_costume.hpp).
#include "link_costume.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iterator>

#include "rom_art.hpp"

namespace ntr {
namespace {

inline bool read_u16(std::span<const uint8_t> d, size_t off, uint16_t& out) {
    if (off > d.size() || d.size() - off < 2) return false;
    out = uint16_t(d[off] | (uint16_t(d[off + 1]) << 8));
    return true;
}

inline bool read_u32(std::span<const uint8_t> d, size_t off, uint32_t& out) {
    if (off > d.size() || d.size() - off < 4) return false;
    out = uint32_t(d[off]) | (uint32_t(d[off + 1]) << 8) | (uint32_t(d[off + 2]) << 16) |
          (uint32_t(d[off + 3]) << 24);
    return true;
}

inline bool range_ok(size_t off, size_t len, size_t limit) { return off <= limit && len <= limit - off; }

inline void set_err(std::string* err, std::string msg) {
    if (err) *err = std::move(msg);
}

// Matches melonDS GPU3D_Texcache.cpp ConvertRGB5ToRGB6 exactly.
inline uint32_t rgb5_to_rgb6(uint16_t val) {
    uint8_t r = uint8_t((val & 0x001Fu) << 1);
    uint8_t g = uint8_t((val & 0x03E0u) >> 4);
    uint8_t b = uint8_t((val & 0x7C00u) >> 9);
    if (r) r++;
    if (g) g++;
    if (b) b++;
    return uint32_t(r) | (uint32_t(g) << 8) | (uint32_t(b) << 16);
}

// Find an entry by exact null-padded 16-byte name in an NNSG3dResDict inside `tex0`.
// Returns the byte offset of the matched entry's data record within `tex0`, or 0 on failure.
bool find_dict_entry(std::span<const uint8_t> tex0, size_t dict_off, std::string_view target_name,
                     uint16_t expected_unit, size_t& entry_data_off, std::string* error) {
    if (!range_ok(dict_off, 8, tex0.size())) {
        set_err(error, "NSBTX dictionary header out of bounds");
        return false;
    }
    const uint8_t count = tex0[dict_off + 1];
    uint16_t ofs_entry = 0;
    if (!read_u16(tex0, dict_off + 6, ofs_entry)) {
        set_err(error, "NSBTX dictionary truncated");
        return false;
    }
    const size_t entry_hdr = dict_off + size_t(ofs_entry);
    if (!range_ok(entry_hdr, 4, tex0.size())) {
        set_err(error, "NSBTX dictionary entry header out of bounds");
        return false;
    }
    uint16_t size_unit = 0, ofs_name = 0;
    if (!read_u16(tex0, entry_hdr, size_unit) || !read_u16(tex0, entry_hdr + 2, ofs_name)) {
        set_err(error, "NSBTX dictionary entry header truncated");
        return false;
    }
    if (size_unit < expected_unit) {
        set_err(error, "NSBTX dictionary entry size too small");
        return false;
    }
    const size_t data_base = entry_hdr + 4;
    const size_t data_bytes = size_t(count) * size_t(size_unit);
    const size_t name_base = entry_hdr + size_t(ofs_name);
    const size_t name_bytes = size_t(count) * 16u;
    if (!range_ok(data_base, data_bytes, tex0.size()) || !range_ok(name_base, name_bytes, tex0.size())) {
        set_err(error, "NSBTX dictionary entries or names out of bounds");
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        const uint8_t* raw = tex0.data() + name_base + i * 16u;
        size_t len = 0;
        while (len < 16u && raw[len] != 0) len++;
        const std::string_view name(reinterpret_cast<const char*>(raw), len);
        if (name == target_name) {
            entry_data_off = data_base + i * size_t(size_unit);
            return true;
        }
    }
    set_err(error, "NSBTX entry not found: " + std::string(target_name));
    return false;
}

bool decode_from_nsbtx(std::span<const uint8_t> file, std::string_view tex_name, std::string_view pal_name,
                       std::vector<uint32_t>& out, std::string* error,
                       uint32_t width = LinkCostumeBank::kWidth, uint32_t height = LinkCostumeBank::kHeight) {
    NsbtxTex5 tex;
    if (!read_nsbtx_tex5(file, tex_name, pal_name, tex, error)) return false;
    if (tex.width != width || tex.height != height) {
        set_err(error, "NSBTX texture " + std::string(tex_name) + " has another size");
        return false;
    }
    return decode_tex5_rgb6a5(tex.texels, tex.blocks, tex.palette, tex.width, tex.height, out, error);
}

// The pictures of Link's head, 16x16, and one of his clothes (HdArtPiece::id, as in tools/hd_art/pieces_*.txt). His head with
// the engineer's cap, Zelda's, and the multiplayer game's own are other pictures.
constexpr uint32_t kClothesPicture = 0xf7d9a6f3u;  // the clothes in ST's Collection, 64x64
constexpr uint32_t kLinkPictures[] = {
    // Spirit Tracks: on a map, on another floor or off its edge, two pins; the small map's
    0x4cd3f8ebu, 0xf6058fecu, 0xaab1d435u, 0xd348202eu, 0x60fdf4e8u,
    kClothesPicture,
    // Phantom Hourglass: on a map, a pin, on another floor or off its edge; aboard another ship; a switch
    0xfccacef8u, 0xb2f7d2e5u, 0xdb030c0bu, 0xa9e47388u, 0xd1498c21u,
};

inline float brightness(float r, float g, float b) { return (2.0f * r + 5.0f * g + b) / 8.0f; }

inline bool is_green(float r, float g, float b) { return g > r * 1.15f && g > b * 1.15f && g > 0.05f; }

// A green pixel of a texture (RGB6A5), in the colour.
uint32_t recolour_rgb6a5(const LinkColours& to, uint32_t px) {
    float r = float(px & 63u) / 63.0f, g = float(px >> 8 & 63u) / 63.0f, b = float(px >> 16 & 63u) / 63.0f;
    to.apply(r, g, b, 1.15f, 1.3f);
    const auto six = [](float v) { return uint32_t(v * 63.0f + 0.5f); };
    return (px & 0xFF000000u) | six(r) | six(g) << 8 | six(b) << 16;
}

}  // namespace

int parse_link_clothes(std::string_view value, bool allow_purple) {
    size_t a = 0, b = value.size();
    while (a < b && std::isspace(static_cast<unsigned char>(value[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(value[b - 1]))) b--;
    std::string s;
    s.reserve(b - a);
    for (size_t i = a; i < b; i++) s.push_back(char(std::tolower(static_cast<unsigned char>(value[i]))));
    if (s == "red" || s == "1") return int(LinkClothes::Red);
    if (s == "blue" || s == "2") return int(LinkClothes::Blue);
    if (s == "purple" || s == "3") return allow_purple ? int(LinkClothes::Purple) : int(LinkClothes::Original);
    return int(LinkClothes::Original);
}

int clamp_link_clothes(int value, bool allow_purple) {
    if (value == int(LinkClothes::Red)) return int(LinkClothes::Red);
    if (value == int(LinkClothes::Blue)) return int(LinkClothes::Blue);
    if (value == int(LinkClothes::Purple)) return allow_purple ? int(LinkClothes::Purple) : int(LinkClothes::Original);
    return int(LinkClothes::Original);
}

const char* link_clothes_name(int value, bool allow_purple) {
    switch (clamp_link_clothes(value, allow_purple)) {
        case int(LinkClothes::Red): return "red";
        case int(LinkClothes::Blue): return "blue";
        case int(LinkClothes::Purple): return "purple";
        default: return "original";
    }
}

bool read_nsbtx_tex5(std::span<const uint8_t> file, std::string_view tex_name, std::string_view pal_name,
                     NsbtxTex5& out, std::string* error) {
    out = {};
    if (file.size() < 20) {
        set_err(error, "NSBTX file too short");
        return false;
    }
    if (std::memcmp(file.data(), "BTX0", 4) != 0) {
        set_err(error, "Not a BTX0 file");
        return false;
    }
    uint16_t hdr_size = 0, block_count = 0;
    if (!read_u16(file, 0x0C, hdr_size) || !read_u16(file, 0x0E, block_count)) {
        set_err(error, "BTX0 header truncated");
        return false;
    }
    if (hdr_size < 16 || block_count == 0 || !range_ok(hdr_size, size_t(block_count) * 4u, file.size())) {
        set_err(error, "BTX0 block table out of bounds");
        return false;
    }
    size_t tex0_off = 0, tex0_size = 0;
    bool found_tex0 = false;
    for (uint16_t i = 0; i < block_count; i++) {
        uint32_t off = 0;
        if (!read_u32(file, size_t(hdr_size) + size_t(i) * 4u, off)) return false;
        if (!range_ok(off, 8, file.size())) continue;
        if (std::memcmp(file.data() + off, "TEX0", 4) == 0) {
            uint32_t sz = 0;
            if (!read_u32(file, size_t(off) + 4u, sz)) return false;
            if (sz < 0x3C || !range_ok(off, sz, file.size())) {
                set_err(error, "TEX0 block size out of bounds");
                return false;
            }
            tex0_off = off;
            tex0_size = sz;
            found_tex0 = true;
            break;
        }
    }
    if (!found_tex0) {
        set_err(error, "TEX0 block not found");
        return false;
    }

    const std::span<const uint8_t> tex0 = file.subspan(tex0_off, tex0_size);
    uint16_t tex_dict_off = 0;
    uint32_t tex5_data_off = 0, tex5_idx_off = 0, pal_dict_off = 0, pal_data_off = 0;
    if (!read_u16(tex0, 0x0E, tex_dict_off) || !read_u32(tex0, 0x24, tex5_data_off) ||
        !read_u32(tex0, 0x28, tex5_idx_off) || !read_u32(tex0, 0x34, pal_dict_off) ||
        !read_u32(tex0, 0x38, pal_data_off)) {
        set_err(error, "TEX0 header truncated");
        return false;
    }

    size_t tex_entry_off = 0, pal_entry_off = 0;
    if (!find_dict_entry(tex0, tex_dict_off, tex_name, 8, tex_entry_off, error)) return false;
    if (!find_dict_entry(tex0, pal_dict_off, pal_name, 4, pal_entry_off, error)) return false;

    uint32_t tex_param = 0;
    uint16_t pal_off_div8 = 0;
    if (!read_u32(tex0, tex_entry_off, tex_param) || !read_u16(tex0, pal_entry_off, pal_off_div8)) {
        set_err(error, "TEX0 dictionary entry truncated");
        return false;
    }

    const uint32_t fmt = (tex_param >> 26) & 0x7u;
    if (fmt != 5u) {
        set_err(error, "NSBTX texture is not format 5");
        return false;
    }
    const uint32_t width = 8u << ((tex_param >> 20) & 0x7u);
    const uint32_t height = 8u << ((tex_param >> 23) & 0x7u);
    const size_t blocks_count = (size_t(width) / 4u) * (size_t(height) / 4u);
    const size_t texel_bytes = blocks_count * 4u;
    const size_t block_bytes = blocks_count * 2u;

    const size_t rel_tex = size_t(tex_param & 0xFFFFu) * 8u;
    const size_t rel_idx = rel_tex / 2u;
    const size_t rel_pal = size_t(pal_off_div8) * 8u;

    if (!range_ok(tex5_data_off, rel_tex, tex0.size()) || !range_ok(size_t(tex5_data_off) + rel_tex, texel_bytes, tex0.size())) {
        set_err(error, "NSBTX format-5 texel data out of bounds");
        return false;
    }
    if (!range_ok(tex5_idx_off, rel_idx, tex0.size()) || !range_ok(size_t(tex5_idx_off) + rel_idx, block_bytes, tex0.size())) {
        set_err(error, "NSBTX format-5 block data out of bounds");
        return false;
    }
    if (!range_ok(pal_data_off, rel_pal, tex0.size())) {
        set_err(error, "NSBTX palette offset out of bounds");
        return false;
    }
    const size_t pal_start = size_t(pal_data_off) + rel_pal;

    out.width = width;
    out.height = height;
    out.texels = tex0.subspan(size_t(tex5_data_off) + rel_tex, texel_bytes);
    out.blocks = tex0.subspan(size_t(tex5_idx_off) + rel_idx, block_bytes);
    out.palette = tex0.subspan(pal_start, tex0.size() - pal_start);
    return true;
}

bool decode_tex5_rgb6a5(std::span<const uint8_t> texels, std::span<const uint8_t> blocks,
                        std::span<const uint8_t> palette, uint32_t width, uint32_t height,
                        std::vector<uint32_t>& out, std::string* error) {
    if (width < 4 || height < 4 || (width & 3u) != 0 || (height & 3u) != 0 || width > 1024 || height > 1024) {
        set_err(error, "Invalid format-5 texture dimensions");
        return false;
    }
    const size_t bx_count = width / 4u;
    const size_t by_count = height / 4u;
    const size_t num_blocks = bx_count * by_count;
    if (texels.size() < num_blocks * 4u || blocks.size() < num_blocks * 2u) {
        set_err(error, "Format-5 texel or block buffer too small");
        return false;
    }
    out.assign(size_t(width) * size_t(height), 0u);

    for (size_t by = 0; by < by_count; by++) {
        for (size_t bx = 0; bx < bx_count; bx++) {
            const size_t bi = bx + by * bx_count;
            uint32_t data = 0;
            uint16_t aux = 0;
            if (!read_u32(texels, bi * 4u, data) || !read_u16(blocks, bi * 2u, aux)) {
                set_err(error, "Format-5 block read out of bounds");
                return false;
            }
            const size_t pal_off = size_t(aux & 0x3FFFu) * 4u;
            const uint32_t mode = (aux >> 14) & 0x3u;
            const size_t pal_need = (mode == 2u) ? 8u : (mode == 0u) ? 6u : 4u;
            if (!range_ok(pal_off, pal_need, palette.size())) {
                set_err(error, "Format-5 palette index out of bounds");
                return false;
            }

            uint16_t c0 = 0, c1 = 0, c2 = 0, c3 = 0;
            read_u16(palette, pal_off, c0);
            read_u16(palette, pal_off + 2u, c1);
            c0 |= 0x8000u;
            c1 |= 0x8000u;

            switch (mode) {
                case 0u:
                    read_u16(palette, pal_off + 4u, c2);
                    c2 |= 0x8000u;
                    c3 = 0u;
                    break;
                case 1u: {
                    const uint32_t r = ((c0 & 0x001Fu) + (c1 & 0x001Fu)) >> 1;
                    const uint32_t g = (((c0 & 0x03E0u) + (c1 & 0x03E0u)) >> 1) & 0x03E0u;
                    const uint32_t b = (((c0 & 0x7C00u) + (c1 & 0x7C00u)) >> 1) & 0x7C00u;
                    c2 = uint16_t(r | g | b | 0x8000u);
                    c3 = 0u;
                    break;
                }
                case 2u:
                    read_u16(palette, pal_off + 4u, c2);
                    read_u16(palette, pal_off + 6u, c3);
                    c2 |= 0x8000u;
                    c3 |= 0x8000u;
                    break;
                case 3u: {
                    const uint32_t r0 = c0 & 0x001Fu, g0 = c0 & 0x03E0u, b0 = c0 & 0x7C00u;
                    const uint32_t r1 = c1 & 0x001Fu, g1 = c1 & 0x03E0u, b1 = c1 & 0x7C00u;
                    const uint32_t r2 = (r0 * 5u + r1 * 3u) >> 3;
                    const uint32_t g2 = ((g0 * 5u + g1 * 3u) >> 3) & 0x03E0u;
                    const uint32_t b2 = ((b0 * 5u + b1 * 3u) >> 3) & 0x7C00u;
                    c2 = uint16_t(r2 | g2 | b2 | 0x8000u);
                    const uint32_t r3 = (r0 * 3u + r1 * 5u) >> 3;
                    const uint32_t g3 = ((g0 * 3u + g1 * 5u) >> 3) & 0x03E0u;
                    const uint32_t b3 = ((b0 * 3u + b1 * 5u) >> 3) & 0x7C00u;
                    c3 = uint16_t(r3 | g3 | b3 | 0x8000u);
                    break;
                }
            }

            const uint16_t colors[4] = {c0, c1, c2, c3};
            for (size_t j = 0; j < 4u; j++) {
                for (size_t i = 0; i < 4u; i++) {
                    const uint32_t idx = (data >> (2u * (i + j * 4u))) & 0x3u;
                    const uint16_t c = colors[idx];
                    const uint32_t px = rgb5_to_rgb6(c) | ((c & 0x8000u) ? 0x1F000000u : 0u);
                    out[(by * 4u + j) * width + (bx * 4u + i)] = px;
                }
            }
        }
    }
    return true;
}

uint64_t hash_rgb6a5(const uint32_t* pixels, size_t count) {
    uint64_t h = 0xCBF29CE484222325ull;
    const auto* bytes = reinterpret_cast<const uint8_t*>(pixels);
    const size_t n = count * sizeof(uint32_t);
    for (size_t i = 0; i < n; i++) {
        h ^= bytes[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

bool LinkColours::learn(const uint32_t* green, const uint32_t* other, size_t count) {
    std::array<std::array<float, 4>, kSteps> sum{};
    ready_ = false;
    for (size_t i = 0; i < count; i++) {
        const float r = float(green[i] & 63u) / 63.0f, g = float(green[i] >> 8 & 63u) / 63.0f,
                    b = float(green[i] >> 16 & 63u) / 63.0f;
        if (green[i] == other[i] || !(green[i] >> 24) || !is_green(r, g, b)) continue;
        auto& s = sum[size_t(brightness(r, g, b) * float(kSteps - 1) + 0.5f)];
        for (int k = 0; k < 3; k++) s[size_t(k)] += float(other[i] >> (8 * k) & 63u) / 63.0f;
        s[3] += 1.0f;
    }
    int first = -1, last = -1;
    for (int i = 0; i < kSteps; i++) {
        if (sum[size_t(i)][3] == 0.0f) continue;
        for (size_t k = 0; k < 3; k++) step_[size_t(i)][k] = sum[size_t(i)][k] / sum[size_t(i)][3];
        if (first < 0) first = usual_ = i;
        if (sum[size_t(i)][3] > sum[size_t(usual_)][3]) usual_ = i;
        for (int j = last + 1; last >= 0 && j < i; j++)  // (between two known ones: on the way from one to the other)
            for (size_t k = 0; k < 3; k++) {
                const float t = float(j - last) / float(i - last);
                step_[size_t(j)][k] = step_[size_t(last)][k] * (1.0f - t) + step_[size_t(i)][k] * t;
            }
        last = i;
    }
    if (first < 0) return false;
    for (int j = 0; j < first; j++)  // (darker than any: down to black)
        for (size_t k = 0; k < 3; k++) step_[size_t(j)][k] = step_[size_t(first)][k] * float(j) / float(first);
    for (int j = last + 1; j < kSteps; j++) step_[size_t(j)] = step_[size_t(last)];
    return ready_ = true;
}

void LinkColours::apply(float& r, float& g, float& b, float from, float full, bool calm) const {
    if (!ready_ || !is_green(r, g, b) || g <= r * from) return;
    const float much = std::clamp((g / std::max(r, 0.001f) - from) / (full - from), 0.0f, 1.0f);
    // (the step learn() put this brightness in, so a green of `main` gets just the costume's colour)
    const int step = int(std::clamp(brightness(r, g, b), 0.0f, 1.0f) * float(kSteps - 1) + 0.5f);
    const auto& to = step_[size_t(calm ? std::min(step, usual_) : step)];
    float* const c[3] = {&r, &g, &b};
    for (size_t k = 0; k < 3; k++) *c[k] += (to[k] - *c[k]) * much;
}

void LinkCostumeBank::clear() {
    for (auto& c : colours_) c = {};
    more_.clear();
    normal_.clear();
    normal_hash_ = 0;
    for (auto& c : costumes_) c.clear();
    ready_ = false;
    allow_purple_ = false;
}

bool LinkCostumeBank::load_from_rom(std::span<const uint8_t> rom, bool spirit_tracks, std::string* error) {
    clear();
    const char* normal_path = spirit_tracks ? "Player/link/green.nsbtx" : "Player/link.nsbtx";
    const char* battle_path = spirit_tracks ? "Player/link/battle.nsbtx" : "Player/link_battle.nsbtx";

    const std::span<const uint8_t> normal_file = rom_art::nds_file(rom, normal_path);
    if (normal_file.empty()) {
        set_err(error, std::string("ROM file not found: ") + normal_path);
        return false;
    }
    const std::span<const uint8_t> battle_file = rom_art::nds_file(rom, battle_path);
    if (battle_file.empty()) {
        set_err(error, std::string("ROM file not found: ") + battle_path);
        return false;
    }

    std::vector<uint32_t> normal, red, blue, purple;
    if (!decode_from_nsbtx(normal_file, "main", "main_pl", normal, error)) return false;
    if (!decode_from_nsbtx(battle_file, "main_red", "main_red_pl", red, error)) return false;
    if (!decode_from_nsbtx(battle_file, "main_blue", "main_blue_pl", blue, error)) return false;
    if (spirit_tracks) {
        if (!decode_from_nsbtx(battle_file, "main_purple", "main_purple_pl", purple, error)) return false;
    }

    if (!load_decoded(normal, red, blue, purple)) return false;
    if (spirit_tracks) {  // (without one of them it stays green, no more)
        const auto add = [&](const char* path, const char* tex, const char* pal, uint32_t w, uint32_t h) {
            std::vector<uint32_t> px;
            const std::span<const uint8_t> file = rom_art::nds_file(rom, path);
            if (!file.empty() && decode_from_nsbtx(file, tex, pal, px, nullptr, w, h)) add_texture(px, w, h);
        };
        add("Train/driver/green.nsbtx", "main", "main_pl", 32, 16);
        add("Player/get/cloA.nsbtx", "gd_cloA", "gd_cloA_pl", 64, 64);
    }
    return true;
}

bool LinkCostumeBank::load_decoded(std::span<const uint32_t> normal, std::span<const uint32_t> red,
                                   std::span<const uint32_t> blue, std::span<const uint32_t> purple) {
    clear();
    if (normal.size() != kPixels || red.size() != kPixels || blue.size() != kPixels) return false;
    if (!purple.empty() && purple.size() != kPixels) return false;

    normal_.assign(normal.begin(), normal.end());
    normal_hash_ = hash_rgb6a5(normal_.data(), kPixels);
    costumes_[0].assign(red.begin(), red.end());
    costumes_[1].assign(blue.begin(), blue.end());
    if (!purple.empty()) {
        costumes_[2].assign(purple.begin(), purple.end());
        allow_purple_ = true;
    }
    ready_ = true;
    for (size_t i = 0; i < costumes_.size(); i++)
        if (!costumes_[i].empty()) colours_[i].learn(normal_.data(), costumes_[i].data(), kPixels);
    return true;
}

bool LinkCostumeBank::add_texture(std::span<const uint32_t> green, uint32_t width, uint32_t height) {
    if (!ready_ || green.empty() || green.size() != size_t(width) * height) return false;
    Texture t;
    t.width = width;
    t.height = height;
    for (auto& look : t.look) look.assign(green.begin(), green.end());
    for (size_t i = 0; i < colours_.size(); i++)
        if (colours_[i].ready())
            for (uint32_t& px : t.look[i + 1]) px = recolour_rgb6a5(colours_[i], px);
    more_.push_back(std::move(t));
    return true;
}

bool is_link_sprite(uint32_t id) {
    return std::find(std::begin(kLinkPictures), std::end(kLinkPictures), id) != std::end(kLinkPictures);
}

bool LinkCostumeBank::recolour_sprite(uint32_t* pixels, int w, int h, int choice) const {
    if (choice <= 0 || choice > 3 || w <= 0 || h <= 0 || !colours_[size_t(choice - 1)].ready()) return false;
    uint32_t id = 2166136261u;
    for (int i = 0; i < w * h; i++) id = (id ^ (pixels[i] >> 17)) * 16777619u;
    id = ((id ^ uint32_t(w)) * 16777619u ^ uint32_t(h)) * 16777619u;
    if (!is_link_sprite(id)) return false;
    const bool clothes = id == kClothesPicture;  // (no hair in it: its yellowish greens are the clothes' too)
    for (int i = 0; i < w * h; i++) {
        if (!(pixels[i] >> 16)) continue;
        float r = float(pixels[i] & 31u) / 31.0f, g = float(pixels[i] >> 5 & 31u) / 31.0f,
              b = float(pixels[i] >> 10 & 31u) / 31.0f;
        const float was[3] = {r, g, b};
        colours_[size_t(choice - 1)].apply(r, g, b, clothes ? 1.15f : 1.4f, clothes ? 1.2f : 1.5f, !clothes);
        if (r == was[0] && g == was[1] && b == was[2]) continue;
        const auto five = [](float v) { return uint32_t(v * 31.0f + 0.5f); };
        pixels[i] = (pixels[i] & 0xFFFF0000u) | five(r) | five(g) << 5 | five(b) << 10;
    }
    return true;
}

uint32_t LinkCostumeBank::recolour_texel(uint32_t rgba, int choice) const {
    const uint32_t alpha = rgba >> 24;
    if (choice <= 0 || choice > 3 || !alpha) return rgba;
    const float a = float(alpha);
    float r = float(rgba & 255u) / a, g = float(rgba >> 8 & 255u) / a, b = float(rgba >> 16 & 255u) / a;
    const float was[3] = {r, g, b};
    colours_[size_t(choice - 1)].apply(r, g, b, 1.3f, 1.5f, true);
    if (r == was[0] && g == was[1] && b == was[2]) return rgba;
    const auto byte = [a](float v) { return uint32_t(std::clamp(v, 0.0f, 1.0f) * a + 0.5f); };
    return alpha << 24 | byte(b) << 16 | byte(g) << 8 | byte(r);
}

size_t LinkCostumeBank::memory_bytes() const {
    size_t total = normal_.size() * sizeof(uint32_t);
    for (const auto& c : costumes_) total += c.size() * sizeof(uint32_t);
    for (const auto& t : more_)
        for (const auto& look : t.look) total += look.size() * sizeof(uint32_t);
    return total;
}

bool LinkCostumeBank::maybe_swap(uint32_t* buf, uint32_t width, uint32_t height, uint32_t fmt, int choice) const {
    if (choice <= 0) return false;
    if (ready_ && buf && fmt == kFormat5 && choice <= (allow_purple_ ? 3 : 2)) {
        for (const Texture& t : more_) {
            const size_t bytes = t.look[0].size() * sizeof(uint32_t);
            if (width != t.width || height != t.height || std::memcmp(buf, t.look[0].data(), bytes) != 0) continue;
            std::memcpy(buf, t.look[size_t(choice)].data(), bytes);
            return true;
        }
    }
    if (!ready_ || !buf || fmt != kFormat5 || width != kWidth || height != kHeight) return false;
    const int max_choice = allow_purple_ ? 3 : 2;
    if (choice > max_choice) return false;

    if (hash_rgb6a5(buf, kPixels) != normal_hash_) return false;
    if (std::memcmp(buf, normal_.data(), kPixels * sizeof(uint32_t)) != 0) return false;

    std::memcpy(buf, costumes_[size_t(choice - 1)].data(), kPixels * sizeof(uint32_t));
    return true;
}

LinkCostumeBank& global_link_costumes() {
    static LinkCostumeBank bank;
    return bank;
}

void link_costume_swap_callback(uint32_t* buf, uint32_t width, uint32_t height, uint32_t fmt, int choice) {
    global_link_costumes().maybe_swap(buf, width, height, fmt, choice);
}

const LinkSprites* link_costume_sprites() {
    static const LinkSprites sprites = {
        [](uint32_t* px, int w, int h, int choice) { return global_link_costumes().recolour_sprite(px, w, h, choice); },
        [](uint32_t id) { return is_link_sprite(id); },
        [](uint32_t rgba, int choice) { return global_link_costumes().recolour_texel(rgba, choice); },
    };
    return &sprites;
}

}  // namespace ntr
