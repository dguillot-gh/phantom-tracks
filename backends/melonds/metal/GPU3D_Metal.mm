#import <Metal/Metal.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

#include "GPU.h"
#include "GPU3D_Metal.h"
#include "GPU_Metal.h"
#include "Metal3DShaders.h"
#include "MetalContext.h"
#include "NDS.h"

namespace melonDS {

extern int FfccWideExtra;
extern bool FfccSeamSkip3D;
extern bool FfccLightCapture;

// Globals normally defined in GPU3D_OpenGL.cpp / GPU3D_Compute.cpp.
bool (*FfccLightTexture)(void* renderer, u32 texparam, u32 texpal, unsigned* texture, u32* layer) = nullptr;
void* FfccLightRenderer = nullptr;
bool FfccMaySkip3D = false;
bool FfccOwed3D = false;
bool FfccShown3D = false;
unsigned FfccLightAttrTex = 0;
void (*FfccPost3DHook)(void*, unsigned, unsigned, int, int, int) = nullptr;
void* FfccPost3DContext = nullptr;
int FfccTranslucentDepth = 0;
unsigned FfccDofBackTex = 0;
unsigned FfccDofAlphaTex = 0;
int FfccComputeOutputWidth = 0;

namespace {

struct ClearBitmapParams {
    float offset[2];
    u32 opaquePolyID;
    u32 _pad;
};

struct RenderDrawParams {
    int renderMode;
    int wbuffer;
    int _pad[2];
};

// Pipeline state key: encodes color/attr write masks, blending, and pass variant.
struct PipelineKey {
    u8 passKind;   // 0 = main Z, 1 = main W, 2 = dof alpha Z, 3 = dof alpha W
    u8 blendMode;  // 0 = off, 1 = alpha (src_alpha, 1-src_alpha, max), 2 = opaque replace (1,0,max)
    u8 colorMask;  // 0 = none, 0xF = RGBA
    u8 attrMask;   // bitmask of AttrBufferTex channels (R=1,G=2,B=4,A=8)
    u8 attrBlend;  // 0 = off, 1 = alpha blend on attachment 1
    u8 pad[3];

    bool operator==(const PipelineKey& o) const {
        return std::memcmp(this, &o, sizeof(*this)) == 0;
    }
};

struct PipelineKeyHash {
    size_t operator()(const PipelineKey& k) const {
        u64 v = 0;
        std::memcpy(&v, &k, sizeof(k));
        return std::hash<u64>{}(v);
    }
};

struct DepthStencilKey {
    u8 depthFunc;     // MTLCompareFunction
    u8 depthWrite;    // 0/1
    u8 stencilFunc;   // MTLCompareFunction
    u8 stencilSfail;  // MTLStencilOperation
    u8 stencilDfail;  // MTLStencilOperation
    u8 stencilDpass;  // MTLStencilOperation
    u8 stencilReadMask;
    u8 stencilWriteMask;

    bool operator==(const DepthStencilKey& o) const {
        return std::memcmp(this, &o, sizeof(*this)) == 0;
    }
};

struct DepthStencilKeyHash {
    size_t operator()(const DepthStencilKey& k) const {
        u64 v = 0;
        std::memcpy(&v, &k, sizeof(k));
        return std::hash<u64>{}(v);
    }
};

bool light_texture_trampoline(void* r, u32 param, u32 pal, unsigned* tex, u32* layer) {
    return static_cast<MetalRenderer3D*>(r)->LookupTexture(param, pal, tex, layer);
}

MTLColorWriteMask to_mtl_mask(u8 m) {
    MTLColorWriteMask r = MTLColorWriteMaskNone;
    if (m & 1) r |= MTLColorWriteMaskRed;
    if (m & 2) r |= MTLColorWriteMaskGreen;
    if (m & 4) r |= MTLColorWriteMaskBlue;
    if (m & 8) r |= MTLColorWriteMaskAlpha;
    return r;
}

}  // namespace

struct MetalRenderer3D::Impl {
    id<MTLLibrary> lib = nil;
    id<MTLFunction> fnFullscreenVS = nil;
    id<MTLFunction> fnClearBitmapFS = nil;
    id<MTLFunction> fnRenderVS = nil;
    id<MTLFunction> fnRenderFSZ = nil;
    id<MTLFunction> fnRenderFSW = nil;
    id<MTLFunction> fnDofAlphaFSZ = nil;
    id<MTLFunction> fnDofAlphaFSW = nil;
    id<MTLFunction> fnFinalEdgeFS = nil;
    id<MTLFunction> fnFinalFogFS = nil;

    id<MTLRenderPipelineState> psoClearBitmap = nil;
    id<MTLRenderPipelineState> psoClearStencil = nil;
    id<MTLRenderPipelineState> psoEdge = nil;
    id<MTLRenderPipelineState> psoFogAlphaOnly = nil;
    id<MTLRenderPipelineState> psoFogRGB = nil;
    id<MTLDepthStencilState> dssClearBitmap = nil;
    id<MTLDepthStencilState> dssClearStencilBit7 = nil;
    id<MTLDepthStencilState> dssFinal = nil;

    id<MTLSamplerState> wrapSamplers[18] = {};
    id<MTLTexture> clearBitmapTex[2] = {nil, nil};
    id<MTLTexture> dummyTexArray = nil;

    std::unordered_map<PipelineKey, id<MTLRenderPipelineState>, PipelineKeyHash> psoCache;
    std::unordered_map<DepthStencilKey, id<MTLDepthStencilState>, DepthStencilKeyHash> dssCache;

    id<MTLRenderPipelineState> getPipeline(const PipelineKey& k) {
        auto it = psoCache.find(k);
        if (it != psoCache.end()) return it->second;

        MTLRenderPipelineDescriptor* desc = [[MTLRenderPipelineDescriptor alloc] init];
        desc.vertexFunction = fnRenderVS;
        switch (k.passKind) {
            case 0: desc.fragmentFunction = fnRenderFSZ; break;
            case 1: desc.fragmentFunction = fnRenderFSW; break;
            case 2: desc.fragmentFunction = fnDofAlphaFSZ; break;
            default: desc.fragmentFunction = fnDofAlphaFSW; break;
        }

        const bool isDof = k.passKind >= 2;
        MTLRenderPipelineColorAttachmentDescriptor* c0 = desc.colorAttachments[0];
        c0.pixelFormat = isDof ? MTLPixelFormatRGBA8Unorm : MTLPixelFormatBGRA8Unorm;
        c0.writeMask = to_mtl_mask(k.colorMask);
        if (k.blendMode == 1) {
            c0.blendingEnabled = YES;
            c0.rgbBlendOperation = MTLBlendOperationAdd;
            c0.alphaBlendOperation = MTLBlendOperationMax;
            c0.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            c0.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            c0.sourceAlphaBlendFactor = MTLBlendFactorOne;
            c0.destinationAlphaBlendFactor = MTLBlendFactorOne;
        } else {
            c0.blendingEnabled = NO;
        }

        if (!isDof) {
            MTLRenderPipelineColorAttachmentDescriptor* c1 = desc.colorAttachments[1];
            c1.pixelFormat = MTLPixelFormatRGBA8Unorm;
            c1.writeMask = to_mtl_mask(k.attrMask);
            if (k.blendMode == 1 && k.attrBlend) {
                c1.blendingEnabled = YES;
                c1.rgbBlendOperation = MTLBlendOperationAdd;
                c1.alphaBlendOperation = MTLBlendOperationMax;
                c1.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                c1.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                c1.sourceAlphaBlendFactor = MTLBlendFactorOne;
                c1.destinationAlphaBlendFactor = MTLBlendFactorOne;
            } else {
                c1.blendingEnabled = NO;
            }
        }
        desc.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
        desc.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;

        NSError* err = nil;
        id<MTLRenderPipelineState> pso = [ntr::mtl::device() newRenderPipelineStateWithDescriptor:desc error:&err];
        if (!pso) {
            std::fprintf(stderr, "metal 3d: pipeline error: %s\n", err ? err.localizedDescription.UTF8String : "?");
        }
        psoCache.emplace(k, pso);
        return pso;
    }

