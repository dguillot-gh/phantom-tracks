// The D-pad controls, native: what d0k3's D-pad patch (v0.9c, ST-PORT.md) changes in the game's code, done by hooks
// (hooks.txt), so a game built from any release's clean ROM has them, the US one and both European ones.
//
// The patch branches from 10 places in the game's code into 12 routines of its own (0x02044B00..0x02044D78 of its
// ARM9). Each hook below is one of those places and does what the patch's routine does there:
//
//   - the D-pad (or the analog stick) walks and runs Link (Y held: walk) where the game stops him for want of a stylus;
//   - A taps the ground just in front of Link (talk, pick up, attack) when no direction is held, and A with a direction
//     rolls; B swings the sword (with a direction: the other swing); B + Y (or X) spins (the patch's 0x02044CE0);
//   - holding A counts as the stylus held for the function at 0x02070128 (the patch's 0x02044D44);
//   - (the patch's other 4 places move the game's own uses of Right, Down and Select on the field to Select + Right,
//     Select + Down and Select + Up, and one of A / Left (overlay 93) to Select + Left. That is the frontend's now, as
//     in Phantom Hourglass: the game sees the D-pad only with Select held, Select + Up as Select - st_actions.hpp,
//     Layout - so there are no hooks there.)
//
// A game built from the USA patched ROM (D-pad, or D-pad + QoL: the same ARM9) has the patch's code at these places.
// There Button actions take over (st::set_pad_patched, main.cpp; st_actions.hpp patch_takes_over): while they are on,
// each place runs the clean code - the hooks at the patch's instructions do the clean one instead and skip the patch's,
// the 3 calls the patch sends to its own routines go to the clean functions again (st_pad_call_*), and its 4 button
// checks are the clean ones (st_pad_keys_*). Off, the patch's own code runs there, as it was made to.
//
// The "Button actions" setting (st_actions.hpp) turns them on (the default) or off: off, each hook lets the game's
// own code run (the analog stick still moves Link). They are off too while the pointer is on the touch screen.
// They read the player's buttons (st::set_buttons), not the game's: it no longer sees the face buttons or the D-pad.
// st_pad_field tells the frontend whether Link can move (else the pointer shows).
// The `at` hooks return 0: the instruction there still runs after them (nonzero would skip it).
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "act_commit.hpp"
#include "st_outfit.hpp"
#include "corner_hop.hpp"
#include "st_prompt.hpp"
#include "ntr/runtime.hpp"
#include "st_actions.hpp"
#include "st_freecam.hpp"
#include "st_hooks.hpp"
#include "st_mic.hpp"
#include "st_pad_front.hpp"
#include "st_stick.hpp"
#include "st_zelda.hpp"

namespace {

// The player's buttons (DS bits), from the frontend each frame (st::set_buttons): the game itself no longer sees the
// face buttons or the D-pad (st_actions.hpp, Layout), so the hooks read them here, as in Phantom Hourglass.
constexpr uint32_t kX = 0x400;  // (DS bit 10)
constexpr uint32_t kA = 0x001, kB = 0x002, kSelect = 0x004, kRight = 0x010, kLeft = 0x020, kUp = 0x040, kDown = 0x080,
                   kY = 0x800, kDirs = 0x0F0;

uint32_t g_held = 0;     // held this frame (the stick's direction in it)
uint64_t g_frame = 0;
uint64_t g_pressed_at[16] = {};  // frame each button was last pressed
uint64_t g_rub_asked = 0, g_rub_press = 0;  // the frames the game last asked for rubbing, and A or B last answered (0: never)
constexpr uint64_t kRubHold = 20;           // frames a press rubs (a third of a second, as Phantom Hourglass's ph_rub.hpp)

// A with the stick pushed, for what the action prompt names: the stick waits (act_commit.hpp), and that press is no roll.
ntr::ActCommit g_act;
uint32_t g_act_ref = 0;    // ... that thing
float g_act_look = 0;      // ... and the way it was pushed, in the world (radians)
float g_act_way_x = 0, g_act_way_y = 0;  // ... and on the screen, for a throw
bool g_act_press = false;  // ... and A is still down from it
uint32_t g_act_drop = 0;   // ... or what he carries: the button that throws it (A) or puts it down (B); 0: neither

// Lock-on: the way to the enemy (a world angle), how far, whether he looks there; and the way he walks meanwhile (-1: none).
bool g_locked = false, g_lock_face = false;
uint32_t g_lock_angle = 0;
float g_lock_far = 0;
int g_walk_angle = -1;
uint32_t g_touch = 0;                    // the touch movement's object, whose angles a stroke goes by
constexpr float kLockThrow = 7.0f;       // units: what he carries is thrown at it from this near
constexpr uint64_t kLockStroke = 12;     // frames of a stroke that go at it
constexpr uint64_t kLockTurn = 4;        // and that he is turned to it (the field may update every second frame)
constexpr uint32_t kLockPace = 0x70000;  // the jog (112 pixels, st_stick.cpp)

ntr::CornerHop g_corner;  // the direction keys at the corner of a ledge

// Where the stick or the D-pad points on the screen (y down), a unit long; false: neither.
bool pad_way(uint32_t held, float& x, float& y) {
    st::stick_at(x, y);
    if (st::stick_dpad(x, y) == 0) {
        x = float(((held & kRight) ? 1 : 0) - ((held & kLeft) ? 1 : 0));
        y = float(((held & kDown) ? 1 : 0) - ((held & kUp) ? 1 : 0));
    }
    const float m = std::hypot(x, y);
    if (m < 0.01f) return x = y = 0, false;
    x /= m, y /= m;
    return true;
}

// Each hook takes a press once (a press may land on a frame the game does not look): pressed in the last few frames
// and not taken by this hook yet. (Phantom Hourglass's ph_pad_hooks.cpp)
enum Site { kSlash, kTap, kSites };
uint64_t g_taken[kSites][16] = {};
// A stroke or a roll pressed while Link is still in the last one is kept until he can (kKept frames; Phantom Hourglass's
// ph_pad_hooks.cpp says why only then). kRollLast: a roll, after which the next one goes its full way (measured).
// kChain: a stroke hears of the next from here on; before, the game asks and forgets.
constexpr uint64_t kKept = 14, kStroke = 24, kChain = 13, kRollLast = 38;
uint64_t g_kept_b = 0;         // the press of B kept (its frame)
uint64_t g_slash_frame = 0;    // when a stroke was last taken
uint64_t g_roll_frame = 0;     // when A last began a roll
uint64_t g_roll_next = 0;      // ... and is to begin another (0: not)
uint64_t g_roll_heard = 0;     // the last frame st_pad_roll ran: Link the player's
bool take(Site site, uint32_t buttons) {
    for (int b = 0; b < 16; b++) {
        const uint64_t kept = site == kSlash && g_kept_b == g_pressed_at[b] ? kKept : 3;
        if (!(buttons & (1u << b)) || !g_pressed_at[b] || g_frame - g_pressed_at[b] > kept) continue;
        if (g_taken[site][b] == g_pressed_at[b]) continue;
        g_taken[site][b] = g_pressed_at[b];
        return true;
    }
    return false;
}
// Whether that hook has such a press to take, left for another.
bool pressed_for(Site site, uint32_t buttons) {
    for (int b = 0; b < 16; b++)
        if ((buttons & (1u << b)) && g_pressed_at[b] && g_frame - g_pressed_at[b] <= 3 && g_taken[site][b] != g_pressed_at[b])
            return true;
    return false;
}

// The camera's yaw (r0 = the camera); every register is put back after the call.
uint32_t camera_yaw(NtrCpu* c, uint32_t camera) {
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    c->r[0] = camera;
    ntr_call(c, st::addresses().camera_yaw);
    const uint32_t yaw = c->r[0];
    std::memcpy(c->r, saved, sizeof saved);
    return yaw;
}

bool g_carrying = false;  // Link carries something (A and B are then a_tap's)
// A heading in the world as the screen shows it, as the patch's offsets read it (the camera's yaw added); the free
// camera's turn, which that yaw has in it (st_freecam_angle), comes off instead.
uint32_t screen_heading(NtrCpu* c, uint32_t camera, uint32_t heading) {
    return camera_yaw(c, camera) - 2 * st::freecam::turn_of(camera) + heading;
}

// The microphone `mic` (byte +4: marked running; +0x1C: it loops) sampled again, as the game itself starts it: the function
// 0x90 before the blow's (0x02070098, r0 = mic). 0x027FFF90: where the ARM7 keeps the address of the last sample.
void keep_mic_running(NtrCpu* c, uint32_t mic) {
    static st::mic::Watch watch;
    const bool looping = ntr_rd8(c, mic + 4) != 0 && ntr_rd32(c, mic + 0x1C) != 0;
    if (!watch.look(g_frame, looping, ntr_rd32(c, 0x027FFF90))) return;
    const uint32_t start = st::addresses().pad_a_hold_fn - 0x90;
    // (push {r4, lr}; mov r4, r0; add r0, r4, #0xC: that function, in every release)
    if (ntr_rd32(c, start) != 0xE92D4010 || ntr_rd32(c, start + 4) != 0xE1A04000 || ntr_rd32(c, start + 8) != 0xE284000C) return;
    std::fprintf(stderr, "microphone: it had stopped, started again\n");
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    c->r[0] = mic;
    ntr_call(c, start);
    std::memcpy(c->r, saved, sizeof saved);
}

// Calls a hooked function's own body from its `instead` hook (the hook sees `inside` set and lets it run).
thread_local bool inside = false;

std::atomic<bool> g_active{true};  // Button actions on (st::set_pad_active)
std::atomic<bool> g_play{true};    // the Button actions setting itself (st::set_pad_play; the pointer aside)
std::atomic<bool> g_patched{false};  // the game was built from a D-pad patched ROM (st::set_pad_patched)
// Button actions take over from the patch's code at its places (a patched build, the setting on): the clean code runs.
bool take_over() { return g_patched && g_play; }
std::atomic<int> g_free{0};        // field updates left that count as "Link can move" (st_pad_field)
bool g_debug = std::getenv("ST_PAD_DEBUG") != nullptr;  // (the pad's debug log)

}  // namespace

