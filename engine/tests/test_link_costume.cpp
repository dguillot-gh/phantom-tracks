// Link's multiplayer costumes (frontend/src/link_costume.hpp): format-5 RGB6A5 decoder, NSBTX reader,
// exact-match swapper, ordering before texfilter, synthetic ROM loading, and settings round-trip.
// Uses only synthetic data built in memory (zero game data).
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "link_costume.hpp"
#include "texfilter.h"

namespace {

int failures = 0;
#define CHECK(c)                                                                             \
    do {                                                                                     \
        if (!(c)) {                                                                          \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                \
            failures++;                                                                      \
        }                                                                                    \
    } while (0)

void push_u16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(uint8_t(x & 0xFFu));
    v.push_back(uint8_t((x >> 8) & 0xFFu));
}

void push_u32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(uint8_t(x & 0xFFu));
    v.push_back(uint8_t((x >> 8) & 0xFFu));
    v.push_back(uint8_t((x >> 16) & 0xFFu));
    v.push_back(uint8_t((x >> 24) & 0xFFu));
}

void put_u16(std::vector<uint8_t>& v, size_t off, uint16_t x) {
    v[off] = uint8_t(x & 0xFFu);
    v[off + 1] = uint8_t((x >> 8) & 0xFFu);
}

void put_u32(std::vector<uint8_t>& v, size_t off, uint32_t x) {
    v[off] = uint8_t(x & 0xFFu);
    v[off + 1] = uint8_t((x >> 8) & 0xFFu);
    v[off + 2] = uint8_t((x >> 16) & 0xFFu);
    v[off + 3] = uint8_t((x >> 24) & 0xFFu);
}

void push_name16(std::vector<uint8_t>& v, const std::string& name) {
    for (size_t i = 0; i < 16; i++) v.push_back(i < name.size() ? uint8_t(name[i]) : 0u);
}

struct SynthTex {
    std::string tex_name;
    std::string pal_name;
    uint32_t width = 64;
    uint32_t height = 64;
    uint16_t solid_bgr555 = 0x001F;
};

