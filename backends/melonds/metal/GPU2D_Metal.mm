#import <Metal/Metal.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "GPU.h"
#include "GPU2D_Metal.h"
#include "GPU3D.h"
#include "GPU_Metal.h"
#include "Metal2DShaders.h"
#include "MetalContext.h"
#include "MetalHudLayout.h"
#include "ntr/hd_art.hpp"
#include "ntr/link_sprites.hpp"

extern "C" int ffcc_seam_k;
extern "C" int ffcc_wide_scene;
extern "C" int ffcc_wide_block;

namespace melonDS {

extern int FfccWideExtra;
extern int FfccHudEdges;
extern int FfccHudScale;
extern int FfccComputeOutputWidth;
extern int FfccIrisShown[2];
extern bool FfccOwed3D;
extern bool FfccShown3D;

// Globals normally defined in GPU2D_OpenGL.cpp.
int FfccHudMoved[32][5] = {};
int FfccHudMovedCount = 0;
int FfccHudSides = 0;
int FfccHudProfile = 0;
int FfccHudEdgeMid = 0;
int FfccHudColumnIn = 0;
int FfccNoBars = 0;
int FfccVeilEven = 0;
int FfccFullBars = 0;
int FfccHudSeen = 1000;

int FfccLayerJobCount = 0;
int FfccLayerJobEngine[16] = {};
int FfccLayerJobMask[16] = {};
int FfccLayerJobDone[16] = {};
unsigned FfccLayerJobTex[16] = {};
int FfccLayerJobW[16] = {};
int FfccLayerJobH[16] = {};

int FfccHdSprites = 0;
const ntr::HdArtSheet* FfccHdArt = nullptr;
const ntr::LinkSprites* FfccLinkSprites = nullptr;

void FfccLayerJobsReset(bool names_valid) {
    for (int k = 0; k < 16; k++) {
        if (names_valid && FfccLayerJobTex[k]) {
            ntr::mtl::release_texture(FfccLayerJobTex[k]);
        }
        FfccLayerJobTex[k] = 0;
        FfccLayerJobW[k] = FfccLayerJobH[k] = FfccLayerJobDone[k] = 0;
    }
    FfccLayerJobCount = 0;
}

namespace {

constexpr size_t kMaxSpriteVerts = 6 * 320;

struct SpritePreVert {
    int16_t x, y, spriteIdx, pad;
};

struct SpriteVert {
    int16_t x, y, u, v, spriteIdx, pad;
};

struct SpriteParams {
    int uExtra;
    int uRenderTransparent;
    float uHdArtUp;
    int _pad;
};

struct CompositorParams {
    int uScaleFactor;
    int uExtra;
    int uJob;
    int uVeil;
    int uVeilEven;
    int uWideScene;
    int uIris[2];
    float uTextHud[4];
    float uTextRect[4];
};

// Shared pipelines and static mosaic table across both 2D engines.
struct Shared2D {
    bool init = false;
    id<MTLLibrary> lib = nil;
    id<MTLRenderPipelineState> psoLayerPre = nil;
    id<MTLRenderPipelineState> psoSpritePre = nil;
    id<MTLRenderPipelineState> psoSpriteTrans = nil;
    id<MTLRenderPipelineState> psoSpriteWin = nil;
    id<MTLRenderPipelineState> psoSpriteOpaque = nil;
    id<MTLRenderPipelineState> psoCompositor = nil;
    id<MTLDepthStencilState> dssNoDepth = nil;
    id<MTLDepthStencilState> dssSpriteLess = nil;
    id<MTLTexture> mosaicTex = nil;
    id<MTLTexture> dummy2D = nil;
    id<MTLTexture> dummyArray = nil;
    id<MTLTexture> hdArtTex = nil;
    const ntr::HdArtSheet* hdArtOf = nullptr;
};

Shared2D& shared2d() {
    static Shared2D s;
    return s;
}

bool ensure_shared2d() {
    Shared2D& s = shared2d();
    if (s.init) return true;
    id<MTLDevice> dev = ntr::mtl::device();
    if (!dev) return false;

    std::string err;
    s.lib = ntr::mtl::compile_library(mtl2d::k2DShadersMSL, "melonDS_2D", err);
    if (!s.lib) {
        std::fprintf(stderr, "metal 2d: shader compile failed: %s\n", err.c_str());
        return false;
    }

    NSError* nsErr = nil;
    s.psoLayerPre = ntr::mtl::make_pipeline(s.lib, "layer_pre_vs", "layer_pre_fs", MTLPixelFormatRGBA8Unorm, false, err);
    if (!s.psoLayerPre) return false;
    s.psoSpritePre = ntr::mtl::make_pipeline(s.lib, "sprite_pre_vs", "sprite_pre_fs", MTLPixelFormatRGBA8Unorm, false, err);
    if (!s.psoSpritePre) return false;
    {
        MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = [s.lib newFunctionWithName:@"sprite_vs"];
        d.fragmentFunction = [s.lib newFunctionWithName:@"sprite_fs"];
        d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        d.colorAttachments[1].pixelFormat = MTLPixelFormatRGBA8Unorm;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;

        d.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
        d.colorAttachments[1].writeMask = MTLColorWriteMaskGreen | MTLColorWriteMaskAlpha;
        s.psoSpriteTrans = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];

        d.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
        d.colorAttachments[1].writeMask = MTLColorWriteMaskBlue;
        s.psoSpriteWin = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];

        d.colorAttachments[0].writeMask = MTLColorWriteMaskAll;
        d.colorAttachments[1].writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskAlpha;
        s.psoSpriteOpaque = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        if (!s.psoSpriteTrans || !s.psoSpriteWin || !s.psoSpriteOpaque) return false;
    }
    s.psoCompositor = ntr::mtl::make_pipeline(s.lib, "compositor_vs", "compositor_fs", MTLPixelFormatBGRA8Unorm, false, err);
    if (!s.psoCompositor) return false;
    {
        MTLDepthStencilDescriptor* dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionAlways;
        dd.depthWriteEnabled = NO;
        s.dssNoDepth = [dev newDepthStencilStateWithDescriptor:dd];

        dd.depthCompareFunction = MTLCompareFunctionLess;
        dd.depthWriteEnabled = YES;
        s.dssSpriteLess = [dev newDepthStencilStateWithDescriptor:dd];
    }

    u8 mosaic[256 * 16];
    for (int m = 0; m < 16; m++) {
        int mosx = 0;
        for (int x = 0; x < 256; x++) {
            mosaic[m * 256 + x] = static_cast<u8>(mosx);
            mosx = (mosx == m) ? 0 : (mosx + 1);
        }
    }
    s.mosaicTex = ntr::mtl::make_upload_texture_2d(256, 16, MTLPixelFormatR8Uint);
    ntr::mtl::upload_texture_2d(s.mosaicTex, 0, 0, 256, 16, mosaic, 256);

    s.dummy2D = ntr::mtl::make_upload_texture_2d(1, 1, MTLPixelFormatRGBA8Unorm);
    s.dummyArray = ntr::mtl::make_upload_texture_array(1, 1, 1, MTLPixelFormatRGBA8Unorm);
    u32 zero = 0;
    ntr::mtl::upload_texture_2d(s.dummy2D, 0, 0, 1, 1, &zero, 4);
    ntr::mtl::upload_texture_slice(s.dummyArray, 0, 0, 0, 1, 1, &zero, 4);

    s.init = true;
    return true;
}

id<MTLTexture> job_target(int k, int w, int h) {
    if (!FfccLayerJobTex[k] || FfccLayerJobW[k] != w || FfccLayerJobH[k] != h) {
        id<MTLTexture> tex = ntr::mtl::make_texture_array(
            w, h, 1, MTLPixelFormatBGRA8Unorm,
            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
            MTLStorageModePrivate);
        if (!FfccLayerJobTex[k]) FfccLayerJobTex[k] = ntr::mtl::register_texture(tex);
        else ntr::mtl::replace_texture(FfccLayerJobTex[k], tex);
        FfccLayerJobW[k] = w;
        FfccLayerJobH[k] = h;
    }
    return ntr::mtl::lookup_texture(FfccLayerJobTex[k]);
}