namespace st {
void set_pad_active(bool on) { g_active = on; }
void set_pad_play(bool on) { g_play = on; }
void set_pad_patched(bool on) { g_patched = on; }
void set_lock(const Locked* to) {
    g_locked = to != nullptr;
    if (!to) return;
    g_lock_angle = uint32_t(int32_t(std::lround(to->angle * (65536.0 / 6.283185307179586)))) & 0xFFFFu;
    g_lock_far = to->distance, g_lock_face = to->face;
}
uint32_t lock_pace(uint32_t distance, uint32_t angle) {
    if (!g_locked || !g_active) return distance;
    return std::abs(int(int16_t(uint16_t(angle - g_lock_angle)))) > 0x1800 ? std::min(distance, kLockPace) : distance;
}
void set_buttons(uint32_t held, uint32_t pressed) {
    g_frame++;
    g_held = held | stick_held();  // (the stick pushed is a direction held, as the D-pad's nearest of eight ways)
    if (!(held & kA)) g_act_press = false;
    if (g_act.on()) {
        float x, y;
        pad_way(g_held, x, y);
        g_act.step(g_frame, x, y, (pressed & ~g_act_drop & (kB | kX | 0x300u)) != 0 || !g_active);  // (0x300: L, R)
        if (g_act.on()) g_held &= ~kDirs;
        else if (g_debug) std::fprintf(stderr, "pad: the stick has Link back (frame %llu)\n", (unsigned long long)g_frame);
    }
    for (int b = 0; b < 16; b++)
        if (pressed & (1u << b)) g_pressed_at[b] = g_frame;
    if ((pressed & kB) && ((g_slash_frame && g_frame - g_slash_frame <= kStroke) || (g_roll_frame && g_frame - g_roll_frame < kRollLast)))
        g_kept_b = g_frame;
}
uint32_t pad_held() { return g_held; }
bool stick_waits() { return g_act.on(); }
void drop_presses() {
    g_act.end(), g_act_press = false;
    g_kept_b = g_roll_next = 0;
    for (const int b : {0, 1, 11}) g_pressed_at[b] = 0;  // (A, B, Y)
}
bool rub_asked() { return g_rub_asked != 0 && g_frame - g_rub_asked <= 4; }  // (the field may update every second frame)
void set_rub(bool press) {
    if (!rub_asked()) g_rub_press = 0;
    else if (press) g_rub_press = g_frame;
}
void set_pad_debug(bool on) { g_debug = on; }
bool pad_debug() { return g_debug; }
bool link_free_frame() {
    const int v = g_free.load();
    if (v > 0) g_free = v - 1;
    return v > 0;
}
uint32_t lock_way(uint32_t angle) {
    return g_locked && g_active && g_slash_frame && g_frame - g_slash_frame <= kLockStroke ? g_lock_angle : angle;
}
}  // namespace st

// Overlay 17 func_ov017_020be44c (UnkStruct_027e0ce0_40_Base_14: the touch movement; r2 = whether the player controls
// Link now), `before`. func_ov017_020bcde8 calls it every field update, with false while a conversation, an event or a
// pause holds Link; it is not called at all on the game's other screens. A few frames' grace: the field may update
// every second frame.
extern "C" void st_pad_field(NtrCpu* c) {
    g_free = (c->r[2] & 0xFF) != 0 ? 3 : 0;
    if (g_free) st::outfit::update(c);  // (a new outfit goes on here)
}

