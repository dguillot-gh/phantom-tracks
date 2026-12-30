// The minimap on the floors of the Temple of the Ocean King, whose Phantoms walk under it: small and see-through, solid while
// a Phantom is near Link (then the map is what one looks at), but never over a Phantom, which is seen through it.
//
// A Phantom: an actor of a "CHS..." type (CHSR on every floor, CHS2 the deep ones' other kind), alive and drawn. The actor
// table and the actors are laid out alike in both releases (ph_prompt.hpp).
// Pure but for `peek` (games/ph/tests/test_temple_map.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "layout.hpp"
#include "obj_rect.hpp"

namespace ph::temple {

constexpr float kMapSmall = 0.65f;     // the Single minimap's size there, against its own (the player's own size is kept)
constexpr float kMapIdle = 0.60f;      // no Phantom near
constexpr float kMapCovers = 0.42f;    // over a Phantom
constexpr float kHintsCover = 0.20f;   // its key hints ("Map", "Hide") over one
constexpr float kMapLabels = 0.30f;    // its words (what a Phantom shouts) stay down to this
constexpr float kPhantomNear = 9.0f, kPhantomGone = 10.5f;  // units: from about the picture's edge; as it is far again
constexpr float kPhantomHigh = 3.0f;   // ... on Link's own level
constexpr float kPhantomTall = 2.0f, kPhantomHalf = 0.8f;   // its body, for what the map covers

struct Spot {
    float x = 0, y = 0, z = 0;
};

constexpr bool is_phantom_type(uint32_t type) { return (type >> 8) == 0x434853u; }

template <class Peek>
std::vector<Spot> phantoms(const Peek& peek) {
    const auto ram = [](uint32_t a) { return a >= 0x02000000 && a < 0x02400000; };
    const auto q12 = [](uint32_t v) { return float(int32_t(v)) / 4096.0f; };
    std::vector<Spot> out;
    const uint32_t manager = peek(0x027E0FE4u);  // (prompt::kActorManager)
    if (!ram(manager)) return out;
    const uint32_t n = std::min<uint32_t>(peek(manager) & 0xFFFF, 512), table = peek(manager + 0x10);
    for (uint32_t i = 0; ram(table) && i < n; i++) {
        const uint32_t a = peek(table + 4 * i);
        if (!ram(a) || !is_phantom_type(peek(a + 4))) continue;
        const uint32_t life = peek(a + 0x118);  // (alive +0x118, drawn +0x11A)
        if ((life & 0xFF) && (life >> 16 & 0xFF)) out.push_back({q12(peek(a + 0x48)), q12(peek(a + 0x4C)), q12(peek(a + 0x50))});
    }
    return out;
}

// Whether something at `r` (window pixels) covers a Phantom. `project`: a world point in the window (x, y, z, out x, out y;
// false: behind the camera). `slack`: the window pixels it may be off `r`.
template <class Project>
bool covers_phantom(const std::vector<Spot>& all, const ntr::Rect& r, float slack, const Project& project) {
    for (const Spot& p : all) {
        float x0, y0, x1, y1, xs, ys;
        if (!project(p.x, p.y, p.z, x0, y0) || !project(p.x, p.y + kPhantomTall, p.z, x1, y1) ||
            !project(p.x + kPhantomHalf, p.y, p.z, xs, ys)) continue;
        const float half = std::fabs(xs - x0);
        if (std::max(x0, x1) + half > r.x - slack && std::min(x0, x1) - half < r.x + r.w + slack &&
            std::max(y0, y1) > r.y - slack && std::min(y0, y1) < r.y + r.h + slack) return true;
    }
    return false;
}

// Where the key hints beside the Single minimap are (single_screen.hpp, place_mini_hints: on its side to the picture's middle).
inline ntr::Rect beside_map(const ntr::Rect& map, const ntr::Rect& picture) {
    const float w = picture.h * 0.20f, h = std::min(map.h, picture.h * 0.17f);
    return {map.x + map.w / 2 < picture.x + picture.w / 2 ? map.x + map.w : map.x - w, map.y, w, h};
}

// How strongly the minimap at `map` shows (0..1, before it is eased), frame by frame.
class MapLook {
public:
    template <class Project>
    float frame(const std::vector<Spot>& all, const Spot& link, const ntr::Rect& map, const ntr::Rect& picture, float slack,
                const Project& project) {
        // (beside the picture - a wide phone's black border - there is nothing to see through it)
        const float over_x = std::min(map.x + map.w, picture.x + picture.w) - std::max(map.x, picture.x);
        const float over_y = std::min(map.y + map.h, picture.y + picture.h) - std::max(map.y, picture.y);
        if (map.w <= 0 || over_x < map.w * 0.1f || over_y < map.h * 0.1f) return near_ = covers_ = false, 1.0f;
        bool near = false;
        const float reach = near_ ? kPhantomGone : kPhantomNear;
        for (const Spot& p : all)
            near = near || (std::hypot(p.x - link.x, p.z - link.z) <= reach && std::fabs(p.y - link.y) <= kPhantomHigh);
        near_ = near, covers_ = covers_phantom(all, map, covers_ ? slack * 2 : slack, project);
        return covers_ ? kMapCovers : near ? 1.0f : kMapIdle;
    }
    void reset() { *this = {}; }
    bool near() const { return near_; }
    bool covers() const { return covers_; }

private:
    bool near_ = false, covers_ = false;
};

// The touch screen's sprites without the bubble of a Phantom's shout, which passes by the equipped item and is not of it
// (single_screen.hpp, corner_item_box: the key hints made way for it): one 32 x 32 sprite four times, mirrored and scaled, and its
// tail in the same colours. (Phantom Hourglass only: Spirit Tracks frames its item in four such sprites.)
inline void leave_out_shout(std::vector<ntr::ObjRect>& objs) {
    const auto big = [](const ntr::ObjRect& o) { return o.mode == 0 && o.w() == 32 && o.h() == 32; };
    for (const ntr::ObjRect& f : objs) {
        if (!big(f) || std::count_if(objs.begin(), objs.end(), [&](const ntr::ObjRect& o) { return big(o) && o.a2 == f.a2; }) < 4) continue;
        const int palette = f.palette, priority = f.priority;
        objs.erase(std::remove_if(objs.begin(), objs.end(), [&](const ntr::ObjRect& o) {
                       return o.mode == 0 && o.palette == palette && o.priority == priority;
                   }), objs.end());
        return;
    }
}

// The Single minimap made small there, kept to the picture's edge it is at.
inline ntr::Rect small_map(const ntr::Rect& r, const ntr::Rect& picture) {
    const float w = r.w * kMapSmall, h = r.h * kMapSmall;
    return {r.x + r.w / 2 < picture.x + picture.w / 2 ? r.x : r.x + r.w - w, r.y, w, h};
}

}  // namespace ph::temple
