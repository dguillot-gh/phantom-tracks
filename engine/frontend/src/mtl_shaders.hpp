// Pure Metal Shading Language (MSL) sources for MetalPresenter (mtl_present.mm).
// Covers the core 2D/UI/screen presenter (modes 0..9), all 10 screen filters (from screen_filter_glsl.hpp),
// AMD FSR 1.0 (EASU + RCAS), and Snapdragon GSR 1 (from upscaler_glsl.hpp).
#pragma once

namespace ntr::mtl_shaders {

inline constexpr const char* kPresentMsl = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct VertexIn {
    float2 pos [[attribute(0)]];
    float2 uv  [[attribute(1)]];
};

struct VertexOut {
    float4 position [[position]];
    float2 uv;
    float2 pos;
};

struct PresentUniforms {
    float2 view;
    float shift;
    float layer;
    float4 color;
    float4 rect;
    float radius;
    float border;
    float fade;
    int mode;
    int swap;
    int _pad0;
    int _pad1;
    int _pad2;
};

vertex VertexOut present_vs(VertexIn in [[stage_in]],
                            constant PresentUniforms& u [[buffer(1)]]) {
    VertexOut out;
    out.uv = in.uv;
    out.pos = in.pos;
    float x = in.pos.x / u.view.x * 2.0 - 1.0;
    float y = 1.0 - (in.pos.y + u.shift) / u.view.y * 2.0;
    out.position = float4(x, y, 0.0, 1.0);
    return out;
}

static inline float3 bluer(float3 a, float3 b) {
    return (b.b > a.b + 0.02 && b.r < 0.75 * b.b) ? b : a;
}

static inline bool is_backdrop(float3 c, float3 a, float3 b) {
    float ka = dot(c, a) / max(dot(a, a), 0.0001);
    float kb = dot(c, b) / max(dot(b, b), 0.0001);
    float3 w = float3(1.0) - a;
    float kw = dot(c - a, w) / max(dot(w, w), 0.0001);
    return min(distance(c, a), distance(c, b)) <= 0.04 ||
           (ka > 0.6 && ka < 1.0 && distance(c, a * ka) < 0.05) ||
           (kb > 0.6 && kb < 1.0 && distance(c, b * kb) < 0.05) ||
           (kw > 0.0 && kw < 0.8 && distance(c, a + w * kw) < 0.06);
}

static inline bool bare_column(texture2d_array<float> tex, sampler smp, uint layer, float x, float3 a, float3 b) {
    int n = 0;
    for (int i = 0; i < 5; i++) {
        float3 col = tex.sample(smp, float2(x, 0.3 + 0.12 * float(i)), layer).rgb;
        n += is_backdrop(col, a, b) ? 1 : 0;
    }
    return n >= 3;
}

static inline bool below_surface(texture2d_array<float> tex, sampler smp, uint layer,
                                 float2 uv, float4 rect, float3 c, float out_by, bool left, float3 a, float3 b) {
    if (out_by <= 0.0 || uv.y > 0.4 || (left && uv.y < 17.0 * rect.z) || c.r > c.g + 0.04) return false;
    float sx = left ? 0.5 * rect.y : 1.0 - 0.5 * rect.y;
    if (is_backdrop(tex.sample(smp, float2(sx, 0.5 * rect.z), layer).rgb, a, b)) return false;
    for (int i = 0; i < 8; i++) {
        float y = uv.y + float(i) * 2.5 * rect.z;
        for (int k = 0; k < 3; k++) {
            float x = rect.x + (3.0 + 5.0 * float(k)) * rect.y;
            float3 w = tex.sample(smp, float2(left ? x : 1.0 - x, y), layer).rgb;
            if (max(w.r, w.g) > 0.16) return false;
        }
    }
    return true;
}

fragment float4 present_fs(VertexOut in [[stage_in]],
                           constant PresentUniforms& u [[buffer(1)]],
                           texture2d_array<float> tex [[texture(0)]],
                           texture2d<float> font_tex [[texture(1)]],
                           texture2d<float> image_tex [[texture(2)]],
                           sampler tex_smp [[sampler(0)]],
                           sampler font_smp [[sampler(1)]],
                           sampler image_smp [[sampler(2)]]) {
    float4 oColor;
    uint layer = uint(max(0.0, u.layer + 0.5));
    if (u.mode == 0) {
        float3 c = tex.sample(tex_smp, in.uv, layer).rgb;
        oColor = float4(u.swap == 1 ? c.bgr : c, 1.0);
    } else if (u.mode == 1) {
        oColor = u.color;
    } else if (u.mode == 3) {
        float2 h = u.rect.zw * 0.5;
        float2 q = abs(in.pos - u.rect.xy - h) - (h - float2(u.radius));
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - u.radius;
        float a = clamp(0.5 - d, 0.0, 1.0);
        if (u.border > 0.0) a *= clamp(0.5 + d + u.border, 0.0, 1.0);
        oColor = float4(u.color.rgb, u.color.a * a);
    } else if (u.mode == 4) {
        float4 c = image_tex.sample(image_smp, in.uv);
        oColor = float4(c.rgb, c.a * u.color.a);
    } else if (u.mode == 5) {
        float4 c = tex.sample(tex_smp, in.uv, 0);
        oColor = (u.swap == 1 ? c.bgra : c) * u.color;
    } else if (u.mode == 6) {
        // Metal window coordinates are already top-left origin.
        float2 px = in.position.xy;
        float2 d = max(u.rect.xy - px, px - u.rect.zw);
        float dist = length(max(d, 0.0));
        oColor = float4(u.color.rgb, u.color.a * (1.0 - smoothstep(0.0, u.radius, dist)));
    } else if (u.mode == 7) {
        float4 t = image_tex.sample(image_smp, in.uv);
        oColor = u.radius > 0.5 ? float4(u.color.rgb, u.color.a * t.a) : float4(t.rgb, t.a * u.border);
    } else if (u.mode == 8) {
        float3 c = tex.sample(tex_smp, in.uv, layer).rgb;
        bool left = in.uv.x < 0.5;
        float out_by = u.rect.x - (left ? in.uv.x : 1.0 - in.uv.x);
        float3 a = tex.sample(tex_smp, float2(0.5 * u.rect.y, 0.5 * u.rect.z), layer).rgb;
        float3 b = tex.sample(tex_smp, float2(1.0 - 0.5 * u.rect.y, 0.1), layer).rgb;
        for (int i = 1; i <= 4; i++) {
            float v = 0.2 * float(i);
            a = bluer(a, tex.sample(tex_smp, float2(0.5 * u.rect.y, v), layer).rgb);
            b = bluer(b, tex.sample(tex_smp, float2(1.0 - 0.5 * u.rect.y, v), layer).rgb);
        }
        float outward = left ? -u.rect.y : u.rect.y;
        if (out_by <= 0.0 && !bare_column(tex, tex_smp, layer, in.uv.x, a, b) &&
            !bare_column(tex, tex_smp, layer, in.uv.x + outward, a, b)) {
            discard_fragment();
        }
        float x = left ? u.rect.x + 2.0 * u.rect.y : 1.0 - u.rect.x - 2.0 * u.rect.y;
        if (bare_column(tex, tex_smp, layer, x, a, b)) x -= 3.0 * outward;
        float v0 = left ? 46.0 * u.rect.z : 0.0;
        float v1 = left ? 1.0 - 34.0 * u.rect.z : 1.0;
        float3 sum = float3(0.0);
        for (int i = -4; i <= 4; i++) {
            sum += tex.sample(tex_smp, float2(x, clamp(in.uv.y + float(i) * 3.0 * u.rect.z, v0, v1)), layer).rgb;
        }
        float3 e = sum / 9.0;
        e.rg = min(e.rg, float2(1.0, 1.25) * e.b);
        float3 d = a - e;
        float t = clamp(dot(c - e, d) / max(dot(d, d), 0.0001), 0.0, 1.0);
        float3 mixed = e + d * t;
        bool bare = is_backdrop(c, a, b) || below_surface(tex, tex_smp, layer, in.uv, u.rect, c, out_by, left, a, b);
        bool last = out_by < 7.0 * u.rect.y && bare_column(tex, tex_smp, layer, in.uv.x + outward, a, b) &&
                    !bare_column(tex, tex_smp, layer, in.uv.x - outward, a, b);
        if (!bare && out_by >= 3.0 * u.rect.y && !last) discard_fragment();
        if (!bare && (t < 0.15 || distance(c, mixed) > 0.1)) {
            oColor = float4(c, u.fade);
            return oColor;
        }
        oColor = float4(mix(e, u.color.rgb, clamp(out_by / u.rect.x, 0.0, 1.0) * 0.7), 1.0);
    } else if (u.mode == 9) {
        float2 h = u.rect.zw * 0.5;
        float2 q = abs(in.pos - u.rect.xy - h) - (h - float2(u.radius));
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - u.radius;
        float3 c = tex.sample(tex_smp, in.uv, layer).rgb;
        oColor = float4(u.swap == 1 ? c.bgr : c, u.color.a * clamp(0.5 - d, 0.0, 1.0));
    } else if (u.mode == 10) {
        int2 size = int2(int(image_tex.get_width()), int(image_tex.get_height()));
        float2 at = in.uv * float2(size) - 0.5;
        float2 base = floor(at);
        float2 f = clamp((at - base - 0.5) / clamp(fwidth(at), 0.0001, 1.0) + 0.5, 0.0, 1.0);
        float4 c = float4(0.0);
        for (int i = 0; i < 4; i++) {
            int2 d = int2(i & 1, i >> 1);
            float4 t = image_tex.read(uint2(clamp(int2(base) + d, int2(0), size - 1)), 0);
            c += float4(t.rgb * t.a, t.a) * (d.x == 1 ? f.x : 1.0 - f.x) * (d.y == 1 ? f.y : 1.0 - f.y);
        }
        oColor = float4(c.rgb / max(c.a, 0.0001), c.a * u.color.a);
    } else if (u.mode == 11) {
        float4 c = image_tex.sample(image_smp, in.uv);
        oColor = float4(c.rgb / max(c.a, 0.0001), c.a * u.color.a);
    } else {
        float cov = font_tex.sample(font_smp, in.uv).r;
        oColor = float4(u.color.rgb, u.color.a * cov);
    }
    oColor.a *= u.fade;
    return oColor;
}

// ---- Screen filters (all 10 modes) ----
struct FilterUniforms {
    float2 view;
    float shift;
    float layer;
    float fade;
    int swap;
    int filter_id;
    int _pad;
    float4 src;      // (w, h, 1/w, 1/h)
    float4 grid;     // (w, h, 1/w, 1/h)
    float4 dst;      // (w, h, 1/w, 1/h)
    float4 opts;     // (strength, 0, 0, 0)
    float4 crop;     // (u0, v0, spanU, spanV)
    float4 tex_info; // (texW, texH, 0, 0)
};

vertex VertexOut filter_vs(VertexIn in [[stage_in]],
                           constant FilterUniforms& u [[buffer(1)]]) {
    VertexOut out;
    out.uv = in.uv;
    out.pos = in.pos;
    float x = in.pos.x / u.view.x * 2.0 - 1.0;
    float y = 1.0 - (in.pos.y + u.shift) / u.view.y * 2.0;
    out.position = float4(x, y, 0.0, 1.0);
    return out;
}

static inline float2 f_local_uv(float2 uv, float4 crop) {
    return clamp((uv - crop.xy) / crop.zw, 0.0, 1.0);
}

static inline float3 f_sample(texture2d_array<float> tex, sampler smp, uint layer, int swap,
                              float4 crop, float2 uv_local) {
    float2 tuv = crop.xy + clamp(uv_local, 0.0, 1.0) * crop.zw;
    float3 c = tex.sample(smp, tuv, layer).rgb;
    return swap == 1 ? c.bgr : c;
}

static inline float3 f_texel(texture2d_array<float> tex, uint layer, int swap,
                             float4 crop, float4 tex_info, int2 p) {
    int2 p0 = int2(floor(crop.xy * tex_info.xy + 0.001));
    int2 span = max(int2(floor(crop.zw * tex_info.xy + 0.5)), int2(1));
    int2 tp = clamp(p0 + clamp(p, int2(0), span - 1), int2(0), int2(tex_info.xy) - 1);
    float3 c = tex.read(uint2(tp), layer, 0).rgb;
    return swap == 1 ? c.bgr : c;
}

static inline float3 f_sharp(texture2d_array<float> tex, sampler smp, uint layer, int swap,
                             float4 crop, float4 src, float4 dst, float2 local_uv) {
    float2 pos = local_uv * src.xy;
    float2 sc = max(floor(dst.xy * src.zw), float2(1.0));
    float2 region = 0.5 - 0.5 / sc;
    float2 d = fract(pos) - 0.5;
    float2 f = (d - clamp(d, -region, region)) * sc + 0.5;
    float2 uv_s = (floor(pos) + f) * src.zw;
    return f_sample(tex, smp, layer, swap, crop, uv_s);
}

static inline float f_scanline(float source_y, float scale_y) {
    float fp = 1.0 / max(scale_y, 0.0001);
    float line = 0.0;
    for (int tap = 0; tap < 8; tap++) {
        float off = ((float(tap) + 0.5) / 8.0 - 0.5) * fp;
        float phase = fract(source_y + off);
        float dark = 1.0 - smoothstep(0.16, 0.18, abs(phase - 0.75));
        line += 1.0 - 0.30 * dark;
    }
    return line / 8.0;
}

static inline float f_row_gap(float source_y, float scale_y, float gap_width) {
    float fp = 1.0 / max(scale_y, 0.0001);
    float gap = 0.0;
    for (int tap = 0; tap < 8; tap++) {
        float off = ((float(tap) + 0.5) / 8.0 - 0.5) * fp;
        float phase = fract(source_y + off);
        gap += smoothstep(0.0, gap_width, 1.0 - phase);
    }
    return gap / 8.0;
}

static inline float yuv_diff(float3 a, float3 b) {
    float3 d = a - b;
    float y = dot(d, float3(0.299, 0.587, 0.114));
    float u = dot(d, float3(-0.169, -0.331, 0.5));
    float v = dot(d, float3(0.5, -0.419, -0.081));
    return abs(y) * 48.0 + abs(u) * 7.0 + abs(v) * 6.0;
}

static inline bool same_col(float3 a, float3 b) { return yuv_diff(a, b) < 1.0; }
static inline float3 to_lin(float3 c) { return pow(max(c, 0.0), float3(2.2)); }
static inline float3 to_srgb(float3 c) { return pow(clamp(c, 0.0, 1.0), float3(1.0 / 2.2)); }
static inline float bend_scale(float x, float y, float s) {
    float r2 = x * x + y * y;
    return 1.0 + 0.10 * s * r2;
}
static inline float3 col_eq(float3 a, float3 b) { return step(abs(a - b), float3(0.08)); }
static inline bool vec_one(float3 v) { return v.x > 0.5 && v.y > 0.5 && v.z > 0.5; }

fragment float4 filter_fs(VertexOut in [[stage_in]],
                          constant FilterUniforms& u [[buffer(1)]],
                          texture2d_array<float> tex [[texture(0)]],
                          sampler smp [[sampler(0)]]) {
    uint layer = uint(max(0.0, u.layer + 0.5));
    float2 luv = f_local_uv(in.uv, u.crop);
    float strength = u.opts.x;
    float3 outc = float3(0.0);

    if (u.filter_id == 1) { // Sharp
        outc = f_sharp(tex, smp, layer, u.swap, u.crop, u.src, u.dst, luv);
    } else if (u.filter_id == 2) { // Smooth
        float2 pos = luv * u.src.xy;
        int2 ip = int2(floor(pos));
        float2 fp = fract(pos);
        int2 dir = int2(fp.x < 0.5 ? -1 : 1, fp.y < 0.5 ? -1 : 1);
        float3 e = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ip);
        float3 h = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ip + int2(dir.x, 0));
        float3 v = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ip + int2(0, dir.y));
        float3 c = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ip + dir);
        float3 ho = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ip - int2(dir.x, 0));
        float3 vo = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ip - int2(0, dir.y));
        outc = e;
        if (same_col(h, v) && !same_col(e, h) && (!same_col(h, ho) || !same_col(v, vo) || same_col(c, h))) {
            float2 q = abs(fp - 0.5) * 2.0;
            float d = q.x + q.y;
            float aa = max(fwidth(d), 0.02) * 0.75;
            float w = smoothstep(1.0 - aa, 1.0 + aa, d) * strength;
            outc = mix(e, h, w);
        }
    } else if (u.filter_id == 3) { // CRT
        if (strength <= 0.0) {
            outc = f_sample(tex, smp, layer, u.swap, u.crop, luv);
        } else {
            float2 pos = luv * u.grid.xy;
            float iy = floor(pos.y);
            float fy = fract(pos.y) - 0.5;
            float ny = fy < 0.0 ? iy - 1.0 : iy + 1.0;
            float dx = 0.35 * u.grid.z;
            float ya = (iy + 0.5) * u.grid.w;
            float yb = clamp(ny + 0.5, 0.5, u.grid.y - 0.5) * u.grid.w;
            float3 a = to_lin(f_sample(tex, smp, layer, u.swap, u.crop, float2(luv.x, ya))) * 0.60 +
                       (to_lin(f_sample(tex, smp, layer, u.swap, u.crop, float2(luv.x - dx, ya))) +
                        to_lin(f_sample(tex, smp, layer, u.swap, u.crop, float2(luv.x + dx, ya)))) * 0.20;
            float3 b = to_lin(f_sample(tex, smp, layer, u.swap, u.crop, float2(luv.x, yb))) * 0.60 +
                       (to_lin(f_sample(tex, smp, layer, u.swap, u.crop, float2(luv.x - dx, yb))) +
                        to_lin(f_sample(tex, smp, layer, u.swap, u.crop, float2(luv.x + dx, yb)))) * 0.20;
            float3 wa = mix(float3(0.30), float3(0.45), sqrt(a));
            float3 wb = mix(float3(0.30), float3(0.45), sqrt(b));
            float3 beam = a * exp(-0.5 * (fy * fy) / (wa * wa)) +
                          b * exp(-0.5 * ((1.0 - abs(fy)) * (1.0 - abs(fy))) / (wb * wb));
            beam *= 1.25 * mix(1.0, f_scanline(pos.y, u.dst.y * u.grid.w), strength);
            float3 mask = float3(1.0);
            if (u.dst.x * u.grid.z >= 3.0) {
                int col = int(fmod(in.position.x, 3.0));
                mask = col == 0 ? float3(1.0, 0.7, 0.7) : col == 1 ? float3(0.7, 1.0, 0.7) : float3(0.7, 0.7, 1.0);
                beam *= 1.2;
            }
            float3 plain = to_lin(f_sample(tex, smp, layer, u.swap, u.crop, luv));
            outc = to_srgb(mix(plain, beam * mask, strength));
        }
    } else if (u.filter_id == 4) { // Scanlines
        if (strength <= 0.0) outc = f_sample(tex, smp, layer, u.swap, u.crop, luv);
        else outc = f_sharp(tex, smp, layer, u.swap, u.crop, u.src, u.dst, luv) *
                    mix(1.0, f_scanline(luv.y * u.grid.y, u.dst.y * u.grid.w), strength);
    } else if (u.filter_id == 5 || u.filter_id == 7) { // LCD Grid (+ Handheld)
        float3 color = f_sharp(tex, smp, layer, u.swap, u.crop, u.src, u.dst, luv);
        float3 c = color;
        if (u.filter_id == 7) {
            float3 gray = float3(dot(color, float3(0.299, 0.587, 0.114)));
            c = pow(clamp(mix(gray, color, 0.55), 0.0, 1.0), float3(1.15));
            c.r *= 1.06; c.b *= 0.92;
        }
        float2 pos = luv * u.grid.xy;
        float2 sc = max(floor(u.dst.xy * u.grid.zw), float2(1.0));
        float t = fract(pos.x), w = 0.04;
        float bR = 1.0 - smoothstep(1.0 / 3.0 - w, 1.0 / 3.0 + w, t);
        float bG = smoothstep(1.0 / 3.0 - w, 1.0 / 3.0 + w, t) * (1.0 - smoothstep(2.0 / 3.0 - w, 2.0 / 3.0 + w, t));
        float bB = smoothstep(2.0 / 3.0 - w, 2.0 / 3.0 + w, t);
        float3 weights = float3(0.95 + 0.15 * bR, 0.95 + 0.15 * bG, 0.95 + 0.15 * bB);
        float3 sub = mix(float3(1.0), weights, smoothstep(2.0, 4.0, sc.x));
        float minScale = min(sc.x, sc.y);
        float scale_y = u.dst.y * u.grid.w;
        float gw = min(1.0 / max(u.filter_id == 7 ? minScale : scale_y, 1.0), 0.15);
        float gapFade = smoothstep(1.0, 2.0, minScale);
        float gap = smoothstep(0.0, gw, 1.0 - fract(pos.x)) * f_row_gap(pos.y, scale_y, gw);
        float gf = 2.0 * gw - gw * gw;
        float denom = max(1.0 - gf * 0.22 * strength * gapFade, 0.5);
        float3 masked = c * sub * mix(1.0, mix(0.78, 1.0, gap), gapFade);
        outc = clamp(mix(color, masked, strength) * (1.0 / denom), 0.0, 1.0);
    } else if (u.filter_id == 6) { // Handheld Color
        float3 color = f_sharp(tex, smp, layer, u.swap, u.crop, u.src, u.dst, luv);
        float3 gray = float3(dot(color, float3(0.299, 0.587, 0.114)));
        float3 washed = pow(clamp(mix(gray, color, 0.55), 0.0, 1.0), float3(1.15));
        washed.r *= 1.06; washed.b *= 0.92;
        outc = clamp(mix(color, washed, strength), 0.0, 1.0);
    } else if (u.filter_id == 8) { // CRT Plus
        if (strength <= 0.0) {
            outc = f_sample(tex, smp, layer, u.swap, u.crop, luv);
        } else {
            float2 cc = luv * 2.0 - 1.0;
            float r2 = dot(cc, cc);
            cc *= bend_scale(cc.x, cc.y, strength);
            float2 uv = cc * 0.5 + 0.5;
            if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) return float4(0.0, 0.0, 0.0, u.fade);
            float3 plain = to_lin(f_sample(tex, smp, layer, u.swap, u.crop, uv));
            float scan = mix(1.0, f_scanline(uv.y * u.grid.y, u.dst.y * u.grid.w), strength);
            float3 mask = float3(1.0);
            if (u.dst.x * u.grid.z >= 2.0) {
                int col = int(fmod(in.position.x, 3.0));
                mask = col == 0 ? float3(1.15, 0.8, 0.8) : col == 1 ? float3(0.8, 1.15, 0.8) : float3(0.8, 0.8, 1.15);
                mask = mix(float3(1.0), mask, strength);
            }
            float3 bloom = float3(0.0);
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                    bloom += to_lin(f_sample(tex, smp, layer, u.swap, u.crop, uv + float2(float(dx), float(dy)) * u.grid.zw));
            bloom = smoothstep(0.3, 0.8, bloom / 9.0) * (bloom / 9.0) * 0.4 * strength;
            outc = to_srgb((plain * scan * mask + bloom) * (1.0 - 0.35 * strength * r2));
        }
    } else if (u.filter_id == 9) { // Edge Smoothing
        float2 pos = luv * u.src.xy;
        int2 ic = int2(floor(pos));
        float3 a = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ic + int2(-1, -1));
        float3 b = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ic + int2( 0, -1));
        float3 c = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ic + int2( 1, -1));
        float3 d = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ic + int2(-1,  0));
        float3 e = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ic);
        float3 f = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ic + int2( 1,  0));
        float3 g = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ic + int2(-1,  1));
        float3 h = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ic + int2( 0,  1));
        float3 i = f_texel(tex, layer, u.swap, u.crop, u.tex_info, ic + int2( 1,  1));
        float3 col = e;
        if (vec_one(col_eq(a, d)) && vec_one(col_eq(a, b)) && !vec_one(col_eq(a, e))) col = mix(col, a, 0.5 * strength);
        if (vec_one(col_eq(c, b)) && vec_one(col_eq(c, f)) && !vec_one(col_eq(c, e))) col = mix(col, c, 0.5 * strength);
        if (vec_one(col_eq(g, d)) && vec_one(col_eq(g, h)) && !vec_one(col_eq(g, e))) col = mix(col, g, 0.5 * strength);
        if (vec_one(col_eq(i, f)) && vec_one(col_eq(i, h)) && !vec_one(col_eq(i, e))) col = mix(col, i, 0.5 * strength);
        float2 fr = fract(pos);
        float3 bilin = mix(mix(e, f, fr.x), mix(h, i, fr.x), fr.y);
        outc = clamp(mix(col, bilin, (1.0 - strength) * 0.25), 0.0, 1.0);
    } else if (u.filter_id == 10) { // DS Colour
        float3 c = f_texel(tex, layer, u.swap, u.crop, u.tex_info, int2(floor(luv * u.src.xy)));
        float3 graded = c * 0.85 + 0.06;
        float luma = dot(graded, float3(0.299, 0.587, 0.114));
        graded = mix(graded, float3(luma), 0.35) * float3(0.92, 0.95, 1.08);
        graded = pow(clamp(graded, 0.0, 1.0), float3(0.9));
        outc = clamp(mix(c, graded, strength), 0.0, 1.0);
    } else {
        outc = f_sample(tex, smp, layer, u.swap, u.crop, luv);
    }
    return float4(outc, u.fade);
}

