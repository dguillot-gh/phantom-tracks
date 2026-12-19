// The Phantom Hourglass with its sand where the time is: the game's own picture of it (its collection screen's, read
// from the player's ROM: rom_sprites.hpp), whose glass is filled pixel by pixel -- above with what is left of the sand,
// below with what is gone -- and the sand falling. At rest, all of it, it lies below; when the time starts to go it is
// turned over, and falls while the time goes. (No SDL, no OpenGL: tests/test_layout.cpp.)
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "rom_sprites.hpp"

namespace ph {

// The sand's time as the game shows it ("8:50"), from frames (60 a second).
inline std::string sand_clock(uint32_t frames) {
    const uint32_t sec = (frames + 59) / 60;
    char out[16];
    std::snprintf(out, sizeof out, "%u:%02u", sec / 60 % 1000, sec % 60);
    return out;
}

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

// The hourglass's picture with any amount of sand: build() finds, in two of the game's pictures, the glass's inside (by
// colour: green glass, yellow sand) and orders its pixels into grains to fill; picture() draws it.
class SandGlass {
public:
    // From the pictures with the least and the most sand (alike but for it). False when they are not the hourglass.
    bool build(const ntr::SpriteAtlas& atlas, const ntr::SpriteRect& low, const ntr::SpriteRect& full) {
        *this = SandGlass{};
        if (low.w <= 0 || low.w != full.w || low.h != full.h) return false;
        w_ = low.w, h_ = low.h;
        std::vector<uint32_t> a(size_t(w_) * size_t(h_)), b(a.size());
        for (int y = 0; y < h_; y++)
            for (int x = 0; x < w_; x++) {
                a[at(x, y)] = atlas.rgba[size_t(low.y + y) * size_t(atlas.width) + size_t(low.x + x)];
                b[at(x, y)] = atlas.rgba[size_t(full.y + y) * size_t(atlas.width) + size_t(full.x + x)];
            }
        // The sand's shades, darkest first (its surface), and the glass's.
        std::vector<uint32_t> sands, greens;
        for (const uint32_t p : b)
            if (sand(p) && std::find(sands.begin(), sands.end(), p) == sands.end()) sands.push_back(p);
        for (const uint32_t p : a)
            if (glass(p) && std::find(greens.begin(), greens.end(), p) == greens.end()) greens.push_back(p);
        const auto darker = [](uint32_t p, uint32_t q) { return light(p) < light(q); };
        std::sort(sands.begin(), sands.end(), darker);
        std::sort(greens.begin(), greens.end(), darker);
        if (sands.size() < 2 || greens.size() < 2) return false;
        dark_ = sands.front(), bright_ = sands.back();
        const uint32_t middle = sands[sands.size() / 2];

        // The neck: the narrowest stretch of glass in the middle column, and all the glass that is joined to it (the
        // metal's shadows are the same green, but they are not).
        cx_ = w_ / 2;
        int narrowest = w_ + 1;
        for (int y = h_ / 4; y < h_ * 3 / 4; y++) {
            if (!inner(a[at(cx_, y)])) continue;
            int x0 = cx_, x1 = cx_;
            while (x0 > 0 && inner(a[at(x0 - 1, y)])) x0--;
            while (x1 + 1 < w_ && inner(a[at(x1 + 1, y)])) x1++;
            if (x1 - x0 < narrowest) narrowest = x1 - x0, neck_ = y, cx_ = (x0 + x1) / 2;
        }
        if (narrowest > w_ / 2) return false;
        inside_.assign(a.size(), 0);
        std::vector<std::pair<int, int>> todo{{cx_, neck_}};
        inside_[at(cx_, neck_)] = 1;
        while (!todo.empty()) {
            const auto [x, y] = todo.back();
            todo.pop_back();
            const int next[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
            for (const auto& n : next)
                if (n[0] >= 0 && n[1] >= 0 && n[0] < w_ && n[1] < h_ && !inside_[at(n[0], n[1])] && inner(a[at(n[0], n[1])]))
                    inside_[at(n[0], n[1])] = 1, todo.emplace_back(n[0], n[1]);
        }
        base_ = a;
        struct Place {
            Grain g;
            float key;
        };
        std::vector<Place> above, below;
        for (int y = 0; y < h_; y++)
            for (int x = 0; x < w_; x++) {
                if (!inside_[at(x, y)]) continue;
                const float off = float(std::abs(x - cx_));
                if (y > neck_ && sand(b[at(x, y)])) {
                    below.push_back({{x, y, b[at(x, y)]}, float(y) - 0.16f * off});  // (heaped in the middle)
                    if (sand(a[at(x, y)])) {  // (the glass there: as just above it)
                        int up = y;
                        while (up > neck_ && !glass(a[at(x, up)])) up--;
                        base_[at(x, y)] = glass(a[at(x, up)]) ? a[at(x, up)] : greens.front();
                    }
                } else if (y < neck_) {
                    above.push_back({{x, y, a[at(x, y)] == greens.front() ? middle : bright_}, float(y) + 0.12f * off});  // (a dip in it)
                }
            }
        const auto lower = [](const Place& p, const Place& q) { return p.key > q.key; };
        std::stable_sort(above.begin(), above.end(), lower);
        std::stable_sort(below.begin(), below.end(), lower);
        for (const Place& p : above) above_.push_back(p.g);
        for (const Place& p : below) below_.push_back(p.g);
        if (above_.size() < 16 || below_.size() < 16) return *this = SandGlass{}, false;
        above_.resize(above_.size() * 92 / 100);  // (some air over it, full)
        return true;
    }

    bool ok() const { return !base_.empty(); }
    int width() const { return w_; }
    int height() const { return h_; }
    // How many grains there are above and below with `level` of the sand (0..1) above.
    int grains_above(float level) const { return share(level, above_.size()); }
    int grains_below(float level) const { return share(1.0f - std::clamp(level, 0.0f, 1.0f), below_.size()); }

    // The picture (0xAABBGGRR, width() x height()) with `level` of the sand above and the rest below; it falls, at the
    // animation's `step` (one every tenth of a second or so), if it `falls` and there is any above.
    const std::vector<uint32_t>& picture(float level, int step, bool falls = true) {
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
            int y = neck_;
            for (; y < h_ && inside_[at(cx_, y)] && !filled_[at(cx_, y)]; y++)
                out_[at(cx_, y)] = (y - step) % 4 == 0 ? dark_ : bright_;
            for (int k = neck_; k > 0 && inside_[at(cx_, k - 1)] && !filled_[at(cx_, k - 1)]; k--)  // (up to what is left)
                out_[at(cx_, k - 1)] = bright_;
            // Grains that jump where it lands.
            static constexpr int kJump[4][2] = {{-2, 1}, {2, 2}, {-1, 2}, {3, 1}};
            const int jump = ((step % 4) + 4) % 4, jx = cx_ + kJump[jump][0], jy = y - kJump[jump][1];
            if (jy > neck_ && jx >= 0 && jx < w_ && inside_[at(jx, jy)] && !filled_[at(jx, jy)]) out_[at(jx, jy)] = bright_;
        }
        return out_;
    }

private:
    // A pixel of sand: where, and its colour (in the atlas's 0xAABBGGRR, whatever its name says).
    struct Grain {
        int x, y;
        uint32_t argb;
    };
    // Channels of an atlas pixel, and the colour tests that tell the glass (green) and the sand (yellow) apart.
    static int r(uint32_t p) { return int(p & 0xFF); }
    static int g(uint32_t p) { return int(p >> 8 & 0xFF); }
    static int b(uint32_t p) { return int(p >> 16 & 0xFF); }
    static bool seen(uint32_t p) { return (p >> 24) != 0; }
    static int light(uint32_t p) { return 2 * r(p) + 5 * g(p) + b(p); }
    static bool glass(uint32_t p) { return seen(p) && g(p) > r(p) + 10 && g(p) > b(p) + 5; }
    static bool sand(uint32_t p) { return seen(p) && r(p) > b(p) + 60 && g(p) > b(p) + 40; }
    static bool inner(uint32_t p) { return glass(p) || sand(p); }
    static int share(float of, size_t all) {
        const int n = int(std::lround(std::clamp(of, 0.0f, 1.0f) * float(all)));
        return of > 0.0f ? std::max(1, n) : n;  // (a little left is not none)
    }
    size_t at(int x, int y) const { return size_t(y) * size_t(w_) + size_t(x); }

    int w_ = 0, h_ = 0, cx_ = 0, neck_ = 0;
    uint32_t dark_ = 0, bright_ = 0;
    std::vector<uint32_t> base_, out_, turned_;
    std::vector<uint8_t> inside_, filled_;
    std::vector<Grain> above_, below_;  // in the order they are filled
};

}  // namespace ph