// Build a valid minimal BTX0/TEX0 buffer containing one or more format-5 textures and palettes.
std::vector<uint8_t> make_nsbtx(const std::vector<SynthTex>& items) {
    std::vector<uint8_t> tex0;
    // TEX0 header (0x3C bytes)
    tex0.insert(tex0.end(), {'T', 'E', 'X', '0'});
    push_u32(tex0, 0);  // block size patched later
    tex0.resize(0x3C, 0);

    // Texture dictionary at 0x3C
    const uint16_t tex_dict_off = uint16_t(tex0.size());
    put_u16(tex0, 0x0E, tex_dict_off);
    const uint8_t n = uint8_t(items.size());
    tex0.push_back(0);  // revision
    tex0.push_back(n);  // numEntry
    push_u16(tex0, 0);  // sizeDictBlk (unused by reader)
    push_u16(tex0, 8);  // ofsNode
    const uint16_t ofs_entry = uint16_t(8 + (n + 1) * 4);
    push_u16(tex0, ofs_entry);
    for (size_t i = 0; i < size_t(n) + 1; i++) push_u32(tex0, 0);  // P-tree nodes
    push_u16(tex0, 8);                                             // sizeUnit = 8
    push_u16(tex0, uint16_t(4 + n * 8));                           // ofsName
    const size_t tex_entries_pos = tex0.size();
    for (size_t i = 0; i < n; i++) {
        push_u32(tex0, 0);  // tex_param patched later
        push_u32(tex0, 0);
    }
    for (const auto& it : items) push_name16(tex0, it.tex_name);

    // Palette dictionary
    const uint32_t pal_dict_off = uint32_t(tex0.size());
    put_u32(tex0, 0x34, pal_dict_off);
    tex0.push_back(0);
    tex0.push_back(n);
    push_u16(tex0, 0);
    push_u16(tex0, 8);
    push_u16(tex0, ofs_entry);
    for (size_t i = 0; i < size_t(n) + 1; i++) push_u32(tex0, 0);
    push_u16(tex0, 4);                    // sizeUnit = 4
    push_u16(tex0, uint16_t(4 + n * 4));  // ofsName
    const size_t pal_entries_pos = tex0.size();
    for (size_t i = 0; i < n; i++) {
        push_u16(tex0, 0);  // pal offset / 8 patched later
        push_u16(tex0, 0);
    }
    for (const auto& it : items) push_name16(tex0, it.pal_name);

    // Align to 8 bytes
    while (tex0.size() & 7u) tex0.push_back(0);
    const uint32_t tex5_data_off = uint32_t(tex0.size());
    put_u32(tex0, 0x24, tex5_data_off);

    std::vector<uint32_t> tex_rel_offsets;
    for (const auto& it : items) {
        const uint32_t rel = uint32_t(tex0.size() - tex5_data_off);
        tex_rel_offsets.push_back(rel);
        const size_t blocks = (it.width / 4) * (it.height / 4);
        // All pixels select color index 0 (0x00000000)
        tex0.insert(tex0.end(), blocks * 4, 0u);
    }

    while (tex0.size() & 7u) tex0.push_back(0);
    const uint32_t tex5_idx_off = uint32_t(tex0.size());
    put_u32(tex0, 0x28, tex5_idx_off);
    for (const auto& it : items) {
        const size_t blocks = (it.width / 4) * (it.height / 4);
        // Mode 2, palette slot 0 (0x8000)
        for (size_t b = 0; b < blocks; b++) push_u16(tex0, 0x8000u);
    }

    while (tex0.size() & 7u) tex0.push_back(0);
    const uint32_t pal_data_off = uint32_t(tex0.size());
    put_u32(tex0, 0x38, pal_data_off);
    for (size_t i = 0; i < items.size(); i++) {
        const uint32_t pal_rel = uint32_t(tex0.size() - pal_data_off);
        put_u16(tex0, pal_entries_pos + i * 4, uint16_t(pal_rel / 8u));
        // 4 palette entries (8 bytes)
        push_u16(tex0, items[i].solid_bgr555);
        push_u16(tex0, items[i].solid_bgr555);
        push_u16(tex0, items[i].solid_bgr555);
        push_u16(tex0, items[i].solid_bgr555);

        auto log2_div8 = [](uint32_t s) -> uint32_t {
            uint32_t v = 0;
            while ((8u << v) < s && v < 7) v++;
            return v;
        };
        const uint32_t param = (tex_rel_offsets[i] / 8u) | (log2_div8(items[i].width) << 20) |
                               (log2_div8(items[i].height) << 23) | (5u << 26);
        put_u32(tex0, tex_entries_pos + i * 8, param);
    }

    put_u32(tex0, 4, uint32_t(tex0.size()));

    // Wrap in BTX0 header (20 bytes: 16-byte header + 1 u32 block offset)
    std::vector<uint8_t> file;
    file.insert(file.end(), {'B', 'T', 'X', '0'});
    push_u16(file, 0xFEFFu);
    push_u16(file, 0x0001u);
    push_u32(file, uint32_t(20 + tex0.size()));
    push_u16(file, 16u);
    push_u16(file, 1u);
    push_u32(file, 20u);
    file.insert(file.end(), tex0.begin(), tex0.end());
    return file;
}

