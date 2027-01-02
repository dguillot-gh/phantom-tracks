#pragma once

namespace ntr::mtl_shaders {

inline constexpr const char* kLightingMSL = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct LightVert {
    packed_float3 pos;
    packed_float2 tex;
};

struct ShadowParams {
    float4x4 uSun;
    int4     uWrap;
    int      uLayer;
    int      _pad[3];
};

struct GlowParams {
    float4 uViewport;
    float4 uColor;
    int4   uWrap;
    int    uLayer;
    int    uSolid;
    int    _pad[2];
};

struct AoParams {
    float4 uWorldX;
    float4 uWorldY;
    float4 uWorldDepth;
    float4 uWorldOrigin;
    float4 uViewport;
    float2 uWorldScale;
    float  uNear;
    float  _pad;
};

struct BlurParams {
    float2 uDir;
    float2 _pad;
};

struct BloomParams {
    float2 uTexel;
    float  uStrength;
    int    uGlows;
};

struct LightParams {
    float4   uWorldX;
    float4   uWorldY;
    float4   uWorldDepth;
    float4   uWorldOrigin;
    float4   uViewport;
    float4x4 uSun;
    float4   uToSun;
    float4   uShadowInfo; // x=texel, y=px, z=spread, w=strength
    float4   uLightAt[8];
    float4   uLightColor[8];
    float4   uFogColor;   // rgb + fogOn in w
    float4   uFogMeta;    // x=offset, y=scale, z=near, w=aoStrength
    float4   uFlags;      // x=glows, y=attrOn, z=lightingOn, w=debug
    int      uLights;
    float    uKeepBlob;
    int      _pad[2];
    float4   uFogTable[9]; // 34 packed floats (9 * 4 = 36)
};

static inline float wrap_coord(float v, int repeat, int mirror) {
    if (repeat == 0) return clamp(v, 0.0, 0.9999);
    if (mirror != 0) return min(1.0 - abs(fmod(v, 2.0) - 1.0), 0.9999);
    return fract(v);
}

static inline float depth_at_px(depth2d<float> d, int2 p, int2 maxC) {
    return d.read(uint2(clamp(p, int2(0), maxC))) * 4096.0;
}

static inline float3 world_pos(int2 p, float w, float2 dsize, float4 vp, float3 wx, float3 wy, float3 wd, float3 wo) {
    float2 at = ((float2(p) + 0.5) / dsize - vp.xy) / vp.zw;
    return wx * ((at.x * 2.0 - 1.0) * w) + wy * ((1.0 - at.y * 2.0) * w) + wd * w + wo;
}

static inline float3 along_edge(int2 p, int2 st, float3 here, float w, depth2d<float> d, int2 maxC,
                                float2 dsize, float4 vp, float3 wx, float3 wy, float3 wd, float3 wo)
{
    float a1 = depth_at_px(d, p + st, maxC);
    float a2 = depth_at_px(d, p + st * 2, maxC);
    float b1 = depth_at_px(d, p - st, maxC);
    float b2 = depth_at_px(d, p - st * 2, maxC);
    float a = abs(2.0 / max(a1, 1e-6) - 1.0 / max(a2, 1e-6) - 1.0 / max(w, 1e-6));
    float b = abs(2.0 / max(b1, 1e-6) - 1.0 / max(b2, 1e-6) - 1.0 / max(w, 1e-6));
    return (a < b) ? (world_pos(p + st, a1, dsize, vp, wx, wy, wd, wo) - here)
                   : (here - world_pos(p - st, b1, dsize, vp, wx, wy, wd, wo));
}

// ---------------- Shadow map ----------------
struct ShadowOut {
    float4 pos [[position]];
    float2 tex;
};

vertex ShadowOut shadow_vs(uint vid [[vertex_id]], const device LightVert* verts [[buffer(0)]], constant ShadowParams& u [[buffer(1)]]) {
    LightVert v = verts[vid];
    float4 p = u.uSun * float4(float3(v.pos), 1.0);
    // Remap OpenGL Z [-1, 1] -> Metal Z [0, 1].
    p.z = p.z * 0.5 + 0.5 * p.w;
    return ShadowOut{p, float2(v.tex)};
}

fragment void shadow_fs(ShadowOut in [[stage_in]], constant ShadowParams& u [[buffer(1)]], texture2d_array<float> tex [[texture(0)]]) {
    if (u.uLayer >= 0) {
        float2 at = float2(wrap_coord(in.tex.x, u.uWrap.x, u.uWrap.z), wrap_coord(in.tex.y, u.uWrap.y, u.uWrap.w));
        uint2 sz = uint2(tex.get_width(), tex.get_height());
        uint2 c = min(uint2(at * float2(sz)), sz - 1u);
        if (tex.read(c, u.uLayer).a * 255.0 < 124.0) discard_fragment();
    }
}

// ---------------- Glow / blob shadow mask ----------------
struct GlowOut {
    float4 pos [[position]];
    float2 tex;
    float  depth;
};

vertex GlowOut glow_vs(uint vid [[vertex_id]], const device LightVert* verts [[buffer(0)]], constant GlowParams& u [[buffer(1)]]) {
    LightVert v = verts[vid];
    float3 a = float3(v.pos);
    float4 p = float4((2.0 * u.uViewport.x + u.uViewport.z - 1.0) * a.z + u.uViewport.z * a.x,
                      (2.0 * u.uViewport.y + u.uViewport.w - 1.0) * a.z - u.uViewport.w * a.y,
                      0.0, a.z);
    return GlowOut{p, float2(v.tex), a.z};
}

fragment float4 glow_fs(GlowOut in [[stage_in]], constant GlowParams& u [[buffer(1)]],
                        texture2d_array<float> tex [[texture(0)]], depth2d<float> depthTex [[texture(1)]])
{
    uint2 dsz = uint2(depthTex.get_width(), depthTex.get_height());
    float d = depthTex.read(min(uint2(in.pos.xy) * 2u, dsz - 1u)) * 4096.0;
    if (in.depth > (u.uSolid == 2 ? d * 1.002 : d * 1.01 + 0.03)) discard_fragment();
    float4 t = float4(1.0);
    if (u.uLayer >= 0) {
        float2 at = float2(wrap_coord(in.tex.x, u.uWrap.x, u.uWrap.z), wrap_coord(in.tex.y, u.uWrap.y, u.uWrap.w));
        uint2 sz = uint2(tex.get_width(), tex.get_height());
        t = tex.read(min(uint2(at * float2(sz)), sz - 1u), u.uLayer) *
            float4(255.0 / 252.0, 255.0 / 252.0, 255.0 / 252.0, 255.0 / 248.0);
    }
    t *= u.uColor;
    if (u.uSolid == 2) return float4(0.0, t.a, 0.0, 1.0);
    float k = (u.uSolid != 0) ? step(0.5, t.a) : t.a * smoothstep(0.4, 0.8, max(t.r, max(t.g, t.b)));
    return float4(k, 0.0, 0.0, 1.0);
}

// ---------------- Fullscreen vertex shader (top-down UVs) ----------------
struct FullOut {
    float4 pos [[position]];
    float2 uv;
};

vertex FullOut full_vs(uint vid [[vertex_id]]) {
    constexpr float2 pts[3] = { float2(0.0, 0.0), float2(2.0, 0.0), float2(0.0, 2.0) };
    float2 uv = pts[vid];
    return FullOut{float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0), uv};
}

