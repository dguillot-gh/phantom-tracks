// Metal Shading Language source for melonDS's 2D hardware renderer.
// Coordinate convention: top-down DS rows (y=0 -> NDC y=+1) and Metal depth [0, 1].
#pragma once

namespace melonDS::mtl2d {

constexpr const char* k2DShadersMSL = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct BGConfig {
    int2 Size;
    int  Type;
    int  PalOffset;
    int  TileOffset;
    int  MapOffset;
    int  Clamp;
    int  _pad0;
};

struct LayerConfigUBO {
    int      uVRAMMask;
    int      _pad0[3];
    BGConfig uBGConfig[4];
};

struct OAMEntry {
    int2 Position;
    int2 Flip;
    int2 Size;
    int2 BoundSize;
    uint OBJMode;
    uint Type;
    uint PalOffset;
    uint TileOffset;
    uint TileStride;
    int  Rotscale;
    uint BGPrio;
    uint Mosaic;
};

struct SpriteConfigUBO {
    int      uVRAMMask;
    int      _pad0[3];
    int4     uRotscale[32];
    OAMEntry uOAM[128];
};

struct ScanlineEntry {
    int4 BGOffset[4];   // .xy used
    int4 BGRotscale[2];
    uint BackColor;
    uint WinRegs;
    int  WinMask;
    int  _pad0;
    int4 WinPos;
    uint4 BGMosaicEnable;
    int4 MosaicSize;
};

struct ScanlineConfigUBO {
    ScanlineEntry uScanline[192];
};

struct CompositorConfigUBO {
    int4 uBGPrio;
    uint uEnableOBJ;
    uint uEnable3D;
    uint uBlendCnt;
    uint uBlendEffect;
    int4 uBlendCoef;
};

struct CompositorParams {
    int    uScaleFactor;
    int    uExtra;
    int    uJob;
    int    uVeil;
    int    uVeilEven;
    int    uWideScene;
    int2   uIris;
    float4 uTextHud;
    float4 uTextRect;
};

struct SpriteParams {
    int   uExtra;
    int   uRenderTransparent;
    float uHdArtUp;
    int   _pad;
};

struct SpritePreVert {
    short2 pos;
    short  spriteIdx;
    short  _pad;
};

struct SpriteVert {
    short2 pos;
    short2 tc;
    short  spriteIdx;
    short  _pad;
};

// ---------------- Shared VRAM / Palette helpers ----------------
static inline float4 decode_bgr555(uint col) {
    float r = float((col << 1) & 0x3Eu) / 63.0;
    float g = float((col >> 4) & 0x3Eu) / 63.0;
    float b = float((col >> 9) & 0x3Eu) / 63.0;
    float a = float((col >> 15) & 1u);
    return float4(r, g, b, a);
}

static inline float4 get_pal_entry(texture2d<uint> palTex, int pal, int id) {
    uint raw = palTex.read(uint2(uint(id), uint(pal))).r;
    float4 col = decode_bgr555(raw);
    col.g += col.a * (1.0 / 63.0);
    return col;
}

static inline int vram_read8(texture2d<uint> vramTex, int vramMask, int addr) {
    uint2 coord = uint2(uint(addr & 0x3FF), uint((addr >> 10) & vramMask));
    return int(vramTex.read(coord).r);
}

static inline int vram_read16(texture2d<uint> vramTex, int vramMask, int addr) {
    int lo = vram_read8(vramTex, vramMask, addr);
    int hi = vram_read8(vramTex, vramMask, addr + 1);
    return lo | (hi << 8);
}

// ---------------- 2DLayerPre ----------------
struct LayerPreOut {
    float4 pos [[position]];
    float2 fTexcoord;
};

vertex LayerPreOut layer_pre_vs(
    uint vid [[vertex_id]],
    constant LayerConfigUBO& cfg [[buffer(0)]],
    constant int& curBG [[buffer(1)]])
{
    constexpr float2 pts[6] = {
        float2(0.0, 1.0), float2(1.0, 0.0), float2(1.0, 1.0),
        float2(0.0, 1.0), float2(0.0, 0.0), float2(1.0, 0.0)
    };
    float2 uv = pts[vid];
    LayerPreOut out;
    out.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    out.fTexcoord = uv * float2(cfg.uBGConfig[curBG].Size);
    return out;
}

fragment float4 layer_pre_fs(
    LayerPreOut in [[stage_in]],
    constant LayerConfigUBO& cfg [[buffer(0)]],
    constant int& curBG [[buffer(1)]],
    texture2d<uint> vramTex [[texture(0)]],
    texture2d<uint> palTex [[texture(1)]])
{
    BGConfig bg = cfg.uBGConfig[curBG];
    int2 coord = clamp(int2(in.fTexcoord), int2(0), bg.Size - 1);
    float4 ret = float4(0.0);

    if (bg.Type == 0) {
        int mapoffset = bg.MapOffset + (((coord.x >> 3) & 0x1F) << 1) + (((coord.y >> 3) & 0x1F) << 6);
        if (bg.Size.y == 512) {
            if (bg.Size.x == 512)
                mapoffset += (((coord.x >> 8) & 1) << 11) + (((coord.y >> 8) & 1) << 12);
            else
                mapoffset += (((coord.y >> 8) & 1) << 11);
        } else if (bg.Size.x == 512) {
            mapoffset += (((coord.x >> 8) & 1) << 11);
        }
        int mapval = vram_read16(vramTex, cfg.uVRAMMask, mapoffset);
        int tileoffset = (bg.TileOffset << 1) + ((mapval & 0x3FF) << 6);
        tileoffset += (mapval & (1 << 10)) ? (7 - (coord.x & 7)) : (coord.x & 7);
        tileoffset += ((mapval & (1 << 11)) ? (7 - (coord.y & 7)) : (coord.y & 7)) << 3;
        int col = vram_read8(vramTex, cfg.uVRAMMask, tileoffset >> 1);
        col = (tileoffset & 1) ? (col >> 4) : (col & 0xF);
        col += (mapval >> 12) << 4;
        ret = get_pal_entry(palTex, bg.PalOffset, col);
        ret.a = ((col & 0xF) == 0) ? 0.0 : 1.0;
    } else if (bg.Type == 1) {
        int mapoffset = bg.MapOffset + (((coord.x >> 3) & 0x1F) << 1) + (((coord.y >> 3) & 0x1F) << 6);
        if (bg.Size.y == 512) {
            if (bg.Size.x == 512)
                mapoffset += (((coord.x >> 8) & 1) << 11) + (((coord.y >> 8) & 1) << 12);
            else
                mapoffset += (((coord.y >> 8) & 1) << 11);
        } else if (bg.Size.x == 512) {
            mapoffset += (((coord.x >> 8) & 1) << 11);
        }
        int mapval = vram_read16(vramTex, cfg.uVRAMMask, mapoffset);
        int tileoffset = bg.TileOffset + ((mapval & 0x3FF) << 6);
        tileoffset += (mapval & (1 << 10)) ? (7 - (coord.x & 7)) : (coord.x & 7);
        tileoffset += ((mapval & (1 << 11)) ? (7 - (coord.y & 7)) : (coord.y & 7)) << 3;
        int col = vram_read8(vramTex, cfg.uVRAMMask, tileoffset);
        int pal = (bg.PalOffset != 0) ? (mapval >> 12) : 0;
        ret = get_pal_entry(palTex, bg.PalOffset + pal, col);
        ret.a = (col == 0) ? 0.0 : 1.0;
    } else if (bg.Type == 2) {
        int mapoffset = bg.MapOffset + (coord.x >> 3) + ((coord.y >> 3) * (bg.Size.x >> 3));
        int mapval = vram_read8(vramTex, cfg.uVRAMMask, mapoffset);
        int tileoffset = bg.TileOffset + (mapval << 6) + ((coord.y & 7) << 3) + (coord.x & 7);
        int col = vram_read8(vramTex, cfg.uVRAMMask, tileoffset);
        ret = get_pal_entry(palTex, bg.PalOffset, col);
        ret.a = (col == 0) ? 0.0 : 1.0;
    } else if (bg.Type == 3) {
        int mapoffset = bg.MapOffset + (((coord.x >> 3) + ((coord.y >> 3) * (bg.Size.x >> 3))) << 1);
        int mapval = vram_read16(vramTex, cfg.uVRAMMask, mapoffset);
        int tileoffset = bg.TileOffset + ((mapval & 0x3FF) << 6);
        tileoffset += (mapval & (1 << 10)) ? (7 - (coord.x & 7)) : (coord.x & 7);
        tileoffset += ((mapval & (1 << 11)) ? (7 - (coord.y & 7)) : (coord.y & 7)) << 3;
        int col = vram_read8(vramTex, cfg.uVRAMMask, tileoffset);
        int pal = (bg.PalOffset != 0) ? (mapval >> 12) : 0;
        ret = get_pal_entry(palTex, bg.PalOffset + pal, col);
        ret.a = (col == 0) ? 0.0 : 1.0;
    } else if (bg.Type == 4) {
        int mapoffset = bg.MapOffset + coord.x + (coord.y * bg.Size.x);
        int col = vram_read8(vramTex, cfg.uVRAMMask, mapoffset);
        ret = get_pal_entry(palTex, bg.PalOffset, col);
        ret.a = (col == 0) ? 0.0 : 1.0;
    } else if (bg.Type == 5) {
        int mapoffset = bg.MapOffset + ((coord.x + (coord.y * bg.Size.x)) << 1);
        int col = vram_read16(vramTex, cfg.uVRAMMask, mapoffset);
        ret = decode_bgr555(uint(col));
    }
    return ret;
}

// ---------------- 2DSpritePre ----------------
struct SpritePreOut {
    float4 pos [[position]];
    int    fSpriteIndex [[flat]];
    float2 fTexcoord;
};

vertex SpritePreOut sprite_pre_vs(
    uint vid [[vertex_id]],
    const device SpritePreVert* verts [[buffer(0)]],
    const device SpriteConfigUBO& cfg [[buffer(1)]])
{
    SpritePreVert v = verts[vid];
    int idx = int(v.spriteIdx);
    int2 sprpos = int2((idx & 0xF) * 64, (idx >> 4) * 64);
    int2 sprsize = cfg.uOAM[idx].Size;
    float2 vtxpos = float2(sprpos) + float2(v.pos) * float2(sprsize);

    SpritePreOut out;
    out.pos = float4((vtxpos.x * 2.0 / 1024.0) - 1.0, 1.0 - (vtxpos.y * 2.0 / 512.0), 0.0, 1.0);
    out.fSpriteIndex = idx;
    out.fTexcoord = float2(v.pos) * float2(sprsize);
    return out;
}

fragment float4 sprite_pre_fs(
    SpritePreOut in [[stage_in]],
    const device SpriteConfigUBO& cfg [[buffer(1)]],
    texture2d<uint> vramTex [[texture(0)]],
    texture2d<uint> palTex [[texture(1)]])
{
    OAMEntry sp = cfg.uOAM[in.fSpriteIndex];
    int2 coord = clamp(int2(in.fTexcoord), int2(0), sp.Size - 1);
    float4 ret = float4(0.0);

    if (sp.Type == 0u) {
        int tileoffset = int(sp.TileOffset) + ((coord.x >> 3) * 32) + ((coord.y >> 3) * int(sp.TileStride))
                       + ((coord.x & 7) >> 1) + ((coord.y & 7) << 2);
        int col = vram_read8(vramTex, cfg.uVRAMMask, tileoffset);
        col = (coord.x & 1) ? (col >> 4) : (col & 0xF);
        col += int(sp.PalOffset);
        ret = get_pal_entry(palTex, 0, col);
        ret.a = ((col & 0xF) == 0) ? 0.0 : 1.0;
    } else if (sp.Type == 1u) {
        int tileoffset = int(sp.TileOffset) + ((coord.x >> 3) * 64) + ((coord.y >> 3) * int(sp.TileStride))
                       + (coord.x & 7) + ((coord.y & 7) << 3);
        int col = vram_read8(vramTex, cfg.uVRAMMask, tileoffset);
        ret = get_pal_entry(palTex, int(sp.PalOffset), col);
        ret.a = (col == 0) ? 0.0 : 1.0;
    } else {
        int tileoffset = int(sp.TileOffset) + (coord.x * 2) + (coord.y * int(sp.TileStride));
        int col = vram_read16(vramTex, cfg.uVRAMMask, tileoffset);
        ret = decode_bgr555(uint(col));
    }
    return ret;
}

// ---------------- 2DSprite ----------------
struct SpriteVOut {
    float4 pos [[position]];
    int    fSpriteIndex [[flat]];
    int4   fSprite0 [[flat]]; // size.xy, objmode, type
    int4   fSprite1 [[flat]]; // paloffset, tileoffset, tilestride, rotscale
    int4   fSprite2 [[flat]]; // bgprio, mosaic, 0, 0
    int4   fRotscale [[flat]];
    int    fHdAt [[flat]];
    float2 fPosition;
    float2 fTexcoord;
};

vertex SpriteVOut sprite_vs(
    uint vid [[vertex_id]],
    const device SpriteVert* verts [[buffer(0)]],
    const device SpriteConfigUBO& cfg [[buffer(1)]],
    constant SpriteParams& params [[buffer(2)]],
    const device float4* uHud [[buffer(3)]],
    const device int* uHdAt [[buffer(4)]])
{
    SpriteVert v = verts[vid];
    int idx = int(v.spriteIdx);
    OAMEntry sp = cfg.uOAM[idx];
    float2 sprsize = float2(sp.BoundSize);
    float2 fbsize = float2(256.0 + 2.0 * float(params.uExtra), 192.0);

    int totalprio = int(sp.BGPrio) * 128 + idx;
    float z = float(totalprio) / 512.0;

    float4 hud = uHud[idx];
    float2 p = hud.xy + (float2(v.pos) - hud.xy) * hud.w + float2(hud.z, 0.0);
    float2 wp = p + float2(float(params.uExtra), 0.0);

    SpriteVOut out;
    out.pos = float4((wp.x * 2.0 / fbsize.x) - 1.0, 1.0 - (wp.y * 2.0 / fbsize.y), z, 1.0);
    out.fPosition = float2(v.pos);
    out.fSpriteIndex = idx;
    out.fSprite0 = int4(sp.Size, int(sp.OBJMode), int(sp.Type));
    out.fSprite1 = int4(int(sp.PalOffset), int(sp.TileOffset), int(sp.TileStride), sp.Rotscale);
    out.fSprite2 = int4(int(sp.BGPrio), sp.Mosaic ? 1 : 0, 0, 0);
    out.fRotscale = (sp.Rotscale != -1) ? cfg.uRotscale[sp.Rotscale] : int4(256, 0, 0, 256);
    out.fHdAt = uHdAt[idx];

    if (sp.Rotscale == -1) {
        float2 tmp = float2(v.tc) * sprsize;
        out.fTexcoord = select(tmp, sprsize - tmp, bool2(sp.Flip != 0));
    } else {
        out.fTexcoord = float2(v.tc) * sprsize - (sprsize * 0.5);
    }
    return out;
}

struct SpriteFOut {
    float4 color [[color(0)]];
    float4 flags [[color(1)]];
};

fragment SpriteFOut sprite_fs(
    SpriteVOut in [[stage_in]],
    constant SpriteParams& params [[buffer(2)]],
    const device int* uMosaicLine [[buffer(3)]],
    texture2d<float> spriteTex [[texture(0)]],
    texture2d_array<float> cap128 [[texture(1)]],
    texture2d_array<float> cap256 [[texture(2)]],
    texture2d<float> hdArtTex [[texture(3)]])
{
    constexpr sampler capSamp(coord::normalized, address::repeat, filter::nearest);
    constexpr sampler linSamp(coord::normalized, address::clamp_to_edge, filter::linear);

    float2 coord = in.fTexcoord;
    if (in.fSprite2.y != 0) {
        int line = clamp(int(in.fPosition.y), 0, 191);
        int mosline = uMosaicLine[line];
        float ymin = (in.fSprite1.w != -1) ? (-float(in.fSprite0.y) * 0.5) : 0.0;
        float mosy = coord.y - float(line - mosline);
        if (coord.y >= ymin) coord.y = max(mosy, ymin);
    }

    if (in.fSprite1.w != -1) {
        float2 sprsize = float2(in.fSprite0.xy);
        float4 rs = float4(in.fRotscale) / 256.0;
        float2x2 m = float2x2(rs.xy, rs.zw);
        coord = (coord * m) + (sprsize * 0.5);
        if (any(coord < float2(0.0)) || any(coord >= sprsize)) discard_fragment();
    }

    if (params.uRenderTransparent != 0) {
        float4 flags = float4(0.0);
        if (in.fSprite2.y != 0) flags.g = 1.0;
        flags.a = float(in.fSprite2.x) / 255.0;
        return SpriteFOut{float4(0.0), flags};
    }

    float4 col;
    if (in.fSprite0.w == 3) {
        coord += float2(float(in.fSprite1.y >> 1), float(in.fSprite1.y >> 8));
        coord *= (1.0 / 128.0);
        col = cap256.sample(capSamp, fract(coord), in.fSprite1.z);
    } else if (in.fSprite0.w == 4) {
        coord += float2(float(in.fSprite1.y >> 1), float(in.fSprite1.y >> 9));
        coord *= (1.0 / 256.0);
        col = cap256.sample(capSamp, fract(coord), in.fSprite1.z);
    } else if (in.fHdAt < 0) {
        int n = (-in.fHdAt) - 1;
        float2 at = float2(float(n & 0xFFFF), float(n >> 16));
        float2 sz = float2(float(hdArtTex.get_width()), float(hdArtTex.get_height()));
        float4 a = hdArtTex.sample(linSamp, (at + coord * params.uHdArtUp) / sz);
        col = (a.a < 0.5) ? float4(0.0) : float4(a.rgb / a.a, 1.0);
    } else {
        int2 basecoord = int2((in.fSpriteIndex & 0xF) * 64, (in.fSpriteIndex >> 4) * 64);
        uint2 tc = uint2(clamp(basecoord + int2(coord), int2(0), int2(1023, 511)));
        col = spriteTex.read(tc);
    }

    if (col.a == 0.0) discard_fragment();

    float4 flags = float4(0.0);
    if (in.fSprite0.z == 2) {
        flags.b = 1.0;
    } else {
        if (in.fSprite0.z == 1) flags.r = 1.0 / 255.0;
        else if (in.fSprite0.z == 3) {
            col.a = float(in.fSprite1.x) / 31.0;
            flags.r = 2.0 / 255.0;
        }
        if (in.fSprite2.y != 0) flags.g = 1.0;
        flags.a = float(in.fSprite2.x) / 255.0;
    }
    return SpriteFOut{col, flags};
}

// ---------------- 2DCompositor ----------------
struct CompOut {
    float4 pos [[position]];
    float4 fTexcoord; // .xy = DS coord (-extra..256+extra, 0..192), .zw = output pixel coord
};

vertex CompOut compositor_vs(
    uint vid [[vertex_id]],
    constant CompositorParams& params [[buffer(0)]])
{
    constexpr float2 pts[6] = {
        float2(0.0, 1.0), float2(1.0, 0.0), float2(1.0, 1.0),
        float2(0.0, 1.0), float2(0.0, 0.0), float2(1.0, 0.0)
    };
    float2 v = pts[vid];
    CompOut out;
    out.pos = float4(v.x * 2.0 - 1.0, 1.0 - v.y * 2.0, 0.0, 1.0);
    float2 wide = v * float2(256.0 + 2.0 * float(params.uExtra), 192.0);
    out.fTexcoord.xy = wide - float2(float(params.uExtra), 0.0);
    out.fTexcoord.zw = wide * float(params.uScaleFactor);
    return out;
}

static inline int3 convert_bgr555_i(uint col) {
    return int3(
        int((col & 0x1Fu) << 1),
        int(((col & 0x3E0u) >> 4) | (col >> 15)),
        int((col & 0x7C00u) >> 9)
    );
}

static inline float4 sample_bg_clamp(texture2d<float> tex, float2 uv, bool clampBorder) {
    constexpr sampler sClamp(coord::normalized, address::clamp_to_border, border_color::transparent_black, filter::nearest);
    constexpr sampler sRepeat(coord::normalized, address::repeat, filter::nearest);
    return clampBorder ? tex.sample(sClamp, uv) : tex.sample(sRepeat, uv);
}

static inline float4 bg_calc_fetch(
    int bgIdx,
    float2 coord,
    int line,
    int mosaicX,
    constant LayerConfigUBO& lcfg,
    const device ScanlineConfigUBO& scfg,
    texture2d<float> bgTex,
    texture2d_array<float> cap128,
    texture2d_array<float> cap256)
{
    BGConfig bc = lcfg.uBGConfig[bgIdx];
    int2 off = scfg.uScanline[line].BGOffset[bgIdx].xy;
    float2 bgpos;
    if (bgIdx >= 2 && bc.Type >= 2) {
        bgpos = float2(off) / 256.0;
        float4 rs = float4(scfg.uScanline[line].BGRotscale[bgIdx - 2]) / 256.0;
        float2x2 m = float2x2(rs.xy, rs.zw);
        bgpos = bgpos + (coord * m);
    } else {
        bgpos = float2(off) + coord;
    }

    if (scfg.uScanline[line].BGMosaicEnable[bgIdx] != 0u) {
        bgpos = floor(bgpos) - float2(float(mosaicX), 0.0);
    }

    float2 sz = float2(max(bc.Size.x, 1), max(bc.Size.y, 1));
    if (bgIdx >= 2 && bc.Type >= 7) {
        bgpos.y += float(bc.MapOffset);
        float2 uv = bgpos / sz;
        if (bc.Clamp != 0 && (any(uv < float2(0.0)) || any(uv >= float2(1.0))))
            return float4(0.0);
        constexpr sampler sCap(coord::normalized, address::repeat, filter::nearest);
        return (bc.Type == 7) ? cap128.sample(sCap, uv, bc.TileOffset)
                              : cap256.sample(sCap, uv, bc.TileOffset);
    }

    return sample_bg_clamp(bgTex, bgpos / sz, bc.Clamp != 0);
}

fragment float4 compositor_fs(
    CompOut in [[stage_in]],
    constant CompositorParams& params [[buffer(0)]],
    constant LayerConfigUBO& lcfg [[buffer(1)]],
    const device ScanlineConfigUBO& scfg [[buffer(2)]],
    constant CompositorConfigUBO& ccfg [[buffer(3)]],
    texture2d<float> bg0 [[texture(0)]],
    texture2d<float> bg1 [[texture(1)]],
    texture2d<float> bg2 [[texture(2)]],
    texture2d<float> bg3 [[texture(3)]],
    texture2d_array<float> objTex [[texture(4)]],
    texture2d_array<float> cap128 [[texture(5)]],
    texture2d_array<float> cap256 [[texture(6)]],
    texture2d<uint> mosaicTex [[texture(7)]])
{
    int2 coord = clamp(int2(in.fTexcoord.zw), int2(0), int2((256 + 2 * params.uExtra) * params.uScaleFactor - 1, 192 * params.uScaleFactor - 1));
    float2 bgcoord = float2(in.fTexcoord.x, fract(in.fTexcoord.y));
    int xpos = int(in.fTexcoord.x);
    int line = clamp(int(in.fTexcoord.y), 0, 191);
    bool outside = (in.fTexcoord.x < 0.0) || (in.fTexcoord.x >= 256.0);

    int mosaicX = 0;
    if (scfg.uScanline[line].MosaicSize.x > 0 && !outside) {
        int mx = clamp(int(bgcoord.x), 0, 255);
        int my = clamp(scfg.uScanline[line].MosaicSize.x, 0, 15);
        mosaicX = int(mosaicTex.read(uint2(uint(mx), uint(my))).r);
    }

    int4 col1 = int4(convert_bgr555_i(scfg.uScanline[line].BackColor), 0x20);
    int mask1 = 0x20;
    int4 col2 = int4(0);
    int mask2 = 0;
    bool specialcase = false;

    float4 layercol[6];
    layercol[0] = bg_calc_fetch(0, bgcoord, line, mosaicX, lcfg, scfg, bg0, cap128, cap256);
    layercol[1] = bg_calc_fetch(1, bgcoord, line, mosaicX, lcfg, scfg, bg1, cap128, cap256);
    layercol[2] = bg_calc_fetch(2, bgcoord, line, mosaicX, lcfg, scfg, bg2, cap128, cap256);
    layercol[3] = bg_calc_fetch(3, bgcoord, line, mosaicX, lcfg, scfg, bg3, cap128, cap256);

    if (outside) {
        layercol[1] = float4(0.0);
        layercol[2] = float4(0.0);
        layercol[3] = float4(0.0);
        if (ccfg.uEnable3D == 0u) layercol[0] = float4(0.0);
    }

    if (params.uTextRect.z > params.uTextRect.x) {
        float2 a = params.uTextHud.xy, o = float2(params.uTextHud.z, 0.0);
        float2 lo = a + (params.uTextRect.xy - a) * params.uTextHud.w + o;
        float2 hi = a + (params.uTextRect.zw - a) * params.uTextHud.w + o;
        float2 p = in.fTexcoord.xy;
        if (all(p >= lo) && all(p < hi)) {
            float2 q = a + (p - o - a) / params.uTextHud.w;
            layercol[2] = bg_calc_fetch(2, float2(q.x, fract(q.y)), clamp(int(q.y), 0, 191), mosaicX, lcfg, scfg, bg2, cap128, cap256);
        } else if (all(p >= params.uTextRect.xy) && all(p < params.uTextRect.zw)) {
            layercol[2] = float4(0.0);
        }
    }

    int4 objflags = int4(0);
    if (scfg.uScanline[line].MosaicSize.z > 0 && !outside) {
        int2 cxy = int2(in.fTexcoord.xy);
        for (int i = 0; i < 16; i++) {
            int2 curpos = int2(cxy.x - 15 + i, cxy.y);
            if (curpos.x < 0) {
                objflags = int4(0);
                layercol[4] = float4(0.0);
            } else {
                int my = clamp(scfg.uScanline[clamp(curpos.y, 0, 191)].MosaicSize.z, 0, 15);
                int mosx = int(mosaicTex.read(uint2(uint(clamp(curpos.x, 0, 255)), uint(my))).r);
                uint2 oc = uint2((curpos + int2(params.uExtra, 0)) * params.uScaleFactor);
                float4 color = objTex.read(oc, 0);
                int4 flags = int4(objTex.read(oc, 1) * 255.0);
                bool latch = (mosx == 0) || (flags.g == 0) || (objflags.g == 0) || (flags.a < objflags.a);
                if (latch) {
                    objflags = flags;
                    layercol[4] = color;
                }
            }
        }
    } else {
        layercol[4] = objTex.read(uint2(coord), 0);
        layercol[5] = objTex.read(uint2(coord), 1);
        objflags = int4(layercol[5] * 255.0);
    }

    if (params.uJob != 0) {
        for (int i = 0; i < 4; i++) {
            int type = lcfg.uBGConfig[i].Type;
            bool bitmap = (type == 4) || (type == 5) || (type >= 7);
            if (((params.uJob >> i) & 1) == 0 || (((params.uJob >> 6) & 1) != 0 && bitmap))
                layercol[i] = float4(0.0);
        }
        if (((params.uJob >> 4) & 1) == 0 || (((params.uJob >> 6) & 1) != 0 && objflags.r == 2))
            layercol[4] = float4(0.0);
    }

    if (params.uVeil != 0 && outside && layercol[4].a == 0.0) {
        uint2 edge = uint2(uint(((in.fTexcoord.x < 0.0 ? 0 : 255) + params.uExtra) * params.uScaleFactor), uint(coord.y));
        layercol[4] = objTex.read(edge, 0);
        layercol[5] = objTex.read(edge, 1);
        objflags = int4(layercol[5] * 255.0);
    }

    float4 veil = float4(0.0);
    if (params.uVeilEven != 0) {
        int vx = outside ? ((in.fTexcoord.x < 0.0 ? 0 : 255) + params.uExtra) * params.uScaleFactor : coord.x;
        int vh = 192 * params.uScaleFactor;
        float4 row[7];
        for (int i = 0; i < 7; i++) {
            int vy = coord.y + (i - 3) * params.uScaleFactor;
            row[i] = (vy < 0 || vy >= vh) ? float4(0.0) : objTex.read(uint2(uint(vx), uint(vy)), 0);
        }
        if (row[3].a > 0.0) {
            if ((row[2].a == 0.0 && all(row[1] == row[3])) || (row[4].a == 0.0 && all(row[5] == row[3]))) {
                veil = row[3];
                layercol[4] = float4(0.0);
            }
        } else if (row[2].a > 0.0 && row[1].a == 0.0 && all(row[0] == row[2])) {
            veil = row[2];
        } else if (row[4].a > 0.0 && row[5].a == 0.0 && all(row[6] == row[4])) {
            veil = row[4];
        }
    }

    if (params.uWideScene != 0 && outside && params.uIris.x < params.uIris.y &&
        (in.fTexcoord.x < float(min(params.uIris.x, 0)) || in.fTexcoord.x >= float(max(params.uIris.y, 256)))) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    int winmask = scfg.uScanline[line].WinMask;
    bool inside_win0, inside_win1;
    if (xpos < scfg.uScanline[line].WinPos.x) inside_win0 = ((winmask & (1 << 0)) != 0);
    else if (xpos < scfg.uScanline[line].WinPos.y) inside_win0 = ((winmask & (1 << 1)) != 0);
    else inside_win0 = ((winmask & (1 << 2)) != 0);

    if (xpos < scfg.uScanline[line].WinPos.z) inside_win1 = ((winmask & (1 << 3)) != 0);
    else if (xpos < scfg.uScanline[line].WinPos.w) inside_win1 = ((winmask & (1 << 4)) != 0);
    else inside_win1 = ((winmask & (1 << 5)) != 0);

    uint winregs = scfg.uScanline[line].WinRegs;
    uint winsel = winregs;
    if (objflags.b > 0) winsel = winregs >> 8;
    if (inside_win1) winsel = winregs >> 16;
    if (inside_win0) winsel = winregs >> 24;

    for (int prio = 3; prio >= 0; prio--) {
        for (int bg = 3; bg >= 0; bg--) {
            if ((ccfg.uBGPrio[bg] == prio) && (layercol[bg].a > 0.0) && ((winsel & (1u << bg)) != 0u)) {
                col2 = col1;
                mask2 = mask1 << 8;
                col1 = int4(layercol[bg] * 255.0) >> int4(2, 2, 2, 3);
                mask1 = (1 << bg);
                specialcase = (bg == 0) && (ccfg.uEnable3D != 0u);
            }
        }
        if (ccfg.uEnableOBJ != 0u && (objflags.a == prio) && (layercol[4].a > 0.0) && ((winsel & (1u << 4)) != 0u)) {
            col2 = col1;
            mask2 = mask1 << 8;
            col1 = int4(layercol[4] * 255.0) >> int4(2, 2, 2, 3);
            mask1 = (1 << 4);
            specialcase = (objflags.r != 0);
        }
    }

    int effect = 0;
    int eva = 0, evb = 0, evy = ccfg.uBlendCoef.z;
    if (specialcase && ((int(ccfg.uBlendCnt) & mask2) != 0)) {
        if (mask1 == (1 << 0)) {
            effect = 4;
            eva = (col1.a & 0x1F) + 1;
            evb = 32 - eva;
        } else if (objflags.r == 1) {
            effect = 1;
            eva = ccfg.uBlendCoef.x;
            evb = ccfg.uBlendCoef.y;
        } else {
            effect = 1;
            eva = col1.a;
            evb = 16 - eva;
        }
    } else if (((int(ccfg.uBlendCnt) & mask1) != 0) && ((winsel & (1u << 5)) != 0u)) {
        effect = int(ccfg.uBlendEffect);
        if (effect == 1) {
            if ((int(ccfg.uBlendCnt) & mask2) != 0) {
                eva = ccfg.uBlendCoef.x;
                evb = ccfg.uBlendCoef.y;
            } else {
                effect = 0;
            }
        }
    }

    int4 jobtop = col1;
    if (effect == 1) {
        col1 = min(((col1 * eva) + (col2 * evb) + 0x8) >> 4, 0x3F);
    } else if (effect == 2) {
        col1 = col1 + ((((0x3F - col1) * evy) + 0x8) >> 4);
    } else if (effect == 3) {
        col1 = col1 - (((col1 * evy) + 0x7) >> 4);
    } else if (effect == 4) {
        col1 = ((col1 * eva) + (col2 * evb) + 0x10) >> 5;
    }

    if (params.uJob != 0 && ((params.uJob >> 5) & 1) == 0) {
        if (mask1 == 32)
            return float4(float3(col1.rgb << 2) / 255.0, 0.0);
        if (mask2 == 8192 && (effect == 1 || effect == 4)) {
            float share = (effect == 4) ? float(eva) / 32.0 : min(float(eva), 16.0) / 16.0;
            return float4(float3(jobtop.rgb << 2) / 255.0, share);
        }
    }
    if (veil.a > 0.0) return float4(mix(float3(col1.rgb << 2) / 255.0, veil.rgb, 0.5), 1.0);
    return float4(float3(col1.rgb << 2) / 255.0, 1.0);
}
)MSL";

}  // namespace melonDS::mtl2d
