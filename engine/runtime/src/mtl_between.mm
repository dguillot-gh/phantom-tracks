// Native Apple Metal implementation of GlBetween (interpolated frames between emulated frames).
#import <Metal/Metal.h>

#include <algorithm>

#include "GPU_Metal.h"
#include "MetalContext.h"
#include "gl_between.hpp"
#include "gx_hook.hpp"

namespace melonDS {
extern bool FfccSeamSkip3D;
}

namespace ntr {

GlBetween::~GlBetween() { release(); }

void GlBetween::release() {
    if (saved_3d_) ntr::mtl::release_texture(saved_3d_);
    if (out_tex_) ntr::mtl::release_texture(out_tex_);
    saved_3d_ = out_tex_ = out_fb_ = read_fb_ = draw_fb_ = 0;
    w_ = h_ = 0;
}

void GlBetween::ensure_size(int w, int h) {
    if (w == w_ && h == h_ && saved_3d_ && out_tex_) return;
    release();
    w_ = w;
    h_ = h;
    id<MTLTexture> s3d = ntr::mtl::make_texture_2d(
        w, h, MTLPixelFormatBGRA8Unorm,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
        MTLStorageModePrivate);
    id<MTLTexture> out = ntr::mtl::make_texture_array(
        w, h, 2, MTLPixelFormatBGRA8Unorm,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
        MTLStorageModePrivate);
    saved_3d_ = ntr::mtl::register_texture(s3d);
    out_tex_ = ntr::mtl::register_texture(out);
}

uint32_t GlBetween::render(melonDS::MetalRenderer& r) {
    const unsigned tex3d = r.OutputTex3DHandle();
    int w = 0, h = 0;
    if (!ntr::mtl::texture_size(tex3d, w, h) || w <= 0 || h <= 0) return 0;
    ensure_size(w, h);

    auto& r3d = r.Renderer3D();
    const bool own_target = (r3d.ColorTextureHandle() == tex3d && !melonDS::FfccSeamSkip3D);
    if (own_target) {
        r3d.SetColorTextureOverride(saved_3d_);
        r.SetOutputTex3DHandle(saved_3d_);
    } else if (id<MTLCommandBuffer> cb = ntr::mtl::command_buffer()) {
        id<MTLTexture> src = ntr::mtl::lookup_texture(tex3d);
        id<MTLTexture> dst = ntr::mtl::lookup_texture(saved_3d_);
        if (src && dst) {
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            [blit copyFromTexture:src sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(w, h, 1)
                        toTexture:dst destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [blit endEncoding];
        }
    }

    const int jobs = melonDS::FfccLayerJobCount;
    bool jobs_3d = false;
    for (int k = 0; k < jobs; k++) jobs_3d |= (melonDS::FfccLayerJobEngine[k] == 0 && (melonDS::FfccLayerJobMask[k] & 1));
    if (!jobs_3d) melonDS::FfccLayerJobCount = 0;

    melonDS::FfccShown3D = true;
    r.Start3DRendering();
    const int iris[2] = {melonDS::FfccIrisShown[0], melonDS::FfccIrisShown[1]};
    std::copy_n(melonDS::FfccIris, 2, melonDS::FfccIrisShown);
    r.Renderer2DA().RenderScreen(0, 192);
    r.RenderScreen(0, 192, out_tex_);
    std::copy_n(iris, 2, melonDS::FfccIrisShown);
    melonDS::FfccShown3D = false;
    melonDS::FfccLayerJobCount = jobs;

    if (own_target) {
        r3d.SetColorTextureOverride(0);
        r.SetOutputTex3DHandle(tex3d);
    } else if (id<MTLCommandBuffer> cb = ntr::mtl::command_buffer()) {
        id<MTLTexture> src = ntr::mtl::lookup_texture(saved_3d_);
        id<MTLTexture> dst = ntr::mtl::lookup_texture(tex3d);
        if (src && dst) {
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            [blit copyFromTexture:src sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(w, h, 1)
                        toTexture:dst destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [blit endEncoding];
        }
    }
    return out_tex_;
}

}  // namespace ntr