// ---------------- Contact shadows (AO) ----------------
fragment float4 ao_fs(FullOut in [[stage_in]], constant AoParams& u [[buffer(0)]], depth2d<float> depthTex [[texture(0)]]) {
    int2 dsz = int2(int(depthTex.get_width()), int(depthTex.get_height()));
    int2 maxC = dsz - 1;
    int2 p = min(int2(in.pos.xy) * 2, maxC);
    float w = depth_at_px(depthTex, p, maxC);
    if (w >= 4095.9 || w < u.uNear) return float4(1.0);

    float3 wx = u.uWorldX.xyz, wy = u.uWorldY.xyz, wd = u.uWorldDepth.xyz, wo = u.uWorldOrigin.xyz;
    float3 at = world_pos(p, w, float2(dsz), u.uViewport, wx, wy, wd, wo);
    float3 n = normalize(cross(along_edge(p, int2(1, 0), at, w, depthTex, maxC, float2(dsz), u.uViewport, wx, wy, wd, wo),
                               along_edge(p, int2(0, 1), at, w, depthTex, maxC, float2(dsz), u.uViewport, wx, wy, wd, wo)) + float3(1e-9));
    if (dot(n, at - wo) > 0.0) n = -n;

    constexpr float R = 0.95;
    float2 uv_rad = clamp(float2(R) / max(u.uWorldScale * w, float2(1e-4)), float2(1.5) / float2(dsz), float2(0.06));
    constexpr float2 taps[8] = {
        float2( 0.35,  0.00), float2(-0.25,  0.25), float2( 0.00, -0.50), float2( 0.45,  0.45),
        float2(-0.70,  0.15), float2( 0.20, -0.82), float2(-0.65, -0.65), float2( 0.92, -0.25)
    };
    float occ = 0.0;
    for (int i = 0; i < 8; i++) {
        int2 q = clamp(p + int2(taps[i] * uv_rad * float2(dsz)), int2(0), maxC);
        float wq = depth_at_px(depthTex, q, maxC);
        if (wq >= 4095.9 || wq < u.uNear) continue;
        float3 diff = world_pos(q, wq, float2(dsz), u.uViewport, wx, wy, wd, wo) - at;
        float dist = length(diff);
        if (dist < 1e-4 || dist > R) continue;
        float cos_a = dot(n, diff / dist);
        float range = 1.0 - smoothstep(R * 0.30, R, dist);
        occ += max(cos_a - 0.22, 0.0) * range;
    }
    return float4(clamp(1.0 - occ * 0.62, 0.0, 1.0), 0.0, 0.0, 1.0);
}