// ---- Spatial Upscalers (FSR 1.0 EASU + RCAS, Snapdragon GSR 1) ----
struct EasuUniforms {
    float4 con0;
    int4 crop_bounds;
    int layer;
    int swap;
    int _p0;
    int _p1;
};

struct RcasUniforms {
    float2 view;
    float shift;
    float fade;
    int2 dst_size;
    float sharpness;
    int _p0;
};

struct GsrUniforms {
    float2 view;
    float shift;
    float fade;
    int4 crop_bounds;
    int layer;
    int swap;
    float sharpness;
    int _p0;
};

vertex float4 easu_vs(uint vid [[vertex_id]]) {
    float2 p = float2(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0);
    return float4(p, 0.0, 1.0);
}

static inline float3 fsr_fetch(texture2d_array<float> tex, int layer, int swap, int4 cb, int2 lp) {
    int2 tp = clamp(cb.xy + lp, cb.xy, cb.zw);
    float3 c = tex.read(uint2(tp), uint(layer), 0).rgb;
    return swap == 1 ? c.bgr : c;
}
static inline float fsr_luma(float3 c) { return 0.5 * c.g + 0.25 * (c.r + c.b); }

static inline void fsr_easu_tap(thread float3& aC, thread float& aW, float2 off, float2 dir, float2 len2,
                                float lob, float clp, float3 c) {
    float2 v = float2(off.x * dir.x + off.y * dir.y, off.x * (-dir.y) + off.y * dir.x) * len2;
    float d2 = min(dot(v, v), clp);
    float wB = (2.0 / 5.0) * d2 - 1.0;
    float wA = lob * d2 - 1.0;
    wB *= wB; wA *= wA;
    wB = (25.0 / 16.0) * wB - (25.0 / 16.0 - 1.0);
    float w = wB * wA;
    aC += c * w; aW += w;
}

