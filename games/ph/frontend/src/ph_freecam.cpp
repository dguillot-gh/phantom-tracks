// The free camera (ph_freecam.hpp). Ported from LinkFarore's PH-PC-Recomp (commit 4797c2a), runtime/src/assist.c.
#include "ph_freecam.hpp"

#include <cmath>

#include "low_camera.hpp"
#include "ntr/recomp.h"

namespace ph::freecam {

namespace {
FreeCam g_state = [] {
    FreeCam fc;
    fc.set_item_ctrl(kItemCtrl);  // (an item held ready: play's too)
    return fc;
}();
bool g_enabled = false;
float g_applied = 0;  // the turn on the active camera (applied_yaw)
float g_view = 0;     // the game's own view, before the turn (game_view_yaw)
// The last camera swung: the position the game gave it, and the one put in its place.
struct Swung {
    uint32_t cam = 0, game[3] = {}, placed[3] = {};
} g_swung;
}  // namespace

FreeCam& state() { return g_state; }
void set_enabled(bool on) { g_enabled = on; }
bool enabled() { return g_enabled; }
float applied_yaw() { return g_enabled ? g_applied : 0.0f; }
float game_view_yaw() { return g_view; }

}  // namespace ph::freecam

// The game's own camera code on entry (r0: the camera; AZEE, overlay 0): its step (0x02086D48), its update (0x02087040)
// and another controller starting (0x02087B18, 0x0208765C, 0x020877F0). The position the game gave it goes back in: a
// controller takes its angle from where the camera is (13, when an item comes out), so it would else start at the swung
// position, and the turn would be added to itself, again at each change.
extern "C" int ph_freecam_restore(NtrCpu* c) {
    using ph::freecam::g_swung;
    const uint32_t cam = c->r[0];
    if (!g_swung.cam || cam != g_swung.cam) return 0;
    bool ours = true;  // (not when the game, or a loaded state, has moved it since)
    for (int i = 0; i < 3; i++) ours = ours && ntr_rd32(c, cam + 0x260 + 4 * i) == g_swung.placed[i];
    for (int i = 0; ours && i < 3; i++) ntr_wr32(c, cam + 0x260 + 4 * i, g_swung.game[i]);
    return 0;
}

// Overlay 0 0x02087040 (AZEE): the camera's update, after it ran (args[0]: the camera).
extern "C" void ph_camera_update(NtrCpu* c, const uint32_t* args) {
    using namespace ph::freecam;
    const FreeCam& fc = g_state;
    const uint32_t cam = args[0];
    if (!g_enabled || !detail::in_ram(cam)) return;
    const Peek peek = [c](uint32_t a) { return ntr_rd32(c, a); };
    if (cam != active_camera(peek)) return;
    g_applied = 0, g_swung.cam = 0;
    if (fc.weight() < 0.002f) return;
    // only the controllers that ran in play (a scene that hands the camera to another, a cutscene's, is left as the
    // game frames it)
    if (!fc.of_play(ntr_rd32(c, cam + 0x160))) return;
    float p[3], l[3], np[3];
    for (int i = 0; i < 3; i++)
        p[i] = detail::q12(ntr_rd32(c, cam + 0x260 + 4 * i)), l[i] = detail::q12(ntr_rd32(c, cam + 0x26C + 4 * i));
    g_view = ntr::freecam::view_yaw(p, l);
    int32_t m[12];
    const float yaw = fc.yaw() * fc.weight();
    const ntr::lowcam::EyeTest& eye = ntr::lowcam::eye_test();  // (TRIAL ONLY: test pictures; nothing without PT_EYE_VIEW)
    ntr::lowcam::Shot shot;
    const auto at = [&](uint32_t a) { return detail::q12(ntr_rd32(c, a)); };
    if (eye.shot({at(0x027E0F94), at(0x027E0F98), at(0x027E0F9C)}, shot) && ntr::lowcam::matrix(shot, m)) {
        np[0] = shot.pos.x, np[1] = shot.pos.y, np[2] = shot.pos.z;
        ntr_wr32(c, cam + 4, uint32_t(std::lround(shot.half_lens * 65536.0f / 6.2831853f)));  // (stays: the pictures end there)
        ntr_wr32(c, cam + 0x26C, uint32_t(detail::to_q12(shot.look.x))), ntr_wr32(c, cam + 0x270, uint32_t(detail::to_q12(shot.look.y)));
        ntr_wr32(c, cam + 0x274, uint32_t(detail::to_q12(shot.look.z)));
    } else if (!orbit(p, l, yaw, fc.height() * fc.weight(), np, m)) return;
    g_applied = yaw;
    for (int k = 0; k < 12; k++) ntr_wr32(c, cam + 0x1C + 4 * k, uint32_t(m[k]));
    g_swung.cam = cam;
    for (int i = 0; i < 3; i++) {
        g_swung.game[i] = ntr_rd32(c, cam + 0x260 + 4 * i), g_swung.placed[i] = uint32_t(detail::to_q12(np[i]));
        ntr_wr32(c, cam + 0x260 + 4 * i, g_swung.placed[i]);
    }
}

