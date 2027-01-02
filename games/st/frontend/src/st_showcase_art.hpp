// The adventure menu's pictures (st_showcase.hpp), Spirit Tracks's side of Phantom Hourglass's ph_adventure_art.hpp:
// every piece is the game's own, read from the player's ROM as the game starts (rom_art.hpp) - the Collection
// screen's cloth and its gold-rimmed panels, the item slots, the Rail Map's parchment, the wood, the field items and
// potions of the land screen, the Spirit Flute and its notes, the letters, the stamp book's Niko, the hearts, rupee,
// tears and keys, the treasures of the Trading Post's list, the selection corners, the back arrow, the tab pictures
// and the game's font - packed into one picture the presenter keeps (GlPresenter's UI image kAtlasSlot). Nothing of
// the game's art is in the repository: only where each piece is in the ROM. A ROM without them gives no atlas, and
// the panel is drawn without the game's pictures (ok() false).
//
// As in Phantom Hourglass the atlas is also made hd_scale() times larger, each piece enlarged on its own with xBR
// (the 3D texture filter, texfilter.h): smooth at any window size.
//
// Plain work, no OpenGL (tests/test_st_showcase.cpp).
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "hd_pieces.hpp"

namespace st::showcase {

enum Pic : int {
    // field items (Item order: Whirlwind, Boomerang, Whip, Bow, Bombs, Sand Wand), then the Bow of Light
    kPicItem0,
    kPicBowOfLight = kPicItem0 + 6,
    kPicRedPotion, kPicPurplePotion, kPicYellowPotion,
    // the collection
    kPicFlute, kPicNote0, kPicLetter = kPicNote0 + 5, kPicStampBook, kPicHeart, kPicRupee, kPicTear, kPicKey,
    kPicRabbit, kPicForceGem,
    kPicRealm0, kPicTreasure0 = kPicRealm0 + 5, kPicTabCollection = kPicTreasure0 + 16, kPicTabMap, kPicTabRailMap,
    kPicTabSave, kPicCorners, kPicBack, kPicRealms,
    // frames and backgrounds
    kPicSlot, kPicSlotOn, kPicPanel, kPicBanner, kPicParchment, kPicCloth, kPicFringe, kPicWood,
    kPics,
    // silhouettes: the same pieces as a shadow (not found yet)
    kSil0 = kPics,
    kPieces = kPics * 2,
};

// Colour schemes of the ROM font: its levels 1 (edge), 2 (shadow) and 3 (the letter).
enum Scheme : int { kCream, kGold, kInk, kDim, kGreen, kSchemes };

constexpr int kAtlasSlot = 9;  // (GlPresenter's UI images: the menu's 0-5, the bubble 6, ... 9 the adventure menu's)

class Art {
public:
    // From the ROM (the whole .nds file). Plain work, any thread.
    void build(std::span<const uint8_t> rom);
    bool ok() const { return ok_; }
    int missing() const { return missing_; }

    int width() const { return w_; }
    int height() const { return h_; }
    const std::vector<uint32_t>& pixels() const { return px_; }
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

}  // namespace st::showcase