    id<MTLDepthStencilState> getDepthStencil(const DepthStencilKey& k) {
        auto it = dssCache.find(k);
        if (it != dssCache.end()) return it->second;

        MTLDepthStencilDescriptor* desc = [[MTLDepthStencilDescriptor alloc] init];
        desc.depthCompareFunction = static_cast<MTLCompareFunction>(k.depthFunc);
        desc.depthWriteEnabled = k.depthWrite != 0;

        MTLStencilDescriptor* st = [[MTLStencilDescriptor alloc] init];
        st.stencilCompareFunction = static_cast<MTLCompareFunction>(k.stencilFunc);
        st.stencilFailureOperation = static_cast<MTLStencilOperation>(k.stencilSfail);
        st.depthFailureOperation = static_cast<MTLStencilOperation>(k.stencilDfail);
        st.depthStencilPassOperation = static_cast<MTLStencilOperation>(k.stencilDpass);
        st.readMask = k.stencilReadMask;
        st.writeMask = k.stencilWriteMask;
        desc.frontFaceStencil = st;
        desc.backFaceStencil = st;

        id<MTLDepthStencilState> dss = [ntr::mtl::device() newDepthStencilStateWithDescriptor:desc];
        dssCache.emplace(k, dss);
        return dss;
    }

    id<MTLSamplerState> samplerFor(u32 texRepeat) const {
        const bool linear = (texRepeat & 0x10) != 0;
        const int si = (texRepeat & 1) ? ((texRepeat & 4) ? 2 : 1) : 0;
        const int ti = (texRepeat & 2) ? ((texRepeat & 8) ? 2 : 1) : 0;
        return wrapSamplers[(linear ? 9 : 0) + si * 3 + ti];
    }
};

MetalRenderer3D::MetalRenderer3D(melonDS::GPU3D& gpu3D, MetalRenderer& parent) noexcept
    : Renderer3D(gpu3D), M(std::make_unique<Impl>()), Parent(parent), Texcache(gpu3D.GPU, TexcacheMetalLoader()) {
    ClearBitmap[0] = new u32[256 * 256];
    ClearBitmap[1] = new u32[256 * 256];
}

MetalRenderer3D::~MetalRenderer3D() {
    Texcache.Reset();
    ReleaseRenderTargets();
    if (DofDepthHandle) ntr::mtl::release_texture(DofDepthHandle);
    if (DofAlphaHandle) ntr::mtl::release_texture(DofAlphaHandle);
    DofDepthHandle = DofAlphaHandle = 0;
    delete[] ClearBitmap[0];
    delete[] ClearBitmap[1];
    if (FfccLightRenderer == this) {
        FfccLightRenderer = nullptr;
        FfccLightAttrTex = 0;
        FfccLightTexture = nullptr;
    }
}

bool MetalRenderer3D::Init() {
    id<MTLDevice> dev = ntr::mtl::device();
    if (!dev) return false;

    std::string err;
    M->lib = ntr::mtl::compile_library(mtl3d::k3DShadersMSL, "melonDS_3D", err);
    if (!M->lib) {
        std::fprintf(stderr, "metal 3d: shader compile failed: %s\n", err.c_str());
        return false;
    }

    M->fnFullscreenVS = [M->lib newFunctionWithName:@"fullscreen_vs"];
    M->fnClearBitmapFS = [M->lib newFunctionWithName:@"clear_bitmap_fs"];
    M->fnRenderVS = [M->lib newFunctionWithName:@"render_vs"];
    M->fnRenderFSZ = [M->lib newFunctionWithName:@"render_fs_z"];
    M->fnRenderFSW = [M->lib newFunctionWithName:@"render_fs_w"];
    M->fnDofAlphaFSZ = [M->lib newFunctionWithName:@"dof_alpha_fs_z"];
    M->fnDofAlphaFSW = [M->lib newFunctionWithName:@"dof_alpha_fs_w"];
    M->fnFinalEdgeFS = [M->lib newFunctionWithName:@"final_edge_fs"];
    M->fnFinalFogFS = [M->lib newFunctionWithName:@"final_fog_fs"];

    if (!M->fnFullscreenVS || !M->fnClearBitmapFS || !M->fnRenderVS ||
        !M->fnRenderFSZ || !M->fnRenderFSW || !M->fnFinalEdgeFS || !M->fnFinalFogFS) {
        std::fprintf(stderr, "metal 3d: missing shader entry point\n");
        return false;
    }

    NSError* nsErr = nil;
    {
        MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = M->fnFullscreenVS;
        d.fragmentFunction = M->fnClearBitmapFS;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.colorAttachments[1].pixelFormat = MTLPixelFormatRGBA8Unorm;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
        d.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
        M->psoClearBitmap = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        if (!M->psoClearBitmap) return false;
    }
    {
        MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = M->fnFullscreenVS;
        d.fragmentFunction = nil;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
        d.colorAttachments[1].pixelFormat = MTLPixelFormatRGBA8Unorm;
        d.colorAttachments[1].writeMask = MTLColorWriteMaskNone;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
        d.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
        M->psoClearStencil = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        if (!M->psoClearStencil) return false;
    }
    {
        MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = M->fnFullscreenVS;
        d.fragmentFunction = M->fnFinalEdgeFS;
        MTLRenderPipelineColorAttachmentDescriptor* c0 = d.colorAttachments[0];
        c0.pixelFormat = MTLPixelFormatBGRA8Unorm;
        c0.blendingEnabled = YES;
        c0.rgbBlendOperation = MTLBlendOperationAdd;
        c0.alphaBlendOperation = MTLBlendOperationAdd;
        c0.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        c0.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        c0.sourceAlphaBlendFactor = MTLBlendFactorZero;
        c0.destinationAlphaBlendFactor = MTLBlendFactorOne;
        M->psoEdge = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        if (!M->psoEdge) return false;
    }
    {
        MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = M->fnFullscreenVS;
        d.fragmentFunction = M->fnFinalFogFS;
        MTLRenderPipelineColorAttachmentDescriptor* c0 = d.colorAttachments[0];
        c0.pixelFormat = MTLPixelFormatBGRA8Unorm;
        c0.blendingEnabled = YES;
        c0.rgbBlendOperation = MTLBlendOperationAdd;
        c0.alphaBlendOperation = MTLBlendOperationAdd;
        c0.sourceRGBBlendFactor = MTLBlendFactorBlendColor;
        c0.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        c0.sourceAlphaBlendFactor = MTLBlendFactorBlendAlpha;
        c0.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        M->psoFogRGB = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];

        c0.sourceRGBBlendFactor = MTLBlendFactorZero;
        c0.destinationRGBBlendFactor = MTLBlendFactorOne;
        M->psoFogAlphaOnly = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        if (!M->psoFogRGB || !M->psoFogAlphaOnly) return false;
    }

    M->dssClearBitmap = M->getDepthStencil({
        static_cast<u8>(MTLCompareFunctionAlways), 1,
        static_cast<u8>(MTLCompareFunctionAlways),
        static_cast<u8>(MTLStencilOperationReplace),
        static_cast<u8>(MTLStencilOperationReplace),
        static_cast<u8>(MTLStencilOperationReplace),
        0xFF, 0xFF
    });
    M->dssFinal = M->getDepthStencil({
        static_cast<u8>(MTLCompareFunctionAlways), 0,
        static_cast<u8>(MTLCompareFunctionAlways),
        static_cast<u8>(MTLStencilOperationKeep),
        static_cast<u8>(MTLStencilOperationKeep),
        static_cast<u8>(MTLStencilOperationKeep),
        0, 0
    });
    M->dssClearStencilBit7 = M->getDepthStencil({
        static_cast<u8>(MTLCompareFunctionAlways), 0,
        static_cast<u8>(MTLCompareFunctionAlways),
        static_cast<u8>(MTLStencilOperationZero),
        static_cast<u8>(MTLStencilOperationZero),
        static_cast<u8>(MTLStencilOperationZero),
        0x80, 0x80
    });

