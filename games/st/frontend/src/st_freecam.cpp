// Spirit Tracks's free camera (st_freecam.hpp).
#include "st_freecam.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ntr/recomp.h"
#include "st_low_camera.hpp"

namespace st::freecam {

namespace {
ntr::freecam::FreeCam g_state;
bool g_enabled = false;
uint32_t g_play_camera = 0;
bool g_following = true;
float g_view = 0;  // the game's own view, before the turn (game_view_yaw)
float g_last[3] = {};           // where the game had it at its last update
constexpr float kCut = 3.0f;    // (moved farther than this in one update: the game cut to another view)
// The camera swung: the position the game gave it, the one put in its place, and the turn.
struct Swung {
    uint32_t cam = 0, game[3] = {}, placed[3] = {}, turn = 0;  // (cam 0: none)
    bool low = false;                          // ...and for the low camera where it looks, and its lens
    uint32_t look[3] = {}, looked[3] = {}, lens = 0;
} g_swung;
// The low camera (low_camera.hpp): asked for here, its weight (eased in and out on top of the free camera's).
bool g_low_on = false;
float g_low_w = 0;
ntr::lowcam::LowCamera g_low;
st::lowcam::Map g_map;
uint32_t g_lens_of = 0;  // the camera whose projection is ours
constexpr float kLensUnit = 6.2831853f / 65536.0f;

uint32_t lens_word(NtrCpu* c, uint32_t cam, uint32_t lens) {  // (the halfword at +0xCA, in its word)
    return (ntr_rd32(c, cam + st::lowcam::kHalfLens - 2) & 0xFFFFu) | lens << 16;
}
}  // namespace

ntr::freecam::FreeCam& state() { return g_state; }
void set_enabled(bool on) {
    g_enabled = on;
    if (!on) g_following = true;
}
bool enabled() { return g_enabled; }
void note_play_camera(uint32_t camera) { g_play_camera = camera; }
uint32_t play_camera() { return g_play_camera; }
bool following() { return g_following; }
void set_low(bool on, bool cut) {
    g_low_on = on;
    if (cut) g_low_w = on ? 1.0f : 0.0f, g_low.reset();
}
float game_view_yaw() { return g_view; }
uint32_t turn_of(uint32_t camera) { return camera && camera == g_swung.cam ? g_swung.turn : 0; }

}  // namespace st::freecam

using namespace st::freecam;
namespace detail = ntr::freecam::detail;

// Overlay 0 0x02077C24 (BKIE), `before`: the camera's update (r0: the camera) starts from the game's own position.
extern "C" void st_freecam_restore(NtrCpu* c) {
    const uint32_t cam = c->r[0];
    if (!g_swung.cam || cam != g_swung.cam) return;
    bool ours = true;  // (not when the game, or a loaded state, has moved it since)
    for (int i = 0; i < 3; i++) ours = ours && ntr_rd32(c, cam + kPos + 4 * i) == g_swung.placed[i];
    for (int i = 0; ours && i < 3; i++) ntr_wr32(c, cam + kPos + 4 * i, g_swung.game[i]);
    if (ours && g_swung.low) {
        for (int i = 0; i < 3; i++)
            if (ntr_rd32(c, cam + kTarget + 4 * i) == g_swung.looked[i]) ntr_wr32(c, cam + kTarget + 4 * i, g_swung.look[i]);
        ntr_wr32(c, cam + st::lowcam::kHalfLens - 2, lens_word(c, cam, g_swung.lens));
    }
    g_swung.cam = 0, g_swung.low = false;
}

