// Metal Shading Language source for melonDS's 3D hardware renderer.
// Coordinate convention: top-down DS rows (y=0 -> NDC y=+1) and Metal depth [0, 1].
#pragma once

namespace melonDS::mtl3d {

constexpr const char* k3DShadersMSL = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct Config3D {
    float2 uScreenSize;
    uint   uDispCnt;
    uint   _pad0;
    float4 uToonColors[32];
    float4 uEdgeColors[8];
    float4 uFogColor;
    float4 uFogDensity[34];
    uint   uFogOffset;
    uint   uFogShift;
    uint   _pad1[2];
};

struct ClearBitmapParams {
    float2 offset;
    uint   opaquePolyID;
    uint   _pad;
};

struct RenderDrawParams {
    int renderMode; // 0 = opaque, 1 = translucent, 2 = shadowmask
    int wbuffer;
    int _pad[2];
};

struct Vertex3D {
    packed_ushort4 pos;   // x, y, z, w
    packed_uchar4  color; // r, g, b, a (0..255, a 0..31)
    packed_short2  tc;    // s, t
    packed_uint3   attr;  // polygon attr, texlayer|capyoffset, texW|(texH<<16)
};

struct FullscreenOut {
    float4 pos [[position]];
    float2 uv;
};

vertex FullscreenOut fullscreen_vs(uint vid [[vertex_id]]) {
    constexpr float2 pts[6] = {
        float2(-1.0, -1.0), float2( 1.0,  1.0), float2(-1.0,  1.0),
        float2(-1.0, -1.0), float2( 1.0, -1.0), float2( 1.0,  1.0)
    };
    FullscreenOut out;
    float2 p = pts[vid];
    out.pos = float4(p, 0.0, 1.0);
    // NDC y=+1 maps to row 0 (top), UV v=0.
    out.uv = float2((p.x + 1.0) * 0.5, (1.0 - p.y) * 0.5);
    return out;
}

struct ClearBitmapOut {
    float4 color [[color(0)]];
    float4 attr  [[color(1)]];
    float  depth [[depth(any)]];
};

fragment ClearBitmapOut clear_bitmap_fs(
    FullscreenOut in [[stage_in]],
    constant ClearBitmapParams& params [[buffer(0)]],
    texture2d<uint> colorTex [[texture(0)]],
    texture2d<uint> depthTex [[texture(1)]])
{
    constexpr sampler s(coord::normalized, address::repeat, filter::nearest);
    float2 pos = float2(in.uv.x, in.uv.y * 0.75) + params.offset;
    uint4 c = colorTex.sample(s, pos);
    uint d = depthTex.sample(s, pos).r;

    ClearBitmapOut out;
    out.color = float4(c) / float4(63.0, 63.0, 63.0, 31.0);
    out.attr = float4(float(params.opaquePolyID) / 63.0, 0.0, float(d >> 24), 1.0);
    out.depth = float(d & 0xFFFFFFu) / 16777216.0;
    return out;
}

struct RenderVOut {
    float4 pos [[position]];
    float4 fColor;
    float2 fTexcoord;
    int3   fPolygonAttr [[flat]];
    float  fZ;
};

vertex RenderVOut render_vs(
    uint vid [[vertex_id]],
    const device Vertex3D* verts [[buffer(0)]],
    constant Config3D& cfg [[buffer(1)]],
    constant RenderDrawParams& draw [[buffer(2)]])
{
    Vertex3D v = verts[vid];
    int attr = int(v.attr.x);
    int zshift = (attr >> 16) & 0x1F;

    float4 fpos;
    fpos.x = (float(v.pos.x) * 2.0 / cfg.uScreenSize.x) - 1.0;
    fpos.y = 1.0 - (float(v.pos.y) * 2.0 / cfg.uScreenSize.y);

    float fZ = 0.0;
    if (draw.wbuffer != 0) {
        fZ = float(uint(v.pos.z) << uint(zshift)) / 16777216.0;
        fpos.z = 0.0;
    } else {
        fpos.z = float(uint(v.pos.z) << uint(zshift)) / 16777216.0;
    }

    if ((attr & 0x4000) != 0) {
        // Depth-equal margin (DS allows +/-0x200 in Z-buffer, +/-0xFF in W-buffer).
        if (draw.wbuffer != 0) fZ = max(fZ - 255.0 / 16777216.0, 0.0);
        else                   fpos.z = max(fpos.z - 512.0 / 16777216.0, 0.0);
    }

    fpos.w = float(v.pos.w) / 65536.0;
    fpos.xyz *= fpos.w;

    int texwidth = int(v.attr.z & 0xFFFFu);
    int texheight = int((v.attr.z >> 16) & 0xFFFFu);
    float2 texfactor = 1.0 / (16.0 * float2(float(max(texwidth, 1)), float(max(texheight, 1))));

    float2 texcoord = float2(float(v.tc.x), float(v.tc.y));
    int vAttrY = int(v.attr.y);
    int capyoffset = vAttrY >> 16;
    int attrz = 0;
    int texlayer = vAttrY & 0xFFFF;
    if (capyoffset == -1 && texlayer != 0xFFFF && (texlayer & 0x4000) != 0) {
        attrz = 3 + ((texlayer >> 11) & 4) + ((texlayer >> 9) & 8);
        texlayer = texlayer & 0x0FFF;
    } else if (capyoffset != -1) {
        texcoord.y += float(capyoffset);
        attrz = (texwidth == 128) ? 1 : 2;
    }

    RenderVOut out;
    out.pos = fpos;
    out.fColor = float4(v.color) / float4(255.0, 255.0, 255.0, 31.0);
    out.fTexcoord = texcoord * texfactor;
    out.fPolygonAttr = int3(attr, texlayer, attrz);
    out.fZ = fZ;
    return out;
}

static inline float4 smooth_texel(
    texture2d_array<float> curTex,
    sampler curSamp,
    float2 tc,
    int layer,
    int attrz)
{
    constexpr float4 kTexScale = float4(255.0 / 252.0, 255.0 / 252.0, 255.0 / 252.0, 255.0 / 248.0);
    float2 size = float2(float(curTex.get_width()), float(curTex.get_height()));
    if (attrz > 3) {
        float2 half_texel = 0.5 / size;
        if ((attrz & 4) != 0) tc.x = clamp(tc.x, half_texel.x, 1.0 - half_texel.x);
        if ((attrz & 8) != 0) tc.y = clamp(tc.y, half_texel.y, 1.0 - half_texel.y);
    }

    float4 all4 = curTex.sample(curSamp, tc, layer) * kTexScale;
    if (all4.a > 0.999) return float4(all4.rgb, 1.0);
    if (all4.a < 0.001) return float4(all4.rgb, 0.0);

    float2 p = tc * size - 0.5;
    float2 base = floor(p);
    float2 f = p - base;

    float2 o = (base + 0.5) / size;
    float2 d = 1.0 / size;
    float4 t00 = curTex.sample(curSamp, o, layer) * kTexScale;
    float4 t10 = curTex.sample(curSamp, o + float2(d.x, 0.0), layer) * kTexScale;
    float4 t01 = curTex.sample(curSamp, o + float2(0.0, d.y), layer) * kTexScale;
    float4 t11 = curTex.sample(curSamp, o + d, layer) * kTexScale;

    float4 a4 = float4(t00.a, t10.a, t01.a, t11.a);
    float4 w4 = float4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
    float cover = dot(w4, a4);
    float4 wa = w4 * a4;
    float3 rgb = (wa.x * t00.rgb + wa.y * t10.rgb + wa.z * t01.rgb + wa.w * t11.rgb) / max(dot(wa, float4(1.0)), 1.0 / 1024.0);
    if (cover < 1.0 / 1024.0) rgb = t00.rgb;

    bool solid = all((a4 * (1.0 - a4)) < float4(0.01));
    float a = solid ? (cover >= 0.5 ? 1.0 : 0.0) : cover;
    return float4(rgb, a);
}

static inline float4 final_color_3d(
    RenderVOut in,
    constant Config3D& cfg,
    texture2d_array<float> curTex,
    texture2d_array<float> cap128,
    texture2d_array<float> cap256,
    sampler curSamp)
{
    constexpr float4 kTexScale = float4(255.0 / 252.0, 255.0 / 252.0, 255.0 / 252.0, 255.0 / 248.0);
    float4 col;
    float4 vcol = in.fColor;
    int blendmode = (in.fPolygonAttr.x >> 4) & 0x3;

    if (blendmode == 2) {
        if ((cfg.uDispCnt & (1u << 1)) == 0u) {
            vcol.rgb = cfg.uToonColors[clamp(int(vcol.r * 31.0), 0, 31)].rgb;
        } else {
            vcol.rgb = vcol.rrr;
        }
    }

    if (in.fPolygonAttr.y == 0xFFFF) {
        col = vcol;
    } else {
        float4 tcol;
        int layer = in.fPolygonAttr.y;
        if (in.fPolygonAttr.z == 0) {
            tcol = curTex.sample(curSamp, in.fTexcoord, layer) * kTexScale;
        } else if ((in.fPolygonAttr.z & 3) == 3) {
            tcol = smooth_texel(curTex, curSamp, in.fTexcoord, layer, in.fPolygonAttr.z);
        } else if (in.fPolygonAttr.z == 1) {
            tcol = cap128.sample(curSamp, in.fTexcoord, layer);
        } else {
            tcol = cap256.sample(curSamp, in.fTexcoord, layer);
        }

        if ((blendmode & 1) != 0) {
            col.rgb = (tcol.rgb * tcol.a) + (vcol.rgb * (1.0 - tcol.a));
            col.a = vcol.a;
        } else {
            col = vcol * tcol;
        }
    }

    if (blendmode == 2 && (cfg.uDispCnt & (1u << 1)) != 0u) {
        float3 tooncolor = cfg.uToonColors[clamp(int(vcol.r * 31.0), 0, 31)].rgb;
        col.rgb = min(col.rgb + tooncolor, 1.0);
    }

    return col;
}

struct RenderFOut {
    float4 color [[color(0)]];
    float4 attr  [[color(1)]];
};

struct RenderFOutW {
    float4 color [[color(0)]];
    float4 attr  [[color(1)]];
    float  depth [[depth(any)]];
};

static inline void shade_render(
    RenderVOut in,
    constant Config3D& cfg,
    constant RenderDrawParams& draw,
    texture2d_array<float> curTex,
    texture2d_array<float> cap128,
    texture2d_array<float> cap256,
    sampler curSamp,
    thread float4& outColor,
    thread float4& outAttr,
    thread bool& kept)
{
    kept = true;
    outAttr = float4(0.0);
    if (draw.renderMode == 2) {
        outColor = float4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    float4 col = final_color_3d(in, cfg, curTex, cap128, cap256, curSamp);
    if (draw.renderMode == 0) {
        if (col.a < 30.5 / 31.0) { kept = false; return; }
        outAttr.r = float((in.fPolygonAttr.x >> 24) & 0x3F) / 63.0;
        outAttr.g = 0.0;
        outAttr.b = float((in.fPolygonAttr.x >> 15) & 0x1);
        outAttr.a = 1.0;
    } else {
        if (col.a < 0.5 / 31.0 || col.a >= 30.5 / 31.0) { kept = false; return; }
        outAttr.b = 0.0;
        outAttr.a = 1.0;
        if (((in.fPolygonAttr.x >> 4) & 0x3) == 3) {
            outAttr.a = max(col.r, max(col.g, col.b)) < 0.15 ? col.a : 0.0;
        }
    }
    outColor = col;
}

fragment RenderFOut render_fs_z(
    RenderVOut in [[stage_in]],
    constant Config3D& cfg [[buffer(1)]],
    constant RenderDrawParams& draw [[buffer(2)]],
    texture2d_array<float> curTex [[texture(0)]],
    texture2d_array<float> cap128 [[texture(1)]],
    texture2d_array<float> cap256 [[texture(2)]],
    sampler curSamp [[sampler(0)]])
{
    float4 c, a;
    bool kept;
    shade_render(in, cfg, draw, curTex, cap128, cap256, curSamp, c, a, kept);
    if (!kept) discard_fragment();
    return RenderFOut{c, a};
}

fragment RenderFOutW render_fs_w(
    RenderVOut in [[stage_in]],
    constant Config3D& cfg [[buffer(1)]],
    constant RenderDrawParams& draw [[buffer(2)]],
    texture2d_array<float> curTex [[texture(0)]],
    texture2d_array<float> cap128 [[texture(1)]],
    texture2d_array<float> cap256 [[texture(2)]],
    sampler curSamp [[sampler(0)]])
{
    float4 c, a;
    bool kept;
    shade_render(in, cfg, draw, curTex, cap128, cap256, curSamp, c, a, kept);
    if (!kept) discard_fragment();
    return RenderFOutW{c, a, in.fZ};
}

// Translucent depth/alpha pre-pass for DOF (outputs alpha only; depth written by hardware/W-buffer).
struct DofAlphaOut {
    float4 alpha [[color(0)]];
};

struct DofAlphaOutW {
    float4 alpha [[color(0)]];
    float  depth [[depth(any)]];
};

fragment DofAlphaOut dof_alpha_fs_z(
    RenderVOut in [[stage_in]],
    constant Config3D& cfg [[buffer(1)]],
    constant RenderDrawParams& draw [[buffer(2)]],
    texture2d_array<float> curTex [[texture(0)]],
    texture2d_array<float> cap128 [[texture(1)]],
    texture2d_array<float> cap256 [[texture(2)]],
    sampler curSamp [[sampler(0)]])
{
    float4 c, a;
    bool kept;
    shade_render(in, cfg, draw, curTex, cap128, cap256, curSamp, c, a, kept);
    if (!kept) discard_fragment();
    return DofAlphaOut{c};
}

fragment DofAlphaOutW dof_alpha_fs_w(
    RenderVOut in [[stage_in]],
    constant Config3D& cfg [[buffer(1)]],
    constant RenderDrawParams& draw [[buffer(2)]],
    texture2d_array<float> curTex [[texture(0)]],
    texture2d_array<float> cap128 [[texture(1)]],
    texture2d_array<float> cap256 [[texture(2)]],
    sampler curSamp [[sampler(0)]])
{
    float4 c, a;
    bool kept;
    shade_render(in, cfg, draw, curTex, cap128, cap256, curSamp, c, a, kept);
    if (!kept) discard_fragment();
    return DofAlphaOutW{c, in.fZ};
}

static inline bool edge_is_good(float4 attr, float depth, int refPolyID, float refDepth) {
    int polyid = int(attr.r * 63.0);
    return (polyid != refPolyID) && (refDepth < depth);
}

static inline float edge_load_d(depth2d<float> t, int2 p, int2 maxC) {
    return t.read(uint2(clamp(p, int2(0), maxC)));
}
static inline float4 edge_load_a(texture2d<float> t, int2 p, int2 maxC) {
    return t.read(uint2(clamp(p, int2(0), maxC)));
}

fragment float4 final_edge_fs(
    FullscreenOut in [[stage_in]],
    constant Config3D& cfg [[buffer(0)]],
    depth2d<float> depthTex [[texture(0)]],
    texture2d<float> attrTex [[texture(1)]])
{
    int2 coord = int2(in.pos.xy);
    int2 maxC = int2(int(depthTex.get_width()) - 1, int(depthTex.get_height()) - 1);

    float depth = edge_load_d(depthTex, coord, maxC);
    float4 attr = edge_load_a(attrTex, coord, maxC);
    int polyid = int(attr.r * 63.0);

    float4 ret = float4(0.0);
    if (attr.g != 0.0) {
        if (edge_is_good(edge_load_a(attrTex, coord + int2(0, -1), maxC), edge_load_d(depthTex, coord + int2(0, -1), maxC), polyid, depth) ||
            edge_is_good(edge_load_a(attrTex, coord + int2(0,  1), maxC), edge_load_d(depthTex, coord + int2(0,  1), maxC), polyid, depth) ||
            edge_is_good(edge_load_a(attrTex, coord + int2(-1, 0), maxC), edge_load_d(depthTex, coord + int2(-1, 0), maxC), polyid, depth) ||
            edge_is_good(edge_load_a(attrTex, coord + int2( 1, 0), maxC), edge_load_d(depthTex, coord + int2( 1, 0), maxC), polyid, depth))
        {
            ret.rgb = cfg.uEdgeColors[polyid >> 3].rgb;
            ret.a = ((cfg.uDispCnt & (1u << 4)) != 0u) ? 0.5 : 1.0;
        }
    }
    return ret;
}

fragment float4 final_fog_fs(
    FullscreenOut in [[stage_in]],
    constant Config3D& cfg [[buffer(0)]],
    depth2d<float> depthTex [[texture(0)]],
    texture2d<float> attrTex [[texture(1)]])
{
    int2 coord = int2(in.pos.xy);
    int w = int(depthTex.get_width()), h = int(depthTex.get_height());
    uint2 uc = uint2(clamp(coord, int2(0), int2(w - 1, h - 1)));
    float depth = depthTex.read(uc);
    float4 attr = attrTex.read(uc);
    if (attr.b == 0.0) return float4(0.0);

    int idepth = int(depth * 16777216.0);
    int densityid = 0, densityfrac = 0;
    if (idepth >= int(cfg.uFogOffset)) {
        uint udepth = uint(idepth) - cfg.uFogOffset;
        udepth = (udepth >> 2) << cfg.uFogShift;
        densityid = int(udepth >> 17);
        if (densityid >= 32) {
            densityid = 32;
            densityfrac = 0;
        } else {
            densityfrac = int(udepth & 0x1FFFFu);
        }
    }
    float density = mix(cfg.uFogDensity[densityid].x, cfg.uFogDensity[densityid + 1].x, float(densityfrac) / 131072.0);
    return float4(density);
}
)MSL";

}  // namespace melonDS::mtl3d