static inline void fsr_easu_set(thread float2& dir, thread float& len, float2 pp,
                                bool biS, bool biT, bool biU, bool biV,
                                float lA, float lB, float lC, float lD, float lE) {
    float w = 0.0;
    if (biS) w = (1.0 - pp.x) * (1.0 - pp.y);
    if (biT) w = pp.x * (1.0 - pp.y);
    if (biU) w = (1.0 - pp.x) * pp.y;
    if (biV) w = pp.x * pp.y;
    float lenX = max(abs(lD - lC), abs(lC - lB));
    lenX = lenX > 0.0 ? (1.0 / lenX) : 0.0;
    float dirX = lD - lB;
    dir.x += dirX * w;
    lenX = clamp(abs(dirX) * lenX, 0.0, 1.0);
    len += lenX * lenX * w;
    float lenY = max(abs(lE - lC), abs(lC - lA));
    lenY = lenY > 0.0 ? (1.0 / lenY) : 0.0;
    float dirY = lE - lA;
    dir.y += dirY * w;
    lenY = clamp(abs(dirY) * lenY, 0.0, 1.0);
    len += lenY * lenY * w;
}

fragment float4 easu_fs(float4 pos [[position]],
                        constant EasuUniforms& u [[buffer(1)]],
                        texture2d_array<float> tex [[texture(0)]]) {
    float2 pp = (pos.xy - float2(0.5)) * u.con0.xy + u.con0.zw;
    float2 fp = floor(pp);
    int2 base = int2(fp);
    pp -= fp;

    float3 b = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 0, -1));
    float3 c = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 1, -1));
    float3 e = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2(-1,  0));
    float3 f = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 0,  0));
    float3 g = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 1,  0));
    float3 h = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 2,  0));
    float3 i = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2(-1,  1));
    float3 j = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 0,  1));
    float3 k = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 1,  1));
    float3 l = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 2,  1));
    float3 n = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 0,  2));
    float3 o = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2( 1,  2));

    float2 dir = float2(0.0);
    float len = 0.0;
    fsr_easu_set(dir, len, pp, true,  false, false, false, fsr_luma(b), fsr_luma(e), fsr_luma(f), fsr_luma(g), fsr_luma(j));
    fsr_easu_set(dir, len, pp, false, true,  false, false, fsr_luma(c), fsr_luma(f), fsr_luma(g), fsr_luma(h), fsr_luma(k));
    fsr_easu_set(dir, len, pp, false, false, true,  false, fsr_luma(f), fsr_luma(i), fsr_luma(j), fsr_luma(k), fsr_luma(n));
    fsr_easu_set(dir, len, pp, false, false, false, true,  fsr_luma(g), fsr_luma(j), fsr_luma(k), fsr_luma(l), fsr_luma(o));

    float dirR = dot(dir, dir);
    dir = (dirR < (1.0 / 32768.0)) ? float2(1.0, 0.0) : dir * rsqrt(dirR);
    len = (len * 0.5) * (len * 0.5);
    float stretch = dot(dir, dir) / max(abs(dir.x), abs(dir.y));
    float2 len2 = float2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
    float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
    float clp = 1.0 / lob;

    float3 min4 = min(min(f, g), min(j, k));
    float3 max4 = max(max(f, g), max(j, k));
    float3 aC = float3(0.0);
    float aW = 0.0;
    fsr_easu_tap(aC, aW, float2( 0.0, -1.0) - pp, dir, len2, lob, clp, b);
    fsr_easu_tap(aC, aW, float2( 1.0, -1.0) - pp, dir, len2, lob, clp, c);
    fsr_easu_tap(aC, aW, float2(-1.0,  0.0) - pp, dir, len2, lob, clp, e);
    fsr_easu_tap(aC, aW, float2( 0.0,  0.0) - pp, dir, len2, lob, clp, f);
    fsr_easu_tap(aC, aW, float2( 1.0,  0.0) - pp, dir, len2, lob, clp, g);
    fsr_easu_tap(aC, aW, float2( 2.0,  0.0) - pp, dir, len2, lob, clp, h);
    fsr_easu_tap(aC, aW, float2(-1.0,  1.0) - pp, dir, len2, lob, clp, i);
    fsr_easu_tap(aC, aW, float2( 0.0,  1.0) - pp, dir, len2, lob, clp, j);
    fsr_easu_tap(aC, aW, float2( 1.0,  1.0) - pp, dir, len2, lob, clp, k);
    fsr_easu_tap(aC, aW, float2( 2.0,  1.0) - pp, dir, len2, lob, clp, l);
    fsr_easu_tap(aC, aW, float2( 0.0,  2.0) - pp, dir, len2, lob, clp, n);
    fsr_easu_tap(aC, aW, float2( 1.0,  2.0) - pp, dir, len2, lob, clp, o);
    return float4(min(max4, max(min4, aC / max(aW, 1e-6))), 1.0);
}