// Overlay 0 0x02077E7C (BKIE) in the same function, `at`: the camera (r10) has its position for this frame.
extern "C" int st_freecam_place(NtrCpu* c) {
    const uint32_t cam = c->r[10];
    ntr::freecam::FreeCam& fc = g_state;
    if (g_lens_of == cam && detail::in_ram(cam)) {  // (the lens it has now is the game's again: the projection too)
        ntr_wr32(c, cam + st::lowcam::kDone, ~ntr_rd32(c, cam + st::lowcam::kWish));
        g_lens_of = 0;
    }
    if (!g_enabled || cam != g_play_camera || !detail::in_ram(cam)) return 0;
    float p[3], l[3], np[3];
    for (int i = 0; i < 3; i++)
        p[i] = detail::q12(ntr_rd32(c, cam + kPos + 4 * i)), l[i] = detail::q12(ntr_rd32(c, cam + kTarget + 4 * i));
    g_view = ntr::freecam::view_yaw(p, l);
    const bool was = g_following;
    g_following = ntr_rd32(c, cam + kMode) == cam + kPlayMode;
    const float moved = std::hypot(p[0] - g_last[0], p[1] - g_last[1], p[2] - g_last[2]);
    for (int i = 0; i < 3; i++) g_last[i] = p[i];
    if (was != g_following && moved > kCut) fc.cut(g_following);
    g_low_w += ((g_low_on ? 1.0f : 0.0f) - g_low_w) * 0.12f;
    if (fc.weight() < 0.002f) {
        g_low.reset();
        return 0;
    }
    int32_t m[12];  // (the game makes its own from the position)
    const float yaw = fc.yaw() * fc.weight();
    const auto peek = [c](uint32_t a) { return ntr_rd32(c, a); };
    ntr::lowcam::Vec link;
    ntr::lowcam::Shot shot{{p[0], p[1], p[2]}, {l[0], l[1], l[2]}, float(ntr_rd32(c, cam + st::lowcam::kHalfLens - 2) >> 16) * kLensUnit};
    const float low = g_low_w * fc.weight();
    const ntr::lowcam::EyeTest& eye = ntr::lowcam::eye_test();
    if ((low >= 0.002f || eye.on) && g_following && st::lowcam::link_place(peek, link) &&
        (eye.shot(link, shot) || g_low.step(shot, link, yaw, fc.height(), low, g_map.walls(peek), shot))) {
        const float look[3] = {shot.look.x, shot.look.y, shot.look.z};
        np[0] = shot.pos.x, np[1] = shot.pos.y, np[2] = shot.pos.z;
        static const bool debug = std::getenv("ST_PAD_DEBUG") != nullptr;
        static int count = 0;
        if (debug && count++ % 15 == 0)
            std::fprintf(stderr, "low camera: %.1f degrees, %.2f away, weight %.2f, %d triangles, Link %.1f %.1f %.1f\n",
                         double(g_low.view().pitch / ntr::lowcam::kDeg), double(g_low.view().dist), double(low),
                         int(g_map.walls(peek).size()), double(link.x), double(link.y), double(link.z));
        if (eye.on && eye.sky >= 0) ntr_wr32(c, 0x04000350, uint32_t(eye.sky & 0x7FFF) | 0x3F1F0000u);
        g_swung.low = true, g_swung.lens = ntr_rd32(c, cam + st::lowcam::kHalfLens - 2) >> 16, g_lens_of = cam;
        for (int i = 0; i < 3; i++) {
            g_swung.look[i] = ntr_rd32(c, cam + kTarget + 4 * i), g_swung.looked[i] = uint32_t(detail::to_q12(look[i]));
            ntr_wr32(c, cam + kTarget + 4 * i, g_swung.looked[i]);
        }
        ntr_wr32(c, cam + st::lowcam::kHalfLens - 2, lens_word(c, cam, uint32_t(std::lround(shot.half_lens / kLensUnit)) & 0xFFFF));
    } else if (!ntr::freecam::orbit(p, l, yaw, fc.height() * fc.weight(), np, m)) return 0;
    g_swung.cam = cam, g_swung.turn = uint32_t(ntr::freecam::game_angle(yaw));
    for (int i = 0; i < 3; i++) {
        g_swung.game[i] = ntr_rd32(c, cam + kPos + 4 * i), g_swung.placed[i] = uint32_t(detail::to_q12(np[i]));
        ntr_wr32(c, cam + kPos + 4 * i, g_swung.placed[i]);
    }
    return 0;
}

// Overlay 0 0x02078678 (BKIE), `after` (args[0]: the camera; r0: its angle, 16 bits signed).
extern "C" void st_freecam_angle(NtrCpu* c, const uint32_t* args) {
    if (const uint32_t turn = turn_of(args[0])) c->r[0] = uint32_t(int32_t(int16_t((c->r[0] + turn) & 0xFFFF)));
}