bool ph_veil = false;
float ffcc_text_hud[4] = {0, 192, 0, 1};
float ffcc_text_rect[4] = {0, 0, 0, 0};
float ffcc_text_none[4] = {0, 0, 0, 0};

}  // namespace

struct MetalRenderer2D::Impl {
    id<MTLTexture> vramBG = nil;
    id<MTLTexture> vramOBJ = nil;
    id<MTLTexture> palBG = nil;
    id<MTLTexture> palOBJ = nil;
    id<MTLTexture> allBGLayers[22] = {};
    id<MTLTexture> spriteTex = nil;
    id<MTLTexture> objLayerTex = nil;
    id<MTLTexture> objDepthTex = nil;

    std::vector<SpritePreVert> spritePreVerts;
    std::vector<SpriteVert> spriteVerts;
    float hudData[128][4] = {};
};

MetalRenderer2D::MetalRenderer2D(melonDS::GPU2D& gpu2D, MetalRenderer& parent)
    : Renderer2D(gpu2D), M(std::make_unique<Impl>()), Parent(parent) {}

MetalRenderer2D::~MetalRenderer2D() {
    if (OutputHandle) ntr::mtl::release_texture(OutputHandle);
    OutputHandle = 0;
}

bool MetalRenderer2D::Init() {
    if (!ensure_shared2d()) return false;

    int bgheight = (GPU2D.Num == 0) ? 512 : 128;
    int objheight = (GPU2D.Num == 0) ? 256 : 128;

    M->vramBG = ntr::mtl::make_upload_texture_2d(1024, bgheight, MTLPixelFormatR8Uint);
    M->vramOBJ = ntr::mtl::make_upload_texture_2d(1024, objheight, MTLPixelFormatR8Uint);
    M->palBG = ntr::mtl::make_upload_texture_2d(256, 1 + 4 * 16, MTLPixelFormatR16Uint);
    M->palOBJ = ntr::mtl::make_upload_texture_2d(256, 1 + 16, MTLPixelFormatR16Uint);

    const u16 bgsizes[8][3] = {
        {128, 128, 2}, {256, 256, 4}, {256, 512, 4}, {512, 256, 4},
        {512, 512, 4}, {512, 1024, 1}, {1024, 512, 1}, {1024, 1024, 2}
    };
    int l = 0;
    for (int j = 0; j < 8; j++) {
        for (int k = 0; k < bgsizes[j][2]; k++) {
            M->allBGLayers[l++] = ntr::mtl::make_texture_2d(
                bgsizes[j][0], bgsizes[j][1], MTLPixelFormatRGBA8Unorm,
                MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
        }
    }

    M->spriteTex = ntr::mtl::make_texture_2d(
        1024, 512, MTLPixelFormatRGBA8Unorm,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);

    M->spritePreVerts.reserve(6 * 128);
    M->spriteVerts.reserve(6 * 320);
    return true;
}

void MetalRenderer2D::Reset() {
    std::memset(BGLayerIdx, 0, sizeof(BGLayerIdx));
    std::memset(&LayerConfig, 0, sizeof(LayerConfig));
    std::memset(&SpriteConfig, 0, sizeof(SpriteConfig));
    std::memset(&ScanlineConfig, 0, sizeof(ScanlineConfig));
    std::memset(SpriteMosaicLine, 0, sizeof(SpriteMosaicLine));
    std::memset(&CompositorConfig, 0, sizeof(CompositorConfig));

    int bgheight = (GPU2D.Num == 0) ? 512 : 128;
    int objheight = (GPU2D.Num == 0) ? 256 : 128;
    LayerConfig.uVRAMMask = bgheight - 1;
    SpriteConfig.uVRAMMask = objheight - 1;

    LastLine = 0;
    UnitEnabled = false;
    DispCnt = 0;
    LayerEnable = 0;
    OBJEnable = 0;
    ForcedBlank = 0;
    std::memset(BGCnt, 0, sizeof(BGCnt));
    BlendCnt = 0;
    EVA = EVB = EVY = 0;
    std::memset(BGVRAMRange, 0xFF, sizeof(BGVRAMRange));
    LayerConfigDirty = true;
    LastSpriteLine = 0;
    std::memset(OAM, 0, sizeof(OAM));
    NumSprites = 0;
    SpriteUseMosaic = false;
    SpriteDispCnt = 0;
    SpriteConfigDirty = true;
    SpriteDirty = true;
    std::memset(TempPalBuffer, 0, sizeof(TempPalBuffer));
}

void MetalRenderer2D::PostSavestate() { Reset(); }

void MetalRenderer2D::EnsureSizeTargets() {
    M->objLayerTex = ntr::mtl::make_texture_array(
        ScreenW, ScreenH, 2, MTLPixelFormatRGBA8Unorm,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
    M->objDepthTex = ntr::mtl::make_texture_2d(
        ScreenW, ScreenH, MTLPixelFormatDepth32Float,
        MTLTextureUsageRenderTarget, MTLStorageModePrivate);
    id<MTLTexture> out = ntr::mtl::make_texture_2d(
        ScreenW, ScreenH, MTLPixelFormatBGRA8Unorm,
        MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
    if (!OutputHandle) OutputHandle = ntr::mtl::register_texture(out);
    else ntr::mtl::replace_texture(OutputHandle, out);
}

void MetalRenderer2D::SetScaleFactor(int scale) {
    const int extra = (GPU2D.Num == 0) ? FfccWideExtra : 0;
    if (scale == ScaleFactor && ScreenW == (256 + 2 * extra) * scale) return;
    ScaleFactor = scale;
    ScreenW = (256 + 2 * extra) * scale;
    ScreenH = 192 * scale;
    LayerConfigDirty = true;
    EnsureSizeTargets();
}

bool MetalRenderer2D::IsScreenOn() {
    if (!GPU.ScreensEnabled || !GPU2D.Enabled || GPU2D.ForcedBlank) return false;
    u16 mb = GPU2D.Num ? GPU.MasterBrightnessB : GPU.MasterBrightnessA;
    if (((mb >> 14) == 1 || (mb >> 14) == 2) && (mb & 0x1F) >= 16) return false;
    u16 layers = GPU2D.LayerEnable | 0x20;
    u16 bldeffect = (GPU2D.BlendCnt >> 6) & 0x3;
    if ((bldeffect == 2 || bldeffect == 3) && (GPU2D.BlendCnt & layers & 0x3F) == layers &&
        GPU2D.EVY >= 16 && !(GPU2D.DispCnt & 0xE000)) return false;
    if (((GPU2D.DispCnt >> 16) & 0x3) != 1) {
        if (GPU2D.Num || !GPU.CaptureEnable) return false;
    }
    return true;
}

void MetalRenderer2D::DrawScanline(u32 line) { UpdateAndRender(static_cast<int>(line)); }

void MetalRenderer2D::VBlank() {
    DoRenderSprites(192);
    RenderScreen(LastLine, 192);
    LastSpriteLine = 0;
    LastLine = 0;
}

void MetalRenderer2D::VBlankEnd() {}

void MetalRenderer2D::UpdateAndRender(int line) {
    u32 palmask = 1u << (GPU2D.Num * 2);
    u32 dispcnt_diff = GPU2D.DispCnt ^ DispCnt;
    u8 layer_diff = GPU2D.LayerEnable ^ LayerEnable;
    u16 bgcnt_diff[4];
    for (int l = 0; l < 4; l++) bgcnt_diff[l] = GPU2D.BGCnt[l] ^ BGCnt[l];

    u8 layer_pre_dirty = 0;
    bool comp_dirty = false;
    bool screenon = IsScreenOn();

    if (dispcnt_diff & 0x8) layer_pre_dirty |= 0x1;
    if (dispcnt_diff & 0x7) layer_pre_dirty |= 0xC;
    if (dispcnt_diff & 0x7F000000) layer_pre_dirty |= 0xF;
    if ((dispcnt_diff & 0x0000E008) || (layer_diff & 0x1F) || UnitEnabled != GPU2D.Enabled || ForcedBlank != GPU2D.ForcedBlank)
        comp_dirty = true;

    for (int l = 0; l < 4; l++) {
        u16 mask = 0xDFBC | (l < 2 ? (1 << 13) : 0);
        if (bgcnt_diff[l] & mask) layer_pre_dirty |= (1 << l);
        if (bgcnt_diff[l] & (~mask)) comp_dirty = true;
    }
    if (GPU2D.BlendCnt != BlendCnt || GPU2D.EVA != EVA || GPU2D.EVB != EVB || GPU2D.EVY != EVY)
        comp_dirty = true;

    NonStupidBitField<1024> bgDirty;
    NonStupidBitField<64> bgExtPalDirty;
    NonStupidBitField<16> objExtPalDirty;

    if (screenon) {
        if (GPU2D.Num == 0) {
            bgDirty = GPU.VRAMDirty_ABG.DeriveState(GPU.VRAMMap_ABG, GPU);
            GPU.MakeVRAMFlat_ABGCoherent(bgDirty);
            bgExtPalDirty = GPU.VRAMDirty_ABGExtPal.DeriveState(GPU.VRAMMap_ABGExtPal, GPU);
            GPU.MakeVRAMFlat_ABGExtPalCoherent(bgExtPalDirty);
            objExtPalDirty = GPU.VRAMDirty_AOBJExtPal.DeriveState(&GPU.VRAMMap_AOBJExtPal, GPU);
            GPU.MakeVRAMFlat_AOBJExtPalCoherent(objExtPalDirty);
        } else {
            auto _bgDirty = GPU.VRAMDirty_BBG.DeriveState(GPU.VRAMMap_BBG, GPU);
            GPU.MakeVRAMFlat_BBGCoherent(_bgDirty);
            for (int i = 0; i < 1024; i += 256)
                std::memcpy(&bgDirty.Data[i >> 6], _bgDirty.Data, 256 >> 3);
            bgExtPalDirty = GPU.VRAMDirty_BBGExtPal.DeriveState(GPU.VRAMMap_BBGExtPal, GPU);
            GPU.MakeVRAMFlat_BBGExtPalCoherent(bgExtPalDirty);
            objExtPalDirty = GPU.VRAMDirty_BOBJExtPal.DeriveState(&GPU.VRAMMap_BOBJExtPal, GPU);
            GPU.MakeVRAMFlat_BOBJExtPalCoherent(objExtPalDirty);
        }
    }

    for (int l = 0; l < 4; l++) {
        const u32* ri = BGVRAMRange[l];
        for (int r = 0; r < 4; r += 2) {
            if (ri[r] == 0xFFFFFFFF) continue;
            u32 rstart = (ri[r] >> 9) & 0x3FF;
            u32 rcount = ri[r + 1] >> 9;
            bool dirty = (rstart + rcount > 1024)
                ? (bgDirty.CheckRange(rstart, 1024 - rstart) || bgDirty.CheckRange(0, rcount - (1024 - rstart)))
                : bgDirty.CheckRange(rstart, rcount);
            if (dirty) layer_pre_dirty |= (1 << l);
        }
        auto& cfg = LayerConfig.uBGConfig[l];
        if ((cfg.Type == 1 || cfg.Type == 3) && cfg.PalOffset > 0) {
            u32 pal = cfg.PalOffset - 1;
            // Issue #27 fix: second argument is bit count (16), not end bit.
            if (bgExtPalDirty.CheckRange(pal, 16)) layer_pre_dirty |= (1 << l);
        } else if (cfg.Type <= 4) {
            if (GPU.PaletteDirty & palmask) layer_pre_dirty |= (1 << l);
        }
    }

    if (layer_pre_dirty || Parent.NeedPartialRender) comp_dirty = true;
    if ((comp_dirty || SpriteDirty) && line > 0) DoRenderSprites(line);
    if (comp_dirty && line > 0) {
        RenderScreen(LastLine, line);
        LastLine = line;
    }

    UnitEnabled = GPU2D.Enabled;
    DispCnt = GPU2D.DispCnt;
    LayerEnable = GPU2D.LayerEnable;
    OBJEnable = GPU2D.OBJEnable;
    ForcedBlank = GPU2D.ForcedBlank;
    for (int l = 0; l < 4; l++) BGCnt[l] = GPU2D.BGCnt[l];
    BlendCnt = GPU2D.BlendCnt;
    EVA = GPU2D.EVA; EVB = GPU2D.EVB; EVY = GPU2D.EVY;

    if (layer_pre_dirty || LayerConfigDirty) UpdateLayerConfig();
    UpdateScanlineConfig(line);

    int dirtybits = GPU2D.Num ? 256 : 1024;
    if (bgDirty.CheckRange(0, dirtybits)) {
        u8* vram = nullptr; u32 mask = 0;
        GPU2D.GetBGVRAM(vram, mask);
        int texlen = dirtybits >> 6;
        for (int i = 0; i < texlen;) {
            if (!bgDirty.Data[i]) { i++; continue; }
            int start = i * 32;
            while (++i < texlen && bgDirty.Data[i]) {}
            int end = i * 32;
            ntr::mtl::upload_texture_2d(M->vramBG, 0, start, 1024, end - start, &vram[start * 1024], 1024);
        }
    }

    if ((GPU.PaletteDirty & palmask) || bgExtPalDirty.CheckRange(0, 64)) {
        std::memcpy(&TempPalBuffer[0], &GPU.Palette[GPU2D.Num ? 0x400 : 0], 256 * 2);
        for (int s = 0; s < 4; s++)
            for (int p = 0; p < 16; p++)
                std::memcpy(&TempPalBuffer[(1 + s * 16 + p) * 256], GPU2D.GetBGExtPal(s, p), 256 * 2);
        ntr::mtl::upload_texture_2d(M->palBG, 0, 0, 256, 1 + 4 * 16, TempPalBuffer, 256 * 2);
    }
    GPU.PaletteDirty &= ~palmask;

    if (layer_pre_dirty) {
        for (int l = 0; l < 4; l++)
            if (layer_pre_dirty & (1 << l)) PrerenderLayer(l);
    }

    if (SpriteDirty) {
        NumSprites = 0;
        SpriteUseMosaic = false;
        UpdateOAM(0, 192);
        std::memcpy(&TempPalBuffer[0], &GPU.Palette[GPU2D.Num ? 0x600 : 0x200], 256 * 2);
        std::memcpy(&TempPalBuffer[256], GPU2D.GetOBJExtPal(), 256 * 16 * 2);
        ntr::mtl::upload_texture_2d(M->palOBJ, 0, 0, 256, 1 + 16, TempPalBuffer, 256 * 2);
        PrerenderSprites();
        LastSpriteLine = line;
    }

    LayerConfigDirty = false;
    SpriteDirty = false;
}

void MetalRenderer2D::UpdateScanlineConfig(int line) {
    auto& cfg = ScanlineConfig.uScanline[line];
    u32 bgmode = DispCnt & 0x7;
    bool xmosaic = GPU2D.BGMosaicSize[0] > 0;

    if (DispCnt & (1 << 3)) {
        int xpos = GPU.GPU3D.GetRenderXPos() & 0x1FF;
        cfg.BGOffset[0][0] = xpos - ((xpos & 0x100) << 1) + FfccWideExtra;
        cfg.BGOffset[0][1] = line;
        cfg.BGMosaicEnable[0] = 0;
    } else {
        cfg.BGOffset[0][0] = GPU2D.BGXPos[0];
        cfg.BGOffset[0][1] = (GPU2D.BGCnt[0] & (1 << 6)) ? (GPU2D.BGYPos[0] + GPU2D.BGMosaicLine) : (GPU2D.BGYPos[0] + line);
        cfg.BGMosaicEnable[0] = (GPU2D.BGCnt[0] & (1 << 6)) && xmosaic ? 1 : 0;
    }

    cfg.BGOffset[1][0] = GPU2D.BGXPos[1];
    cfg.BGOffset[1][1] = (GPU2D.BGCnt[1] & (1 << 6)) ? (GPU2D.BGYPos[1] + GPU2D.BGMosaicLine) : (GPU2D.BGYPos[1] + line);
    cfg.BGMosaicEnable[1] = (GPU2D.BGCnt[1] & (1 << 6)) && xmosaic ? 1 : 0;

    if (bgmode == 2 || (bgmode >= 4 && bgmode <= 6)) {
        cfg.BGOffset[2][0] = GPU2D.BGXRefInternal[0];
        cfg.BGOffset[2][1] = GPU2D.BGYRefInternal[0];
        cfg.BGRotscale[0][0] = GPU2D.BGRotA[0];
        cfg.BGRotscale[0][1] = GPU2D.BGRotB[0];
        cfg.BGRotscale[0][2] = GPU2D.BGRotC[0];
        cfg.BGRotscale[0][3] = GPU2D.BGRotD[0];
    } else {
        cfg.BGOffset[2][0] = GPU2D.BGXPos[2];
        cfg.BGOffset[2][1] = (GPU2D.BGCnt[2] & (1 << 6)) ? (GPU2D.BGYPos[2] + GPU2D.BGMosaicLine) : (GPU2D.BGYPos[2] + line);
    }
    cfg.BGMosaicEnable[2] = (GPU2D.BGCnt[2] & (1 << 6)) && xmosaic ? 1 : 0;

    if (bgmode >= 1 && bgmode <= 5) {
        cfg.BGOffset[3][0] = GPU2D.BGXRefInternal[1];
        cfg.BGOffset[3][1] = GPU2D.BGYRefInternal[1];
        cfg.BGRotscale[1][0] = GPU2D.BGRotA[1];
        cfg.BGRotscale[1][1] = GPU2D.BGRotB[1];
        cfg.BGRotscale[1][2] = GPU2D.BGRotC[1];
        cfg.BGRotscale[1][3] = GPU2D.BGRotD[1];
    } else {
        cfg.BGOffset[3][0] = GPU2D.BGXPos[3];
        cfg.BGOffset[3][1] = (GPU2D.BGCnt[3] & (1 << 6)) ? (GPU2D.BGYPos[3] + GPU2D.BGMosaicLine) : (GPU2D.BGYPos[3] + line);
    }
    cfg.BGMosaicEnable[3] = (GPU2D.BGCnt[3] & (1 << 6)) && xmosaic ? 1 : 0;

    u16* pal = reinterpret_cast<u16*>(&GPU.Palette[GPU2D.Num ? 0x400 : 0]);
    cfg.BackColor = pal[0];
    cfg.MosaicSize[0] = GPU2D.BGMosaicSize[0];
    cfg.MosaicSize[1] = GPU2D.BGMosaicSize[1];
    cfg.MosaicSize[2] = GPU2D.OBJMosaicSize[0];
    cfg.MosaicSize[3] = GPU2D.OBJMosaicSize[1];

    cfg.WinRegs = (GPU2D.DispCnt & 0xE000) ? GPU2D.WinCnt[2] : 0xFF;
    cfg.WinRegs |= ((GPU2D.DispCnt & (1 << 15)) ? GPU2D.WinCnt[3] : 0xFF) << 8;
    cfg.WinRegs |= ((GPU2D.DispCnt & (1 << 14)) ? GPU2D.WinCnt[1] : 0xFF) << 16;
    cfg.WinRegs |= ((GPU2D.DispCnt & (1 << 13)) ? GPU2D.WinCnt[0] : 0xFF) << 24;
    cfg.WinMask = 0;

    if ((GPU2D.DispCnt & (1 << 13)) && ((GPU2D.Win0Active & 0x1) ||
        (FfccNoBars && GPU2D.Win0Coords[0] <= 16 && GPU2D.Win0Coords[1] >= 240))) {
        int x0 = GPU2D.Win0Coords[0], x1 = GPU2D.Win0Coords[1];
        if (x0 <= x1) {
            cfg.WinPos[0] = (FfccWideExtra && x0 <= 16 && x1 >= 240) ? -FfccWideExtra : x0;
            cfg.WinPos[1] = (FfccWideExtra && x0 <= 16 && x1 >= 240) ? (256 + FfccWideExtra) : x1;
            if (GPU2D.Win0Active == 0x3) cfg.WinMask |= 1;
            cfg.WinMask |= 2;
            GPU2D.Win0Active &= ~0x2;
        } else {
            cfg.WinPos[0] = x1; cfg.WinPos[1] = x0;
            if (GPU2D.Win0Active == 0x3) cfg.WinMask |= 1;
            cfg.WinMask |= 4;
            GPU2D.Win0Active |= 0x2;
        }
    } else {
        cfg.WinPos[0] = cfg.WinPos[1] = 256;
    }

    if ((GPU2D.DispCnt & (1 << 14)) && (GPU2D.Win1Active & 0x1)) {
        int x0 = GPU2D.Win1Coords[0], x1 = GPU2D.Win1Coords[1];
        if (x0 <= x1) {
            cfg.WinPos[2] = (FfccWideExtra && x0 <= 16 && x1 >= 240) ? -FfccWideExtra : x0;
            cfg.WinPos[3] = (FfccWideExtra && x0 <= 16 && x1 >= 240) ? (256 + FfccWideExtra) : x1;
            if (GPU2D.Win1Active == 0x3) cfg.WinMask |= 8;
            cfg.WinMask |= 16;
            GPU2D.Win1Active &= ~0x2;
        } else {
            cfg.WinPos[2] = x1; cfg.WinPos[3] = x0;
            if (GPU2D.Win1Active == 0x3) cfg.WinMask |= 8;
            cfg.WinMask |= 32;
            GPU2D.Win1Active |= 0x2;
        }
    } else {
        cfg.WinPos[2] = cfg.WinPos[3] = 256;
    }
}

void MetalRenderer2D::UpdateLayerConfig() {
    int capturemask = GPU2D.Num ? 0x7 : 0x1F;
    int captureinfo[32];
    GPU2D.GetCaptureInfo_BG(captureinfo);

    u32 tilebase = GPU2D.Num ? 0 : (((GPU2D.DispCnt >> 24) & 0x7) << 16);
    u32 mapbase = GPU2D.Num ? 0 : (((GPU2D.DispCnt >> 27) & 0x7) << 16);

    int layertype[4] = {1, 1, 0, 0};
    switch (GPU2D.DispCnt & 0x7) {
        case 0: layertype[2] = 1; layertype[3] = 1; break;
        case 1: layertype[2] = 1; layertype[3] = 2; break;
        case 2: layertype[2] = 2; layertype[3] = 2; break;
        case 3: layertype[2] = 1; layertype[3] = 3; break;
        case 4: layertype[2] = 2; layertype[3] = 3; break;
        case 5: layertype[2] = 3; layertype[3] = 3; break;
        case 6: layertype[0] = 0; layertype[1] = 0; layertype[2] = 4; layertype[3] = 0; break;
        case 7: layertype[2] = 0; layertype[3] = 0; break;
    }

    for (int l = 0; l < 4; l++) {
        int type = layertype[l];
        if (!type) continue;
        u16 bgcnt = GPU2D.BGCnt[l];
        auto& cfg = LayerConfig.uBGConfig[l];
        cfg.TileOffset = static_cast<s32>(tilebase + (((bgcnt >> 2) & 0xF) << 14));
        cfg.MapOffset = static_cast<s32>(mapbase + (((bgcnt >> 8) & 0x1F) << 11));
        cfg.PalOffset = 0;
        BGVRAMRange[l][0] = static_cast<u32>(cfg.TileOffset);
        BGVRAMRange[l][2] = static_cast<u32>(cfg.MapOffset);

        if (l == 0 && (GPU2D.DispCnt & (1 << 3))) {
            cfg.Size[0] = FfccComputeOutputWidth > 0 ? FfccComputeOutputWidth : (256 + 2 * FfccWideExtra);
            cfg.Size[1] = 192;
            cfg.Type = 6;
            cfg.Clamp = 1;
            BGVRAMRange[l][0] = BGVRAMRange[l][1] = BGVRAMRange[l][2] = BGVRAMRange[l][3] = 0xFFFFFFFF;
        } else if (type == 1) {
            u32 mapsz = 0x800;
            switch (bgcnt >> 14) {
                case 0: cfg.Size[0] = 256; cfg.Size[1] = 256; mapsz = 0x800; break;
                case 1: cfg.Size[0] = 512; cfg.Size[1] = 256; mapsz = 0x1000; break;
                case 2: cfg.Size[0] = 256; cfg.Size[1] = 512; mapsz = 0x1000; break;
                case 3: cfg.Size[0] = 512; cfg.Size[1] = 512; mapsz = 0x2000; break;
            }
            if (bgcnt & (1 << 7)) {
                cfg.Type = 1;
                if (DispCnt & (1 << 30)) {
                    int paloff = l + ((l < 2 && (bgcnt & (1 << 13))) ? 2 : 0);
                    cfg.PalOffset = 1 + 16 * paloff;
                }
                BGVRAMRange[l][1] = 0x10000;
            } else {
                cfg.Type = 0;
                BGVRAMRange[l][1] = 0x8000;
            }
            cfg.Clamp = 0;
            BGLayerIdx[l] = BGBaseIndex[0][bgcnt >> 14] + l;
            BGVRAMRange[l][3] = mapsz;
        } else if (type == 2) {
            u32 mapsz = 0x100;
            switch (bgcnt >> 14) {
                case 0: cfg.Size[0] = 128; cfg.Size[1] = 128; mapsz = 0x100; break;
                case 1: cfg.Size[0] = 256; cfg.Size[1] = 256; mapsz = 0x400; break;
                case 2: cfg.Size[0] = 512; cfg.Size[1] = 512; mapsz = 0x1000; break;
                case 3: cfg.Size[0] = 1024; cfg.Size[1] = 1024; mapsz = 0x4000; break;
            }
            cfg.Type = 2;
            cfg.Clamp = !(bgcnt & (1 << 13));
            BGLayerIdx[l] = BGBaseIndex[1][bgcnt >> 14] + l - 2;
            BGVRAMRange[l][1] = 0x4000;
            BGVRAMRange[l][3] = mapsz;
        } else if (type == 3) {
            if (bgcnt & (1 << 7)) {
                u32 mapsz = 0x4000;
                switch (bgcnt >> 14) {
                    case 0: cfg.Size[0] = 128; cfg.Size[1] = 128; mapsz = 0x4000; break;
                    case 1: cfg.Size[0] = 256; cfg.Size[1] = 256; mapsz = 0x10000; break;
                    case 2: cfg.Size[0] = 512; cfg.Size[1] = 256; mapsz = 0x20000; break;
                    case 3: cfg.Size[0] = 512; cfg.Size[1] = 512; mapsz = 0x40000; break;
                }
                u32 tileoffset = 0;
                u32 mapoffset = ((bgcnt >> 8) & 0x1F) << 14;
                BGVRAMRange[l][0] = BGVRAMRange[l][1] = 0xFFFFFFFF;
                BGVRAMRange[l][2] = mapoffset;
                BGVRAMRange[l][3] = mapsz;
                if (bgcnt & (1 << 2)) {
                    mapsz <<= 1;
                    int capblock = -1;
                    if (cfg.Size[0] == 128 || cfg.Size[0] == 256) {
                        u32 s = mapoffset >> 14, e = (mapoffset + mapsz + 0x3FFF) >> 14;
                        for (u32 b = s; b < e; b++) if (captureinfo[b & capturemask] != -1) capblock = captureinfo[b & capturemask];
                    }
                    if (capblock != -1) {
                        if (cfg.Size[0] == 128) { cfg.Type = 7; tileoffset = capblock; mapoffset = (mapoffset >> 8) & 0x7F; }
                        else { cfg.Type = 8; tileoffset = capblock >> 2; mapoffset = (mapoffset >> 9) & 0xFF; }
                    } else cfg.Type = 5;
                } else cfg.Type = 4;
                cfg.TileOffset = static_cast<s32>(tileoffset);
                cfg.MapOffset = static_cast<s32>(mapoffset);
                BGLayerIdx[l] = BGBaseIndex[2][bgcnt >> 14] + l - 2;
            } else {
                u32 mapsz = 0x200;
                switch (bgcnt >> 14) {
                    case 0: cfg.Size[0] = 128; cfg.Size[1] = 128; mapsz = 0x200; break;
                    case 1: cfg.Size[0] = 256; cfg.Size[1] = 256; mapsz = 0x800; break;
                    case 2: cfg.Size[0] = 512; cfg.Size[1] = 512; mapsz = 0x2000; break;
                    case 3: cfg.Size[0] = 1024; cfg.Size[1] = 1024; mapsz = 0x8000; break;
                }
                cfg.Type = 3;
                if (DispCnt & (1 << 30)) {
                    int paloff = l + ((l < 2 && (bgcnt & (1 << 13))) ? 2 : 0);
                    cfg.PalOffset = 1 + 16 * paloff;
                }
                BGLayerIdx[l] = BGBaseIndex[1][bgcnt >> 14] + l - 2;
                BGVRAMRange[l][1] = 0x10000;
                BGVRAMRange[l][3] = mapsz;
            }
            cfg.Clamp = !(bgcnt & (1 << 13));
        } else {
            u32 mapsz = 0x80000;
            switch (bgcnt >> 14) {
                case 0: cfg.Size[0] = 512; cfg.Size[1] = 1024; mapsz = 0x80000; break;
                case 1: cfg.Size[0] = 1024; cfg.Size[1] = 512; mapsz = 0x80000; break;
                case 2: cfg.Size[0] = 512; cfg.Size[1] = 256; mapsz = 0x20000; break;
                case 3: cfg.Size[0] = 512; cfg.Size[1] = 512; mapsz = 0x40000; break;
            }
            cfg.Type = 4; cfg.TileOffset = 0; cfg.MapOffset = 0; cfg.Clamp = !(bgcnt & (1 << 13));
            BGLayerIdx[l] = BGBaseIndex[3][bgcnt >> 14];
            BGVRAMRange[l][0] = BGVRAMRange[l][1] = 0xFFFFFFFF;
            BGVRAMRange[l][3] = mapsz;
        }
    }
}

void MetalRenderer2D::UpdateOAM(int ystart, int yend) {
    auto& cfg = SpriteConfig;
    int capturemask = GPU2D.Num ? 0x7 : 0xF;
    int captureinfo[16];
    GPU2D.GetCaptureInfo_OBJ(captureinfo);

    for (int i = 0; i < 32; i++) {
        s16* rs = reinterpret_cast<s16*>(&OAM[i * 16 + 3]);
        cfg.uRotscale[i][0] = rs[0]; cfg.uRotscale[i][1] = rs[4];
        cfg.uRotscale[i][2] = rs[8]; cfg.uRotscale[i][3] = rs[12];
    }

    static constexpr u8 sw[16] = {8,16,8,8,16,32,8,8,32,32,16,8,64,64,32,8};
    static constexpr u8 sh[16] = {8,8,16,8,16,8,32,8,32,16,32,8,64,32,64,8};

    for (int sprnum = 0; sprnum < 128; sprnum++) {
        u16* a = &OAM[sprnum * 4];
        u32 sprtype = (a[0] >> 8) & 0x3;
        if (sprtype == 2) continue;

        s32 xpos = (s32)(a[1] << 23) >> 23;
        s32 ypos = (s32)(a[0] << 24) >> 24;
        u32 szp = (a[0] >> 14) | ((a[1] & 0xC000) >> 12);
        s32 width = sw[szp], height = sh[szp];
        s32 bw = (sprtype == 3) ? width << 1 : width;
        s32 bh = (sprtype == 3) ? height << 1 : height;
        if (xpos <= -bw) continue;
        bool yc0 = (ypos + bh > ystart) && (ypos < yend);
        bool yc1 = ((ypos & 0xFF) + bh > ystart) && ((ypos & 0xFF) < yend);
        if (!yc0 && !yc1) continue;

        u32 sprmode = (a[0] >> 10) & 0x3;
        if (sprmode == 3 && (((GPU2D.DispCnt & 0x60) == 0x60) || ((a[2] >> 12) == 0))) continue;
        if (NumSprites >= 128) break;

        auto& sp = cfg.uOAM[NumSprites];
        sp.Position[0] = xpos; sp.Position[1] = ypos;
        sp.Size[0] = width; sp.Size[1] = height;
        sp.BoundSize[0] = bw; sp.BoundSize[1] = bh;
        if (sprtype & 1) { sp.Flip[0] = sp.Flip[1] = 0; sp.Rotscale = (a[1] >> 9) & 0x1F; }
        else { sp.Flip[0] = !!(a[1] & (1 << 12)); sp.Flip[1] = !!(a[1] & (1 << 13)); sp.Rotscale = -1; }
        sp.OBJMode = sprmode;
        sp.Mosaic = !!(a[0] & (1 << 12)) && (sprmode != 2);
        sp.BGPrio = (a[2] >> 10) & 0x3;

        u32 tilenum = a[2] & 0x3FF;
        if (sprmode == 3) {
            sp.Type = 2;
            if (GPU2D.DispCnt & (1 << 6)) {
                sp.TileOffset = tilenum << (7 + ((GPU2D.DispCnt >> 22) & 1));
                sp.TileStride = width * 2;
            } else {
                bool is256 = !!(GPU2D.DispCnt & (1 << 5));
                u32 toff = is256 ? (((tilenum & 0x1F) << 4) + ((tilenum & 0x3E0) << 7))
                                 : (((tilenum & 0x0F) << 4) + ((tilenum & 0x3F0) << 7));
                u32 tstr = is256 ? 512 : 256;
                int capblock = -1;
                u32 s = toff >> 14, e = (toff + height * tstr + 0x3FFF) >> 14;
                for (u32 b = s; b < e; b++) if (captureinfo[b & capturemask] != -1) capblock = captureinfo[b & capturemask];
                if (capblock != -1) {
                    if (!is256) { sp.Type = 3; tstr = capblock; toff &= 0x7FFF; }
                    else { sp.Type = 4; tstr = capblock >> 2; toff &= 0x1FFFF; }
                }
                sp.TileOffset = toff; sp.TileStride = tstr;
            }
            sp.PalOffset = 1 + (a[2] >> 12);
        } else {
            if (GPU2D.DispCnt & (1 << 4)) {
                sp.TileOffset = tilenum << (5 + ((GPU2D.DispCnt >> 20) & 0x3));
                sp.TileStride = (width >> 3) * 32;
                if (a[0] & (1 << 13)) sp.TileStride <<= 1;
            } else {
                sp.TileOffset = tilenum << 5;
                sp.TileStride = 32 * 32;
            }
            if (a[0] & (1 << 13)) {
                sp.Type = 1;
                sp.PalOffset = (GPU2D.DispCnt & (1 << 31)) ? (1 + (a[2] >> 12)) : 0;
            } else {
                sp.Type = 0;
                sp.PalOffset = (a[2] >> 12) << 4;
            }
        }
        NumSprites++;
        if (sp.Mosaic && GPU2D.OBJMosaicSize[0] > 0) SpriteUseMosaic = true;
    }
}

void MetalRenderer2D::UpdateCompositorConfig() {
    for (int i = 0; i < 4; i++)
        CompositorConfig.uBGPrio[i] = (LayerEnable & (1 << i)) ? (BGCnt[i] & 0x3) : -1;
    CompositorConfig.uEnableOBJ = !!(LayerEnable & (1 << 4));
    CompositorConfig.uEnable3D = !!(DispCnt & (1 << 3));
    CompositorConfig.uBlendCnt = BlendCnt;
    CompositorConfig.uBlendEffect = (BlendCnt >> 6) & 0x3;
    CompositorConfig.uBlendCoef[0] = EVA;
    CompositorConfig.uBlendCoef[1] = EVB;
    CompositorConfig.uBlendCoef[2] = EVY;
}

void MetalRenderer2D::PrerenderSprites() {
    M->spritePreVerts.clear();
    for (int i = 0; i < NumSprites; i++) {
        if (SpriteConfig.uOAM[i].Type >= 3) continue;
        const int16_t si = static_cast<int16_t>(i);
        M->spritePreVerts.push_back({0, 1, si, 0});
        M->spritePreVerts.push_back({1, 0, si, 0});
        M->spritePreVerts.push_back({1, 1, si, 0});
        M->spritePreVerts.push_back({0, 1, si, 0});
        M->spritePreVerts.push_back({0, 0, si, 0});
        M->spritePreVerts.push_back({1, 0, si, 0});
    }
    if (M->spritePreVerts.empty()) return;

    const auto preVertSlice = ntr::mtl::alloc_transient(
        M->spritePreVerts.data(), M->spritePreVerts.size() * sizeof(SpritePreVert));
    const auto spriteCfgSlice = ntr::mtl::alloc_transient(
        &SpriteConfig, offsetof(sSpriteConfig, uOAM) + size_t(NumSprites) * sizeof(SpriteConfig.uOAM[0]));

    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb || !preVertSlice.buffer || !spriteCfgSlice.buffer) return;
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = M->spriteTex;
    rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;

    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    [enc setViewport:(MTLViewport){0, 0, 1024, 512, 0, 1}];
    [enc setRenderPipelineState:shared2d().psoSpritePre];
    [enc setDepthStencilState:shared2d().dssNoDepth];
    [enc setVertexBuffer:preVertSlice.buffer offset:preVertSlice.offset atIndex:0];
    [enc setVertexBuffer:spriteCfgSlice.buffer offset:spriteCfgSlice.offset atIndex:1];
    [enc setFragmentBuffer:spriteCfgSlice.buffer offset:spriteCfgSlice.offset atIndex:1];
    [enc setFragmentTexture:M->vramOBJ atIndex:0];
    [enc setFragmentTexture:M->palOBJ atIndex:1];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:M->spritePreVerts.size()];
    [enc endEncoding];
}

void MetalRenderer2D::PrerenderLayer(int layer) {
    auto& cfg = LayerConfig.uBGConfig[layer];
    if (cfg.Type >= 6) return;

    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;
    id<MTLTexture> target = M->allBGLayers[BGLayerIdx[layer]];
    if (!target) return;

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = target;
    rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;

    const auto layerCfgSlice = ntr::mtl::alloc_transient(&LayerConfig, sizeof(LayerConfig));
    if (!layerCfgSlice.buffer) return;

    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    [enc setViewport:(MTLViewport){0, 0, double(cfg.Size[0]), double(cfg.Size[1]), 0, 1}];
    [enc setRenderPipelineState:shared2d().psoLayerPre];
    [enc setDepthStencilState:shared2d().dssNoDepth];
    [enc setVertexBuffer:layerCfgSlice.buffer offset:layerCfgSlice.offset atIndex:0];
    [enc setVertexBytes:&layer length:sizeof(layer) atIndex:1];
    [enc setFragmentBuffer:layerCfgSlice.buffer offset:layerCfgSlice.offset atIndex:0];
    [enc setFragmentBytes:&layer length:sizeof(layer) atIndex:1];
    [enc setFragmentTexture:M->vramBG atIndex:0];
    [enc setFragmentTexture:M->palBG atIndex:1];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    [enc endEncoding];
}

void MetalRenderer2D::DoRenderSprites(int line) {
    int ystart = LastSpriteLine;
    int yend = line;
    if (ystart >= yend) return;

    const auto mosaicSlice = ntr::mtl::alloc_transient(SpriteMosaicLine, sizeof(SpriteMosaicLine));

    // Upload HD art sheet if changed.
    Shared2D& s = shared2d();
    if (FfccHdArt != s.hdArtOf) {
        s.hdArtOf = FfccHdArt;
        s.hdArtTex = nil;
        if (FfccHdArt && FfccHdArt->rgba && FfccHdArt->width > 0 && FfccHdArt->height > 0) {
            s.hdArtTex = ntr::mtl::make_upload_texture_2d(FfccHdArt->width, FfccHdArt->height, MTLPixelFormatRGBA8Unorm);
            ntr::mtl::upload_texture_2d(s.hdArtTex, 0, 0, FfccHdArt->width, FfccHdArt->height,
                                        FfccHdArt->rgba, size_t(FfccHdArt->width) * 4);
        }
    }

    int hdAt[128] = {};
    if (FfccHdSprites && FfccHdArt && s.hdArtTex) {
        u8* objVram = nullptr;
        u32 objMask = 0;
        GPU2D.GetOBJVRAM(objVram, objMask);
        const u16* objPal = reinterpret_cast<const u16*>(&GPU.Palette[GPU2D.Num ? 0x600 : 0x200]);
        mtl_hud::match_hd_art(SpriteConfig.uOAM, NumSprites, objVram, objMask, objPal,
                              SpriteUseMosaic, *FfccHdArt, hdAt);
    }
    const auto hdAtSlice = ntr::mtl::alloc_transient(hdAt, sizeof(hdAt));
    const auto spriteCfgSlice = ntr::mtl::alloc_transient(
        &SpriteConfig, offsetof(sSpriteConfig, uOAM) + size_t(NumSprites) * sizeof(SpriteConfig.uOAM[0]));

    // Clear once at scanline 0 so mid-frame OAM splits preserve earlier bands.
    const bool fullClear = (ystart == 0);
    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = M->objLayerTex;
    rp.colorAttachments[0].slice = 0;
    rp.colorAttachments[0].loadAction = fullClear ? MTLLoadActionClear : MTLLoadActionLoad;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[1].texture = M->objLayerTex;
    rp.colorAttachments[1].slice = 1;
    rp.colorAttachments[1].loadAction = fullClear ? MTLLoadActionClear : MTLLoadActionLoad;
    rp.colorAttachments[1].clearColor = MTLClearColorMake(0, 0, 0, 0);
    rp.colorAttachments[1].storeAction = MTLStoreActionStore;
    rp.depthAttachment.texture = M->objDepthTex;
    rp.depthAttachment.loadAction = fullClear ? MTLLoadActionClear : MTLLoadActionLoad;
    rp.depthAttachment.clearDepth = 1.0;
    rp.depthAttachment.storeAction = MTLStoreActionStore;

    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    [enc setViewport:(MTLViewport){0, 0, double(ScreenW), double(ScreenH), 0, 1}];
    [enc setScissorRect:(MTLScissorRect){0, static_cast<NSUInteger>(ystart * ScaleFactor),
                                         static_cast<NSUInteger>(ScreenW),
                                         static_cast<NSUInteger>((yend - ystart) * ScaleFactor)}];

    auto encodePass = [&](id<MTLRenderPipelineState> pso, id<MTLDepthStencilState> dss, bool window, int trans) {
        M->spriteVerts.clear();
        RenderSprites(window, ystart, yend);
        if (M->spriteVerts.empty()) return;

        size_t count = std::min<size_t>(M->spriteVerts.size(), kMaxSpriteVerts);
        const auto vertSlice = ntr::mtl::alloc_transient(M->spriteVerts.data(), count * sizeof(SpriteVert));
        const auto hudSlice = ntr::mtl::alloc_transient(M->hudData, sizeof(M->hudData));

        SpriteParams sp{
            (ScreenW / std::max(ScaleFactor, 1) - 256) / 2,
            trans,
            FfccHdArt ? float(FfccHdArt->up) : 1.0f,
            0
        };
        [enc setRenderPipelineState:pso];
        [enc setDepthStencilState:dss];
        [enc setVertexBuffer:vertSlice.buffer offset:vertSlice.offset atIndex:0];
        [enc setVertexBuffer:spriteCfgSlice.buffer offset:spriteCfgSlice.offset atIndex:1];
        [enc setVertexBytes:&sp length:sizeof(sp) atIndex:2];
        [enc setVertexBuffer:hudSlice.buffer offset:hudSlice.offset atIndex:3];
        [enc setVertexBuffer:hdAtSlice.buffer offset:hdAtSlice.offset atIndex:4];
        [enc setFragmentBytes:&sp length:sizeof(sp) atIndex:2];
        [enc setFragmentBuffer:mosaicSlice.buffer offset:mosaicSlice.offset atIndex:3];
        [enc setFragmentTexture:M->spriteTex atIndex:0];
        id<MTLTexture> c128 = ntr::mtl::lookup_texture(Parent.CaptureOutput128Handle());
        id<MTLTexture> c256 = ntr::mtl::lookup_texture(Parent.CaptureOutput256Handle());
        [enc setFragmentTexture:c128 ? c128 : s.dummyArray atIndex:1];
        [enc setFragmentTexture:c256 ? c256 : s.dummyArray atIndex:2];
        [enc setFragmentTexture:s.hdArtTex ? s.hdArtTex : s.dummy2D atIndex:3];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:count];
    };

    if (SpriteUseMosaic) encodePass(s.psoSpriteTrans, s.dssNoDepth, false, 1);
    encodePass(s.psoSpriteWin, s.dssNoDepth, true, 0);
    encodePass(s.psoSpriteOpaque, s.dssSpriteLess, false, 0);
    [enc endEncoding];
}

