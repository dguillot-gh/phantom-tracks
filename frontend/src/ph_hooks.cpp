// Phantom Hourglass's hooks (frontend/config/<code>/hooks.txt): the NitroSDK routines the runtime replaces.
#include "ph_hooks.hpp"
#include "ph_text.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "ntr/nitro.h"
#include "ntr/recomp.h"
#include "ntr/runtime.hpp"

namespace {
// AZEE (USA) and AZEP (Europe). The decomp (zeldaret/ph) leaves these unnamed; each was matched by its instructions.
struct Addresses {
    uint32_t os_irq_table;                  // OS_IRQTable (DTCM): the literal OS_IrqHandler loads
    uint32_t os_irq_handler_thread_switch;  // OS_IrqHandler_ThreadSwitch (ITCM): the LR OS_IrqHandler sets
};
constexpr Addresses kUsa = {0x027E0014, 0x01FFA4E4};
constexpr Addresses kEur = {0x027E0014, 0x01FFA4E4};
const Addresses* A = &kUsa;
}  // namespace

// Main 0x02005BFC: G3i_PerspectiveW_ (r0, r1 = sin and cos of half the field of view, r2 = the aspect ratio, 4.12).
// The game always passes the DS's 4:3 (0x1555): widescreen gives the wide one instead, and tells the geometry engine
// (third_party/CMakeLists.txt patch) that this scene is wide. A scene of orthographic geometry only (ffcc_wide_block)
// stays 4:3.
extern "C" int ffcc_wide_scene;
extern "C" int ffcc_wide_block;
namespace {
std::atomic<uint32_t> g_aspect{0x1555};
std::atomic<bool> g_pure_single_screen{false};
std::atomic<int> g_cull_extra{0};      // extra DS columns per side for map tile bounds unprojection
std::atomic<int> g_cull_k_fx{4096};    // 4.12 horizontal frustum ratio for camera plane rotation (4096 = 1.0)
thread_local int g_in_map_bounds = 0;

bool in_main_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
}
extern "C" void ph_perspective_aspect(NtrCpu* c) {
    const uint32_t aspect = g_aspect.load(std::memory_order_relaxed);
    const bool pure = g_pure_single_screen.load(std::memory_order_relaxed);
    if (c->r[2] == 0x1555 && aspect != 0x1555 && ffcc_wide_block == 0) {
        c->r[2] = aspect;
        if (aspect > 0x1555 || pure) ffcc_wide_scene = 8;
    }
}

// Overworld map tile bounds (ov000:0208a404 / AZEP 0208a464) -> screen-to-world corner unprojection (itcm:01ffb7ec).
// Reference: LinkFarore's PH-PC-Recomp (runtime/src/hle_wide.c). While computing map tile bounds, push the left/right
// corner X inputs outward to -ext / (255 + ext) with +10% safety margin in Pure Single-Screen Mode so tiles and props
// never pop in late at wide viewport edges.
extern "C" void ph_map_view_bounds(NtrCpu* c, NtrFunc orig) {
    g_in_map_bounds++;
    orig(c);
    g_in_map_bounds--;
}

extern "C" void ph_screen_to_world(NtrCpu* c, NtrFunc orig) {
    const int ext = g_cull_extra.load(std::memory_order_relaxed);
    if (g_in_map_bounds > 0 && ext > 0 && ffcc_wide_block == 0) {
        const int32_t x = int32_t(c->r[0]);
        if (x == 0) c->r[0] = uint32_t(-ext);
        else if (x == 0xFF) c->r[0] = uint32_t(0xFF + ext);
    }
    orig(c);
}

// Actor sphere-vs-camera-planes culling (ov000:02087070 / AZEP 020870d0, planes stored in camera space at cam + 0x10C
// as four {nx, ny, nz, d} entries: top, bottom, left, right). Reference: LinkFarore's PH-PC-Recomp
// (runtime/src/assist.c, hle_camera_planes). Rotate the two side planes outward to match the live aspect ratio (+10%
// safety margin in Pure Single-Screen Mode) without modifying cam + 8 so touch unprojection stays exact.
extern "C" void ph_camera_planes(NtrCpu* c, NtrFunc orig) {
    const uint32_t cam = c->r[0];
    orig(c);
    const int k_fx = g_cull_k_fx.load(std::memory_order_relaxed);
    if (k_fx <= 4100 || ffcc_wide_block != 0 || !in_main_ram(cam)) return;
    const float k = float(k_fx) / 4096.0f;
    for (int p = 0; p < 2; p++) {
        const uint32_t a = cam + 0x10Cu + 16u * uint32_t(2 + p);
        const int32_t nx = int32_t(ntr_rd32(c, a));
        const int32_t ny = int32_t(ntr_rd32(c, a + 4u));
        const int32_t nz = int32_t(ntr_rd32(c, a + 8u));
        if (ny != 0 || nz >= 0 || nx == 0) return;  // unexpected plane layout
        const float t = (float(-nz) / float(std::abs(nx))) * k;
        const float cs = 4096.0f / std::sqrt(1.0f + t * t);
        ntr_wr32(c, a, uint32_t(int32_t(std::lround(nx > 0 ? cs : -cs))));
        ntr_wr32(c, a + 8u, uint32_t(int32_t(std::lround(-t * cs))));
    }
}

