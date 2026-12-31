#import <Metal/Metal.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "GPU_Metal.h"
#include "MetalContext.h"
#include "MetalFinalShaders.h"
#include "NDS.h"

namespace melonDS {

extern int FfccWideExtra;
extern int FfccComputeOutputWidth;
extern bool FfccStateSaving;
extern bool FfccMaySkip3D;
extern bool FfccOwed3D;
extern bool FfccShown3D;

// Global normally defined in GPU_OpenGL.cpp.
int FfccDrawnScreenSwap = -1;

namespace {

struct CaptureVert {
    int16_t x, y, u, v;
};

}  // namespace

struct MetalRenderer::Impl {
    id<MTLLibrary> lib = nil;
    id<MTLRenderPipelineState> psoFinal = nil;
    id<MTLRenderPipelineState> psoCapture = nil;
    id<MTLRenderPipelineState> psoCapDown = nil;
    id<MTLDepthStencilState> dssNoDepth = nil;

    id<MTLTexture> auxInputTex = nil;     // 256x256x2 R16Uint
    id<MTLTexture> capVRAMTex = nil;      // 256*scale x 256*scale x 1 BGRA8Unorm
    id<MTLTexture> capSyncTex = nil;      // 256x256 R16Uint
    id<MTLTexture> dummy2D = nil;
    id<MTLTexture> dummyArray = nil;
    id<MTLTexture> dummyArrayU16 = nil;

