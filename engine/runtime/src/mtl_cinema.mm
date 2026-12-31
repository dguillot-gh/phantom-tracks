// Native Apple Metal implementation of GlCinema (cinema bars + bokeh depth of field with focus pull).
#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "MetalContext.h"
#include "mtl_cinema_shaders.hpp"
#include "gl_cinema.hpp"

namespace melonDS {
extern int FfccTranslucentDepth;
extern unsigned FfccDofBackTex, FfccDofAlphaTex;
}

namespace ntr {

int GlCinema::debug_view() {
    static const int debug = std::getenv("ST_DOF_DEBUG") ? std::atoi(std::getenv("ST_DOF_DEBUG")) : 0;
    return debug;
}

namespace {

constexpr int kMaxSpots = 64;


struct CinemaUniforms {
    float focusPoint[2];
    float tileUv[2];
    float texel[2];
    float mixFactor;
    float bar;
    float radius;
    int mixed;
    int hasDepth;
    int debug;
    int spotCount;
    int _pad[3];
    float spots[kMaxSpots][4];
};

struct CinemaMtlState {
    bool init = false;
    id<MTLRenderPipelineState> psoFocus = nil;
    id<MTLRenderPipelineState> psoTile = nil;
    id<MTLRenderPipelineState> psoMain = nil;
    id<MTLTexture> dummyDepth = nil;
    id<MTLTexture> dummyColor = nil;
};

CinemaMtlState& cinema_mtl() {
    static CinemaMtlState s;
    return s;
}

}  // namespace

GlCinema::~GlCinema() { release(); }

void GlCinema::release() {
    if (copy_tex_) ntr::mtl::release_texture(copy_tex_);
    if (tile_tex_) ntr::mtl::release_texture(tile_tex_);
    for (int i = 0; i < 3; i++)
        if (focus_tex_[i]) ntr::mtl::release_texture(focus_tex_[i]);
    program_ = tile_program_ = focus_program_ = vao_ = fb_ = copy_fb_ = copy_tex_ = tile_tex_ = 0;
    focus_tex_[0] = focus_tex_[1] = focus_tex_[2] = 0;
    w_ = h_ = tile_w_ = tile_h_ = 0;
}

bool GlCinema::frame(bool cutscene) {
    const auto want = [&](int mode) { return mode == 2 || (mode == 1 && cutscene) ? 1.0f : 0.0f; };
    const float step = 1.0f / 30.0f;
    const float bars = bars_, dof = dof_;
    const auto toward = [&](float v, float to) { return v < to ? std::min(to, v + step) : std::max(to, v - step); };
    bars_ = toward(bars_, want(bars_mode));
    dof_ = toward(dof_, want(dof_mode));
    melonDS::FfccTranslucentDepth = dof_ > 0 ? 1 : 0;
    return bars_ != bars || dof_ != dof;
}

bool GlCinema::ensure(int w, int h, int tile) {
    if (failed_) return false;
    CinemaMtlState& s = cinema_mtl();
    id<MTLDevice> dev = ntr::mtl::device();
    if (!dev) return false;

    if (!s.init) {
        s.init = true;
        std::string err;
        id<MTLLibrary> lib = ntr::mtl::compile_library(mtl_shaders::kCinemaMSL, "cinema", err);
        if (!lib) { failed_ = true; return false; }
        id<MTLFunction> vs = [lib newFunctionWithName:@"cinema_vs"];
        NSError* nsErr = nil;
        auto makePso = [&](NSString* fn, MTLPixelFormat fmt) -> id<MTLRenderPipelineState> {
            MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
            d.vertexFunction = vs;
            d.fragmentFunction = [lib newFunctionWithName:fn];
            d.colorAttachments[0].pixelFormat = fmt;
            return [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        };
        s.psoFocus = makePso(@"focus_fs", MTLPixelFormatRGBA8Unorm);
        s.psoTile = makePso(@"tile_fs", MTLPixelFormatRGBA8Unorm);
        s.psoMain = makePso(@"main_fs", MTLPixelFormatBGRA8Unorm);
        s.dummyDepth = ntr::mtl::make_texture_2d(1, 1, MTLPixelFormatDepth32Float_Stencil8,
                                                   MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget,
                                                   MTLStorageModePrivate);
        s.dummyColor = ntr::mtl::make_texture_2d(1, 1, MTLPixelFormatRGBA8Unorm,
                                                   MTLTextureUsageShaderRead, MTLStorageModeShared);
        if (!s.psoFocus || !s.psoTile || !s.psoMain) { failed_ = true; return false; }
    }

    if (!focus_tex_[0]) {
        for (int i = 0; i < 3; i++) {
            id<MTLTexture> t = ntr::mtl::make_texture_2d(
                1, 1, MTLPixelFormatRGBA8Unorm,
                MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
            focus_tex_[i] = ntr::mtl::register_texture(t);
        }
        focus_fresh_ = true;
    }
    if (w != w_ || h != h_ || !copy_tex_) {
        id<MTLTexture> ct = ntr::mtl::make_texture_2d(
            w, h, MTLPixelFormatBGRA8Unorm,
            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
        if (!copy_tex_) copy_tex_ = ntr::mtl::register_texture(ct);
        else ntr::mtl::replace_texture(copy_tex_, ct);
        w_ = w; h_ = h;
    }
    const int tw = (w + tile - 1) / tile, th = (h + tile - 1) / tile;
    if (tw != tile_w_ || th != tile_h_ || !tile_tex_) {
        id<MTLTexture> tt = ntr::mtl::make_texture_2d(
            tw, th, MTLPixelFormatRGBA8Unorm,
            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
        if (!tile_tex_) tile_tex_ = ntr::mtl::register_texture(tt);
        else ntr::mtl::replace_texture(tile_tex_, tt);
        tile_w_ = tw; tile_h_ = th;
    }
    return true;
}

void GlCinema::post(unsigned color, unsigned depth, int w, int h, int scale) {
    if (!active() || w <= 0 || h <= 0) return;
    id<MTLTexture> colorTex = ntr::mtl::lookup_texture(color);
    if (!colorTex) return;

    const float dof_ease = dof_ * dof_ * (3 - 2 * dof_);
    const float radius = depth ? 5.0f * float(std::max(scale, 1)) * dof_ease : 0.0f;
    const int tile = std::max(8, int(std::ceil(5.0f * float(std::max(scale, 1)))));
    if (radius <= 0) focus_fresh_ = true;
    if (!ensure(w, h, tile)) return;

    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;
    CinemaMtlState& s = cinema_mtl();

    id<MTLTexture> depthTex = depth ? ntr::mtl::lookup_texture(depth) : s.dummyDepth;
    const int mixed = melonDS::FfccDofAlphaTex && melonDS::FfccDofBackTex && depth != melonDS::FfccDofBackTex;
    id<MTLTexture> backTex = mixed ? ntr::mtl::lookup_texture(melonDS::FfccDofBackTex) : depthTex;
    id<MTLTexture> alphaTex = mixed ? ntr::mtl::lookup_texture(melonDS::FfccDofAlphaTex) : s.dummyColor;
    id<MTLTexture> copyTex = ntr::mtl::lookup_texture(copy_tex_);
    id<MTLTexture> tileTex = ntr::mtl::lookup_texture(tile_tex_);
    id<MTLTexture> focus0 = ntr::mtl::lookup_texture(focus_tex_[0]);
    id<MTLTexture> focus1 = ntr::mtl::lookup_texture(focus_tex_[1]);
    id<MTLTexture> focus2 = ntr::mtl::lookup_texture(focus_tex_[2]);
    if (!depthTex) depthTex = s.dummyDepth;
    if (!backTex) backTex = depthTex;
    if (!alphaTex) alphaTex = s.dummyColor;

    const float tile_u = float(tile) / float(w), tile_v = float(tile) / float(h);
    CinemaUniforms u{};
    u.focusPoint[0] = focus_x_; u.focusPoint[1] = focus_y_;
    u.tileUv[0] = tile_u; u.tileUv[1] = tile_v;
    u.texel[0] = 1.0f / float(w); u.texel[1] = 1.0f / float(h);
    u.mixed = mixed;
    u.hasDepth = depth ? 1 : 0;
    const float aspect = float(w) / float(h), target = aspect >= 1.6f ? 2.39f : 2.0f;
    const float ease = bars_ * bars_ * (3 - 2 * bars_);
    u.bar = std::max(0.0f, (1.0f - aspect / target) / 2.0f) * ease;
    u.radius = radius;
    u.debug = debug_view();
    if (u.debug) {
        u.spotCount = int(std::min<size_t>(spots_.size(), kMaxSpots));
        for (int i = 0; i < u.spotCount; i++) {
            u.spots[i][0] = spots_[size_t(i)][0];
            u.spots[i][1] = spots_[size_t(i)][1];
            u.spots[i][2] = spots_[size_t(i)][2];
        }
    }

    if (radius > 0) {
        if (focus_transition_ != transition_seen_ && !focus_fresh_) {
            id<MTLTexture> prev = focus_cur_ == 0 ? focus1 : focus0;
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            [blit copyFromTexture:prev sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(1, 1, 1)
                        toTexture:focus2 destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [blit endEncoding];
        }
        transition_seen_ = focus_transition_;

        CinemaUniforms fu = u;
        fu.focusPoint[0] = target_x_; fu.focusPoint[1] = target_y_;
        fu.mixFactor = focus_fresh_ ? 1.0f : focus_mix_;
        id<MTLTexture> curFocus = focus_cur_ == 0 ? focus0 : focus1;
        {
            MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture = curFocus;
            rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
            [enc setViewport:(MTLViewport){0, 0, 1, 1, 0, 1}];
            [enc setRenderPipelineState:s.psoFocus];
            [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:0];
            [enc setFragmentTexture:depthTex atIndex:1];
            [enc setFragmentTexture:focus2 atIndex:3];
            [enc setFragmentTexture:backTex atIndex:4];
            [enc setFragmentTexture:alphaTex atIndex:5];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [enc endEncoding];
        }
        focus_cur_ = 1 - focus_cur_;
        focus_fresh_ = false;

        {
            MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture = tileTex;
            rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
            [enc setViewport:(MTLViewport){0, 0, double(tile_w_), double(tile_h_), 0, 1}];
            [enc setRenderPipelineState:s.psoTile];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:0];
            [enc setFragmentTexture:depthTex atIndex:1];
            [enc setFragmentTexture:curFocus atIndex:3];
            [enc setFragmentTexture:backTex atIndex:4];
            [enc setFragmentTexture:alphaTex atIndex:5];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [enc endEncoding];
        }
    }

    // Copy current 3D color to read while shading back into colorTex.
    {
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        [blit copyFromTexture:colorTex sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(w, h, 1)
                    toTexture:copyTex destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [blit endEncoding];
    }

    id<MTLTexture> activeFocus = (focus_cur_ == 0 ? focus1 : focus0);
    {
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = colorTex;
        rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc setViewport:(MTLViewport){0, 0, double(w), double(h), 0, 1}];
        [enc setRenderPipelineState:s.psoMain];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:0];
        [enc setFragmentTexture:copyTex atIndex:0];
        [enc setFragmentTexture:depthTex atIndex:1];
        [enc setFragmentTexture:tileTex atIndex:2];
        [enc setFragmentTexture:activeFocus atIndex:3];
        [enc setFragmentTexture:backTex atIndex:4];
        [enc setFragmentTexture:alphaTex atIndex:5];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }
}

}  // namespace ntr
