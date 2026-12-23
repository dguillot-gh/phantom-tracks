#include "layer_jobs.hpp"

#include <algorithm>
#include <cstring>

#include "OpenGLSupport.h"
#include "gx_hook.hpp"

#include <cstring>

namespace ntr {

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
        // (another job in this place, or none: its earlier pictures are not this one's)
        for (Read::Buffer& b : r.buffer) b.pending = false;
        r.have = false;
        if (k < n) r.job = jobs_[size_t(k)];
    }
    // The newest reads the GPU is done with; none, and the pictures stay the ones of the last frame.
    const int ready = ring_.take([this](int s) { return read_done(s); }, [this](int s) { free_read(s); });
    const int into = ring_.free_slot();
    bool touched = false, started = false;  // (GL bindings changed; a read started)
    for (int k = 0; k < n; k++) {
        const LayerJob& j = jobs_[size_t(k)];
        Read& r = read_[k];
        bool fresh = false;
        if (ready >= 0 && r.buffer[ready].pending) {
            finish_read(r, ready);
            r.from = slot_[ready].from;
            touched = fresh = true;
        }
        for (int s = 0; s < ReadRing::kSlots; s++)
            if (!ring_.busy(s)) r.buffer[s].pending = false;  // (older than the one taken)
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
            touched = true;
        }
        melonDS::FfccLayerJobDone[k] = 0;
    }
    frame.layer_count = n;
    if (started) {
        Slot& s = slot_[into];
        s.fence = glFenceSync ? glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0) : nullptr;
        s.from.wide_layer = frame.wide_layer;
        s.from.hud_moves = std::clamp(frame.hud_moves, 0, 32);
        std::copy_n(frame.hud_move, s.from.hud_moves, s.from.hud_move);
        ring_.start(into);
    }
    if (!touched) return;
    // (the frontend draws next: it binds what it uses, but starts from the window's framebuffer)
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
}

bool LayerJobs::read_done(int slot) const {
    const GLsync fence = static_cast<GLsync>(slot_[slot].fence);
    if (!fence) return true;  // (none could be made: the buffer is mapped as it is, and the driver waits if it must)
    // (asked, not waited for: 0 ns. A failed wait counts as done, so a lost fence cannot hold its buffer for ever.)
    return glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0) != GL_TIMEOUT_EXPIRED;
}

void LayerJobs::free_read(int slot) {
    if (slot_[slot].fence) glDeleteSync(static_cast<GLsync>(slot_[slot].fence));
    slot_[slot].fence = nullptr;
}

bool LayerJobs::start_read(Read& r, int slot, unsigned tex, int tw, int th, int scale) {
    const int w = tw / scale;
    if (w <= 0 || th <= 0) return false;
    if (!r.fbo_src) {
        glGenFramebuffers(1, &r.fbo_src);
        glGenFramebuffers(1, &r.fbo_dst);
        glGenTextures(1, &r.tex);
        r.w = 0;
    }
    if (r.w != w) {
        glBindTexture(GL_TEXTURE_2D, r.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, 192, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, r.fbo_dst);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, r.tex, 0);
        r.w = w;
        for (Read::Buffer& o : r.buffer) o.pending = false;
        r.have = false;
    }
    Read::Buffer& b = r.buffer[slot];
    if (!b.pbo) glGenBuffers(1, &b.pbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, b.pbo);
    if (b.size_w != w) {
        glBufferData(GL_PIXEL_PACK_BUFFER, GLsizeiptr(w) * 192 * 4, nullptr, GL_STREAM_READ);
        b.size_w = w;
    }
    // Down to 1x (each DS pixel's own colour: nearest), then into the pixel buffer, read on a later frame.
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r.fbo_src);
    glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0, 0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, r.fbo_dst);
    glBlitFramebuffer(0, 0, tw, th, 0, 0, w, 192, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r.fbo_dst);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, 192, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    b.w = w;
    b.pending = true;
    return true;
}

void LayerJobs::finish_read(Read& r, int slot) {
    Read::Buffer& b = r.buffer[slot];
    b.pending = false;
    const size_t count = size_t(b.w) * 192;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, b.pbo);
    const void* src = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, GLsizeiptr(count * 4), GL_MAP_READ_BIT);
    if (!src) return;
    // Copied whole first: the driver's memory may be uncached, and reading it byte by byte took 9 ms a picture.
    r.pixels.resize(count);
    std::memcpy(r.pixels.data(), src, count * 4);
    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    for (uint32_t& p : r.pixels)  // (RGBA bytes, the DS's first line first: to 0xAARRGGBB)
        p = (p & 0xFF00FF00u) | (p & 0xFFu) << 16 | (p >> 16 & 0xFFu);
    r.pixels_w = b.w;
    r.have = true;
}

void LayerJobs::drop(Read& r, bool names_valid) {
    if (names_valid && r.fbo_src) {
        glDeleteFramebuffers(1, &r.fbo_src);
        glDeleteFramebuffers(1, &r.fbo_dst);
        glDeleteTextures(1, &r.tex);
        for (Read::Buffer& b : r.buffer)
            if (b.pbo) glDeleteBuffers(1, &b.pbo);
    }
    r = Read{};
}

void LayerJobs::reset(bool names_valid) {
    for (Read& r : read_) drop(r, names_valid);
    for (int s = 0; s < ReadRing::kSlots; s++) {
        if (names_valid) free_read(s);
        slot_[s] = Slot{};
    }
    ring_.clear();
    melonDS::FfccLayerJobsReset(names_valid);
    apply();
}

}  // namespace ntr
