// Metal Shading Language source for melonDS's FinalPass, Display Capture, and Capture Downscale.
// Coordinate convention: top-down DS rows (y=0 -> UV v=0, NDC y=+1).
#pragma once

namespace melonDS::mtlfinal {

constexpr const char* kFinalShadersMSL = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct FinalPassConfig {
    uint  uScreenSwap[192];
    uint  uScaleFactor;
    uint  uAuxLayer;
    uint  uDispModeA;
    uint  uDispModeB;
    uint  uBrightModeA;
    uint  uBrightModeB;
    uint  uBrightFactorA;
    uint  uBrightFactorB;
    float uAuxColorFactor;
    int   uExtra;
    uint  _pad0[2];
};

struct CaptureConfig {
    float2 uInvCaptureSize;
    uint   uSrcALayer;
    uint   uSrcBLayer;
    uint   uSrcBOffset;
    uint   uDstMode;
    uint2  uBlendFactors;
    float  uSrcAOffset[192];
    float  uSrcBColorFactor;
    int    uExtra;
    int    uInputAWidth;
    uint   _pad0;
};

struct CaptureVert {
    short2 pos;
    short2 tc;
};

struct FinalOut {
    float4 pos [[position]];
    float3 fTexcoord; // .xy = normalized screen UV (y down), .z = aux v (192/256)
};

vertex FinalOut final_pass_vs(uint vid [[vertex_id]]) {
    constexpr float2 pts[6] = {
        float2(0.0, 1.0), float2(1.0, 0.0), float2(1.0, 1.0),
        float2(0.0, 1.0), float2(0.0, 0.0), float2(1.0, 0.0)
    };
    float2 uv = pts[vid];
    FinalOut out;
    out.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    out.fTexcoord = float3(uv, uv.y * (192.0 / 256.0));
    return out;
}

static inline int3 master_brightness(int3 color, uint mode, uint evy) {
    if (mode == 1u) {
        color += (((0x3F - color) * int(evy)) >> 4);
    } else if (mode == 2u) {
        color -= (((color * int(evy)) + 0xF) >> 4);
    }
    return color;
}

static inline float3 sample_aux_u16(texture2d_array<uint> tex, uint layer, float2 uv) {
    uint2 sz = uint2(tex.get_width(), tex.get_height());
    uint2 c = uint2(fract(uv) * float2(sz));
    c = min(c, sz - 1u);
    uint raw = tex.read(c, layer).r;
    return float3(float(raw & 0x1Fu), float((raw >> 5) & 0x1Fu), float((raw >> 10) & 0x1Fu)) / 31.0;
}

struct FinalFOut {
    float4 top    [[color(0)]];
    float4 bottom [[color(1)]];
};

fragment FinalFOut final_pass_fs(
    FinalOut in [[stage_in]],
    constant FinalPassConfig& cfg [[buffer(0)]],
    texture2d<float> mainA [[texture(0)]],
    texture2d<float> mainB [[texture(1)]],
    texture2d_array<uint> auxU16 [[texture(2)]],
    texture2d_array<float> auxCap [[texture(3)]],
    constant int& auxIsCap [[buffer(1)]])
{
    constexpr sampler sNearest(coord::normalized, address::clamp_to_edge, filter::nearest);
    constexpr sampler sRepeat(coord::normalized, address::repeat, filter::nearest);

    float xs = (in.fTexcoord.x * (256.0 + 2.0 * float(cfg.uExtra)) - float(cfg.uExtra)) / 256.0;
    bool sides = (xs < 0.0) || (xs > 1.0);

    int3 col_main = int3(mainA.sample(sNearest, in.fTexcoord.xy).rgb * 255.0) >> 2;
    int3 col_sub = sides ? int3(0) : (int3(mainB.sample(sNearest, float2(xs, in.fTexcoord.y)).rgb * 255.0) >> 2);

    int3 output_main, output_sub;
    if (cfg.uDispModeA == 0u) {
        output_main = int3(63, 63, 63);
    } else if (cfg.uDispModeA == 1u) {
        output_main = col_main;
    } else if (sides) {
        output_main = int3(0);
    } else if (auxIsCap != 0) {
        output_main = int3(auxCap.sample(sRepeat, float2(xs, in.fTexcoord.z), cfg.uAuxLayer).rgb * cfg.uAuxColorFactor);
    } else {
        output_main = int3(sample_aux_u16(auxU16, cfg.uAuxLayer, float2(xs, in.fTexcoord.z)) * cfg.uAuxColorFactor);
    }

    output_sub = (cfg.uDispModeB == 0u) ? int3(63, 63, 63) : col_sub;

    if (cfg.uDispModeA != 0u) output_main = master_brightness(output_main, cfg.uBrightModeA, cfg.uBrightFactorA);
    if (cfg.uDispModeB != 0u) output_sub = master_brightness(output_sub, cfg.uBrightModeB, cfg.uBrightFactorB);

    output_main = clamp((output_main << 2) | (output_main >> 6), 0, 255);
    output_sub = clamp((output_sub << 2) | (output_sub >> 6), 0, 255);

    int line = clamp(int(in.fTexcoord.y * 192.0), 0, 191);
    bool swapbit = (cfg.uScreenSwap[line] != 0u);

    FinalFOut out;
    if (!swapbit) {
        out.top = float4(float3(output_sub) / 255.0, 1.0);
        out.bottom = float4(float3(output_main) / 255.0, 1.0);
    } else {
        out.top = float4(float3(output_main) / 255.0, 1.0);
        out.bottom = float4(float3(output_sub) / 255.0, 1.0);
    }
    return out;
}

// ---------------- Display Capture ----------------
struct CapVOut {
    float4 pos [[position]];
    float4 fTexcoord; // .x = u, .y = srcA v, .z = line, .w = srcB v
};

vertex CapVOut capture_vs(
    uint vid [[vertex_id]],
    const device CaptureVert* verts [[buffer(0)]],
    constant CaptureConfig& cfg [[buffer(1)]])
{
    CaptureVert v = verts[vid];
    float2 dst = float2(v.pos) * cfg.uInvCaptureSize.xx;
    CapVOut out;
    out.pos = float4(dst.x * 2.0 - 1.0, 1.0 - dst.y * 2.0, 0.0, 1.0);
    float2 tc = float2(v.tc);
    out.fTexcoord = float4(
        tc.x / 256.0,
        tc.y / 192.0,
        tc.y,
        (tc.y + float(cfg.uSrcBOffset)) / 256.0
    );
    return out;
}

static inline int4 fetch_capture_b(
    constant CaptureConfig& cfg,
    int srcBIsU16,
    texture2d_array<float> inputBCap,
    texture2d_array<uint> inputBU16,
    float2 uv)
{
    constexpr sampler sRepeat(coord::normalized, address::repeat, filter::nearest);
    if (srcBIsU16 != 0)
        return int4(int3(sample_aux_u16(inputBU16, cfg.uSrcBLayer, uv) * cfg.uSrcBColorFactor), 255);
    return int4(inputBCap.sample(sRepeat, uv, cfg.uSrcBLayer) * cfg.uSrcBColorFactor);
}

fragment float4 capture_fs(
    CapVOut in [[stage_in]],
    constant CaptureConfig& cfg [[buffer(1)]],
    constant int& srcBIsU16 [[buffer(2)]],
    texture2d<float> inputA [[texture(0)]],
    texture2d_array<float> inputBCap [[texture(1)]],
    texture2d_array<uint> inputBU16 [[texture(2)]])
{
    constexpr sampler sClamp(coord::normalized, address::clamp_to_border, border_color::transparent_black, filter::nearest);

    float2 coordA = in.fTexcoord.xy;
    if (cfg.uSrcALayer == 1u) {
        int line = clamp(int(in.fTexcoord.z), 0, 191);
        coordA.x += cfg.uSrcAOffset[line];
    }
    coordA.x = (coordA.x * 256.0 + float(cfg.uExtra)) / float(max(cfg.uInputAWidth, 1));

    int4 cap_out = int4(0);
    if (cfg.uDstMode == 0u) {
        cap_out = int4(inputA.sample(sClamp, coordA) * 255.0);
    } else if (cfg.uDstMode == 1u) {
        cap_out = fetch_capture_b(cfg, srcBIsU16, inputBCap, inputBU16, in.fTexcoord.xw);
    } else {
        int4 srcA = int4(inputA.sample(sClamp, coordA) * 255.0) >> 3;
        int4 srcB = fetch_capture_b(cfg, srcBIsU16, inputBCap, inputBU16, in.fTexcoord.xw) >> 3;
        int eva = int(cfg.uBlendFactors.x);
        int evb = int(cfg.uBlendFactors.y);
        int aa = (srcA.a > 0) ? 1 : 0;
        int ab = (srcB.a > 0) ? 1 : 0;
        cap_out.rgb = min(((srcA.rgb * aa * eva) + (srcB.rgb * ab * evb) + 0x8) >> 4, 0x1F) << 3;
        cap_out.a = ((eva > 0 ? aa : 0) | (evb > 0 ? ab : 0));
    }

    return float4(float3(cap_out.rgb) / 255.0, (cap_out.a > 0) ? 1.0 : 0.0);
}

// ---------------- Capture Downscale (hi-res -> 1x RGB5A1 packed into R16Uint) ----------------
struct CapDownOut {
    float4 pos [[position]];
    float2 uv;
};

vertex CapDownOut capture_down_vs(uint vid [[vertex_id]]) {
    constexpr float2 pts[6] = {
        float2(0.0, 1.0), float2(1.0, 0.0), float2(1.0, 1.0),
        float2(0.0, 1.0), float2(0.0, 0.0), float2(1.0, 0.0)
    };
    float2 uv = pts[vid];
    CapDownOut out;
    out.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    out.uv = uv;
    return out;
}

fragment uint capture_down_fs(
    CapDownOut in [[stage_in]],
    constant int& inputLayer [[buffer(0)]],
    texture2d_array<float> inputTex [[texture(0)]])
{
    constexpr sampler sNearest(coord::normalized, address::clamp_to_edge, filter::nearest);
    float4 c = inputTex.sample(sNearest, in.uv, inputLayer);
    uint r = uint(clamp(c.r * 31.0 + 0.5, 0.0, 31.0));
    uint g = uint(clamp(c.g * 31.0 + 0.5, 0.0, 31.0));
    uint b = uint(clamp(c.b * 31.0 + 0.5, 0.0, 31.0));
    uint a = (c.a > 0.5) ? 0x8000u : 0u;
    return r | (g << 5) | (b << 10) | a;
}
)MSL";

}  // namespace melonDS::mtlfinal