// Overlay 17 func_ov017_020bd788 (PlayerLinkActor: Link's own update), before and after it. Locked on, he looks at the enemy
// once it is done; the way he walks is kept, and his again for the next one, where the game turns him from it. Only in the
// state he stands and walks in: a roll, a stroke, a blow or a talk has its own way.
namespace {
uint32_t link_angle_at(NtrCpu* c) {  // (his world angle, as st_prompt.cpp's link_world finds it; 0: no Link, or a scene has him)
    const auto ram = [](uint32_t a) { return (a >= 0x02000000 && a < 0x02400000) || (a >= 0x027E0000 && a < 0x027E4000); };
    const uint32_t m = ntr_rd32(c, 0x027E0CE0);
    if (!ram(m) || ram(ntr_rd32(c, m + 0x3C))) return 0;
    const uint32_t l = ntr_rd32(c, m + 0x40), p = ram(l) ? ntr_rd32(c, l + 0x32C) : 0;
    return ram(p) ? p + 0x30 : 0;
}
bool link_walks(NtrCpu* c) {
    const auto ram = [](uint32_t a) { return (a >= 0x02000000 && a < 0x02400000) || (a >= 0x027E0000 && a < 0x027E4000); };
    const uint32_t holder = ntr_rd32(c, st::kPlayerLink), a0 = ram(holder) ? ntr_rd32(c, holder + 4) : 0;
    const uint32_t state = ram(a0) ? ntr_rd32(c, a0 + 0x80) : 0;
    return ram(state) && ntr_rd32(c, state) == st::addresses().link_walk_state;
}
}  // namespace
extern "C" void st_pad_face_pre(NtrCpu* c) {
    if (g_walk_angle >= 0 && (g_held & kDirs) && link_walks(c))
        if (const uint32_t at = link_angle_at(c)) ntr_wr16(c, at, uint32_t(g_walk_angle));
    g_walk_angle = -1;
}
extern "C" void st_pad_face_post(NtrCpu* c, const uint32_t*) {
    if (!g_active || !g_locked || !g_lock_face || g_act.on() || g_free <= 0) return;
    const uint32_t at = link_angle_at(c);
    if (!at) return;
    if (g_slash_frame && g_frame - g_slash_frame <= kLockTurn) {  // (a stroke to the side turns him 30 degrees past its way: at the enemy)
        ntr_wr16(c, at, g_lock_angle);
        return;
    }
    if (!link_walks(c)) return;
    g_walk_angle = int(ntr_rd16(c, at));
    ntr_wr16(c, at, g_lock_angle);
}

namespace {
// The camera for the action prompt and Zelda's path. While she has a path on the floor none is left in NNS_G3dGlb in the
// castle's halls and much of the Tower: then the view is the one of `view`, the game's camera object.
void note_camera(NtrCpu* c, uint32_t view) {
    const auto peek = [c](uint32_t a) { return ntr_rd32(c, a); };
    st::prompt::Matrices drawn;
    st::prompt::camera().note(peek, st::prompt::read_glb(peek, drawn) ? 0 : view);
}
}  // namespace

// Overlay 0 0x02096AD4 (UnkStruct_027e0ce0_40_Base_14::func_ov000_02096af4: Link stops), `instead`. Called by the
// touch movement (func_ov017_020be44c) when no stylus is down, where the patch calls its 0x02044B28 instead: the stick
// (st_stick_move) or the D-pad moves Link and he does not stop.
extern "C" int st_pad_move(NtrCpu* c) {
    if (c->r[14] != st::addresses().pad_move_ret) return 0;
    // (Link's control runs: the camera it sees is the game's own, for the action prompt - st_prompt.hpp. Only looks.)
    note_camera(c, c->r[8]);
    st::freecam::note_play_camera(c->r[8]);  // (the camera Link's movement goes by: the free camera turns this one)
    g_touch = c->r[4];
    if (st_stick_move(c)) return g_corner.stop(), g_act.walked(g_frame), 1;
    if (!g_active) return g_corner.stop(), 0;
    const uint32_t h = g_held;
    if (h & kSelect) return g_corner.stop(), 0;
    // The patch's table (0x02044BA4): a direction, and its angle from the camera's (0 is towards it, down the screen).
    static const struct {
        uint32_t keys, angle;
    } kDir[] = {{kUp, 0x8000}, {kDown, 0x0000}, {kLeft, 0xC000}, {kRight, 0x4000},
                {kUp | kRight, 0x6000}, {kDown | kRight, 0x2000}, {kUp | kLeft, 0xA000}, {kDown | kLeft, 0xE000}};
    uint32_t angle = 0x10000;
    for (const auto& d : kDir)
        if ((h & kDirs) == d.keys) angle = d.angle;
    if (angle > 0xFFFF) return g_corner.stop(), 0;
    // (r5: where Link is, as in st_pad_a_tap)
    if (h & kY) g_corner.stop();
    else angle = uint32_t(g_corner.run(g_frame, int(angle), int32_t(ntr_rd32(c, c->r[5])), int32_t(ntr_rd32(c, c->r[5] + 8))));
    const uint32_t obj = c->r[4];  // (= r0)
    const uint32_t a = st::lock_way((camera_yaw(c, c->r[8]) + angle) & 0xFFFFu);
    ntr_wr32(c, obj + 0x3C, st::lock_pace((h & kY) ? 0x60000u : 0x5F0000u, a));  // the stylus's distance: 96 (walk) or 1520 pixels
    ntr_wr16(c, obj + 0x44, a);
    ntr_wr16(c, obj + 0x40, 0);
    ntr_wr16(c, obj + 0x5C, 0);
    ntr_wr16(c, obj + 0x46, a);
    g_act.walked(g_frame);
    return 1;
}

// Overlay 0 0x02088834 (r0 = Link's sword state; 1 when a stylus slash is under way), `instead`. From 0x020888F0
// (which slash: its r4, -1 for none) the patch's 0x02044CB8 also makes B a slash (2) and B with a direction another (3).
//
// Every other caller asks whether the stylus rubs, to get Link free: LinkStateDamage (frozen), LinkStateGrabbed (something
// stuck to him, a Like Like, held), and what starts those. A or B mashed (st::set_rub) answers yes, Button actions on
// or off; else the stylus itself is asked, as ever.
extern "C" int st_pad_action(NtrCpu* c) {
    constexpr uint32_t kPatchRet = 0x02044CC0;  // (a patched build's own call for a slash: its 0x02044CB8)
    if (c->r[14] != st::addresses().pad_action_ret && !(g_patched && c->r[14] == kPatchRet)) {
        g_rub_asked = g_frame;
        if (g_rub_press == 0 || g_frame - g_rub_press >= kRubHold) return 0;
        c->r[0] = 1;
        return 1;
    }
    if (c->r[14] != st::addresses().pad_action_ret || !g_active) return 0;
    const uint32_t s = c->r[0];
    uint32_t r = 0;  // (the function's own test, a leaf: it is done here)
    if (int32_t(ntr_rd32(c, s + 0x6C)) > 2048) {
        const int32_t t = int16_t(ntr_rd16(c, s + 0x70)), u = int16_t(ntr_rd16(c, s + 0x54));
        if (t > 0 && t <= u && u < t + 15) r = 1;
    }
    const bool early = g_kept_b && g_kept_b == g_pressed_at[1] && g_slash_frame && g_frame - g_slash_frame < kChain;
    if (!g_carrying && !early && take(kSlash, kB)) {
        c->r[4] = (g_held & kDirs) ? 3 : 2, g_slash_frame = g_frame, g_kept_b = 0;
        if (g_locked)  // (at it)
            if (const uint32_t at = link_angle_at(c)) {
                ntr_wr16(c, at, g_lock_angle), g_walk_angle = -1;
                ntr_wr16(c, c->r[6], g_lock_angle);  // (func_ov000_02088910's own answer: the stroke's angle)
                if ((g_held & kDirs) && g_touch) ntr_wr16(c, g_touch + 0x42, g_lock_angle), ntr_wr16(c, g_touch + 0x44, g_lock_angle), ntr_wr16(c, g_touch + 0x46, g_lock_angle);
            }
    }
    c->r[0] = r;
    return 1;
}