vertex VertexOut rcas_vs(VertexIn in [[stage_in]],
                         constant RcasUniforms& u [[buffer(1)]]) {
    VertexOut out;
    out.uv = in.uv;
    out.pos = in.pos;
    float x = in.pos.x / u.view.x * 2.0 - 1.0;
    float y = 1.0 - (in.pos.y + u.shift) / u.view.y * 2.0;
    out.position = float4(x, y, 0.0, 1.0);
    return out;
}

static inline float3 rcas_fetch(texture2d<float> tex, int2 dst_size, int2 p) {
    return tex.read(uint2(clamp(p, int2(0), dst_size - 1)), 0).rgb;
}

fragment float4 rcas_fs(VertexOut in [[stage_in]],
                        constant RcasUniforms& u [[buffer(1)]],
                        texture2d<float> easu_tex [[texture(0)]]) {
    int2 sp = clamp(int2(floor(in.uv * float2(u.dst_size))), int2(0), u.dst_size - int2(1));
    float3 e = rcas_fetch(easu_tex, u.dst_size, sp);
    if (u.sharpness <= 0.0) return float4(e, u.fade);
    float3 b = rcas_fetch(easu_tex, u.dst_size, sp + int2( 0, -1));
    float3 d = rcas_fetch(easu_tex, u.dst_size, sp + int2(-1,  0));
    float3 f = rcas_fetch(easu_tex, u.dst_size, sp + int2( 1,  0));
    float3 h = rcas_fetch(easu_tex, u.dst_size, sp + int2( 0,  1));
    float bL = fsr_luma(b), dL = fsr_luma(d), eL = fsr_luma(e), fL = fsr_luma(f), hL = fsr_luma(h);
    float nz = 0.25 * (bL + dL + fL + hL) - eL;
    float rangeL = max(max(max(bL, dL), max(eL, fL)), hL) - min(min(min(bL, dL), min(eL, fL)), hL);
    nz = -0.5 * clamp(abs(nz) / max(rangeL, 1e-5), 0.0, 1.0) + 1.0;
    float3 mn4 = min(min(b, d), min(f, h));
    float3 mx4 = max(max(b, d), max(f, h));
    float3 hitMin = mn4 / max(4.0 * mx4, float3(1e-5));
    float3 hitMax = (1.0 - mx4) / min(4.0 * mn4 - 4.0, float3(-1e-5));
    float3 lobeRGB = max(-hitMin, hitMax);
    constexpr float kRcasLimit = 0.25 - (1.0 / 16.0);
    float lobe = max(-kRcasLimit, min(max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b)), 0.0)) * u.sharpness * nz;
    float3 pix = clamp((lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0), 0.0, 1.0);
    return float4(pix, u.fade);
}

