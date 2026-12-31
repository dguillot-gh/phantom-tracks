#pragma once

#include <memory>

#include "GPU.h"
#include "GPU2D_Metal.h"
#include "GPU3D_Metal.h"

namespace melonDS {

class MetalRenderer : public Renderer {
public:
    explicit MetalRenderer(melonDS::NDS& nds);
    ~MetalRenderer() override;

    bool Init() override;
    void Reset() override;
    void Stop() override;
    void PostSavestate() override;

    void SetRenderSettings(RendererSettings& settings) override;
    void DrawScanline(u32 line) override;
    void DrawSprites(u32 line) override;
    void VBlank() override;
    void VBlankEnd() override;

    void AllocCapture(u32 bank, u32 start, u32 len) override;
    void SyncVRAMCapture(u32 bank, u32 start, u32 len, bool complete) override;

    bool GetFramebuffers(void** top, void** bottom) override;

    // Clean accessors for MetalRenderer2D, MetalRenderer3D, and GlBetween.
    unsigned OutputTex3DHandle() const noexcept { return OutputTex3D; }
    void SetOutputTex3DHandle(unsigned handle) noexcept { OutputTex3D = handle; }
    unsigned CaptureOutput128Handle() const noexcept { return CaptureOutput128; }
    unsigned CaptureOutput256Handle() const noexcept { return CaptureOutput256; }
    MetalRenderer2D& Renderer2DA() noexcept { return static_cast<MetalRenderer2D&>(*Rend2D_A); }
    MetalRenderer3D& Renderer3D() noexcept { return static_cast<MetalRenderer3D&>(*Rend3D); }
    int GetBackBuffer() const noexcept { return BackBuffer; }
    unsigned OutputFrameHandle(int idx) const noexcept { return FPOutputHandle[idx & 1]; }

    void RenderScreen(int ystart, int yend, unsigned target_override = 0);

    struct sFinalPassConfig {
        u32 uScreenSwap[192];
        u32 uScaleFactor;
        u32 uAuxLayer;
        u32 uDispModeA;
        u32 uDispModeB;
        u32 uBrightModeA;
        u32 uBrightModeB;
        u32 uBrightFactorA;
        u32 uBrightFactorB;
        float uAuxColorFactor;
        s32 uExtra;
        u32 _pad0[2];
    };

    struct sCaptureConfig {
        float uInvCaptureSize[2];
        u32 uSrcALayer;
        u32 uSrcBLayer;
        u32 uSrcBOffset;
        u32 uDstMode;
        u32 uBlendFactors[2];
        float uSrcAOffset[192];
        float uSrcBColorFactor;
        s32 uExtra;
        s32 uInputAWidth;
        u32 _pad0;
    };

    struct Impl;

private:
    friend class MetalRenderer2D;
    friend class MetalRenderer3D;

    std::unique_ptr<Impl> M;

    int ScaleFactor {};
    int ScreenW {}, ScreenH {};

    unsigned OutputTex3D {};
    unsigned CaptureOutput128 {};
    unsigned CaptureOutput256 {};
    unsigned FPOutputHandle[2] {};

    sFinalPassConfig FinalPassConfig {};
    sCaptureConfig CaptureConfig {};

    u16* AuxInputBuffer[2] {};
    u8 AuxUsageMask {};

    u32 DispCntA {}, DispCntB {};
    u16 MasterBrightnessA {}, MasterBrightnessB {};
    u32 CaptureCnt {};

    bool NeedPartialRender {};
    int LastLine {};
    int LastCapLine {};
    int Aux0VRAMCap {};

    void SetScaleFactor(int scale);
    void DoCapture(int ystart, int yend);
    void DownscaleCapture(int width, int height, int layer);
};

}  // namespace melonDS