fragment float4 ao_blur_fs(FullOut in [[stage_in]], constant BlurParams& u [[buffer(0)]],
                           texture2d<float> aoIn [[texture(0)]], depth2d<float> depthTex [[texture(1)]])
{
    constexpr sampler sLin(coord::normalized, address::clamp_to_edge, filter::linear);
    int2 dsz = int2(int(depthTex.get_width()), int(depthTex.get_height()));
    int2 maxC = dsz - 1;
    float cw = depth_at_px(depthTex, min(int2(in.pos.xy) * 2, maxC), maxC);
    float sum = aoIn.sample(sLin, in.uv).r * 0.26;
    float wsum = 0.26;
    constexpr float weights[2] = {0.24, 0.13};
    for (int i = 1; i <= 2; i++) {
        float fi = float(i);
        for (int s = -1; s <= 1; s += 2) {
            float2 suv = clamp(in.uv + u.uDir * (fi * float(s)), float2(0.0), float2(1.0));
            float sw = depth_at_px(depthTex, int2(suv * float2(dsz)), maxC);
            float dw = exp(-abs(sw - cw) / max(cw * 0.035, 0.03));
            float wt = weights[i - 1] * dw;
            sum += aoIn.sample(sLin, suv).r * wt;
            wsum += wt;
        }
    }
    return float4(sum / max(wsum, 1e-4), 0.0, 0.0, 1.0);
}

// ---------------- Bloom ----------------
static inline float3 sample_bloom(float2 p, int glows, texture2d<float> colTex, texture2d<float> glowTex, depth2d<float> depthTex) {
    if (glows == 0) return float3(0.0);
    constexpr sampler sLin(coord::normalized, address::clamp_to_edge, filter::linear);
    constexpr sampler sNear(coord::normalized, address::clamp_to_edge, filter::nearest);
    float4 c = colTex.sample(sLin, p);
    if (c.a < 0.01) return float3(0.0);
    if (depthTex.sample(sNear, p) * 4096.0 >= 4095.9) return float3(0.0);
    float own = glowTex.sample(sLin, p).r;
    if (own <= 0.0) return float3(0.0);
    float peak = max(c.r, max(c.g, c.b));
    return (c.rgb * c.a) * (own * smoothstep(0.30, 0.70, peak));
}

