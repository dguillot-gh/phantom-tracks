#pragma once

namespace ntr::mtl_shaders {

inline constexpr const char* kCinemaMSL = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct CinemaUniforms {
    float2 focusPoint;
    float2 tileUv;
    float2 texel;
    float  mixFactor;
    float  bar;
    float  radius;
    int    mixed;
    int    hasDepth;
    int    debug;
    int    spotCount;
    int    _pad[3];
    float4 spots[64];
};

struct FullOut {
    float4 pos [[position]];
    float2 uv;
};

vertex FullOut cinema_vs(uint vid [[vertex_id]]) {
    constexpr float2 pts[3] = {
        float2(0.0, 0.0), float2(2.0, 0.0), float2(0.0, 2.0)
    };
    float2 uv = pts[vid];
    return FullOut{float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0), uv};
}

static inline float unpack_depth(float4 c) {
    return dot(c, float4(1.0, 1.0 / 255.0, 1.0 / 65025.0, 1.0 / 16581375.0));
}

static inline float4 pack_depth(float v) {
    float4 e = fract(clamp(v, 0.0, 0.9999999) * float4(1.0, 255.0, 65025.0, 16581375.0));
    return e - e.yzww * float4(1.0 / 255.0, 1.0 / 255.0, 1.0 / 255.0, 0.0);
}

static inline float focus_here(
    constant CinemaUniforms& u,
    depth2d<float> depthTex,
    depth2d<float> backTex,
    texture2d<float> alphaTex)
{
    constexpr sampler s(coord::normalized, address::clamp_to_edge, filter::nearest);
    float focus = 1.0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            float2 p = clamp(u.focusPoint + float2(float(x) * 0.04, float(y) * 0.05), float2(0.0), float2(1.0));
            float d = depthTex.sample(s, p);
            if (u.mixed != 0 && alphaTex.sample(s, p).a < 0.5) d = backTex.sample(s, p);
            if (d > 0.0) focus = min(focus, d);
        }
    }
    return focus;
}

static inline float coc(float d, float focus) {
    if (d >= 0.99999) return 1.0;
    if (d <= 0.0) return 0.0;
    return clamp(abs(1.0 - focus / max(d, 1e-6)) * 1.6 - 0.12, 0.0, 1.0);
}

static inline float near_coc(float d, float focus) { return d < focus ? coc(d, focus) : 0.0; }

static inline float coc_at(float2 p, float focus, int mixed, depth2d<float> depthTex, depth2d<float> backTex, texture2d<float> alphaTex) {
    constexpr sampler s(coord::normalized, address::clamp_to_edge, filter::nearest);
    float front = coc(depthTex.sample(s, p), focus);
    if (mixed == 0) return front;
    float a = alphaTex.sample(s, p).a;
    return a <= 0.0 ? front : mix(coc(backTex.sample(s, p), focus), front, a);
}

static inline float near_coc_at(float2 p, float focus, int mixed, depth2d<float> depthTex, depth2d<float> backTex, texture2d<float> alphaTex) {
    constexpr sampler s(coord::normalized, address::clamp_to_edge, filter::nearest);
    float front = near_coc(depthTex.sample(s, p), focus);
    if (mixed == 0) return front;
    float a = alphaTex.sample(s, p).a;
    return a <= 0.0 ? front : mix(near_coc(backTex.sample(s, p), focus), front, a);
}

fragment float4 focus_fs(
    FullOut in [[stage_in]],
    constant CinemaUniforms& u [[buffer(0)]],
    depth2d<float> depthTex [[texture(1)]],
    texture2d<float> fromFocusTex [[texture(3)]],
    depth2d<float> backTex [[texture(4)]],
    texture2d<float> alphaTex [[texture(5)]])
{
    float now = max(focus_here(u, depthTex, backTex, alphaTex), 1e-6);
    float from = max(unpack_depth(fromFocusTex.read(uint2(0, 0))), 1e-6);
    return pack_depth(u.mixFactor >= 1.0 ? now : exp(mix(log(from), log(now), u.mixFactor)));
}

fragment float4 tile_fs(
    FullOut in [[stage_in]],
    constant CinemaUniforms& u [[buffer(0)]],
    depth2d<float> depthTex [[texture(1)]],
    texture2d<float> focusTex [[texture(3)]],
    depth2d<float> backTex [[texture(4)]],
    texture2d<float> alphaTex [[texture(5)]])
{
    float focus = unpack_depth(focusTex.read(uint2(0, 0)));
    float2 corner = floor(in.uv / u.tileUv) * u.tileUv;
    float nearV = 0.0;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            nearV = max(nearV, near_coc_at(corner + (float2(x, y) + 0.5) / 4.0 * u.tileUv, focus, u.mixed, depthTex, backTex, alphaTex));
    return float4(nearV, 0.0, 0.0, 1.0);
}

