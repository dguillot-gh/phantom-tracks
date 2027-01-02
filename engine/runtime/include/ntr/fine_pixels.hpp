// A picture with twice as many pixels each way, in its own colours only, every pixel a whole one: the maps' pictures with
// "HD text and menus" on (ffcc_hd_sprites.inc). The rule is mmpx_rules.inc, the same one the maps' backgrounds get on the GPU.
#pragma once
#include <cstdint>

namespace ntr::fine {
constexpr int kReach = 3;            // how far round a pixel the rule looks
constexpr int kNothing = -1;         // no colour there
inline int light(int c) { return c < 0 ? 1 << 20 : (c & 31) + (c >> 5 & 31) + (c >> 10 & 31); }

// `in`: (w + 2 * kReach) x (h + 2 * kReach) colours of 15 bits, or kNothing: the picture with what is round it.
// `out`: 2w x 2h of them.
inline void twice(const int* in, int w, int h, int* out) {
    const int row = w + 2 * kReach;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const int* const at = in + (y + kReach) * row + x + kReach;
            const auto P = [&](int dx, int dy) { return at[dy * row + dx]; };
#include "ntr/mmpx_rules.inc"
            int* const to = out + y * 4 * w + x * 2;
            to[0] = J, to[1] = K, to[2 * w] = L, to[2 * w + 1] = M;
        }
}
}  // namespace ntr::fine
