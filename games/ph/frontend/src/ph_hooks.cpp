// Phantom Hourglass's hooks (frontend/config/<code>/hooks.txt): the NitroSDK routines the runtime replaces.
#include "ph_hooks.hpp"
#include "ph_clock.hpp"
#include "ph_freecam.hpp"
#include "game.hpp"
#include "ph_dialogue.hpp"
#include "ph_fog.hpp"
#include "ph_hero_mode.hpp"
#include "ph_pad_hooks.hpp"
#include "ph_sea_calls.hpp"
#include "ph_text.hpp"
#include "ph_warp.hpp"
#include "text_speed.hpp"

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
extern "C" void ph_chu_steer(NtrCpu* c);  // ph_chu_drive.cpp
extern "C" void ph_slate_update(NtrCpu* c);  // ph_fast_travel_hooks.cpp
extern "C" int ph_slate_frog(NtrCpu* c);  // ph_fast_travel_hooks.cpp

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "ntr/nitro.h"
#include "ntr/recomp.h"

namespace {
// AZEE (USA) and AZEP (Europe). The decomp (zeldaret/ph) leaves these unnamed; each was matched by its instructions.
struct Addresses {
    uint32_t os_irq_table;                  // OS_IRQTable (DTCM): the literal OS_IrqHandler loads
    uint32_t os_irq_handler_thread_switch;  // OS_IrqHandler_ThreadSwitch (ITCM): the LR OS_IrqHandler sets
    uint32_t warp_handler;                  // func_ov005_02100ae0: immediate exit handler (US 0x02100A60, EU 0x02100AE0)
};
constexpr Addresses kUsa = {0x027E0014, 0x01FFA4E4, 0x02100A60};
constexpr Addresses kEur = {0x027E0014, 0x01FFA4E4, 0x02100AE0};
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
bool wide_aspect(uint32_t a) { return a > 0x1555 && a < 0x6000; }
}
extern "C" void ph_perspective_aspect(NtrCpu* c) {
    const uint32_t aspect = g_aspect.load(std::memory_order_relaxed);
    if (wide_aspect(c->r[2])) c->r[2] = 0x1555;  // (a camera's own, between ph_camera_planes and ph_camera_test)
    if (c->r[2] == 0x1555 && aspect != 0x1555 && ffcc_wide_block == 0) ffcc_wide_scene = 8;
}