// Overlay 0 0x02070128 (r0 = an object; whether the stylus is held, for it), `instead`: 0 becomes 95 while A is held
// (the patch's 0x02044D44).
// In a patched build the function's body is the patch's call: with Button actions on, the clean one runs here (A as
// the stylus only while they are active: not while the pointer shows).
//
// The Whirlwind and the Spirit Flute ask here for the blow, r0 the game's microphone: one that has stopped for good is
// started again first (st_mic.hpp), whatever Button actions are set to.
extern "C" int st_pad_a_hold(NtrCpu* c) {
    keep_mic_running(c, c->r[0]);
    if (!g_active && !take_over()) return 0;
    const uint32_t obj = c->r[0];
    uint32_t r = 0;  // (the function's own: its literal at + 0x18 is the address of a byte flag 0x28 on; the USA one,
                     // 0x020B52E0, as the patch's 0x02044D44 has it, in a patched build)
    const uint32_t flags = g_patched ? 0x020B52E0u : ntr_rd32(c, st::addresses().pad_a_hold_fn + 0x18);
    if (ntr_rd8(c, obj + 5) != 0) r = ntr_rd8(c, flags + 0x28);
    if (r == 0 && g_active && (g_held & kA)) r = 95;
    c->r[0] = r;
    return 1;
}

// (Link's place on the touch screen, kept by st_pad_a_tap below: -1 until known)
namespace {
int g_link_x = -1, g_link_y = -1;
int g_facing = -1;  // the way he faces there (0 down the screen, 0x4000 right); -1 not known

// A: whom it is for - the nearest actor whose edge is this close to Link, this near the way he faces (as Phantom
// Hourglass: 5 units, Link walks over to them as after a stylus tap, and within 60 degrees of his facing).
// gpActorManager (DTCM 0x027E0CE4 in every release): ActorManager, Actor** mActorTable +0, mActorTableEnd +4. Actor
// (include/Actor/Actor.hpp): VecFx32 mPos +4, Sphere* mUnk_30 +0x30 (its hit sphere: center offset +0, radius +0xC;
// <= 0: none), mFlags +0x58 (Alive 1, Visible 2). Link and Phantom Zelda are players (PlayerActorBase, not an Actor:
// include/Player), never in this table, so A is never for her.
constexpr uint32_t kActorManager = 0x027E0CE4;
constexpr uint32_t kActorPos = 0x04, kActorSphere = 0x30, kActorFlags = 0x58, kActorProfile = 0x90;
constexpr double kReach = 5.0 * 4096, kReachCos = 0.5;
// An enemy with its edge this near, on his level, is A's wherever Link faces (it stands against his side or his back).
constexpr double kAgainst = 1.0 * 4096, kLevel = 1.0 * 4096;
constexpr uint32_t kEnemyFlag = 0x40;  // (in mFlags: the mark enemies have, as st_prompt's strikeable reads it)
// 'MLCK': the room's own logic, five of them unseen in the middle of a room, "shown" and with a hit sphere all the same.
constexpr uint32_t kRoomLock = 0x4D4C434B;

bool guest(uint32_t a) { return a - 0x02000000u < 0x400000u; }

// The actor A is for (its address), or 0. `link`: Link's VecFx32; `facing`: his world angle (0 towards +z, 0x4000 +x).
uint32_t aim_actor(NtrCpu* c, uint32_t link, uint32_t facing) {
    const uint32_t mgr = ntr_rd32(c, kActorManager);
    if (!guest(mgr)) return 0;
    const uint32_t table = ntr_rd32(c, mgr), end = ntr_rd32(c, mgr + 4);
    if (!guest(table) || end < table) return 0;
    const uint32_t count = std::min<uint32_t>((end - table) / 4, 1024);
    const double lx = double(int32_t(ntr_rd32(c, link))), ly = double(int32_t(ntr_rd32(c, link + 4))),
                 lz = double(int32_t(ntr_rd32(c, link + 8)));
    const double r = double(facing & 0xFFFF) * (6.283185307179586 / 65536.0), fx = std::sin(r), fz = std::cos(r);
    uint32_t best = 0;
    double best_score = 1e30;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t a = ntr_rd32(c, table + 4 * i);
        if (!guest(a)) continue;
        const uint32_t flags = ntr_rd32(c, a + kActorFlags);
        if ((flags & 3) != 3) continue;  // (alive and shown)
        if (flags & 0x100) continue;     // (grabbed: what Link carries is never the press's target,
                                         // st_prompt's own rule for the same press)
        const uint32_t sphere = ntr_rd32(c, a + kActorSphere);
        if (!guest(sphere)) continue;
        const double dx = double(int32_t(ntr_rd32(c, a + kActorPos))) - lx;
        const double dz = double(int32_t(ntr_rd32(c, a + kActorPos + 8))) - lz;
        const double d = std::hypot(dx, dz);
        const double size = double(int32_t(ntr_rd32(c, sphere + 0xC)));
        if (d < 1.0 || d > 7.0 * 4096) continue;
        const double cosine = (dx * fx + dz * fz) / d, edge = d - std::max(0.0, size);
        const uint32_t prof = ntr_rd32(c, a + kActorProfile), id = guest(prof) ? ntr_rd32(c, prof + 0x20) : 0;
        if (id == kRoomLock) continue;
        if (g_debug)
            std::fprintf(stderr, "pad: A sees %c%c%c%c at %.2f units (sphere %.2f), %.0f degrees off\n", char(id >> 24),
                         char(id >> 16), char(id >> 8), char(id), d / 4096.0, size / 4096.0,
                         std::acos(std::clamp(cosine, -1.0, 1.0)) * 57.29577951308232);
        const double above = double(int32_t(ntr_rd32(c, a + kActorPos + 4))) - ly;
        const bool ahead = cosine >= kReachCos;
        const bool against = edge <= kAgainst && std::abs(above) <= kLevel && (flags & kEnemyFlag);
        if (size <= 0 || edge > kReach || (!ahead && !against)) continue;
        // (near, and straight ahead, first; one against his side after any as near ahead of him)
        const double score = (ahead ? edge : std::max(edge, 0.0) + kAgainst) * (2.0 - cosine);
        if (score < best_score) best_score = score, best = a;
    }
    return best;
}

