// The temple timer's running sand (ph_sand_glass.hpp, ph_timer_art.hpp's Glass). SandMotion's checks after PH-Recomp by
// Vizpok (tests/test_layout.cpp, commit b72356d9, GPL-3.0).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "ph_sand_glass.hpp"
#include "ph_timer_art.hpp"

static int failures = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x), failures++; } while (0)

namespace {
constexpr uint32_t kSand = 0xFFDECD31, kEdge = 0xFFD5AC18, kGreen = 0xFF8BC5AC, kMetal = 0xFF94B4C5;

void motion() {
    using ph::SandMotion;
    constexpr uint32_t kAll = 36000;
    // All of it, not started: below, still, however long.
    SandMotion m;
    uint64_t now = 1000;
    for (int i = 0; i < 300; i++, now += 16) {
        const SandMotion::Look l = m.frame(kAll, kAll, now);
        CHECK(l.above == 0 && !l.falls && l.turn == 0);
    }
    // It starts to go: turned over (its sand as it was), then all of it is above, and falls.
    uint32_t left = kAll;
    float last = 0;
    for (const uint64_t began = now; now < began + SandMotion::kTurn; now += 16) {
        const SandMotion::Look l = m.frame(--left, kAll, now);
        CHECK(!l.falls && l.above == 0 && l.turn >= last && l.turn - last < 0.06f && l.turn < 1);
        last = l.turn;
    }
    CHECK(last > 0.95f);
    for (int i = 0; i < 100; i++, now += 16) {
        const SandMotion::Look l = m.frame(--left, kAll, now);
        CHECK(l.falls && l.turn == 0 && std::abs(l.above - float(left) / float(kAll)) < 0.0001f);
    }
    // On a safe floor it stops falling, soon; the sand stays where it is. And on.
    now += SandMotion::kStill + 20;
    for (int i = 0; i < 100; i++, now += 16) {
        const SandMotion::Look l = m.frame(left, kAll, now);
        CHECK(!l.falls && l.turn == 0 && l.above > 0.99f && l.above < 1);
    }
    left -= 1800;  // (hit by a Phantom)
    CHECK(m.frame(left, kAll, now).falls);
    left += 900, now += 16;  // (time won back: more above)
    CHECK(std::abs(m.frame(left, kAll, now).above - float(left) / float(kAll)) < 0.0001f);
    now += 16;  // (none left)
    CHECK(m.frame(0, kAll, now).above == 0 && !m.frame(0, kAll, now).falls);
    // A state loaded in the temple, a chosen floor, more sand for it: as it is, without turning. No hourglass: nothing.
    SandMotion other;
    SandMotion::Look l = other.frame(12000, kAll, 5);
    CHECK(l.turn == 0 && l.above > 0.3f && l.above < 0.35f && !l.falls);
    l = other.frame(20000, 43200, 21);
    CHECK(l.turn == 0 && l.above > 0.45f && l.above < 0.47f && !l.falls);
    SandMotion none;
    for (uint64_t t = 0; t < 2000; t += 100) CHECK(none.frame(0, 0, t).above == 0 && !none.frame(0, 0, t).falls && none.frame(0, 0, t).turn == 0);
}

// An hourglass `n` pixels square: two triangles that meet in the middle, all of its sand above or below.
bool inside(int x, int y, int n, bool& low) {
    const int c = n / 2, d = low = y >= c, half = d ? y - c : c - 1 - y;
    return half < n * 3 / 8 && std::abs(2 * x + 1 - n) <= half + n / 8;
}
std::vector<uint32_t> hourglass(int n, bool above) {
    std::vector<uint32_t> p(size_t(n * n), kMetal);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            bool low;
            if (inside(x, y, n, low)) p[size_t(y * n + x)] = low == above ? kGreen : (x + y) % 5 ? kSand : kEdge;
        }
    return p;
}
bool sandy(uint32_t p) { return p == kSand || p == kEdge; }

void grains() {
    constexpr int N = 32;
    const std::vector<uint32_t> a = hourglass(N, true), b = hourglass(N, false);
    ph::SandGlass s;
    CHECK(!s.ok() && !s.build(a, a, N, N) && !s.build(b, a, N, N) && !s.build(a, b, N, N - 1) && !s.ok());
    CHECK(s.build(a, b, N, N) && s.ok() && s.width() == N && s.height() == N);
    for (int k = 0; k <= 40; k++) {
        const float level = float(k) / 40;
        if (k) CHECK(s.grains_above(level) >= s.grains_above(float(k - 1) / 40) && s.grains_below(level) <= s.grains_below(float(k - 1) / 40));
        const std::vector<uint32_t> still = s.picture(level, 0, false);
        int above = 0, below = 0;
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++) {
                bool low;
                const uint32_t p = still[size_t(y * N + x)];
                if (!inside(x, y, N, low)) CHECK(p == kMetal);
                else if (sandy(p)) (low ? below : above)++;
                else CHECK(p == kGreen);
            }
        CHECK(above == s.grains_above(level) && below == s.grains_below(level));
        bool moves = false;
        for (int step = 0; step < 12; step++) {
            const std::vector<uint32_t> p = s.picture(level, step, true);
            for (size_t i = 0; i < p.size(); i++) CHECK(p[i] == still[i] || sandy(p[i]));
            moves |= p != still;
        }
        if (k != 1) CHECK(moves == (level > 0));  // (at the very last the heap may reach the neck)
    }
    CHECK(s.picture(0, 0, false) == s.picture(0, 5, true));
    CHECK(s.grains_above(0.0001f) >= 1 && s.grains_below(0.9999f) >= 1);  // (a little is not none)
    CHECK(s.grains_above(7) == s.grains_above(1) && s.grains_above(-7) == 0);
}

void drawn() {
    using namespace ph::timer_art;
    Picture p;
    constexpr int kUp = 4, N = Glass::kSize * kUp;
    p.w = kW * kUp, p.h = kH * kUp;
    p.argb.assign(size_t(p.w * p.h), 0);
    Glass g;
    CHECK(!g.build(Picture{}) && !g.build(p) && !g.ok());
    const std::vector<uint32_t> a = hourglass(N, true), b = hourglass(N, false);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            p.argb[size_t(y * p.w + glass(0).x * kUp + x)] = a[size_t(y * N + x)];
            p.argb[size_t(y * p.w + glass(3).x * kUp + x)] = b[size_t(y * N + x)];
        }
    CHECK(g.build(p) && g.ok() && g.size() == N);
    CHECK(g.picture(1, false, 0) == a && g.picture(0, false, 0) == b && g.picture(0, true, 3) == b);
    int last = -1;
    for (int k = 0; k <= 20; k++) {
        const std::vector<uint32_t> still = g.picture(float(k) / 20, false, 0);
        int above = 0;
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++) {
                bool low;
                const size_t i = size_t(y * N + x);
                if (!inside(x, y, N, low)) CHECK(still[i] == kMetal);
                else if (!low) above += still[i] != kGreen;
            }
        CHECK(above > last);
        last = above;
        const std::vector<uint32_t> first = g.picture(float(k) / 20, true, 0);
        CHECK((first != g.picture(float(k) / 20, true, 0.2f)) == (k > 0));
    }
}
}  // namespace

int main() {
    motion();
    grains();
    drawn();
    std::printf(failures ? "sand glass: %d failed\n" : "sand glass: ok\n", failures);
    return failures != 0;
}