fragment float4 bloom_extract_fs(FullOut in [[stage_in]], constant BloomParams& u [[buffer(0)]],
                                 texture2d<float> colTex [[texture(0)]], texture2d<float> glowTex [[texture(1)]],
                                 depth2d<float> depthTex [[texture(2)]])
{
    float2 h = u.uTexel * 0.5;
    float3 a = sample_bloom(in.uv + float2(-h.x, -h.y), u.uGlows, colTex, glowTex, depthTex);
    float3 b = sample_bloom(in.uv + float2( h.x, -h.y), u.uGlows, colTex, glowTex, depthTex);
    float3 c = sample_bloom(in.uv + float2(-h.x,  h.y), u.uGlows, colTex, glowTex, depthTex);
    float3 d = sample_bloom(in.uv + float2( h.x,  h.y), u.uGlows, colTex, glowTex, depthTex);
    float wa = 1.0 / (1.0 + max(a.r, max(a.g, a.b)));
    float wb = 1.0 / (1.0 + max(b.r, max(b.g, b.b)));
    float wc = 1.0 / (1.0 + max(c.r, max(c.g, c.b)));
    float wd = 1.0 / (1.0 + max(d.r, max(d.g, d.b)));
    return float4((a * wa + b * wb + c * wc + d * wd) / (wa + wb + wc + wd), 1.0);
}

fragment float4 bloom_down_fs(FullOut in [[stage_in]], constant BloomParams& u [[buffer(0)]], texture2d<float> src [[texture(0)]]) {
    constexpr sampler sLin(coord::normalized, address::clamp_to_edge, filter::linear);
    float2 h = u.uTexel;
    float3 s = src.sample(sLin, in.uv + float2(-h.x, -h.y)).rgb +
               src.sample(sLin, in.uv + float2( h.x, -h.y)).rgb +
               src.sample(sLin, in.uv + float2(-h.x,  h.y)).rgb +
               src.sample(sLin, in.uv + float2( h.x,  h.y)).rgb;
    return float4(s * 0.25, 1.0);
}

fragment float4 bloom_up_fs(FullOut in [[stage_in]], constant BloomParams& u [[buffer(0)]], texture2d<float> src [[texture(0)]]) {
    constexpr sampler sLin(coord::normalized, address::clamp_to_edge, filter::linear);
    float2 h = u.uTexel * 0.75;
    float3 s = src.sample(sLin, in.uv + float2(-h.x, -h.y)).rgb +
               src.sample(sLin, in.uv + float2( h.x, -h.y)).rgb +
               src.sample(sLin, in.uv + float2(-h.x,  h.y)).rgb +
               src.sample(sLin, in.uv + float2( h.x,  h.y)).rgb;
    return float4(s * 0.25, 1.0);
}

fragment float4 bloom_add_fs(FullOut in [[stage_in]], constant BloomParams& u [[buffer(0)]],
                             texture2d<float> bloomTex [[texture(0)]], texture2d<float> glowTex [[texture(1)]])
{
    constexpr sampler sLin(coord::normalized, address::clamp_to_edge, filter::linear);
    float own = u.uGlows != 0 ? glowTex.sample(sLin, in.uv).r : 0.0;
    float halo = 1.0 - smoothstep(0.05, 0.85, own);
    return float4(bloomTex.sample(sLin, in.uv).rgb * (u.uStrength * halo), 1.0);
}

// ---------------- Main lighting composite ----------------
static inline float fog_table_at(constant LightParams& u, int i) {
    int idx = clamp(i, 0, 33);
    return u.uFogTable[idx >> 2][idx & 3];
}

static inline float fog_factor(constant LightParams& u, float w) {
    if (u.uFogColor.w == 0.0) return 0.0;
    float z = w * 4096.0;
    if (z <= u.uFogMeta.x) return fog_table_at(u, 0);
    float pos = clamp((z - u.uFogMeta.x) * u.uFogMeta.y, 0.0, 32.0);
    int idx = int(pos);
    float frac = pos - float(idx);
    return clamp(mix(fog_table_at(u, idx), fog_table_at(u, idx + 1), frac), 0.0, 1.0);
}