// What Link carries (an actor marked grabbed, close above him), or 0: the prompt's own detector
// (st_prompt.cpp's carried), on this file's reads.
uint32_t carried_actor(NtrCpu* c, uint32_t link) {
    const uint32_t mgr = ntr_rd32(c, kActorManager);
    if (!guest(mgr)) return 0;
    const uint32_t table = ntr_rd32(c, mgr), end = ntr_rd32(c, mgr + 4);
    if (!guest(table) || end < table) return 0;
    const uint32_t count = std::min<uint32_t>((end - table) / 4, 1024);
    const double lx = double(int32_t(ntr_rd32(c, link))), ly = double(int32_t(ntr_rd32(c, link + 4))),
                 lz = double(int32_t(ntr_rd32(c, link + 8)));
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t a = ntr_rd32(c, table + 4 * i);
        if (!guest(a) || (ntr_rd32(c, a + kActorFlags) & 0x101) != 0x101) continue;  // (alive and grabbed)
        const double dx = double(int32_t(ntr_rd32(c, a + kActorPos))) - lx;
        const double dy = double(int32_t(ntr_rd32(c, a + kActorPos + 4))) - ly;
        const double dz = double(int32_t(ntr_rd32(c, a + kActorPos + 8))) - lz;
        if (dx * dx + dz * dz < 4096.0 * 4096.0 && dy > 0.3 * 4096.0 && dy < 3.0 * 4096.0) return a;
    }
    return 0;
}
}  // namespace
namespace st {
bool link_on_screen(int& x, int& y) {
    if (g_link_x < 0) return false;
    x = g_link_x, y = g_link_y;
    return true;
}
bool link_facing(float& x, float& y) {
    if (g_facing < 0) return false;
    const double r = double(g_facing) * (6.283185307179586 / 65536.0);
    x = float(std::sin(r)), y = float(std::cos(r));
    return true;
}
}  // namespace st

