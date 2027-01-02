// Private shared definitions for the split Metal presenter (mtl_present.mm + mtl_present_ui.mm).
#pragma once

#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <SDL3/SDL.h>
#include <dispatch/dispatch.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "MetalContext.h"
#include "continue_capture.hpp"
#include "font8x8_basic.h"
#include "font8x8_ext_latin.h"
#include "gl_present.hpp"
#include "hd_layout.hpp"
#include "mtl_shaders.hpp"
#include "stb_truetype.h"
#include "ui_text.hpp"

namespace ntr {
namespace mtl_pres {

struct PresentUniforms {
    float view[2];
    float shift;
    float layer;
    float color[4];
    float rect[4];
    float radius;
    float border;
    float fade;
    int mode;
    int swap;
    int pad0;
    int pad1;
    int pad2;
};

struct FilterUniforms {
    float view[2];
    float shift;
    float layer;
    float fade;
    int swap;
    int filter_id;
    int pad;
    float src[4];
    float grid[4];
    float dst[4];
    float opts[4];
    float crop[4];
    float tex_info[4];
};

struct EasuUniforms {
    float con0[4];
    int crop_bounds[4];
    int layer;
    int swap;
    int p0;
    int p1;
};

struct RcasUniforms {
    float view[2];
    float shift;
    float fade;
    int dst_size[2];
    float sharpness;
    int p0;
};

struct GsrUniforms {
    float view[2];
    float shift;
    float fade;
    int crop_bounds[4];
    int layer;
    int swap;
    float sharpness;
    int p0;
};

static_assert(sizeof(PresentUniforms) == 80, "PresentUniforms must match MSL 16-byte alignment");
static_assert(sizeof(FilterUniforms) == 128, "FilterUniforms must match MSL layout");
static_assert(sizeof(EasuUniforms) == 48, "EasuUniforms must match MSL layout");
static_assert(sizeof(RcasUniforms) == 32, "RcasUniforms must match MSL layout");
static_assert(sizeof(GsrUniforms) == 48, "GsrUniforms must match MSL layout");

inline void argb_to_float4(uint32_t argb, float out[4]) {
    out[0] = float((argb >> 16) & 0xFFu) / 255.0f;
    out[1] = float((argb >> 8) & 0xFFu) / 255.0f;
    out[2] = float(argb & 0xFFu) / 255.0f;
    out[3] = float((argb >> 24) & 0xFFu) / 255.0f;
}

inline std::vector<uint32_t> utf8_to_codepoints(const std::string& s) {
    std::vector<uint32_t> cps;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = c;
        int n = 1;
        if (c >= 0xF0 && i + 3 < s.size()) cp = c & 7u, n = 4;
        else if (c >= 0xE0 && i + 2 < s.size()) cp = c & 15u, n = 3;
        else if (c >= 0xC0 && i + 1 < s.size()) cp = c & 31u, n = 2;
        for (int k = 1; k < n; k++) cp = (cp << 6) | (static_cast<unsigned char>(s[i + size_t(k)]) & 63u);
        cps.push_back(cp);
        i += size_t(n);
    }
    return cps;
}

inline int thicken_bmp(const unsigned char* bmp, int& w, int& h, float reach, std::vector<unsigned char>& out) {
    const int r = int(std::ceil(reach)), tw = w + 2 * r, th = h + 2 * r;
    out.assign(size_t(tw) * size_t(th), 0);
    for (int dy = -r; dy <= r; ++dy) {
        for (int dx = -r; dx <= r; ++dx) {
            const float k = std::clamp(reach + 1.0f - std::hypot(float(dx), float(dy)), 0.0f, 1.0f);
            if (k <= 0.0f) continue;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    unsigned char& t = out[size_t(y + r + dy) * size_t(tw) + size_t(x + r + dx)];
                    t = std::max(t, static_cast<unsigned char>(float(bmp[y * w + x]) * k));
                }
            }
        }
    }
    w = tw, h = th;
    return r;
}

inline MTLVertexDescriptor* make_quad_vertex_desc() {
    MTLVertexDescriptor* vd = [[MTLVertexDescriptor alloc] init];
    vd.attributes[0].format = MTLVertexFormatFloat2;
    vd.attributes[0].offset = 0;
    vd.attributes[0].bufferIndex = 0;
    vd.attributes[1].format = MTLVertexFormatFloat2;
    vd.attributes[1].offset = sizeof(float) * 2;
    vd.attributes[1].bufferIndex = 0;
    vd.layouts[0].stride = sizeof(float) * 4;
    vd.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
    return vd;
}

