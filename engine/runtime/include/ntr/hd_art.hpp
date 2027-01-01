// Our own drawings of the 2D sprites ("HD text and menus"): one sheet per game, and which sprite each piece stands for.
// A sprite is known by its pixels' numbers in its palette, so by the picture and not by the place it has in memory.
// The sheets are drawn by engine/tools/hd_art (vector drawings of ours, none of the games' pictures).
#pragma once
#include <cstdint>

namespace ntr {
struct HdArtPiece {
    uint32_t id;         // FNV-1a of the pixels' palette numbers, row by row, then the width and the height
    int16_t w, h;        // the sprite, in DS pixels
    int x, y;            // its first texel on the sheet
    uint8_t mean[3];     // the DS colours' mean, of 8 bits: tells apart pictures that differ by palette alone
};
struct HdArtSheet {
    int width = 0, height = 0;
    int up = 1;                      // texels to a DS pixel
    const uint32_t* rgba = nullptr;  // premultiplied
    const HdArtPiece* pieces = nullptr;
    int count = 0;
    const HdArtPiece* maps = nullptr;  // pictures that are on a map only (no drawing, x and y unused): a screen with one is a map
    int map_count = 0;
};
// Kept by the caller for as long as the program runs; set before the first frame.
void set_hd_art(const HdArtSheet* sheet);
}  // namespace ntr