// ITCM 0x01FFA48C: OS_IrqHandler.
extern "C" void ph_os_irq_handler(NtrCpu* c) { ntr::nitro::irq_handler(c, A->os_irq_table, A->os_irq_handler_thread_switch); }

namespace ph {

bool select_release(const std::string& game_code) {
    if (game_code == "AZEE") {
        A = &kUsa;
        return true;
    }
    if (game_code == "AZEP") {
        A = &kEur;
        return true;
    }
    return false;
}

SceneInfo query_scene(const ntr::Runtime& rt) {
    // Verified DTCM addresses from PH-PC-Recomp (runtime/src/gamestate.c / LinkFarore):
    // gGame = 0x027E0618 (1: startup/opening/title, 2: adventure, 3: file select),
    // gMessage = 0x027E0C68 (+4: halted), gUiMode = 0x027E077C (4: map, 44: sea chart), gTitleObj = 0x027E0E20.
    SceneInfo s;
    const uint32_t mode = rt.peek32(0x027E0618u);
    if (mode == 1u) s.kind = SceneKind::OpeningOrTitle;
    else if (mode == 3u) s.kind = SceneKind::FileSelect;
    else s.kind = SceneKind::Field;
    s.msg_halted = (rt.peek32(0x027E0C68u + 4u) & 0xFFu) != 0;
    const uint32_t ui = rt.peek32(0x027E077Cu);
    s.map_ui = (ui == 4u || ui == 44u || ui == 34u || ui == 13u);
    s.title_obj = in_main_ram(rt.peek32(0x027E0E20u));
    return s;
}

void* find_hook(const char* name) {
    static const struct {
        const char* name;
        void* fn;
    } kHooks[] = {
        {"ph_os_irq_handler", reinterpret_cast<void*>(&ph_os_irq_handler)},
        {"ph_perspective_aspect", reinterpret_cast<void*>(&ph_perspective_aspect)},
        {"ph_map_view_bounds", reinterpret_cast<void*>(&ph_map_view_bounds)},
        {"ph_screen_to_world", reinterpret_cast<void*>(&ph_screen_to_world)},
        {"ph_camera_planes", reinterpret_cast<void*>(&ph_camera_planes)},
        {"ntr_nitro_save_context", reinterpret_cast<void*>(&ntr_nitro_save_context)},
        {"ntr_nitro_load_context", reinterpret_cast<void*>(&ntr_nitro_load_context)},
        {"ntr_nitro_init_context", reinterpret_cast<void*>(&ntr_nitro_init_context)},
        {"ph_text_obj_init", reinterpret_cast<void*>(&ph_text_obj_init)},
        {"ph_text_obj_deinit", reinterpret_cast<void*>(&ph_text_obj_deinit)},
        {"ph_text_clear", reinterpret_cast<void*>(&ph_text_clear)},
        {"ph_text_clear_area", reinterpret_cast<void*>(&ph_text_clear_area)},
        {"ph_text_draw_char", reinterpret_cast<void*>(&ph_text_draw_char)},
        {"ph_text_obj_draw", reinterpret_cast<void*>(&ph_text_obj_draw)},
        {"ph_text_oam_flush", reinterpret_cast<void*>(&ph_text_oam_flush)},
    };
    for (const auto& h : kHooks)
        if (std::strcmp(h.name, name) == 0) return h.fn;
    return nullptr;
}

void set_wide_extra(int extra) {
    if (g_pure_single_screen.load(std::memory_order_relaxed)) return;
    const int clamped = std::max(0, extra);
    g_aspect = clamped > 0 ? uint32_t(((256 + 2 * clamped) * 4096 + 96) / 192) : 0x1555u;
    g_cull_extra.store(clamped, std::memory_order_relaxed);
    const float k = clamped > 0 ? float(256 + 2 * clamped) / 256.0f : 1.0f;
    g_cull_k_fx.store(int(std::lround(k * 4096.0f)), std::memory_order_relaxed);
}

void set_pure_single_screen(bool enabled, float aspect) {
    g_pure_single_screen.store(enabled, std::memory_order_relaxed);
    if (!enabled) {
        g_aspect.store(0x1555u, std::memory_order_relaxed);
        g_cull_extra.store(0, std::memory_order_relaxed);
        g_cull_k_fx.store(4096, std::memory_order_relaxed);
        return;
    }
    const float safe_aspect = std::clamp(aspect > 0.0f ? aspect : (4.0f / 3.0f), 0.35f, 4.5f);
    // Hor+ scaling: G3i_PerspectiveW_ computes mtx[0][0] = mtx[1][1] / aspect, scaling X by (4/3) / aspect while
    // keeping vertical FOV (mtx[1][1]) unchanged.
    const uint32_t fx = uint32_t(std::lround(safe_aspect * 4096.0f));
    g_aspect.store(fx > 0 ? fx : 0x1555u, std::memory_order_relaxed);
    // Match CPU map-tile bounds and camera-plane culling to the live aspect ratio + 10% safety margin.
    const float wide_ratio = std::max(1.0f, safe_aspect / (4.0f / 3.0f));
    const float k = wide_ratio * 1.10f;
    g_cull_k_fx.store(int(std::lround(k * 4096.0f)), std::memory_order_relaxed);
    g_cull_extra.store(std::clamp(int(std::ceil(128.0f * (k - 1.0f))), 0, 640), std::memory_order_relaxed);
}

}  // namespace ph