inline id<MTLRenderPipelineState> make_pipe(id<MTLDevice> dev, id<MTLLibrary> lib, NSString* vs_name, NSString* fs_name,
                                     MTLPixelFormat fmt, bool blend, bool use_vdesc, std::string& err) {
    id<MTLFunction> vs = [lib newFunctionWithName:vs_name];
    id<MTLFunction> fs = [lib newFunctionWithName:fs_name];
    if (!vs || !fs) {
        err = "Missing Metal shader function";
        return nil;
    }
    MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
    d.vertexFunction = vs;
    d.fragmentFunction = fs;
    if (use_vdesc) d.vertexDescriptor = make_quad_vertex_desc();
    MTLRenderPipelineColorAttachmentDescriptor* c = d.colorAttachments[0];
    c.pixelFormat = fmt;
    c.blendingEnabled = blend ? YES : NO;
    if (blend) {
        c.rgbBlendOperation = MTLBlendOperationAdd;
        c.alphaBlendOperation = MTLBlendOperationAdd;
        c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        c.sourceAlphaBlendFactor = MTLBlendFactorOne;
        c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }
    NSError* ns_err = nil;
    id<MTLRenderPipelineState> pso = [dev newRenderPipelineStateWithDescriptor:d error:&ns_err];
    if (!pso && ns_err) err = ns_err.localizedDescription.UTF8String;
    return pso;
}

inline id<MTLSamplerState> make_sampler(id<MTLDevice> dev, MTLSamplerMinMagFilter f) {
    MTLSamplerDescriptor* d = [[MTLSamplerDescriptor alloc] init];
    d.minFilter = f;
    d.magFilter = f;
    d.sAddressMode = MTLSamplerAddressModeClampToEdge;
    d.tAddressMode = MTLSamplerAddressModeClampToEdge;
    return [dev newSamplerStateWithDescriptor:d];
}

inline void copy_tex_slice(id<MTLCommandBuffer> cmd, id<MTLTexture> src, NSUInteger src_slice, id<MTLTexture> dst,
                    NSUInteger dst_slice, NSUInteger w, NSUInteger h) {
    if (!cmd || !src || !dst || w == 0 || h == 0) return;
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromTexture:src
              sourceSlice:src_slice
              sourceLevel:0
             sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(w, h, 1)
                toTexture:dst
         destinationSlice:dst_slice
         destinationLevel:0
        destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];
}

}  // namespace mtl_pres

using namespace mtl_pres;

struct GlPresenter::MetalImpl {
    SDL_MetalView view = nullptr;
    bool owns_view = false;
    int drawable_w = 0, drawable_h = 0;
    CAMetalLayer* layer = nil;
    id<CAMetalDrawable> drawable = nil;
    id<MTLTexture> target = nil;
    id<MTLCommandBuffer> cmd = nil;
    id<MTLRenderCommandEncoder> enc = nil;
    bool encoder_dirty = false;
    bool has_scissor = false;
    MTLScissorRect scissor{0, 0, 1, 1};

    id<MTLRenderPipelineState> pipe_blend = nil;
    id<MTLRenderPipelineState> pipe_opaque = nil;
    id<MTLRenderPipelineState> pipe_filter = nil;
    id<MTLRenderPipelineState> pipe_easu = nil;
    id<MTLRenderPipelineState> pipe_rcas = nil;
    id<MTLRenderPipelineState> pipe_gsr = nil;

    id<MTLSamplerState> smp_nearest = nil;
    id<MTLSamplerState> smp_linear = nil;

    // Triple-buffered dynamic vertex ring for UI & screen quads.
    static constexpr size_t kMaxVerts = 6 * 16384;
    static constexpr int kRingCount = 3;
    id<MTLBuffer> vbuf[kRingCount] = {};
    dispatch_semaphore_t frame_sem = nil;
    bool frame_in_flight = false;
    int ring_idx = 0;
    size_t vert_pos = 0;

