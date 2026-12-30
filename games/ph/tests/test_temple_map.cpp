// ph_temple_map.hpp: the minimap on the floors of the Temple of the Ocean King.
#include <cstdio>
#include <map>

#include "ph_temple_map.hpp"

static int failures = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x), failures++; } while (0)
using namespace ph::temple;

int main() {
    CHECK(is_phantom_type(0x43485352) && is_phantom_type(0x43485332) && !is_phantom_type(0x43484F42) && !is_phantom_type(0x4348554Fu));
    {  // the actor table: alive and drawn Phantoms only
        std::map<uint32_t, uint32_t> m;
        const auto peek = [&](uint32_t a) { return m[a]; };
        CHECK(phantoms(peek).empty());
        m[0x027E0FE4] = 0x02200000, m[0x02200000] = 0x00FF0005, m[0x02200010] = 0x02201000;
        const auto actor = [&](int i, uint32_t type, uint32_t life) {
            const uint32_t a = 0x02210000 + 0x400 * uint32_t(i);
            m[0x02201000 + 4 * uint32_t(i)] = a, m[a + 4] = type, m[a + 0x118] = life;
            m[a + 0x48] = uint32_t(int32_t(-2.5 * 4096)), m[a + 0x4C] = 4096, m[a + 0x50] = 3 * 4096;
        };
        actor(0, 0x43485352, 0x00010001), actor(1, 0x43485332, 0x00000001), actor(3, 0x43484F42, 0x00010001), actor(4, 0x43485332, 0x00010001);
        const auto p = phantoms(peek);
        CHECK(p.size() == 2 && p[0].x == -2.5f && p[0].y == 1.0f && p[0].z == 3.0f);
    }
    // a flat camera: 40 pixels a unit, Link in the middle of 1280x720
    const auto project = [](float x, float y, float z, float& sx, float& sy) { return sx = 640 + 40 * x, sy = 360 + 40 * z - 40 * y, true; };
    const ntr::Rect picture{0, 0, 1280, 720}, map{1000, 130, 230, 160};
    const Spot link{};
    MapLook look;
    const auto at = [&](std::vector<Spot> all, ntr::Rect r) { return look.frame(all, link, r, picture, 10, project); };
    CHECK(at({}, map) == kMapIdle);
    CHECK(at({{0, 0, 12}}, map) == kMapIdle && !look.near());
    CHECK(at({{0, 0, 8}}, map) == 1.0f && look.near());
    CHECK(at({{0, 0, 10}}, map) == 1.0f);                       // (near until it is well away)
    CHECK(at({{0, 0, 11}}, map) == kMapIdle && at({{0, 0, 10}}, map) == kMapIdle);
    CHECK(at({{0, 5, 3}}, map) == kMapIdle);                    // (another level)
    CHECK(at({{11, 0, -3}}, map) == kMapCovers);                // (under it)
    look.reset();
    CHECK(at({{7.5f, 0, -3}}, map) == 1.0f && !look.covers());     // (beside it: near only)
    CHECK(at({{2, 0, 2}, {11, 0, -3}}, map) == kMapCovers);     // (one near, another under it)
    CHECK(at({{11, 0, 0.5f}}, map) == kMapCovers);              // (its head under the map's foot)
    CHECK(at({{0, 0, 2}}, {-300, 500, 290, 200}) == 1.0f);      // (beside the picture)
    CHECK(at({}, {-300, 500, 290, 200}) == 1.0f);
    const ntr::Rect hints = beside_map(map, picture);           // (the key hints, on its left)
    CHECK(hints.x + hints.w == map.x && beside_map({20, 100, 300, 200}, picture).x == 320);
    CHECK(covers_phantom({{7, 0, -3}}, hints, 0, project) && !covers_phantom({{2, 0, -3}}, hints, 0, project));
    const ntr::Rect r = small_map({900, 100, 300, 200}, picture), l = small_map({20, 100, 300, 200}, picture);
    CHECK(std::fabs(r.x + r.w - 1200) < 0.01f && r.y == 100 && std::fabs(r.w - 195) < 0.01f && std::fabs(r.h - 130) < 0.01f && l.x == 20);
    {  // a shout's bubble beside the equipped item, as read in the game: x, y, size, palette, tile
        const auto obj = [](int x, int y, int size, int palette, uint16_t tile) {
            ntr::ObjRect o;
            o.x0 = float(x), o.y0 = float(y), o.x1 = float(x + size), o.y1 = float(y + size), o.palette = palette, o.a2 = tile, o.affine = palette == 2;
            return o;
        };
        const std::vector<ntr::ObjRect> item{obj(234, 6, 16, 9, 0x100), obj(241, 13, 16, 8, 0x11A), obj(227, 13, 16, 8, 0x11A),
                                             obj(241, -1, 16, 8, 0x11A), obj(227, -1, 16, 8, 0x11A), obj(218, 6, 32, 9, 0x120)};
        auto objs = item;
        leave_out_shout(objs);
        CHECK(objs.size() == item.size());
        for (const auto& o : {obj(164, -15, 32, 2, 0xDD), obj(191, -15, 32, 2, 0xDD), obj(164, 2, 32, 2, 0xDD), obj(191, 2, 32, 2, 0xDD),
                              obj(186, 27, 16, 2, 0xDC)}) objs.insert(objs.begin(), o);
        leave_out_shout(objs);
        CHECK(objs.size() == item.size() && objs[0].a2 == 0x100);
    }
    if (!failures) std::printf("temple_map: OK\n");
    return failures != 0;
}
