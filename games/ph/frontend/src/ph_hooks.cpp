// Phantom Hourglass's hooks (frontend/config/<code>/hooks.txt): the NitroSDK routines the runtime replaces.
#include "ph_hooks.hpp"
#include "game.hpp"
#include "ph_dialogue.hpp"
#include "ph_direct.hpp"
#include "ph_pad_hooks.hpp"
#include "ph_text.hpp"

extern "C" int ph_find_exit(NtrCpu* c);  // ph_temple.cpp
extern "C" void ph_camera_update(NtrCpu* c, const uint32_t* args);  // ph_freecam.cpp
extern "C" int ph_freecam_restore(NtrCpu* c);  // ph_freecam.cpp
extern "C" void ph_freecam_aim(NtrCpu* c, const uint32_t* args);  // ph_freecam.cpp
extern "C" int ph_freecam_touch_angle(NtrCpu* c);  // ph_freecam.cpp
extern "C" int ph_freecam_point_angle(NtrCpu* c);  // ph_freecam.cpp
extern "C" int ph_freecam_angle_0_0(NtrCpu* c);  // ph_freecam.cpp
extern "C" int ph_freecam_angle_0_1(NtrCpu* c);  // ph_freecam.cpp
extern "C" int ph_freecam_angle_0_4(NtrCpu* c);  // ph_freecam.cpp
extern "C" int ph_freecam_angle_1_1(NtrCpu* c);  // ph_freecam.cpp
extern "C" int ph_freecam_angle_1_4(NtrCpu* c);  // ph_freecam.cpp
extern "C" int ph_freecam_angle_3_5(NtrCpu* c);  // ph_freecam.cpp
extern "C" int ph_freecam_screen_angle(NtrCpu* c);  // ph_freecam.cpp
extern "C" int ph_freecam_grab_angle(NtrCpu* c);  // ph_freecam.cpp
extern "C" void ph_direct_frame(NtrCpu* c);       // ph_direct.cpp
extern "C" void ph_direct_face(NtrCpu* c);
extern "C" int ph_direct_rub(NtrCpu* c);
extern "C" int ph_direct_fast(NtrCpu* c);
extern "C" int ph_direct_hands(NtrCpu* c);
extern "C" int ph_direct_angle(NtrCpu* c);
extern "C" int ph_direct_aim_world(NtrCpu* c);
extern "C" int ph_direct_speed(NtrCpu* c);
extern "C" int ph_direct_attack(NtrCpu* c);
extern "C" int ph_direct_roll(NtrCpu* c);
extern "C" int ph_direct_tap(NtrCpu* c);
extern "C" int ph_direct_throw(NtrCpu* c);
extern "C" int ph_direct_put(NtrCpu* c);
extern "C" int ph_direct_let_go(NtrCpu* c);
extern "C" int ph_direct_drag(NtrCpu* c);
extern "C" int ph_direct_away(NtrCpu* c);

#include <atomic>
#include <cstdint>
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
// The game always passes the DS's 4:3 (0x1555), and gets it: widescreen tells the geometry engine
// (third_party/CMakeLists.txt patch) that this scene is wide, and ph_squeeze widens it without changing game RAM.
// A scene of orthographic geometry only (ffcc_wide_block) stays 4:3.
extern "C" int ffcc_wide_scene;
extern "C" int ffcc_wide_block;
namespace {
std::atomic<uint32_t> g_aspect{0x1555};
bool wide_aspect(uint32_t a) { return a > 0x1555 && a < 0x4000; }
}
extern "C" void ph_perspective_aspect(NtrCpu* c) {
    const uint32_t aspect = g_aspect.load(std::memory_order_relaxed);
    if (wide_aspect(c->r[2])) c->r[2] = 0x1555;  // (a camera's own, between ph_camera_planes and ph_camera_test)
    if (c->r[2] == 0x1555 && aspect != 0x1555 && ffcc_wide_block == 0) ffcc_wide_scene = 8;
}

// Overlay 0 0x02087070 (Europe 0x020870D0): the camera builds the four side planes of its view (at this + 0x10C) from
// its field of view (this + 4) and aspect ratio (this + 8, the DS's 4:3), and tests every actor's bounding sphere
// against them (0x02088014, Europe 0x02088074): NPCs, grass, signs outside the 4:3 view are not drawn. Widescreen
// gives the camera the wide aspect while it builds its planes, so they take in the whole wide picture; the first test
// after that gives it back its 4:3 (whatever else the game works out with it is the DS's, and so are its save states).
extern "C" void ph_camera_planes(NtrCpu* c) {
    const uint32_t aspect = g_aspect.load(std::memory_order_relaxed);
    const uint32_t field = c->r[0] + 8u;
    const uint32_t cur = ntr_rd32(c, field);
    if ((cur == 0x1555u || wide_aspect(cur)) && cur != aspect) ntr_wr32(c, field, aspect);
}
extern "C" void ph_camera_test(NtrCpu* c) {
    const uint32_t field = c->r[0] + 8u;
    if (wide_aspect(ntr_rd32(c, field))) ntr_wr32(c, field, 0x1555u);
}