static inline float3 depth_colour(float d) {
    if (d >= 0.99999) return float3(1.0);
    constexpr float3 stops[9] = {
        float3(0.0), float3(1.0, 0.0, 0.0), float3(1.0, 0.5, 0.0), float3(1.0, 1.0, 0.0),
        float3(0.0, 0.8, 0.0), float3(0.0, 0.3, 1.0), float3(0.55, 0.0, 1.0), float3(1.0, 0.4, 0.75),
        float3(1.0)
    };
    float t = clamp((log2(max(d, 1e-9)) + 16.0) / 16.0, 0.0, 1.0) * 8.0;
    int i = min(int(t), 7);
    return mix(stops[i], stops[i + 1], t - float(i));
}

fragment float4 main_fs(
    FullOut in [[stage_in]],
    constant CinemaUniforms& u [[buffer(0)]],
    texture2d<float> colorTex [[texture(0)]],
    depth2d<float> depthTex [[texture(1)]],
    texture2d<float> tileTex [[texture(2)]],
    texture2d<float> focusTex [[texture(3)]],
    depth2d<float> backTex [[texture(4)]],
    texture2d<float> alphaTex [[texture(5)]])
{
    constexpr sampler sLin(coord::normalized, address::clamp_to_edge, filter::linear);
    constexpr sampler sNear(coord::normalized, address::clamp_to_edge, filter::nearest);
    constexpr float golden = 2.39996323;

    if (in.uv.y < u.bar || in.uv.y > 1.0 - u.bar) {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float4 c = colorTex.sample(sLin, in.uv);
    if (u.radius <= 0.0 || u.hasDepth == 0) {
        return c;
    }

    float focus = unpack_depth(focusTex.read(uint2(0, 0)));
    float d = depthTex.sample(sNear, in.uv);
    float own = coc_at(in.uv, focus, u.mixed, depthTex, backTex, alphaTex);
    float reach = 0.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
            reach = max(reach, tileTex.sample(sNear, in.uv + float2(x, y) * u.tileUv).r);

    if (u.debug != 0) {
        if (length((in.uv - u.focusPoint) * float2(1.0, 0.6)) < 0.008) return float4(0.0, 1.0, 1.0, 1.0);
        for (int i = 0; i < u.spotCount; i++) {
            float r = length((in.uv - u.spots[i].xy) * float2(1.0, 0.6));
            int kind = int(u.spots[i].z + 0.5);
            if (kind == 0 && r < 0.0045) return r < 0.003 ? float4(1.0) : float4(0.0, 0.0, 0.0, 1.0);
            if (kind >= 1 && r < 0.009 && r > (kind == 2 ? 0.004 : 0.006))
                return (kind == 2 && r < 0.006) ? float4(0.0, 0.0, 0.0, 1.0) : float4(0.0, 1.0, 1.0, 1.0);
        }
        if (u.debug == 5) return c;
        if (u.debug == 2) return d <= 0.0 ? c : float4(depth_colour(d), 1.0);
        return u.debug == 1 ? float4(float3(own), 1.0)
             : u.debug == 3 ? float4(float3(focus), 1.0)
                            : float4(reach, own, 0.0, 1.0);
    }

    float3 back = c.rgb;
    if (own * u.radius >= 0.5) {
        float3 sum = c.rgb * max(c.a, 0.001);
        float weight = max(c.a, 0.001);
        for (int i = 1; i <= 24; i++) {
            float t = sqrt(float(i) / 24.0);
            float a = float(i) * golden;
            float2 o = float2(cos(a), sin(a)) * t * u.radius * own;
            float2 p = in.uv + o * u.texel;
            float4 s = colorTex.sample(sLin, p);
            float sc = coc_at(p, focus, u.mixed, depthTex, backTex, alphaTex);
            float w = clamp(sc * u.radius - length(o) + 1.0, 0.0, 1.0) * step(0.002, s.a);
            sum += s.rgb * w;
            weight += w;
        }
        back = sum / weight;
    }

    float3 result = back;
    float wide = reach * u.radius;
    if (wide >= 0.5) {
        float3 sum = float3(0.0);
        float taps = 0.0, cover = 0.0;
        for (int i = 0; i < 24; i++) {
            float t = sqrt((float(i) + 0.5) / 24.0);
            float a = float(i) * golden + 0.7;
            float2 o = float2(cos(a), sin(a)) * t * wide;
            float2 p = in.uv + o * u.texel;
            float4 s = colorTex.sample(sLin, p);
            float sc = near_coc_at(p, focus, u.mixed, depthTex, backTex, alphaTex) * u.radius;
            float w = clamp(sc - length(o) + 1.0, 0.0, 1.0) * step(0.002, s.a) * step(0.5, sc);
            sum += s.rgb * w;
            taps += w;
            cover += w * min(wide * wide / max(sc * sc, 1.0), 4.0);
        }
        if (taps > 0.0) result = mix(back, sum / taps, clamp(cover / 24.0, 0.0, 1.0));
    }
    return float4(result, c.a);
}
)MSL";

}  // namespace ntr::mtl_shaders