void MetalRenderer2D::RenderSprites(bool window, int ystart, int yend) {
    if (window && !(GPU2D.DispCnt & (1 << 15))) return;

    mtl_hud::LayoutOutput layout;
    if (GPU2D.Num == 0 && !window) {
        const mtl_hud::LayoutParams params{
            FfccWideExtra, FfccHudEdges, FfccHudScale, FfccHudSides,
            FfccHudProfile, FfccHudEdgeMid, FfccHudColumnIn, FfccFullBars, FfccHudSeen
        };
        mtl_hud::compute_hud_layout(SpriteConfig.uOAM, NumSprites, window, params, layout);
        ph_veil = layout.veil;
        FfccHudSeen = layout.hudSeen;
        FfccHudMovedCount = layout.movedCount;
        std::memcpy(FfccHudMoved, layout.moved, sizeof(layout.moved));
        std::memcpy(ffcc_text_hud, layout.textHud, sizeof(ffcc_text_hud));
        std::memcpy(ffcc_text_rect, layout.textRect, sizeof(ffcc_text_rect));
    } else {
        for (int i = 0; i < 128; i++) {
            layout.hud[i][0] = layout.hud[i][1] = layout.hud[i][2] = 0.0f;
            layout.hud[i][3] = 1.0f;
        }
    }
    std::memcpy(M->hudData, layout.hud, sizeof(layout.hud));

    auto pushQuad = [&](s32 x0, s32 y0, s32 x1, s32 y1, int idx) {
        const int16_t si = static_cast<int16_t>(idx);
        M->spriteVerts.push_back({static_cast<int16_t>(x0), static_cast<int16_t>(y1), 0, 1, si, 0});
        M->spriteVerts.push_back({static_cast<int16_t>(x1), static_cast<int16_t>(y0), 1, 0, si, 0});
        M->spriteVerts.push_back({static_cast<int16_t>(x1), static_cast<int16_t>(y1), 1, 1, si, 0});
        M->spriteVerts.push_back({static_cast<int16_t>(x0), static_cast<int16_t>(y1), 0, 1, si, 0});
        M->spriteVerts.push_back({static_cast<int16_t>(x0), static_cast<int16_t>(y0), 0, 0, si, 0});
        M->spriteVerts.push_back({static_cast<int16_t>(x1), static_cast<int16_t>(y0), 1, 0, si, 0});
    };

    for (int i = 0; i < NumSprites; i++) {
        auto& sp = SpriteConfig.uOAM[i];
        if ((sp.OBJMode == 2) != window) continue;
        s32 xpos = sp.Position[0], ypos = sp.Position[1];
        s32 bw = sp.BoundSize[0], bh = sp.BoundSize[1];
        if (ypos + bh > ystart && ypos < yend) pushQuad(xpos, ypos, xpos + bw, ypos + bh, i);
        if ((ypos & 0xFF) + bh > ystart && (ypos & 0xFF) < yend) {
            s32 y = ypos & 0xFF;
            pushQuad(xpos, y, xpos + bw, y + bh, i);
        }
    }
    for (int k = 0; k < layout.copyCount && !window; k++) {
        const auto& c = layout.copies[k];
        if (c.y1 > ystart && c.y0 < yend) pushQuad(c.x0, c.y0, c.x1, c.y1, c.sprite);
    }
}

