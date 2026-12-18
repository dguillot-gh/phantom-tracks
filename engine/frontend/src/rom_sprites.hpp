// The game's own sprites, read from the player's ROM (never stored or shared): its menus' item, treasure and pure
// metal pictures, for the decorated frame's showcase. The DS keeps them in pieces (NitroFS files, LZ77-compressed
// NARC archives of a palette NCLR, tiles NCGR and cells NCER that place 8x8 tiles into each picture); this puts each
// asked-for cell together as the DS would and packs them into one RGBA atlas.
// Also the game's NFTR fonts, as a coverage atlas (RomFont). Standard library only, no SDL nor OpenGL; implementation:
// rom_sprites.cpp, which parses the ROM's formats itself.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ntr {

struct SpriteRect {
    int x = 0, y = 0, w = 0, h = 0;  // in the atlas, pixels (w 0: missing)
};

// The sprites asked for, packed into one picture.
struct SpriteAtlas {
    int width = 0, height = 0;
    std::vector<uint32_t> rgba;     // 0xAABBGGRR, rows top down
    std::vector<SpriteRect> rects;  // one per sprite asked for, in that order
};

// One sprite to read: a NARC in NitroFS and the cell (or texture) in it.
struct SpriteRef {
    const char* file;  // NitroFS path of the NARC, e.g. "/English/Menu/UI_main/cltItemU.bin"
    int cell;          // its cell index
    // Or one of an archive's textures (three files each: its blocks' palettes, the colours, the pixels; 4x4-compressed), so
    // wide: half its size, in its own colours, with an outline.
    int texture_width = 0;
};

// Builds the atlas from `rom` (a whole .nds image). Sprites it cannot find or read get an empty rect.
SpriteAtlas build_sprite_atlas(const std::vector<uint8_t>& rom, const std::vector<SpriteRef>& refs);

// One of the game's fonts (NFTR), its Latin-1 letters in a 16 x 16 grid of cells, a pixel of space round each. (At
// 0x90-0x96, where Latin-1 has none, the DS's buttons of its own: A, B, X, Y, L, R and the cross; the font's 0xE000-.)
struct RomFont {
    struct Glyph {
        bool ok = false;
        int left = 0, width = 0, advance = 0;  // font pixels: before the letter, the letter, to the next one
    };
    int cell_w = 0, cell_h = 0;     // a letter's box
    int atlas_w = 0, atlas_h = 0;
    std::array<Glyph, 256> glyph{};
    std::vector<uint8_t> coverage;  // atlas_w x atlas_h, 0-255
    bool ok() const { return !coverage.empty(); }
    int cell_x(int c) const { return (c % 16) * (cell_w + 2) + 1; }
    int cell_y(int c) const { return (c / 16) * (cell_h + 2) + 1; }
};

// The font at NitroFS path `file` (e.g. "/Font/zeldaDS_15.nftr"); not ok() when it cannot be read.
RomFont load_rom_font(const std::vector<uint8_t>& rom, const std::string& file);

}  // namespace ntr
