#pragma once

#include "GPU2D_Metal.h"
#include "ntr/hd_art.hpp"

namespace melonDS::mtl_hud {

struct BarCopyEntry {
    int sprite = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

struct LayoutOutput {
    float hud[128][4] = {};
    BarCopyEntry copies[64] = {};
    int copyCount = 0;
    bool veil = false;
    float textHud[4] = {0.0f, 192.0f, 0.0f, 1.0f};
    float textRect[4] = {};
    int moved[32][5] = {};
    int movedCount = 0;
    int hudSeen = 1000;
};

struct LayoutParams {
    int wideExtra = 0;
    int hudEdges = 0;
    int hudScale = 100;
    int hudSides = 0;
    int hudProfile = 0;
    int hudEdgeMid = 0;
    int hudColumnIn = 0;
    int fullBars = 0;
    int prevHudSeen = 1000;
};

// Computes per-sprite widescreen HUD anchor/offset/scale transforms and widened bar copies for engine A.
void compute_hud_layout(const MetalRenderer2D::sSpriteConfig::sOAM oam[128], int numSprites, bool window,
                        const LayoutParams& params, LayoutOutput& out);

// Matches active OAM sprites against an HdArtSheet by FNV-1a palette-index hash and mean RGB tolerance.
// Writes -(piece.x | (piece.y << 16)) - 1 into hdAt[i] for matches, or 0 otherwise.
void match_hd_art(const MetalRenderer2D::sSpriteConfig::sOAM oam[128], int numSprites,
                  const u8* vram, u32 vramMask, const u16* pal, bool mosaic,
                  const ntr::HdArtSheet& sheet, int hdAt[128]);

}  // namespace melonDS::mtl_hud
