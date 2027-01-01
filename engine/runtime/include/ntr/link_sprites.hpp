// Link's clothes on the 2D pictures of him (his head on the maps): which sprites show Link, and their greens in the
// chosen colour. The frontend fills this in from the player's ROM (frontend/src/link_costume.cpp); the 2D renderer
// (third_party/ffcc_link_sprites.inc) asks it.
#pragma once
#include <cstdint>

namespace ntr {
struct LinkSprites {
    // A sprite's pixels (bits 0-14 its colour, 16 solid, 17-24 its number in the palette): recoloured if it is Link.
    bool (*recolour)(uint32_t* pixels, int w, int h, int choice);
    // Whether a sprite's id (HdArtPiece::id) is a picture of Link.
    bool (*known)(uint32_t id);
    // A texel of our own drawing of him (RGBA8, premultiplied), in the chosen colour.
    uint32_t (*texel)(uint32_t rgba, int choice);
};
// Kept by the caller for as long as the program runs; set before the first frame. Null: none.
void set_link_sprites(const LinkSprites* sprites);
}  // namespace ntr
