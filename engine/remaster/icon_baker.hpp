// Upfront ROM-Baked 3D Item Icons into a cached 128x128 RGBA8 atlas (Phase 4).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <filesystem>
#include <unordered_map>
#include <vector>

#include "remaster_types.hpp"
#include "rom_asset_cache.hpp"

namespace ntr::remaster {

inline constexpr uint32_t kItemIconSize = 128u;
inline constexpr const char* kIconAtlasFilename = "item_icons.atlas";
inline constexpr const char* kIconManifestFilename = "item_icons.json";

struct ItemIconSpec {
    uint32_t item_id = 0;
    float tint_r = 1.0f;
    float tint_g = 1.0f;
    float tint_b = 1.0f;
    // Optional pre-rendered 128x128 RGBA8 pixels from an offscreen GL/GLES FBO pass.
    // When empty, the baker synthesizes a clean lit shaded emblem with transparent background.
    std::vector<uint8_t> rendered_rgba8;
};

struct IconAtlasRect {
    uint32_t item_id = 0;
    uint32_t x = 0;
    uint32_t y = 0;
    uint32_t w = kItemIconSize;
    uint32_t h = kItemIconSize;
};

struct IconAtlas {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba8;
    std::unordered_map<uint32_t, IconAtlasRect> rects;

    bool lookup(uint32_t item_id, IconAtlasRect& out_rect) const {
        auto it = rects.find(item_id);
        if (it == rects.end()) return false;
        out_rect = it->second;
        return true;
    }

    bool empty() const noexcept { return width == 0 || height == 0 || rgba8.empty(); }
};

// Registers an upfront icon baking stage into RomBakePipeline.
// Outputs cached atlas + metadata into <rom_cache_dir>/icons/.
BakeStage make_icon_bake_stage(std::vector<ItemIconSpec> items);

bool load_icon_atlas(const std::filesystem::path& icons_dir, IconAtlas& out_atlas);

}  // namespace ntr::remaster
