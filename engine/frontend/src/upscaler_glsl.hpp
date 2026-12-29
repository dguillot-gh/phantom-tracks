// AMD FidelityFX Super Resolution 1.0 (FSR 1.0) EASU and RCAS fragment/vertex shader bodies.
// Adapted for OpenGL 3.3 Core, OpenGL 4.1 (macOS), and OpenGL ES 3.00+ using texelFetch (no textureGather,
// no compute shaders, no integer bit-shifts for Adreno 5xx safety), with sub-rectangle clamping on
// GL_TEXTURE_2D_ARRAY sources, uSwap (BGRA->RGBA on ES), uFade, and uShift support.
//
// Copyright(c) 2021 Advanced Micro Devices, Inc. All rights reserved.
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and / or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
#pragma once

namespace ntr {
namespace detail {

inline constexpr const char* kUpscalerGlHeaderDesktop = "#version 330 core\n";
inline constexpr const char* kUpscalerGlHeaderEs =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "precision highp sampler2D;\n"
    "precision highp sampler2DArray;\n";

// Pass 1 (EASU) vertex shader: fullscreen triangle driven by gl_VertexID (no VBO writes needed).
inline constexpr const char* kUpscalerEasuVert = R"(
void main() {
    vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    gl_Position = vec4(p, 0.0, 1.0);
}
)";

// Pass 1 (EASU) fragment shader: AMD FSR 1.0 Edge-Adaptive Spatial Upsampling.
// Uses 12 texelFetch calls on GL_TEXTURE_2D_ARRAY, clamped to uCropBounds = (x0, y0, x1, y1).
inline constexpr const char* kUpscalerEasuFrag = R"(
out vec4 oColor;
uniform sampler2DArray uTex;
uniform int uLayer;
uniform int uSwap;
uniform vec4 uCon0;        // (cropW / dstW, cropH / dstH, 0.5 * cropW / dstW - 0.5, 0.5 * cropH / dstH - 0.5)
uniform ivec4 uCropBounds; // inclusive texel bounds: (cropX0, cropY0, cropX1, cropY1)

vec3 fsr_fetch(ivec2 local_p) {
    ivec2 tp = clamp(uCropBounds.xy + local_p, uCropBounds.xy, uCropBounds.zw);
    vec3 c = texelFetch(uTex, ivec3(tp, uLayer), 0).rgb;
    return uSwap == 1 ? c.bgr : c;
}

float fsr_luma(vec3 c) {
    return 0.5 * c.g + 0.25 * (c.r + c.b);
}

void fsr_easu_tap(inout vec3 aC, inout float aW, vec2 off, vec2 dir, vec2 len2, float lob, float clp, vec3 c) {
    vec2 v;
    v.x = (off.x * dir.x) + (off.y * dir.y);
    v.y = (off.x * (-dir.y)) + (off.y * dir.x);
    v *= len2;
    float d2 = min(dot(v, v), clp);
    float wB = (2.0 / 5.0) * d2 - 1.0;
    float wA = lob * d2 - 1.0;
    wB *= wB;
    wA *= wA;
    wB = (25.0 / 16.0) * wB - (25.0 / 16.0 - 1.0);
    float w = wB * wA;
    aC += c * w;
    aW += w;
}

void fsr_easu_set(inout vec2 dir, inout float len, vec2 pp, bool biS, bool biT, bool biU, bool biV,
                  float lA, float lB, float lC, float lD, float lE) {
    float w = 0.0;
    if (biS) w = (1.0 - pp.x) * (1.0 - pp.y);
    if (biT) w = pp.x * (1.0 - pp.y);
    if (biU) w = (1.0 - pp.x) * pp.y;
    if (biV) w = pp.x * pp.y;
    float dc = lD - lC;
    float cb = lC - lB;
    float lenX = max(abs(dc), abs(cb));
    lenX = lenX > 0.0 ? (1.0 / lenX) : 0.0;
    float dirX = lD - lB;
    dir.x += dirX * w;
    lenX = clamp(abs(dirX) * lenX, 0.0, 1.0);
    lenX *= lenX;
    len += lenX * w;
    float ec = lE - lC;
    float ca = lC - lA;
    float lenY = max(abs(ec), abs(ca));
    lenY = lenY > 0.0 ? (1.0 / lenY) : 0.0;
    float dirY = lE - lA;
    dir.y += dirY * w;
    lenY = clamp(abs(dirY) * lenY, 0.0, 1.0);
    lenY *= lenY;
    len += lenY * w;
}

void main() {
    vec2 ip = gl_FragCoord.xy - vec2(0.5);
    vec2 pp = ip * uCon0.xy + uCon0.zw;
    vec2 fp = floor(pp);
    ivec2 base = ivec2(fp);
    pp -= fp;

    // 12-tap cross footprint:
    //     b c
    //   e f g h
    //   i j k l
    //     n o
    vec3 b = fsr_fetch(base + ivec2( 0, -1));
    vec3 c = fsr_fetch(base + ivec2( 1, -1));
    vec3 e = fsr_fetch(base + ivec2(-1,  0));
    vec3 f = fsr_fetch(base + ivec2( 0,  0));
    vec3 g = fsr_fetch(base + ivec2( 1,  0));
    vec3 h = fsr_fetch(base + ivec2( 2,  0));
    vec3 i = fsr_fetch(base + ivec2(-1,  1));
    vec3 j = fsr_fetch(base + ivec2( 0,  1));
    vec3 k = fsr_fetch(base + ivec2( 1,  1));
    vec3 l = fsr_fetch(base + ivec2( 2,  1));
    vec3 n = fsr_fetch(base + ivec2( 0,  2));
    vec3 o = fsr_fetch(base + ivec2( 1,  2));

    float bL = fsr_luma(b);
    float cL = fsr_luma(c);
    float eL = fsr_luma(e);
    float fL = fsr_luma(f);
    float gL = fsr_luma(g);
    float hL = fsr_luma(h);
    float iL = fsr_luma(i);
    float jL = fsr_luma(j);
    float kL = fsr_luma(k);
    float lL = fsr_luma(l);
    float nL = fsr_luma(n);
    float oL = fsr_luma(o);

    vec2 dir = vec2(0.0);
    float len = 0.0;
    fsr_easu_set(dir, len, pp, true,  false, false, false, bL, eL, fL, gL, jL);
    fsr_easu_set(dir, len, pp, false, true,  false, false, cL, fL, gL, hL, kL);
    fsr_easu_set(dir, len, pp, false, false, true,  false, fL, iL, jL, kL, nL);
    fsr_easu_set(dir, len, pp, false, false, false, true,  gL, jL, kL, lL, oL);

    float dirR = dir.x * dir.x + dir.y * dir.y;
    bool zro = dirR < (1.0 / 32768.0);
    if (zro) {
        dir = vec2(1.0, 0.0);
    } else {
        dir *= inversesqrt(dirR);
    }

    len = len * 0.5;
    len *= len;
    float stretch = (dir.x * dir.x + dir.y * dir.y) / max(abs(dir.x), abs(dir.y));
    vec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
    float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
    float clp = 1.0 / lob;

    vec3 min4 = min(min(f, g), min(j, k));
    vec3 max4 = max(max(f, g), max(j, k));

    vec3 aC = vec3(0.0);
    float aW = 0.0;
    fsr_easu_tap(aC, aW, vec2( 0.0, -1.0) - pp, dir, len2, lob, clp, b);
    fsr_easu_tap(aC, aW, vec2( 1.0, -1.0) - pp, dir, len2, lob, clp, c);
    fsr_easu_tap(aC, aW, vec2(-1.0,  0.0) - pp, dir, len2, lob, clp, e);
    fsr_easu_tap(aC, aW, vec2( 0.0,  0.0) - pp, dir, len2, lob, clp, f);
    fsr_easu_tap(aC, aW, vec2( 1.0,  0.0) - pp, dir, len2, lob, clp, g);
    fsr_easu_tap(aC, aW, vec2( 2.0,  0.0) - pp, dir, len2, lob, clp, h);
    fsr_easu_tap(aC, aW, vec2(-1.0,  1.0) - pp, dir, len2, lob, clp, i);
    fsr_easu_tap(aC, aW, vec2( 0.0,  1.0) - pp, dir, len2, lob, clp, j);
    fsr_easu_tap(aC, aW, vec2( 1.0,  1.0) - pp, dir, len2, lob, clp, k);
    fsr_easu_tap(aC, aW, vec2( 2.0,  1.0) - pp, dir, len2, lob, clp, l);
    fsr_easu_tap(aC, aW, vec2( 0.0,  2.0) - pp, dir, len2, lob, clp, n);
    fsr_easu_tap(aC, aW, vec2( 1.0,  2.0) - pp, dir, len2, lob, clp, o);

    vec3 pix = min(max4, max(min4, aC / max(aW, 1e-6)));
    oColor = vec4(pix, 1.0);
}
)";

