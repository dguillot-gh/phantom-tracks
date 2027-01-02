// Native Apple Metal implementation of GlLighting (real-time sun shadows, contact shadows AO, glow/bloom).
#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "GPU.h"
#include "MetalContext.h"
#include "mtl_lighting_shaders.hpp"
#include "gl_lighting.hpp"
#include "ntr/light_capture.h"
#include "runtime_internal.hpp"

namespace ntr {
namespace {

using remaster::LightVec3;
using remaster::Unproject;

constexpr int kShadowSize = 2048;

int g_frame = 0;
int debug_view() {
    static const int v = std::getenv("NTR_LIGHT_DEBUG") ? std::atoi(std::getenv("NTR_LIGHT_DEBUG")) : 0;
    return v != 9 ? v : g_frame < 100 ? 6 : 1 + (g_frame - 100) / 10 % 7;
}


struct ShadowParams {
    float uSun[16];
    int uWrap[4];
    int uLayer;
    int _pad[3];
};

struct GlowParams {
    float uViewport[4];
    float uColor[4];
    int uWrap[4];
    int uLayer;
    int uSolid;
    int _pad[2];
};

struct AoParams {
    float uWorldX[4], uWorldY[4], uWorldDepth[4], uWorldOrigin[4];
    float uViewport[4];
    float uWorldScale[2];
    float uNear;
    float _pad;
};

struct BlurParams { float uDir[2], _pad[2]; };
struct BloomParams { float uTexel[2], uStrength; int uGlows; };

struct LightParams {
    float uWorldX[4], uWorldY[4], uWorldDepth[4], uWorldOrigin[4];
    float uViewport[4];
    float uSun[16];
    float uToSun[4];
    float uShadowInfo[4];
    float uLightAt[8][4];
    float uLightColor[8][4];
    float uFogColor[4];
    float uFogMeta[4];
    float uFlags[4];
    int uLights;
    float uKeepBlob;
    int _pad[2];
    float uFogTable[9][4];
};

struct LightMtlState {
    bool init = false;
    id<MTLRenderPipelineState> psoShadow = nil;
    id<MTLRenderPipelineState> psoGlow = nil;
    id<MTLRenderPipelineState> psoAo = nil;
    id<MTLRenderPipelineState> psoAoBlur = nil;
    id<MTLRenderPipelineState> psoBloomExtract = nil;
    id<MTLRenderPipelineState> psoBloomDown = nil;
    id<MTLRenderPipelineState> psoBloomUp = nil;
    id<MTLRenderPipelineState> psoBloomAdd = nil;
    id<MTLRenderPipelineState> psoLight = nil;
    id<MTLDepthStencilState> dssShadow = nil;
    id<MTLTexture> dummyArray = nil;
    id<MTLTexture> dummy2D = nil;
};

LightMtlState& light_mtl() {
    static LightMtlState s;
    return s;
}

ntr::mtl::TransientSlice upload_verts(const std::vector<float>& v) {
    if (v.empty()) return ntr::mtl::alloc_transient(nullptr, 64);
    return ntr::mtl::alloc_transient(v.data(), v.size() * sizeof(float));
}

LightVec3 to_world(const Unproject& u, const int32_t p[3]) {
    constexpr float k = 1.0f / 4096;
    return u(float(p[0]) * k, float(p[1]) * k, float(p[2]) * k);
}

int texture_format(uint32_t texparam) { return int((texparam >> 26) & 7); }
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
    if (shadow_tex_) ntr::mtl::release_texture(shadow_tex_);
    if (copy_tex_) ntr::mtl::release_texture(copy_tex_);
    if (glow_tex_) ntr::mtl::release_texture(glow_tex_);
    for (unsigned& t : ao_tex_) if (t) ntr::mtl::release_texture(t);
    for (unsigned& t : bloom_tex_) if (t) ntr::mtl::release_texture(t);
    forget();
}

void GlLighting::forget() {
    shadow_program_ = light_program_ = vao_ = empty_vao_ = vbo_ = shadow_tex_ = shadow_fb_ = copy_tex_ = copy_fb_ = fb_ = 0;
    glow_program_ = glow_tex_ = glow_fb_ = 0;
    ao_program_ = ao_blur_program_ = ao_tex_[0] = ao_tex_[1] = ao_fb_ = 0;
    bloom_extract_program_ = bloom_down_program_ = bloom_up_program_ = bloom_add_program_ = 0;
    bloom_tex_[0] = bloom_tex_[1] = bloom_tex_[2] = bloom_fb_ = 0;
    w_ = h_ = 0;
    failed_ = false;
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
    LightMtlState& s = light_mtl();
    id<MTLDevice> dev = ntr::mtl::device();
    if (!dev) return false;

    if (!s.init) {
        s.init = true;
        std::string err;
        id<MTLLibrary> lib = ntr::mtl::compile_library(mtl_shaders::kLightingMSL, "lighting", err);
        if (!lib) { failed_ = true; return false; }
        id<MTLFunction> fvs = [lib newFunctionWithName:@"full_vs"];
        NSError* nsErr = nil;

        {
            MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
            d.vertexFunction = [lib newFunctionWithName:@"shadow_vs"];
            d.fragmentFunction = [lib newFunctionWithName:@"shadow_fs"];
            d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            s.psoShadow = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        }
        {
            MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
            d.vertexFunction = [lib newFunctionWithName:@"glow_vs"];
            d.fragmentFunction = [lib newFunctionWithName:@"glow_fs"];
            MTLRenderPipelineColorAttachmentDescriptor* c0 = d.colorAttachments[0];
            c0.pixelFormat = MTLPixelFormatRG8Unorm;
            c0.blendingEnabled = YES;
            c0.rgbBlendOperation = MTLBlendOperationMax;
            c0.alphaBlendOperation = MTLBlendOperationMax;
            c0.sourceRGBBlendFactor = MTLBlendFactorOne;
            c0.destinationRGBBlendFactor = MTLBlendFactorOne;
            c0.sourceAlphaBlendFactor = MTLBlendFactorOne;
            c0.destinationAlphaBlendFactor = MTLBlendFactorOne;
            s.psoGlow = [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        }
        auto makeFull = [&](NSString* fn, MTLPixelFormat fmt, int blend) -> id<MTLRenderPipelineState> {
            MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
            d.vertexFunction = fvs;
            d.fragmentFunction = [lib newFunctionWithName:fn];
            MTLRenderPipelineColorAttachmentDescriptor* c0 = d.colorAttachments[0];
            c0.pixelFormat = fmt;
            if (blend == 1) {
                c0.blendingEnabled = YES;
                c0.sourceRGBBlendFactor = MTLBlendFactorBlendAlpha;
                c0.destinationRGBBlendFactor = MTLBlendFactorOneMinusBlendAlpha;
                c0.sourceAlphaBlendFactor = MTLBlendFactorBlendAlpha;
                c0.destinationAlphaBlendFactor = MTLBlendFactorOneMinusBlendAlpha;
            } else if (blend == 2) {
                c0.blendingEnabled = YES;
                c0.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
                c0.sourceRGBBlendFactor = MTLBlendFactorOneMinusDestinationColor;
                c0.destinationRGBBlendFactor = MTLBlendFactorOne;
                c0.sourceAlphaBlendFactor = MTLBlendFactorZero;
                c0.destinationAlphaBlendFactor = MTLBlendFactorOne;
            }
            return [dev newRenderPipelineStateWithDescriptor:d error:&nsErr];
        };
        s.psoAo = makeFull(@"ao_fs", MTLPixelFormatR8Unorm, 0);
        s.psoAoBlur = makeFull(@"ao_blur_fs", MTLPixelFormatR8Unorm, 0);
        s.psoBloomExtract = makeFull(@"bloom_extract_fs", MTLPixelFormatRGBA8Unorm, 0);
        s.psoBloomDown = makeFull(@"bloom_down_fs", MTLPixelFormatRGBA8Unorm, 0);
        s.psoBloomUp = makeFull(@"bloom_up_fs", MTLPixelFormatRGBA8Unorm, 1);
        s.psoBloomAdd = makeFull(@"bloom_add_fs", MTLPixelFormatBGRA8Unorm, 2);
        s.psoLight = makeFull(@"light_fs", MTLPixelFormatBGRA8Unorm, 0);

        MTLDepthStencilDescriptor* dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionLess;
        dd.depthWriteEnabled = YES;
        s.dssShadow = [dev newDepthStencilStateWithDescriptor:dd];
        s.dummyArray = ntr::mtl::make_texture_array(1, 1, 1, MTLPixelFormatRGBA8Unorm, MTLTextureUsageShaderRead, MTLStorageModeShared);
        s.dummy2D = ntr::mtl::make_texture_2d(1, 1, MTLPixelFormatRGBA8Unorm, MTLTextureUsageShaderRead, MTLStorageModeShared);
        if (!s.psoShadow || !s.psoGlow || !s.psoAo || !s.psoAoBlur ||
            !s.psoBloomExtract || !s.psoBloomDown || !s.psoBloomUp || !s.psoBloomAdd || !s.psoLight) {
            failed_ = true;
            return false;
        }
    }

    if (!shadow_tex_) {
        id<MTLTexture> st = ntr::mtl::make_texture_2d(
            kShadowSize, kShadowSize, MTLPixelFormatDepth32Float,
            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
        shadow_tex_ = ntr::mtl::register_texture(st);
    }

    if (w != w_ || h != h_ || !copy_tex_) {
        auto set2D = [](unsigned& handle, int tw, int th, MTLPixelFormat fmt) {
            id<MTLTexture> t = ntr::mtl::make_texture_2d(
                tw, th, fmt, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
            if (!handle) handle = ntr::mtl::register_texture(t);
            else ntr::mtl::replace_texture(handle, t);
        };
        set2D(copy_tex_, w, h, MTLPixelFormatBGRA8Unorm);
        set2D(glow_tex_, (w + 1) / 2, (h + 1) / 2, MTLPixelFormatRG8Unorm);
        set2D(ao_tex_[0], (w + 1) / 2, (h + 1) / 2, MTLPixelFormatR8Unorm);
        set2D(ao_tex_[1], (w + 1) / 2, (h + 1) / 2, MTLPixelFormatR8Unorm);
        for (int i = 0; i < 3; i++)
            set2D(bloom_tex_[i], std::max(1, w >> (i + 1)), std::max(1, h >> (i + 1)), MTLPixelFormatRGBA8Unorm);
        w_ = w; h_ = h;
    }
    return true;
}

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
                r += float(c & 31) / 31 * k; g += float((c >> 5) & 31) / 31 * k; b += float((c >> 10) & 31) / 31 * k;
            };
            if (format == 5) {
                const int tx = x * w / 16, ty = y * h / 16;
                const uint32_t block = base + uint32_t((ty & ~3) * (w / 4) + (tx & ~3));
                const uint32_t v = (gpu.ReadVRAMFlat_Texture<melonDS::u8>(block + uint32_t(ty & 3)) >> (tx % 4 * 2)) & 3;
                const uint32_t info = gpu.ReadVRAMFlat_Texture<melonDS::u16>(0x20000 + ((block & 0x1FFFC) >> 1) + (block >= 0x40000 ? 0x10000 : 0));
                const uint32_t colors = texpal * 16 + ((info & 0x3FFF) << 2), mode = info >> 14;
                if (v == 3 && mode < 2) a = 0;
                else if (v < 2 || !(mode & 1)) mix_in(colors + v * 2, 1);
                else {
                    const float first = mode == 1 ? 0.5f : v == 2 ? 0.625f : 0.375f;
                    mix_in(colors, first); mix_in(colors + 2, 1 - first);
                }
            } else {
                switch (format) {
                case 1: index = byte & 31; a = float(byte >> 5) / 7; break;
                case 6: index = byte & 7; a = float(byte >> 3) / 31; break;
                case 2: index = (gpu.ReadVRAMFlat_Texture<melonDS::u8>(base + at / 4) >> (at % 4 * 2)) & 3; break;
                case 3: index = (gpu.ReadVRAMFlat_Texture<melonDS::u8>(base + at / 2) >> (at % 2 * 4)) & 15; break;
                case 4: index = byte; break;
                default: return l;
                }
                if (format >= 2 && format <= 4 && index == 0 && (texparam & (1u << 29))) a = 0;
                mix_in(pal + index * 2, 1);
            }
            sum[0] += r * a; sum[1] += g * a; sum[2] += b * a;
            if (remaster::fire_coloured(r, g, b)) vivid += a;
            if (remaster::magic_coloured(r, g, b)) magic += a;
            solid += a; n += 1;
            if (a > 0.05f && a < 0.95f) soft += 1;
        }
    l.look = solid > 0 ? remaster::TextureLook{sum[0] / solid, sum[1] / solid, sum[2] / solid, soft / n, vivid / solid, magic / solid}
                       : remaster::TextureLook{};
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
    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    id<MTLTexture> gt = ntr::mtl::lookup_texture(glow_tex_);
    id<MTLTexture> dt = ntr::mtl::lookup_texture(depth);
    if (!cb || !gt || !dt) return;
    LightMtlState& s = light_mtl();
    const ntr::mtl::TransientSlice vbo = upload_verts(glow_vertices_);

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = gt;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    [enc setViewport:(MTLViewport){0, 0, double((w + 1) / 2), double((h + 1) / 2), 0, 1}];
    [enc setRenderPipelineState:s.psoGlow];
    [enc setVertexBuffer:vbo.buffer offset:vbo.offset atIndex:0];
    [enc setFragmentTexture:dt atIndex:1];
    for (const Glow& g : glows_) {
        unsigned tex = 0;
        uint32_t layer = 0;
        const uint32_t t = g.texparam;
        const bool has = g.texture && melonDS::FfccLightTexture &&
                         melonDS::FfccLightTexture(melonDS::FfccLightRenderer, t, uint32_t(g.texture >> 32), &tex, &layer);
        if (g.texture && !has) continue;
        GlowParams gp{};
        std::memcpy(gp.uViewport, viewport, sizeof(gp.uViewport));
        std::memcpy(gp.uColor, g.color, sizeof(gp.uColor));
        gp.uWrap[0] = int(t >> 16 & 1); gp.uWrap[1] = int(t >> 17 & 1);
        gp.uWrap[2] = int(t >> 18 & 1); gp.uWrap[3] = int(t >> 19 & 1);
        gp.uLayer = has ? int(layer) : -1;
        gp.uSolid = g.kind;
        [enc setVertexBytes:&gp length:sizeof(gp) atIndex:1];
        [enc setFragmentBytes:&gp length:sizeof(gp) atIndex:1];
        id<MTLTexture> tx = has ? ntr::mtl::lookup_texture(tex) : s.dummyArray;
        [enc setFragmentTexture:tx ? tx : s.dummyArray atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:g.first vertexCount:g.count];
    }
    [enc endEncoding];
}

void GlLighting::draw_ao(unsigned depth, const Unproject& u, const float viewport[4], float near_w, int w, int h) {
    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    id<MTLTexture> dt = ntr::mtl::lookup_texture(depth);
    id<MTLTexture> ao0 = ntr::mtl::lookup_texture(ao_tex_[0]);
    id<MTLTexture> ao1 = ntr::mtl::lookup_texture(ao_tex_[1]);
    if (!cb || !dt || !ao0 || !ao1) return;
    LightMtlState& s = light_mtl();
    const int hw = (w + 1) / 2, hh = (h + 1) / 2;

    AoParams ap{};
    ap.uWorldX[0] = u.x.x; ap.uWorldX[1] = u.x.y; ap.uWorldX[2] = u.x.z;
    ap.uWorldY[0] = u.y.x; ap.uWorldY[1] = u.y.y; ap.uWorldY[2] = u.y.z;
    ap.uWorldDepth[0] = u.depth.x; ap.uWorldDepth[1] = u.depth.y; ap.uWorldDepth[2] = u.depth.z;
    ap.uWorldOrigin[0] = u.origin.x; ap.uWorldOrigin[1] = u.origin.y; ap.uWorldOrigin[2] = u.origin.z;
    std::memcpy(ap.uViewport, viewport, sizeof(ap.uViewport));
    ap.uWorldScale[0] = std::sqrt(remaster::dot(u.x, u.x)) * (2.0f / std::max(viewport[2], 1e-4f));
    ap.uWorldScale[1] = std::sqrt(remaster::dot(u.y, u.y)) * (2.0f / std::max(viewport[3], 1e-4f));
    ap.uNear = near_w;

    {
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = ao0;
        rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc setViewport:(MTLViewport){0, 0, double(hw), double(hh), 0, 1}];
        [enc setRenderPipelineState:s.psoAo];
        [enc setFragmentBytes:&ap length:sizeof(ap) atIndex:0];
        [enc setFragmentTexture:dt atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }
    auto blurPass = [&](id<MTLTexture> src, id<MTLTexture> dst, float dx, float dy) {
        BlurParams bp{{dx, dy}, {0, 0}};
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = dst;
        rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc setViewport:(MTLViewport){0, 0, double(hw), double(hh), 0, 1}];
        [enc setRenderPipelineState:s.psoAoBlur];
        [enc setFragmentBytes:&bp length:sizeof(bp) atIndex:0];
        [enc setFragmentTexture:src atIndex:0];
        [enc setFragmentTexture:dt atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    };
    blurPass(ao0, ao1, 1.0f / float(hw), 0.0f);
    blurPass(ao1, ao0, 0.0f, 1.0f / float(hh));
}

void GlLighting::draw_bloom(unsigned color, unsigned depth, int w, int h) {
    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    id<MTLTexture> ct = ntr::mtl::lookup_texture(color);
    id<MTLTexture> dt = ntr::mtl::lookup_texture(depth);
    id<MTLTexture> gt = ntr::mtl::lookup_texture(glow_tex_);
    id<MTLTexture> b0 = ntr::mtl::lookup_texture(bloom_tex_[0]);
    id<MTLTexture> b1 = ntr::mtl::lookup_texture(bloom_tex_[1]);
    id<MTLTexture> b2 = ntr::mtl::lookup_texture(bloom_tex_[2]);
    if (!cb || !ct || !dt || !gt || !b0 || !b1 || !b2) return;
    LightMtlState& s = light_mtl();
    const int w0 = std::max(1, w >> 1), h0 = std::max(1, h >> 1);
    const int w1 = std::max(1, w >> 2), h1 = std::max(1, h >> 2);
    const int w2 = std::max(1, w >> 3), h2 = std::max(1, h >> 3);
    const int hasG = int(glows_.size());

    {
        BloomParams bp{{1.0f / float(w), 1.0f / float(h)}, 0.0f, hasG};
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = b0;
        rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc setViewport:(MTLViewport){0, 0, double(w0), double(h0), 0, 1}];
        [enc setRenderPipelineState:s.psoBloomExtract];
        [enc setFragmentBytes:&bp length:sizeof(bp) atIndex:0];
        [enc setFragmentTexture:ct atIndex:0];
        [enc setFragmentTexture:gt atIndex:1];
        [enc setFragmentTexture:dt atIndex:2];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }
    auto mipPass = [&](id<MTLRenderPipelineState> pso, id<MTLTexture> src, id<MTLTexture> dst,
                       int sw, int sh, int dw, int dh, MTLLoadAction load, float blendA) {
        BloomParams bp{{1.0f / float(sw), 1.0f / float(sh)}, 0.0f, hasG};
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = dst;
        rp.colorAttachments[0].loadAction = load;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc setViewport:(MTLViewport){0, 0, double(dw), double(dh), 0, 1}];
        [enc setRenderPipelineState:pso];
        if (blendA > 0.0f) [enc setBlendColorRed:0 green:0 blue:0 alpha:blendA];
        [enc setFragmentBytes:&bp length:sizeof(bp) atIndex:0];
        [enc setFragmentTexture:src atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    };
    mipPass(s.psoBloomDown, b0, b1, w0, h0, w1, h1, MTLLoadActionDontCare, 0.0f);
    mipPass(s.psoBloomDown, b1, b2, w1, h1, w2, h2, MTLLoadActionDontCare, 0.0f);
    mipPass(s.psoBloomUp, b2, b1, w2, h2, w1, h1, MTLLoadActionLoad, 0.50f);
    mipPass(s.psoBloomUp, b1, b0, w1, h1, w0, h0, MTLLoadActionLoad, 0.67f);