// Overlay 17 0x020BE4E4 in func_ov017_020be44c (the touch movement; r0 = r8 = the camera, r4 = Link's touch control,
// r5 = Link's position), `at`: A pressed, with no direction held, touches the screen: on the action prompt's target
// when there is one (st_prompt's choose: actors and map objects, the acting half of LinkFarore's design), else on
// an actor in reach, else 30 pixels in front of Link, as the patch's 0x02044BFC does there. The function then goes on
// as for a stylus.
// With the stick or the D-pad pushed A is the roll (st_pad_roll), unless the prompt names something that way and no enemy
// is near: then he stands a moment, the tap is on that, and the stick waits (act_commit.hpp).
// The touch lasts this one update: the game acts when a short touch lifts, on what is under its last point
// (func_ov017_020bd300), and one still down is a stylus he walks to.
namespace {
st::zelda::Mem guest_mem(NtrCpu* c) {
    return {[c](uint32_t a) { return ntr_rd32(c, a); }, [c](uint32_t a, uint32_t v) { ntr_wr32(c, a, v); }};
}

// A point of the world (Q12 words) on the touch screen, by the game's own world-to-screen: true, and the DS pixels,
// when it lands on the screen. `saved`, the hook's registers, are put back: by reference, so that its sizeof is all 16
// (of an array parameter it is a pointer's).
bool project_point(NtrCpu* c, uint32_t camera, const uint32_t (&saved)[16], uint32_t wx, uint32_t wy, uint32_t wz,
                   int& tx, int& ty) {
    c->r[13] = saved[13] - 32;  // (out: a Vec2s at sp, the point: a VecFx32 at sp + 16)
    const uint32_t out = c->r[13], point = out + 16;
    ntr_wr32(c, point, wx);
    ntr_wr32(c, point + 4, wy);
    ntr_wr32(c, point + 8, wz);
    c->r[0] = camera, c->r[1] = out, c->r[2] = point, c->r[3] = 0;  // (as the function's own call)
    ntr_call(c, st::addresses().pad_world_to_screen);
    tx = int16_t(ntr_rd16(c, out)), ty = int16_t(ntr_rd16(c, out + 2));
    std::memcpy(c->r, saved, sizeof saved);
    return tx >= 0 && tx < 256 && ty >= 0 && ty < 192;
}

int a_tap(NtrCpu* c) {
    const uint32_t camera = c->r[0], touch = c->r[4];
    st::prompt::aim_camera().note([c](uint32_t a) { return ntr_rd32(c, a); }, camera);
    st::prompt::Matrices drawn;  // (...and the other one, where Link's walk may rest: every field update, if none was left)
    if (!st::prompt::read_glb([c](uint32_t a) { return ntr_rd32(c, a); }, drawn)) note_camera(c, camera);
    if (!g_play) return 0;  // (the cameras: with Button actions off too)
    const uint32_t p = kA;  // (the pressed buttons, as the patch passes them on)
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    // Link on the touch screen, every field update (where an item's pointer starts, st::link_on_screen): the game's
    // own world-to-screen.
    c->r[13] -= 16;  // (a Vec2s on the stack: Link's place on the screen)
    const uint32_t out = c->r[13];
    c->r[0] = camera, c->r[1] = out, c->r[2] = saved[5], c->r[3] = p;
    ntr_call(c, st::addresses().pad_world_to_screen);
    int32_t x = int16_t(ntr_rd16(c, out)), y = int16_t(ntr_rd16(c, out + 2));
    std::memcpy(c->r, saved, sizeof saved);
    if (x >= 0 && x < 256 && y >= 0 && y < 192) g_link_x = x, g_link_y = y;
    // (his heading as the screen shows it, as the patch's offsets below read it: the item-aware aiming's default aim)
    g_facing = int(screen_heading(c, camera, ntr_rd16(c, touch + 0x44)) & 0xFFFFu);
    if (!g_active) return 0;
    const auto peek = [c](uint32_t a) { return ntr_rd32(c, a); };
    const auto world = [&](uint32_t at) { return float(int32_t(ntr_rd32(c, saved[5] + at))) / 4096.0f; };
    constexpr float kTurn = 65536.0f / 6.283185307179586f;
    const uint32_t held = carried_actor(c, saved[5]);
    g_carrying = held != 0;
    const auto facing_way = [&] {  // (his own angle, on the screen)
        float a = float(ntr_rd16(c, touch + 0x44)) / kTurn;
        st::prompt::link_heading(peek, a);
        a += float(int32_t(screen_heading(c, camera, 0))) / kTurn;  // (with the free camera's turn off it)
        return std::pair<float, float>{std::sin(a), std::cos(a)};
    };
    bool due = false;
    if (g_act.on()) {
        g_act.seen(g_frame);
        if ((held != 0) != (g_act_drop != 0)) g_act.end();  // (it is done: lifted; thrown or put down)
        due = g_act.tap_due(g_frame);
    }
    // What he carries: A throws it the way the stick points or else he faces, B puts it down. A tap at a run is lost, so
    // there too he stands a moment first (LinkFarore's act_throw).
    if (held && !g_act.on() && !(g_held & kSelect)) {
        const uint32_t drop = pressed_for(kTap, kA) ? kA : pressed_for(kSlash, kB) ? kB : 0;
        float wx = 0, wy = 0;
        const bool pushed = pad_way(g_held, wx, wy);
        if (!drop) return 0;
        take(drop == kA ? kTap : kSlash, drop);
        // (locked on: at the enemy, whichever way he walks; the Boss Key goes where he points)
        const uint32_t profile = ntr_rd32(c, held + kActorProfile), kind = guest(profile) ? ntr_rd32(c, profile + 0x20) : 0;
        if (g_locked && drop == kA && g_lock_far <= kLockThrow && kind != 0x4B455942) {  // ('KEYB')
            const float a = float(int32_t(screen_heading(c, camera, g_lock_angle))) / kTurn;
            wx = std::sin(a), wy = std::cos(a);
        } else if (!pushed) {
            const auto [sx, sy] = facing_way();
            wx = sx, wy = sy;
        }
        g_act.begin(g_frame, wx, wy);
        g_act_drop = drop, g_act_ref = 0, g_act_way_x = wx, g_act_way_y = wy, g_act_press = drop == kA;
        if (g_debug) std::fprintf(stderr, "pad: %s what he carries (frame %llu)\n", drop == kA ? "throws" : "puts down", (unsigned long long)g_frame);
        due = g_act.tap_due(g_frame);
        if (!due) return 0;
    }
    if (float wx, wy; !due && (g_held & kDirs) && pad_way(g_held, wx, wy)) {
        if (!pressed_for(kTap, kA) || (g_held & kSelect) || held) return 0;
        const float look = std::atan2(wx, wy) + float(camera_yaw(c, camera)) / kTurn;
        const auto rel = st::prompt::release();
        if (st::prompt::enemy_near(peek, rel, world(0), world(4), world(8))) return 0;
        const auto t = st::prompt::choose(peek, rel, world(0), world(4), world(8), look, st::prompt::held_target()).target;
        if (!t.on) return 0;  // (a roll)
        take(kTap, kA);
        g_act.begin(g_frame, wx, wy);
        g_act_ref = t.ref, g_act_look = look, g_act_press = true, g_act_drop = 0;
        if (g_debug) std::fprintf(stderr, "pad: A with the stick acts (verb %d, frame %llu)\n", int(t.verb), (unsigned long long)g_frame);
        if (!g_act.tap_due(g_frame)) return 0;
        due = true;
    }
    if (due) g_act.tapped(g_frame);
    else if (!take(kTap, kA)) return 0;
    // Not while he carries something: then A aims at nothing at all, not even someone else in reach (Phantom Hourglass's
    // held-item rule, PR #135), and the tap is the throw's, or the drop's by his feet.
    bool aimed = false;
    const bool carrying = held != 0;
    if (carrying) {
        int tx = 0, ty = 0;
        // (down: a tap by his feet, which drops it just in front of him; the game has nothing gentler, a pot breaks)
        if (g_act_drop == kB) tx = x + int(g_act_way_x * 12.0f), ty = y + int(g_act_way_y * 12.0f), aimed = true;
        if (g_act_drop == kA) {
            // (the Boss Key by its door: on the lock, and Link walks up and puts it in, from any side of it)
            const float look = std::atan2(g_act_way_x, g_act_way_y) + float(camera_yaw(c, camera)) / kTurn;
            const auto q12 = [](float v) { return uint32_t(int32_t(std::lround(v * 4096.0f))); };
            st::prompt::Place at;
            const bool placed = st::prompt::place_by(peek, held, look, at) &&
                                project_point(c, camera, saved, q12(at.x), q12(at.y + at.lock), q12(at.z), tx, ty) &&
                                st::tap_clear(tx, ty);
            if (!placed) st::throw_tap_point(x, y, g_act_way_x, g_act_way_y, tx, ty);
            if (placed && g_debug) std::fprintf(stderr, "pad: onto its lock\n");
            aimed = true;
        }
        if (g_debug) std::fprintf(stderr, "pad: link %d,%d -> touch %d,%d\n", x, y, tx, ty);
        if (aimed) x = tx, y = ty;
    }
    // The action prompt's choice: its target, a tap on its own place at the height a tap lands on it; or the enemy he
    // faces. With neither, whoever or whatever is in reach the way he faces. An actor is tapped on its middle (its hit
    // sphere's height above it, 0.25 to 2 units), as in Phantom Hourglass.
    if (!carrying) {
        const auto q12 = [](float v) { return uint32_t(int32_t(std::lround(v * 4096.0f))); };
        // (his own angle, as the prompt has it: the touch control's stays the last touch's when the game turns him)
        float facing = float(ntr_rd16(c, touch + 0x44)) / kTurn;
        st::prompt::link_heading(peek, facing);
        const auto [t, enemy] =
            st::prompt::choose(peek, st::prompt::release(), world(0), world(4), world(8), due ? g_act_look : facing,
                               due ? g_act_ref : st::prompt::held_target());
        if (due && !t.on) {  // (it is gone)
            g_act.end();
            return 0;
        }
        int tx = 0, ty = 0;
        if (t.on) {
            aimed = project_point(c, camera, saved, q12(t.x), q12(t.y + t.tap_h), q12(t.z), tx, ty);
            if (aimed && g_debug)
                std::fprintf(stderr, "pad: A acts on a %s (verb %d): link %d,%d -> touch %d,%d\n",
                             t.object ? "map object" : "actor", int(t.verb), x, y, tx, ty);
        }
        const uint32_t actor =
            aimed ? 0 : enemy ? enemy : aim_actor(c, saved[5], uint32_t(std::lround(facing * kTurn)));
        if (actor) {
            const uint32_t pos = actor + kActorPos, sphere = ntr_rd32(c, actor + kActorSphere);
            const int32_t up = std::clamp(int32_t(ntr_rd32(c, sphere + 4)), 1024, 8192);
            aimed = project_point(c, camera, saved, ntr_rd32(c, pos), ntr_rd32(c, pos + 4) + uint32_t(up),
                                  ntr_rd32(c, pos + 8), tx, ty);
            if (aimed && g_debug)
                std::fprintf(stderr, "pad: A aims at an actor: link %d,%d -> touch %d,%d\n", x, y, tx, ty);
        }
        if (aimed) x = tx, y = ty;
    }
    // Else a tap 30 pixels in front of him, exactly the way he faces on the screen (his heading and the
    // camera's yaw, wrapped inside st::front_tap_offset, as Phantom Hourglass computes its own point).
    // The patch's 8-way octant here snapped up to 22.5 degrees off the true point - a share of pots
    // simply missed - and compared the sum unwrapped, whose buckets are wrong for half the yaws.
    if (!aimed) {
        int dx = 0, dy = 0;
        st::front_tap_offset(screen_heading(c, camera, ntr_rd16(c, touch + 0x44)), dx, dy);
        x += dx, y += dy;
    }
    ntr_wr8(c, touch + 0x0C, 1);
    ntr_wr16(c, touch + 0x0E, uint32_t(x) & 0xFFFFu);
    ntr_wr16(c, touch + 0x10, uint32_t(y) & 0xFFFFu);
    c->r[0] = touch, c->r[1] = 2;
    ntr_call(c, st::addresses().pad_touch_update);  // TouchControl::UpdateFlags(2)
    std::memcpy(c->r, saved, sizeof saved);
    c->r[1] = ntr_rd8(c, touch + 0x0C);  // (the function read it just before: now touched)
    return 0;
}
}  // namespace