// Pass 2 (RCAS) vertex shader: matches GlPresenter's kVertex (uView + uShift).
inline constexpr const char* kUpscalerRcasVert = R"(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
uniform vec2 uView;
uniform float uShift;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = vec4(aPos.x / uView.x * 2.0 - 1.0, 1.0 - (aPos.y + uShift) / uView.y * 2.0, 0.0, 1.0);
}
)";

// Pass 2 (RCAS) fragment shader: AMD FSR 1.0 Robust Contrast-Adaptive Sharpening.
// 5-tap cross via texelFetch on the intermediate EASU texture, with uFade preserved.
inline constexpr const char* kUpscalerRcasFrag = R"(
in vec2 vUV;
out vec4 oColor;
uniform sampler2D uEasuTex;
uniform ivec2 uDstSize;
uniform float uSharpness; // rcas_con: 0.0 (off) .. 1.0 (max sharpness)
uniform float uFade;

const float kRcasLimit = 0.25 - (1.0 / 16.0);

vec3 rcas_fetch(ivec2 p) {
    ivec2 tp = clamp(p, ivec2(0), uDstSize - ivec2(1));
    return texelFetch(uEasuTex, tp, 0).rgb;
}

float rcas_luma(vec3 c) {
    return 0.5 * c.g + 0.25 * (c.r + c.b);
}

