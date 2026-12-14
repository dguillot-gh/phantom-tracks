// Spirit Tracks's free camera (st_freecam.hpp).
#include "st_freecam.hpp"

#include <atomic>

#include "ntr/recomp.h"

namespace st::freecam {

namespace {
ntr::freecam::FreeCam g_state;
bool g_enabled = false;
std::atomic<uint32_t> g_play_camera{0};
float g_applied = 0;
// The camera swung now: what the game had in it, to put back after the 3D engine took it.
struct Swung {
    uint32_t cam = 0;  // (0: none)
    bool live = false;  // between the two hooks
    uint32_t pos[3] = {}, matrix[12] = {}, placed[3] = {};
} g_swung;
}  // namespace

ntr::freecam::FreeCam& state() { return g_state; }
void set_enabled(bool on) { g_enabled = on; }
bool enabled() { return g_enabled; }
void note_play_camera(uint32_t camera) { g_play_camera.store(camera); }
uint32_t play_camera() { return g_play_camera.load(); }
float applied_yaw() { return g_enabled ? g_applied : 0.0f; }

uint32_t stick_turn(uint32_t camera) {
    const float yaw = applied_yaw();
    if (yaw == 0 || camera == 0 || camera != g_swung.cam) return 0;
    return uint32_t(ntr::freecam::game_angle(yaw));
}

}  // namespace st::freecam

using namespace st::freecam;
namespace detail = ntr::freecam::detail;

// Overlay 0 0x02076674 (BKIE), `before`: the camera (r0) is about to go to the 3D engine. The play camera, eased in,
// is swung round the point it looks at: its position and its view matrix (the up stays the world's).
extern "C" void st_freecam_apply_before(NtrCpu* c) {
    const uint32_t cam = c->r[0];
    g_swung.live = false;
    const ntr::freecam::FreeCam& fc = g_state;
    if (!g_enabled || !detail::in_ram(cam) || cam != g_play_camera.load() || fc.weight() < 0.002f) {
        if (cam == g_swung.cam || !g_enabled) g_applied = 0, g_swung.cam = 0;
        return;
    }
    float p[3], l[3], np[3];
    for (int i = 0; i < 3; i++)
        p[i] = detail::q12(ntr_rd32(c, cam + kPos + 4 * i)), l[i] = detail::q12(ntr_rd32(c, cam + kTarget + 4 * i));
    int32_t m[12];
    const float yaw = fc.yaw() * fc.weight();
    if (!ntr::freecam::orbit(p, l, yaw, fc.height() * fc.weight(), np, m)) {
        g_applied = 0, g_swung.cam = 0;
        return;
    }
    g_swung.cam = cam, g_swung.live = true, g_applied = yaw;
    for (int i = 0; i < 3; i++) {
        g_swung.pos[i] = ntr_rd32(c, cam + kPos + 4 * i), g_swung.placed[i] = uint32_t(detail::to_q12(np[i]));
        ntr_wr32(c, cam + kPos + 4 * i, g_swung.placed[i]);
    }
    for (int k = 0; k < 12; k++) {
        g_swung.matrix[k] = ntr_rd32(c, cam + kMatrix + 4 * k);
        ntr_wr32(c, cam + kMatrix + 4 * k, uint32_t(m[k]));
    }
}

// The same function, `after` (args[0]: the camera): the game's own position and matrix go back, so its camera code
// goes on from its own view (a controller that started from the turned one would add the turn to itself).
extern "C" void st_freecam_apply_after(NtrCpu* c, const uint32_t* args) {
    if (!g_swung.live || args[0] != g_swung.cam) return;
    g_swung.live = false;
    const uint32_t cam = g_swung.cam;
    bool ours = true;  // (not when the game moved it meanwhile)
    for (int i = 0; i < 3; i++) ours = ours && ntr_rd32(c, cam + kPos + 4 * i) == g_swung.placed[i];
    if (!ours) return;
    for (int i = 0; i < 3; i++) ntr_wr32(c, cam + kPos + 4 * i, g_swung.pos[i]);
    for (int k = 0; k < 12; k++) ntr_wr32(c, cam + kMatrix + 4 * k, g_swung.matrix[k]);
}