    // Owned textures.
    id<MTLTexture> dummy_array = nil;
    id<MTLTexture> dummy_2d = nil;
    id<MTLTexture> soft_tex[kRingCount] = {};
    id<MTLTexture> font_tex = nil;
    id<MTLTexture> hd_font_tex = nil;
    id<MTLTexture> ui_font_tex = nil;
    id<MTLTexture> label_tex = nil;
    id<MTLTexture> rom_font_tex = nil;
    id<MTLTexture> sprite_tex = nil;
    id<MTLTexture> thumb_tex = nil;
    id<MTLTexture> ui_image_tex[kUiImages] = {};
    id<MTLTexture> image_tex[kImageSlots] = {};
    id<MTLTexture> held_tex[2] = {};
    id<MTLTexture> wait_tex = nil;
    id<MTLTexture> next_tex[2] = {};
    id<MTLTexture> ahead_tex[2][kAhead] = {};
    id<MTLTexture> kept_tex = nil;
    id<MTLTexture> blur_tex[kBlurSteps] = {};
    id<MTLTexture> easu_tex = nil;
    int easu_w = 0, easu_h = 0;

    // Current bound textures & uniforms state.
    id<MTLTexture> cur_tex = nil;
    id<MTLTexture> cur_font = nil;
    id<MTLTexture> cur_image = nil;
    id<MTLSamplerState> cur_tex_smp = nil;
    id<MTLSamplerState> cur_image_smp = nil;
    PresentUniforms u{};

    void reset_uniforms() {
        std::memset(&u, 0, sizeof(u));
        u.fade = 1.0f;
        u.color[0] = u.color[1] = u.color[2] = u.color[3] = 1.0f;
        u.view[0] = 1.0f;
        u.view[1] = 1.0f;
    }

    void end_encoder() {
        if (enc) {
            [enc endEncoding];
            enc = nil;
        }
    }

    id<MTLRenderCommandEncoder> ensure_encoder(int width, int height) {
        if (enc) return enc;
        if (!cmd || !target) return nil;
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = target;
        rp.colorAttachments[0].loadAction = encoder_dirty ? MTLLoadActionLoad : MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        enc = [cmd renderCommandEncoderWithDescriptor:rp];
        encoder_dirty = true;
        MTLViewport vp{0.0, 0.0, double(width), double(height), 0.0, 1.0};
        [enc setViewport:vp];
        if (has_scissor) [enc setScissorRect:scissor];
        return enc;
    }

    void apply_scissor(int w, int h, bool on, int x, int y, int sw, int sh) {
        if (!on) {
            has_scissor = false;
            if (enc) [enc setScissorRect:MTLScissorRect{0, 0, NSUInteger(std::max(1, w)), NSUInteger(std::max(1, h))}];
            return;
        }
        const int x0 = std::clamp(x, 0, std::max(1, w) - 1);
        const int y0 = std::clamp(y, 0, std::max(1, h) - 1);
        const int cw = std::clamp(sw, 0, w - x0);
        const int ch = std::clamp(sh, 0, h - y0);
        has_scissor = true;
        scissor = MTLScissorRect{NSUInteger(x0), NSUInteger(y0), NSUInteger(std::max(1, cw)), NSUInteger(std::max(1, ch))};
        if (enc) [enc setScissorRect:scissor];
    }

    void flush_for_ring(int vw, int vh) {
        if (cmd) {
            end_encoder();
            [cmd commit];
            [cmd waitUntilCompleted];
            cmd = [mtl::command_queue() commandBuffer];
        }
        vert_pos = 0;
        ensure_encoder(vw, vh);
    }

    size_t write_verts(const float* data, size_t count, int vw = 0, int vh = 0) {
        if (vert_pos + count > kMaxVerts) {
            if (vw > 0 && vh > 0) flush_for_ring(vw, vh);
            else vert_pos = 0;
        }
        const size_t offset_verts = vert_pos;
        uint8_t* base = static_cast<uint8_t*>(vbuf[ring_idx].contents);
        std::memcpy(base + offset_verts * 4 * sizeof(float), data, count * 4 * sizeof(float));
        vert_pos += count;
        return offset_verts * 4 * sizeof(float);
    }

