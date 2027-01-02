// The menu's pictures, read from the player's own ROM as the game starts (menu.hpp's MenuArt): the game's emblem in
// the header and the row pointer. Nothing of the game's art is in this repository: only where each picture is in the
// ROM (a file, a cell of its sprite layout, which of the cell's pieces), below in rom_art.cpp. A ROM without them (an
// unknown release, a damaged file) gives none, and the menu draws its own.
//
// The pieces (the DS's file system, NARC archives, LZ compression, palettes, tiles and cells) are here for the tests.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "menu_model.hpp"

namespace ntr {

// One of a cell's sprites, as our drawings are known by (ntr/hd_art.hpp): its place in the picture and whether it is turned over.
struct RomPart {
    int x = 0, y = 0, w = 0, h = 0;
    uint32_t id = 0;
    std::array<uint8_t, 3> mean{};
    bool hf = false, vf = false;
};

struct RomPicture {
    int w = 0, h = 0;
    std::vector<uint32_t> argb;  // 0xAARRGGBB rows (0: clear)
    std::vector<RomPart> parts;  // rom_art::cell()'s sprites, the first in front
    bool empty() const { return w <= 0 || h <= 0; }
};

struct MenuPictures {
    std::array<RomPicture, kArtSlots> slot;  // (MenuArtSlot)
    std::array<std::string, 2> section{};    // the section heads kArtSection0 / 1 go beside
    RomPicture bubble;                       // the game's speech bubble, the action prompt's box (action_prompt.hpp)
    RomPicture rupee;                        // the green rupee beside a price (Phantom Hourglass's shop, single_draw.hpp;
                                             // empty for Spirit Tracks, which has no Single shop page yet)
};

// The menu's pictures for `game` from its ROM (the whole .nds file).
MenuPictures menu_pictures(std::span<const uint8_t> rom, MenuGame game);

// The phone: the game keeps its pictures here as it starts, and the phone's menu (GameMenu.java) asks for them through
// android_bridge.cpp (nativeMenuPicture). Empty until then.
void publish_menu_pictures(const MenuPictures& pictures);
RomPicture published_menu_picture(int slot);

namespace rom_art {

// Where a file of the ROM's file system is, {start, end}; {0, 0} if there is none. `rom` may be only a header that points
// to the two tables right after it (launcher_art.cpp reads no more than that of a ROM on disk).
std::pair<uint32_t, uint32_t> nds_range(std::span<const uint8_t> rom, const std::string& path);
// A file of the ROM's file system by its path ("Screen/Layout/FactoryS.bin"); empty if there is none.
std::span<const uint8_t> nds_file(std::span<const uint8_t> rom, const std::string& path);
// LZ10 / LZ11 data unpacked (anything else: as it is).
std::vector<uint8_t> unpack(std::span<const uint8_t> data);
// A NARC archive's files, by name (lower case); none if it is not one.
struct NarcFile {
    std::string name;
    std::vector<uint8_t> data;
};
std::vector<NarcFile> narc(std::span<const uint8_t> data);
// Cell `cell` of the sprite layout `stem` (stem.ncer, its tiles stem.ncgr, its colours stem.nclr or the archive's first
// palette), drawn: only the pieces (OAM entries) whose bits are set in `pieces` (0: all), cropped to what is drawn.
RomPicture cell(const std::vector<NarcFile>& files, const std::string& stem, int cell, uint32_t pieces = 0);
// Half the size, each pixel the average of four (a pixel shown where two or more of the four are).
RomPicture half_size(const RomPicture& p);
// A one pixel outline of `argb` around what is drawn (a pixel wider each side).
RomPicture outlined(const RomPicture& p, uint32_t argb);

// The archive's files renamed by what they are (their magic): the first palette, tiles, cells and screen become
// "a.nclr", "a.ncgr", "a.ncer" and "a.nscr", so cell(files, "a", n) works on archives whose files have no names.
std::vector<NarcFile> by_kind(const std::vector<NarcFile>& files);
// The archive's first background screen (NSCR), drawn with its first tiles and palette: the whole map, e.g. 256x256 or
// 512x512 (a map wider than 256 pixels is kept in 256x256 blocks, as the DS does). Empty if it has none.
RomPicture screen(const std::vector<NarcFile>& files);
// Part of a picture (clipped to it).
RomPicture crop(const RomPicture& p, int x, int y, int w, int h);

// One of the game's fonts (an NFTR file): each letter's pixels at 2 bits (0 clear, 3 the letter, 1 and 2 its shades).
struct RomFont {
    struct Glyph {
        int left = 0, width = 0, advance = 0;
        std::vector<uint8_t> px;  // cell_w x cell_h levels
    };
    int cell_w = 0, cell_h = 0, line = 0;
    std::vector<Glyph> glyphs;
    std::vector<std::pair<uint16_t, int>> map;  // character -> glyph, sorted by character
    bool ok() const { return cell_w > 0 && !glyphs.empty(); }
    const Glyph* find(uint16_t ch) const;  // (nullptr: the font has no such letter)
    int width(const std::string& latin1, int spacing = 1) const;
};
RomFont font(std::span<const uint8_t> nftr);

}  // namespace rom_art
}  // namespace ntr