void test_decoder_all_four_modes() {
    // 8x8 texture = 4 blocks (2x2):
    //   (0,0) mode 0 (3 colours + transparent)
    //   (1,0) mode 1 (2 colours + 1/2 avg + transparent)
    //   (0,1) mode 2 (4 palette colours)
    //   (1,1) mode 3 (2 colours + 5/8:3/8 + 3/8:5/8)
    // Palette slot 0:
    //   c0 = 0x001F (R=31, G=0, B=0)   -> RGB6A5: 0x1F00003F
    //   c1 = 0x7C00 (R=0, G=0, B=31)   -> RGB6A5: 0x1F3F0000
    //   c2 = 0x03E0 (R=0, G=31, B=0)   -> RGB6A5: 0x1F003F00
    //   c3 = 0x7FFF (R=31, G=31, B=31) -> RGB6A5: 0x1F3F3F3F
    std::vector<uint8_t> palette;
    push_u16(palette, 0x001Fu);
    push_u16(palette, 0x7C00u);
    push_u16(palette, 0x03E0u);
    push_u16(palette, 0x7FFFu);

    // Every block row has pixel indices [0, 1, 2, 3] = 0b11_10_01_00 = 0xE4
    std::vector<uint8_t> texels;
    for (int b = 0; b < 4; b++) push_u32(texels, 0xE4E4E4E4u);

    std::vector<uint8_t> blocks;
    push_u16(blocks, uint16_t(0u << 14));  // mode 0, pal slot 0
    push_u16(blocks, uint16_t(1u << 14));  // mode 1, pal slot 0
    push_u16(blocks, uint16_t(2u << 14));  // mode 2, pal slot 0
    push_u16(blocks, uint16_t(3u << 14));  // mode 3, pal slot 0

    std::vector<uint32_t> out;
    std::string err;
    CHECK(ntr::decode_tex5_rgb6a5(texels, blocks, palette, 8, 8, out, &err));
    CHECK(out.size() == 64);

    // Hand-computed RGB6A5 values:
    const uint32_t kC0 = 0x1F00003Fu;
    const uint32_t kC1 = 0x1F3F0000u;
    const uint32_t kC2Pal = 0x1F003F00u;
    const uint32_t kC3Pal = 0x1F3F3F3Fu;
    const uint32_t kTrans = 0x00000000u;
    // Mode 1 avg: r5=(31+0)>>1=15 -> r6=31=0x1F; g5=0; b5=15 -> b6=31=0x1F
    const uint32_t kAvg = 0x1F1F001Fu;
    // Mode 3: (5*31)/8 = 19 -> r6=39=0x27; (3*31)/8 = 11 -> b6=23=0x17
    const uint32_t k5of3 = 0x1F170027u;
    const uint32_t k3of5 = 0x1F270017u;

    // Block (0,0) mode 0: row 0, cols 0..3
    CHECK(out[0] == kC0);
    CHECK(out[1] == kC1);
    CHECK(out[2] == kC2Pal);
    CHECK(out[3] == kTrans);

    // Block (1,0) mode 1: row 0, cols 4..7
    CHECK(out[4] == kC0);
    CHECK(out[5] == kC1);
    CHECK(out[6] == kAvg);
    CHECK(out[7] == kTrans);

    // Block (0,1) mode 2: row 4, cols 0..3
    CHECK(out[4 * 8 + 0] == kC0);
    CHECK(out[4 * 8 + 1] == kC1);
    CHECK(out[4 * 8 + 2] == kC2Pal);
    CHECK(out[4 * 8 + 3] == kC3Pal);

    // Block (1,1) mode 3: row 4, cols 4..7
    CHECK(out[4 * 8 + 4] == kC0);
    CHECK(out[4 * 8 + 5] == kC1);
    CHECK(out[4 * 8 + 6] == k5of3);
    CHECK(out[4 * 8 + 7] == k3of5);
}