namespace {
// Link's cry for a shout: the spin attack's (sound 0x115), as the sword's code plays it (ov005 0x02105AC4: r0 the sound
// object, r1 the sound, r2 where it is, Link's position). From LinkFarore's PH-PC-Recomp (assist.c shout_frame).
ph::ShoutCry g_cry;  // (the frontend and the hooks run on the game thread both)
void play_cry(NtrCpu* c) {
    if (!g_cry.take()) return;
    const bool eur = A == &kEur;
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    const uint32_t flags[5] = {c->n, c->z, c->c, c->v, c->q};
    c->r[13] = (c->r[13] - 0x100u) & ~7u;
    c->r[0] = eur ? 0x020EEC9Cu : 0x020EEC3Cu, c->r[1] = 0x115u, c->r[2] = 0x027E0F94u;  // (gPlayerPos)
    ntr_call(c, eur ? 0x020D7B20u : 0x020D7AC0u);
    std::memcpy(c->r, saved, sizeof saved);
    c->n = flags[0], c->z = flags[1], c->c = flags[2], c->v = flags[3], c->q = flags[4];
}

// The things of the day made again (ph_clock.hpp): the game's own code for it, which starts from the save's copy of them,
// so that is lent the ones of now for the call. No interrupt in between: another thread may be writing the save.
bool g_clock_moved = false, g_new_day = false;
void clock_step(NtrCpu* c) {
    if (!g_clock_moved && !g_new_day) return;
    const uint32_t things = ntr_rd32(c, ph::clock::kThings);
    if (things < 0x02000000u || things >= 0x02400000u) return;  // (no file: made as one starts. A new day waits)
    const int letters = ph::clock::letters_not_ahead(things, [c](uint32_t a) { return ntr_rd32(c, a); },
                                                     [c](uint32_t a) { return ntr_rd16(c, a); },
                                                     [c](uint32_t a, uint16_t v) { ntr_wr16(c, a, v); });
    if (letters) std::fprintf(stderr, "clock: %d letters dated ahead, now today's\n", letters);
    if (!g_new_day) return;
    g_new_day = false;
    const bool eur = A == &kEur;
    const uint32_t make = eur ? 0x020F3974u : 0x020F3914u, copy = eur ? 0x020E9EC0u : 0x020E9E60u;
    if (ntr_rd32(c, make) != 0xB085B5F0u) return;  // (push, sub sp: overlay 3 is there)
    uint32_t saved[16], kept[ph::clock::kThingsSaved / 4];
    std::memcpy(saved, c->r, sizeof saved);
    const uint32_t flags[5] = {c->n, c->z, c->c, c->v, c->q}, ctrl = c->cpsr_ctrl;
    c->cpsr_ctrl |= 0x80u;
    for (uint32_t i = 0; i < ph::clock::kThingsSaved; i += 4)
        kept[i / 4] = ntr_rd32(c, copy + i), ntr_wr32(c, copy + i, ntr_rd32(c, things + i));
    c->r[13] = (c->r[13] - 0x100u) & ~7u;
    c->r[0] = things, c->r[1] = ph::clock::kTime;
    ntr_call(c, make | 1u);
    for (uint32_t i = 0; i < ph::clock::kThingsSaved; i += 4) ntr_wr32(c, copy + i, kept[i / 4]);
    c->cpsr_ctrl = ctrl;
    std::memcpy(c->r, saved, sizeof saved);
    c->n = flags[0], c->z = flags[1], c->c = flags[2], c->v = flags[3], c->q = flags[4];
    std::fprintf(stderr, "clock: a new day in the game\n");
}
}  // namespace

// Overlay 0 0x02087070 (Europe 0x020870D0): the camera builds the four side planes of its view (at this + 0x10C) from
// its field of view (this + 4) and aspect ratio (this + 8, the DS's 4:3), and tests every actor's bounding sphere
// against them (0x02088014, Europe 0x02088074): NPCs, grass, signs outside the 4:3 view are not drawn. Widescreen
// gives the camera the wide aspect while it builds its planes, so they take in the whole wide picture; the first test
// after that gives it back its 4:3 (whatever else the game works out with it is the DS's, and so are its save states).
// Faster text (engine text_speed.hpp): the step that types a message, run again in the same frame for its next letters.
// main 0x0203B220 (`after`; Europe 0x0203B264): UnkStruct_020397f8::vfunc_18, `this` typing while +0x122, its next
// character at +0x12C.
extern "C" void ph_text_step(NtrCpu* c, const uint32_t* args) {
    static bool again = false;
    static ntr::text_speed::PageGuard guard;
    const int more = ntr::text_speed::g_setting.load(std::memory_order_relaxed);
    const uint32_t self = args[0];
    if (again || more <= 0 || self < 0x02000000u || self >= 0x02400000u) return;
    const uint32_t step = A == &kEur ? 0x0203B264u : 0x0203B220u;
    const auto peek16 = [c](uint32_t a) { return ntr_rd16(c, a); };
    bool go = ntr_rd8(c, self + 0x122u) != 0 && guard.own_call(ntr_rd32(c, self + 0x12Cu), peek16);
    if (!go) return;
    const uint32_t r0 = c->r[0], r1 = c->r[1], r2 = c->r[2], r3 = c->r[3], r12 = c->r[12], r14 = c->r[14];
    again = true;
    for (int k = 0; k < more && go; k++) {
        for (int i = 0; i < 4; i++) c->r[i] = args[i];
        ntr_call(c, step);
        go = ntr_rd8(c, self + 0x122u) != 0 && guard.early_call(ntr_rd32(c, self + 0x12Cu), peek16);
    }
    again = false;
    c->r[0] = r0, c->r[1] = r1, c->r[2] = r2, c->r[3] = r3, c->r[12] = r12, c->r[14] = r14;
}

