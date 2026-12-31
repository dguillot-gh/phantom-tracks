#pragma once

#include <memory>

#include "GPU2D.h"

namespace melonDS {

class MetalRenderer;

class MetalRenderer2D : public Renderer2D {
public:
    MetalRenderer2D(melonDS::GPU2D& gpu2D, MetalRenderer& parent);
    ~MetalRenderer2D() override;

    bool Init() override;
    void Reset() override;

    void PostSavestate();
    void SetScaleFactor(int scale);

    void DrawScanline(u32 line) override;
    void DrawSprites(u32 line) override;
    void VBlank() override;
    void VBlankEnd() override;

    // Public for MetalRenderer and GlBetween.
    void RenderScreen(int ystart, int yend);
    unsigned OutputTextureHandle() const noexcept { return OutputHandle; }

    struct sLayerConfig {
        u32 uVRAMMask;
        u32 _pad0[3];
        struct sBGConfig {
            s32 Size[2];
            s32 Type;
            s32 PalOffset;
            s32 TileOffset;
            s32 MapOffset;
            s32 Clamp;
            s32 _pad0;
        } uBGConfig[4];
    };

    struct sSpriteConfig {
        s32 uVRAMMask;
        s32 _pad0[3];
        s32 uRotscale[32][4];
        struct sOAM {
            s32 Position[2];
            s32 Flip[2];
            s32 Size[2];
            s32 BoundSize[2];
            u32 OBJMode;
            u32 Type;
            u32 PalOffset;
            u32 TileOffset;
            u32 TileStride;
            s32 Rotscale;
            u32 BGPrio;
            u32 Mosaic;
        } uOAM[128];
    };

    struct sScanlineConfig {
        struct sScanline {
            s32 BGOffset[4][4];
            s32 BGRotscale[2][4];
            u32 BackColor;
            u32 WinRegs;
            s32 WinMask;
            s32 _pad0;
            s32 WinPos[4];
            u32 BGMosaicEnable[4];
            s32 MosaicSize[4];
        } uScanline[192];
    };

    struct sCompositorConfig {
        s32 uBGPrio[4];
        u32 uEnableOBJ;
        u32 uEnable3D;
        u32 uBlendCnt;
        u32 uBlendEffect;
        s32 uBlendCoef[4];
    };

    struct Impl;

private:
    friend class MetalRenderer;
    std::unique_ptr<Impl> M;
    MetalRenderer& Parent;

    int ScaleFactor {};
    int ScreenW {}, ScreenH {};
    unsigned OutputHandle {};

    const u8 BGBaseIndex[4][4] = {
        {2, 10, 6, 14},
        {0, 4, 16, 20},
        {0, 4, 12, 16},
        {18, 19, 12, 16},
    };

    sLayerConfig LayerConfig {};
    sSpriteConfig SpriteConfig {};
    sScanlineConfig ScanlineConfig {};
    s32 SpriteMosaicLine[192] {};
    sCompositorConfig CompositorConfig {};

    int NumSprites {};
    bool SpriteUseMosaic {};
    int LastLine {};
    bool UnitEnabled {};
    u32 DispCnt {};
    u8 LayerEnable {};
    u8 OBJEnable {};
    u8 ForcedBlank {};
    u16 BGCnt[4] {};
    u16 BlendCnt {};
    u8 EVA {}, EVB {}, EVY {};
    u32 BGVRAMRange[4][4] {};
    int BGLayerIdx[4] {};
    bool LayerConfigDirty {};
    int LastSpriteLine {};
    u16 OAM[512] {};
    u32 SpriteDispCnt {};
    bool SpriteConfigDirty {};
    bool SpriteDirty {};
    u16 TempPalBuffer[256 * (1 + (4 * 16))] {};

    bool IsScreenOn();
    void UpdateAndRender(int line);
    void UpdateScanlineConfig(int line);
    void UpdateLayerConfig();
    void UpdateOAM(int ystart, int yend);
    void UpdateCompositorConfig();
    void PrerenderSprites();
    void PrerenderLayer(int layer);
    void DoRenderSprites(int line);
    void RenderSprites(bool window, int ystart, int yend);
    void EnsureSizeTargets();
};

}  // namespace melonDS
