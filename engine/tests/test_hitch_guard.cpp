// After a hitch: the sound queue's reserve, and the module's code read before it is needed.
#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <cstdio>

#include "read_ahead.hpp"
#include "sound_queue.hpp"

int main() {
    using namespace ntr::sound_queue;
    // A device takes sound at the pace the game makes it. A dry queue gets its reserve once, then never runs dry again.
    constexpr int kFrame = 800 * kBytesPerFrame;
    int queued = 0, reserves = 0;
    for (int frame = 0; frame < 600; frame++) {
        if (frame == 300) queued = 0;  // (a hitch)
        assert(!full(queued));
        if (reserve(queued)) reserves++, queued += reserve(queued);
        queued += kFrame;
        const int late = frame % 7 == 0 ? kFrame / 2 : 0;  // (the device now and then asks early)
        assert(queued >= kFrame + late);
        queued -= kFrame;
    }
    assert(reserves == 2);
    assert(reserve(4) == 0 && reserve(kMostBytes) == 0);
    assert(kReserveBytes % kBytesPerFrame == 0 && !full(kReserveBytes + kFrame) && full(kMostBytes + 4));
#ifndef __APPLE__
    // This program is a module as well: its code is found and read, not its variables.
    assert(ntr::read_module_now(reinterpret_cast<const void*>(&main)) > 4096);
#endif
    std::puts("hitch guard: ok");
}
