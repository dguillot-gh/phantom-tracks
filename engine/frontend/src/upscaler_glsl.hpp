// AMD FidelityFX Super Resolution 1.0 (FSR 1.0) EASU/RCAS and Snapdragon Game Super Resolution 1
// (GSR 1) fragment/vertex shader bodies.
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

// Pass 2 (RCAS) and single-pass GSR vertex shader: matches GlPresenter's kVertex (uView + uShift).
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

//============================================================================================================
// Snapdragon Game Super Resolution 1 (GSR 1) single-pass fragment shader.
// Adapted from github.com/SnapdragonStudios/snapdragon-gsr
//   sgsr/v1/include/glsl/sgsr1_shader_mobile.frag (commit d926f074, OperationMode 1: RGBA, green edge check)
//
// Copyright (c) 2023-2025, Qualcomm Innovation Center, Inc. All rights reserved.
// SPDX-License-Identifier: BSD-3-Clause
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
// 1. Redistributions of source code must retain the above copyright notice,
//    this list of conditions and the following disclaimer.
//
// 2. Redistributions in binary form must reproduce the above copyright notice,
//    this list of conditions and the following disclaimer in the documentation
//    and/or other materials provided with the distribution.
//
// 3. Neither the name of the copyright holder nor the names of its contributors
//    may be used to endorse or promote products derived from this software
//    without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//============================================================================================================
// Single-pass GSR 1 fragment shader (OperationMode 1, no edge direction).
// Draws directly to the current framebuffer using texelFetch clamped inside uCropBounds:
//   - Flat pixels (edgeVote <= 8/255): 4 texelFetch calls (bilinear base sample).
//   - Edge pixels (edgeVote >  8/255): 12 texelFetch calls total (4 center RGB reused as green + 8 outer green).
inline constexpr const char* kUpscalerGsrFrag = R"(
in highp vec2 vUV;
out mediump vec4 oColor;
uniform sampler2DArray uTex;
uniform int uLayer;
uniform int uSwap;
uniform ivec4 uCropBounds;   // inclusive texel bounds: (cropX0, cropY0, cropX1, cropY1)
uniform mediump float uSharpness; // edgeSharpness: 1.0 (0%) .. 2.0 (100%)
uniform mediump float uFade;

const mediump float kEdgeThreshold = 8.0 / 255.0;

mediump vec3 gsr_fetch(ivec2 local_p) {
    ivec2 tp = clamp(uCropBounds.xy + local_p, uCropBounds.xy, uCropBounds.zw);
    mediump vec3 c = texelFetch(uTex, ivec3(tp, uLayer), 0).rgb;
    return uSwap == 1 ? c.bgr : c;
}

// Green channel is unchanged by BGRA->RGBA swap (uSwap).
mediump float gsr_fetch_g(ivec2 local_p) {
    ivec2 tp = clamp(uCropBounds.xy + local_p, uCropBounds.xy, uCropBounds.zw);
    return texelFetch(uTex, ivec3(tp, uLayer), 0).g;
}

mediump float fastLanczos2(mediump float x) {
    mediump float wA = x - 4.0;
    mediump float wB = x * wA - wA;
    wA *= wA;
    return wB * wA;
}

mediump vec2 weightY(mediump float dx, mediump float dy, mediump float c, mediump float std) {
    mediump float x = ((dx * dx) + (dy * dy)) * 0.55 + clamp(abs(c) * std, 0.0, 1.0);
    mediump float w = fastLanczos2(x);
    return vec2(w, w * c);
}

