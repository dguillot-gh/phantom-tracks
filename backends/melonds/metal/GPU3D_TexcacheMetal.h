#pragma once

#include "GPU3D_Texcache.h"

namespace melonDS {

class TexcacheMetalLoader {
public:
    TexcacheMetalLoader() = default;

    unsigned GenerateTexture(u32 width, u32 height, u32 layers);
    void UploadTexture(unsigned handle, u32 width, u32 height, u32 layer, void* data);
    void DeleteTexture(unsigned handle);

    int FfccFilter() const;
    int FfccCostume() const;
    u32 FfccMaxSide() const;
};

using TexcacheMetal = Texcache<TexcacheMetalLoader, unsigned>;

}  // namespace melonDS