    const MTLSamplerAddressMode modes[3] = {
        MTLSamplerAddressModeClampToEdge,
        MTLSamplerAddressModeRepeat,
        MTLSamplerAddressModeMirrorRepeat
    };
    for (int k = 0; k < 18; k++) {
        MTLSamplerDescriptor* sd = [[MTLSamplerDescriptor alloc] init];
        sd.sAddressMode = modes[(k % 9) / 3];
        sd.tAddressMode = modes[k % 3];
        sd.minFilter = k < 9 ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear;
        sd.magFilter = k < 9 ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear;
        sd.normalizedCoordinates = YES;
        M->wrapSamplers[k] = [dev newSamplerStateWithDescriptor:sd];
    }

    M->clearBitmapTex[0] = ntr::mtl::make_upload_texture_2d(256, 256, MTLPixelFormatRGBA8Uint);
    M->clearBitmapTex[1] = ntr::mtl::make_upload_texture_2d(256, 256, MTLPixelFormatR32Uint);
    M->dummyTexArray = ntr::mtl::make_upload_texture_array(1, 1, 1, MTLPixelFormatRGBA8Unorm);

    std::memset(&ShaderConfig, 0, sizeof(ShaderConfig));
    return M->dummyTexArray != nil;
}

void MetalRenderer3D::Reset() {
    Texcache.Reset();
    ClearBitmapDirty = 0x3;
}

void MetalRenderer3D::ReleaseRenderTargets() {
    if (ColorBufferHandle) ntr::mtl::release_texture(ColorBufferHandle);
    if (DepthBufferHandle) ntr::mtl::release_texture(DepthBufferHandle);
    if (AttrBufferHandle) ntr::mtl::release_texture(AttrBufferHandle);
    ColorBufferHandle = DepthBufferHandle = AttrBufferHandle = 0;
}

void MetalRenderer3D::EnsureRenderTargets() {
    if (ScreenW <= 0 || ScreenH <= 0) return;
    id<MTLTexture> color = ntr::mtl::make_texture_2d(
        ScreenW, ScreenH, MTLPixelFormatBGRA8Unorm,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
        MTLStorageModePrivate);
    id<MTLTexture> depth = ntr::mtl::make_texture_2d(
        ScreenW, ScreenH, MTLPixelFormatDepth32Float_Stencil8,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
        MTLStorageModePrivate);
    id<MTLTexture> attr = ntr::mtl::make_texture_2d(
        ScreenW, ScreenH, MTLPixelFormatRGBA8Unorm,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
        MTLStorageModePrivate);

    if (!ColorBufferHandle) ColorBufferHandle = ntr::mtl::register_texture(color);
    else ntr::mtl::replace_texture(ColorBufferHandle, color);

    if (!DepthBufferHandle) DepthBufferHandle = ntr::mtl::register_texture(depth);
    else ntr::mtl::replace_texture(DepthBufferHandle, depth);

    if (!AttrBufferHandle) AttrBufferHandle = ntr::mtl::register_texture(attr);
    else ntr::mtl::replace_texture(AttrBufferHandle, attr);

    Parent.SetOutputTex3DHandle(ColorOverrideHandle ? ColorOverrideHandle : ColorBufferHandle);
}

void MetalRenderer3D::EnsureDofTargets() {
    if (DofW == ScreenW && DofH == ScreenH && DofDepthHandle && DofAlphaHandle) return;
    id<MTLTexture> d = ntr::mtl::make_texture_2d(
        ScreenW, ScreenH, MTLPixelFormatDepth32Float_Stencil8,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
        MTLStorageModePrivate);
    id<MTLTexture> a = ntr::mtl::make_texture_2d(
        ScreenW, ScreenH, MTLPixelFormatRGBA8Unorm,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
        MTLStorageModePrivate);

    if (!DofDepthHandle) DofDepthHandle = ntr::mtl::register_texture(d);
    else ntr::mtl::replace_texture(DofDepthHandle, d);

    if (!DofAlphaHandle) DofAlphaHandle = ntr::mtl::register_texture(a);
    else ntr::mtl::replace_texture(DofAlphaHandle, a);

    DofW = ScreenW;
    DofH = ScreenH;
}

void MetalRenderer3D::SetRenderSettings(int scale, bool betterpolygons) noexcept {
    const int wantedW = (256 + 2 * FfccWideExtra) * scale;
    if (betterpolygons == BetterPolygons && scale == ScaleFactor && ScreenW == wantedW)
        return;

    ScaleFactor = scale;
    BetterPolygons = betterpolygons;
    ScreenW = wantedW;
    ScreenH = 192 * scale;
    FfccComputeOutputWidth = 0;

    EnsureRenderTargets();
}

bool MetalRenderer3D::LookupTexture(u32 texparam, u32 texpal, unsigned* texture, u32* layer) {
    unsigned id = 0;
    u32* last = nullptr;
    Texcache.GetTexture(texparam, texpal, id, *layer, last);
    *texture = id;
    return id != 0;
}

void MetalRenderer3D::SetupPolygon(RendererPolygon* rp, Polygon* polygon) const {
    rp->PolyData = polygon;
    rp->RenderKey = (polygon->Attr >> 14) & 0x1;
    if (!polygon->IsShadowMask) {
        if (polygon->Translucent) {
            rp->RenderKey |= polygon->IsShadow ? 0x20000 : 0x10000;
            rp->RenderKey |= (polygon->Attr >> 10) & 0x2;
            rp->RenderKey |= (polygon->Attr >> 13) & 0x4;
            rp->RenderKey |= (polygon->Attr & 0x3F000000) >> 16;
            if ((polygon->Attr & 0x001F0000) == 0x001F0000)
                rp->RenderKey |= 0x4000;
        } else {
            if ((polygon->Attr & 0x001F0000) == 0)
                rp->RenderKey |= 0x2;
            rp->RenderKey |= (polygon->Attr & 0x3F000000) >> 16;
        }
    } else {
        rp->RenderKey |= 0x30000;
    }

    u32 textype = (polygon->TexParam >> 26) & 0x7;
    u32 texattr = (polygon->TexParam >> 16) & 0x3FF;
    if (TexEnable && textype != 0)
        rp->RenderKey |= (0x80000 | (texattr << 20));
}

u32* MetalRenderer3D::SetupVertex(const Polygon* poly, int vid, const Vertex* vtx, u32 vtxattr, u32 texlayer, u32* vptr) const {
    u32 z = poly->FinalZ[vid];
    u32 w = poly->FinalW[vid];
    u32 alpha = (poly->Attr >> 16) & 0x1F;

    u32 zshift = 0;
    while (z > 0xFFFF) { z >>= 1; zshift++; }

    u32 x, y;
    if (ScaleFactor > 1) {
        x = (vtx->HiresPosition[0] * ScaleFactor) >> 4;
        y = (vtx->HiresPosition[1] * ScaleFactor) >> 4;
    } else {
        x = vtx->FinalPosition[0];
        y = vtx->FinalPosition[1];
    }

    *vptr++ = x | (y << 16);
    *vptr++ = z | (w << 16);
    *vptr++ = (vtx->FinalColor[0] >> 1) |
              ((vtx->FinalColor[1] >> 1) << 8) |
              ((vtx->FinalColor[2] >> 1) << 16) |
              (alpha << 24);
    *vptr++ = (u16)vtx->TexCoords[0] | ((u16)vtx->TexCoords[1] << 16);
    *vptr++ = vtxattr | (zshift << 16);
    *vptr++ = texlayer;
    *vptr++ = TextureWidth(poly->TexParam) | (TextureHeight(poly->TexParam) << 16);
    return vptr;
}