void main() {
    // Texel positions must stay highp (at 4x internal resolution the source is 1024+ wide).
    highp vec2 cropSize = vec2(uCropBounds.zw - uCropBounds.xy + ivec2(1));
    highp vec2 pos = vUV * cropSize - vec2(0.5);
    highp vec2 baseF = floor(pos);
    ivec2 base = ivec2(baseF);
    mediump vec2 pl = vec2(pos - baseF);

    // Bilinear first sample computed from 4 texelFetch calls clamped inside uCropBounds
    // (reused below as the 4 center taps of the 12-tap GSR cross: left.z, right.w, left.y, right.x).
    mediump vec3 c00 = gsr_fetch(base + ivec2(0, 0));
    mediump vec3 c10 = gsr_fetch(base + ivec2(1, 0));
    mediump vec3 c01 = gsr_fetch(base + ivec2(0, 1));
    mediump vec3 c11 = gsr_fetch(base + ivec2(1, 1));
    mediump vec3 color = mix(mix(c00, c10, pl.x), mix(c01, c11, pl.x), pl.y);

    // textureGather returns x = (0,1), y = (1,1), z = (1,0), w = (0,0),
    // as offsets from the lower left texel of the 2 x 2 block.
    // For the left 2x2 block (lower left = base + (-1, 0)):
    //   left.x = (-1, 1), left.y = (0, 1) [c01.g], left.z = (0, 0) [c00.g], left.w = (-1, 0).
    mediump float left_y = c01.g;
    mediump float left_z = c00.g;
    mediump float edgeVote = abs(left_z - left_y) + abs(color.g - left_y) + abs(color.g - left_z);

    if (edgeVote > kEdgeThreshold) {
        mediump vec4 left = vec4(
            gsr_fetch_g(base + ivec2(-1, 1)),
            left_y,
            left_z,
            gsr_fetch_g(base + ivec2(-1, 0))
        );
        // Right 2x2 block (lower left = base + (1, 0)):
        //   right.x = (1, 1) [c11.g], right.y = (2, 1), right.z = (2, 0), right.w = (1, 0) [c10.g].
        mediump vec4 right = vec4(
            c11.g,
            gsr_fetch_g(base + ivec2(2, 1)),
            gsr_fetch_g(base + ivec2(2, 0)),
            c10.g
        );
        // Up 2x2 block (lower left = base + (0, -1)), swizzle .wz -> (0, -1), (1, -1).
        // Down 2x2 block (lower left = base + (0, 1)), swizzle .yx -> (1, 2), (0, 2).
        mediump vec4 upDown = vec4(
            gsr_fetch_g(base + ivec2(0, -1)),
            gsr_fetch_g(base + ivec2(1, -1)),
            gsr_fetch_g(base + ivec2(1,  2)),
            gsr_fetch_g(base + ivec2(0,  2))
        );

        mediump float mean = (left.y + left.z + right.x + right.w) * 0.25;
        left -= vec4(mean);
        right -= vec4(mean);
        upDown -= vec4(mean);
        mediump float colorW = color.g - mean;

        mediump float sum = ((((abs(left.x) + abs(left.y)) + abs(left.z)) + abs(left.w)) +
                             (((abs(right.x) + abs(right.y)) + abs(right.z)) + abs(right.w))) +
                            (((abs(upDown.x) + abs(upDown.y)) + abs(upDown.z)) + abs(upDown.w));
        mediump float std = 2.181818 / max(sum, 1e-5);

        mediump vec2 aWY = weightY(pl.x, pl.y + 1.0, upDown.x, std);
        aWY += weightY(pl.x - 1.0, pl.y + 1.0, upDown.y, std);
        aWY += weightY(pl.x - 1.0, pl.y - 2.0, upDown.z, std);
        aWY += weightY(pl.x, pl.y - 2.0, upDown.w, std);
        aWY += weightY(pl.x + 1.0, pl.y - 1.0, left.x, std);
        aWY += weightY(pl.x, pl.y - 1.0, left.y, std);
        aWY += weightY(pl.x, pl.y, left.z, std);
        aWY += weightY(pl.x + 1.0, pl.y, left.w, std);
        aWY += weightY(pl.x - 1.0, pl.y - 1.0, right.x, std);
        aWY += weightY(pl.x - 2.0, pl.y - 1.0, right.y, std);
        aWY += weightY(pl.x - 2.0, pl.y, right.z, std);
        aWY += weightY(pl.x - 1.0, pl.y, right.w, std);

        mediump float finalY = aWY.y / aWY.x;

        mediump float maxY = max(max(left.y, left.z), max(right.x, right.w));
        mediump float minY = min(min(left.y, left.z), min(right.x, right.w));
        finalY = clamp(uSharpness * finalY, minY, maxY);

        mediump float deltaY = clamp(finalY - colorW, -23.0 / 255.0, 23.0 / 255.0);
        color = clamp(color + vec3(deltaY), 0.0, 1.0);
    }

    oColor = vec4(color, uFade);
}
)";

}  // namespace detail
}  // namespace ntr