static inline float sunlight_at(constant LightParams& u, depth2d<float> shadowTex, float3 at, thread float& inside) {
    constexpr sampler sShadow(coord::normalized, address::clamp_to_edge, filter::linear, compare_func::less_equal);
    float3 s = (u.uSun * float4(at, 1.0)).xyz;
    float sz = s.z * 0.5 + 0.5;
    float2 edge = max(abs(s.xy), abs(s.zz));
    inside = 1.0 - smoothstep(0.85, 0.98, max(edge.x, edge.y));
    if (inside <= 0.0) return 1.0;
    // Flip Y for Metal top-down shadow map texture coordinates.
    float2 suv = float2(s.x * 0.5 + 0.5, 0.5 - s.y * 0.5);
    float lit = 0.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
            lit += shadowTex.sample_compare(sShadow, suv + float2(float(x), float(y)) * u.uShadowInfo.y * u.uShadowInfo.z, sz);
    return mix(1.0, lit / 9.0, inside);
}

fragment float4 light_fs(
    FullOut in [[stage_in]],
    constant LightParams& u [[buffer(0)]],
    texture2d<float> colTex [[texture(0)]],
    depth2d<float> depthTex [[texture(1)]],
    depth2d<float> shadowTex [[texture(2)]],
    texture2d<float> glowTex [[texture(3)]],
    texture2d<float> attrTex [[texture(4)]],
    texture2d<float> aoTex [[texture(5)]])
{
    constexpr sampler sLin(coord::normalized, address::clamp_to_edge, filter::linear);
    int2 sz = int2(int(depthTex.get_width()), int(depthTex.get_height()));
    int2 maxC = sz - 1;
    int2 p = clamp(int2(in.pos.xy), int2(0), maxC);
    float4 c = colTex.read(uint2(p));
    int debug = int(u.uFlags.w);
    float w = depth_at_px(depthTex, p, maxC);
    if (w >= 4095.9 || w < u.uFogMeta.z) {
        return (debug == 4) ? float4(1.0, 0.0, 0.0, c.a) : c;
    }

    float3 wx = u.uWorldX.xyz, wy = u.uWorldY.xyz, wd = u.uWorldDepth.xyz, wo = u.uWorldOrigin.xyz;
    float3 at = world_pos(p, w, float2(sz), u.uViewport, wx, wy, wd, wo);
    float3 n = normalize(cross(along_edge(p, int2(1, 0), at, w, depthTex, maxC, float2(sz), u.uViewport, wx, wy, wd, wo),
                               along_edge(p, int2(0, 1), at, w, depthTex, maxC, float2(sz), u.uViewport, wx, wy, wd, wo)) + float3(1e-9));
    if (dot(n, at - wo) > 0.0) n = -n;

    float2 gb = (u.uFlags.x != 0.0) ? glowTex.sample(sLin, (float2(p) + 0.5) / float2(sz)).rg : float2(0.0);
    float own = gb.r;
    float fog = fog_factor(u, w);
    float shade = 0.0;

    if (u.uFlags.z != 0.0) {
        float faces = smoothstep(0.05, 0.35, dot(n, u.uToSun.xyz));
        float inside = 0.0;
        if (faces > 0.0) shade = (1.0 - sunlight_at(u, shadowTex, at + n * u.uShadowInfo.x * 2.0, inside)) * faces;
        float4 attr = (u.uFlags.y != 0.0) ? attrTex.read(uint2(p)) : float4(0.0);
        float blob = max(gb.g, attr.a);
        float remove_blob = inside * faces * (1.0 - own) * (1.0 - u.uKeepBlob);
        shade *= 1.0 - u.uKeepBlob * smoothstep(0.0, 0.15, blob);
        if (blob > 0.0 && remove_blob > 0.0) {
            float fg = (u.uFogColor.w != 0.0 && (u.uFlags.y == 0.0 || attr.b > 0.5)) ? fog : 0.0;
            float3 base = max(c.rgb - u.uFogColor.rgb * fg, float3(0.0));
            float3 lifted = min(u.uFogColor.rgb * fg + base / max(1.0 - blob * remove_blob, 0.25), float3(1.0));
            if (fg > 0.0) {
                float3 ground_max = float3(0.0);
                int found = 0;
                constexpr float2 dirs[8] = {
                    float2(1.0, 0.0), float2(-1.0, 0.0), float2(0.0, 1.0), float2(0.0, -1.0),
                    float2(0.707, 0.707), float2(-0.707, 0.707), float2(0.707, -0.707), float2(-0.707, -0.707)
                };
                float h_px = float(sz.y);
                for (int r = 0; r < 3 && found == 0; r++) {
                    float rad = h_px * (r == 0 ? 0.025 : (r == 1 ? 0.055 : 0.10));
                    for (int i = 0; i < 8; i++) {
                        int2 q = clamp(p + int2(dirs[i] * rad), int2(0), maxC);
                        float wq = depth_at_px(depthTex, q, maxC);
                        if (abs(wq - w) > w * 0.08) continue;
                        float bq = (u.uFlags.x != 0.0) ? glowTex.sample(sLin, (float2(q) + 0.5) / float2(sz)).g : 0.0;
                        if (u.uFlags.y != 0.0) bq = max(bq, attrTex.read(uint2(q)).a);
                        if (bq < 0.05) { ground_max = max(ground_max, colTex.read(uint2(q)).rgb); found++; }
                    }
                }
                if (found > 0) lifted = min(lifted, max(c.rgb, ground_max));
            }
            float3 beside = float3(0.0);
            bool edge = false;
            for (int i = 0; i < 8; i++) {
                int2 off = int2(i < 3 ? i - 1 : (i < 5 ? i * 2 - 7 : i - 6), i < 3 ? -1 : (i < 5 ? 0 : 1)) * 3;
                int2 q = clamp(p + off, int2(0), maxC);
                if (abs(depth_at_px(depthTex, q, maxC) - w) > w * 0.08) continue;
                float bq = (u.uFlags.x != 0.0) ? glowTex.sample(sLin, (float2(q) + 0.5) / float2(sz)).g : 0.0;
                if (u.uFlags.y != 0.0) bq = max(bq, attrTex.read(uint2(q)).a);
                if (bq < 0.05) { beside = max(beside, colTex.read(uint2(q)).rgb); edge = true; }
            }
            if (edge) lifted = min(lifted, max(c.rgb, beside));
            c.rgb = lifted;
        }
        shade *= (1.0 - own) * (1.0 - fog);
    }

    float ao_dark = 0.0;
    if (u.uFogMeta.w > 0.0) {
        float ao = aoTex.sample(sLin, (float2(p) + 0.5) / float2(sz)).r;
        ao_dark = (1.0 - ao) * u.uFogMeta.w * (1.0 - own) * (1.0 - fog);
    }
    float combined_shade = max(shade * u.uShadowInfo.w, ao_dark);
    float luma = dot(c.rgb, float3(0.3, 0.59, 0.11));
    float3 result = c.rgb * mix(float3(1.0), float3(0.52, 0.56, 0.72), combined_shade * smoothstep(0.03, 0.3, luma));
    float3 glow = float3(0.0);
    if (u.uFlags.z != 0.0) {
        for (int i = 0; i < u.uLights; i++) {
            float3 to = u.uLightAt[i].xyz + float3(0.0, 0.6, 0.0) - at;
            float d = length(to), k = clamp(1.0 - d / u.uLightAt[i].w, 0.0, 1.0);
            glow += u.uLightColor[i].rgb * u.uLightColor[i].rgb *
                    (u.uLightColor[i].a * k * k * max(0.35 + 0.65 * dot(n, to / max(d, 0.001)), 0.0));
        }
        float most = max(glow.r, max(glow.g, glow.b));
        if (most > 0.25) glow *= (0.25 + (most - 0.25) / (1.0 + (most - 0.25) / 0.3)) / most;
        glow *= 1.0 - own;
        float3 lit = mix(c.rgb, float3(luma), 0.4) * glow * 2.0;
        result += lit * (1.0 - result);
    }

    if (debug == 1) result = float3(1.0 - combined_shade);
    if (debug == 2) result = n * 0.5 + 0.5;
    if (debug == 3) result = glow;
    if (debug == 5) result = c.rgb;
    if (debug == 7) result = float3(own);
    return float4(min(result, float3(1.0)), c.a);
}
)MSL";

}  // namespace ntr::mtl_shaders