void test_nsbtx_reader() {
    const std::vector<uint8_t> good = make_nsbtx({{"main", "main_pl", 64, 64, 0x03E0u}});
    ntr::NsbtxTex5 tex;
    std::string err;
    CHECK(ntr::read_nsbtx_tex5(good, "main", "main_pl", tex, &err));
    CHECK(tex.width == 64 && tex.height == 64);
    std::vector<uint32_t> px;
    CHECK(ntr::decode_tex5_rgb6a5(tex.texels, tex.blocks, tex.palette, tex.width, tex.height, px, &err));
    CHECK(px.size() == 64 * 64 && px[0] == 0x1F003F00u && px[4095] == 0x1F003F00u);

    // Cut short at several lengths
    for (size_t cut : {size_t(0), size_t(10), size_t(24), size_t(64), good.size() / 2, good.size() - 1}) {
        std::vector<uint8_t> truncated(good.begin(), good.begin() + std::ptrdiff_t(cut));
        CHECK(!ntr::read_nsbtx_tex5(truncated, "main", "main_pl", tex, &err));
    }

    // Missing texture or palette name
    CHECK(!ntr::read_nsbtx_tex5(good, "missing_tex", "main_pl", tex, &err));
    CHECK(!ntr::read_nsbtx_tex5(good, "main", "missing_pl", tex, &err));

    // Out-of-bounds offsets in TEX0 header (tex0 starts at offset 20)
    {
        auto bad = good;
        put_u16(bad, 20 + 0x0E, 0xFF00u);  // tex_dict_off outside
        CHECK(!ntr::read_nsbtx_tex5(bad, "main", "main_pl", tex, &err));
    }
    {
        auto bad = good;
        put_u32(bad, 20 + 0x24, 0x00FFFFFFu);  // tex5_data_off outside
        CHECK(!ntr::read_nsbtx_tex5(bad, "main", "main_pl", tex, &err));
    }
    {
        auto bad = good;
        put_u32(bad, 20 + 0x28, 0x00FFFFFFu);  // tex5_idx_off outside
        CHECK(!ntr::read_nsbtx_tex5(bad, "main", "main_pl", tex, &err));
    }
    {
        auto bad = good;
        put_u32(bad, 20 + 0x34, 0x00FFFFFFu);  // pal_dict_off outside
        CHECK(!ntr::read_nsbtx_tex5(bad, "main", "main_pl", tex, &err));
    }
    {
        auto bad = good;
        put_u32(bad, 20 + 0x38, 0x00FFFFFFu);  // pal_data_off outside
        CHECK(!ntr::read_nsbtx_tex5(bad, "main", "main_pl", tex, &err));
    }
}

void test_swap_and_filter_order() {
    std::vector<uint32_t> normal(64 * 64, 0x1F003F00u);  // green
    std::vector<uint32_t> red(64 * 64, 0x1F00003Fu);     // red
    std::vector<uint32_t> blue(64 * 64, 0x1F3F0000u);    // blue
    std::vector<uint32_t> purple(64 * 64, 0x1F3F003Fu);  // purple

    ntr::LinkCostumeBank bank;
    CHECK(bank.load_decoded(normal, red, blue, purple));
    CHECK(bank.ready());
    CHECK(bank.memory_bytes() == 4 * 64 * 64 * 4);

    // Exact match is replaced
    {
        std::vector<uint32_t> buf = normal;
        CHECK(bank.maybe_swap(buf.data(), 64, 64, 5, int(ntr::LinkClothes::Red)));
        CHECK(buf == red);
    }
    {
        std::vector<uint32_t> buf = normal;
        CHECK(bank.maybe_swap(buf.data(), 64, 64, 5, int(ntr::LinkClothes::Blue)));
        CHECK(buf == blue);
    }
    {
        std::vector<uint32_t> buf = normal;
        CHECK(bank.maybe_swap(buf.data(), 64, 64, 5, int(ntr::LinkClothes::Purple)));
        CHECK(buf == purple);
    }

    // One different pixel is NOT replaced
    {
        std::vector<uint32_t> buf = normal;
        buf[2048] ^= 1u;
        const std::vector<uint32_t> before = buf;
        CHECK(!bank.maybe_swap(buf.data(), 64, 64, 5, int(ntr::LinkClothes::Red)));
        CHECK(buf == before);
    }

    // Another size (32x16, no train driver given) or another format is NOT replaced
    {
        std::vector<uint32_t> buf = normal;
        CHECK(!bank.maybe_swap(buf.data(), 32, 16, 5, int(ntr::LinkClothes::Red)));
        CHECK(!bank.maybe_swap(buf.data(), 64, 64, 4, int(ntr::LinkClothes::Red)));
        CHECK(!bank.maybe_swap(buf.data(), 64, 64, 7, int(ntr::LinkClothes::Red)));
        CHECK(buf == normal);
    }

    // Original (0) never touches the buffer
    {
        std::vector<uint32_t> buf = normal;
        CHECK(!bank.maybe_swap(buf.data(), 64, 64, 5, int(ntr::LinkClothes::Original)));
        CHECK(buf == normal);
    }

    // Costume goes in BEFORE the texture filter (xBR 2x enlarges the swapped Red costume, not green)
    {
        std::vector<uint32_t> buf = normal;
        CHECK(bank.maybe_swap(buf.data(), 64, 64, 5, int(ntr::LinkClothes::Red)));
        uint8_t* out = nullptr;
        int ow = 0, oh = 0;
        CHECK(texfilter_run(TF_XBR2, reinterpret_cast<const uint8_t*>(buf.data()), 64, 64, 1, &out, &ow, &oh) == 1);
        CHECK(ow == 128 && oh == 128 && out != nullptr);
        if (out) {
            const auto* out32 = reinterpret_cast<const uint32_t*>(out);
            CHECK(out32[0] == 0x1F00003Fu);
            CHECK(out32[128 * 64 + 64] == 0x1F00003Fu);
            std::free(out);
        }
    }
}

