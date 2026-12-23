// The buffers pictures are read back through (layer_jobs.cpp), a few so that no frame waits for the GPU: each frame's
// reads go into a free one, and the newest one the GPU is done with is taken when it is ready, one frame later or more.
// Only the bookkeeping, no GL (test_read_ring.cpp).
#pragma once

namespace ntr {

class ReadRing {
public:
    static constexpr int kSlots = 4;

    // A buffer to start this frame's reads in, or -1: all are still on the GPU (it is that far behind; no read then).
    int free_slot() const {
        for (int i = 0; i < kSlots; i++)
            if (!order_[i]) return i;
        return -1;
    }
    void start(int slot) { order_[slot] = ++last_; }

    // The newest buffer that `done(slot)` says the GPU has finished, or -1 if none is. It and the older ones are free
    // again (`release(slot)` for each); the newer ones stay for a later frame. After a take that passed an older one
    // over, the next is the oldest instead: in scenes whose screens swap every frame, a GPU that finishes two frames at
    // a time would otherwise have the same screen passed over every time.
    template <class Done, class Release>
    int take(Done&& done, Release&& release) {
        int best = -1;
        for (int i = oldest_after(0); i >= 0 && done(i); i = oldest_after(order_[i])) {  // (done in order)
            best = i;
            if (passed_) break;
        }
        if (best < 0) return -1;
        const unsigned long long until = order_[best];
        int freed = 0;
        for (int i = 0; i < kSlots; i++)
            if (order_[i] && order_[i] <= until) order_[i] = 0, freed++, release(i);
        passed_ = freed > 1;
        return best;
    }
    bool busy(int slot) const { return order_[slot] != 0; }
    void clear() {
        for (auto& o : order_) o = 0;
        passed_ = false;
    }

private:
    int oldest_after(unsigned long long order) const {
        int found = -1;
        for (int i = 0; i < kSlots; i++)
            if (order_[i] > order && (found < 0 || order_[i] < order_[found])) found = i;
        return found;
    }
    unsigned long long order_[kSlots]{};  // when its reads were started (0: free)
    unsigned long long last_ = 0;
    bool passed_ = false;  // the last take passed an older one over
};

}  // namespace ntr