void MetalRenderer2D::RenderScreen(int ystart, int yend) {
    if (ystart >= yend) return;
    id<MTLTexture> outTex = ntr::mtl::lookup_texture(OutputHandle);
    if (!outTex) return;
    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;

    const bool fullBand = (ystart == 0 && yend >= 192);
    auto clearColorFor = [&](int jobMask) -> MTLClearColor {
        if (jobMask >= 0 && !(jobMask & 0x20)) return MTLClearColorMake(0, 0, 0, 0);
        if (!UnitEnabled) return GPU2D.Num ? MTLClearColorMake(1, 1, 1, 1) : MTLClearColorMake(0, 0, 0, 1);
        return MTLClearColorMake(1, 1, 1, 1);
    };

    if (ForcedBlank || !UnitEnabled) {
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = outTex;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = clearColorFor(-1);
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc endEncoding];

        for (int k = 0; k < FfccLayerJobCount && k < 16; k++) {
            if (FfccLayerJobEngine[k] != int(GPU2D.Num)) continue;
            id<MTLTexture> jt = job_target(k, ScreenW, ScreenH);
            MTLRenderPassDescriptor* jrp = [MTLRenderPassDescriptor renderPassDescriptor];
            jrp.colorAttachments[0].texture = jt;
            jrp.colorAttachments[0].loadAction = MTLLoadActionClear;
            jrp.colorAttachments[0].clearColor = clearColorFor(FfccLayerJobMask[k]);
            jrp.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> jenc = [cb renderCommandEncoderWithDescriptor:jrp];
            [jenc endEncoding];
            if (yend >= 192) FfccLayerJobDone[k] = 1;
        }
        return;
    }

    UpdateCompositorConfig();
    const auto layerCfgSlice = ntr::mtl::alloc_transient(&LayerConfig, sizeof(LayerConfig));
    const auto scanCfgSlice = ntr::mtl::alloc_transient(&ScanlineConfig, sizeof(ScanlineConfig));
    const auto compCfgSlice = ntr::mtl::alloc_transient(&CompositorConfig, sizeof(CompositorConfig));

    Shared2D& s = shared2d();
    id<MTLTexture> bgTex[4];
    for (int i = 0; i < 4; i++) {
        if (i == 0 && (DispCnt & (1 << 3)))
            bgTex[i] = ntr::mtl::lookup_texture(Parent.OutputTex3DHandle());
        else
            bgTex[i] = M->allBGLayers[BGLayerIdx[i]];
        if (!bgTex[i]) bgTex[i] = s.dummy2D;
    }
    id<MTLTexture> c128 = ntr::mtl::lookup_texture(Parent.CaptureOutput128Handle());
    id<MTLTexture> c256 = ntr::mtl::lookup_texture(Parent.CaptureOutput256Handle());
    if (!c128) c128 = s.dummyArray;
    if (!c256) c256 = s.dummyArray;

    CompositorParams cp{};
    cp.uScaleFactor = ScaleFactor;
    cp.uExtra = (ScreenW / std::max(ScaleFactor, 1) - 256) / 2;
    cp.uVeil = (GPU2D.Num == 0 && FfccWideExtra && ph_veil) ? 1 : 0;
    cp.uVeilEven = (GPU2D.Num == 0 && FfccVeilEven && ph_veil) ? 1 : 0;
    cp.uWideScene = (GPU2D.Num == 0 && FfccWideExtra && ffcc_seam_k < 0 &&
                     ((ffcc_wide_scene > 0 && ffcc_wide_block == 0) ||
                      (FfccIrisShown[0] == 0 && FfccIrisShown[1] == 256 && (GPU2D.DispCnt & (1 << 3))))) ? 1 : 0;
    cp.uIris[0] = (GPU2D.Num == 0) ? FfccIrisShown[0] : 0;
    cp.uIris[1] = (GPU2D.Num == 0) ? FfccIrisShown[1] : 0;
    std::memcpy(cp.uTextHud, ffcc_text_hud, sizeof(cp.uTextHud));
    std::memcpy(cp.uTextRect, (GPU2D.Num == 0) ? ffcc_text_rect : ffcc_text_none, sizeof(cp.uTextRect));

    auto drawInto = [&](id<MTLTexture> target, int slice, int job) {
        cp.uJob = job;
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = target;
        rp.colorAttachments[0].slice = slice;
        rp.colorAttachments[0].loadAction = fullBand ? MTLLoadActionDontCare : MTLLoadActionLoad;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc setViewport:(MTLViewport){0, 0, double(ScreenW), double(ScreenH), 0, 1}];
        [enc setScissorRect:(MTLScissorRect){0, static_cast<NSUInteger>(ystart * ScaleFactor),
                                             static_cast<NSUInteger>(ScreenW),
                                             static_cast<NSUInteger>((yend - ystart) * ScaleFactor)}];
        [enc setRenderPipelineState:s.psoCompositor];
        [enc setDepthStencilState:s.dssNoDepth];
        [enc setVertexBytes:&cp length:sizeof(cp) atIndex:0];
        [enc setFragmentBytes:&cp length:sizeof(cp) atIndex:0];
        [enc setFragmentBuffer:layerCfgSlice.buffer offset:layerCfgSlice.offset atIndex:1];
        [enc setFragmentBuffer:scanCfgSlice.buffer offset:scanCfgSlice.offset atIndex:2];
        [enc setFragmentBuffer:compCfgSlice.buffer offset:compCfgSlice.offset atIndex:3];
        for (int i = 0; i < 4; i++) [enc setFragmentTexture:bgTex[i] atIndex:i];
        [enc setFragmentTexture:M->objLayerTex atIndex:4];
        [enc setFragmentTexture:c128 atIndex:5];
        [enc setFragmentTexture:c256 atIndex:6];
        [enc setFragmentTexture:s.mosaicTex atIndex:7];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        [enc endEncoding];
    };

    const bool unseen = (GPU2D.Num == 0 && FfccOwed3D && !FfccShown3D);
    if (!unseen) drawInto(outTex, 0, 0);

    for (int k = 0; k < FfccLayerJobCount && k < 16; k++) {
        if (FfccLayerJobEngine[k] != int(GPU2D.Num)) continue;
        id<MTLTexture> jt = job_target(k, ScreenW, ScreenH);
        drawInto(jt, 0, (FfccLayerJobMask[k] & 0x7F) | 0x80);
        if (yend >= 192) FfccLayerJobDone[k] = 1;
    }
}

