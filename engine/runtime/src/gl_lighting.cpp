#include "gl_lighting.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "GPU.h"
#include "OpenGLSupport.h"
#include "ntr/light_capture.h"
#include "runtime_internal.hpp"

namespace ntr {
namespace {

using remaster::LightVec3;
using remaster::Unproject;

#ifdef __ANDROID__
constexpr const char* kHeader =
    "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp sampler2DShadow;\n"
    "precision highp sampler2DArray;\n";
constexpr int kShadowSize = 1024;
#else
constexpr const char* kHeader = "#version 330 core\n";
constexpr int kShadowSize = 2048;
#endif

// NTR_LIGHT_DEBUG: 1 the shadow alone, 2 the surfaces' directions, 3 the point lights alone, 4 what is left out (red),
// 5 nothing done, 6 the lit picture (with the log lines), 7 what gives light itself and takes no shadow; 9: each in turn,
// 10 frames long, from the game's frame 100 on.
int g_frame = 0;
int debug_view() {
    static const int v = std::getenv("NTR_LIGHT_DEBUG") ? std::atoi(std::getenv("NTR_LIGHT_DEBUG")) : 0;
    return v != 9 ? v : g_frame < 100 ? 6 : 1 + (g_frame - 100) / 10 % 7;
}

// NTR_LIGHT_TIME=1 (PC): what the lighting costs, on the CPU and the GPU, a line each 600 pictures. The GPU's answer is
// read some pictures later, so asking does not hold it up.
struct Timing {
    static constexpr int kQueries = 8;
    const bool on = std::getenv("NTR_LIGHT_TIME") != nullptr;
    unsigned query[kQueries] = {};
    int n = 0, gpu_n = 0;
    double cpu = 0, gpu = 0;
    std::chrono::steady_clock::time_point start;
    void begin() {
        if (!on) return;
        start = std::chrono::steady_clock::now();
#ifndef __ANDROID__
        if (!query[0]) glGenQueries(kQueries, query);
        if (n >= kQueries) {
            GLuint ns = 0;
            glGetQueryObjectuiv(query[n % kQueries], GL_QUERY_RESULT, &ns);
            gpu += double(ns) / 1e6, gpu_n++;
        }
        glBeginQuery(GL_TIME_ELAPSED, query[n % kQueries]);
#endif
    }
    void end() {
        if (!on) return;
#ifndef __ANDROID__
        glEndQuery(GL_TIME_ELAPSED);
#endif
        cpu += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (++n % 600) return;
        log("lighting: time: CPU %.3f ms, GPU %.3f ms (mean of 600 pictures)\n", cpu / 600, gpu_n ? gpu / gpu_n : 0.0);
        cpu = gpu = 0, gpu_n = 0;
    }
};
Timing& timing() {
    static Timing t;
    return t;
}

// The scene's solid polygons, from the sun. A cut-out texture (leaves, a fence, a flat tree) lets light through its holes.
constexpr const char* kShadowVertex = R"(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aTex;
uniform mat4 uSun;
out vec2 vTex;
void main() {
    vTex = aTex;
    gl_Position = uSun * vec4(aPos, 1.0);
}
)";
constexpr const char* kShadowFragment = R"(
in vec2 vTex;
uniform sampler2DArray uTexture;  // (colours times 4, alpha times 8: third_party)
uniform int uLayer;    // -1: solid
uniform ivec4 uWrap;   // repeat s, t; mirrored s, t
float wrap(float v, int repeat, int mirror) {
    if (repeat == 0) return clamp(v, 0.0, 0.9999);
    if (mirror != 0) return min(1.0 - abs(mod(v, 2.0) - 1.0), 0.9999);
    return fract(v);
}
void main() {
    if (uLayer >= 0) {
        vec3 at = vec3(wrap(vTex.x, uWrap.x, uWrap.z), wrap(vTex.y, uWrap.y, uWrap.w), float(uLayer));
        ivec3 size = textureSize(uTexture, 0);
        if (texelFetch(uTexture, ivec3(min(ivec2(at.xy * vec2(size.xy)), size.xy - 1), uLayer), 0).a * 255.0 < 124.0) discard;
    }
}
)";

// What gives light itself (lava, flames, beams, magic): how much of each point's shadow it outshines. The see-through ones
// by how bright and how solid they are there; what stands in front of them hides them.
constexpr const char* kGlowVertex = R"(
layout(location = 0) in vec3 aPos;  // X, Y, w
layout(location = 1) in vec2 aTex;
uniform vec4 uViewport;
out vec2 vTex;
out float vDepth;
void main() {
    vTex = aTex;
    vDepth = aPos.z;
    gl_Position = vec4((2.0 * uViewport.x + uViewport.z - 1.0) * aPos.z + uViewport.z * aPos.x,
                       (2.0 * uViewport.y + uViewport.w - 1.0) * aPos.z - uViewport.w * aPos.y, 0.0, aPos.z);
}
)";
constexpr const char* kGlowFragment = R"(
in vec2 vTex;
in float vDepth;
out vec4 color;
uniform sampler2DArray uTexture;  // (colours times 4, alpha times 8: third_party)
uniform sampler2D uDepth;
uniform int uLayer;
uniform int uSolid;
uniform ivec4 uWrap;
uniform vec4 uColor;
float wrap(float v, int repeat, int mirror) {
    if (repeat == 0) return clamp(v, 0.0, 0.9999);
    if (mirror != 0) return min(1.0 - abs(mod(v, 2.0) - 1.0), 0.9999);
    return fract(v);
}
void main() {
    ivec2 size = textureSize(uDepth, 0);
    float d = texelFetch(uDepth, min(ivec2(gl_FragCoord.xy) * 2, size - 1), 0).r * 4096.0;
    if (vDepth > (uSolid == 2 ? d * 1.002 : d * 1.01 + 0.03)) discard;
    vec4 t = vec4(1.0);
    if (uLayer >= 0) {
        vec3 at = vec3(wrap(vTex.x, uWrap.x, uWrap.z), wrap(vTex.y, uWrap.y, uWrap.w), float(uLayer));
        ivec3 cells = textureSize(uTexture, 0);
        t = texelFetch(uTexture, ivec3(min(ivec2(at.xy * vec2(cells.xy)), cells.xy - 1), uLayer), 0) *
            vec4(255.0 / 252.0, 255.0 / 252.0, 255.0 / 252.0, 255.0 / 248.0);
    }
    t *= uColor;
    if (uSolid == 2) {
        color = vec4(0.0, t.a, 0.0, 1.0);
        return;
    }
    float k = uSolid != 0 ? step(0.5, t.a) : t.a * smoothstep(0.4, 0.8, max(t.r, max(t.g, t.b)));
    color = vec4(k, 0.0, 0.0, 1.0);
}
)";

// Half-res world-space contact shadows (ambient occlusion): 8-tap deterministic spiral disk whose UV radius is derived
// from a fixed world-space radius (0.95 world units, roughly the height of a pot) via Unproject, so it looks identical
// at 1x, 4x and 8x. Higher angle bias (0.22) keeps open ground and flat walls untouched; smooth range falloff prevents
// dark halos around characters against a far background; sky and near-plane HUD are left at 1.0.
constexpr const char* kAoFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D uDepth;
uniform vec3 uWorldX, uWorldY, uWorldDepth, uWorldOrigin;
uniform vec4 uViewport;
uniform float uNear;
uniform vec2 uWorldScale;  // (length(uWorldX) * 2 / uViewport.z, length(uWorldY) * 2 / uViewport.w)