void MetalRenderer3D::BuildPolygons(RendererPolygon* polygons, int npolys, int captureinfo[16]) {
    u32* vptr = &VertexBuffer[0];
    u32 vidx = 0;
    u32 iidx = 0;
    u32 eidx = kEdgeIndicesOffset;

    u32 curtexparam = 0;
    u32 curtexpal = 0;
    unsigned curtexid = 0;
    u32 curtexlayer = (u32)-1;
    u32 ffccseams = 0;

    for (int i = 0; i < npolys; i++) {
        RendererPolygon* rp = &polygons[i];
        Polygon* poly = rp->PolyData;

        rp->IndicesOffset = iidx;
        rp->NumIndices = 0;

        u32 vidx_first = vidx;
        u32 polyattr = poly->Attr;
        u32 texparam = poly->TexParam & ~0xC00F0000;
        u32 texpal = poly->TexPalette;
        u32 alpha = (polyattr >> 16) & 0x1F;

        u32 vtxattr = polyattr & 0x1F00C8F0;
        if (poly->FacingView) vtxattr |= (1 << 8);
        if (poly->WBuffer)    vtxattr |= (1 << 9);

        if ((texparam != curtexparam) || (texpal != curtexpal)) {
            u32 textype = (texparam >> 26) & 0x7;
            if (TexEnable && (textype != 0)) {
                u32 texaddr = texparam & 0xFFFF;
                u32 texwidth = TextureWidth(texparam);
                u32 texheight = TextureHeight(texparam);
                int capblock = -1;
                if ((textype == 7) && ((texwidth == 128) || (texwidth == 256))) {
                    u32 startaddr = texaddr << 3;
                    u32 endaddr = startaddr + (texheight * texwidth * 2);
                    startaddr >>= 15;
                    endaddr = (endaddr + 0x7FFF) >> 15;
                    for (u32 b = startaddr; b < endaddr && b < 16; b++) {
                        int blk = captureinfo[b];
                        if (blk != -1) capblock = blk;
                    }
                }

                if (capblock != -1) {
                    ffccseams = 0;
                    if (texwidth == 128) {
                        curtexid = (unsigned)-1;
                        curtexlayer = capblock | (((texaddr >> 5) & 0x7F) << 20);
                    } else {
                        curtexid = (unsigned)-2;
                        curtexlayer = (capblock >> 2) | (((texaddr >> 6) & 0xFF) << 20);
                    }
                } else {
                    u32* halp = nullptr;
                    u8 ffccsmooth = 0;
                    Texcache.GetTexture(texparam, texpal, curtexid, curtexlayer, halp, &ffccsmooth);
                    ffccseams = (ffccsmooth & 1) ? (ffccsmooth >> 1) : 0;
                    curtexlayer |= 0xFFFF0000u | ((ffccsmooth & 1) ? 0x4000u : 0u);
                }
            } else {
                curtexid = 0;
                curtexlayer = (u32)-1;
                ffccseams = 0;
            }
            curtexparam = texparam;
            curtexpal = texpal;
        }

        rp->TexID = curtexid;
        rp->TexRepeat = (poly->TexParam >> 16) & 0xF;
        if ((curtexlayer >> 14) == 0x3FFFD) rp->TexRepeat |= 0x10;

        if (poly->Type == 1) {
            rp->IsLines = true;
            s32 lastx = 0, lasty = 0;
            int nout = 0;
            for (u32 j = 0; j < poly->NumVertices; j++) {
                Vertex* vtx = poly->Vertices[j];
                if (j > 0 && lastx == vtx->FinalPosition[0] && lasty == vtx->FinalPosition[1]) continue;
                lastx = vtx->FinalPosition[0];
                lasty = vtx->FinalPosition[1];
                vptr = SetupVertex(poly, j, vtx, vtxattr, curtexlayer, vptr);
                IndexBuffer[iidx++] = static_cast<u16>(vidx++);
                rp->NumIndices++;
                if (++nout >= 2) break;
            }
        } else if (poly->NumVertices == 3) {
            rp->IsLines = false;
            for (int j = 0; j < 3; j++) {
                vptr = SetupVertex(poly, j, poly->Vertices[j], vtxattr, curtexlayer, vptr);
                vidx++;
            }
            IndexBuffer[iidx++] = static_cast<u16>(vidx_first);
            IndexBuffer[iidx++] = static_cast<u16>(vidx - 2);
            IndexBuffer[iidx++] = static_cast<u16>(vidx - 1);
            rp->NumIndices += 3;
        } else {
            rp->IsLines = false;
            if (!BetterPolygons) {
                for (u32 j = 0; j < poly->NumVertices; j++) {
                    vptr = SetupVertex(poly, j, poly->Vertices[j], vtxattr, curtexlayer, vptr);
                    if (j >= 2) {
                        IndexBuffer[iidx++] = static_cast<u16>(vidx_first);
                        IndexBuffer[iidx++] = static_cast<u16>(vidx - 1);
                        IndexBuffer[iidx++] = static_cast<u16>(vidx);
                        rp->NumIndices += 3;
                    }
                    vidx++;
                }
            } else {
                u32 cX = 0, cY = 0;
                float cZ = 0, cW = 0, cR = 0, cG = 0, cB = 0, cS = 0, cT = 0;
                for (u32 j = 0; j < poly->NumVertices; j++) {
                    Vertex* vtx = poly->Vertices[j];
                    cX += vtx->HiresPosition[0];
                    cY += vtx->HiresPosition[1];
                    float fw = (float)poly->FinalW[j] * poly->NumVertices;
                    cW += 1.0f / fw;
                    cZ += poly->WBuffer ? (poly->FinalZ[j] / fw) : poly->FinalZ[j];
                    cR += (vtx->FinalColor[0] >> 1) / fw;
                    cG += (vtx->FinalColor[1] >> 1) / fw;
                    cB += (vtx->FinalColor[2] >> 1) / fw;
                    cS += vtx->TexCoords[0] / fw;
                    cT += vtx->TexCoords[1] / fw;
                }
                cX /= poly->NumVertices;
                cY /= poly->NumVertices;
                cW = 1.0f / cW;
                cZ = poly->WBuffer ? (cZ * cW) : (cZ / poly->NumVertices);
                cR *= cW; cG *= cW; cB *= cW;
                cS *= cW; cT *= cW;
                cX = (cX * ScaleFactor) >> 4;
                cY = (cY * ScaleFactor) >> 4;

                u32 w = (u32)cW;
                u32 z = (u32)cZ;
                u32 zshift = 0;
                while (z > 0xFFFF) { z >>= 1; zshift++; }

                *vptr++ = cX | (cY << 16);
                *vptr++ = z | (w << 16);
                *vptr++ = (u32)cR | ((u32)cG << 8) | ((u32)cB << 16) | (alpha << 24);
                *vptr++ = (u16)(s16)cS | ((u16)(s16)cT << 16);
                *vptr++ = vtxattr | (zshift << 16);
                *vptr++ = curtexlayer;
                *vptr++ = TextureWidth(texparam) | (TextureHeight(texparam) << 16);
                vidx++;

                for (u32 j = 0; j < poly->NumVertices; j++) {
                    vptr = SetupVertex(poly, j, poly->Vertices[j], vtxattr, curtexlayer, vptr);
                    if (j >= 1) {
                        IndexBuffer[iidx++] = static_cast<u16>(vidx_first);
                        IndexBuffer[iidx++] = static_cast<u16>(vidx - 1);
                        IndexBuffer[iidx++] = static_cast<u16>(vidx);
                        rp->NumIndices += 3;
                    }
                    vidx++;
                }
                IndexBuffer[iidx++] = static_cast<u16>(vidx_first);
                IndexBuffer[iidx++] = static_cast<u16>(vidx - 1);
                IndexBuffer[iidx++] = static_cast<u16>(vidx_first + 1);
                rp->NumIndices += 3;
            }
        }

        if (ffccseams && (curtexlayer >> 16) == 0xFFFF && curtexlayer != (u32)-1) {
            u32* const ffccv = &VertexBuffer[0] + vidx_first * 7;
            for (int axis = 0; axis < 2; axis++) {
                if (!(ffccseams & (1 << axis)) || !(rp->TexRepeat & (1 << axis)) || (rp->TexRepeat & (4 << axis))) continue;
                const int size = (axis ? TextureHeight(texparam) : TextureWidth(texparam)) * 16;
                int lo = 0x7FFFFFFF, hi = -0x7FFFFFFF;
                for (u32 v = 0; v < vidx - vidx_first; v++) {
                    const int c = (s16)(ffccv[v * 7 + 3] >> (axis * 16));
                    lo = std::min(lo, c);
                    hi = std::max(hi, c);
                }
                const int copy = (lo + hi) >= 0 ? (lo + hi) / 2 / size : -((-(lo + hi) / 2 + size - 1) / size);
                if (lo < copy * size - 8 || hi > (copy + 1) * size + 8) continue;
                for (u32 v = 0; v < vidx - vidx_first; v++) {
                    u32& c = ffccv[v * 7 + 3];
                    const u32 moved = (u16)((s16)(c >> (axis * 16)) - copy * size);
                    c = axis ? (c & 0xFFFF) | (moved << 16) : (c & 0xFFFF0000) | moved;
                    ffccv[v * 7 + 5] |= axis ? 0x1000u : 0x2000u;
                }
            }
        }

        rp->EdgeIndicesOffset = eidx;
        rp->NumEdgeIndices = 0;
        u32 vidx_cur = vidx_first;
        for (u32 j = 1; j < poly->NumVertices; j++) {
            IndexBuffer[eidx++] = static_cast<u16>(vidx_cur);
            IndexBuffer[eidx++] = static_cast<u16>(vidx_cur + 1);
            vidx_cur++;
            rp->NumEdgeIndices += 2;
        }
        IndexBuffer[eidx++] = static_cast<u16>(vidx_cur);
        IndexBuffer[eidx++] = static_cast<u16>(vidx_first);
        rp->NumEdgeIndices += 2;
    }

    NumVertices = vidx;
    NumIndices = iidx;
    NumEdgeIndices = eidx - kEdgeIndicesOffset;
}

