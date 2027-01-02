// The adventure menu's pictures (ph_adventure.hpp): every piece is the game's own, read from the player's ROM as the
// game starts (rom_art.hpp) - the Collection screen's sand and stitched panels, its gold item frames, the tabs' pills,
// the orange selection corners, the red back arrow, the wood plank, the sea chart's water, the green digits, the item,
// treasure, spirit and ship part pictures, and the game's font - packed into one picture the presenter keeps
// (GlPresenter's UI image kAtlasSlot). Nothing of the game's art is in the repository: only where each piece is in the
// ROM. A ROM without them (another release's file names) gives no atlas, and the menu is not offered (ok() false).
// Plain work, no OpenGL (tests/test_adventure.cpp).
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "hd_pieces.hpp"

namespace ph::adventure {

// The pieces, by id.
enum Id : int {
    // field items (in ItemFlag order where they have one) and potions
    kPicShovel, kPicBow, kPicBombs, kPicBoomerang, kPicChus, kPicHook, kPicHammer, kPicRedPotion, kPicPurplePotion,
    kPicYellowPotion,
    // the collection
    kPicDigit0, kPicShield = kPicDigit0 + 10, kPicHourglass, kPicSword, kPicPhantomSword, kPicAzurine, kPicCrimsonine,
    kPicAquanine, kPicHourglassPanel, kPicSlot, kPicSlotWide, kPicMetalsPanel,
    kPicSpiritPower, kPicSpiritWisdom, kPicSpiritCourage, kPicGemWisdom, kPicGemPower, kPicGemCourage, kPicSunKey,
    kPicGhostKey, kPicKingsKey, kPicTreasureMap, kPicCorners, kPicSpiritPanel,
    kPicQuiver0, kPicQuiver1, kPicBombBag0, kPicBombBag1, kPicChuBag0, kPicChuBag1, kPicNext, kPicPrev, kPicBack,
    kPicTabTeal, kPicTabTealOn, kPicTabBrown,
    kPicTreasure0, kPicPartTile = kPicTreasure0 + 8, kPicPart0, kPicCyclone = kPicPart0 + 8, kPicShip, kPicRupee,
    kPicSlate, kPicHeart,
    // the temple's sand and time (ph_sand_timer.hpp): four hourglasses, 0-9 and the colon, the same in red
    kPicTimerGlass0, kPicTimerDigit0 = kPicTimerGlass0 + 4, kPicTimerLow0 = kPicTimerDigit0 + 11, kPicTimerEnd = kPicTimerLow0 + 11,
    // backgrounds
    kPicSand = kPicTimerEnd, kPicPanel, kPicWood, kPicSea,
    kPicChart0, kPicChart1, kPicChart2, kPicChart3,  // the seas' charts by the game's number (SW, NW, SE, NE), 256 x 192
    kPics,
    // silhouettes: the same pieces, as a shadow (what is not found yet)
    kSil0 = kPics,
    kPieces = kPics * 2,
};

// Colour schemes of the font: its levels 1 (edge), 2 (shadow) and 3 (the letter).
enum Scheme : int { kInk, kGold, kCream, kNavy, kDim, kSchemes };

constexpr int kAtlasSlot = 9;  // (GlPresenter's UI images: the menu's 0-5, the bubble 6, the trophies 7, the rupee 8)

class Art {
public:
    // From the ROM (the whole .nds file). Plain work, any thread.
    void build(std::span<const uint8_t> rom);
    bool ok() const { return ok_; }
    // Missing pieces, for the log ("12 of 80 pieces missing").
    int missing() const { return missing_; }

    // The atlas (0xAARRGGBB rows): the presenter takes it once (draw() does).
    int width() const { return w_; }
    int height() const { return h_; }
    const std::vector<uint32_t>& pixels() const { return px_; }
    // The same atlas hd_scale() times larger, each piece enlarged on its own with xBR (the 3D texture filter,
    // texfilter.h): smooth at any window size. Same layout, so a piece's 0-1 place is the same in both. Empty when
    // it could not be made (the 1x atlas is drawn instead).
    int hd_scale() const { return hd_k_; }
    const std::vector<uint32_t>& hd_pixels() const { return hd_px_; }

    struct Piece {
        int x = 0, y = 0, w = 0, h = 0;
        int id = -1;
        bool empty() const { return w <= 0 || h <= 0; }
    };
    const Piece& piece(int id) const;
    // The pictures (and silhouettes) our own drawings show with "HD text and menus" on; made when first asked for.
    const ntr::DrawnAtlas& drawn(const ntr::HdArtSheet& sheet) const;
    // A piece's own pixels; and any picture `k` times larger, as the atlas is (`wrap`: a tile).
    std::vector<uint32_t> picture(int id) const;
    static std::vector<uint32_t> enlarged(const std::vector<uint32_t>& px, int w, int h, int k, bool wrap = false);
    struct Glyph {
        Piece at;
        int left = 0, advance = 0;
    };
    const Glyph* glyph(int scheme, unsigned char c) const;
    int text_width(const std::string& s) const;
    int line_height() const { return font_h_; }

private:
    bool ok_ = false;
    int missing_ = 0;
    int w_ = 0, h_ = 0;
    std::vector<uint32_t> px_;
    int hd_k_ = 0;
    std::vector<uint32_t> hd_px_;
    void enlarge(int k);
    std::vector<Piece> pieces_;
    std::vector<ntr::RomPicture> cells_;  // (those made of sprites, by id)
    mutable ntr::DrawnAtlas drawn_;
    mutable bool drawn_made_ = false;
    std::vector<Glyph> glyphs_;  // scheme * 96 + (c - 32)
    int font_h_ = 16;
};

}  // namespace ph::adventure