    {
        BloomParams bp{{1.0f / float(w), 1.0f / float(h)}, glow_mode_ == 2 ? 0.65f : 0.35f, hasG};
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = ct;
        rp.colorAttachments[0].loadAction = MTLLoadActionLoad;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc setViewport:(MTLViewport){0, 0, double(w), double(h), 0, 1}];
        [enc setRenderPipelineState:s.psoBloomAdd];
        [enc setFragmentBytes:&bp length:sizeof(bp) atIndex:0];
        [enc setFragmentTexture:b0 atIndex:0];
        [enc setFragmentTexture:gt atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }
}

void GlLighting::build(melonDS::GPU& gpu, const melonDS::FfccLightScene& s, const Unproject& u, float floor_y,
                       LightVec3 to_sun, bool indoors, bool need_shadows) {
    vertices_.clear(); batches_.clear(); spots_.clear(); glow_vertices_.clear(); glows_.clear();
    struct Item { uint64_t key; const melonDS::FfccLightPoly* p; };
    static thread_local std::vector<Item> items;
    items.clear();
    const LightVec3 travel = to_sun * -1.0f;
    const bool mirrored = u.mirrored();
    for (const melonDS::FfccLightPoly& p : s.polys) {
        const int format = texture_format(p.texparam), alpha = int((p.attr >> 16) & 31);
        if (((p.attr >> 4) & 3) == 3) continue;
        const bool soft = format == 1 || format == 6;
        if (soft || alpha < 31) {
            if (alpha == 0) continue;
            if (format == 0) { put_glow(p, 0); continue; }
            remaster::TextureLook seen = look_of(gpu, p.texparam, p.texpal).look;
            if (alpha < 31) seen.soft = 1;
            seen.r *= float(p.color[0]) / 31; seen.g *= float(p.color[1]) / 31; seen.b *= float(p.color[2]) / 31;
            LightVec3 c[4], mid;
            for (int i = 0; i < p.n; i++) c[i] = to_world(u, p.pos[i]), mid = mid + c[i] * (1.0f / float(p.n));
            if (remaster::is_blob_shadow(c, p.n, seen)) { put_glow(p, 2); continue; }
            if (remaster::is_flat_ground_decal(c, p.n, format, alpha)) continue;
            put_glow(p, 0);
            const float glow = remaster::glow_of(seen) * float(alpha) / 31;
            if (glow <= 0) continue;
            float side = 0;
            for (int i = 0; i < p.n; i++) {
                const LightVec3 e = c[(i + 1) % p.n] - c[i];
                side = std::max(side, std::sqrt(remaster::dot(e, e)));
            }
            if (side >= 0.15f && side <= 4.0f) spots_.push_back({mid, side, glow, {seen.r, seen.g, seen.b}});
            continue;
        }
        const bool lit = (p.attr & 15) != 0;
        if (format != 0) {
            Look& l = look_of(gpu, p.texparam, p.texpal);
            const float er = l.look.r * float(p.color[0]) / 31, eg = l.look.g * float(p.color[1]) / 31,
                        eb = l.look.b * float(p.color[2]) / 31;
            if (remaster::is_bright_window(er, eg, eb, lit, indoors)) put_glow(p, 1);
            else if (l.look.vivid > 0.2f || l.look.magic > 0.2f) {
                const LightVec3 at = to_world(u, p.pos[0]), off = at - l.at;
                if (remaster::dot(off, off) < 1e-3f) {
                    if (l.on[0] != p.tex[0][0] || l.on[1] != p.tex[0][1]) l.moves = 120;
                } else if (l.sample != pictures_) l.at = at;
                if (remaster::dot(off, off) < 1e-3f || l.sample != pictures_) l.on[0] = p.tex[0][0], l.on[1] = p.tex[0][1];
                if (l.sample != pictures_ && l.moves > 0) l.moves--;
                l.sample = pictures_;
                if (remaster::burns(l.look, lit, l.moves > 0)) put_glow(p, 1);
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
        put(0); put(1); put(2);
        if (p.n == 4) { put(0); put(2); put(3); }
        batches_.back().count = int(vertices_.size() / 5) - batches_.back().first;
    }
}

void GlLighting::frame() { scenes_.frame(); g_frame++; }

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
    if (!remaster::make_unproject(camera, projection, 256.0f / float(256 + 2 * s.squeeze), u)) return;

    float nearest = 1e9f, sum = 0, floor_y = 1e9f;
    int n = 0;
    for (const melonDS::FfccLightPoly& p : s.polys) {
        if (((p.attr >> 16) & 31) != 31) continue;
        for (int i = 0; i < p.n; i++) {
            const int32_t cw = p.pos[i][2];
            if (cw <= 256 || std::abs(p.pos[i][0]) > cw || std::abs(p.pos[i][1]) > cw) continue;
            const float w_world = float(cw) / 4096;
            nearest = std::min(nearest, w_world); sum += std::min(w_world, 60.0f); n++;
            if (w_world < 60.0f) floor_y = std::min(floor_y, to_world(u, p.pos[i]).y);
        }
    }
    if (!n || !ensure(w, h)) return;
    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    if (!cb) return;

    pictures_++;
    const bool want_indoors = indoors_.load(std::memory_order_relaxed);
    std::vector<remaster::PointLight> lights;
    float indoors = want_indoors ? 1.0f : 0.0f;
    const remaster::SunStyle pre_style = remaster::sun_style(indoors);
    build(gpu, s, u, floor_y, pre_style.to_sun, want_indoors, on_);
    const float mean = on_ ? scenes_.update(sum / float(n), u, spots_, lights, want_indoors, &indoors) : (sum / float(n));
    const remaster::SunStyle style = remaster::sun_style(indoors);
    const LightVec3 focus = u(0, 0, mean);
    float extent = 8;
    while (extent < mean * 1.1f && extent < 60) extent *= 1.5f;
    const remaster::ShadowView sun = remaster::snapped_shadow_view(focus, style.to_sun, extent, extent * 2, kShadowSize);

    LightMtlState& ms = light_mtl();
    if (on_) {
        id<MTLTexture> stex = ntr::mtl::lookup_texture(shadow_tex_);
        const ntr::mtl::TransientSlice vbo = upload_verts(vertices_);
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.depthAttachment.texture = stex;
        rp.depthAttachment.loadAction = MTLLoadActionClear;
        rp.depthAttachment.clearDepth = 1.0;
        rp.depthAttachment.storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc setViewport:(MTLViewport){0, 0, double(kShadowSize), double(kShadowSize), 0, 1}];
        [enc setRenderPipelineState:ms.psoShadow];
        [enc setDepthStencilState:ms.dssShadow];
        [enc setDepthBias:2.0f slopeScale:1.5f clamp:0.0f];
        [enc setVertexBuffer:vbo.buffer offset:vbo.offset atIndex:0];
        for (const Batch& b : batches_) {
            unsigned tex = 0; uint32_t layer = 0;
            const uint32_t t = b.texparam;
            const bool holes = b.texture && melonDS::FfccLightTexture &&
                               melonDS::FfccLightTexture(melonDS::FfccLightRenderer, t, uint32_t(b.texture >> 32), &tex, &layer);
            ShadowParams sp{};
            std::memcpy(sp.uSun, sun.m, sizeof(sp.uSun));
            sp.uWrap[0] = int(t >> 16 & 1); sp.uWrap[1] = int(t >> 17 & 1);
            sp.uWrap[2] = int(t >> 18 & 1); sp.uWrap[3] = int(t >> 19 & 1);
            sp.uLayer = holes ? int(layer) : -1;
            [enc setVertexBytes:&sp length:sizeof(sp) atIndex:1];
            [enc setFragmentBytes:&sp length:sizeof(sp) atIndex:1];
            id<MTLTexture> tx = holes ? ntr::mtl::lookup_texture(tex) : ms.dummyArray;
            [enc setFragmentTexture:tx ? tx : ms.dummyArray atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:b.first vertexCount:b.count];
        }
        [enc endEncoding];
    }

    const float full = 192.0f * float(w) / float(h);
    const float viewport[4] = {float(s.viewport[0]) / full, float(s.viewport[3]) / 192,
                               float(s.viewport[4]) / full, float(s.viewport[5]) / 192};
    if (!glows_.empty()) draw_glows(depth, viewport, w, h);
    if (ao_mode_ > 0) draw_ao(depth, u, viewport, nearest * 0.8f, w, h);

    if (on_ || ao_mode_ > 0) {
        id<MTLTexture> colorTex = ntr::mtl::lookup_texture(color);
        id<MTLTexture> copyTex = ntr::mtl::lookup_texture(copy_tex_);
        id<MTLTexture> depthTex = ntr::mtl::lookup_texture(depth);
        id<MTLTexture> shadowTex = ntr::mtl::lookup_texture(shadow_tex_);
        id<MTLTexture> glowTex = ntr::mtl::lookup_texture(glow_tex_);
        id<MTLTexture> attrTex = melonDS::FfccLightAttrTex ? ntr::mtl::lookup_texture(melonDS::FfccLightAttrTex) : ms.dummy2D;
        id<MTLTexture> aoTex = ntr::mtl::lookup_texture(ao_tex_[0]);

        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        [blit copyFromTexture:colorTex sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(w, h, 1)
                    toTexture:copyTex destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [blit endEncoding];

        LightParams lp{};
        lp.uWorldX[0] = u.x.x; lp.uWorldX[1] = u.x.y; lp.uWorldX[2] = u.x.z;
        lp.uWorldY[0] = u.y.x; lp.uWorldY[1] = u.y.y; lp.uWorldY[2] = u.y.z;
        lp.uWorldDepth[0] = u.depth.x; lp.uWorldDepth[1] = u.depth.y; lp.uWorldDepth[2] = u.depth.z;
        lp.uWorldOrigin[0] = u.origin.x; lp.uWorldOrigin[1] = u.origin.y; lp.uWorldOrigin[2] = u.origin.z;
        std::memcpy(lp.uViewport, viewport, sizeof(lp.uViewport));
        std::memcpy(lp.uSun, sun.m, sizeof(lp.uSun));
        lp.uToSun[0] = style.to_sun.x; lp.uToSun[1] = style.to_sun.y; lp.uToSun[2] = style.to_sun.z;
        lp.uShadowInfo[0] = sun.texel; lp.uShadowInfo[1] = 1.0f / kShadowSize;
        lp.uShadowInfo[2] = style.softness; lp.uShadowInfo[3] = style.strength;
        lp.uKeepBlob = indoors;
        lp.uLights = int(std::min<size_t>(lights.size(), 8));
        for (int i = 0; i < lp.uLights; i++) {
            const auto& l = lights[size_t(i)];
            lp.uLightAt[i][0] = l.at.x; lp.uLightAt[i][1] = l.at.y; lp.uLightAt[i][2] = l.at.z; lp.uLightAt[i][3] = l.radius;
            lp.uLightColor[i][0] = l.color.x; lp.uLightColor[i][1] = l.color.y; lp.uLightColor[i][2] = l.color.z; lp.uLightColor[i][3] = l.strength;
        }
        const bool fog_on = (g.RenderDispCnt & (1u << 7)) != 0;
        const uint32_t fc = g.RenderFogColor;
        lp.uFogColor[0] = float(fc & 31u) / 31.0f;
        lp.uFogColor[1] = float((fc >> 5) & 31u) / 31.0f;
        lp.uFogColor[2] = float((fc >> 10) & 31u) / 31.0f;
        lp.uFogColor[3] = fog_on ? 1.0f : 0.0f;
        lp.uFogMeta[0] = float(g.RenderFogOffset);
        lp.uFogMeta[1] = std::ldexp(1.0f, int(g.RenderFogShift) - 19);
        lp.uFogMeta[2] = nearest * 0.8f;
        lp.uFogMeta[3] = ao_mode_ == 2 ? 0.95f : (ao_mode_ == 1 ? 0.50f : 0.0f);
        for (int i = 0; i < 34; i++)
            lp.uFogTable[i >> 2][i & 3] = g.RenderFogDensityTable[i] >= 127 ? 1.0f : float(g.RenderFogDensityTable[i]) / 128.0f;
        lp.uFlags[0] = float(glows_.size());
        lp.uFlags[1] = melonDS::FfccLightAttrTex ? 1.0f : 0.0f;
        lp.uFlags[2] = on_ ? 1.0f : 0.0f;
        lp.uFlags[3] = float(debug_view());

        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = colorTex;
        rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        [enc setViewport:(MTLViewport){0, 0, double(w), double(h), 0, 1}];
        [enc setRenderPipelineState:ms.psoLight];
        [enc setFragmentBytes:&lp length:sizeof(lp) atIndex:0];
        [enc setFragmentTexture:copyTex atIndex:0];
        [enc setFragmentTexture:depthTex atIndex:1];
        [enc setFragmentTexture:shadowTex atIndex:2];
        [enc setFragmentTexture:glowTex atIndex:3];
        [enc setFragmentTexture:attrTex ? attrTex : ms.dummy2D atIndex:4];
        [enc setFragmentTexture:aoTex atIndex:5];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }
    if (glow_mode_ > 0) draw_bloom(color, depth, w, h);
    (void)logged_;
}

}  // namespace ntr