// Link in the train's cab and his head on the maps: the costume's colours for his greens, and nothing else.
void test_train_and_maps() {
    const auto px6 = [](uint32_t r, uint32_t g, uint32_t b) { return 0x1F000000u | r | g << 8 | b << 16; };
    const uint32_t green = px6(25, 43, 19), dark = px6(12, 24, 8), hair = px6(63, 59, 3), skin = px6(63, 53, 39);
    std::vector<uint32_t> normal(64 * 64, green), red(64 * 64, px6(57, 7, 0)), blue(64 * 64, px6(5, 25, 51)),
        purple(64 * 64, px6(35, 7, 51));
    for (size_t i = 0; i < 1000; i++) normal[i] = red[i] = blue[i] = purple[i] = i < 500 ? hair : skin;
    for (size_t i = 1000; i < 1500; i++) {
        normal[i] = dark;
        red[i] = px6(30, 3, 0), blue[i] = px6(2, 12, 25), purple[i] = px6(17, 3, 25);
    }
    ntr::LinkCostumeBank bank;
    CHECK(bank.load_decoded(normal, red, blue, purple));

    // The train's driver
    std::vector<uint32_t> driver(32 * 16, green);
    driver[0] = hair, driver[1] = skin, driver[2] = 0, driver[3] = dark;
    std::vector<uint32_t> buf = driver;
    CHECK(!bank.maybe_swap(buf.data(), 32, 16, 5, 3));  // (not known yet)
    CHECK(!bank.add_texture(driver, 64, 64));
    CHECK(bank.add_texture(driver, 32, 16));
    CHECK(!bank.maybe_swap(buf.data(), 32, 16, 5, 0) && buf == driver);
    CHECK(!bank.maybe_swap(buf.data(), 16, 32, 5, 3) && buf == driver);
    CHECK(bank.maybe_swap(buf.data(), 32, 16, 5, 3));
    CHECK(buf[0] == hair && buf[1] == skin && buf[2] == 0);
    CHECK(buf[3] == px6(17, 3, 25) && buf[4] == px6(35, 7, 51));
    std::vector<uint32_t> uniform = driver;  // (the engineer's: another picture)
    uniform[10] = px6(8, 8, 14);
    buf = uniform;
    CHECK(!bank.maybe_swap(buf.data(), 32, 16, 5, 3) && buf == uniform);

    // A sprite that is not Link stays, green or not; one of another size too
    std::vector<uint32_t> tree(16 * 16, 0x10000u | 1u << 17 | 7u | 16u << 5 | 2u << 10);
    const std::vector<uint32_t> tree_was = tree;
    CHECK(!bank.recolour_sprite(tree.data(), 16, 16, 3) && tree == tree_was);
    CHECK(!bank.recolour_sprite(tree.data(), 8, 32, 3) && tree == tree_was);
    CHECK(ntr::is_link_sprite(0x4cd3f8ebu) && ntr::is_link_sprite(0xfccacef8u) && ntr::is_link_sprite(0xf7d9a6f3u));
    CHECK(!ntr::is_link_sprite(0xbc4a5d2cu) && !ntr::is_link_sprite(0xa206eacbu));  // (the engineer's cap, Zelda)

    // Our own drawing of him: greens change, black, white, yellow and nothing stay, as does all of it with Original
    const auto px8 = [](uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return r | g << 8 | b << 16 | a << 24; };
    for (const uint32_t c : {px8(0, 0, 0, 255), px8(255, 255, 255, 255), px8(250, 220, 20, 255), px8(0, 0, 0, 0), px8(205, 255, 25, 255)})
        CHECK(bank.recolour_texel(c, 3) == c);
    const uint32_t cap = px8(60, 130, 20, 255), edge = px8(30, 65, 10, 128);
    CHECK(bank.recolour_texel(cap, 0) == cap);
    const uint32_t to = bank.recolour_texel(cap, 3), half = bank.recolour_texel(edge, 3);
    // (a cap of a brighter green than the texture: the clothes' colour, not a paler one)
    CHECK(bank.recolour_texel(px8(110, 200, 0, 255), 3) == px8(142, 28, 206, 255));
    CHECK((to >> 24) == 255 && (to >> 16 & 255) > (to >> 8 & 255) && (to & 255) > (to >> 8 & 255));
    CHECK((half >> 24) == 128 && (half >> 16 & 255) <= 128 && (half >> 16 & 255) > (half >> 8 & 255));
}

