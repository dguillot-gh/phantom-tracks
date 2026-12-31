#import <Metal/Metal.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "GPU3D_TexcacheMetal.h"
#include "MetalContext.h"

namespace melonDS {

extern int FfccTexFilter;
extern int FfccLinkCostume;

unsigned TexcacheMetalLoader::GenerateTexture(u32 width, u32 height, u32 layers) {
    id<MTLDevice> dev = ntr::mtl::device();
    if (!dev) return 0;

    id<MTLTexture> tex = ntr::mtl::make_upload_texture_array(
        static_cast<int>(width), static_cast<int>(height), static_cast<int>(std::max<u32>(layers, 1)),
        MTLPixelFormatRGBA8Unorm);
    if (!tex) return 0;
    return ntr::mtl::register_texture(tex);
}

void TexcacheMetalLoader::UploadTexture(unsigned handle, u32 width, u32 height, u32 layer, void* data) {
    if (!handle || !data || width == 0 || height == 0) return;
    id<MTLTexture> tex = ntr::mtl::lookup_texture(handle);
    if (!tex) return;

    // Scale RGB6A5 colours by 4 (0..63 -> 0..252) and alpha by 8 (0..31 -> 0..248) so linear sampling has extra bits,
    // matching the patched GPU3D_TexcacheOpenGL.cpp layout.
    static thread_local std::vector<u32> scaled;
    const u32* from = static_cast<const u32*>(data);
    const size_t count = static_cast<size_t>(width) * height;
    scaled.resize(count);
    for (size_t i = 0; i < count; i++) {
        scaled[i] = ((from[i] & 0x003F3F3Fu) << 2) | ((from[i] & 0x1F000000u) << 3);
    }

    ntr::mtl::upload_texture_slice(tex, static_cast<int>(layer), 0, 0,
                                   static_cast<int>(width), static_cast<int>(height),
                                   scaled.data(), static_cast<size_t>(width) * 4u);
}

void TexcacheMetalLoader::DeleteTexture(unsigned handle) {
    if (handle) ntr::mtl::release_texture(handle);
}

int TexcacheMetalLoader::FfccFilter() const {
    return FfccTexFilter;
}

int TexcacheMetalLoader::FfccCostume() const {
    return FfccLinkCostume;
}

u32 TexcacheMetalLoader::FfccMaxSide() const {
    return 4096;
}

}  // namespace melonDS