// ITCM 0x01FFA48C: OS_IrqHandler.
extern "C" void ph_os_irq_handler(NtrCpu* c) { ntr::nitro::irq_handler(c, A->os_irq_table, A->os_irq_handler_thread_switch); }

// The microphone's two meters (breath and loudness) while the port's blow buttons are held.
extern "C" int ph_mic_breath(NtrCpu* c) {
    static int s_held = 0;
    s_held = ntr::mic_sample_active() ? s_held + 1 : 0;
    const uint32_t meter = c->r[0];
    if (s_held < 2 || !ntr_rd8(c, meter) || int16_t(ntr_rd16(c, meter + 2)) <= 0) return 0;
    ntr_wr8(c, meter + 1, 255);
    return 1;
}
extern "C" int ph_mic_loud(NtrCpu* c) {
    const uint32_t meter = c->r[0];
    if (!ntr::mic_blow() || int16_t(ntr_rd16(c, meter)) <= 0) return 0;
    ntr_wr16(c, meter + 2, 16000);
    return 1;
}

namespace ph {

bool select_release(const std::string& game_code) {
    if (game_code == "AZEE") {
        A = &kUsa;
        padhooks::set_release(false);
        direct::set_release(false);
        set_text_release(false);
        return true;
    }
    if (game_code == "AZEP") {
        A = &kEur;
        padhooks::set_release(true);
        direct::set_release(true);
        set_text_release(true);
        return true;
    }
    return false;
}

void* find_hook(const char* name) {
    static const struct {
        const char* name;
        void* fn;
    } kHooks[] = {
        {"ph_os_irq_handler", reinterpret_cast<void*>(&ph_os_irq_handler)},
        {"ph_perspective_aspect", reinterpret_cast<void*>(&ph_perspective_aspect)},
        {"ph_camera_planes", reinterpret_cast<void*>(&ph_camera_planes)},
        {"ph_camera_test", reinterpret_cast<void*>(&ph_camera_test)},
        {"ph_camera_update", reinterpret_cast<void*>(&ph_camera_update)},
        {"ph_freecam_restore", reinterpret_cast<void*>(&ph_freecam_restore)},
        {"ph_freecam_aim", reinterpret_cast<void*>(&ph_freecam_aim)},
        {"ph_freecam_touch_angle", reinterpret_cast<void*>(&ph_freecam_touch_angle)},
        {"ph_freecam_point_angle", reinterpret_cast<void*>(&ph_freecam_point_angle)},
        {"ph_freecam_angle_0_0", reinterpret_cast<void*>(&ph_freecam_angle_0_0)},
        {"ph_freecam_angle_0_1", reinterpret_cast<void*>(&ph_freecam_angle_0_1)},
        {"ph_freecam_angle_0_4", reinterpret_cast<void*>(&ph_freecam_angle_0_4)},
        {"ph_freecam_angle_1_1", reinterpret_cast<void*>(&ph_freecam_angle_1_1)},
        {"ph_freecam_angle_1_4", reinterpret_cast<void*>(&ph_freecam_angle_1_4)},
        {"ph_freecam_angle_3_5", reinterpret_cast<void*>(&ph_freecam_angle_3_5)},
        {"ph_freecam_screen_angle", reinterpret_cast<void*>(&ph_freecam_screen_angle)},
        {"ph_freecam_grab_angle", reinterpret_cast<void*>(&ph_freecam_grab_angle)},
        {"ntr_nitro_save_context", reinterpret_cast<void*>(&ntr_nitro_save_context)},
        {"ntr_nitro_load_context", reinterpret_cast<void*>(&ntr_nitro_load_context)},
        {"ntr_nitro_init_context", reinterpret_cast<void*>(&ntr_nitro_init_context)},
        {"ph_text_obj_init", reinterpret_cast<void*>(&ph_text_obj_init)},
        {"ph_text_obj_deinit", reinterpret_cast<void*>(&ph_text_obj_deinit)},
        {"ph_text_clear", reinterpret_cast<void*>(&ph_text_clear)},
        {"ph_text_clear_area", reinterpret_cast<void*>(&ph_text_clear_area)},
        {"ph_text_draw_char", reinterpret_cast<void*>(&ph_text_draw_char)},
        {"ph_find_exit", reinterpret_cast<void*>(&ph_find_exit)},
        {"ph_text_obj_draw", reinterpret_cast<void*>(&ph_text_obj_draw)},
        {"ph_text_oam_flush", reinterpret_cast<void*>(&ph_text_oam_flush)},
        {"ph_pad_move", reinterpret_cast<void*>(&ph_pad_move)},
        {"ph_pad_slash", reinterpret_cast<void*>(&ph_pad_slash)},
        {"ph_pad_spin", reinterpret_cast<void*>(&ph_pad_spin)},
        {"ph_pad_roll", reinterpret_cast<void*>(&ph_pad_roll)},
        {"ph_pad_interact", reinterpret_cast<void*>(&ph_pad_interact)},
        {"ph_pad_dialog", reinterpret_cast<void*>(&ph_pad_dialog)},
        {"ph_rub_clash", reinterpret_cast<void*>(&ph_rub_clash)},
        {"ph_shop_ware", reinterpret_cast<void*>(&ph_shop_ware)},
        {"ph_pad_push", reinterpret_cast<void*>(&ph_pad_push)},
        {"ph_pad_push_hold", reinterpret_cast<void*>(&ph_pad_push_hold)},
        {"ph_pad_lever", reinterpret_cast<void*>(&ph_pad_lever)},
        {"ph_pad_lever_hold", reinterpret_cast<void*>(&ph_pad_lever_hold)},
        {"ph_keys_read", reinterpret_cast<void*>(&ph_keys_read)},
        {"ph_keys_screens_load", reinterpret_cast<void*>(&ph_keys_screens_load)},
        {"ph_keys_screens_down", reinterpret_cast<void*>(&ph_keys_screens_down)},
        {"ph_keys_screens_left", reinterpret_cast<void*>(&ph_keys_screens_left)},
        {"ph_keys_collection_load", reinterpret_cast<void*>(&ph_keys_collection_load)},
        {"ph_keys_collection", reinterpret_cast<void*>(&ph_keys_collection)},
        {"ph_keys_screens2_load", reinterpret_cast<void*>(&ph_keys_screens2_load)},
        {"ph_keys_screens2_right", reinterpret_cast<void*>(&ph_keys_screens2_right)},
        {"ph_bmg_load", reinterpret_cast<void*>(&ph_bmg_load)},
        {"ph_bmg_entry", reinterpret_cast<void*>(&ph_bmg_entry)},
        {"ph_mic_breath", reinterpret_cast<void*>(&ph_mic_breath)},
        {"ph_mic_loud", reinterpret_cast<void*>(&ph_mic_loud)},
        {"ph_direct_frame", reinterpret_cast<void*>(&ph_direct_frame)},
        {"ph_direct_face", reinterpret_cast<void*>(&ph_direct_face)},
        {"ph_direct_rub", reinterpret_cast<void*>(&ph_direct_rub)},
        {"ph_direct_fast", reinterpret_cast<void*>(&ph_direct_fast)},
        {"ph_direct_hands", reinterpret_cast<void*>(&ph_direct_hands)},
        {"ph_direct_angle", reinterpret_cast<void*>(&ph_direct_angle)},
        {"ph_direct_aim_world", reinterpret_cast<void*>(&ph_direct_aim_world)},
        {"ph_direct_speed", reinterpret_cast<void*>(&ph_direct_speed)},
        {"ph_direct_attack", reinterpret_cast<void*>(&ph_direct_attack)},
        {"ph_direct_roll", reinterpret_cast<void*>(&ph_direct_roll)},
        {"ph_direct_tap", reinterpret_cast<void*>(&ph_direct_tap)},
        {"ph_direct_throw", reinterpret_cast<void*>(&ph_direct_throw)},
        {"ph_direct_put", reinterpret_cast<void*>(&ph_direct_put)},
        {"ph_direct_let_go", reinterpret_cast<void*>(&ph_direct_let_go)},
        {"ph_direct_drag", reinterpret_cast<void*>(&ph_direct_drag)},
        {"ph_direct_away", reinterpret_cast<void*>(&ph_direct_away)},
    };
    for (const auto& h : kHooks)
        if (std::strcmp(h.name, name) == 0) return h.fn;
    return nullptr;
}

void set_wide_extra(int extra) {
    g_aspect = extra > 0 ? uint32_t(((256 + 2 * extra) * 4096 + 96) / 192) : 0x1555u;
}

}  // namespace ph

// ntr::game (game.hpp): the hooks, by name.
void* ntr::game::find_hook(const char* name) { return ph::find_hook(name); }