extern "C" void ph_camera_planes(NtrCpu* c) {
    play_cry(c);
    clock_step(c);
    const uint32_t aspect = g_aspect.load(std::memory_order_relaxed);
    const uint32_t field = c->r[0] + 8u;
    const uint32_t cur = ntr_rd32(c, field);
    if ((cur == 0x1555u || wide_aspect(cur)) && cur != aspect) ntr_wr32(c, field, aspect);
    if (ph::warp::go_pending()) ph::warp::go_now(c, A->warp_handler);
}
extern "C" void ph_camera_test(NtrCpu* c) {
    const uint32_t field = c->r[0] + 8u;
    if (wide_aspect(ntr_rd32(c, field))) ntr_wr32(c, field, 0x1555u);
}

// Hero Mode (ph_hero_mode.hpp): optional double damage and no recovery-heart world drops.
namespace {
std::atomic<bool> g_hero_mode{false};
}  // namespace

extern "C" void ph_hero_damage(NtrCpu* c) {
    if (!g_hero_mode.load(std::memory_order_relaxed)) return;
    if (ntr_rd32(c, ph::hero::kGameModeAddr) != ph::hero::kGameModeAdventure) return;
    const int16_t delta = static_cast<int16_t>(c->r[1] & 0xFFFFu);
    const int16_t scaled = ph::hero::scale_delta(delta, true);
    if (scaled != delta) c->r[1] = static_cast<uint32_t>(static_cast<int32_t>(scaled));
}

extern "C" int ph_hero_heart_drop(NtrCpu* c) {
    if (!g_hero_mode.load(std::memory_order_relaxed)) return 0;
    if (!ph::hero::suppress_spawn(c->r[1], true)) return 0;
    if (ntr_rd32(c, ph::hero::kGameModeAddr) != ph::hero::kGameModeAdventure) return 0;
    const uint32_t out = ntr_rd32(c, c->r[13]);
    if (out != 0u) {
        ntr_wr32(c, out + 0u, ~0u);
        ntr_wr32(c, out + 4u, ~0u);
    }
    c->r[0] = ~0u;
    return 1;
}

// ITCM 0x01FFA48C: OS_IrqHandler.
extern "C" void ph_os_irq_handler(NtrCpu* c) { ntr::nitro::irq_handler(c, A->os_irq_table, A->os_irq_handler_thread_switch); }

// Overlay 15 0x0214F954: the fog of the north-west sea counts the gates the ship crosses (r0: its object; ph_fog.hpp).
namespace ph::fog {
Gates& gates() {
    static Gates g;
    return g;
}
}  // namespace ph::fog
extern "C" void ph_fog_before(NtrCpu* c) {
    ph::fog::gates().before(c->r[0], [c](uint32_t a) { return ntr_rd32(c, a); }, [c](uint32_t a, uint32_t v) { ntr_wr32(c, a, v); });
}
extern "C" void ph_fog_after(NtrCpu* c, const uint32_t* args) {
    const int n = ph::fog::gates().after(args[0], [c](uint32_t a) { return ntr_rd32(c, a); },
                                         [c](uint32_t a, uint32_t v) { ntr_wr32(c, a, v); });
    // (always in the log, a line a gate: the game itself tells the player nothing before the fog's end)
    if (n >= 0) std::fprintf(stderr, "fog: %d gates crossed in order\n", n);
}