void test_settings_parsing() {
    // Missing / empty / unknown word -> Original (0)
    CHECK(ntr::parse_link_clothes("", false) == 0);
    CHECK(ntr::parse_link_clothes("", true) == 0);
    CHECK(ntr::parse_link_clothes("unknown", true) == 0);
    CHECK(ntr::parse_link_clothes("green", false) == 0);
    CHECK(ntr::parse_link_clothes("99", true) == 0);

    // Save and read back (ST: all 4; PH: Original/Red/Blue, Purple -> Original)
    for (int i = 0; i <= 3; i++) {
        const char* st_name = ntr::link_clothes_name(i, true);
        CHECK(ntr::parse_link_clothes(st_name, true) == i);
    }
    CHECK(ntr::parse_link_clothes("Original", false) == 0);
    CHECK(ntr::parse_link_clothes("Red", false) == 1);
    CHECK(ntr::parse_link_clothes("Blue", false) == 2);
    CHECK(ntr::parse_link_clothes("Purple", false) == 0);
    CHECK(ntr::parse_link_clothes("purple", false) == 0);
    CHECK(ntr::parse_link_clothes("3", false) == 0);
    CHECK(std::strcmp(ntr::link_clothes_name(3, false), "original") == 0);
    CHECK(ntr::parse_link_clothes("Purple", true) == 3);
    CHECK(std::strcmp(ntr::link_clothes_name(3, true), "purple") == 0);
}

}  // namespace

int main() {
    test_decoder_all_four_modes();
    test_nsbtx_reader();
    test_swap_and_filter_order();
    test_train_and_maps();
    test_settings_parsing();
    if (failures) {
        std::fprintf(stderr, "link_costume: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("link_costume: ok\n");
    return 0;
}