void main() {
    ivec2 sp = clamp(ivec2(floor(vUV * vec2(uDstSize))), ivec2(0), uDstSize - ivec2(1));
    vec3 e = rcas_fetch(sp);
    if (uSharpness <= 0.0) {
        oColor = vec4(e, uFade);
        return;
    }

    vec3 b = rcas_fetch(sp + ivec2( 0, -1));
    vec3 d = rcas_fetch(sp + ivec2(-1,  0));
    vec3 f = rcas_fetch(sp + ivec2( 1,  0));
    vec3 h = rcas_fetch(sp + ivec2( 0,  1));

    float bL = rcas_luma(b);
    float dL = rcas_luma(d);
    float eL = rcas_luma(e);
    float fL = rcas_luma(f);
    float hL = rcas_luma(h);

    // Noise detection.
    float nz = 0.25 * (bL + dL + fL + hL) - eL;
    float rangeL = max(max(max(bL, dL), max(eL, fL)), hL) - min(min(min(bL, dL), min(eL, fL)), hL);
    nz = clamp(abs(nz) / max(rangeL, 1e-5), 0.0, 1.0);
    nz = -0.5 * nz + 1.0;

    // Min and max of ring (b, d, f, h).
    vec3 mn4 = min(min(b, d), min(f, h));
    vec3 mx4 = max(max(b, d), max(f, h));

    // Immediate constants for peak range.
    vec2 peakC = vec2(1.0, -4.0);

    // Limiters, these need to be high precision RCPs.
    vec3 hitMin = mn4 / max(4.0 * mx4, vec3(1e-5));
    vec3 hitMax = (peakC.x - mx4) / min(4.0 * mn4 + peakC.y, vec3(-1e-5));
    vec3 lobeRGB = max(-hitMin, hitMax);
    float lobe = max(-kRcasLimit, min(max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b)), 0.0)) * uSharpness;
    lobe *= nz;

    float rcpL = 1.0 / (4.0 * lobe + 1.0);
    vec3 pix = clamp((lobe * (b + d + f + h) + e) * rcpL, 0.0, 1.0);
    oColor = vec4(pix, uFade);
}
)";

}  // namespace detail
}  // namespace ntr