// In a patched build the instruction here is the patch's call (its 0x02044BFC): with Button actions on, the clean
// mov r8, r0 runs instead.
extern "C" int st_pad_a_tap(NtrCpu* c) {
    a_tap(c);
    if (!take_over()) return 0;
    c->r[8] = c->r[0];
    return 1;
}

// Overlay 17 0x020BD324 in func_ov017_020bd300 (r7 = Link's action state, r12 its new flags), `at`: A held with a
// direction adds flag 2 (a roll) and clears + 0x1C, as the patch's 0x02044D10.
// In a patched build the instruction here is the patch's call (its 0x02044D10): with Button actions on, the clean
// strh r12, [r7, #0x4C] runs instead.
extern "C" int st_pad_roll(NtrCpu* c) {
    const uint32_t h = g_held;
    if (g_frame - g_roll_heard > 6) g_roll_next = 0;  // (a message or a scene in between)
    g_roll_heard = g_frame;
    const auto since = [](uint64_t from) { return from ? g_frame - from : ~0ull; };
    const bool rolling = since(g_roll_frame) < kRollLast;
    // (A pressed near the end of a roll: the next waits for it to be over; from here the game would make it half a one)
    const uint64_t a = g_pressed_at[0];
    if (rolling && a > g_roll_frame && g_frame - a <= 2 && g_roll_frame + kRollLast - a <= kKept) g_roll_next = g_roll_frame + kRollLast;
    if (!(h & kDirs) || g_act_press || !g_active) g_roll_next = 0;
    const bool next = g_roll_next && g_frame >= g_roll_next;
    if (g_active && ((h & kA) || next) && (h & kDirs) && !g_act_press && !(g_roll_next && !next)) {
        if (!rolling) g_roll_frame = g_frame;
        if (next) g_roll_next = 0;
        c->r[12] |= 2;
        ntr_wr32(c, c->r[7] + 0x1C, 0);
    }
    if (!take_over()) return 0;
    ntr_wr16(c, c->r[7] + 0x4C, c->r[12]);
    return 1;
}

// Overlay 102 0x0218321C (UnkStruct_027e0ce0_40_Base_74::func_ov102_0218323c), `instead`: called from
// func_ov017_020bcde8, after which B + Y held sets its object's + 0x58 to 5 (the patch's 0x02044CE0): the spin attack.
// X held does it too, as in Phantom Hourglass.
extern "C" int st_pad_by(NtrCpu* c) {
    if (inside || c->r[14] != st::addresses().pad_by_ret || !g_active) return 0;
    const uint32_t obj = c->r[0];
    inside = true;
    ntr_call(c, st::addresses().pad_by_fn);
    inside = false;
    if ((g_held & (kB | kY)) == (kB | kY) || (g_held & kX)) ntr_wr32(c, obj + 0x58, 5);
    return 1;
}

// Overlay 26 func_ov026_02102924 (r0 = a TrainSpeedPreset index; returns the preset: zeldaret/st
// src/026_Train/code_02102924.cpp), `instead`. d0k3's QoL patch's train overdrive, done here: the Default preset's
// speeds (each a target speed and its acceleration) as the buttons have them when the game asks for it - 2nd gear and
// reverse 1.5 times the game's, L or R held a boost (1st and 2nd gear 4 times the game's 2nd, reverse 4 times its
// reverse), and L + R together while boosting 8 times, until both are let go. After a boost the train coasts back
// to its speed (the patch brakes it hard). With Button actions off the game's own values are put back.
namespace {
constexpr uint32_t kL = 0x200, kR = 0x100;
struct TrainSpeeds {
    int32_t reverse, reverse_acc, slow, slow_acc, fast, fast_acc, decel;  // (+0x00 +0x04 +0x10 +0x14 +0x18 +0x1C +0x24)
};
constexpr TrainSpeeds kGame = {-143, 50, 115, 50, 193, 20, 12};     // the game's Default preset
constexpr TrainSpeeds kTuned = {-215, 72, 115, 50, 289, 30, 18};    // without a boost
constexpr TrainSpeeds kBoost = {-572, 100, 772, 80, 772, 80, 18};   // L or R held
constexpr TrainSpeeds kBoost8 = {-572, 100, 772, 80, 1544, 160, 18};  // L + R, then either held
bool g_train_set = false;   // the preset holds our values
bool g_train_8 = false;     // the 8x boost is on
}  // namespace

extern "C" int st_train_speed(NtrCpu* c) {
    if (inside) return 0;
    const uint32_t index = c->r[0];
    inside = true;
    ntr_call(c, st::addresses().train_speed_preset);  // (the game's own: r0 = the preset)
    inside = false;
    const uint32_t p = c->r[0];
    if (index != 0 || p - 0x02000000u >= 0x400000u) return 1;  // (the Default preset only, as the patch)
    if (!g_play) {
        if (!g_train_set) return 1;
        g_train_set = false, g_train_8 = false;
    }
    const uint32_t h = g_play ? g_held : 0;
    const bool boost = (h & (kL | kR)) != 0;
    if ((h & (kL | kR)) == (kL | kR)) g_train_8 = true;
    if (!boost) g_train_8 = false;
    const TrainSpeeds& v = !g_play ? kGame : !boost ? kTuned : g_train_8 ? kBoost8 : kBoost;
    ntr_wr32(c, p + 0x00, uint32_t(v.reverse));
    ntr_wr32(c, p + 0x04, uint32_t(v.reverse_acc));
    ntr_wr32(c, p + 0x10, uint32_t(v.slow));
    ntr_wr32(c, p + 0x14, uint32_t(v.slow_acc));
    ntr_wr32(c, p + 0x18, uint32_t(v.fast));
    ntr_wr32(c, p + 0x1C, uint32_t(v.fast_acc));
    ntr_wr32(c, p + 0x24, uint32_t(v.decel));
    if (g_play) g_train_set = true;
    return 1;
}