    void emit_quad_verts(const Rect& r, float u0, float v0, float u1, float v1, float angle,
                         const Rect& over, float over_bend, float out[24]) {
        float x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
        if (over_bend > 0.0f && over.w > 0.0f && over.h > 0.0f) {
            const float mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f;
            float ax = x0, ay = my, bx = x1, by = my, cx = mx, cy = y0, dx = mx, dy = y1;
            unbend_point(over, over_bend, ax, ay);
            unbend_point(over, over_bend, bx, by);
            unbend_point(over, over_bend, cx, cy);
            unbend_point(over, over_bend, dx, dy);
            x0 = ax, x1 = bx, y0 = cy, y1 = dy;
        }
        float px[4] = {x0, x1, x1, x0};
        float py[4] = {y0, y0, y1, y1};
        if (angle != 0.0f) {
            const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
            const float cs = std::cos(angle), sn = std::sin(angle);
            for (int i = 0; i < 4; i++) {
                const float lx = px[i] - cx, ly = py[i] - cy;
                px[i] = cx + lx * cs - ly * sn;
                py[i] = cy + lx * sn + ly * cs;
            }
        }
        const float tri[24] = {
            px[0], py[0], u0, v0, px[1], py[1], u1, v0, px[2], py[2], u1, v1,
            px[0], py[0], u0, v0, px[2], py[2], u1, v1, px[3], py[3], u0, v1,
        };
        std::memcpy(out, tri, sizeof(tri));
    }

    void draw_quad(int vw, int vh, const Rect& r, float u0, float v0, float u1, float v1, float angle,
                   const Rect& over, float over_bend, bool opaque = false) {
        id<MTLRenderCommandEncoder> e = ensure_encoder(vw, vh);
        if (!e) return;
        float verts[24];
        emit_quad_verts(r, u0, v0, u1, v1, angle, over, over_bend, verts);
        const size_t off = write_verts(verts, 6, vw, vh);
        e = enc;
        if (!e) return;
        u.view[0] = float(vw);
        u.view[1] = float(vh);
        [e setRenderPipelineState:opaque ? pipe_opaque : pipe_blend];
        [e setVertexBuffer:vbuf[ring_idx] offset:off atIndex:0];
        [e setVertexBytes:&u length:sizeof(u) atIndex:1];
        [e setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [e setFragmentTexture:cur_tex ? cur_tex : dummy_array atIndex:0];
        [e setFragmentTexture:cur_font ? cur_font : dummy_2d atIndex:1];
        [e setFragmentTexture:cur_image ? cur_image : dummy_2d atIndex:2];
        [e setFragmentSamplerState:cur_tex_smp ? cur_tex_smp : smp_nearest atIndex:0];
        [e setFragmentSamplerState:smp_linear atIndex:1];
        [e setFragmentSamplerState:cur_image_smp ? cur_image_smp : smp_nearest atIndex:2];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    }

    id<MTLTexture> make_r8_atlas(int size) {
        id<MTLTexture> t = mtl::make_texture_2d(size, size, MTLPixelFormatR8Unorm,
                                                MTLTextureUsageShaderRead, MTLStorageModeShared);
        std::vector<uint8_t> zeros(size_t(size) * size_t(size), 0);
        [t replaceRegion:MTLRegionMake2D(0, 0, NSUInteger(size), NSUInteger(size))
             mipmapLevel:0
               withBytes:zeros.data()
             bytesPerRow:NSUInteger(size)];
        return t;
    }

    id<MTLTexture> resolve_tex(const ntr::Frame& frame, int layer_idx, bool from_held, int& out_w, int& out_h,
                               int& out_slice) {
        if (from_held && layer_idx >= 0 && layer_idx <= 1 && held_tex[layer_idx]) {
            out_w = int(held_tex[layer_idx].width);
            out_h = int(held_tex[layer_idx].height);
            out_slice = 0;
            return held_tex[layer_idx];
        }
        if (frame.top && frame.bottom) {
            const uint32_t* px = layer_idx == 0 ? frame.top : frame.bottom;
            id<MTLTexture> st = soft_tex[ring_idx];
            [st replaceRegion:MTLRegionMake2D(0, 0, 256, 192)
                  mipmapLevel:0
                        slice:NSUInteger(layer_idx)
                    withBytes:px
                  bytesPerRow:256 * 4
                bytesPerImage:256 * 192 * 4];
            out_w = 256;
            out_h = 192;
            out_slice = layer_idx;
            return st;
        }
        if (frame.gl_texture) {
            id<MTLTexture> t = mtl::lookup_texture(frame.gl_texture);
            if (!t) return nil;
            out_w = int(t.width);
            out_h = int(t.height);
            out_slice = layer_idx;
            return t;
        }
        return nil;
    }
};

}  // namespace ntr
