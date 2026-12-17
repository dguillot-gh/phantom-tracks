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
    bool touched = false;  // (GL bindings changed)
    for (int k = 0; k < n; k++) {
        const LayerJob& j = jobs_[size_t(k)];
        Read& r = read_[k];
        if (r.job != j) {  // (another job in this place: its earlier picture is not this one's)
            r.pending = r.have = false;
            r.job = j;
        }
        if (r.pending) {
            finish_read(r);
            touched = true;
        }
        Frame::LayerPicture& p = frame.layer[k];
        p.job = j;
        const bool done = melonDS::FfccLayerJobDone[k] && melonDS::FfccLayerJobTex[k];
        p.gl_texture = done ? melonDS::FfccLayerJobTex[k] : 0;
        p.width = done ? melonDS::FfccLayerJobW[k] / scale : 0;
        p.pixels = j.cpu && r.have ? r.pixels.data() : nullptr;
        p.pixels_width = p.pixels ? r.w : 0;
        if (j.cpu && done) {
            start_read(r, p.gl_texture, melonDS::FfccLayerJobW[k], melonDS::FfccLayerJobH[k], scale);
            touched = true;
        }
        melonDS::FfccLayerJobDone[k] = 0;
    }
    frame.layer_count = n;
    if (!touched) return;
    // (the frontend draws next: it binds what it uses, but starts from the window's framebuffer)
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
}

void LayerJobs::start_read(Read& r, unsigned tex, int tw, int th, int scale) {
    const int w = tw / scale;
    if (w <= 0 || th <= 0) return;
    if (!r.fbo_src) {
        glGenFramebuffers(1, &r.fbo_src);
        glGenFramebuffers(1, &r.fbo_dst);
        glGenTextures(1, &r.tex);
        glGenBuffers(1, &r.pbo);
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
        glBindBuffer(GL_PIXEL_PACK_BUFFER, r.pbo);
        glBufferData(GL_PIXEL_PACK_BUFFER, GLsizeiptr(w) * 192 * 4, nullptr, GL_STREAM_READ);
        r.w = w;
        r.pending = r.have = false;
    }
    // Down to 1x (each DS pixel's own colour: nearest), then into the pixel buffer, read on the next frame.
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r.fbo_src);
    glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0, 0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, r.fbo_dst);
    glBlitFramebuffer(0, 0, tw, th, 0, 0, w, 192, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r.fbo_dst);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, r.pbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, 192, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    r.pending = true;
}

void LayerJobs::finish_read(Read& r) {
    r.pending = false;
    const size_t count = size_t(r.w) * 192;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, r.pbo);
    const void* src = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, GLsizeiptr(count * 4), GL_MAP_READ_BIT);
    if (!src) return;
    // Copied whole first: the driver's memory may be uncached, and reading it byte by byte took 9 ms a picture.
    r.pixels.resize(count);
    std::memcpy(r.pixels.data(), src, count * 4);
    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    for (uint32_t& p : r.pixels)  // (RGBA bytes, the DS's first line first: to 0xAARRGGBB)
        p = (p & 0xFF00FF00u) | (p & 0xFFu) << 16 | (p >> 16 & 0xFFu);
    r.have = true;
}

void LayerJobs::drop(Read& r, bool names_valid) {
    if (names_valid && r.fbo_src) {
        glDeleteFramebuffers(1, &r.fbo_src);
        glDeleteFramebuffers(1, &r.fbo_dst);
        glDeleteTextures(1, &r.tex);
        glDeleteBuffers(1, &r.pbo);
    }
    r = Read{};
}

void LayerJobs::reset(bool names_valid) {
    for (Read& r : read_) drop(r, names_valid);
    melonDS::FfccLayerJobsReset(names_valid);
    apply();
}

}  // namespace ntr