// ---- A patched build's other places, as a clean one's (Button actions on; USA addresses: hooks.txt, bkie) ----
//
// The patch sends 3 calls to its own routines (which call the clean function themselves, with their own return
// address, and then act on the game's buttons): `at` each of them, the clean function is called as the clean code
// calls it, so its hook above (st_pad_move, st_pad_action, st_pad_by) sees the clean return address.
namespace {
int call_clean(NtrCpu* c, uint32_t ret, uint32_t target) {
    if (!take_over()) return 0;
    c->r[14] = ret;
    ntr_call(c, target);
    return 1;
}
}  // namespace
extern "C" int st_pad_call_move(NtrCpu* c) { return call_clean(c, 0x020BE554u, 0x02096AD4u); }    // ov017 0x020BE550
extern "C" int st_pad_call_action(NtrCpu* c) { return call_clean(c, 0x02088964u, 0x02088834u); }  // ov000 0x02088960
extern "C" int st_pad_call_by(NtrCpu* c) { return call_clean(c, 0x020BCF60u, 0x0218321Cu); }      // ov017 0x020BCF5C

// Its 4 button checks: each loads the held buttons where the clean code loads the pressed ones, and calls a routine of
// its own (Select held and a direction pressed) where the clean code tests the pressed buttons, its branch after it
// turned the other way round. `at` the load, the pressed buttons (r0 = the buttons' address, held first); `at` the
// call, the clean test's flags, for the branch that follows (`branch`: its address).
namespace {
int keys_load(NtrCpu* c, uint32_t offset) {
    if (!take_over()) return 0;
    c->r[0] = ntr_rd16(c, c->r[0] + offset);
    return 1;
}
int keys_test(NtrCpu* c, uint32_t mask, bool taken_if_set, uint32_t branch) {
    if (!take_over()) return 0;
    const uint32_t res = c->r[0] & mask;
    c->n = 0;
    c->z = st::actions::z_for_branch(ntr_rd32(c, branch), (res != 0) == taken_if_set);
    return 1;
}
}  // namespace
// Overlay 24 (AdventureModeManager, func_ov024_020c5544): Right, Down and Select pressed (the patch: Select + Right,
// Select + Down, Select + Up held).
extern "C" int st_pad_keys_load(NtrCpu* c) { return keys_load(c, 0x22); }  // ldrh r0, [r0, #0x22] (the patch: #0x20)
extern "C" int st_pad_keys_right(NtrCpu* c) { return keys_test(c, 0x10, true, 0x020C5988u); }   // tst r0, #0x10; bne
extern "C" int st_pad_keys_down(NtrCpu* c) { return keys_test(c, 0x80, true, 0x020C5A0Cu); }    // tst r0, #0x80; bne
extern "C" int st_pad_keys_select(NtrCpu* c) { return keys_test(c, 0x04, false, 0x020C5B20u); } // tst r0, #4; beq
// Overlay 93 (func_ov093_02175f20): A or Left pressed (the patch: Select held + Left pressed, from the whole word).
extern "C" int st_pad_keys_load93(NtrCpu* c) { return keys_load(c, 2); }  // ldrh r0, [r0, #2] (the patch: ldr r0, [r0])
extern "C" int st_pad_keys_left(NtrCpu* c) { return keys_test(c, 0x21, false, 0x02176014u); }   // tst r0, #0x21; beq

// Phantom Zelda (st_zelda.hpp). Overlay 93 func_ov093_0216b060 (her walk's step; r1 her path record, r2 her position,
// r3 her speed), `before` and `after` at its entry: her point kept ahead the way the stick points, or her wait while a
// path is drawn (and her facing put back after).
namespace {
st::zelda::StepHold g_zelda_hold;

// The floor under the pen of her path (Steer::floor), asked the way the DS's line asks for it (func_ov093_0216a184, which
// draws it: BKIE addresses). Not below -2.4: 0 there, as it does.
void zelda_floor(NtrCpu* c, st::zelda::Steer& s) {
    auto& f = s.floor;
    if (!s.on || !s.drawing || !f.ask) return;
    constexpr uint32_t kRoom = 0x027E0C90, kInRoom = 0x01FFD118, kGround = 0x027E0CD8, kQuery = 0x021787AC;
    const uint32_t g = ntr_rd32(c, kGround), map = g ? ntr_rd32(c, g + 0xC) : 0;
    if (!map) return;
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    c->r[13] -= 32;  // (the spot, a VecFx32, at sp; the question at sp + 16)
    const uint32_t at = c->r[13], ask = at + 16;
    const auto fx = [](float v) { return uint32_t(int32_t(std::lround(v * 4096.0f))); };
    ntr_wr32(c, at, fx(f.x)), ntr_wr32(c, at + 4, fx(f.y)), ntr_wr32(c, at + 8, fx(f.z));
    c->r[0] = kRoom, c->r[1] = at;
    ntr_call(c, kInRoom);
    f.inside = c->r[0] != 0;
    if (f.inside) {
        ntr_wr32(c, ask, kQuery), ntr_wr32(c, ask + 4, 1);
        c->r[0] = map, c->r[1] = at, c->r[2] = 1, c->r[3] = ask;
        ntr_call(c, ntr_rd32(c, ntr_rd32(c, map) + 0x28));
        const int32_t h = int32_t(c->r[0]);
        f.at = h < -0x2666 ? 0.0f : float(h) / 4096.0f;
    } else {
        f.at = f.y;
    }
    std::memcpy(c->r, saved, sizeof saved);
    f.ask = false, f.got = true;
}
}
extern "C" void st_zelda_step_pre(NtrCpu* c) {
    uint32_t r3 = c->r[3];
    g_zelda_hold = st::zelda::step_pre(guest_mem(c), st::zelda::steer(), c->r[1], c->r[2], r3);
    zelda_floor(c, st::zelda::steer());
    c->r[3] = r3;
}
extern "C" void st_zelda_step_post(NtrCpu* c, const uint32_t*) {
    st::zelda::step_post(guest_mem(c), g_zelda_hold);
    g_zelda_hold = {};
}
// What her path sends her into from standing (BKIE ov093 0x02170520: 6 walking, 0x20 a Warp Phantom's eye, 0x24 a Wrecker
// rolling up), `instead`. A Wrecker rolls on through the walk's hold above, so she stays standing till the path is drawn: what
// the game itself answers while the stylus draws (+0x100).
extern "C" int st_zelda_path_state(NtrCpu* c) {
    st::zelda::Steer& s = st::zelda::steer();
    if (!s.on || !s.drawing || st::zelda::kind(guest_mem(c)) != st::zelda::fcc('P', 'M', 'T', 'D')) return 0;
    zelda_floor(c, s);  // (no step of hers to ask in)
    const uint32_t her = ntr_rd32(c, c->r[0] + 0x20);
    ntr_wr8(c, her + 0xE8, 0), ntr_wr16(c, her + 0xEA, 0);  // (not following him, as with the stylus: else she soon turns to that,
    c->r[0] = 2;                                            // and the path is gone)
    return 1;
}

// func_ov093_0216b60c (the DS's path line on the floor) and func_ov093_021691e0 (its end marker), `instead`: not
// drawn while the stick has her (the port fills her path itself).
extern "C" int st_zelda_pathdraw(NtrCpu*) { return st::zelda::skip_path_line(st::zelda::steer()) ? 1 : 0; }
extern "C" int st_zelda_pathmark(NtrCpu*) { return st::zelda::skip_path_line(st::zelda::steer()) ? 1 : 0; }