    id<MTLBuffer> readbackBuf = nil;
};

MetalRenderer::MetalRenderer(melonDS::NDS& nds)
    : Renderer(nds.GPU), M(std::make_unique<Impl>()) {
    AuxInputBuffer[0] = new u16[256 * 256];
    AuxInputBuffer[1] = new u16[256 * 192];
    Rend2D_A = std::make_unique<MetalRenderer2D>(GPU.GPU2D_A, *this);
    Rend2D_B = std::make_unique<MetalRenderer2D>(GPU.GPU2D_B, *this);
    Rend3D = std::make_unique<MetalRenderer3D>(GPU.GPU3D, *this);
}

MetalRenderer::~MetalRenderer() {
    if (FPOutputHandle[0]) ntr::mtl::release_texture(FPOutputHandle[0]);
    if (FPOutputHandle[1]) ntr::mtl::release_texture(FPOutputHandle[1]);
    if (CaptureOutput128) ntr::mtl::release_texture(CaptureOutput128);
    if (CaptureOutput256) ntr::mtl::release_texture(CaptureOutput256);
    delete[] AuxInputBuffer[0];
    delete[] AuxInputBuffer[1];
}

bool MetalRenderer::Init() {
    id<MTLDevice> dev = ntr::mtl::device();
    if (!dev) return false;

    std::string err;
    M->lib = ntr::mtl::compile_library(mtlfinal::kFinalShadersMSL, "melonDS_Final", err);
    if (!M->lib) {
        std::fprintf(stderr, "metal final: shader compile failed: %s\n", err.c_str());
        return false;
    }

    NSError* nsErr = nil;
    {
        MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = [M->lib newFunctionWithName:@"final_pass_vs"];
        d.fragmentFunction = [M->lib newFunctionWithName:@"final_pass_fs"];
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.colorAttachments[1].pixelFormat = MTLPixelFormatBGRA8Unorm;
        M->psoFinal = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        if (!M->psoFinal) return false;
    }
    {
        MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = [M->lib newFunctionWithName:@"capture_vs"];
        d.fragmentFunction = [M->lib newFunctionWithName:@"capture_fs"];
        d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        M->psoCapture = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        if (!M->psoCapture) return false;
    }
    {
        MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = [M->lib newFunctionWithName:@"capture_down_vs"];
        d.fragmentFunction = [M->lib newFunctionWithName:@"capture_down_fs"];
        d.colorAttachments[0].pixelFormat = MTLPixelFormatR16Uint;
        M->psoCapDown = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        if (!M->psoCapDown) return false;
    }
    {
        MTLDepthStencilDescriptor* dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionAlways;
        dd.depthWriteEnabled = NO;
        M->dssNoDepth = [dev newDepthStencilStateWithDescriptor:dd];
    }

    M->auxInputTex = ntr::mtl::make_upload_texture_array(256, 256, 2, MTLPixelFormatR16Uint);
    M->capSyncTex = ntr::mtl::make_texture_2d(256, 256, MTLPixelFormatR16Uint,
                                              MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
                                              MTLStorageModePrivate);
    M->dummy2D = ntr::mtl::make_upload_texture_2d(1, 1, MTLPixelFormatBGRA8Unorm);
    M->dummyArray = ntr::mtl::make_upload_texture_array(1, 1, 1, MTLPixelFormatRGBA8Unorm);
    M->dummyArrayU16 = ntr::mtl::make_upload_texture_array(1, 1, 1, MTLPixelFormatR16Uint);

    M->readbackBuf = [dev newBufferWithLength:256 * 256 * 2 options:MTLResourceStorageModeShared];

    if (!Rend2D_A->Init()) return false;
    if (!Rend2D_B->Init()) return false;
    if (!Rend3D->Init()) return false;
    return true;
}

void MetalRenderer::Reset() {
    std::memset(&FinalPassConfig, 0, sizeof(FinalPassConfig));
    std::memset(&CaptureConfig, 0, sizeof(CaptureConfig));
    AuxUsageMask = 0;
    DispCntA = DispCntB = 0;
    MasterBrightnessA = MasterBrightnessB = 0;
    CaptureCnt = 0;
    NeedPartialRender = false;
    LastLine = LastCapLine = 0;
    Aux0VRAMCap = -1;
    Rend2D_A->Reset();
    Rend2D_B->Reset();
    Rend3D->Reset();
}

void MetalRenderer::Stop() {}

void MetalRenderer::PostSavestate() {
    if (FfccStateSaving) return;
    Reset();
    Renderer2DA().PostSavestate();
    static_cast<MetalRenderer2D&>(*Rend2D_B).PostSavestate();
}

void MetalRenderer::SetRenderSettings(RendererSettings& settings) {
    SetScaleFactor(settings.ScaleFactor);
    Renderer2DA().SetScaleFactor(settings.ScaleFactor);
    static_cast<MetalRenderer2D&>(*Rend2D_B).SetScaleFactor(settings.ScaleFactor);
    Renderer3D().SetRenderSettings(settings.ScaleFactor, settings.BetterPolygons);
}

void MetalRenderer::SetScaleFactor(int scale) {
    const int wantedW = (256 + 2 * FfccWideExtra) * scale;
    if (scale == ScaleFactor && ScreenW == wantedW) return;

    const bool rescale = (scale != ScaleFactor);
    ScaleFactor = scale;
    ScreenW = wantedW;
    ScreenH = 192 * scale;

    if (rescale) {
        id<MTLTexture> c256 = ntr::mtl::make_texture_array(
            256 * scale, 256 * scale, 4, MTLPixelFormatRGBA8Unorm,
            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
        id<MTLTexture> c128 = ntr::mtl::make_texture_array(
            128 * scale, 128 * scale, 16, MTLPixelFormatRGBA8Unorm,
            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
        M->capVRAMTex = ntr::mtl::make_texture_array(
            256 * scale, 256 * scale, 1, MTLPixelFormatRGBA8Unorm,
            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);

        if (!CaptureOutput256) CaptureOutput256 = ntr::mtl::register_texture(c256);
        else ntr::mtl::replace_texture(CaptureOutput256, c256);
        if (!CaptureOutput128) CaptureOutput128 = ntr::mtl::register_texture(c128);
        else ntr::mtl::replace_texture(CaptureOutput128, c128);
    }

    for (int i = 0; i < 2; i++) {
        id<MTLTexture> out = ntr::mtl::make_texture_array(
            ScreenW, ScreenH, 2, MTLPixelFormatBGRA8Unorm,
            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
        if (!FPOutputHandle[i]) FPOutputHandle[i] = ntr::mtl::register_texture(out);
        else ntr::mtl::replace_texture(FPOutputHandle[i], out);
    }
}

void MetalRenderer::DrawScanline(u32 line) {
    if (line == 0 && FfccOwed3D && (GPU.CaptureCnt & (1u << 31))) {
        const bool may = FfccMaySkip3D;
        FfccMaySkip3D = false;
        Rend3D->RenderFrame();
        FfccMaySkip3D = may;
    }

    u32 dispcnt_a_diff = DispCntA ^ GPU.GPU2D_A.DispCnt;
    u32 dispcnt_b_diff = DispCntB ^ GPU.GPU2D_B.DispCnt;
    u32 capturecnt_diff = CaptureCnt ^ GPU.CaptureCnt;

    bool need_render = (dispcnt_a_diff & 0xF0000) || (dispcnt_b_diff & 0x10000) ||
                       (MasterBrightnessA != GPU.MasterBrightnessA) ||
                       (MasterBrightnessB != GPU.MasterBrightnessB);
    bool need_capture = false;
    if (GPU.CaptureEnable && (capturecnt_diff & 0x7FFFFFFF)) {
        need_render = true;
        need_capture = true;
    }

    NeedPartialRender = need_render;
    Rend2D_A->DrawScanline(line);
    Rend2D_B->DrawScanline(line);

    if (need_render && line > 0) {
        RenderScreen(LastLine, static_cast<int>(line));
        LastLine = static_cast<int>(line);
    }
    if (need_capture && line > 0) {
        DoCapture(LastCapLine, static_cast<int>(line));
        LastCapLine = static_cast<int>(line);
    }

    DispCntA = GPU.GPU2D_A.DispCnt;
    DispCntB = GPU.GPU2D_B.DispCnt;
    MasterBrightnessA = GPU.MasterBrightnessA;
    MasterBrightnessB = GPU.MasterBrightnessB;
    CaptureCnt = GPU.CaptureCnt;

    FinalPassConfig.uScreenSwap[line] = GPU.ScreenSwap;
    if (line == 191) FfccDrawnScreenSwap = GPU.ScreenSwap;

    u32 dispmode = (DispCntA >> 16) & 0x3;
    u32 capsel = (CaptureCnt >> 29) & 0x3;
    u32 capA = (CaptureCnt >> 24) & 0x1;
    u32 capB = (CaptureCnt >> 25) & 0x1;
    bool checkcap = GPU.CaptureEnable && (capsel != 0);

    if (GPU.CaptureEnable && capsel != 1) {
        if (capA == 0) CaptureConfig.uSrcAOffset[line] = 0.0f;
        else {
            int xpos = GPU.GPU3D.GetRenderXPos() & 0x1FF;
            xpos -= ((xpos & 0x100) << 1);
            CaptureConfig.uSrcAOffset[line] = float(xpos) / 256.0f;
        }
    }

    if (dispmode == 2 || (checkcap && capB == 0)) {
        AuxUsageMask |= 1;
        u32 vrambank = (DispCntA >> 18) & 0x3;
        u32 yoff = (dispmode != 2) ? (((CaptureCnt >> 26) & 0x3) << 14) : 0;
        u32 vramoff = (line * 256 + yoff) & 0xFFFF;
        u16* adst = &AuxInputBuffer[0][vramoff];
        if (GPU.VRAMMap_LCDC & (1 << vrambank)) {
            u16* vram = reinterpret_cast<u16*>(GPU.VRAM[vrambank]);
            std::memcpy(adst, &vram[vramoff], 256 * 2);
        } else {
            std::memset(adst, 0, 256 * 2);
        }
    }
    if (dispmode == 3 || (checkcap && capB == 1)) {
        AuxUsageMask |= 2;
        std::memcpy(&AuxInputBuffer[1][line * 256], GPU.DispFIFOBuffer, 256 * 2);
    }
}

void MetalRenderer::DrawSprites(u32 line) {
    Rend2D_A->DrawSprites(line);
    Rend2D_B->DrawSprites(line);
}

void MetalRenderer::RenderScreen(int ystart, int yend, unsigned target_override) {
    if (ystart >= yend) return;
    if (!target_override && FfccOwed3D && !FfccShown3D) return;

    unsigned targetHandle = target_override ? target_override : FPOutputHandle[BackBuffer];
    id<MTLTexture> target = ntr::mtl::lookup_texture(targetHandle);
    if (!target) return;
    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;

    int vramcap = -1;
    if (AuxUsageMask & 1) {
        u32 vrambank = (DispCntA >> 18) & 0x3;
        if (GPU.VRAMMap_LCDC & (1 << vrambank))
            vramcap = GPU.GetCaptureBlock_LCDC(vrambank << 17);
    }
    Aux0VRAMCap = vramcap;

    const bool fullBand = (ystart == 0 && yend >= 192);
    if (!GPU.ScreensEnabled) {
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        for (int s = 0; s < 2; s++) {
            rp.colorAttachments[s].texture = target;
            rp.colorAttachments[s].slice = s;
            rp.colorAttachments[s].loadAction = MTLLoadActionClear;
            rp.colorAttachments[s].clearColor = MTLClearColorMake(0, 0, 0, 1);
            rp.colorAttachments[s].storeAction = MTLStoreActionStore;
        }
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc endEncoding];
        return;
    }

    if (AuxUsageMask) {
        if ((AuxUsageMask & 1) && vramcap == -1) {
            ntr::mtl::upload_texture_slice(M->auxInputTex, 0, 0, 0, 256, 256, AuxInputBuffer[0], 256 * 2);
        }
        if (AuxUsageMask & 2) {
            ntr::mtl::upload_texture_slice(M->auxInputTex, 1, 0, 0, 256, 192, AuxInputBuffer[1], 256 * 2);
        }
    }

    FinalPassConfig.uScaleFactor = ScaleFactor;
    FinalPassConfig.uDispModeA = (DispCntA >> 16) & 0x3;
    FinalPassConfig.uDispModeB = (DispCntB >> 16) & 0x1;
    FinalPassConfig.uBrightModeA = (MasterBrightnessA >> 14) & 0x3;
    FinalPassConfig.uBrightModeB = (MasterBrightnessB >> 14) & 0x3;
    FinalPassConfig.uBrightFactorA = std::min<u32>(MasterBrightnessA & 0x1F, 16);
    FinalPassConfig.uBrightFactorB = std::min<u32>(MasterBrightnessB & 0x1F, 16);
    FinalPassConfig.uExtra = FfccWideExtra;

    int auxIsCap = 0;
    id<MTLTexture> cap256 = ntr::mtl::lookup_texture(CaptureOutput256);
    if (FinalPassConfig.uDispModeA == 2 && vramcap != -1 && cap256) {
        auxIsCap = 1;
        FinalPassConfig.uAuxLayer = vramcap >> 2;
        FinalPassConfig.uAuxColorFactor = 63.75f;
    } else if (FinalPassConfig.uDispModeA >= 2) {
        FinalPassConfig.uAuxLayer = FinalPassConfig.uDispModeA - 2;
        FinalPassConfig.uAuxColorFactor = 62.0f;
    }
    const auto fpSlice = ntr::mtl::alloc_transient(&FinalPassConfig, sizeof(FinalPassConfig));

    id<MTLTexture> mainA = ntr::mtl::lookup_texture(Renderer2DA().OutputTextureHandle());
    id<MTLTexture> mainB = ntr::mtl::lookup_texture(static_cast<MetalRenderer2D&>(*Rend2D_B).OutputTextureHandle());

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    for (int s = 0; s < 2; s++) {
        rp.colorAttachments[s].texture = target;
        rp.colorAttachments[s].slice = s;
        rp.colorAttachments[s].loadAction = fullBand ? MTLLoadActionDontCare : MTLLoadActionLoad;
        rp.colorAttachments[s].storeAction = MTLStoreActionStore;
    }
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    [enc setViewport:(MTLViewport){0, 0, double(ScreenW), double(ScreenH), 0, 1}];
    [enc setScissorRect:(MTLScissorRect){0, static_cast<NSUInteger>(ystart * ScaleFactor),
                                         static_cast<NSUInteger>(ScreenW),
                                         static_cast<NSUInteger>((yend - ystart) * ScaleFactor)}];
    [enc setRenderPipelineState:M->psoFinal];
    [enc setDepthStencilState:M->dssNoDepth];
    [enc setFragmentBuffer:fpSlice.buffer offset:fpSlice.offset atIndex:0];
    [enc setFragmentBytes:&auxIsCap length:sizeof(auxIsCap) atIndex:1];
    [enc setFragmentTexture:mainA ? mainA : M->dummy2D atIndex:0];
    [enc setFragmentTexture:mainB ? mainB : M->dummy2D atIndex:1];
    [enc setFragmentTexture:M->auxInputTex atIndex:2];
    [enc setFragmentTexture:cap256 ? cap256 : M->dummyArray atIndex:3];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    [enc endEncoding];
}

void MetalRenderer::VBlank() {
    Rend2D_A->VBlank();
    Rend2D_B->VBlank();
    RenderScreen(LastLine, 192);
    if (GPU.CaptureEnable) DoCapture(LastCapLine, 192);
    LastLine = LastCapLine = 0;
}

void MetalRenderer::VBlankEnd() {
    AuxUsageMask = 0;
}

void MetalRenderer::DoCapture(int ystart, int yend) {
    u32 dispmode = (DispCntA >> 16) & 0x3;
    u32 srcA = (CaptureCnt >> 24) & 0x1;
    u32 srcB = (CaptureCnt >> 25) & 0x1;
    u32 srcBblock = (DispCntA >> 18) & 0x3;
    u32 srcBoffset = (dispmode == 2) ? 0 : ((CaptureCnt >> 26) & 0x3);
    u32 dstblock = (CaptureCnt >> 16) & 0x3;
    u32 dstoffset = (CaptureCnt >> 18) & 0x3;
    u32 capsize = (CaptureCnt >> 20) & 0x3;
    u32 dstmode = (CaptureCnt >> 29) & 0x3;
    u32 eva = std::min<u32>(CaptureCnt & 0x1F, 16);
    u32 evb = std::min<u32>((CaptureCnt >> 8) & 0x1F, 16);

    int dstwidth = (capsize == 0) ? 128 : 256;
    int dstheight = (capsize == 0) ? 128 : (64 * capsize);
    if (ystart >= dstheight) return;
    if (yend > dstheight) yend = dstheight;

    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;

    id<MTLTexture> inputA = ntr::mtl::lookup_texture(srcA ? OutputTex3D : Renderer2DA().OutputTextureHandle());
    id<MTLTexture> cap256 = ntr::mtl::lookup_texture(CaptureOutput256);
    id<MTLTexture> cap128 = ntr::mtl::lookup_texture(CaptureOutput128);
    if (!inputA || !cap256 || !cap128) return;

    bool useSrcB = (dstmode == 1) || (dstmode == 2 && evb > 0);
    int srcBIsU16 = 1;
    id<MTLTexture> inputBCap = M->dummyArray;
    u32 layerB = srcB;
    CaptureConfig.uSrcBColorFactor = 248.0f;

    if (useSrcB && Aux0VRAMCap != -1) {
        srcBIsU16 = 0;
        CaptureConfig.uSrcBColorFactor = 255.0f;
        if (dstblock == srcBblock) {
            int blitY0 = static_cast<int>(srcBoffset * 64) + ystart;
            int blitY1 = static_cast<int>(srcBoffset * 64) + yend;
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            if (blitY1 > 256) {
                [blit copyFromTexture:cap256 sourceSlice:srcBblock sourceLevel:0
                         sourceOrigin:MTLOriginMake(0, blitY0 * ScaleFactor, 0)
                           sourceSize:MTLSizeMake(256 * ScaleFactor, (256 - blitY0) * ScaleFactor, 1)
                            toTexture:M->capVRAMTex destinationSlice:0 destinationLevel:0
                    destinationOrigin:MTLOriginMake(0, blitY0 * ScaleFactor, 0)];
                [blit copyFromTexture:cap256 sourceSlice:srcBblock sourceLevel:0
                         sourceOrigin:MTLOriginMake(0, 0, 0)
                           sourceSize:MTLSizeMake(256 * ScaleFactor, (blitY1 - 256) * ScaleFactor, 1)
                            toTexture:M->capVRAMTex destinationSlice:0 destinationLevel:0
                    destinationOrigin:MTLOriginMake(0, 0, 0)];
            } else {
                [blit copyFromTexture:cap256 sourceSlice:srcBblock sourceLevel:0
                         sourceOrigin:MTLOriginMake(0, blitY0 * ScaleFactor, 0)
                           sourceSize:MTLSizeMake(256 * ScaleFactor, (blitY1 - blitY0) * ScaleFactor, 1)
                            toTexture:M->capVRAMTex destinationSlice:0 destinationLevel:0
                    destinationOrigin:MTLOriginMake(0, blitY0 * ScaleFactor, 0)];
            }
            [blit endEncoding];
            inputBCap = M->capVRAMTex;
            layerB = 0;
        } else {
            inputBCap = cap256;
            layerB = srcBblock;
        }
    }

    CaptureConfig.uInvCaptureSize[0] = 1.0f / float(dstwidth);
    CaptureConfig.uInvCaptureSize[1] = 1.0f / float(dstheight);
    CaptureConfig.uSrcALayer = srcA;
    CaptureConfig.uSrcBLayer = layerB;
    CaptureConfig.uSrcBOffset = (srcB == 0) ? (64 * srcBoffset) : 0;
    CaptureConfig.uDstMode = dstmode;
    CaptureConfig.uBlendFactors[0] = eva;
    CaptureConfig.uBlendFactors[1] = evb;
    CaptureConfig.uExtra = FfccWideExtra;
    CaptureConfig.uInputAWidth = (srcA && FfccComputeOutputWidth > 0) ? FfccComputeOutputWidth : (256 + 2 * FfccWideExtra);
    const auto capCfgSlice = ntr::mtl::alloc_transient(&CaptureConfig, sizeof(CaptureConfig));

    int bh = (capsize == 0) ? 128 : 256;
    if (capsize == 0) dstoffset = 0;
    int y0 = static_cast<int>(dstoffset * 64) + ystart;
    int y1 = static_cast<int>(dstoffset * 64) + yend;
    int t0 = ystart, t1 = yend;

    CaptureVert verts[12];
    int nverts = 0;
    auto pushRect = [&](int ry0, int ry1, int rt0, int rt1) {
        verts[nverts++] = {0, int16_t(ry1), 0, int16_t(rt1)};
        verts[nverts++] = {int16_t(dstwidth), int16_t(ry0), int16_t(dstwidth), int16_t(rt0)};
        verts[nverts++] = {int16_t(dstwidth), int16_t(ry1), int16_t(dstwidth), int16_t(rt1)};
        verts[nverts++] = {0, int16_t(ry1), 0, int16_t(rt1)};
        verts[nverts++] = {0, int16_t(ry0), 0, int16_t(rt0)};
        verts[nverts++] = {int16_t(dstwidth), int16_t(ry0), int16_t(dstwidth), int16_t(rt0)};
    };
    if (y1 > bh) {
        int t2 = t0 + (bh - y0);
        pushRect(y0, bh, t0, t2);
        pushRect(0, y1 - bh, t2, t1);
    } else {
        pushRect(y0, y1, t0, t1);
    }
    const auto capVertSlice = ntr::mtl::alloc_transient(verts, size_t(nverts) * sizeof(CaptureVert));

    id<MTLTexture> target = (capsize == 0) ? cap128 : cap256;
    int slice = (capsize == 0) ? int((dstblock << 2) | dstoffset) : int(dstblock);
    int targetSize = (capsize == 0) ? (128 * ScaleFactor) : (256 * ScaleFactor);

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = target;
    rp.colorAttachments[0].slice = slice;
    rp.colorAttachments[0].loadAction = MTLLoadActionLoad;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;

    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    [enc setViewport:(MTLViewport){0, 0, double(targetSize), double(targetSize), 0, 1}];
    [enc setRenderPipelineState:M->psoCapture];
    [enc setDepthStencilState:M->dssNoDepth];
    [enc setVertexBuffer:capVertSlice.buffer offset:capVertSlice.offset atIndex:0];
    [enc setVertexBuffer:capCfgSlice.buffer offset:capCfgSlice.offset atIndex:1];
    [enc setFragmentBuffer:capCfgSlice.buffer offset:capCfgSlice.offset atIndex:1];
    [enc setFragmentBytes:&srcBIsU16 length:sizeof(srcBIsU16) atIndex:2];
    [enc setFragmentTexture:inputA atIndex:0];
    [enc setFragmentTexture:inputBCap atIndex:1];
    [enc setFragmentTexture:M->auxInputTex atIndex:2];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:nverts];
    [enc endEncoding];
}

void MetalRenderer::AllocCapture(u32, u32, u32) {
    Renderer2DA().LayerConfigDirty = true;
    Renderer2DA().SpriteConfigDirty = true;
    auto& b = static_cast<MetalRenderer2D&>(*Rend2D_B);
    b.LayerConfigDirty = true;
    b.SpriteConfigDirty = true;
}

void MetalRenderer::DownscaleCapture(int width, int height, int layer) {
    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;
    id<MTLTexture> src = ntr::mtl::lookup_texture(width == 128 ? CaptureOutput128 : CaptureOutput256);
    if (!src) return;

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = M->capSyncTex;
    rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;

    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    [enc setViewport:(MTLViewport){0, 0, double(width), double(height), 0, 1}];
    [enc setRenderPipelineState:M->psoCapDown];
    [enc setDepthStencilState:M->dssNoDepth];
    [enc setFragmentBytes:&layer length:sizeof(layer) atIndex:0];
    [enc setFragmentTexture:src atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    [enc endEncoding];
}

void MetalRenderer::SyncVRAMCapture(u32 bank, u32 start, u32 len, bool) {
    u8* vram = GPU.VRAM[bank];
    const int w = (len == 0) ? 128 : 256;
    const int h = (len == 0) ? 128 : 256;
    DownscaleCapture(w, h, (len == 0) ? int((bank << 2) | start) : int(bank));

    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;
    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
    [blit copyFromTexture:M->capSyncTex
              sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(w, h, 1)
                 toBuffer:M->readbackBuf
        destinationOffset:0
   destinationBytesPerRow:w * 2
 destinationBytesPerImage:w * h * 2];
    [blit endEncoding];
    ntr::mtl::commit_and_wait();

    const u8* src = static_cast<const u8*>([M->readbackBuf contents]);
    if (len == 0) {
        std::memcpy(&vram[start * 64 * 512], src, 128 * 128 * 2);
        for (u32 j = start * 64; j < (start + 1) * 64; j++) GPU.VRAMDirty[bank][j] = true;
    } else {
        u32 pos = start;
        for (u32 i = 0; i < len;) {
            u32 end = std::min<u32>(pos + (len - i), 4);
            std::memcpy(&vram[pos * 64 * 512], src + pos * 64 * 512, (end - pos) * 64 * 512);
            for (u32 j = pos * 64; j < end * 64; j++) GPU.VRAMDirty[bank][j] = true;
            i += (end - pos);
            pos = end & 3;
        }
    }
}

bool MetalRenderer::GetFramebuffers(void** top, void** bottom) {
    int frontbuf = BackBuffer ^ 1;
    *top = &FPOutputHandle[frontbuf];
    *bottom = nullptr;
    return false;
}

}  // namespace melonDS
