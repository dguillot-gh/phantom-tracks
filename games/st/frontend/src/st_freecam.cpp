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
ntr::shoulder::Aim g_shoulder;
ntr::eyes::Aim g_eyes;
bool g_enabled = false;
uint32_t g_play_camera = 0;
bool g_following = true;
float g_last[3] = {};           // where the game had it at its last update
constexpr float kCut = 3.0f;    // (moved farther than this in one update: the game cut to another view)
// The camera swung: the position the game gave it, the one put in its place, and the turn.
struct Swung {
    uint32_t cam = 0, game[3] = {}, placed[3] = {}, turn = 0;  // (cam 0: none)
    bool low = false;                          // ...and for the shoulder view where it looks, and its lens
    uint32_t look[3] = {}, looked[3] = {}, lens = 0;
} g_swung;
st::lowcam::Map g_map;
bool g_arena = false;  // (set_arena)
uint32_t g_lens_of = 0;  // the camera whose projection is ours
constexpr uint32_t kClearColor = 0x04000350;
bool g_sky_may = false;
uint32_t g_back_now = 0;       // what the last picture had behind everything...
uint32_t g_back = 0, g_sky = 0;  // ...and the game's own while it is ours (g_sky: what we wrote; 0: nothing)

// A plain sky, as far in as the view is, where the game has black; the game's own again after.
void sky(NtrCpu* c, float w) {
    if (!g_sky) {
        if (!g_sky_may || w <= 0 || (g_back_now & 0x7FFF)) return;
        g_back = g_back_now;
    }
    if (w > 0 && g_sky_may) {
        const auto part = [w](int v) { return uint32_t(std::lround(float(v) * w)); };
        g_sky = (g_back & ~0x001F7FFFu) | 0x001F0000u | part(18) | part(27) << 5 | part(31) << 10;
        ntr_wr32(c, kClearColor, g_sky);
        return;
    }
    // (not when the game has set another meanwhile: another map)
    if ((g_back_now & 0x7FFF) == 0 || (g_back_now >> 10 & 31) >= (g_back_now & 31)) ntr_wr32(c, kClearColor, g_back);
    g_sky = 0;
}

constexpr float kLensUnit = 6.2831853f / 65536.0f;

uint32_t lens_word(NtrCpu* c, uint32_t cam, uint32_t lens) {  // (the halfword at +0xCA, in its word)
    return (ntr_rd32(c, cam + st::lowcam::kHalfLens - 2) & 0xFFFFu) | lens << 16;
}
}  // namespace

ntr::freecam::FreeCam& state() { return g_state; }
ntr::shoulder::Aim& shoulder() { return g_shoulder; }
ntr::eyes::Aim& eyes() { return g_eyes; }
void set_sky(bool may, uint32_t back) { g_sky_may = may, g_back_now = back; }
void set_arena(bool on) { g_arena = on; }
void set_enabled(bool on) {
    g_enabled = on;
    if (!on) g_following = true;
}
bool enabled() { return g_enabled; }
void note_play_camera(uint32_t camera) { g_play_camera = camera; }
uint32_t play_camera() { return g_play_camera; }
bool following() { return g_following; }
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
    const bool was = g_following;
    g_following = ntr_rd32(c, cam + kMode) == cam + kPlayMode;
    const float moved = std::hypot(p[0] - g_last[0], p[1] - g_last[1], p[2] - g_last[2]);
    for (int i = 0; i < 3; i++) g_last[i] = p[i];
    if (was != g_following && moved > kCut) {
        fc.cut(g_following);
        g_shoulder.reset(), g_eyes.reset();
    }
    sky(c, g_eyes.busy() ? g_eyes.weight() : 0);
    int32_t m[12];  // (the game makes its own from the position)
    float yaw = 0.0f;
    g_shoulder.set_base(std::atan2(p[0] - l[0], p[2] - l[2]));
    const auto peek = [c](uint32_t a) { return ntr_rd32(c, a); };
    ntr::lowcam::Vec link;
    if ((g_shoulder.busy() || g_eyes.busy()) && st::lowcam::link_place(peek, link)) {
        const uint32_t lens = ntr_rd32(c, cam + st::lowcam::kHalfLens - 2) >> 16;
        ntr::lowcam::Shot own{{p[0], p[1], p[2]}, {l[0], l[1], l[2]}, float(lens) * kLensUnit};
        const bool eyes = g_eyes.busy();
        const float turned = eyes ? fc.yaw() * fc.weight() : 0;  // (the shoulder aim turns from the game's own by itself)
        if (ntr::freecam::orbit(p, l, turned, fc.height() * fc.weight(), np, m)) own.pos = {np[0], np[1], np[2]};
        const ntr::lowcam::Shot shot = eyes ? g_eyes.shot(own, link) : g_shoulder.shot(own, link, g_map.walls(peek, g_arena));
        yaw = eyes ? turned + g_eyes.turn() : g_shoulder.turn();
        np[0] = shot.pos.x, np[1] = shot.pos.y, np[2] = shot.pos.z;
        const float look[3] = {shot.look.x, shot.look.y, shot.look.z};
        g_swung.low = true, g_swung.lens = lens, g_lens_of = cam;
        for (int i = 0; i < 3; i++) {
            g_swung.look[i] = ntr_rd32(c, cam + kTarget + 4 * i), g_swung.looked[i] = uint32_t(detail::to_q12(look[i]));
            ntr_wr32(c, cam + kTarget + 4 * i, g_swung.looked[i]);
        }
        ntr_wr32(c, cam + st::lowcam::kHalfLens - 2, lens_word(c, cam, uint32_t(std::lround(shot.half_lens / kLensUnit)) & 0xFFFF));
    } else {
        if (fc.weight() < 0.002f) return 0;
        yaw = fc.yaw() * fc.weight();
        if (!ntr::freecam::orbit(p, l, yaw, fc.height() * fc.weight(), np, m)) return 0;
    }
    g_swung.cam = cam, g_swung.turn = uint32_t(ntr::freecam::game_angle(yaw));
    for (int i = 0; i < 3; i++) {
        g_swung.game[i] = ntr_rd32(c, cam + kPos + 4 * i), g_swung.placed[i] = uint32_t(detail::to_q12(np[i]));
        ntr_wr32(c, cam + kPos + 4 * i, g_swung.placed[i]);
    }
    return 0;
}

