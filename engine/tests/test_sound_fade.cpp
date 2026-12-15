// The sound when the game stops and goes on (engine/frontend/src/sound_fade.hpp): no jump bigger than its own.
// Ported from Vizpok/phantom-hourglass-recomp (pc-improvements: tests/test_sound_fade.cpp).
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "sound_fade.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {

std::vector<int16_t> tone(size_t frames, int left, int right) {
    std::vector<int16_t> s(frames * 2);
    for (size_t i = 0; i < frames; i++) s[i * 2] = int16_t(left), s[i * 2 + 1] = int16_t(right);
    return s;
}

int biggest_step(const std::vector<int16_t>& s, int before_l, int before_r) {
    int most = 0;
    for (size_t i = 0; i + 1 < s.size(); i += 2) {
        const int pl = i ? s[i - 2] : before_l, pr = i ? s[i - 1] : before_r;
        most = std::max({most, std::abs(s[i] - pl), std::abs(s[i + 1] - pr)});
    }
    return most;
}

void test_out() {
    ntr::SoundFade f;
    const auto loud = tone(800, 30000, -32768);
    f.played(loud.data(), 800);
    const auto tail = f.tail();
    CHECK(tail.size() == size_t(ntr::SoundFade::kOut) * 2);
    CHECK(biggest_step(tail, 30000, -32768) <= 32768 / ntr::SoundFade::kOut + 2);
    CHECK(tail[tail.size() - 2] == 0 && tail.back() == 0);
    // Paused again with nothing played since: silence, not the old sample again.
    for (const int16_t s : f.tail()) CHECK(s == 0);
    // Nothing handed over: the last sample stays the last.
    f.played(loud.data(), 800);
    f.played(loud.data(), 0);
    CHECK(f.tail()[0] > 29000);
}

void test_in() {
    ntr::SoundFade f;
    CHECK(!f.fading_in());
    auto s = tone(100, 20000, -20000);
    f.apply(s);
    CHECK(s[0] == 20000 && s[199] == -20000);  // (nothing to fade: untouched)
    f.restart();
    // In pieces, as the game's frames come.
    std::vector<int16_t> all;
    for (const size_t n : {size_t(300), size_t(1), size_t(500), size_t(800)}) {
        auto p = tone(n, 20000, -20000);
        f.apply(p);
        all.insert(all.end(), p.begin(), p.end());
    }
    CHECK(all[0] == 0 && all[1] == 0);
    CHECK(biggest_step(all, 0, 0) <= 20000 / ntr::SoundFade::kIn + 2);
    CHECK(!f.fading_in());
    CHECK(all[size_t(ntr::SoundFade::kIn) * 2] == 20000 && all.back() == -20000);
}

}  // namespace

int main() {
    test_out();
    test_in();
    std::printf("test_sound_fade: OK\n");
    return 0;
}
