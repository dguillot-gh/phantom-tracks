// Native Apple Metal implementation of LayerJobs (async readback ring with zero CPU stalls).
#import <Metal/Metal.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>

#include "MetalContext.h"
#include "mtl_layer_jobs_shaders.hpp"
#include "gx_hook.hpp"
#include "layer_jobs.hpp"

namespace ntr {
namespace {

constexpr int read_width(int w) { return (w + 63) & ~63; }


struct MtlJobState {
    id<MTLRenderPipelineState> pso = nil;
    id<MTLBuffer> buffers[kMaxLayerJobs][ReadRing::kSlots] = {};
    bool init = false;
};

MtlJobState& mtl_jobs() {
    static MtlJobState s;
    return s;
}

bool ensure_pso() {
    MtlJobState& s = mtl_jobs();
    if (s.init) return s.pso != nil;
    s.init = true;
    std::string err;
    id<MTLLibrary> lib = ntr::mtl::compile_library(mtl_shaders::kDownscaleMSL, "layer_jobs", err);
    if (!lib) return false;
    MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
    d.vertexFunction = [lib newFunctionWithName:@"down_vs"];
    d.fragmentFunction = [lib newFunctionWithName:@"down_fs"];
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    NSError* nsErr = nil;
    s.pso = [ntr::mtl::device() newRenderPipelineStateWithDescriptor:d error:&nsErr];
    return s.pso != nil;
}

struct FenceHolder {
    std::shared_ptr<std::atomic<bool>> done;
};

}  // namespace

void LayerJobs::set(const LayerJob* jobs, int count, bool gl) {
    count = std::clamp(count, 0, kMaxLayerJobs);
    jobs_.assign(jobs, jobs + count);
    gl_ = gl;
    apply();
}

void LayerJobs::apply() {
    const int n = gl_ ? int(jobs_.size()) : 0;
    for (int k = 0; k < n; k++) {
        const LayerJob& j = jobs_[size_t(k)];
        melonDS::FfccLayerJobEngine[k] = j.engine ? 1 : 0;
        melonDS::FfccLayerJobMask[k] = (j.layers & 0x1F) | (j.backdrop ? 0x20 : 0) | (j.no_bitmap ? 0x40 : 0);
        melonDS::FfccLayerJobDone[k] = 0;
    }
    melonDS::FfccLayerJobCount = n;
}

void LayerJobs::finish_frame(Frame& frame, bool gl, int scale) {
    if (gl != gl_) {
        gl_ = gl;
        apply();
    }
    frame.layer_count = 0;
    if (!gl_) return;
    scale = std::max(1, scale);
    const int n = int(jobs_.size());
    for (int k = 0; k < kMaxLayerJobs; k++) {
        Read& r = read_[k];
        if (k < n && r.job == jobs_[size_t(k)]) continue;
        for (Read::Buffer& b : r.buffer) b.pending = false;
        r.have = false;
        if (k < n) r.job = jobs_[size_t(k)];
    }

    const int ready = ring_.take([this](int s) { return read_done(s); }, [this](int s) { free_read(s); });
    const int into = ring_.free_slot();
    bool started = false;

    for (int k = 0; k < n; k++) {
        const LayerJob& j = jobs_[size_t(k)];
        Read& r = read_[k];
        bool fresh = false;
        if (ready >= 0 && r.buffer[ready].pending) {
            finish_read(r, ready);
            r.from = slot_[ready].from;
            fresh = true;
        }
        for (int s = 0; s < ReadRing::kSlots; s++)
            if (!ring_.busy(s)) r.buffer[s].pending = false;

        Frame::LayerPicture& p = frame.layer[k];
        p.job = j;
        const bool done = melonDS::FfccLayerJobDone[k] && melonDS::FfccLayerJobTex[k];
        p.gl_texture = done ? melonDS::FfccLayerJobTex[k] : 0;
        p.width = done ? melonDS::FfccLayerJobW[k] / scale : 0;
        p.pixels = j.cpu && r.have ? r.pixels.data() : nullptr;
        p.pixels_width = p.pixels ? r.pixels_w : 0;
        p.pixels_new = p.pixels && fresh;
        p.from = p.pixels ? &r.from : nullptr;

        if (j.cpu && done && into >= 0) {
            started |= start_read(r, into, p.gl_texture, melonDS::FfccLayerJobW[k], melonDS::FfccLayerJobH[k], scale);
        }
        melonDS::FfccLayerJobDone[k] = 0;
    }
    frame.layer_count = n;
    if (started) {
        auto flag = std::make_shared<std::atomic<bool>>(false);
        id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
        if (cb) {
            [cb addCompletedHandler:^(id<MTLCommandBuffer>) {
                flag->store(true, std::memory_order_release);
            }];
            ntr::mtl::commit();
        } else {
            flag->store(true, std::memory_order_release);
        }
        Slot& s = slot_[into];
        s.fence = new FenceHolder{flag};
        s.from.wide_layer = frame.wide_layer;
        s.from.hud_moves = std::clamp(frame.hud_moves, 0, 32);
        std::copy_n(frame.hud_move, s.from.hud_moves, s.from.hud_move);
        ring_.start(into);
    }
}

bool LayerJobs::read_done(int slot) const {
    auto* f = static_cast<FenceHolder*>(slot_[slot].fence);
    return !f || f->done->load(std::memory_order_acquire);
}

void LayerJobs::free_read(int slot) {
    delete static_cast<FenceHolder*>(slot_[slot].fence);
    slot_[slot].fence = nullptr;
}

bool LayerJobs::start_read(Read& r, int slot, unsigned tex, int tw, int th, int scale) {
    const int w = tw / scale;
    if (w <= 0 || th <= 0) return false;
    id<MTLTexture> src = ntr::mtl::lookup_texture(tex);
    if (!src || !ensure_pso()) return false;

    const int jobIdx = int(&r - &read_[0]);
    if (r.w != w || !r.tex) {
        id<MTLTexture> dst = ntr::mtl::make_texture_2d(
            read_width(w), 192, MTLPixelFormatBGRA8Unorm,
            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
        if (!r.tex) r.tex = ntr::mtl::register_texture(dst);
        else ntr::mtl::replace_texture(r.tex, dst);
        r.w = w;
        for (Read::Buffer& o : r.buffer) o.pending = false;
        r.have = false;
    }

    Read::Buffer& b = r.buffer[slot];
    const size_t bytes = size_t(read_width(w)) * 192 * 4;
    if (b.size_w != w || !mtl_jobs().buffers[jobIdx][slot]) {
        mtl_jobs().buffers[jobIdx][slot] = [ntr::mtl::device() newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        b.size_w = w;
    }

    id<MTLCommandBuffer> cb = ntr::mtl::command_buffer();
    id<MTLTexture> dst = ntr::mtl::lookup_texture(r.tex);
    if (!cb || !dst) return false;

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = dst;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    [enc setViewport:(MTLViewport){0, 0, double(w), 192.0, 0, 1}];
    [enc setRenderPipelineState:mtl_jobs().pso];
    [enc setFragmentTexture:src atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    [enc endEncoding];

    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
    [blit copyFromTexture:dst
              sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(read_width(w), 192, 1)
                 toBuffer:mtl_jobs().buffers[jobIdx][slot]
        destinationOffset:0
   destinationBytesPerRow:read_width(w) * 4
 destinationBytesPerImage:bytes];
    [blit endEncoding];

    b.w = w;
    b.pending = true;
    return true;
}

void LayerJobs::finish_read(Read& r, int slot) {
    Read::Buffer& b = r.buffer[slot];
    b.pending = false;
    const int jobIdx = int(&r - &read_[0]);
    id<MTLBuffer> buf = mtl_jobs().buffers[jobIdx][slot];
    if (!buf) return;

    const size_t across = size_t(read_width(b.w)), count = across * 192;
    r.pixels.resize(count);
    std::memcpy(r.pixels.data(), [buf contents], count * 4);
    if (across != size_t(b.w)) {
        for (size_t y = 1; y < 192; y++)
            std::memmove(&r.pixels[y * b.w], &r.pixels[y * across], size_t(b.w) * 4);
        r.pixels.resize(size_t(b.w) * 192);
    }
    // BGRA8Unorm in little-endian memory is already 0xAARRGGBB — no channel swap needed.
    r.pixels_w = b.w;
    r.have = true;
}

void LayerJobs::drop(Read& r, bool names_valid) {
    const int jobIdx = int(&r - &read_[0]);
    if (names_valid && r.tex) ntr::mtl::release_texture(r.tex);
    for (int s = 0; s < ReadRing::kSlots; s++) mtl_jobs().buffers[jobIdx][s] = nil;
    r = Read{};
}

void LayerJobs::reset(bool names_valid) {
    for (Read& r : read_) drop(r, names_valid);
    for (int s = 0; s < ReadRing::kSlots; s++) {
        free_read(s);
        slot_[s] = Slot{};
    }
    ring_.clear();
    melonDS::FfccLayerJobsReset(names_valid);
    apply();
}

}  // namespace ntr
