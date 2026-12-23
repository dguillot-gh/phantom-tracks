// Layer jobs (ntr::LayerJob): the requests handed to melonDS's 2D compositor (our GPU2D_OpenGL.cpp patch, see
// third_party/CMakeLists.txt) and the pictures it made, put on the Frame; for jobs that ask for their pixels, a copy at
// 1x read back through pixel buffers, taken a frame later, or later still while the GPU is behind: the game never waits
// for it. (It did, until the GPU had finished the frame before. On a phone that lowered its GPU's clock while the
// Adventure menu was open, that wait made most frames late afterwards, and the low load it left kept the clock low.)
#pragma once

#include <cstdint>
#include <vector>

#include "ntr/runtime.hpp"
#include "read_ring.hpp"

namespace ntr {

class LayerJobs {
public:
    LayerJobs() = default;
    LayerJobs(const LayerJobs&) = delete;
    LayerJobs& operator=(const LayerJobs&) = delete;

    // The jobs for the next frames (from Host::on_frame, between frames). `gl`: a GL renderer is in use.
    void set(const LayerJob* jobs, int count, bool gl);
    // The frame is drawn: its pictures onto `frame` (GL renderers), the reads started and finished, ready for the
    // next frame. `scale`: the renderer's.
    void finish_frame(Frame& frame, bool gl, int scale);
    // A new renderer: everything made for the old one deleted (`names_valid`) or forgotten (the context is gone).
    void reset(bool names_valid);

private:
    struct Read {
        LayerJob job;
        unsigned fbo_src = 0, fbo_dst = 0, tex = 0;
        int w = 0;  // DS pixels across
        struct Buffer {
            unsigned pbo = 0;
            int size_w = 0;        // the width it was made for
            int w = 0;             // the width of the picture in it
            bool pending = false;  // a read of `job` is in it
        } buffer[ReadRing::kSlots];
        bool have = false;  // `pixels` holds a picture of `job`
        int pixels_w = 0;
        Frame::LayerFrom from;
        std::vector<uint32_t> pixels;
    };
    void apply();
    bool start_read(Read& r, int slot, unsigned tex, int w, int h, int scale);
    void finish_read(Read& r, int slot);
    bool read_done(int slot) const;
    void free_read(int slot);
    void drop(Read& r, bool names_valid);

    std::vector<LayerJob> jobs_;
    Read read_[kMaxLayerJobs];
    ReadRing ring_;  // one slot a frame, of all its jobs' reads
    struct Slot {
        void* fence = nullptr;  // (GLsync) passed: the GPU has done the reads
        Frame::LayerFrom from;
    } slot_[ReadRing::kSlots];
    bool gl_ = false;
};

}  // namespace ntr