// Overlay 31 0x020EC1B4 (ActorUnkZLSL::vfunc_2C: draws Zelda's spirit beside Link), `instead`: not drawn while the
// over-shoulder aim has the view, where she floats between it and Link. Only her picture: she herself goes on as ever.
extern "C" int st_companion_draw(NtrCpu*) {
    return st::freecam::shoulder().weight() > 0.3f || st::freecam::eyes().weight() > 0.05f;
}

// Overlay 17 0x020BDD64 (PlayerLinkActor::func_ov017_020bdd84: draws Link and what he holds), `instead`: not drawn once the
// camera goes into his head.
extern "C" int st_link_draw(NtrCpu*) { return st::freecam::eyes().hides_link(); }

// Overlay 31 0x020F1A44 (ActorShotArrow::func_ov031_020f1a64: an arrow let go; args[0]: it), `after`. The game gives it a
// speed along the ground (+0x1C) and none up or down. Shot through Link's eyes it goes where he looks, as fast; the game
// then moves it and sees what it hits by that speed, height and all.
extern "C" void st_arrow_shot(NtrCpu* c, const uint32_t* args) {
    const ntr::eyes::Aim& eyes = st::freecam::eyes();
    const uint32_t a = args[0];
    const auto peek = [c](uint32_t at) { return ntr_rd32(c, at); };
    ntr::lowcam::Vec link;
    if (!eyes.on() || eyes.weight() < 0.9f || !detail::in_ram(a) || !st::lowcam::link_place(peek, link)) return;
    const ntr::lowcam::Vec at{detail::q12(peek(a + 4)), detail::q12(peek(a + 8)), detail::q12(peek(a + 12))};
    const float speed = std::hypot(detail::q12(peek(a + 0x1C)), detail::q12(peek(a + 0x24)));
    const ntr::lowcam::Vec d = at - link;
    if (dot(d, d) > 4.0f || speed < 0.05f) return;  // (somebody else's)
    const ntr::eyes::Flight f = ntr::eyes::flight(g_map.walls(peek, g_arena), eyes.eye(link), eyes.dir(), speed);
    const float from[3] = {f.from.x, f.from.y, f.from.z}, v[3] = {f.speed.x, f.speed.y, f.speed.z};
    for (uint32_t i = 0; i < 3; i++) {
        ntr_wr32(c, a + 4 + 4 * i, uint32_t(detail::to_q12(from[i])));
        ntr_wr32(c, a + 0x10 + 4 * i, uint32_t(detail::to_q12(from[i])));  // (where it was before)
        ntr_wr32(c, a + 0x1C + 4 * i, uint32_t(detail::to_q12(v[i])));
    }
    // (drawn along its flight: round, and tipped; a tip above 0 is nose down, as the game has it in the ground)
    ntr_wr16(c, a + 0x28, uint32_t(ntr::freecam::game_angle(std::atan2(v[0], v[2]))) & 0xFFFFu);
    ntr_wr16(c, a + 0x174, uint32_t(ntr::freecam::game_angle(-std::atan2(v[1], std::hypot(v[0], v[2])))) & 0xFFFFu);
    static const bool debug = std::getenv("ST_PAD_DEBUG") != nullptr;
    if (debug)
        std::fprintf(stderr, "eyes: arrow %08x from %.2f %.2f %.2f, speed %.3f %.3f %.3f, looking %.0f round and %.0f up\n", a,
                     double(from[0]), double(from[1]), double(from[2]), double(v[0]), double(v[1]), double(v[2]),
                     double(eyes.way() / ntr::eyes::kDeg), double(eyes.up() / ntr::eyes::kDeg));
}

// Overlay 0 0x02078678 (BKIE), `after` (args[0]: the camera; r0: its angle, 16 bits signed).
extern "C" void st_freecam_angle(NtrCpu* c, const uint32_t* args) {
    if (const uint32_t turn = turn_of(args[0])) c->r[0] = uint32_t(int32_t(int16_t((c->r[0] + turn) & 0xFFFF)));
}