vertex VertexOut gsr_vs(VertexIn in [[stage_in]],
                        constant GsrUniforms& u [[buffer(1)]]) {
    VertexOut out;
    out.uv = in.uv;
    out.pos = in.pos;
    float x = in.pos.x / u.view.x * 2.0 - 1.0;
    float y = 1.0 - (in.pos.y + u.shift) / u.view.y * 2.0;
    out.position = float4(x, y, 0.0, 1.0);
    return out;
}

static inline float fast_lanczos2(float x) {
    float wA = x - 4.0;
    float wB = x * wA - wA;
    return wB * (wA * wA);
}
static inline float2 gsr_weight(float dx, float dy, float c, float std) {
    float w = fast_lanczos2((dx * dx + dy * dy) * 0.55 + clamp(abs(c) * std, 0.0, 1.0));
    return float2(w, w * c);
}

static inline float gsr_fetch_g(texture2d_array<float> tex, int layer, int4 cb, int2 lp) {
    int2 tp = clamp(cb.xy + lp, cb.xy, cb.zw);
    return tex.read(uint2(tp), uint(layer), 0).g;
}

fragment float4 gsr_fs(VertexOut in [[stage_in]],
                       constant GsrUniforms& u [[buffer(1)]],
                       texture2d_array<float> tex [[texture(0)]]) {
    float2 cropSize = float2(u.crop_bounds.zw - u.crop_bounds.xy + int2(1));
    float2 pos = in.uv * cropSize - float2(0.5);
    float2 baseF = floor(pos);
    int2 base = int2(baseF);
    float2 pl = pos - baseF;
    float3 c00 = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2(0, 0));
    float3 c10 = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2(1, 0));
    float3 c01 = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2(0, 1));
    float3 c11 = fsr_fetch(tex, u.layer, u.swap, u.crop_bounds, base + int2(1, 1));
    float3 color = mix(mix(c00, c10, pl.x), mix(c01, c11, pl.x), pl.y);
    float edgeVote = abs(c00.g - c01.g) + abs(color.g - c01.g) + abs(color.g - c00.g);
    if (edgeVote > (8.0 / 255.0)) {
        float4 left   = float4(gsr_fetch_g(tex, u.layer, u.crop_bounds, base + int2(-1, 1)), c01.g, c00.g,
                               gsr_fetch_g(tex, u.layer, u.crop_bounds, base + int2(-1, 0)));
        float4 right  = float4(c11.g, gsr_fetch_g(tex, u.layer, u.crop_bounds, base + int2(2, 1)),
                               gsr_fetch_g(tex, u.layer, u.crop_bounds, base + int2(2, 0)), c10.g);
        float4 upDown = float4(gsr_fetch_g(tex, u.layer, u.crop_bounds, base + int2(0, -1)),
                               gsr_fetch_g(tex, u.layer, u.crop_bounds, base + int2(1, -1)),
                               gsr_fetch_g(tex, u.layer, u.crop_bounds, base + int2(1,  2)),
                               gsr_fetch_g(tex, u.layer, u.crop_bounds, base + int2(0,  2)));
        float mean = (left.y + left.z + right.x + right.w) * 0.25;
        left -= mean; right -= mean; upDown -= mean;
        float colorW = color.g - mean;
        float sum = dot(abs(left), float4(1.0)) + dot(abs(right), float4(1.0)) + dot(abs(upDown), float4(1.0));
        float std = 2.181818 / max(sum, 1e-5);
        float2 aWY = gsr_weight(pl.x, pl.y + 1.0, upDown.x, std);
        aWY += gsr_weight(pl.x - 1.0, pl.y + 1.0, upDown.y, std);
        aWY += gsr_weight(pl.x - 1.0, pl.y - 2.0, upDown.z, std);
        aWY += gsr_weight(pl.x,       pl.y - 2.0, upDown.w, std);
        aWY += gsr_weight(pl.x + 1.0, pl.y - 1.0, left.x, std);
        aWY += gsr_weight(pl.x,       pl.y - 1.0, left.y, std);
        aWY += gsr_weight(pl.x,       pl.y,       left.z, std);
        aWY += gsr_weight(pl.x + 1.0, pl.y,       left.w, std);
        aWY += gsr_weight(pl.x - 1.0, pl.y - 1.0, right.x, std);
        aWY += gsr_weight(pl.x - 2.0, pl.y - 1.0, right.y, std);
        aWY += gsr_weight(pl.x - 2.0, pl.y,       right.z, std);
        aWY += gsr_weight(pl.x - 1.0, pl.y,       right.w, std);
        float minY = min(min(left.y, left.z), min(right.x, right.w));
        float maxY = max(max(left.y, left.z), max(right.x, right.w));
        float finalY = clamp(u.sharpness * (aWY.y / aWY.x), minY, maxY);
        color = clamp(color + float3(clamp(finalY - colorW, -23.0 / 255.0, 23.0 / 255.0)), 0.0, 1.0);
    }
    return float4(color, u.fade);
}
)MSL";

}  // namespace ntr::mtl_shaders