ivec2 dsize;
float depth_at(ivec2 p) { return texelFetch(uDepth, clamp(p, ivec2(0), dsize - 1), 0).r * 4096.0; }
vec3 world(ivec2 p, float w) {
    vec2 at = ((vec2(p) + 0.5) / vec2(dsize) - uViewport.xy) / uViewport.zw;
    return uWorldX * ((at.x * 2.0 - 1.0) * w) + uWorldY * ((1.0 - at.y * 2.0) * w) + uWorldDepth * w + uWorldOrigin;
}
vec3 along(ivec2 p, ivec2 step, vec3 here, float w) {
    float a1 = depth_at(p + step), a2 = depth_at(p + step * 2), b1 = depth_at(p - step), b2 = depth_at(p - step * 2);
    float a = abs(2.0 / a1 - 1.0 / a2 - 1.0 / w), b = abs(2.0 / b1 - 1.0 / b2 - 1.0 / w);
    return a < b ? world(p + step, a1) - here : here - world(p - step, b1);
}
void main() {
    dsize = textureSize(uDepth, 0);
    ivec2 p = min(ivec2(gl_FragCoord.xy) * 2, dsize - 1);
    float w = depth_at(p);
    if (w >= 4095.9 || w < uNear) {
        color = vec4(1.0);
        return;
    }
    vec3 at = world(p, w);
    vec3 n = normalize(cross(along(p, ivec2(1, 0), at, w), along(p, ivec2(0, 1), at, w)) + vec3(1e-9));
    if (dot(n, at - uWorldOrigin) > 0.0) n = -n;
    const float R = 0.95;
    vec2 uv_rad = clamp(vec2(R) / max(uWorldScale * w, vec2(1e-4)), vec2(1.5) / vec2(dsize), vec2(0.06));
    const vec2 taps[8] = vec2[8](
        vec2( 0.35,  0.00), vec2(-0.25,  0.25), vec2( 0.00, -0.50), vec2( 0.45,  0.45),
        vec2(-0.70,  0.15), vec2( 0.20, -0.82), vec2(-0.65, -0.65), vec2( 0.92, -0.25)
    );
    float occ = 0.0;
    for (int i = 0; i < 8; i++) {
        ivec2 q = clamp(p + ivec2(taps[i] * uv_rad * vec2(dsize)), ivec2(0), dsize - 1);
        float wq = depth_at(q);
        if (wq >= 4095.9 || wq < uNear) continue;
        vec3 diff = world(q, wq) - at;
        float dist = length(diff);
        if (dist < 1e-4 || dist > R) continue;
        float cos_a = dot(n, diff / dist);
        float range = 1.0 - smoothstep(R * 0.30, R, dist);
        occ += max(cos_a - 0.22, 0.0) * range;
    }
    float ao = clamp(1.0 - occ * 0.62, 0.0, 1.0);
    color = vec4(ao, 0.0, 0.0, 1.0);
}
)";

// Edge-preserving separable bilateral blur for half-res contact shadows.
constexpr const char* kAoBlurFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D uAoIn;
uniform sampler2D uDepth;
uniform vec2 uDir;  // (1/hw, 0) or (0, 1/hh)

void main() {
    ivec2 dsize = textureSize(uDepth, 0);
    ivec2 hp = ivec2(gl_FragCoord.xy);
    float cw = texelFetch(uDepth, min(hp * 2, dsize - 1), 0).r * 4096.0;
    float sum = texture(uAoIn, uv).r * 0.26;
    float wsum = 0.26;
    const float weights[2] = float[2](0.24, 0.13);
    for (int i = 1; i <= 2; i++) {
        float fi = float(i);
        for (int s = -1; s <= 1; s += 2) {
            vec2 suv = clamp(uv + uDir * (fi * float(s)), vec2(0.0), vec2(1.0));
            ivec2 sq = clamp(ivec2(suv * vec2(dsize)), ivec2(0), dsize - 1);
            float sw = texelFetch(uDepth, sq, 0).r * 4096.0;
            float dw = exp(-abs(sw - cw) / max(cw * 0.035, 0.03));
            float wt = weights[i - 1] * dw;
            sum += texture(uAoIn, suv).r * wt;
            wsum += wt;
        }
    }
    color = vec4(sum / max(wsum, 1e-4), 0.0, 0.0, 1.0);
}
)";

// Bloom extract + 4-tap Karis-weighted downsample (full-res -> half-res) so sub-pixel highlights do not flicker while
// the camera moves. Only marked self-lit surfaces (uGlow.r) glow, weighed by alpha (what is seen), excluding empty depth.
constexpr const char* kBloomExtractFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D uColor;
uniform sampler2D uGlow;
uniform sampler2D uDepth;
uniform int uGlows;
uniform vec2 uTexel;

vec3 sample_bloom(vec2 p) {
    if (uGlows == 0) return vec3(0.0);
    vec4 c = texture(uColor, p);
    if (c.a < 0.01) return vec3(0.0);
    float w = texture(uDepth, p).r * 4096.0;
    if (w >= 4095.9) return vec3(0.0);
    float own = texture(uGlow, p).r;
    if (own <= 0.0) return vec3(0.0);
    float peak = max(c.r, max(c.g, c.b));
    float self_w = own * smoothstep(0.30, 0.70, peak);
    return (c.rgb * c.a) * self_w;
}
void main() {
    vec2 h = uTexel * 0.5;
    vec3 a = sample_bloom(uv + vec2(-h.x, -h.y));
    vec3 b = sample_bloom(uv + vec2( h.x, -h.y));
    vec3 c = sample_bloom(uv + vec2(-h.x,  h.y));
    vec3 d = sample_bloom(uv + vec2( h.x,  h.y));
    float wa = 1.0 / (1.0 + max(a.r, max(a.g, a.b)));
    float wb = 1.0 / (1.0 + max(b.r, max(b.g, b.b)));
    float wc = 1.0 / (1.0 + max(c.r, max(c.g, c.b)));
    float wd = 1.0 / (1.0 + max(d.r, max(d.g, d.b)));
    vec3 res = (a * wa + b * wb + c * wc + d * wd) / (wa + wb + wc + wd);
    color = vec4(res, 1.0);
}
)";

// 4-tap bilinear downsample for bloom pyramid (half -> quarter -> eighth).
constexpr const char* kBloomDownFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D uSrc;
uniform vec2 uTexel;
void main() {
    vec2 h = uTexel;
    vec3 s = texture(uSrc, uv + vec2(-h.x, -h.y)).rgb +
             texture(uSrc, uv + vec2( h.x, -h.y)).rgb +
             texture(uSrc, uv + vec2(-h.x,  h.y)).rgb +
             texture(uSrc, uv + vec2( h.x,  h.y)).rgb;
    color = vec4(s * 0.25, 1.0);
}
)";

// 4-tap tent upsample (additive-blended onto the next larger mip).
constexpr const char* kBloomUpFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D uSrc;
uniform vec2 uTexel;
void main() {
    vec2 h = uTexel * 0.75;
    vec3 s = texture(uSrc, uv + vec2(-h.x, -h.y)).rgb +
             texture(uSrc, uv + vec2( h.x, -h.y)).rgb +
             texture(uSrc, uv + vec2(-h.x,  h.y)).rgb +
             texture(uSrc, uv + vec2( h.x,  h.y)).rgb;
    color = vec4(s * 0.25, 1.0);
}
)";

// Final bloom composite (screen-blended onto the 3D colour buffer, preserving alpha for the 2D compositor).
// Attenuates inside self-lit sources so large glowing areas (lava) keep their colour and drawn detail while bleeding
// softly onto the surrounding surface.
constexpr const char* kBloomAddFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D uBloom;
uniform sampler2D uGlow;
uniform int uGlows;
uniform float uStrength;
void main() {
    float own = uGlows != 0 ? texture(uGlow, uv).r : 0.0;
    float halo = 1.0 - smoothstep(0.05, 0.85, own);
    color = vec4(texture(uBloom, uv).rgb * (uStrength * halo), 1.0);
}
)";