namespace ph {

void clock_moved(bool on) { g_clock_moved = on; }  // (the game thread, as the hooks)
void clock_new_day() { g_new_day = true; }

bool select_release(const std::string& game_code) {
    if (game_code == "AZEE") {
        A = &kUsa;
        padhooks::set_release(false);
        ph::freecam::set_release(false);
        set_text_release(false);
        return true;
    }
    if (game_code == "AZEP") {
        A = &kEur;
        padhooks::set_release(true);
        ph::freecam::set_release(true);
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
        {"ph_fog_before", reinterpret_cast<void*>(&ph_fog_before)},
        {"ph_fog_after", reinterpret_cast<void*>(&ph_fog_after)},
        {"ph_slate_update", reinterpret_cast<void*>(&ph_slate_update)},
        {"ph_slate_frog", reinterpret_cast<void*>(&ph_slate_frog)},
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
        {"ntr_arm7_save_context", reinterpret_cast<void*>(&ntr_arm7_save_context)},
        {"ntr_arm7_load_context", reinterpret_cast<void*>(&ntr_arm7_load_context)},
        {"ntr_arm7_init_context", reinterpret_cast<void*>(&ntr_arm7_init_context)},
        {"ntr_arm7_irq_handler", reinterpret_cast<void*>(&ntr_arm7_irq_handler)},
        {"ntr_arm7_nested_switch", reinterpret_cast<void*>(&ntr_arm7_nested_switch)},
        {"ph_text_obj_init", reinterpret_cast<void*>(&ph_text_obj_init)},
        {"ph_text_obj_deinit", reinterpret_cast<void*>(&ph_text_obj_deinit)},
        {"ph_text_clear", reinterpret_cast<void*>(&ph_text_clear)},
        {"ph_text_clear_area", reinterpret_cast<void*>(&ph_text_clear_area)},
        {"ph_text_draw_char", reinterpret_cast<void*>(&ph_text_draw_char)},
        {"ph_find_exit", reinterpret_cast<void*>(&ph_find_exit)},
        {"ph_text_obj_draw", reinterpret_cast<void*>(&ph_text_obj_draw)},
        {"ph_text_sea_draw", reinterpret_cast<void*>(&ph_text_sea_draw)},
        {"ph_sea_call", reinterpret_cast<void*>(&ph_sea_call)},
        {"ph_text_oam_flush", reinterpret_cast<void*>(&ph_text_oam_flush)},
        {"ph_pad_move", reinterpret_cast<void*>(&ph_pad_move)},
        {"ph_pad_slash", reinterpret_cast<void*>(&ph_pad_slash)},
        {"ph_pad_spin", reinterpret_cast<void*>(&ph_pad_spin)},
        {"ph_pad_roll", reinterpret_cast<void*>(&ph_pad_roll)},
        {"ph_pad_interact", reinterpret_cast<void*>(&ph_pad_interact)},
        {"ph_pad_throw", reinterpret_cast<void*>(&ph_pad_throw)},
        {"ph_pad_put", reinterpret_cast<void*>(&ph_pad_put)},
        {"ph_pad_release", reinterpret_cast<void*>(&ph_pad_release)},
        {"ph_pad_face", reinterpret_cast<void*>(&ph_pad_face)},
        {"ph_chu_steer", reinterpret_cast<void*>(&ph_chu_steer)},
        {"ph_pad_post", reinterpret_cast<void*>(&ph_pad_post)},
        {"ph_pad_dialog", reinterpret_cast<void*>(&ph_pad_dialog)},
        {"ph_rub_clash", reinterpret_cast<void*>(&ph_rub_clash)},
        {"ph_rub_frozen", reinterpret_cast<void*>(&ph_rub_frozen)},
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
        {"ph_text_step", reinterpret_cast<void*>(&ph_text_step)},
        {"ph_hero_damage", reinterpret_cast<void*>(&ph_hero_damage)},
        {"ph_hero_heart_drop", reinterpret_cast<void*>(&ph_hero_heart_drop)},
        {"ph_bmg_load", reinterpret_cast<void*>(&ph_bmg_load)},
        {"ph_bmg_entry", reinterpret_cast<void*>(&ph_bmg_entry)},
    };
    for (const auto& h : kHooks)
        if (std::strcmp(h.name, name) == 0) return h.fn;
    return nullptr;
}

void shout_frame(bool shout) { g_cry.step(shout); }

void set_wide_extra(int extra) {
    g_aspect = extra > 0 ? uint32_t(((256 + 2 * extra) * 4096 + 96) / 192) : 0x1555u;
}

void set_hero_mode(bool on) { g_hero_mode.store(on, std::memory_order_relaxed); }

}  // namespace ph

// ntr::game (game.hpp): the hooks, by name.
void* ntr::game::find_hook(const char* name) { return ph::find_hook(name); }