void MetalRenderer2D::DrawSprites(u32 line) {
    u32 oammask = 1u << GPU2D.Num;
    bool dirty = false;
    bool screenon = IsScreenOn();
    SpriteMosaicLine[line] = GPU2D.OBJMosaicLine;

    u32 dispcnt_diff = GPU2D.DispCnt ^ SpriteDispCnt;
    SpriteDispCnt = GPU2D.DispCnt;
    if (dispcnt_diff & 0x80F000F0) dirty = true;

    NonStupidBitField<512> objDirty;
    if (screenon) {
        if (GPU2D.Num == 0) {
            objDirty = GPU.VRAMDirty_AOBJ.DeriveState(GPU.VRAMMap_AOBJ, GPU);
            GPU.MakeVRAMFlat_AOBJCoherent(objDirty);
        } else {
            auto _objDirty = GPU.VRAMDirty_BOBJ.DeriveState(GPU.VRAMMap_BOBJ, GPU);
            GPU.MakeVRAMFlat_BOBJCoherent(_objDirty);
            std::memcpy(objDirty.Data, _objDirty.Data, 256 >> 3);
        }
    }

    u8* vram = nullptr; u32 mask = 0;
    GPU2D.GetOBJVRAM(vram, mask);
    int texlen = (GPU2D.Num ? 256 : 512) >> 6;
    for (int i = 0; i < texlen;) {
        if (!objDirty.Data[i]) { i++; continue; }
        int start = i * 32;
        while (++i < texlen && objDirty.Data[i]) {}
        int end = i * 32;
        ntr::mtl::upload_texture_2d(M->vramOBJ, 0, start, 1024, end - start, &vram[start * 1024], 1024);
        dirty = true;
    }

    if ((GPU.OAMDirty & oammask) || SpriteConfigDirty) {
        std::memcpy(OAM, &GPU.OAM[GPU2D.Num ? 0x400 : 0], 0x400);
        GPU.OAMDirty &= ~oammask;
        SpriteConfigDirty = false;
        dirty = true;
    }
    if (dirty) SpriteDirty = true;
}

}  // namespace melonDS