constexpr const char* kPictureVertex = R"(
out vec2 uv;
void main() {
    vec2 p = vec2(gl_VertexID == 1 ? 2.0 : 0.0, gl_VertexID == 2 ? 2.0 : 0.0);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";
// Each pixel's place in the world comes from the depth buffer (the DS's w-buffer: 20.12 over 2^24), its surface's
// direction from its neighbours'. The game's picture already has its own light painted in, so this only
//  - darkens where something stands between a surface that faces the sun and the sun, and less so where the picture is
//    dark already, and never surfaces that face away from the sun (the game has painted those dark);
//  - adds the light of what glows, in proportion to the picture's own colour.
constexpr const char* kPictureFragment = R"(
in vec2 uv;
out vec4 color;
uniform sampler2D uColor;
uniform sampler2D uDepth;
uniform sampler2DShadow uShadow;
uniform sampler2D uGlow;
uniform int uGlows;
uniform sampler2D uAttr;
uniform int uAttrOn;
uniform sampler2D uAo;
uniform float uAoStrength;
uniform int uLightingOn;
uniform vec3 uWorldX, uWorldY, uWorldDepth, uWorldOrigin;  // (remaster::Unproject)
uniform vec4 uViewport;     // left, top, width, height of the 3D's view in the picture, 0 to 1
uniform float uNear;        // nearer than this is not the scene (what the game draws flat on the screen)
uniform mat4 uSun;
uniform vec3 uToSun;
uniform float uShadowTexel; // in the world
uniform vec2 uShadowPixel;
uniform float uShadowSpread;
uniform float uShadowStrength;
uniform int uLights;
uniform vec4 uLightAt[8];     // place, radius
uniform vec4 uLightColor[8];  // colour, strength
uniform int uFogOn;
uniform float uFogOffset;
uniform float uFogScale;
uniform float uFogTable[34];
uniform vec3 uFogColor;
uniform int uDebug;

ivec2 size;
float depth_at(ivec2 p) { return texelFetch(uDepth, clamp(p, ivec2(0), size - 1), 0).r * 4096.0; }
vec3 world(ivec2 p, float w) {
    vec2 at = ((vec2(p) + 0.5) / vec2(size) - uViewport.xy) / uViewport.zw;
    return uWorldX * ((at.x * 2.0 - 1.0) * w) + uWorldY * ((1.0 - at.y * 2.0) * w) + uWorldDepth * w + uWorldOrigin;
}
// From here to the neighbour on the side where the depth goes on more evenly (not over an edge).
vec3 along(ivec2 p, ivec2 step, vec3 here, float w) {
    float a1 = depth_at(p + step), a2 = depth_at(p + step * 2), b1 = depth_at(p - step), b2 = depth_at(p - step * 2);
    // (1 / w is linear across the picture on a flat surface)
    float a = abs(2.0 / a1 - 1.0 / a2 - 1.0 / w), b = abs(2.0 / b1 - 1.0 / b2 - 1.0 / w);
    return a < b ? world(p + step, a1) - here : here - world(p - step, b1);
}
float sunlight(vec3 at, out float inside) {
    vec3 s = (uSun * vec4(at, 1.0)).xyz;
    vec2 edge = max(abs(s.xy), abs(s.zz));
    inside = 1.0 - smoothstep(0.85, 0.98, max(edge.x, edge.y));
    if (inside <= 0.0) return 1.0;
    s = s * 0.5 + 0.5;
    float lit = 0.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
            lit += texture(uShadow, vec3(s.xy + vec2(x, y) * uShadowPixel * uShadowSpread, s.z));
    return mix(1.0, lit / 9.0, inside);
}
float fog_at(float w) {
    if (uFogOn == 0) return 0.0;
    float z = w * 4096.0;
    if (z <= uFogOffset) return uFogTable[0];
    float pos = clamp((z - uFogOffset) * uFogScale, 0.0, 32.0);
    int idx = int(pos);
    float frac = pos - float(idx);
    return clamp(mix(uFogTable[idx], uFogTable[min(idx + 1, 33)], frac), 0.0, 1.0);
}
void main() {
    size = textureSize(uDepth, 0);
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 c = texelFetch(uColor, p, 0);
    color = c;
    float w = depth_at(p);
    if (w >= 4095.9 || w < uNear) {
        if (uDebug == 4) color = vec4(1.0, 0.0, 0.0, c.a);
        return;
    }
    vec3 at = world(p, w);
    vec3 n = normalize(cross(along(p, ivec2(1, 0), at, w), along(p, ivec2(0, 1), at, w)) + vec3(1e-9));
    if (dot(n, at - uWorldOrigin) > 0.0) n = -n;
    vec2 gb = uGlows != 0 ? texture(uGlow, (vec2(p) + 0.5) / vec2(size)).rg : vec2(0.0);
    float own = gb.r;
    float fog = fog_at(w);
    float shade = 0.0;
    if (uLightingOn != 0) {
        float faces = smoothstep(0.05, 0.35, dot(n, uToSun));
        float inside = 0.0;
        if (faces > 0.0) shade = (1.0 - sunlight(at + n * uShadowTexel * 2.0, inside)) * faces;
        vec4 attr = uAttrOn != 0 ? texelFetch(uAttr, p, 0) : vec4(0.0);
        float blob = max(gb.g, attr.a);
        float remove_blob = inside * faces * (1.0 - own);
        if (blob > 0.0 && remove_blob > 0.0) {
            float fg = (uFogOn != 0 && (uAttrOn == 0 || attr.b > 0.5)) ? fog : 0.0;
            vec3 base = max(c.rgb - uFogColor * fg, vec3(0.0));
            vec3 lifted = min(uFogColor * fg + base / max(1.0 - blob * remove_blob, 0.25), vec3(1.0));
            if (fg > 0.0) {
                // Never lift a pixel above the unshadowed ground right beside the shadow when haze/fog is active
                // (e.g. translucent blizzard haze drawn over a shadow volume weakens the darkened pixel without
                // attenuating the shadow mark). In clear air, lifting must not be clipped by nearby shadowed ground.
                vec3 ground_max = vec3(0.0);
                int found = 0;
                const vec2 dirs[8] = vec2[8](vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0),
                                             vec2(0.707, 0.707), vec2(-0.707, 0.707), vec2(0.707, -0.707), vec2(-0.707, -0.707));
                float h_px = float(size.y);
                for (int r = 0; r < 3 && found == 0; r++) {
                    float rad = h_px * (r == 0 ? 0.025 : (r == 1 ? 0.055 : 0.10));
                    for (int i = 0; i < 8; i++) {
                        ivec2 q = clamp(p + ivec2(dirs[i] * rad), ivec2(0), size - 1);
                        float wq = depth_at(q);
                        if (abs(wq - w) > w * 0.08) continue;
                        float bq = uGlows != 0 ? texture(uGlow, (vec2(q) + 0.5) / vec2(size)).g : 0.0;
                        if (uAttrOn != 0) bq = max(bq, texelFetch(uAttr, q, 0).a);
                        if (bq < 0.05) {
                            ground_max = max(ground_max, texelFetch(uColor, q, 0).rgb);
                            found++;
                        }
                    }
                }
                if (found > 0) lifted = min(lifted, max(c.rgb, ground_max));
            }
            c.rgb = lifted;
        }
        shade *= (1.0 - own) * (1.0 - fog);
    }
    float ao_dark = 0.0;
    if (uAoStrength > 0.0) {
        float ao = texture(uAo, (vec2(p) + 0.5) / vec2(size)).r;
        ao_dark = (1.0 - ao) * uAoStrength * (1.0 - own) * (1.0 - fog);
    }
    float combined_shade = max(shade * uShadowStrength, ao_dark);
    float luma = dot(c.rgb, vec3(0.3, 0.59, 0.11));
    vec3 result = c.rgb * mix(vec3(1.0), vec3(0.52, 0.56, 0.72), combined_shade * smoothstep(0.03, 0.3, luma));
    vec3 glow = vec3(0.0);
    if (uLightingOn != 0) {
        for (int i = 0; i < uLights; i++) {
            vec3 to = uLightAt[i].xyz + vec3(0.0, 0.6, 0.0) - at;  // (it shines from above its foot)
            float d = length(to), k = clamp(1.0 - d / uLightAt[i].w, 0.0, 1.0);
            glow += uLightColor[i].rgb * uLightColor[i].rgb * (uLightColor[i].a * k * k * max(0.35 + 0.65 * dot(n, to / max(d, 0.001)), 0.0));
        }
        // (partly on the picture's brightness instead of its colour, or blue light on an orange floor would not be seen; and
        // on what is left up to white, so bright places do not burn out)
        // (many lights close together must not add up to white, and what shines itself cannot be lit any further)
        float most = max(glow.r, max(glow.g, glow.b));
        if (most > 0.25) glow *= (0.25 + (most - 0.25) / (1.0 + (most - 0.25) / 0.3)) / most;
        glow *= 1.0 - own;
        vec3 lit = mix(c.rgb, vec3(luma), 0.4) * glow * 2.0;
        result += lit * (1.0 - result);
    }
    if (uDebug == 1) result = vec3(1.0 - combined_shade);
    if (uDebug == 2) result = n * 0.5 + 0.5;
    if (uDebug == 3) result = glow;
    if (uDebug == 5) result = c.rgb;
    if (uDebug == 7) result = vec3(own);
    color = vec4(min(result, vec3(1.0)), c.a);
}
)";