// ldrsh rN, [rB, #0x26] (rB: the camera + 0x200), the camera's angle: the free camera's turn goes with it.
static int load_camera_angle(NtrCpu* c, int reg, int base = 0) {
    const float yaw = ph::freecam::applied_yaw();
    if (yaw == 0 || c->r[base] != ph::freecam::g_swung.cam + 0x200) return 0;  // (the other screen's camera is not turned)
    const int angle = int(ntr_rd16(c, c->r[base] + 0x26)) + ph::freecam::game_angle(yaw);
    c->r[reg] = uint32_t(int32_t(int16_t(angle & 0xFFFF)));
    return 1;
}

// Overlay 0 0x020B7BA4 (AZEE), PlayerControl's touch: the game adds the angle to the stylus's way from Link on the screen.
extern "C" int ph_freecam_touch_angle(NtrCpu* c) { return load_camera_angle(c, 5); }

// Main 0x0202B988 and 0x0202B998 (AZEE), a touch on a point of the world (someone to talk to, a thing to lift)? The area
// it takes is laid out square to the camera: without the turn it shrinks to nothing a quarter turn round.
extern "C" int ph_freecam_point_angle(NtrCpu* c) { return load_camera_angle(c, 0); }

// The same wherever else the game reads it (hooks.txt): ph_freecam_angle_<rB>_<rN>.
extern "C" int ph_freecam_angle_0_0(NtrCpu* c) { return load_camera_angle(c, 0, 0); }
extern "C" int ph_freecam_angle_0_1(NtrCpu* c) { return load_camera_angle(c, 1, 0); }
extern "C" int ph_freecam_angle_0_4(NtrCpu* c) { return load_camera_angle(c, 4, 0); }
extern "C" int ph_freecam_angle_1_1(NtrCpu* c) { return load_camera_angle(c, 1, 1); }
extern "C" int ph_freecam_angle_1_4(NtrCpu* c) { return load_camera_angle(c, 4, 1); }
extern "C" int ph_freecam_angle_3_5(NtrCpu* c) { return load_camera_angle(c, 5, 3); }

// r0: an angle the stylus moved at on the screen, next to be held against one of the world (which side of Link a sword
// swing goes to) or used as one.
extern "C" int ph_freecam_screen_angle(NtrCpu* c) {
    c->r[0] += uint32_t(ph::freecam::game_angle(ph::freecam::applied_yaw()));
    return 0;
}

// Overlay 0 0x020B0718 (AZEE), on entry (r2: the way Link faces in the world): is the stylus before or behind him on the
// screen, with a block or a lever in his hands? There he faces the other way round by the camera's turn.
extern "C" int ph_freecam_grab_angle(NtrCpu* c) {
    c->r[2] = uint32_t(c->r[2] - ph::freecam::game_angle(ph::freecam::applied_yaw())) & 0xFFFF;
    return 0;
}

// Overlay 0 0x020B0D88 (AZEE), PlayerControl's aim with an item held ready, after it ran (args[1]: where it wrote it; r0:
// it did): the stylus's way from the middle of the screen, taken for the world's as it is. The view moves that way, and
// the bow, the grappling hook and the boomerang use it: with the camera turned it has to turn too.
extern "C" void ph_freecam_aim(NtrCpu* c, const uint32_t* args) {
    const float yaw = ph::freecam::applied_yaw();
    if (yaw == 0 || c->r[0] == 0) return;
    float x = ph::freecam::detail::q12(ntr_rd32(c, args[1])), z = ph::freecam::detail::q12(ntr_rd32(c, args[1] + 8));
    ph::freecam::turn_stick(x, z, yaw);
    ntr_wr32(c, args[1], uint32_t(ph::freecam::detail::to_q12(x)));
    ntr_wr32(c, args[1] + 8, uint32_t(ph::freecam::detail::to_q12(z)));
}
