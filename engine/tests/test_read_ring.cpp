// The buffers of the Single layout's pictures read back from the GPU (runtime/src/read_ring.hpp).
#include <cstdio>
#include <set>

#include "read_ring.hpp"

static int g_failed = 0;
#define CHECK(c) ((c) ? (void)0 : (void)(std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c), g_failed++))

using ntr::ReadRing;

int main() {
    const auto none = [](int) {};
    {  // The usual case: the GPU is done a frame later.
        ReadRing r;
        CHECK(r.take([](int) { return true; }, none) == -1);
        for (int f = 0; f < 10; f++) {
            const int s = r.free_slot();
            CHECK(s >= 0);
            r.start(s);
            CHECK(r.busy(s));
            CHECK(r.take([](int) { return true; }, none) == s);
            CHECK(!r.busy(s));
        }
    }
    {  // Two frames behind: each frame's reads still come, in order, none lost.
        ReadRing r;
        int frame_of[ReadRing::kSlots]{}, last = 0;
        for (int f = 1; f <= 40; f++) {
            const int got = r.take([&](int s) { return frame_of[s] <= f - 2; }, none);
            if (f > 2) CHECK(got >= 0 && frame_of[got] == last + 1);
            if (got >= 0) last = frame_of[got];
            const int s = r.free_slot();
            CHECK(s >= 0);
            frame_of[s] = f;
            r.start(s);
        }
    }
    {  // Far behind: no free buffer, nothing taken; then the newest done one is taken and the older ones are freed.
        ReadRing r;
        int slot[ReadRing::kSlots];
        for (int& s : slot) s = r.free_slot(), r.start(s);
        CHECK(r.free_slot() == -1);
        CHECK(r.take([](int) { return false; }, none) == -1);
        CHECK(r.free_slot() == -1);
        std::set<int> freed;
        CHECK(r.take([&](int s) { return s == slot[0] || s == slot[1] || s == slot[2]; }, [&](int s) { freed.insert(s); }) == slot[2]);
        CHECK((freed == std::set<int>{slot[0], slot[1], slot[2]}));
        CHECK(r.busy(slot[3]) && r.free_slot() >= 0);
        r.clear();
        CHECK(!r.busy(slot[3]));
    }
    {  // Two frames finished at a time, every second frame: odd and even frames (the two screens) both keep coming.
        ReadRing r;
        int frame_of[ReadRing::kSlots]{}, seen[2]{}, last = 0;
        for (int f = 1; f <= 60; f++) {
            const int got = r.take([&](int s) { return frame_of[s] <= (f - 1) / 2 * 2; }, none);
            if (got >= 0) {
                CHECK(frame_of[got] > last && f - frame_of[got] <= 3);  // (forward only, and never far behind)
                last = frame_of[got];
                seen[last & 1]++;
            }
            const int s = r.free_slot();
            CHECK(s >= 0);
            if (s < 0) break;
            frame_of[s] = f;
            r.start(s);
        }
        CHECK(seen[0] >= 10 && seen[1] >= 10);
    }
    {  // After a long wait the pictures catch up at once.
        ReadRing r;
        int last = -1;
        for (int i = 0; i < ReadRing::kSlots; i++) {
            CHECK(r.take([](int) { return false; }, none) == -1);
            r.start(last = r.free_slot());
        }
        CHECK(r.take([](int) { return true; }, none) == last);
        CHECK(r.take([](int) { return true; }, none) == -1);
    }
    if (!g_failed) std::printf("read ring: all passed\n");
    return g_failed ? 1 : 0;
}
