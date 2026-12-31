// The temple timer's hourglass with its sand where the time is: how it moves with the time (SandMotion), and the game's own
// picture of it filled grain by grain (SandGlass). After PH-Recomp by Vizpok (frontend/src/sand_glass.hpp, commit b72356d9,
// GPL-3.0): his SandMotion, and his SandGlass made to read the timer's two pictures, all the sand above and all of it below.
// (No SDL, no OpenGL: tests/test_sand_glass.cpp.)
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace ph {

// How the hourglass is, from the time: at rest with all its sand, turned over when it starts to go (and back when it is all
// there again), falling only while it goes: a place where the time does not count, a menu, stop it.
class SandMotion {
public:
    static constexpr uint64_t kTurn = 700, kStill = 500;  // milliseconds: to turn it; without a change, it is stopped
    // How to draw it now (falls: the sand runs through the neck).
    struct Look {
        float above = 0;    // of the sand, 0..1, in the upper bulb
        bool falls = false;
        float turn = 0;     // of the picture: 0..1 of half a turn, while it is turned over (its sand as it was, then)
    };
    // Once a frame: the sand left and the whole of it (the game's, in frames), and `now` in milliseconds. It goes while
    // `left` keeps dropping (kStill ms without a drop: stopped).
    Look frame(uint32_t left, uint32_t total, uint64_t now) {
        left = std::min(left, total);
        if (total != total_) known_ = false;  // (another hourglass: a state, a file; more sand for it)
        if (known_ && left < left_) went_ = now, goes_ = true;
        else if (!known_ || now - went_ > kStill || (left == total && left > left_)) goes_ = false;  // (or it is all there again)
        const bool want = total > 0 && (left < total || goes_);
        if (!known_) turned_ = want, turning_ = false;
        known_ = true, left_ = left, total_ = total;
        if (!turning_ && want != turned_) turning_ = true, from_ = now, turned_ = want;
        Look l;
        bool up = turned_;
        if (turning_) {
            const float t = float(now - from_) / float(kTurn);
            if (t >= 1.0f) turning_ = false;
            else l.turn = t * t * (3.0f - 2.0f * t), up = !turned_;
        }
        l.above = up && total ? (left > 0 ? float(left) / float(total) : 0.0f) : 0.0f;
        l.falls = goes_ && turned_ && !turning_ && left > 0;
        return l;
    }

private:
    bool known_ = false, goes_ = false, turned_ = false, turning_ = false;  // (turned: the sand is above, or was)
    uint32_t left_ = 0, total_ = 0;
    uint64_t went_ = 0, from_ = 0;
};

// The hourglass's picture with any amount of sand (0xAARRGGBB, width() x height()).
class SandGlass {
public:
    // From the game's pictures with all the sand above and all of it below (alike but for it), `w` x `h`. False when they
    // are not the hourglass.
    bool build(const std::vector<uint32_t>& all_above, const std::vector<uint32_t>& all_below, int w, int h) {
        *this = SandGlass{};
        if (w <= 0 || h <= 0 || all_above.size() != size_t(w) * size_t(h) || all_below.size() != all_above.size()) return false;
        w_ = w, h_ = h;
        struct Place {
            Grain g;
            float key;
        };
        std::vector<Place> above, below;
        std::vector<uint32_t> base = all_above;
        uint32_t dark = 0, bright = 0;
        int sum = 0, narrow = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const uint32_t a = all_above[at(x, y)], b = all_below[at(x, y)];
                if (sand(a) == sand(b)) continue;
                const uint32_t p = sand(a) ? a : b;
                if (!dark || light(p) < light(dark)) dark = p;
                if (!bright || light(p) > light(bright)) bright = p;
                if (sand(a)) {
                    base[at(x, y)] = b;
                    if (y > neck_) neck_ = y, sum = narrow = 0;
                    sum += x, narrow++;
                }
                (sand(a) ? above : below).push_back({{x, y, p}, 0.0f});
            }
        if (above.size() < 16 || below.size() < 16) return *this = SandGlass{}, false;
        cx_ = (2 * sum + narrow) / (2 * narrow);  // (the middle of the neck)
        for (Place& p : above) p.key = float(p.g.y) + 0.12f * float(std::abs(p.g.x - cx_));  // (a dip in it)
        for (Place& p : below) {
            if (p.g.y <= neck_) return *this = SandGlass{}, false;
            p.key = float(p.g.y) - 0.16f * float(std::abs(p.g.x - cx_));  // (heaped in the middle)
        }
        const auto lower = [](const Place& p, const Place& q) { return p.key > q.key; };
        std::stable_sort(above.begin(), above.end(), lower);
        std::stable_sort(below.begin(), below.end(), lower);
        inside_.assign(base.size(), 0);
        for (const Place& p : above) above_.push_back(p.g), inside_[at(p.g.x, p.g.y)] = 1;
        for (const Place& p : below) below_.push_back(p.g), inside_[at(p.g.x, p.g.y)] = 1;
        base_ = std::move(base), dark_ = dark, bright_ = bright;
        return true;
    }

    bool ok() const { return !base_.empty(); }
    int width() const { return w_; }
    int height() const { return h_; }
    // How many grains there are above and below with `level` of the sand (0..1) above.
    int grains_above(float level) const { return share(level, above_.size()); }
    int grains_below(float level) const { return share(1.0f - std::clamp(level, 0.0f, 1.0f), below_.size()); }

    // The picture with `level` of the sand above and the rest below; it falls, at the animation's `step` (one every tenth
    // of a second or so), if it `falls` and there is any above.
    const std::vector<uint32_t>& picture(float level, int step, bool falls) {
        out_ = base_;
        filled_.assign(base_.size(), 0);
        const auto fill = [&](const std::vector<Grain>& grains, int count) {
            for (int i = 0; i < count; i++) {
                const Grain& g = grains[size_t(i)];
                out_[at(g.x, g.y)] = g.argb, filled_[at(g.x, g.y)] = 1;
            }
            for (int i = 0; i < count; i++) {  // (the surface)
                const Grain& g = grains[size_t(i)];
                if (g.y > 0 && inside_[at(g.x, g.y - 1)] && !filled_[at(g.x, g.y - 1)]) out_[at(g.x, g.y)] = dark_;
            }
        };
        const int over = grains_above(level);
        fill(above_, over);
        fill(below_, grains_below(level));
        if (over > 0 && falls) {
            int y = neck_ + 1;
            for (; y < h_ && inside_[at(cx_, y)] && !filled_[at(cx_, y)]; y++)
                out_[at(cx_, y)] = (((y - step) % 4) + 4) % 4 == 0 ? dark_ : bright_;
            // Grains that jump where it lands.
            static constexpr int kJump[4][2] = {{-2, 1}, {2, 2}, {-1, 2}, {3, 1}};
            const int jump = ((step % 4) + 4) % 4, jx = cx_ + kJump[jump][0], jy = y - kJump[jump][1];
            if (jy > neck_ + 1 && jx >= 0 && jx < w_ && inside_[at(jx, jy)] && !filled_[at(jx, jy)]) out_[at(jx, jy)] = bright_;
        }
        return out_;
    }

private:
    struct Grain {
        int x, y;
        uint32_t argb;
    };
    static int r(uint32_t p) { return int(p >> 16 & 0xFF); }
    static int g(uint32_t p) { return int(p >> 8 & 0xFF); }
    static int b(uint32_t p) { return int(p & 0xFF); }
    static int light(uint32_t p) { return 2 * r(p) + 5 * g(p) + b(p); }
    static bool sand(uint32_t p) { return (p >> 24) != 0 && r(p) > b(p) + 60 && g(p) > b(p) + 40; }
    static int share(float of, size_t all) {
        const int n = int(std::lround(std::clamp(of, 0.0f, 1.0f) * float(all)));
        return of > 0.0f ? std::max(1, n) : n;  // (a little left is not none)
    }
    size_t at(int x, int y) const { return size_t(y) * size_t(w_) + size_t(x); }

    int w_ = 0, h_ = 0, cx_ = 0, neck_ = 0;
    uint32_t dark_ = 0, bright_ = 0;
    std::vector<uint32_t> base_, out_;
    std::vector<uint8_t> inside_, filled_;
    std::vector<Grain> above_, below_;  // in the order they are filled
};

}  // namespace ph
