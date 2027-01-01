// Spirit Tracks's side of the low camera (low_camera.hpp): Link's place and the map's triangles from the game's memory.
//
// The map's collision (the .zcb file, zeldaret/st's files.h) is kept by data_027e09e8 (DTCM, the same address as the
// reference's symbols.txt has it): +0x18 the triangles (16 bytes: three vertices, a class, normals), +0x20 how many,
// +0x24 / +0x2C the classes (32 bits each), +0x30 / +0x38 the vertices (VecFx32, already at their place in the world).
// Houses, their roofs, walls and cliffs are in it; trees, signs and people are not (those are objects of their own).
#pragma once

#include <cstdint>

#include "low_camera.hpp"

namespace st::lowcam {

constexpr uint32_t kCollision = 0x027E09E8;  // data_027e09e8 (UnkStruct_027e09e8)
constexpr uint32_t kPlayers = 0x027E0CE0;    // (st_prompt.hpp)
constexpr uint32_t kHalfLens = 0xCA;         // the camera's: half the lens, top to bottom (u16, 0x10000 a turn)
constexpr uint32_t kWish = 0x25C, kDone = 0x260;  // the camera's: while these differ it makes its projection anew

// Is a triangle of this class something to see? The ones along the rails, the map's edge and the water's are not: they
// only stop Link (seen in four outdoor maps, drawn by class).
constexpr bool visible_class(uint32_t c) {
    if ((c & 0xF) == 6 && c > 0xFFFF) return false;
    return c != 0xFC07002 && c != 0xFC07000 && c != 0xF807080 && c != 0xD80F002 && c != 0xDC07002 && c != 0x2007000;
}

// In the rooms of "Take 'Em All On" (tekiya00 to 09) two more: one stands on the low wall all round, to far above it, and
// one is a box round the whole. (Outdoors 0xD807002 may be a cliff.)
constexpr bool arena_class(uint32_t c) { return c == 0xD807002 || c == 0x7804001; }

template <class Peek>
bool link_place(const Peek& peek, ntr::lowcam::Vec& at) {
    // (main RAM or the DTCM: the record at +0x40 is in the latter in play)
    const auto ram = [](uint32_t a) {
        return (a >= 0x02000000u && a < 0x02400000u) || (a >= 0x027E0000u && a < 0x027E4000u);
    };
    const uint32_t m = peek(kPlayers);
    if (!ram(m) || ram(peek(m + 0x3C))) return false;
    const uint32_t l = peek(m + 0x40);
    const uint32_t p = ram(l) ? peek(l + 0x32C) : 0;
    if (!ram(p)) return false;
    const auto q = [&](uint32_t a) { return float(int32_t(peek(a))) / 4096.0f; };
    at = {q(p), q(p + 4), q(p + 8)};
    return true;
}

// The map's triangles, read again when the game has loaded another map.
class Map {
public:
    template <class Peek>
    const ntr::lowcam::Walls& walls(const Peek& peek, bool arena = false) {
        const auto ram = [](uint32_t a, uint32_t n) { return a >= 0x02000000u && a < 0x02400000u && n < 0x02400000u - a; };
        const uint32_t tri = peek(kCollision + 0x18), tris = peek(kCollision + 0x20), cls = peek(kCollision + 0x24),
                       classes = peek(kCollision + 0x2C), vtx = peek(kCollision + 0x30), verts = peek(kCollision + 0x38);
        if (tris > 8192 || classes > 1024 || verts > 8192 || !tris || !verts || !ram(tri, tris * 16) ||
            !ram(cls, classes * 4) || !ram(vtx, verts * 12)) {
            walls_.clear(), key_ = 0;
            return walls_;
        }
        uint64_t key = 1469598103934665603ull;
        const auto mix = [&](uint32_t v) { key = (key ^ v) * 1099511628211ull; };
        mix(arena);
        for (const uint32_t v : {tri, tris, cls, classes, vtx, verts}) mix(v);
        for (uint32_t i = 0; i < 16; i++) mix(peek(vtx + 12 * (verts * i / 16))), mix(peek(vtx + 12 * (verts * i / 16) + 8)), mix(peek(tri + 16 * (tris * i / 16)));
        if (key == key_) return walls_;
        key_ = key;
        walls_.clear();
        const auto half = [&](uint32_t a) { return peek(a & ~3u) >> (8 * (a & 2)) & 0xFFFF; };
        const auto at = [&](uint32_t i) {
            const auto q = [&](uint32_t k) { return float(int32_t(peek(vtx + 12 * i + k))) / 4096.0f; };
            return ntr::lowcam::Vec{q(0), q(4), q(8)};
        };
        for (uint32_t i = 0; i < tris; i++) {
            const uint32_t t = tri + 16 * i, a = half(t), b = half(t + 2), c = half(t + 4), k = half(t + 6);
            if (a >= verts || b >= verts || c >= verts || k >= classes || !visible_class(peek(cls + 4 * k))) continue;
            if (arena && arena_class(peek(cls + 4 * k))) continue;
            walls_.add(at(a), at(b), at(c));
        }
        return walls_;
    }

private:
    uint64_t key_ = 0;
    ntr::lowcam::Walls walls_;
};

}  // namespace st::lowcam