GLuint compile(GLenum type, const char* body) {
    const GLuint s = glCreateShader(type);
    const char* parts[2] = {kHeader, body};
    glShaderSource(s, 2, parts, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char msg[1024] = {};
        glGetShaderInfoLog(s, sizeof msg, nullptr, msg);
        log("lighting: shader: %s\n", msg);
        glDeleteShader(s);
        return 0;
    }
    return s;
}
GLuint link(const char* vertex, const char* fragment) {
    const GLuint vs = compile(GL_VERTEX_SHADER, vertex), fs = compile(GL_FRAGMENT_SHADER, fragment);
    GLuint program = 0;
    if (vs && fs) {
        program = glCreateProgram();
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glLinkProgram(program);
        GLint ok = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) {
            log("lighting: a program did not link\n");
            glDeleteProgram(program);
            program = 0;
        }
    }
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);
    return program;
}

// The GL state the 3D renderer and the compositor after it rely on, put back at the end.
struct KeepState {
    static constexpr int kUnits = 6;
    GLint draw = 0, read = 0, program = 0, vao = 0, buffer = 0, active = 0, viewport[4] = {}, depth_func = 0, equation[2] = {};
    GLint blend_src_rgb = 0, blend_dst_rgb = 0, blend_src_a = 0, blend_dst_a = 0;
    GLfloat blend_color[4] = {};
    GLint tex[kUnits] = {}, array[kUnits] = {}, sampler[kUnits] = {};
    GLboolean depth, stencil, blend, scissor, cull, depth_mask = GL_TRUE;
    KeepState() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_DEPTH_FUNC, &depth_func);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &equation[0]);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equation[1]);
        glGetIntegerv(GL_BLEND_SRC_RGB, &blend_src_rgb);
        glGetIntegerv(GL_BLEND_DST_RGB, &blend_dst_rgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &blend_src_a);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &blend_dst_a);
        glGetFloatv(GL_BLEND_COLOR, blend_color);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depth_mask);
        for (int i = 0; i < kUnits; i++) {
            glActiveTexture(GLenum(GL_TEXTURE0 + i));
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex[i]);
            glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &array[i]);
            glGetIntegerv(GL_SAMPLER_BINDING, &sampler[i]);
            glBindSampler(GLuint(i), 0);
        }
        depth = glIsEnabled(GL_DEPTH_TEST), stencil = glIsEnabled(GL_STENCIL_TEST), blend = glIsEnabled(GL_BLEND);
        scissor = glIsEnabled(GL_SCISSOR_TEST), cull = glIsEnabled(GL_CULL_FACE);
    }
    ~KeepState() {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read));
        glUseProgram(GLuint(program));
        glBindVertexArray(GLuint(vao));
        glBindBuffer(GL_ARRAY_BUFFER, GLuint(buffer));
        for (int i = 0; i < kUnits; i++) {
            glActiveTexture(GLenum(GL_TEXTURE0 + i));
            glBindTexture(GL_TEXTURE_2D, GLuint(tex[i]));
            glBindTexture(GL_TEXTURE_2D_ARRAY, GLuint(array[i]));
            glBindSampler(GLuint(i), GLuint(sampler[i]));
        }
        glActiveTexture(GLenum(active));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glDepthFunc(GLenum(depth_func));
        glDepthMask(depth_mask);
        glBlendEquationSeparate(GLenum(equation[0]), GLenum(equation[1]));
        glBlendFuncSeparate(GLenum(blend_src_rgb), GLenum(blend_dst_rgb), GLenum(blend_src_a), GLenum(blend_dst_a));
        glBlendColor(blend_color[0], blend_color[1], blend_color[2], blend_color[3]);
        const auto put = [](GLenum what, GLboolean on) { on ? glEnable(what) : glDisable(what); };
        put(GL_DEPTH_TEST, depth), put(GL_STENCIL_TEST, stencil), put(GL_BLEND, blend), put(GL_SCISSOR_TEST, scissor);
        put(GL_CULL_FACE, cull);
    }
};

LightVec3 to_world(const Unproject& u, const int32_t p[3]) {
    constexpr float k = 1.0f / 4096;
    return u(float(p[0]) * k, float(p[1]) * k, float(p[2]) * k);
}

int texture_format(uint32_t texparam) { return int((texparam >> 26) & 7); }
// A texture whose points can be see-through: drawn with its holes.
bool has_holes(uint32_t texparam) {
    const int f = texture_format(texparam);
    return f == 5 || f == 7 || ((f == 2 || f == 3 || f == 4) && (texparam & (1u << 29)));
}

}  // namespace

GlLighting::~GlLighting() {
    release();
    melonDS::FfccLightCapture = false;
}

