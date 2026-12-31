// After a hitch: the sound queue's reserve, and the module's code read before it is needed.
#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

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

    // A slow spell: a second of frames 23 ms long, 16.7 ms of sound in each, as where a house loads on a Steam Deck;
    // then the game catches up. The sound lasts through it, none is thrown away, and it stays a smooth wave.
    constexpr int kSound = 802;
    std::vector<int16_t> in(kSound * 2), all;
    int dry = 0, stretched = 0, cut = 0;
    queued = 70 * 48 * kBytesPerFrame;
    double phase = 0;
    for (int frame = 0; frame < 260; frame++) {
        const double took = frame >= 20 && frame < 80 ? 0.023 : frame >= 80 && frame < 100 ? 0.009 : kSound / 48000.0;
        for (int i = 0; i < kSound; i++, phase += 2 * 3.14159265358979 * 330 / 48000)
            in[size_t(i) * 2] = in[size_t(i) * 2 + 1] = int16_t(std::lround(9000 * std::sin(phase)));
        dry += queued <= 0;
        assert(!full(queued));
        std::vector<int16_t> out = in;
        const int times = longer(queued, took);
        for (int i = 0; i < times; i++) change(out, true), stretched++;
        if (!times && shorter(queued)) change(out, false), cut++;
        assert(times || shorter(queued) || out == in);
        assert(int(out.size()) <= (kSound + times * kMostLag) * 2 && int(out.size()) >= (kSound - kMostLag) * 2);
        assert(out.front() == in.front() || cut);
        assert(out.back() == in.back());
        all.insert(all.end(), out.begin(), out.end());
        queued += int(out.size() * 2) - int(std::lround(took * 48000)) * kBytesPerFrame;  // (played meanwhile)
        if (frame > 240) assert(queued <= kManyBytes && times == 0);
    }
    assert(dry == 0 && stretched > 10 && cut > 0);
    for (size_t i = 2; i < all.size(); i += 2) assert(std::abs(all[i] - all[i - 2]) < 9000 * 0.0432 * 1.6);
    // Sound that keeps up is left as it is; a queue a hitch left dry has its reserve instead.
    assert(longer(0, 0.0167) == 0 && longer(0, 0.2) == 0 && longer(0, 0.025) == 1);
    assert(longer(kReserveBytes, 0.0167) == 0 && longer(kManyBytes, 0.05) == 0);
    assert(!shorter(kManyBytes) && longer(kReserveBytes, 0.05) == 3);
    in.resize(200);  // (too little to change)
    change(in, true), change(in, false);
    assert(in.size() == 200);
#ifndef __APPLE__
    // This program is a module as well: its code is found and read, not its variables.
    assert(ntr::read_module_now(reinterpret_cast<const void*>(&main)) > 4096);
#endif
    std::puts("hitch guard: ok");
}
