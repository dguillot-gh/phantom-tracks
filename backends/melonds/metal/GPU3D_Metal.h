#pragma once

#include <memory>

#include "GPU3D.h"
#include "GPU3D_TexcacheMetal.h"

namespace melonDS {

class MetalRenderer;

class MetalRenderer3D : public Renderer3D {
public:
    MetalRenderer3D(melonDS::GPU3D& gpu3D, MetalRenderer& parent) noexcept;
    ~MetalRenderer3D() override;

    bool Init() override;
    void Reset() override;

    void SetRenderSettings(int scale, bool betterpolygons) noexcept;
    void SetBetterPolygons(bool betterpolygons) noexcept { SetRenderSettings(ScaleFactor, betterpolygons); }
    void SetScaleFactor(int scale) noexcept { SetRenderSettings(scale, BetterPolygons); }
    [[nodiscard]] bool GetBetterPolygons() const noexcept { return BetterPolygons; }
    [[nodiscard]] int GetScaleFactor() const noexcept { return ScaleFactor; }

    void RenderFrame() override;
    u32* GetLine(int line) override { return nullptr; }

    // Clean accessors for MetalRenderer, GlBetween, and lighting hooks (no private-member hacks).
    unsigned ColorTextureHandle() const noexcept { return ColorBufferHandle; }
    unsigned DepthTextureHandle() const noexcept { return DepthBufferHandle; }
    unsigned AttrTextureHandle() const noexcept { return AttrBufferHandle; }
    int ScreenWidth() const noexcept { return ScreenW; }
    int ScreenHeight() const noexcept { return ScreenH; }
    int Scale() const noexcept { return ScaleFactor; }
    void SetColorTextureOverride(unsigned handle) noexcept { ColorOverrideHandle = handle; }
    bool LookupTexture(u32 texparam, u32 texpal, unsigned* texture, u32* layer);

private:
    struct Impl;
    std::unique_ptr<Impl> M;

    struct RendererPolygon {
        Polygon* PolyData {};
        u32 NumIndices {};
        u32 IndicesOffset {};
        bool IsLines {};
        u32 NumEdgeIndices {};
        u32 EdgeIndicesOffset {};
        u32 RenderKey {};
        unsigned TexID {};
        u32 TexRepeat {};
    };

    void SetupPolygon(RendererPolygon* rp, Polygon* polygon) const;
    u32* SetupVertex(const Polygon* poly, int vid, const Vertex* vtx, u32 vtxattr, u32 texlayer, u32* vptr) const;
    void BuildPolygons(RendererPolygon* polygons, int npolys, int captureinfo[16]);
    void EnsureDofTargets();
    void EnsureRenderTargets();
    void ReleaseRenderTargets();

    MetalRenderer& Parent;
    TexcacheMetal Texcache;

    RendererPolygon PolygonList[2048] {};
    bool TexEnable {};

    struct Config3D {
        float uScreenSize[2];
        u32 uDispCnt;
        u32 _pad0;
        float uToonColors[32][4];
        float uEdgeColors[8][4];
        float uFogColor[4];
        float uFogDensity[34][4];
        u32 uFogOffset;
        u32 uFogShift;
        u32 _pad1[2];
    } ShaderConfig {};

    int NumFinalPolys {}, NumOpaqueFinalPolys {};

    u32* ClearBitmap[2] {};
    u8 ClearBitmapDirty {};

    u32 VertexBuffer[10240 * 7] {};
    u32 NumVertices {};
    u16 IndexBuffer[2048 * 40] {};
    u32 NumIndices {}, NumEdgeIndices {};
    static constexpr u32 kEdgeIndicesOffset = 2048 * 30;

    int ScaleFactor {};
    bool BetterPolygons {};
    int ScreenW {}, ScreenH {};

    unsigned ColorBufferHandle {};
    unsigned DepthBufferHandle {};
    unsigned AttrBufferHandle {};
    unsigned ColorOverrideHandle {};
    unsigned DofDepthHandle {};
    unsigned DofAlphaHandle {};
    int DofW {}, DofH {};
    bool DofFresh {};
};

}  // namespace melonDS
