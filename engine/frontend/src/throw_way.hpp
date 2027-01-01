// The way a boomerang is thrown through its targets (item_targets.hpp): straight from one to the next, and round what would be
// struck on the way without being meant - the orbs in between. Worked out on the ground, in the game's own units from Link
// on, for that is where the games keep the path: at most 64 points of it, half a unit apart (Spirit Tracks fills the way
// between two points of the pen with them; Phantom Hourglass takes the pen's own points, none nearer than that).
// Plain logic (engine/tests/test_item_targets.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ntr {

constexpr float kLongestThrow = 31.0f;  // units: the 64 points, less one for where it starts
constexpr int kMaxWayPoints = 32;       // five targets and the bends between them

struct WayPoint {
    float x = 0, z = 0;
    uint64_t id = 0;  // the target there; 0: a bend
};
struct ThrowWay {
    WayPoint p[kMaxWayPoints]{};
    int count = 0;
    float length = 0;  // from Link through all of them
    bool clear = true;  // false: something in the way could not be passed, that part is straight
};
struct WayBlock {  // what is passed at a distance
    float x = 0, z = 0;
    uint64_t id = 0;
    float wider = 0;  // units: than an orb
};

namespace throw_way {

// The orb's 0.35 and the boomerang's 0.3 strike each other; the flight cuts its corners by up to 0.3 besides.
constexpr float kStrikes = 0.70f, kPasses = 0.85f, kRound = 1.0f;
constexpr int kCorners = 8, kMostBlocks = 10;
constexpr float kFarSide = 0.15f;  // a bend costs this much more for each unit it is from Link: his side has room to throw over

inline float to_segment(float px, float pz, float ax, float az, float bx, float bz) {
    const float dx = bx - ax, dz = bz - az, l = dx * dx + dz * dz;
    const float t = l > 1e-6f ? std::clamp(((px - ax) * dx + (pz - az) * dz) / l, 0.0f, 1.0f) : 0.0f;
    return std::hypot(px - ax - dx * t, pz - az - dz * t);
}

// From (ax, az) to (bx, bz) round `blocks`: the bends, shortest way first, put into `out`. `open`(x, z): the pen can go there.
// The number of bends; 0: straight, nothing is near it; -1: there is no way round.
template <class Open>
int bends(float ax, float az, float bx, float bz, const WayBlock* blocks, int count, const Open& open, WayPoint* out, int room) {
    struct Near {
        float x, z, passes, round, off;
    } near[kMaxWayPoints];  // (nearest first: the way bends round the first few, and comes near none)
    int n = 0;
    bool straight = true;
    for (int i = 0; i < count && n < kMaxWayPoints; i++) {
        const WayBlock& b = blocks[i];
        // (close beside a target, it is passed as far off as the target is)
        const float end = std::min(std::hypot(b.x - ax, b.z - az), std::hypot(b.x - bx, b.z - bz)) * 0.98f;
        if (end < kStrikes + b.wider) continue;  // (nothing to be done: struck with the target)
        const Near k{b.x, b.z, std::min(kPasses + b.wider, end), std::min(kRound + b.wider, end), to_segment(b.x, b.z, ax, az, bx, bz)};
        if (k.off < k.passes) straight = false;
        int at = n++;
        for (; at > 0 && near[at - 1].off > k.off; at--) near[at] = near[at - 1];
        near[at] = k;
    }
    if (straight) return 0;

    // The corners round each, and the shortest way over them that comes near none.
    constexpr int kNodes = 2 + kMostBlocks * kCorners;
    struct Node {
        float x, z, cost = 1e9f;
        int from = -1;
        bool open = true, done = false;
    } node[kNodes];
    int nodes = 2;
    node[0].x = ax, node[0].z = az, node[0].cost = 0;
    node[1].x = bx, node[1].z = bz;
    const float half = 3.14159265f / float(kCorners);
    for (int i = 0; i < std::min(n, kMostBlocks); i++)
        for (int c = 0; c < kCorners; c++) {
            Node& k = node[nodes++];
            const float a = float(2 * c + 1) * half, r = near[i].round / std::cos(half) + 0.001f;
            k.x = near[i].x + r * std::cos(a), k.z = near[i].z + r * std::sin(a);
            k.open = open(k.x, k.z);
        }
    const auto free = [&](const Node& a, const Node& b) {
        for (int i = 0; i < n; i++)
            if (to_segment(near[i].x, near[i].z, a.x, a.z, b.x, b.z) < near[i].passes) return false;
        return true;
    };
    for (;;) {
        int at = -1;
        for (int i = 0; i < nodes; i++)
            if (node[i].open && !node[i].done && node[i].cost < 1e8f && (at < 0 || node[i].cost < node[at].cost)) at = i;
        if (at < 0) return -1;
        if (at == 1) break;
        node[at].done = true;
        for (int i = 1; i < nodes; i++) {
            Node& to = node[i];
            if (!to.open || to.done) continue;
            const float cost = node[at].cost + std::hypot(to.x - node[at].x, to.z - node[at].z) + (i == 1 ? 0.0f : 0.05f + kFarSide * std::hypot(to.x, to.z));
            if (cost < to.cost - 1e-4f && free(node[at], to)) to.cost = cost, to.from = at;
        }
    }
    int m = 0;
    for (int i = node[1].from; i > 0; i = node[i].from) m++;
    if (m > room) return -1;
    int at = m;
    for (int i = node[1].from; i > 0; i = node[i].from) out[--at] = WayPoint{node[i].x, node[i].z, 0};
    return m;
}

// From Link (0, 0) through the targets in turn. All that is in `blocks` is passed by, but for the two ends of each part.
template <class Open>
ThrowWay plan(const WayPoint* targets, int count, const WayBlock* blocks, int block_count, const Open& open) {
    ThrowWay way;
    float x = 0, z = 0;
    uint64_t from = 0;
    for (int i = 0; i < count && way.count < kMaxWayPoints; i++) {
        const WayPoint& to = targets[i];
        WayBlock other[kMaxWayPoints];
        int n = 0;
        for (int k = 0; k < block_count && n < kMaxWayPoints; k++)
            if (blocks[k].id != to.id && blocks[k].id != from) other[n++] = blocks[k];
        const int bent = bends(x, z, to.x, to.z, other, n, open, way.p + way.count, kMaxWayPoints - way.count - (count - i));
        if (bent < 0) way.clear = false;
        else way.count += bent;
        way.p[way.count++] = to;
        x = to.x, z = to.z, from = to.id;
    }
    x = z = 0;
    for (int i = 0; i < way.count; i++) way.length += std::hypot(way.p[i].x - x, way.p[i].z - z), x = way.p[i].x, z = way.p[i].z;
    return way;
}

}  // namespace throw_way
}  // namespace ntr