void GlLighting::release() {
    if (shadow_program_) glDeleteProgram(shadow_program_);
    if (light_program_) glDeleteProgram(light_program_);
    if (glow_program_) glDeleteProgram(glow_program_);
    if (glow_tex_) glDeleteTextures(1, &glow_tex_);
    if (glow_fb_) glDeleteFramebuffers(1, &glow_fb_);
    if (ao_program_) glDeleteProgram(ao_program_);
    if (ao_blur_program_) glDeleteProgram(ao_blur_program_);
    if (ao_tex_[0]) glDeleteTextures(2, ao_tex_);
    if (ao_fb_) glDeleteFramebuffers(1, &ao_fb_);
    if (bloom_extract_program_) glDeleteProgram(bloom_extract_program_);
    if (bloom_down_program_) glDeleteProgram(bloom_down_program_);
    if (bloom_up_program_) glDeleteProgram(bloom_up_program_);
    if (bloom_add_program_) glDeleteProgram(bloom_add_program_);
    if (bloom_tex_[0]) glDeleteTextures(3, bloom_tex_);
    if (bloom_fb_) glDeleteFramebuffers(1, &bloom_fb_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (empty_vao_) glDeleteVertexArrays(1, &empty_vao_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (shadow_tex_) glDeleteTextures(1, &shadow_tex_);
    if (copy_tex_) glDeleteTextures(1, &copy_tex_);
    if (shadow_fb_) glDeleteFramebuffers(1, &shadow_fb_);
    if (copy_fb_) glDeleteFramebuffers(1, &copy_fb_);
    if (fb_) glDeleteFramebuffers(1, &fb_);
    forget();
}

void GlLighting::forget() {
    shadow_program_ = light_program_ = vao_ = empty_vao_ = vbo_ = shadow_tex_ = shadow_fb_ = copy_tex_ = copy_fb_ = fb_ = 0;
    glow_program_ = glow_tex_ = glow_fb_ = 0;
    ao_program_ = ao_blur_program_ = ao_tex_[0] = ao_tex_[1] = ao_fb_ = 0;
    bloom_extract_program_ = bloom_down_program_ = bloom_up_program_ = bloom_add_program_ = 0;
    bloom_tex_[0] = bloom_tex_[1] = bloom_tex_[2] = bloom_fb_ = 0;
    w_ = h_ = 0, failed_ = false;
    looks_.clear();
    scenes_.reset();
}

bool GlLighting::set(bool on) {
    if (on == on_) return false;
    on_ = on;
    melonDS::FfccLightCapture = any_on();
    if (!on) scenes_.reset();
    return true;
}

bool GlLighting::set_ao(int mode) {
    mode = std::clamp(mode, 0, 2);
    if (mode == ao_mode_) return false;
    ao_mode_ = mode;
    melonDS::FfccLightCapture = any_on();
    return true;
}

bool GlLighting::set_glow(int mode) {
    mode = std::clamp(mode, 0, 2);
    if (mode == glow_mode_) return false;
    glow_mode_ = mode;
    melonDS::FfccLightCapture = any_on();
    return true;
}

bool GlLighting::ensure(int w, int h) {
    if (failed_) return false;
    if (!light_program_) {
        shadow_program_ = link(kShadowVertex, kShadowFragment);
        light_program_ = link(kPictureVertex, kPictureFragment);
        glow_program_ = link(kGlowVertex, kGlowFragment);
        ao_program_ = link(kPictureVertex, kAoFragment);
        ao_blur_program_ = link(kPictureVertex, kAoBlurFragment);
        bloom_extract_program_ = link(kPictureVertex, kBloomExtractFragment);
        bloom_down_program_ = link(kPictureVertex, kBloomDownFragment);
        bloom_up_program_ = link(kPictureVertex, kBloomUpFragment);
        bloom_add_program_ = link(kPictureVertex, kBloomAddFragment);
        if (!shadow_program_ || !light_program_ || !glow_program_ || !ao_program_ || !ao_blur_program_ ||
            !bloom_extract_program_ || !bloom_down_program_ || !bloom_up_program_ || !bloom_add_program_) {
            failed_ = true;
            return false;
        }
        glGenVertexArrays(1, &empty_vao_);
        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &vbo_);
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
        glGenTextures(1, &shadow_tex_);
        glBindTexture(GL_TEXTURE_2D, shadow_tex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glGenFramebuffers(1, &shadow_fb_);
        glBindFramebuffer(GL_FRAMEBUFFER, shadow_fb_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadow_tex_, 0);
        const GLenum none = GL_NONE;
        glDrawBuffers(1, &none);
        glReadBuffer(GL_NONE);
        glGenFramebuffers(1, &copy_fb_);
        glGenFramebuffers(1, &fb_);
        glGenFramebuffers(1, &glow_fb_);
        glGenFramebuffers(1, &ao_fb_);
        glGenFramebuffers(1, &bloom_fb_);
    }
    if (w != w_ || h != h_) {
        if (!copy_tex_) glGenTextures(1, &copy_tex_);
        glBindTexture(GL_TEXTURE_2D, copy_tex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        if (!glow_tex_) glGenTextures(1, &glow_tex_);  // (half as wide and high: R = glow mask, G = blob shadow alpha)
        glBindTexture(GL_TEXTURE_2D, glow_tex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, (w + 1) / 2, (h + 1) / 2, 0, GL_RG, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (!ao_tex_[0]) glGenTextures(2, ao_tex_);
        for (int i = 0; i < 2; i++) {
            glBindTexture(GL_TEXTURE_2D, ao_tex_[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, (w + 1) / 2, (h + 1) / 2, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        if (!bloom_tex_[0]) glGenTextures(3, bloom_tex_);
        for (int i = 0; i < 3; i++) {
            const int bw = std::max(1, w >> (i + 1)), bh = std::max(1, h >> (i + 1));
            glBindTexture(GL_TEXTURE_2D, bloom_tex_[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bw, bh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        w_ = w, h_ = h;
    }
    return true;
}

// A texture's mean colour, from up to 16 x 16 of its points. Looked at again now and then: the game animates palettes and
// loads other pictures to the same place.
GlLighting::Look& GlLighting::look_of(melonDS::GPU& gpu, uint32_t texparam, uint32_t texpal) {
    Look& l = looks_[(uint64_t(texpal) << 32) | (texparam & 0x3FF0FFFF)];
    if (l.age-- > 0) return l;
    l.age = 20;
    const int format = texture_format(texparam);
    const uint32_t base = (texparam & 0xFFFF) * 8;
    const int w = 8 << ((texparam >> 20) & 7), h = 8 << ((texparam >> 23) & 7);
    const uint32_t pal = texpal * (format == 2 ? 8u : 16u);
    float sum[3] = {}, solid = 0, soft = 0, vivid = 0, magic = 0, n = 0;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            const uint32_t at = uint32_t(y * h / 16 * w + x * w / 16);
            const uint32_t byte = gpu.ReadVRAMFlat_Texture<melonDS::u8>(base + at);
            uint32_t index = 0;
            float a = 1, r = 0, g = 0, b = 0;
            const auto mix_in = [&](uint32_t address, float k) {
                const uint32_t c = gpu.ReadVRAMFlat_TexPal<melonDS::u16>(address);
                r += float(c & 31) / 31 * k, g += float((c >> 5) & 31) / 31 * k, b += float((c >> 10) & 31) / 31 * k;
            };
            if (format == 5) {  // (4 x 4 blocks, each with its own four colours or a mix of two)
                const int tx = x * w / 16, ty = y * h / 16;
                const uint32_t block = base + uint32_t((ty & ~3) * (w / 4) + (tx & ~3));
                const uint32_t v = (gpu.ReadVRAMFlat_Texture<melonDS::u8>(block + uint32_t(ty & 3)) >> (tx % 4 * 2)) & 3;
                const uint32_t info = gpu.ReadVRAMFlat_Texture<melonDS::u16>(0x20000 + ((block & 0x1FFFC) >> 1) + (block >= 0x40000 ? 0x10000 : 0));
                const uint32_t colors = texpal * 16 + ((info & 0x3FFF) << 2), mode = info >> 14;
                if (v == 3 && mode < 2) a = 0;
                else if (v < 2 || !(mode & 1)) mix_in(colors + v * 2, 1);
                else {
                    const float first = mode == 1 ? 0.5f : v == 2 ? 0.625f : 0.375f;
                    mix_in(colors, first), mix_in(colors + 2, 1 - first);
                }
            } else {
                switch (format) {
                case 1: index = byte & 31, a = float(byte >> 5) / 7; break;
                case 6: index = byte & 7, a = float(byte >> 3) / 31; break;
                case 2: index = (gpu.ReadVRAMFlat_Texture<melonDS::u8>(base + at / 4) >> (at % 4 * 2)) & 3; break;
                case 3: index = (gpu.ReadVRAMFlat_Texture<melonDS::u8>(base + at / 2) >> (at % 2 * 4)) & 15; break;
                case 4: index = byte; break;
                default: return l;
                }
                if (format >= 2 && format <= 4 && index == 0 && (texparam & (1u << 29))) a = 0;
                mix_in(pal + index * 2, 1);
            }
            sum[0] += r * a, sum[1] += g * a, sum[2] += b * a;
            if (remaster::fire_coloured(r, g, b)) vivid += a;
            if (remaster::magic_coloured(r, g, b)) magic += a;
            solid += a, n += 1;
            if (a > 0.05f && a < 0.95f) soft += 1;
        }
    if (solid > 0) l.look = {sum[0] / solid, sum[1] / solid, sum[2] / solid, soft / n, vivid / solid, magic / solid};
    else l.look = {};
    return l;
}

void GlLighting::put_glow(const melonDS::FfccLightPoly& p, int kind) {
    Glow g{texture_format(p.texparam) ? (uint64_t(p.texpal) << 32) | (p.texparam & 0x3FFFFFFF) : 0, p.texparam,
           {float(p.color[0]) / 31, float(p.color[1]) / 31, float(p.color[2]) / 31, float((p.attr >> 16) & 31) / 31},
           int(glow_vertices_.size() / 5), 0, kind};
    const float iw = 1.0f / float(16 * (8 << ((p.texparam >> 20) & 7))), ih = 1.0f / float(16 * (8 << ((p.texparam >> 23) & 7)));
    constexpr float k = 1.0f / 4096;
    for (int i : {0, 1, 2, 0, 2, 3}) {
        if (g.count == 3 && p.n < 4) break;
        glow_vertices_.insert(glow_vertices_.end(), {float(p.pos[i][0]) * k, float(p.pos[i][1]) * k, float(p.pos[i][2]) * k,
                                                     float(p.tex[i][0]) * iw, float(p.tex[i][1]) * ih});
        g.count++;
    }
    if (!glows_.empty() && glows_.back().texture == g.texture && glows_.back().kind == kind &&
        !std::memcmp(glows_.back().color, g.color, sizeof g.color))
        glows_.back().count += g.count;
    else
        glows_.push_back(g);
}

void GlLighting::draw_glows(unsigned depth, const float viewport[4], int w, int h) {
    glBindFramebuffer(GL_FRAMEBUFFER, glow_fb_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, glow_tex_, 0);
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &attachment);
    glViewport(0, 0, (w + 1) / 2, (h + 1) / 2);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const float none[4] = {};
    glClearBufferfv(GL_COLOR, 0, none);
    glEnable(GL_BLEND);
    glBlendEquation(GL_MAX);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(glow_vertices_.size() * sizeof(float)), glow_vertices_.data(), GL_STREAM_DRAW);
    glUseProgram(glow_program_);
    const auto loc = [&](const char* name) { return glGetUniformLocation(glow_program_, name); };
    glUniform4fv(loc("uViewport"), 1, viewport);
    glUniform1i(loc("uTexture"), 0);
    glUniform1i(loc("uDepth"), 1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, depth);
    glActiveTexture(GL_TEXTURE0);
    const GLint layer_at = loc("uLayer"), wrap_at = loc("uWrap"), color_at = loc("uColor"), solid_at = loc("uSolid");
    for (const Glow& g : glows_) {
        unsigned tex = 0;
        uint32_t layer = 0;
        const uint32_t t = g.texparam;
        const bool has = g.texture && melonDS::FfccLightTexture &&
                         melonDS::FfccLightTexture(melonDS::FfccLightRenderer, t, uint32_t(g.texture >> 32), &tex, &layer);
        if (g.texture && !has) continue;
        if (has) {
            glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
            glUniform4i(wrap_at, int(t >> 16 & 1), int(t >> 17 & 1), int(t >> 18 & 1), int(t >> 19 & 1));
        }
        glUniform1i(layer_at, has ? int(layer) : -1);
        glUniform4fv(color_at, 1, g.color);
        glUniform1i(solid_at, g.kind);
        glDrawArrays(GL_TRIANGLES, g.first, g.count);
    }
    glDisable(GL_BLEND);
}

void GlLighting::draw_ao(unsigned depth, const Unproject& u, const float viewport[4], float near_w, int w, int h) {
    const int hw = (w + 1) / 2, hh = (h + 1) / 2;
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    glBindFramebuffer(GL_FRAMEBUFFER, ao_fb_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ao_tex_[0], 0);
    glDrawBuffers(1, &attachment);
    glViewport(0, 0, hw, hh);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(empty_vao_);
    glUseProgram(ao_program_);
    const auto loc = [&](const char* name) { return glGetUniformLocation(ao_program_, name); };
    const auto vec = [&](const char* name, LightVec3 v) { glUniform3f(loc(name), v.x, v.y, v.z); };
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, depth);
    glUniform1i(loc("uDepth"), 0);
    vec("uWorldX", u.x), vec("uWorldY", u.y), vec("uWorldDepth", u.depth), vec("uWorldOrigin", u.origin);
    glUniform4fv(loc("uViewport"), 1, viewport);
    glUniform1f(loc("uNear"), near_w);
    const float sx = std::sqrt(remaster::dot(u.x, u.x)) * (2.0f / std::max(viewport[2], 1e-4f));
    const float sy = std::sqrt(remaster::dot(u.y, u.y)) * (2.0f / std::max(viewport[3], 1e-4f));
    glUniform2f(loc("uWorldScale"), sx, sy);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // Separable edge-preserving bilateral blur: horizontal (ao_tex_[0] -> ao_tex_[1]), vertical (ao_tex_[1] -> ao_tex_[0]).
    glUseProgram(ao_blur_program_);
    const auto bloc = [&](const char* name) { return glGetUniformLocation(ao_blur_program_, name); };
    glUniform1i(bloc("uAoIn"), 0);
    glUniform1i(bloc("uDepth"), 1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, depth);
    glActiveTexture(GL_TEXTURE0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ao_tex_[1], 0);
    glBindTexture(GL_TEXTURE_2D, ao_tex_[0]);
    glUniform2f(bloc("uDir"), 1.0f / float(hw), 0.0f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ao_tex_[0], 0);
    glBindTexture(GL_TEXTURE_2D, ao_tex_[1]);
    glUniform2f(bloc("uDir"), 0.0f, 1.0f / float(hh));
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void GlLighting::draw_bloom(unsigned color, unsigned depth, int w, int h) {
    const int w0 = std::max(1, w >> 1), h0 = std::max(1, h >> 1);
    const int w1 = std::max(1, w >> 2), h1 = std::max(1, h >> 2);
    const int w2 = std::max(1, w >> 3), h2 = std::max(1, h >> 3);
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    glBindFramebuffer(GL_FRAMEBUFFER, bloom_fb_);
    glDrawBuffers(1, &attachment);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(empty_vao_);

    // 1. Extract + Karis-weighted downsample (full -> w/2).
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloom_tex_[0], 0);
    glViewport(0, 0, w0, h0);
    glUseProgram(bloom_extract_program_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, color);
    glUniform1i(glGetUniformLocation(bloom_extract_program_, "uColor"), 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, glow_tex_);
    glUniform1i(glGetUniformLocation(bloom_extract_program_, "uGlow"), 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, depth);
    glUniform1i(glGetUniformLocation(bloom_extract_program_, "uDepth"), 2);
    glUniform1i(glGetUniformLocation(bloom_extract_program_, "uGlows"), int(glows_.size()));
    glUniform2f(glGetUniformLocation(bloom_extract_program_, "uTexel"), 1.0f / float(w), 1.0f / float(h));
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // 2. Downsample pyramid (w/2 -> w/4 -> w/8).
    glUseProgram(bloom_down_program_);
    const GLint d_src = glGetUniformLocation(bloom_down_program_, "uSrc");
    const GLint d_tex = glGetUniformLocation(bloom_down_program_, "uTexel");
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(d_src, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloom_tex_[1], 0);
    glViewport(0, 0, w1, h1);
    glBindTexture(GL_TEXTURE_2D, bloom_tex_[0]);
    glUniform2f(d_tex, 1.0f / float(w0), 1.0f / float(h0));
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloom_tex_[2], 0);
    glViewport(0, 0, w2, h2);
    glBindTexture(GL_TEXTURE_2D, bloom_tex_[1]);
    glUniform2f(d_tex, 1.0f / float(w1), 1.0f / float(h1));
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // 3. Normalized tent upsample (w/8 -> w/4 -> w/2): weights sum to 1.0 so large glowing areas do not triple.
    //   B1' = 0.50 * B1 + 0.50 * tent(B2)
    //   B0' = 0.33 * B0 + 0.67 * tent(B1') = 0.33 * B0 + 0.335 * B1 + 0.335 * B2
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
    glUseProgram(bloom_up_program_);
    const GLint u_src = glGetUniformLocation(bloom_up_program_, "uSrc");
    const GLint u_tex = glGetUniformLocation(bloom_up_program_, "uTexel");
    glUniform1i(u_src, 0);
    glBlendColor(0.0f, 0.0f, 0.0f, 0.50f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloom_tex_[1], 0);
    glViewport(0, 0, w1, h1);
    glBindTexture(GL_TEXTURE_2D, bloom_tex_[2]);
    glUniform2f(u_tex, 1.0f / float(w2), 1.0f / float(h2));
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBlendColor(0.0f, 0.0f, 0.0f, 0.67f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloom_tex_[0], 0);
    glViewport(0, 0, w0, h0);
    glBindTexture(GL_TEXTURE_2D, bloom_tex_[1]);
    glUniform2f(u_tex, 1.0f / float(w1), 1.0f / float(h1));
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // 4. Screen-blend onto the 3D colour buffer (preserves alpha for the 2D compositor).
    glBindFramebuffer(GL_FRAMEBUFFER, fb_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glDrawBuffers(1, &attachment);
    glViewport(0, 0, w, h);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glBlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ONE);
    glUseProgram(bloom_add_program_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, bloom_tex_[0]);
    glUniform1i(glGetUniformLocation(bloom_add_program_, "uBloom"), 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, glow_tex_);
    glUniform1i(glGetUniformLocation(bloom_add_program_, "uGlow"), 1);
    glUniform1i(glGetUniformLocation(bloom_add_program_, "uGlows"), int(glows_.size()));
    glUniform1f(glGetUniformLocation(bloom_add_program_, "uStrength"), glow_mode_ == 2 ? 0.65f : 0.35f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
}

// The scene's shadow casters as triangles in the world, by texture, and its glowing polygons.
void GlLighting::build(melonDS::GPU& gpu, const melonDS::FfccLightScene& s, const Unproject& u, float floor_y,
                       LightVec3 to_sun, bool indoors, bool need_shadows) {
    vertices_.clear();
    batches_.clear();
    spots_.clear();
    glow_vertices_.clear();
    glows_.clear();
    struct Item {
        uint64_t key;
        const melonDS::FfccLightPoly* p;
    };
    static thread_local std::vector<Item> items;
    items.clear();
    const LightVec3 travel = to_sun * -1.0f;
    const bool mirrored = u.mirrored(), tell = debug_view() && logged_ % 60 == 0;
    for (const melonDS::FfccLightPoly& p : s.polys) {
        const int format = texture_format(p.texparam), alpha = int((p.attr >> 16) & 31);
        if (((p.attr >> 4) & 3) == 3) continue;
        const bool soft = format == 1 || format == 6;
        if (soft || alpha < 31) {
            if (alpha == 0) continue;
            if (format == 0) {
                put_glow(p, 0);
                continue;
            }
            const remaster::TextureLook& t = look_of(gpu, p.texparam, p.texpal).look;
            remaster::TextureLook seen = t;
            if (alpha < 31) seen.soft = 1;
            seen.r *= float(p.color[0]) / 31, seen.g *= float(p.color[1]) / 31, seen.b *= float(p.color[2]) / 31;
            LightVec3 c[4], mid;
            for (int i = 0; i < p.n; i++) c[i] = to_world(u, p.pos[i]), mid = mid + c[i] * (1.0f / float(p.n));
            if (remaster::is_blob_shadow(c, p.n, seen)) {
                put_glow(p, 2);
                continue;
            }
            if (remaster::is_flat_ground_decal(c, p.n, format, alpha)) continue;
            put_glow(p, 0);
            const float glow = remaster::glow_of(seen) * float(alpha) / 31;
            if (tell)
                log("lighting: see-through: format %d alpha %d, %.2f %.2f %.2f soft %.2f, corner %d %d %d, glow %.2f\n", format, alpha,
                    double(t.r), double(t.g), double(t.b), double(t.soft), p.color[0], p.color[1], p.color[2], double(glow));
            if (glow <= 0) continue;
            float side = 0;
            for (int i = 0; i < p.n; i++) {
                const LightVec3 e = c[(i + 1) % p.n] - c[i];
                side = std::max(side, std::sqrt(remaster::dot(e, e)));
            }
            if (side < 0.15f || side > 4.0f) continue;  // (sparks; sheets of light, water)
            spots_.push_back({mid, side, glow, {seen.r, seen.g, seen.b}});
            continue;
        }
        const bool lit = (p.attr & 15) != 0;
        if (format != 0) {
            Look& l = look_of(gpu, p.texparam, p.texpal);
            const float er = l.look.r * float(p.color[0]) / 31, eg = l.look.g * float(p.color[1]) / 31,
                        eb = l.look.b * float(p.color[2]) / 31;
            if (remaster::is_bright_window(er, eg, eb, lit, indoors)) {
                put_glow(p, 1);
            } else if (l.look.vivid > 0.2f || l.look.magic > 0.2f) {
                const LightVec3 at = to_world(u, p.pos[0]), off = at - l.at;
                if (remaster::dot(off, off) < 1e-3f) {
                    if (l.on[0] != p.tex[0][0] || l.on[1] != p.tex[0][1]) l.moves = 120;
                } else if (l.sample != pictures_) {
                    l.at = at;
                }
                if (remaster::dot(off, off) < 1e-3f || l.sample != pictures_) l.on[0] = p.tex[0][0], l.on[1] = p.tex[0][1];
                if (l.sample != pictures_ && l.moves > 0) l.moves--;
                l.sample = pictures_;
                const bool own = remaster::burns(l.look, lit, l.moves > 0);
                if (tell)
                    log("lighting: warm: format %d %08x, %.2f %.2f %.2f vivid %.2f, corner %d %d %d, %s%s%s\n", format, p.texparam,
                        double(l.look.r), double(l.look.g), double(l.look.b), double(l.look.vivid), p.color[0], p.color[1], p.color[2],
                        lit ? "lit " : "", l.moves ? "moves " : "", own ? "burns" : "");
                if (own) put_glow(p, 1);
            }
        } else if (remaster::is_bright_window(float(p.color[0]) / 31, float(p.color[1]) / 31, float(p.color[2]) / 31, lit, indoors)) {
            put_glow(p, 1);
        }
        if (!need_shadows) continue;
        const bool holes = format != 0 && has_holes(p.texparam);
        LightVec3 c[4];
        for (int i = 0; i < p.n; i++) c[i] = to_world(u, p.pos[i]);
        if (remaster::is_flat_sheet(c, p.n, floor_y)) continue;
        if (!remaster::drawn_along(c[0], c[1], c[2], travel, p.attr >> 7 & 1, p.attr >> 6 & 1, mirrored)) continue;
        items.push_back({holes ? (uint64_t(p.texpal) << 32) | (p.texparam & 0x3FFFFFFF) : 0, &p});
    }
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.key < b.key; });
    for (const Item& it : items) {
        const melonDS::FfccLightPoly& p = *it.p;
        if (batches_.empty() || batches_.back().texture != it.key)
            batches_.push_back({it.key, p.texparam, int(vertices_.size() / 5), 0});
        const float iw = 1.0f / float(16 * (8 << ((p.texparam >> 20) & 7))), ih = 1.0f / float(16 * (8 << ((p.texparam >> 23) & 7)));
        LightVec3 c[4];
        for (int i = 0; i < p.n; i++) c[i] = to_world(u, p.pos[i]);
        const auto put = [&](int i) { vertices_.insert(vertices_.end(), {c[i].x, c[i].y, c[i].z, float(p.tex[i][0]) * iw, float(p.tex[i][1]) * ih}); };
        put(0), put(1), put(2);
        if (p.n == 4) put(0), put(2), put(3);
        batches_.back().count = int(vertices_.size() / 5) - batches_.back().first;
    }
}

void GlLighting::frame() {
    scenes_.frame();
    g_frame++;
}

void GlLighting::post(melonDS::GPU& gpu, unsigned color, unsigned depth, int w, int h) {
    if (!any_on() || !depth || w <= 0 || h <= 0) return;
    const auto& g = gpu.GPU3D;
    int at = -1;
    bool w_buffer = false;
    for (uint32_t i = 0; i < g.RenderNumPolygons && at < 0; i++) {
        at = melonDS::light_scene_of(g.RenderPolygonRAM[i]->Attr);
        w_buffer = g.RenderPolygonRAM[i]->WBuffer;
    }
    if (at < 0 || at >= melonDS::kLightReal + melonDS::kLightReplayed || !w_buffer) return;
    const melonDS::FfccLightScene& s = melonDS::FfccLightScenes[at];
    if (!s.camera_ok || !s.projection_ok || s.polys.size() < 8) return;
    float camera[16], projection[16];
    for (int i = 0; i < 16; i++) camera[i] = float(s.camera[i]) / 4096, projection[i] = float(s.projection[i]) / 4096;
    Unproject u;
    const float wide = float(256 + 2 * s.squeeze);
    if (!remaster::make_unproject(camera, projection, 256.0f / wide, u)) return;

    // How far away the scene is: the nearest, mean depth, and lowest point of the in-picture solid corners.
    float nearest = 1e9f, sum = 0, floor_y = 1e9f;
    int n = 0;
    for (const melonDS::FfccLightPoly& p : s.polys) {
        if (((p.attr >> 16) & 31) != 31) continue;
        for (int i = 0; i < p.n; i++) {
            const int32_t cw = p.pos[i][2];
            if (cw <= 256 || std::abs(p.pos[i][0]) > cw || std::abs(p.pos[i][1]) > cw) continue;
            const float w_world = float(cw) / 4096;
            nearest = std::min(nearest, w_world), sum += std::min(w_world, 60.0f), n++;
            if (w_world < 60.0f) floor_y = std::min(floor_y, to_world(u, p.pos[i]).y);
        }
    }
    if (!n) return;
    const float raw_mean = sum / float(n);

    const KeepState keep;
    if (!ensure(w, h)) return;
    timing().begin();
    pictures_++;
    const bool want_indoors = indoors_.load(std::memory_order_relaxed);
    const bool want_cutscene = cutscene_.load(std::memory_order_relaxed);
    const bool day_on = day_time_active_.load(std::memory_order_relaxed);
    const float day_hours = day_time_hours_.load(std::memory_order_relaxed);
    constexpr float kDtSec = 1.0f / 60.0f;
    const remaster::SunStyle base_out = remaster::sun_style(0.0f);
    const ::remaster::NoonBaseline noon_base{
        {base_out.to_sun.x, base_out.to_sun.y, base_out.to_sun.z},
        base_out.strength,
        base_out.softness,
    };
    const auto day_sample = day_on ? ::remaster::evaluate_day_cycle(day_hours, noon_base) : ::remaster::DayCycleSample{};
    const auto stable_dir = day_on ? shadow_stabilizer_.update(day_hours, kDtSec, noon_base, day_sample.shadow_strength)
                                   : ::remaster::Vec3{base_out.to_sun.x, base_out.to_sun.y, base_out.to_sun.z};
    if (day_on) {
        scene_blender_.update(want_indoors, want_cutscene, kDtSec);
    }
    const float day_w = day_on ? scene_blender_.effective_lighting_weight() : 0.0f;
    const auto blend_sun = [&](const remaster::SunStyle& base) -> remaster::SunStyle {
        if (!day_on || day_w <= 1e-6f) return base;
        const LightVec3 target_dir{stable_dir.x, stable_dir.y, stable_dir.z};
        const LightVec3 dir = remaster::normalized(base.to_sun * (1.0f - day_w) + target_dir * day_w);
        const float strength = base.strength * (1.0f - day_w) + day_sample.shadow_strength * day_w;
        const float softness = base.softness * (1.0f - day_w) + day_sample.shadow_softness * day_w;
        return {dir, strength, softness};
    };

    std::vector<remaster::PointLight> lights;
    float indoors = want_indoors ? 1.0f : 0.0f;
    // Update sun style first from current scene's indoor blend, then build shadow casters along that sun direction.
    const remaster::SunStyle pre_style = blend_sun(remaster::sun_style(indoors));
    build(gpu, s, u, floor_y, pre_style.to_sun, want_indoors, on_);
    const float mean = on_ ? scenes_.update(raw_mean, u, spots_, lights, want_indoors, &indoors) : raw_mean;
    const remaster::SunStyle style = blend_sun(remaster::sun_style(indoors));
    const float point_boost = day_on ? (1.0f + (day_sample.emissive_boost - 1.0f) * day_w) : 1.0f;
    const LightVec3 focus = u(0, 0, mean);

    // The shadow map: its reach in steps, so its pixels do not change size as the camera moves a little.
    float extent = 8;
    while (extent < mean * 1.1f && extent < 60) extent *= 1.5f;
    const remaster::ShadowView sun = remaster::snapped_shadow_view(focus, style.to_sun, extent, extent * 2, kShadowSize);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    if (on_) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glBindFramebuffer(GL_FRAMEBUFFER, shadow_fb_);
        glViewport(0, 0, kShadowSize, kShadowSize);
        glClear(GL_DEPTH_BUFFER_BIT);
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices_.size() * sizeof(float)), vertices_.data(), GL_STREAM_DRAW);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.5f, 2.0f);
        glUseProgram(shadow_program_);
        glUniformMatrix4fv(glGetUniformLocation(shadow_program_, "uSun"), 1, GL_FALSE, sun.m);
        glUniform1i(glGetUniformLocation(shadow_program_, "uTexture"), 0);
        const GLint layer_at = glGetUniformLocation(shadow_program_, "uLayer"), wrap_at = glGetUniformLocation(shadow_program_, "uWrap");
        glActiveTexture(GL_TEXTURE0);
        for (const Batch& b : batches_) {
            unsigned tex = 0;
            uint32_t layer = 0;
            const uint32_t t = b.texparam;
            const bool holes = b.texture && melonDS::FfccLightTexture &&
                               melonDS::FfccLightTexture(melonDS::FfccLightRenderer, t, uint32_t(b.texture >> 32), &tex, &layer);
            if (holes) {
                glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
                glUniform4i(wrap_at, int(t >> 16 & 1), int(t >> 17 & 1), int(t >> 18 & 1), int(t >> 19 & 1));
            }
            glUniform1i(layer_at, holes ? int(layer) : -1);
            glDrawArrays(GL_TRIANGLES, b.first, b.count);
        }
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisable(GL_DEPTH_TEST);
    }

    // (the 3D texture is as wide as the widescreen setting makes it, the scene's view maybe only its middle)
    const float full = 192.0f * float(w) / float(h);
    const float viewport[4] = {float(s.viewport[0]) / full, float(s.viewport[3]) / 192, float(s.viewport[4]) / full,
                               float(s.viewport[5]) / 192};
    if (!glows_.empty()) draw_glows(depth, viewport, w, h);
    if (ao_mode_ > 0) draw_ao(depth, u, viewport, nearest * 0.8f, w, h);

    if (on_ || ao_mode_ > 0) {
        // The picture as it is, to read from while writing over it.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, copy_fb_);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb_);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, copy_tex_, 0);
        const GLenum attachment = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &attachment);
        glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, fb_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        glViewport(0, 0, w, h);
        glBindVertexArray(empty_vao_);
        glUseProgram(light_program_);
        const auto loc = [&](const char* name) { return glGetUniformLocation(light_program_, name); };
        const auto vec = [&](const char* name, LightVec3 v) { glUniform3f(loc(name), v.x, v.y, v.z); };
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, copy_tex_);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, depth);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, shadow_tex_);
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, glow_tex_);
        glUniform1i(loc("uGlow"), 3);
        glUniform1i(loc("uGlows"), int(glows_.size()));
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, melonDS::FfccLightAttrTex);
        glUniform1i(loc("uAttr"), 4);
        glUniform1i(loc("uAttrOn"), melonDS::FfccLightAttrTex ? 1 : 0);
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, ao_tex_[0]);
        glUniform1i(loc("uAo"), 5);
        glUniform1f(loc("uAoStrength"), ao_mode_ == 2 ? 0.95f : (ao_mode_ == 1 ? 0.50f : 0.0f));
        glUniform1i(loc("uLightingOn"), on_ ? 1 : 0);
        glUniform1i(loc("uColor"), 0);
        glUniform1i(loc("uDepth"), 1);
        glUniform1i(loc("uShadow"), 2);
        vec("uWorldX", u.x), vec("uWorldY", u.y), vec("uWorldDepth", u.depth), vec("uWorldOrigin", u.origin);
        glUniform4fv(loc("uViewport"), 1, viewport);
        glUniform1f(loc("uNear"), nearest * 0.8f);
        glUniformMatrix4fv(loc("uSun"), 1, GL_FALSE, sun.m);
        vec("uToSun", style.to_sun);
        glUniform1f(loc("uShadowTexel"), sun.texel);
        glUniform2f(loc("uShadowPixel"), 1.0f / kShadowSize, 1.0f / kShadowSize);
        glUniform1f(loc("uShadowSpread"), style.softness);
        glUniform1f(loc("uShadowStrength"), style.strength);
        float place[32] = {}, tint[32] = {};
        for (size_t i = 0; i < lights.size(); i++) {
            const remaster::PointLight& l = lights[i];
            const float boosted_strength = l.strength * point_boost;
            const float p4[4] = {l.at.x, l.at.y, l.at.z, l.radius}, c4[4] = {l.color.x, l.color.y, l.color.z, boosted_strength};
            std::memcpy(place + i * 4, p4, sizeof p4), std::memcpy(tint + i * 4, c4, sizeof c4);
        }
        glUniform1i(loc("uLights"), int(lights.size()));
        glUniform4fv(loc("uLightAt"), 8, place);
        glUniform4fv(loc("uLightColor"), 8, tint);
        const bool fog_on = (g.RenderDispCnt & (1u << 7)) != 0;
        glUniform1i(loc("uFogOn"), fog_on ? 1 : 0);
        if (fog_on) {
            glUniform1f(loc("uFogOffset"), float(g.RenderFogOffset));
            glUniform1f(loc("uFogScale"), std::ldexp(1.0f, int(g.RenderFogShift) - 19));
            float fog_table[34];
            for (int i = 0; i < 34; i++)
                fog_table[i] = g.RenderFogDensityTable[i] >= 127 ? 1.0f : float(g.RenderFogDensityTable[i]) / 128.0f;
            glUniform1fv(loc("uFogTable"), 34, fog_table);
            const uint32_t fc = g.RenderFogColor;
            glUniform3f(loc("uFogColor"), float(fc & 31u) / 31.0f, float((fc >> 5) & 31u) / 31.0f, float((fc >> 10) & 31u) / 31.0f);
        }
        glUniform1i(loc("uDebug"), debug_view());
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    if (glow_mode_ > 0) draw_bloom(color, depth, w, h);
    timing().end();

    if (debug_view() && ++logged_ % 60 == 1) {
        const LightVec3 eye = u.eye(), f = u.forward();
        log("lighting: %zu polygons, %zu batches, eye %.1f %.1f %.1f, forward %.2f %.2f %.2f, depth near %.2f mean %.2f, reach %.0f, "
            "%zu glowing, %zu lights\n", s.polys.size(), batches_.size(), double(eye.x), double(eye.y), double(eye.z), double(f.x),
            double(f.y), double(f.z), double(nearest), double(mean), double(extent), spots_.size(), lights.size());
        for (const remaster::PointLight& l : lights)
            log("lighting:   at %.1f %.1f %.1f, colour %.2f %.2f %.2f, radius %.1f, strength %.2f\n", double(l.at.x), double(l.at.y),
                double(l.at.z), double(l.color.x), double(l.color.y), double(l.color.z), double(l.radius), double(l.strength));
    }
}

}  // namespace ntr