void MetalRenderer3D::RenderFrame() {
    if (FfccSeamSkip3D) return;
    if (FfccMaySkip3D && !FfccShown3D && (FfccOwed3D || !GPU3D.RenderFrameIdentical)) {
        FfccOwed3D = true;
        return;
    }
    if (FfccOwed3D && !FfccShown3D) {
        GPU3D.RenderFrameIdentical = false;
        FfccOwed3D = false;
    }

    u8 clrBitmapDirty = 0;
    if (!Texcache.Update(clrBitmapDirty) && GPU3D.RenderFrameIdentical) {
        return;
    }

    const unsigned activeColorHandle = ColorOverrideHandle ? ColorOverrideHandle : ColorBufferHandle;
    id<MTLTexture> colorTex = ntr::mtl::lookup_texture(activeColorHandle);
    id<MTLTexture> depthTex = ntr::mtl::lookup_texture(DepthBufferHandle);
    id<MTLTexture> attrTex = ntr::mtl::lookup_texture(AttrBufferHandle);
    if (!colorTex || !depthTex || !attrTex) return;

    int captureinfo[16];
    GPU.GetCaptureInfo_Texture(captureinfo);

    ClearBitmapDirty |= clrBitmapDirty;
    const bool useClearBitmap = (GPU3D.RenderDispCnt & (1 << 14)) != 0;
    if (useClearBitmap) {
        if (ClearBitmapDirty & (1 << 0)) {
            u16* vram = (u16*)&GPU.VRAMFlat_Texture[0x40000];
            for (int i = 0; i < 256 * 256; i++) {
                u16 color = vram[i];
                u32 r = (color << 1) & 0x3E; if (r) r++;
                u32 g = (color >> 4) & 0x3E; if (g) g++;
                u32 b = (color >> 9) & 0x3E; if (b) b++;
                u32 a = (color & 0x8000) ? 31 : 0;
                ClearBitmap[0][i] = r | (g << 8) | (b << 16) | (a << 24);
            }
            ntr::mtl::upload_texture_2d(M->clearBitmapTex[0], 0, 0, 256, 256, ClearBitmap[0], 256 * 4);
        }
        if (ClearBitmapDirty & (1 << 1)) {
            u16* vram = (u16*)&GPU.VRAMFlat_Texture[0x60000];
            for (int i = 0; i < 256 * 256; i++) {
                u16 val = vram[i];
                u32 depth = ((val & 0x7FFF) * 0x200) + 0x1FF;
                u32 fog = (val & 0x8000) << 9;
                ClearBitmap[1][i] = depth | fog;
            }
            ntr::mtl::upload_texture_2d(M->clearBitmapTex[1], 0, 0, 256, 256, ClearBitmap[1], 256 * 4);
        }
        ClearBitmapDirty = 0;
    }

    TexEnable = (GPU3D.RenderDispCnt & (1 << 0)) != 0;

    // Update uniform config buffer.
    ShaderConfig.uScreenSize[0] = static_cast<float>(ScreenW);
    ShaderConfig.uScreenSize[1] = static_cast<float>(ScreenH);
    ShaderConfig.uDispCnt = GPU3D.RenderDispCnt;
    for (int i = 0; i < 32; i++) {
        u16 c = GPU3D.RenderToonTable[i];
        ShaderConfig.uToonColors[i][0] = float(c & 0x1F) / 31.0f;
        ShaderConfig.uToonColors[i][1] = float((c >> 5) & 0x1F) / 31.0f;
        ShaderConfig.uToonColors[i][2] = float((c >> 10) & 0x1F) / 31.0f;
    }
    for (int i = 0; i < 8; i++) {
        u16 c = GPU3D.RenderEdgeTable[i];
        ShaderConfig.uEdgeColors[i][0] = float(c & 0x1F) / 31.0f;
        ShaderConfig.uEdgeColors[i][1] = float((c >> 5) & 0x1F) / 31.0f;
        ShaderConfig.uEdgeColors[i][2] = float((c >> 10) & 0x1F) / 31.0f;
    }
    {
        u32 c = GPU3D.RenderFogColor;
        ShaderConfig.uFogColor[0] = float(c & 0x1F) / 31.0f;
        ShaderConfig.uFogColor[1] = float((c >> 5) & 0x1F) / 31.0f;
        ShaderConfig.uFogColor[2] = float((c >> 10) & 0x1F) / 31.0f;
        ShaderConfig.uFogColor[3] = float((c >> 16) & 0x1F) / 31.0f;
    }
    for (int i = 0; i < 34; i++) {
        ShaderConfig.uFogDensity[i][0] = float(GPU3D.RenderFogDensityTable[i]) / 127.0f;
    }
    ShaderConfig.uFogOffset = GPU3D.RenderFogOffset;
    ShaderConfig.uFogShift = GPU3D.RenderFogShift;
    const ntr::mtl::TransientSlice cfgSlice = ntr::mtl::alloc_transient(&ShaderConfig, sizeof(ShaderConfig));

    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = colorTex;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[1].texture = attrTex;
    rp.colorAttachments[1].storeAction = MTLStoreActionStore;
    rp.depthAttachment.texture = depthTex;
    rp.depthAttachment.storeAction = MTLStoreActionStore;
    rp.stencilAttachment.texture = depthTex;
    rp.stencilAttachment.storeAction = MTLStoreActionStore;

    if (useClearBitmap) {
        rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rp.colorAttachments[1].loadAction = MTLLoadActionDontCare;
        rp.depthAttachment.loadAction = MTLLoadActionDontCare;
        rp.stencilAttachment.loadAction = MTLLoadActionDontCare;
    } else {
        u32 r = GPU3D.RenderClearAttr1 & 0x1F;
        u32 g = (GPU3D.RenderClearAttr1 >> 5) & 0x1F;
        u32 b = (GPU3D.RenderClearAttr1 >> 10) & 0x1F;
        u32 fog = (GPU3D.RenderClearAttr1 >> 15) & 0x1;
        u32 a = (GPU3D.RenderClearAttr1 >> 16) & 0x1F;
        u32 polyid = (GPU3D.RenderClearAttr1 >> 24) & 0x3F;
        u32 z = ((GPU3D.RenderClearAttr2 & 0x7FFF) * 0x200) + 0x1FF;

        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(r / 31.0, g / 31.0, b / 31.0, a / 31.0);
        rp.colorAttachments[1].loadAction = MTLLoadActionClear;
        rp.colorAttachments[1].clearColor = MTLClearColorMake(polyid / 63.0, 0.0, double(fog), 0.0);
        rp.depthAttachment.loadAction = MTLLoadActionClear;
        rp.depthAttachment.clearDepth = double(z) / 16777216.0;
        rp.stencilAttachment.loadAction = MTLLoadActionClear;
        rp.stencilAttachment.clearStencil = 0xFF;
    }

    // Build polygons before encoding draws so we can reuse the same encoder.
    NumFinalPolys = 0;
    NumOpaqueFinalPolys = -1;
    ntr::mtl::TransientSlice vtxSlice{};
    ntr::mtl::TransientSlice idxSlice{};
    if (GPU3D.RenderNumPolygons) {
        int npolys = 0;
        int firsttrans = -1;
        for (u32 i = 0; i < GPU3D.RenderNumPolygons; i++) {
            if (GPU3D.RenderPolygonRAM[i]->Degenerate) continue;
            SetupPolygon(&PolygonList[npolys], GPU3D.RenderPolygonRAM[i]);
            if (firsttrans < 0 && GPU3D.RenderPolygonRAM[i]->Translucent)
                firsttrans = npolys;
            npolys++;
        }
        NumFinalPolys = npolys;
        NumOpaqueFinalPolys = firsttrans;
        BuildPolygons(PolygonList, npolys, captureinfo);
        if (NumVertices) vtxSlice = ntr::mtl::alloc_transient(VertexBuffer, NumVertices * 7 * 4);
        if (NumIndices) idxSlice = ntr::mtl::alloc_transient(IndexBuffer, NumIndices * 2);
    }

    id<MTLTexture> cap128 = ntr::mtl::lookup_texture(Parent.CaptureOutput128Handle());
    id<MTLTexture> cap256 = ntr::mtl::lookup_texture(Parent.CaptureOutput256Handle());
    if (!cap128) cap128 = M->dummyTexArray;
    if (!cap256) cap256 = M->dummyTexArray;

    const bool wbuffer = GPU3D.RenderNumPolygons ? GPU3D.RenderPolygonRAM[0]->WBuffer : false;
    const u8 fogenable = (GPU3D.RenderDispCnt & (1 << 7)) ? 4 : 0; // attr.b bit
    const u8 blendOn = (GPU3D.RenderDispCnt & (1 << 3)) ? 1 : 0;

    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    [enc setViewport:(MTLViewport){0.0, 0.0, double(ScreenW), double(ScreenH), 0.0, 1.0}];
    [enc setDepthClipMode:MTLDepthClipModeClamp];

    if (useClearBitmap) {
        ClearBitmapParams cp{};
        cp.offset[0] = float((GPU3D.RenderClearAttr2 >> 16) & 0xFF) / 256.0f;
        cp.offset[1] = float((GPU3D.RenderClearAttr2 >> 24) & 0xFF) / 256.0f;
        cp.opaquePolyID = (GPU3D.RenderClearAttr1 >> 24) & 0x3F;
        [enc setRenderPipelineState:M->psoClearBitmap];
        [enc setDepthStencilState:M->dssClearBitmap];
        [enc setStencilReferenceValue:0xFF];
        [enc setFragmentBytes:&cp length:sizeof(cp) atIndex:0];
        [enc setFragmentTexture:M->clearBitmapTex[0] atIndex:0];
        [enc setFragmentTexture:M->clearBitmapTex[1] atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    }

    if (NumFinalPolys > 0 && vtxSlice.buffer && idxSlice.buffer) {
        [enc setVertexBuffer:vtxSlice.buffer offset:vtxSlice.offset atIndex:0];
        [enc setVertexBuffer:cfgSlice.buffer offset:cfgSlice.offset atIndex:1];
        [enc setFragmentBuffer:cfgSlice.buffer offset:cfgSlice.offset atIndex:1];
        [enc setFragmentTexture:cap128 atIndex:1];
        [enc setFragmentTexture:cap256 atIndex:2];

        const u8 passBase = wbuffer ? 1 : 0;

        auto bindTex = [&](const RendererPolygon* p) {
            bool iscap = (p->TexID == (unsigned)-1 || p->TexID == (unsigned)-2);
            id<MTLTexture> t = (!iscap && p->TexID) ? ntr::mtl::lookup_texture(p->TexID) : M->dummyTexArray;
            if (!t) t = M->dummyTexArray;
            [enc setFragmentTexture:t atIndex:0];
            [enc setFragmentSamplerState:M->samplerFor(p->TexRepeat) atIndex:0];
        };

        auto drawSingle = [&](int idx) {
            const RendererPolygon* p = &PolygonList[idx];
            if (!p->NumIndices) return 1;
            bindTex(p);
            [enc drawIndexedPrimitives:p->IsLines ? MTLPrimitiveTypeLine : MTLPrimitiveTypeTriangle
                            indexCount:p->NumIndices
                             indexType:MTLIndexTypeUInt16
                           indexBuffer:idxSlice.buffer
                     indexBufferOffset:idxSlice.offset + p->IndicesOffset * 2];
            return 1;
        };

        auto drawBatch = [&](int idx) {
            const RendererPolygon* first = &PolygonList[idx];
            int count = 0;
            u32 totalIdx = 0;
            for (int j = idx; j < NumFinalPolys; j++) {
                const RendererPolygon* cur = &PolygonList[j];
                if (cur->IsLines != first->IsLines) break;
                if (cur->RenderKey != first->RenderKey) break;
                if (cur->TexID != first->TexID) break;
                if (cur->TexRepeat != first->TexRepeat) break;
                count++;
                totalIdx += cur->NumIndices;
            }
            if (totalIdx) {
                bindTex(first);
                [enc drawIndexedPrimitives:first->IsLines ? MTLPrimitiveTypeLine : MTLPrimitiveTypeTriangle
                                indexCount:totalIdx
                                 indexType:MTLIndexTypeUInt16
                               indexBuffer:idxSlice.buffer
                         indexBufferOffset:idxSlice.offset + first->IndicesOffset * 2];
            }
            return count;
        };

        auto setMode = [&](int mode) {
            RenderDrawParams dp{mode, wbuffer ? 1 : 0, {0, 0}};
            [enc setVertexBytes:&dp length:sizeof(dp) atIndex:2];
            [enc setFragmentBytes:&dp length:sizeof(dp) atIndex:2];
        };

        // Pass 1: Opaque polygons.
        setMode(0);
        [enc setRenderPipelineState:M->getPipeline({passBase, 0, 0xF, static_cast<u8>(1 | 2 | fogenable), 0, {}})];
        for (int i = 0; i < NumFinalPolys;) {
            const RendererPolygon* p = &PolygonList[i];
            if (p->PolyData->IsShadowMask || p->PolyData->Translucent) { i++; continue; }
            u32 polyid = (p->PolyData->Attr >> 24) & 0x3F;
            MTLCompareFunction df = (p->PolyData->Attr & (1 << 14)) ? MTLCompareFunctionLessEqual : MTLCompareFunctionLess;
            [enc setDepthStencilState:M->getDepthStencil({
                static_cast<u8>(df), 1,
                static_cast<u8>(MTLCompareFunctionAlways),
                static_cast<u8>(MTLStencilOperationKeep),
                static_cast<u8>(MTLStencilOperationKeep),
                static_cast<u8>(MTLStencilOperationReplace),
                0xFF, 0xFF
            })];
            [enc setStencilReferenceValue:polyid];
            i += drawBatch(i);
        }

        if (NumOpaqueFinalPolys > -1) {
            // Pass 2: Translucent polygons against transparent clear plane (alpha == 0).
            if ((GPU3D.RenderClearAttr1 & 0x001F0000) == 0) {
                for (int i = 0; i < NumFinalPolys;) {
                    const RendererPolygon* p = &PolygonList[i];
                    if (p->PolyData->IsShadowMask) {
                        setMode(2);
                        [enc setRenderPipelineState:M->getPipeline({passBase, 0, 0, 0, 0, {}})];
                        [enc setDepthStencilState:M->getDepthStencil({
                            static_cast<u8>(MTLCompareFunctionLess), 0,
                            static_cast<u8>(MTLCompareFunctionEqual),
                            static_cast<u8>(MTLStencilOperationKeep),
                            static_cast<u8>(MTLStencilOperationInvert),
                            static_cast<u8>(MTLStencilOperationKeep),
                            0xFF, 0x01
                        })];
                        [enc setStencilReferenceValue:0xFF];
                        i += drawBatch(i);
                    } else if (p->PolyData->Translucent) {
                        const u32 polyattr = p->PolyData->Attr;
                        const u32 polyid = (polyattr >> 24) & 0x3F;
                        const bool needopaque = ((polyattr & 0x001F0000) == 0x001F0000);
                        const MTLCompareFunction df = (polyattr & (1 << 14)) ? MTLCompareFunctionLessEqual : MTLCompareFunctionLess;
                        const u8 dwrite = (polyattr & (1 << 11)) ? 1 : 0;
                        const u8 transfog = !(polyattr & (1 << 15)) ? fogenable : 0;

                        if (needopaque) {
                            setMode(0);
                            [enc setRenderPipelineState:M->getPipeline({passBase, 0, 0xF, static_cast<u8>(1 | 2 | fogenable), 0, {}})];
                            [enc setDepthStencilState:M->getDepthStencil({
                                static_cast<u8>(df), 1,
                                static_cast<u8>(MTLCompareFunctionAlways),
                                static_cast<u8>(MTLStencilOperationKeep),
                                static_cast<u8>(MTLStencilOperationKeep),
                                static_cast<u8>(MTLStencilOperationReplace),
                                0xFF, 0xFF
                            })];
                            [enc setStencilReferenceValue:polyid];
                            drawSingle(i);
                        }

                        setMode(1);
                        if (p->PolyData->IsShadow) {
                            if (polyid != ((GPU3D.RenderClearAttr1 >> 24) & 0x3F)) { i++; continue; }
                            [enc setRenderPipelineState:M->getPipeline({passBase, blendOn, 0xF, static_cast<u8>(transfog | (FfccLightCapture ? 8 : 0)), 0, {}})];
                            [enc setDepthStencilState:M->getDepthStencil({
                                static_cast<u8>(df), dwrite,
                                static_cast<u8>(MTLCompareFunctionEqual),
                                static_cast<u8>(MTLStencilOperationKeep),
                                static_cast<u8>(MTLStencilOperationKeep),
                                static_cast<u8>(MTLStencilOperationInvert),
                                0xFF, static_cast<u8>(~(0x40 | polyid) & 0xFF)
                            })];
                            [enc setStencilReferenceValue:0xFE];
                            i += needopaque ? drawSingle(i) : drawBatch(i);
                        } else {
                            [enc setRenderPipelineState:M->getPipeline({passBase, 0, 0xF, transfog, 0, {}})];
                            [enc setDepthStencilState:M->getDepthStencil({
                                static_cast<u8>(df), dwrite,
                                static_cast<u8>(MTLCompareFunctionEqual),
                                static_cast<u8>(MTLStencilOperationKeep),
                                static_cast<u8>(MTLStencilOperationKeep),
                                static_cast<u8>(MTLStencilOperationInvert),
                                0xFE, static_cast<u8>(~(0x40 | polyid) & 0xFF)
                            })];
                            [enc setStencilReferenceValue:0xFF];
                            i += needopaque ? drawSingle(i) : drawBatch(i);
                        }
                    } else {
                        i++;
                    }
                }
            }

            // Pass 3: Translucent polygons against geometry.
            // Note: stencil bit7 clear happens via a shadowmask reset when the first shadowmask appears.
            for (int i = 0; i < NumFinalPolys;) {
                const RendererPolygon* p = &PolygonList[i];
                if (p->PolyData->IsShadowMask) {
                    // Clear stencil bit 7 across the render target using a color-masked fullscreen quad.
                    [enc setRenderPipelineState:M->psoClearStencil];
                    [enc setDepthStencilState:M->dssClearStencilBit7];
                    [enc setStencilReferenceValue:0];
                    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];

                    [enc setVertexBuffer:vtxSlice.buffer offset:vtxSlice.offset atIndex:0];
                    [enc setVertexBuffer:cfgSlice.buffer offset:cfgSlice.offset atIndex:1];
                    [enc setFragmentBuffer:cfgSlice.buffer offset:cfgSlice.offset atIndex:1];
                    [enc setFragmentTexture:cap128 atIndex:1];
                    [enc setFragmentTexture:cap256 atIndex:2];

                    setMode(2);
                    [enc setRenderPipelineState:M->getPipeline({passBase, 0, 0, 0, 0, {}})];
                    [enc setDepthStencilState:M->getDepthStencil({
                        static_cast<u8>(MTLCompareFunctionLess), 0,
                        static_cast<u8>(MTLCompareFunctionAlways),
                        static_cast<u8>(MTLStencilOperationKeep),
                        static_cast<u8>(MTLStencilOperationReplace),
                        static_cast<u8>(MTLStencilOperationKeep),
                        0x80, 0x80
                    })];
                    [enc setStencilReferenceValue:0x80];
                    i += drawBatch(i);
                } else if (p->PolyData->Translucent) {
                    const u32 polyattr = p->PolyData->Attr;
                    const u32 polyid = (polyattr >> 24) & 0x3F;
                    const bool needopaque = ((polyattr & 0x001F0000) == 0x001F0000);
                    const MTLCompareFunction df = (polyattr & (1 << 14)) ? MTLCompareFunctionLessEqual : MTLCompareFunctionLess;
                    const u8 dwrite = (polyattr & (1 << 11)) ? 1 : 0;
                    const u8 transfog = !(polyattr & (1 << 15)) ? fogenable : 0;

                    if (needopaque) {
                        setMode(0);
                        [enc setRenderPipelineState:M->getPipeline({passBase, 0, 0xF, static_cast<u8>(1 | 2 | fogenable), 0, {}})];
                        [enc setDepthStencilState:M->getDepthStencil({
                            static_cast<u8>(df), 1,
                            static_cast<u8>(MTLCompareFunctionAlways),
                            static_cast<u8>(MTLStencilOperationKeep),
                            static_cast<u8>(MTLStencilOperationKeep),
                            static_cast<u8>(MTLStencilOperationReplace),
                            0xFF, 0xFF
                        })];
                        [enc setStencilReferenceValue:polyid];
                        drawSingle(i);
                    }

                    setMode(1);
                    if (p->PolyData->IsShadow) {
                        [enc setRenderPipelineState:M->getPipeline({passBase, 0, 0, 0, 0, {}})];
                        [enc setDepthStencilState:M->getDepthStencil({
                            static_cast<u8>(df), 0,
                            static_cast<u8>(MTLCompareFunctionEqual),
                            static_cast<u8>(MTLStencilOperationKeep),
                            static_cast<u8>(MTLStencilOperationKeep),
                            static_cast<u8>(MTLStencilOperationZero),
                            0x3F, 0x80
                        })];
                        [enc setStencilReferenceValue:polyid];
                        drawSingle(i);

                        [enc setRenderPipelineState:M->getPipeline({passBase, blendOn, 0xF, static_cast<u8>(transfog | (FfccLightCapture ? 8 : 0)), 0, {}})];
                        [enc setDepthStencilState:M->getDepthStencil({
                            static_cast<u8>(df), dwrite,
                            static_cast<u8>(MTLCompareFunctionEqual),
                            static_cast<u8>(MTLStencilOperationKeep),
                            static_cast<u8>(MTLStencilOperationKeep),
                            static_cast<u8>(MTLStencilOperationReplace),
                            0x80, 0x7F
                        })];
                        [enc setStencilReferenceValue:0xC0 | polyid];
                        i += drawSingle(i);
                    } else {
                        [enc setRenderPipelineState:M->getPipeline({passBase, blendOn, 0xF, transfog, 0, {}})];
                        [enc setDepthStencilState:M->getDepthStencil({
                            static_cast<u8>(df), dwrite,
                            static_cast<u8>(MTLCompareFunctionNotEqual),
                            static_cast<u8>(MTLStencilOperationKeep),
                            static_cast<u8>(MTLStencilOperationKeep),
                            static_cast<u8>(MTLStencilOperationReplace),
                            0x7F, 0x7F
                        })];
                        [enc setStencilReferenceValue:0x40 | polyid];
                        i += needopaque ? drawSingle(i) : drawBatch(i);
                    }
                } else {
                    i++;
                }
            }
        }
    }
    [enc endEncoding];

    // Edge marking and fog in a dedicated color-only pass reading DepthBufferTex and AttrBufferTex (no feedback loop).
    if (NumFinalPolys > 0 && (GPU3D.RenderDispCnt & 0x00A0)) {
        MTLRenderPassDescriptor* frp = [MTLRenderPassDescriptor renderPassDescriptor];
        frp.colorAttachments[0].texture = colorTex;
        frp.colorAttachments[0].loadAction = MTLLoadActionLoad;
        frp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> fenc = [cb renderCommandEncoderWithDescriptor:frp];
        [fenc setViewport:(MTLViewport){0.0, 0.0, double(ScreenW), double(ScreenH), 0.0, 1.0}];
        [fenc setFragmentBuffer:cfgSlice.buffer offset:cfgSlice.offset atIndex:0];
        [fenc setFragmentTexture:depthTex atIndex:0];
        [fenc setFragmentTexture:attrTex atIndex:1];

        if (GPU3D.RenderDispCnt & (1 << 5)) {
            [fenc setRenderPipelineState:M->psoEdge];
            [fenc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        }
        if (GPU3D.RenderDispCnt & (1 << 7)) {
            [fenc setRenderPipelineState:(GPU3D.RenderDispCnt & (1 << 6)) ? M->psoFogAlphaOnly : M->psoFogRGB];
            u32 c = GPU3D.RenderFogColor;
            [fenc setBlendColorRed:float(c & 0x1F) / 31.0f
                             green:float((c >> 5) & 0x1F) / 31.0f
                              blue:float((c >> 10) & 0x1F) / 31.0f
                             alpha:float((c >> 16) & 0x1F) / 31.0f];
            [fenc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        }
        [fenc endEncoding];
    }

    // Translucent depth pre-pass for DOF when enabled.
    DofFresh = false;
    if (NumFinalPolys > 0 && FfccTranslucentDepth) {
        EnsureDofTargets();
        id<MTLTexture> dofDepth = ntr::mtl::lookup_texture(DofDepthHandle);
        id<MTLTexture> dofAlpha = ntr::mtl::lookup_texture(DofAlphaHandle);
        if (dofDepth && dofAlpha) {
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            [blit copyFromTexture:depthTex
                      sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(ScreenW, ScreenH, 1)
                        toTexture:dofDepth
                 destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [blit endEncoding];

            MTLRenderPassDescriptor* drp = [MTLRenderPassDescriptor renderPassDescriptor];
            drp.colorAttachments[0].texture = dofAlpha;
            drp.colorAttachments[0].loadAction = MTLLoadActionClear;
            drp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
            drp.colorAttachments[0].storeAction = MTLStoreActionStore;
            drp.depthAttachment.texture = dofDepth;
            drp.depthAttachment.loadAction = MTLLoadActionLoad;
            drp.depthAttachment.storeAction = MTLStoreActionStore;
            drp.stencilAttachment.texture = dofDepth;
            drp.stencilAttachment.loadAction = MTLLoadActionLoad;
            drp.stencilAttachment.storeAction = MTLStoreActionDontCare;

            id<MTLRenderCommandEncoder> denc = [cb renderCommandEncoderWithDescriptor:drp];
            [denc setViewport:(MTLViewport){0.0, 0.0, double(ScreenW), double(ScreenH), 0.0, 1.0}];
            [denc setDepthClipMode:MTLDepthClipModeClamp];
            [denc setVertexBuffer:vtxSlice.buffer offset:vtxSlice.offset atIndex:0];
            [denc setVertexBuffer:cfgSlice.buffer offset:cfgSlice.offset atIndex:1];
            [denc setFragmentBuffer:cfgSlice.buffer offset:cfgSlice.offset atIndex:1];
            [denc setFragmentTexture:cap128 atIndex:1];
            [denc setFragmentTexture:cap256 atIndex:2];
            const u8 dofPassKind = wbuffer ? 3 : 2;
            RenderDrawParams dp{1, wbuffer ? 1 : 0, {0, 0}};
            [denc setVertexBytes:&dp length:sizeof(dp) atIndex:2];
            [denc setFragmentBytes:&dp length:sizeof(dp) atIndex:2];
            [denc setRenderPipelineState:M->getPipeline({dofPassKind, 0, 0xF, 0, 0, {}})];

            for (int i = 0; i < NumFinalPolys; i++) {
                const RendererPolygon* p = &PolygonList[i];
                if (!p->PolyData->Translucent || p->PolyData->IsShadowMask || p->PolyData->IsShadow) continue;
                if (((p->PolyData->Attr >> 16) & 0x1F) < 2) continue;
                s32 x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
                for (u32 j = 0; j < p->PolyData->NumVertices; j++) {
                    const s32* f = p->PolyData->Vertices[j]->FinalPosition;
                    x0 = std::min(x0, f[0]); x1 = std::max(x1, f[0]);
                    y0 = std::min(y0, f[1]); y1 = std::max(y1, f[1]);
                }
                if (s64(std::min(x1, 256) - std::max(x0, 0)) * (std::min(y1, 192) - std::max(y0, 0)) > 256 * 192 / 4) continue;
                if (!p->NumIndices) continue;
                MTLCompareFunction df = (p->PolyData->Attr & (1 << 14)) ? MTLCompareFunctionLessEqual : MTLCompareFunctionLess;
                [denc setDepthStencilState:M->getDepthStencil({
                    static_cast<u8>(df), 1,
                    static_cast<u8>(MTLCompareFunctionAlways),
                    static_cast<u8>(MTLStencilOperationKeep),
                    static_cast<u8>(MTLStencilOperationKeep),
                    static_cast<u8>(MTLStencilOperationKeep),
                    0, 0
                })];
                bool iscap = (p->TexID == (unsigned)-1 || p->TexID == (unsigned)-2);
                id<MTLTexture> t = (!iscap && p->TexID) ? ntr::mtl::lookup_texture(p->TexID) : M->dummyTexArray;
                if (!t) t = M->dummyTexArray;
                [denc setFragmentTexture:t atIndex:0];
                [denc setFragmentSamplerState:M->samplerFor(p->TexRepeat) atIndex:0];
                [denc drawIndexedPrimitives:p->IsLines ? MTLPrimitiveTypeLine : MTLPrimitiveTypeTriangle
                                 indexCount:p->NumIndices
                                  indexType:MTLIndexTypeUInt16
                                indexBuffer:idxSlice.buffer
                          indexBufferOffset:idxSlice.offset + p->IndicesOffset * 2];
            }
            [denc endEncoding];
            DofFresh = true;
        }
    }

    FfccLightRenderer = this;
    FfccLightAttrTex = AttrBufferHandle;
    FfccLightTexture = &light_texture_trampoline;
    FfccDofBackTex = DepthBufferHandle;
    FfccDofAlphaTex = DofFresh ? DofAlphaHandle : 0;

    if (FfccPost3DHook) {
        FfccPost3DHook(FfccPost3DContext, activeColorHandle,
                       DofFresh ? DofDepthHandle : DepthBufferHandle,
                       ScreenW, ScreenH, ScaleFactor);
    }
    DofFresh = false;
    // Submit 3D work promptly (mirrors glFlush at DS line 215).
    ntr::mtl::commit();
}

}  // namespace melonDS
