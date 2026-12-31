#include "ph_pad_hooks.hpp"
#include "ph_chu_drive.hpp"

#include <utility>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include "act_commit.hpp"
#include "corner_hop.hpp"
#include "ntr/runtime.hpp"
#include "ph_freecam.hpp"
#include "ph_mapobj.hpp"
#include "ph_prompt.hpp"

namespace ph::padhooks {
namespace {

// The two releases (zeldaret/ph config/{usa,eur}): code that moves between them; the data below is the same in both.
struct Addresses {
    uint32_t move_site, init_touch_movement;  // PlayerControl::func_020b7924's call of InitTouchMovement
    uint32_t roll_site, roll_check;           // LinkStateRoll::vfunc_20's call of PlayerControl::func_020b12d0
    uint32_t camera_get;                      // UnkStruct_027e0f64::func_0208b180 (the map's camera)
    uint32_t seller_get;                      // ActorItemSellerBase::GetCurrentSeller (overlay 31, the shops)
    uint32_t touch_on_point;                  // func_0202b8f8: a touch on a point of the world (a shop's ware)?
    uint32_t touch_on_button;                 // func_02034b90: a touch on a 2D button (the shop's Buy / Quit)?
    // A block held (LinkStateInteract's push hold, ov005): its call of PlayerControl::func_020b0778 (the stylus on
    // the push/pull arrows), and the push step's call of PlayerControl::CheckNotTouching (let go after the step).
    uint32_t push_site, push_check, hold_site, not_touching;
    // The same two calls in LinkStateFollow (ov005): the non-block arrow hold, a wall lever's pull (ph_pad_lever).
    // The check and CheckNotTouching are the very functions above, so only the sites are their own.
    uint32_t lever_site, lever_hold_site;
    uint32_t item_picture;  // func_ov014_021537c8(item): loads the item button's big picture (Thumb)
    uint32_t map_act;       // MapManager::func_ov00_0208583c(manager, Vec3p*, act): the map object there is told; -1, or its answer
};
constexpr Addresses kUsa = {0x020B79B0, 0x020B7888, 0x020AEC04, 0x020B1270, 0x0208B120, 0x0217CE7C,
                            0x0202B8E0, 0x02034B4C, 0x0210B0E4, 0x020B0718, 0x0210B284, 0x020B0A54, 0x0210BBC8, 0x0210BD74,
                            0x02153724, 0x020857DC};
constexpr Addresses kEur = {0x020B7A10, 0x020B78E8, 0x020AEC64, 0x020B12D0, 0x0208B180, 0x0217CF1C,
                            0x0202B8F8, 0x02034B90, 0x0210B164, 0x020B0778, 0x0210B304, 0x020B0AB4, 0x0210BC48, 0x0210BDF4,
                            0x021537C8, 0x0208583C};
const Addresses* A = &kUsa;

constexpr uint32_t kCameraHolder = 0x027E0F64;  // UnkStruct_027e0f64* (DTCM)
constexpr uint32_t kPlayerAngle = 0x027E0FAC;   // gPlayerAngle (DTCM): the way Link faces, in the world
constexpr uint32_t kPlayerPos = 0x027E0F94;     // gPlayerPos (DTCM): Link's Vec3p (x, y, z; 4096 = 1)
constexpr uint32_t kControlData = 0x027E0FCC;   // gPlayerControlData (DTCM): the character played now
constexpr uint32_t kControlDatas = 0x027E0FD8;  // gPlayerControlDatas (DTCM): -> {Link's, Gongoron's}
constexpr uint32_t kActorManager = 0x027E0FE4;  // gActorManager (DTCM): ActorManager*
// ActorManager: u16 mMaxActors +0, mMaxActorIndex +4, Actor** mActorTable +0x10. Actor: ActorTypeId mType +4,
// Vec3p mPos +0x48 (include/Actor/ActorManager.hpp, Actor.hpp).
constexpr uint32_t kActorTable = 0x10, kActorMaxIndex = 0x04, kActorMax = 0x00, kActorType = 0x04, kActorPos = 0x48;
// Actor: Cylinder mHitbox +0x7C: Vec3p pos (above the actor's), q20 size +0xC (its radius; <= 0: none - a marker, not
// something there to touch).
constexpr uint32_t kActorHitbox = 0x7C, kActorHitboxSize = 0x88;
// A: whom it is for - the nearest actor whose edge is this close to Link, this near the way he faces.
// (5 units - Link walks over to them, as after a stylus tap - and within 60 degrees of his facing)
constexpr double kReach = 5.0 * 4096, kReachCos = 0.5;
// An enemy with its edge this near, on his level, is A's wherever Link faces (it stands against his side or his back).
constexpr double kAgainst = 1.0 * 4096, kLevel = 1.0 * 4096;
constexpr uint32_t kActorCategory = 0x12C, kEnemy = 2, kPerson = 5;  // (as ph_prompt's actor_verb reads them)
// A held thing (over Link, see aim_actor): this near him across the ground, and this far above his feet.
constexpr double kHeldNear = 1.5 * 4096, kHeldAbove = 0.75 * 4096;
constexpr uint32_t kWorldToScreen = 0x01FFE468; // ITCM: a point of the world -> touch-screen pixels
// PlayerControl's fields (include/Player/PlayerControl.hpp, TouchControl.hpp).
constexpr uint32_t kTouchDist = 0x58, kTouchDuration = 0x60, kTouchFastTime = 0x64, kTouchAngle = 0x6A;
constexpr uint32_t kRun = 0x5F0000, kWalk = 0x060000;  // the stylus's distance from Link (q12): far = run
constexpr int kNear = 0x1E;                            // A: a touch this many pixels in front of Link

constexpr uint32_t kDpad = ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight;
// The block held: its flags, whether it can go away from Link (a push) or come with him (a pull) (Actor +0x159, +0x158);
// a step's size, as the stylus's arrows give it (q12, +: push, -: pull).
constexpr uint32_t kBlockCanPush = 0x159, kBlockCanPull = 0x158;
constexpr int32_t kBlockStep = 0x1000;

bool g_active = false;
bool g_placing = false;
bool g_clean_keys = false;
bool g_adventure_select = false;  // Select opens the adventure menu, not the game's Collection
bool g_adventure_selected = false;  // ... and it was pressed  // the game reads its buttons as a clean dump does (a patched ROM's own checks set aside)
bool g_locked = false;     // locked on (set_lock)
int g_lock_angle = 0;      // ... the way there, the game's angle in the world
float g_lock_far = 0;      // ... how far
int g_walk_angle = -1;     // the way he walks, while he is turned to it (-1: he is not)
constexpr float kLockPace = 0.8f;
float g_stick_x = 0, g_stick_y = 0;  // the analog stick, when pushed past kStickDead (else 0 0)
constexpr float kStickDead = 0.25f, kStickWalk = 0.6f;
int g_item_picture = -1;            // the item whose big picture is to be loaded (load_item_picture); -1 none
bool g_debug = std::getenv("PH_PAD_DEBUG") != nullptr;  // (A's presses and taps in the log)
const ph::mapobj::Typer kNoTypes;  // (no library: every map object unknown)
const ph::mapobj::Typer* g_map_types = nullptr;  // the map objects' types (set_map_types)
bool g_europe = false;                           // the Europe release (set_release)
uint32_t g_held = 0;
uint64_t g_frame = 0;
ntr::ActCommit g_act;   // A with the stick pushed, for what the prompt names: the stick waits (act_commit.hpp)
uint32_t g_act_ref = 0;  // ... that thing
double g_act_look = 0;   // ... and the way it was pushed, in the world
bool g_act_busy = false;  // ... and Link has been on his way to it, or at it
ntr::CornerHop g_corner;  // the direction keys at the corner of a ledge
// What Link carries: A throws it, B puts it down, the way the stick points or else he faces. Asked for by the press
// (ph_pad_interact), given where the game asks what the stylus wants of it (ph_pad_throw, ph_pad_put): the game's throw
// goes as far as the stylus is from him, so A is a stylus well ahead - as far as LinkFarore's reaches for - and nothing on
// the touch screen (its edge, the item's button) is in the way.
enum Drop { kDropNone, kDropThrow, kDropPut };
Drop g_drop = kDropNone;
uint64_t g_drop_frame = 0;
double g_drop_x = 0, g_drop_z = 0;                      // where, from Link (units)
constexpr double kThrowFar = 8.0, kPutNear = 0.6;       // units from Link
constexpr double kThrowLeast = 1.25;                    // the game's nearest throw (func_020b049c)
constexpr double kThrowTap = 1.9;                       // what A's tap in front of him comes to
constexpr uint32_t kTypePot = 0x54535542, kTypeBomb = 0x424F4D42;  // 'TSUB', 'BOMB'
constexpr uint32_t kActorThrowOnly = 0x2C;              // Actor::vfunc_2c: -1, or it is only ever thrown (a pot)
// Posts. Onto one: the stick pushed fully against it this many frames, Link held up by it. Off: the stick pushed fully this many
// (less far only turns him), or A at once.
constexpr uint64_t kPostPush = 6, kPostLeave = 14;
constexpr float kPostReach = 0.85f;  // (touching it: 0.77)
uint64_t g_push = 0;        // the frame he began to push against a post (0: not); where he was last
uint32_t g_push_x = 0, g_push_z = 0;
bool g_push_done = false;   // that push got him on a post, or tried: not again until the stick is let go
bool g_post_new = false;    // on a post, the stick still held as it got him there
int g_post_way = 0;
uint64_t g_post_held = 0;   // the frame the push to get him down began (0: none)
uint64_t g_post_off = 0;    // the frame A had him hop off
constexpr int kTapFrames = 4;  // A's tap in front of Link: this many frames
int g_tap_x = 0, g_tap_y = 0, g_tap_frames = 0;
int g_link_x = -1, g_link_y = -1;  // Link on the touch screen, each frame he can move
uint64_t g_link_frame = 0;         // ... and the frame that place was written on (its age: link_anchor_age)
int g_facing = -1;                 // ... and the way he faces there (0 down the screen, 0x4000 right); -1 not known
uint64_t g_pressed_at[16] = {};  // frame each button was last pressed
uint64_t g_grab_frame = 0;       // the last frame Link held a block (A does not tap then: a tap away from it lets go)
int g_goron_run = -1;            // Gongoron's run on the buttons: its touch duration (goron_touch_duration); -1 none
uint64_t g_goron_frame = 0;      // ... and the frame it was given on
int g_strike = -1;               // his strike's way (set_strike), -1 none
uint32_t g_strike_at = 0;        // whom it is for (an actor), 0 nobody: a roll that way
enum class StrikeTap { None, Asked, Done, Off };  // the tap on them: to do, done (the game does the rest), not possible
StrikeTap g_strike_tap = StrikeTap::None;
int g_camera = -1;               // the camera's angle at the last movement (last_camera)
uint64_t g_rub_frame = 0;        // the last frame a RUB! clash counted the stylus's turns
uint64_t g_frozen_frame = 0;     // the last frame LinkStateDamage's frozen branch ran
bool g_pad_grip = false;         // the last push or pull was the buttons': Link keeps hold after the step
uint64_t g_lever_frame = 0;      // the last frame Link held a pull lever (holding_lever())
bool g_lever_grip = false;       // the last lever pull was the buttons': Link keeps hold after the step

// The shop's wares (ph_shop_ware), as each was last seen: the frame (g_frame) it was seen on.
struct SeenWare {
    ShopWareSpot spot;
    uint64_t frame = 0;
};
std::mutex g_shop_mutex;
std::vector<SeenWare> g_wares;
// Each ware's box where the game takes a touch on it, kept while the ware stays put (found again when it moves).
struct WareArea {
    uint32_t actor = 0;
    int pos[2] = {-1, -1};  // (where the world-to-screen put the ware when it was found; a 2D button: -1 -1)
    bool found = false;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // (x1, y1 past the box)
    uint64_t seen = 0;                   // (the frame (g_frame) it was last seen: gone a while, forgotten)
};
std::vector<WareArea> g_areas;
int g_seller_state = -1;  // the shopkeeper's (ActorItemSellerBase +0x474) when a ware was last seen; -1 none
uint64_t g_seller_frame = 0;

// Each hook takes a press once (a press may land on a frame the game does not look): pressed in the last few frames
// and not taken by this hook yet.
enum Site { kSlash, kRoll, kInteract, kDialog, kLetGo, kSites };
uint64_t g_taken[kSites][16] = {};
// A sword stroke or a roll pressed while Link is still in the last one is kept until he can (kKept frames, as PR 234 did):
// the game asks for the next only near the end. Only those: anywhere else an old press would act late, or twice.
constexpr uint64_t kPressed = 3, kKept = 14, kStroke = 24;
uint64_t g_kept[16] = {};     // the press kept (its frame)
uint64_t g_slash_frame = 0;   // when a stroke was last taken
uint64_t g_control_frame = 0; // the last frame Link was the player's
uint64_t window(Site site, int b) {
    return (site == kSlash || site == kRoll) && g_kept[b] && g_kept[b] == g_pressed_at[b] ? kKept : kPressed;
}
bool take(Site site, uint32_t buttons) {
    for (int b = 0; b < 16; b++) {
        if (!(buttons & (1u << b)) || !g_pressed_at[b] || g_frame - g_pressed_at[b] > window(site, b)) continue;
        if (g_taken[site][b] == g_pressed_at[b]) continue;
        g_taken[site][b] = g_pressed_at[b];
        return true;
    }
    return false;
}

// Whether that hook has such a press to take, left for another.
bool pressed_for(Site site, uint32_t buttons) {
    for (int b = 0; b < 16; b++)
        if ((buttons & (1u << b)) && g_pressed_at[b] && g_frame - g_pressed_at[b] <= window(site, b) && g_taken[site][b] != g_pressed_at[b])
            return true;
    return false;
}

// Each frame Link is the player's: which presses to keep. `rolling`: he is in a roll.
void keep_presses(bool rolling) {
    if (g_frame - g_control_frame > 4) std::memset(g_kept, 0, sizeof g_kept);  // (a message or a scene in between)
    g_control_frame = g_frame;
    const bool stroke = g_slash_frame && g_frame - g_slash_frame <= kStroke;
    for (const int b : {0, 1}) {  // (A, B)
        const uint64_t at = g_pressed_at[b];
        if (!at) continue;
        if (g_frame - at <= 1 && (rolling || stroke)) g_kept[b] = at;
        for (const Site other : {kInteract, kDialog, kLetGo})  // (it did something else)
            if (g_taken[other][b] == at) g_kept[b] = 0;
    }
}

// The D-pad's way as the game's angle (0 down, 0x4000 right, 0x8000 up, 0xC000 left); -1: none.
int dpad_angle(uint32_t held) {
    switch (held & kDpad) {
        case ntr::KeyUp: return 0x8000;
        case ntr::KeyDown: return 0x0000;
        case ntr::KeyLeft: return 0xC000;
        case ntr::KeyRight: return 0x4000;
        case ntr::KeyUp | ntr::KeyRight: return 0x6000;
        case ntr::KeyDown | ntr::KeyRight: return 0x2000;
        case ntr::KeyUp | ntr::KeyLeft: return 0xA000;
        case ntr::KeyDown | ntr::KeyLeft: return 0xE000;
        default: return -1;
    }
}

// The way the stick or the D-pad points on the screen (0 down, 0x4000 right), or -1: neither.
int pad_angle() {
    if (g_stick_x != 0 || g_stick_y != 0)
        return int(std::lround(std::atan2(g_stick_x, g_stick_y) * (65536.0 / 6.283185307179586))) & 0xFFFF;
    return dpad_angle(g_held);
}

// A call into the game from a hook, as a bl from `site` would make it (r0-r3, r12 and lr as the call leaves them).
void bl(NtrCpu* c, uint32_t site, uint32_t target) {
    R(14) = site + 4;
    ntr_call(c, target);
}

// A call into the game that leaves every register as it was (the hook's own extra work).
uint32_t call_kept(NtrCpu* c, uint32_t target, uint32_t r0, uint32_t r1 = 0, uint32_t r2 = 0, uint32_t r3 = 0,
                   uint32_t sp = 0) {
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    const uint32_t flags[5] = {c->n, c->z, c->c, c->v, c->q};
    R(0) = r0, R(1) = r1, R(2) = r2, R(3) = r3;
    if (sp) R(13) = sp;
    R(14) = saved[15];
    ntr_call(c, target);
    const uint32_t result = R(0);
    std::memcpy(c->r, saved, sizeof saved);
    c->n = flags[0], c->z = flags[1], c->c = flags[2], c->v = flags[3], c->q = flags[4];
    return result;
}

// An actor A can be for: not Ciela, nor something Link has thrown or shot.
bool aim_type(uint32_t t) {
    auto id = [](const char* s) { return uint32_t(s[0]) << 24 | uint32_t(s[1]) << 16 | uint32_t(s[2]) << 8 | uint32_t(s[3]); };
    static const uint32_t kSkip[] = {id("NULL"), id("NAVI"), id("FCNV"), id("WSNV"), id("PLDM"),
                                     id("ARRW"), id("BOMB"), id("BMTY")};
    for (uint32_t s : kSkip)
        if (t == s) return false;
    return t != 0;
}

// The actor A is for (its address in guest memory), or 0: the nearest in reach, the way Link faces.
uint32_t aim_actor(NtrCpu* c, int facing) {
    const uint32_t mgr = ntr_rd32(c, kActorManager);
    if (mgr < 0x02000000 || mgr >= 0x02400000) return 0;
    const uint32_t table = ntr_rd32(c, mgr + kActorTable);
    if (table < 0x02000000 || table >= 0x02400000) return 0;
    const uint32_t count = std::min<uint32_t>(ntr_rd32(c, mgr + kActorMaxIndex) + 1, ntr_rd16(c, mgr + kActorMax));
    const double lx = double(int32_t(ntr_rd32(c, kPlayerPos))), lz = double(int32_t(ntr_rd32(c, kPlayerPos + 8)));
    const double ly = double(int32_t(ntr_rd32(c, kPlayerPos + 4)));
    const double r = double(facing) * (6.283185307179586 / 65536.0), fx = std::sin(r), fz = std::cos(r);
    uint32_t best = 0;
    double best_score = 1e30;
    for (uint32_t i = 0; i < count && i < 1024; i++) {
        const uint32_t a = ntr_rd32(c, table + 4 * i);
        if (a < 0x02000000 || a >= 0x02400000) continue;
        const uint32_t type = ntr_rd32(c, a + kActorType);
        if (!aim_type(type)) continue;
        const double dx = double(int32_t(ntr_rd32(c, a + kActorPos))) - lx;
        const double dz = double(int32_t(ntr_rd32(c, a + kActorPos + 8))) - lz;
        const double d = std::hypot(dx, dz);
        const double size = double(int32_t(ntr_rd32(c, a + kActorHitboxSize)));
        if (d < 1.0 || d > 7.0 * 4096) continue;
        // Something Link holds up (a barrel, a pot): over his own footprint and above his head. Then A aims at
        // nothing at all, not even someone else in reach: it taps directly in front of him, and he throws it
        // straight ahead.
        const double above = double(int32_t(ntr_rd32(c, a + kActorPos + 4))) - ly;
        if (d < kHeldNear && above > kHeldAbove) {
            if (g_debug)
                std::fprintf(stderr, "pad: A skips %c%c%c%c, held (%.2f units off, %.2f up): straight ahead\n",
                             char(type >> 24), char(type >> 16), char(type >> 8), char(type), d / 4096.0,
                             above / 4096.0);
            return 0;
        }
        const double cosine = (dx * fx + dz * fz) / d, edge = d - std::max(0.0, size);
        if (g_debug)
            std::fprintf(stderr, "pad: A sees %c%c%c%c at %.2f units (hitbox %.2f), %.0f degrees off\n",
                         char(type >> 24), char(type >> 16), char(type >> 8), char(type), d / 4096.0, size / 4096.0,
                         std::acos(std::clamp(cosine, -1.0, 1.0)) * 57.29577951308232);
        const bool ahead = cosine >= kReachCos;
        const bool against =
            edge <= kAgainst && std::abs(above) <= kLevel && ntr_rd32(c, a + kActorCategory) == kEnemy;
        if (size <= 0 || edge > kReach || (!ahead && !against)) continue;
        // (near, and straight ahead, first; one against his side after any as near ahead of him)
        const double score = (ahead ? edge : std::max(edge, 0.0) + kAgainst) * (2.0 - cosine);
        if (score < best_score) best_score = score, best = a;
    }
    return best;
}

// Gongoron is the one played (not Link).
bool gongoron_played(NtrCpu* c) {
    const uint32_t data = ntr_rd32(c, kControlData), datas = ntr_rd32(c, kControlDatas);
    if (!data || datas < 0x02000000 || datas >= 0x02400000) return false;
    return data == ntr_rd32(c, datas + 4);
}

// The map's camera's angle around the vertical (the D-pad's directions are the screen's), the free camera's turn in it.
int camera_angle(NtrCpu* c) {
    const uint32_t holder = ntr_rd32(c, kCameraHolder);
    if (!holder) return 0;
    const uint32_t camera = call_kept(c, A->camera_get, holder);
    if (!camera) return 0;
    return int(int16_t(ntr_rd16(c, camera + 0x200 + 0x26))) + ph::freecam::game_angle(ph::freecam::applied_yaw());
}

}  // namespace

void set_release(bool europe) {
    A = europe ? &kEur : &kUsa;
    g_europe = europe;
}

void set_map_types(const ph::mapobj::Typer* types) { g_map_types = types; }

bool shop_wares(std::vector<ShopWareSpot>& out, int& seller_state) {
    out.clear();
    std::lock_guard<std::mutex> lock(g_shop_mutex);
    // (seen this frame or the last two: the game may skip an update; older ones have gone)
    g_wares.erase(std::remove_if(g_wares.begin(), g_wares.end(),
                                 [](const SeenWare& w) { return w.frame + 2 < g_frame; }),
                  g_wares.end());
    for (const SeenWare& w : g_wares) out.push_back(w.spot);
    seller_state = g_seller_frame + 2 >= g_frame ? g_seller_state : -1;
    return !out.empty();
}
void set_active(bool on) { g_active = on; }
void set_placing(bool on) { g_placing = on; }
void set_clean_keys(bool on) { g_clean_keys = on; }
void set_adventure_select(bool on) { g_adventure_select = on; }
bool take_adventure_select() { return std::exchange(g_adventure_selected, false); }
void load_item_picture(int item) { g_item_picture = item; }
void set_debug(bool on) { g_debug = on; }
bool debug() { return g_debug; }

bool link_on_screen(int& x, int& y) {
    if (g_link_x < 0) return false;
    x = g_link_x, y = g_link_y;
    return true;
}

uint64_t link_anchor_age() { return g_link_x < 0 ? ~uint64_t(0) : g_frame - g_link_frame; }

bool link_facing(float& x, float& y) {
    if (g_facing < 0) return false;
    const double r = double(g_facing) * (6.283185307179586 / 65536.0);
    x = float(std::sin(r)), y = float(std::cos(r));
    return true;
}

bool rub_clash() { return g_rub_frame != 0 && g_frame - g_rub_frame <= 4; }  // (a tick every second frame)
void set_strike(int angle, uint32_t target, bool fresh) {
    g_strike = angle < 0 ? -1 : angle & 0xFFFF;
    if (g_strike < 0) target = 0;
    if (!target) g_strike_tap = StrikeTap::None;
    else if (fresh || target != g_strike_at) g_strike_tap = StrikeTap::Asked;
    g_strike_at = target;
}
uint32_t strike_refused() { return g_strike_tap == StrikeTap::Off ? g_strike_at : 0; }
int last_camera() { return g_camera; }
bool frozen() { return g_frozen_frame != 0 && g_frame - g_frozen_frame <= 4; }  // (the same tick)
bool holding_block() { return g_grab_frame != 0 && g_frame - g_grab_frame <= 2; }
bool holding_lever() { return g_lever_frame != 0 && g_frame - g_lever_frame <= 2; }

bool tap(int& x, int& y) {
    if (g_tap_frames <= 0) return false;
    if (g_debug && g_tap_frames == kTapFrames) std::fprintf(stderr, "pad: A taps %d,%d\n", g_tap_x, g_tap_y);
    g_tap_frames--;
    x = g_tap_x, y = g_tap_y;
    return true;
}

void set_lock(const Locked* to) {
    g_locked = to != nullptr;
    if (to) g_lock_angle = int(std::lround(to->angle * (65536.0f / 6.2831853f))) & 0xFFFF, g_lock_far = to->distance;
}
uint32_t stick_distance(float tilt) {
    const float d = (34.0f + 56.0f * std::clamp(tilt, 0.0f, 1.0f)) / 80.0f, speed = std::min(1.0f, d * d);
    // (the game: speed = (distance / 80)^2, less 1 for a touch that has only just begun, as ours always has)
    return speed >= 1.0f ? kRun : uint32_t(std::lround(80.0f * std::sqrt(1.0f + speed) * 4096.0f));
}
// The same game speed (0 to 1), `pace` of it.
static uint32_t slower(uint32_t dist, float pace) {
    const float d = float(dist) / (4096.0f * 80.0f), speed = std::clamp(d * d - 1.0f, 0.0f, 1.0f) * pace;
    return uint32_t(std::lround(80.0f * std::sqrt(1.0f + speed) * 4096.0f));
}
void set_stick(float x, float y) {
    const bool pushed = std::hypot(x, y) > kStickDead;
    g_stick_x = pushed ? x : 0.0f, g_stick_y = pushed ? y : 0.0f;
}

void set_buttons(uint32_t held, uint32_t pressed) {
    g_frame++;
    // (the stick pushed is a direction held, as the D-pad's nearest of eight ways)
    if (g_stick_x != 0 || g_stick_y != 0) {
        const float d = 0.38268343f * std::hypot(g_stick_x, g_stick_y);  // sin(22.5 degrees)
        if (g_stick_x < -d) held |= ntr::KeyLeft;
        if (g_stick_x > d) held |= ntr::KeyRight;
        if (g_stick_y < -d) held |= ntr::KeyUp;
        if (g_stick_y > d) held |= ntr::KeyDown;
    }
    // (on his way to what A was for: the stick waits)
    if (g_act.on()) {
        const int way = dpad_angle(held);
        const double r = double(way) * (6.283185307179586 / 65536.0);
        const bool stick = g_stick_x != 0 || g_stick_y != 0;
        g_act.step(g_frame, stick ? g_stick_x : way < 0 ? 0.0f : float(std::sin(r)),
                   stick ? g_stick_y : way < 0 ? 0.0f : float(std::cos(r)),
                   (pressed & (ntr::KeyB | ntr::KeyX | ntr::KeyL | ntr::KeyR)) != 0 || !g_active);
        if (g_act.on()) g_stick_x = g_stick_y = 0, held &= ~kDpad;
        else if (g_debug) std::fprintf(stderr, "pad: the stick has Link back (frame %llu)\n", (unsigned long long)g_frame);
    }
    g_held = held;
    if (g_debug && (pressed & ntr::KeyA))
        std::fprintf(stderr, "pad: A pressed (held %03x, active %d)\n", unsigned(held), g_active ? 1 : 0);
    for (int b = 0; b < 16; b++)
        if (pressed & (1u << b)) g_pressed_at[b] = g_frame;
}

}  // namespace ph::padhooks

using namespace ph::padhooks;

// A RUB! clash's own state, before each tick of it (rub_clash()). Only looks.
extern "C" void ph_rub_clash(NtrCpu*) { g_rub_frame = g_frame; }

// Link frozen: the start of LinkStateDamage::vfunc_1c's frozen branch, each tick, before it asks whether the stylus
// turned (frozen()). Only looks: the game's own instruction runs after it.
extern "C" int ph_rub_frozen(NtrCpu*) {
    g_frozen_frame = g_frame;
    return 0;
}

// The touch screen's own buttons while he is played: Menu, the portrait, the item.
static bool on_button(int x, int y) { return (y >= 164 && x < 64) || (y < 28 && ((x >= 104 && x < 152) || x >= 216)); }

// The movement: after InitTouchMovement, the D-pad holds the stylus far that way (a run), or near with Y (a walk), as
// the screen shows it (the camera's angle added). Select held: the D-pad is the screens'. Gongoron's run also counts how
// long it is held, which is what makes him roll; Link's touch stays a new one each frame.
extern "C" int ph_pad_move(NtrCpu* c) {
    if (!g_active) return g_corner.stop(), 0;
    bl(c, A->move_site, A->init_touch_movement);
    // The stick's exact way (0 down the screen, 0x4000 right), else the D-pad's.
    const bool stick = g_stick_x != 0 || g_stick_y != 0, goron = gongoron_played(c), strike = g_strike >= 0 && goron;
    // (a strike at someone is a tap on them, ph_pad_interact: the game rolls him there and jumps, and a stylus held
    // anywhere would call it off)
    if (strike && (g_strike_tap == StrikeTap::Asked || g_strike_tap == StrikeTap::Done)) {
        g_goron_run = -1;
        return g_corner.stop(), 1;
    }
    int angle = strike ? g_strike : pad_angle();
    // (A on a post, the stick at rest: he hops off the way he faces, if the game sees a push that way)
    const bool hop = !strike && g_post_off && g_frame - g_post_off <= 6;
    if (hop && angle < 0) angle = g_facing;
    if (angle < 0 || (!strike && (g_held & ntr::KeySelect))) {
        g_goron_run = -1;
        return g_corner.stop(), 1;
    }
    const uint32_t pc = R(4);
    const bool walk = !hop && !strike && ((g_held & ntr::KeyY) || (stick && std::hypot(g_stick_x, g_stick_y) < kStickWalk));
    if (stick || walk || hop || strike) g_corner.stop();
    else angle = g_corner.run(g_frame, angle, int32_t(ntr_rd32(c, kPlayerPos)), int32_t(ntr_rd32(c, kPlayerPos + 8)));
    const bool smooth = stick && !hop && !(g_held & ntr::KeyY) && !goron;
    uint32_t dist = smooth ? stick_distance(std::hypot(g_stick_x, g_stick_y)) : walk ? kWalk : kRun;
    // (locked on: a little slower round it or away from it)
    if (g_locked && !goron && std::abs(int(int16_t(uint16_t(angle + camera_angle(c) - g_lock_angle)))) > 0x1800) dist = slower(dist, kLockPace);
    ntr_wr32(c, pc + kTouchDist, dist);
    ntr_wr16(c, pc + kTouchAngle, uint32_t(strike ? angle : angle + camera_angle(c)) & 0xFFFF);
    int duration = 0;
    if (gongoron_played(c)) {
        if (walk || g_frame - g_goron_frame > 3) g_goron_run = -1;  // (or a while since: the stylus, a scene)
        duration = goron_touch_duration(g_goron_run, !walk);
        if (strike) duration = std::max(duration, kGoronRolls);
        g_goron_run = walk ? -1 : duration;
        g_goron_frame = g_frame;
    } else {
        g_goron_run = -1;
    }
    ntr_wr16(c, pc + kTouchDuration, uint32_t(duration));
    ntr_wr16(c, pc + kTouchFastTime, 0);
    g_act.walked(g_frame);
    return 1;
}

// The sword: where the game finds no stroke of the stylus, B is one - a wide slash, or with the D-pad a long one.
extern "C" int ph_pad_slash(NtrCpu* c) {
    if (!g_active || !take(kSlash, ntr::KeyB)) return 0;  // (0: "mov r0, #0", no stroke)
    g_slash_frame = g_frame;
    if (g_locked) ntr_wr16(c, kPlayerAngle, uint32_t(g_lock_angle)), g_walk_angle = -1;  // (at it)
    const uint32_t kind = (g_held & kDpad) ? 3 : 2;
    ntr_wr32(c, R(5), kind);  // *pCardinal
    R(0) = 1;
    return 1;
}

// The spin attack: Y + B held (or X) is the circle drawn around Link.
extern "C" int ph_pad_spin(NtrCpu* c) {
    if (!g_active) return 0;
    ntr_wr8(c, R(0) + 4, R(1) & 0xFF);
    const uint32_t yb = ntr::KeyY | ntr::KeyB;
    if ((g_held & yb) == yb || (g_held & ntr::KeyX)) ntr_wr32(c, R(0) + 4, 1);
    return 1;
}

// The roll: A with the D-pad held.
extern "C" int ph_pad_roll(NtrCpu* c) {
    if (!g_active) return 0;
    bl(c, A->roll_site, A->roll_check);
    if ((g_held & kDpad) && take(kRoll, ntr::KeyA)) R(0) = 1;
    return 1;
}

// A or B pressed while Link carries something: whether that is all the press is for.
static bool drop_asked(NtrCpu* c) {
    const auto peek = [c](uint32_t a) { return ntr_rd32(c, a); };
    const bool a = pressed_for(kInteract, ntr::KeyA), b = !a && pressed_for(kSlash, ntr::KeyB);
    if ((!a && !b) || (g_held & ntr::KeySelect)) return false;
    const uint32_t held = ph::prompt::carried(peek);
    if (!held) return false;
    const uint32_t table = ntr_rd32(c, held), fn = table ? ntr_rd32(c, table + kActorThrowOnly) : 0;
    const bool throw_only = fn != 0 && call_kept(c, fn, held, 0, 0, 0, R(13) - 0x50) != 0xFFFFFFFFu;
    const int way = pad_angle();
    const double look = (way < 0 ? double(ntr_rd16(c, kPlayerAngle)) : double((way + camera_angle(c)) & 0xFFFF)) *
                        (6.283185307179586 / 65536.0);
    const auto world = [c](uint32_t at) { return float(int32_t(ntr_rd32(c, kPlayerPos + at))) / 4096.0f; };
    float tx = 0, tz = 0;
    // Pots, barrels and rocks (all 'TSUB' once lifted) and bombs go far. The rest - the Boss Key, a crystal, a Force Gem -
    // has its place to go: standing, A stays the tap in front of him it always was, and no enemy is thrown one.
    const uint32_t type = ntr_rd32(c, held + kActorType);
    const bool light = type == kTypePot || type == kTypeBomb;
    const bool at_lock = light && a && g_locked && g_lock_far <= kThrowFar;  // (whichever way he walks)
    if (at_lock) {
        const float to = float(g_lock_angle) * (6.2831853f / 65536.0f);
        tx = std::sin(to) * g_lock_far, tz = std::cos(to) * g_lock_far;
    }
    // (its place: on it, and the game sets it there, ph_pad_release)
    ph::prompt::Place place;
    const bool placed = a && ph::prompt::place_by(peek, held, world(0), world(4), world(8), float(look), place);
    if (placed) tx = place.x - world(0), tz = place.z - world(8);
    const bool target = placed || at_lock ||
                        (light && a && ph::prompt::throw_target(peek, held, world(0), world(4), world(8), float(look), tx, tz));
    if (!light && !target && a && way < 0) return false;
    a ? take(kInteract, ntr::KeyA) : take(kSlash, ntr::KeyB);
    if (a) take(kRoll, ntr::KeyA);
    g_drop = a || throw_only ? kDropThrow : kDropPut, g_drop_frame = g_frame;
    const double far = g_drop == kDropPut ? kPutNear : !a ? kThrowLeast : light ? kThrowFar : kThrowTap;
    g_drop_x = target ? double(tx) : std::sin(look) * far, g_drop_z = target ? double(tz) : std::cos(look) * far;
    if (g_debug) std::fprintf(stderr, "pad: %s what he carries (frame %llu)\n", a ? "throws" : "puts down", (unsigned long long)g_frame);
    return true;
}
static int drop(NtrCpu* c, Drop which) {
    if (!g_active || g_drop != which || g_frame - g_drop_frame > 6) return 0;
    g_drop = kDropNone;
    const uint32_t out = R(1);
    ntr_wr32(c, out, uint32_t(int32_t(std::lround(g_drop_x * 4096))));
    ntr_wr32(c, out + 4, 0);
    ntr_wr32(c, out + 8, uint32_t(int32_t(std::lround(g_drop_z * 4096))));
    R(0) = 1;
    return 1;
}
extern "C" int ph_pad_throw(NtrCpu* c) { return drop(c, kDropThrow); }
extern "C" int ph_pad_put(NtrCpu* c) { return drop(c, kDropPut); }

// What he throws leaves his hands (r0 the state, its +0x18 where to, from him; r2 whether the game looks for its place there).
// The game looks only after a tap right on a pedestal's top or on the Boss Key's lock. Any other throw, a tap on the block
// under that top too, hits the block and falls down before it. So a throw that goes to its place is one the game looks for.
constexpr uint32_t kActPlace = 11;  // (what a tap on such a place is, to the game)
extern "C" void ph_pad_release(NtrCpu* c) {
    if (!g_placing || (R(2) & 0xFF)) return;
    const auto peek = [c](uint32_t a) { return ntr_rd32(c, a); };
    const uint32_t held = ph::prompt::carried(peek), offset = R(0) + 0x18;
    const auto world = [&](uint32_t at) { return float(int32_t(peek(kPlayerPos + at))) / 4096.0f; };
    const auto to = [&](uint32_t at) { return world(at) + float(int32_t(peek(offset + at))) / 4096.0f; };
    ph::prompt::Place p;
    if (!held || !ph::prompt::place_at(peek, held, world(0), world(4), world(8), to(0), to(8), p)) return;
    // What a tap on it does first (LinkStateFollow::vfunc_20): the place is told, and waits for the gem or key. If it takes
    // none, the throw is left a throw.
    const float at[3] = {p.x, p.y, p.z};
    const uint32_t point = (R(13) - 0x40) & ~7u;
    for (uint32_t i = 0; i < 3; i++) ntr_wr32(c, point + 4 * i, uint32_t(int32_t(std::lround(at[i] * 4096.0f))));
    if (call_kept(c, A->map_act, peek(ph::mapobj::kMapManager), point, kActPlace, 0, point - 0x40) == 0xFFFFFFFFu) return;
    for (uint32_t i = 0; i < 3; i++) ntr_wr32(c, offset + 4 * i, peek(point + 4 * i) - peek(kPlayerPos + 4 * i));
    R(2) = 1;
    if (g_debug) std::fprintf(stderr, "pad: it goes in its place (frame %llu)\n", (unsigned long long)g_frame);
}

// The stick or the D-pad pushed as far as makes Link run.
static bool pushed_fully() {
    return pad_angle() >= 0 && !(g_held & (ntr::KeySelect | ntr::KeyY)) &&
           ((g_stick_x == 0 && g_stick_y == 0) || std::hypot(g_stick_x, g_stick_y) >= kStickWalk);
}

// Each frame Link is the player's: how long the stick has been pushed, on a post and against one.
static void step_posts(NtrCpu* c, bool on_post) {
    const auto peek = [c](uint32_t a) { return ntr_rd32(c, a); };
    const int way = pad_angle();
    const uint32_t x = ntr_rd32(c, kPlayerPos), z = ntr_rd32(c, kPlayerPos + 8);
    // (they are round: he slides about one, slower than the 0.17 of a unit a tick of a run)
    const bool slowed = std::hypot(double(int32_t(x - g_push_x)), double(int32_t(z - g_push_z))) < 540;
    g_push_x = x, g_push_z = z;
    if (!on_post) {
        g_post_new = true, g_post_held = 0;
        if (way >= 0) g_post_way = way;
        if (way < 0) g_push_done = g_act.on() && g_push_done;
        if (!pushed_fully() || !slowed || g_push_done || g_act.on() || ph::prompt::link_state(peek) != 0 ||
            ph::prompt::carrying(peek)) {
            g_push = 0;
            return;
        }
        const auto world = [&](uint32_t at) { return float(int32_t(ntr_rd32(c, kPlayerPos + at))) / 4096.0f; };
        const double look = double((way + camera_angle(c)) & 0xFFFF);
        const uint32_t post = ph::prompt::post_ahead(peek, world(0), world(4), world(8), float(look * (6.283185307179586 / 65536.0)), kPostReach);
        g_push = !post ? 0 : g_push ? g_push : g_frame;
        if (!g_push || g_frame - g_push < kPostPush) return;
        const double r = double(way) * (6.283185307179586 / 65536.0);
        g_push_done = true, g_act.begin(g_frame, float(std::sin(r)), float(std::cos(r)));
        g_act_ref = post, g_act_look = look, g_act_busy = false;
        if (g_debug) std::fprintf(stderr, "pad: the stick has him hop on a post (frame %llu)\n", (unsigned long long)g_frame);
        return;
    }
    g_push = 0, g_push_done = false;
    if (g_act.on()) return g_act.end();  // (he is up: the stick has him back from the next frame, as it is held)
    // (the push that got him up does not get him down on the other side: let go, or another way, first)
    if (way < 0 || std::abs(int(int16_t(uint16_t(way - g_post_way)))) > 0x2AAA) g_post_new = false;
    g_post_held = g_post_new || !pushed_fully() ? 0 : g_post_held ? g_post_held : g_frame;
}

// On a post, the stick pushed (LinkStateFollow asks whether the stylus is held away from Link): whether he hops down that way.
extern "C" int ph_pad_post(NtrCpu* c) {
    if (!g_active || pad_angle() < 0) {
        if (!g_active || !g_post_off || g_frame - g_post_off > 6) return 0;  // (the stylus: the game's own)
    }
    R(0) = (g_post_off && g_frame - g_post_off <= 6) || (g_post_held && g_frame - g_post_held >= kPostLeave);
    if (R(0)) {
        g_post_off = 0, g_post_held = 0;
        if (g_debug) std::fprintf(stderr, "pad: hops off the post (frame %llu)\n", (unsigned long long)g_frame);
    }
    return 1;
}

// After Link's update: locked on, he looks at it. The way he walks is kept for the next one (face_back), where the game
// turns him from it. At rest he stays as he looks.
extern "C" void ph_pad_face(NtrCpu* c) {
    ph_chu_send(c);  // ("Bombchu: Drive it")
    g_walk_angle = -1;
    if (!g_active || !g_locked || g_act.on() || g_frame - g_control_frame > 4 || g_frame - g_grab_frame <= 2 || holding_lever() ||
        rub_clash() || frozen()) return;
    if (ph::prompt::link_state([c](uint32_t a) { return ntr_rd32(c, a); }) != 0) return;
    g_walk_angle = int(ntr_rd16(c, kPlayerAngle));
    ntr_wr16(c, kPlayerAngle, uint32_t(g_lock_angle));
}
static void face_back(NtrCpu* c) {
    if (g_walk_angle >= 0 && pad_angle() >= 0) ntr_wr16(c, kPlayerAngle, uint32_t(g_walk_angle));
    g_walk_angle = -1;
}

// A: a touch just in front of Link, the way he faces - whoever or whatever is there. With the stick or the D-pad pushed it
// is the roll (ph_pad_roll), unless the prompt names something that way and no enemy is near: then he stands a moment,
// the tap is on that, and the stick waits (act_commit.hpp).
extern "C" int ph_pad_interact(NtrCpu* c) {
    if (!g_active) return 0;
    const uint32_t pc = R(4);
    ntr_wr16(c, pc + 0x62, R(1) & 0xFFFF);  // (the instruction's own work)
    // Link on the touch screen, every frame (where an item's pointer starts): the game's own world-to-screen (its
    // arguments as its caller has them here).
    const uint32_t sp = R(13), out = sp - 0x20, point = sp - 0x30, call_sp = sp - 0x50;
    call_kept(c, kWorldToScreen, R(5), sp + 0x2C, out + 4, out, call_sp);
    int y = int(int16_t(ntr_rd16(c, out))), x = int(int16_t(ntr_rd16(c, out + 4)));
    if (x >= 0 && x < 256 && y >= 0 && y < 192) g_link_x = x, g_link_y = y, g_link_frame = g_frame;
    // (his facing as the screen shows it: the world's angle less the camera's, as ph_pad_move adds it - the item-aware
    // aiming's default aim, ph_aim.cpp)
    g_camera = camera_angle(c) & 0xFFFF;
    g_facing = (int(ntr_rd16(c, kPlayerAngle)) - g_camera) & 0xFFFF;
    // A tap on a point of the world, where it is on the touch screen; false when it is not on it.
    int tx = 0, ty = 0;
    const auto tap_at = [&](uint32_t wx, uint32_t wy, uint32_t wz) {
        ntr_wr32(c, point, wx);
        ntr_wr32(c, point + 4, wy);
        ntr_wr32(c, point + 8, wz);
        call_kept(c, kWorldToScreen, R(5), point, out + 4, out, call_sp);
        ty = int(int16_t(ntr_rd16(c, out))), tx = int(int16_t(ntr_rd16(c, out + 4)));
        if (tx < 0 || tx >= 256 || ty < 0 || ty >= 192) return false;
        g_tap_x = tx, g_tap_y = ty, g_tap_frames = kTapFrames;
        return true;
    };
    // Gongoron's strike at an enemy: a tap on them, as with the stylus - near them he jumps, and only that hurts some
    // (Dongorongo's side). Where the touch screen has a button, or off it: a roll that way instead (ph_pad_move).
    if (g_strike_tap == StrikeTap::Asked) {
        const uint32_t a = g_strike_at;
        const int32_t up = std::clamp(int32_t(ntr_rd32(c, a + kActorHitbox + 4)), 1024, 8192);
        g_strike_tap = StrikeTap::Off;
        for (const int32_t h : {up, int32_t(0)})  // (their middle, or their feet when a button is over that)
            if (g_strike_tap == StrikeTap::Off && gongoron_played(c) &&
                tap_at(ntr_rd32(c, a + kActorPos), ntr_rd32(c, a + kActorPos + 4) + uint32_t(h), ntr_rd32(c, a + kActorPos + 8)) &&
                !on_button(tx, ty))
                g_strike_tap = StrikeTap::Done;
        if (g_strike_tap == StrikeTap::Off) g_tap_frames = 0;
        if (g_debug) std::fprintf(stderr, "pad: strike %s %d,%d\n", g_strike_tap == StrikeTap::Done ? "taps" : "rolls, not a tap at", tx, ty);
        return 1;
    }
    if (g_locked) g_facing = (g_lock_angle - camera_angle(c)) & 0xFFFF;
    face_back(c);
    // (holding a block or a lever: no tap - one off it lets it go; the direction and B do its moves, ph_pad_push,
    // ph_pad_lever)
    if (g_frame - g_grab_frame <= 2 || holding_lever()) {
        g_act.end();
        return 1;
    }
    if (drop_asked(c)) return 1;
    const auto peek = [c](uint32_t a) { return ntr_rd32(c, a); };
    keep_presses(ph::prompt::link_state(peek) == 4);
    const auto world = [c](uint32_t at) { return float(int32_t(ntr_rd32(c, kPlayerPos + at))) / 4096.0f; };
    // The way A looks for something: the way he faces, or with the stick pushed the way it points.
    double look = double(ntr_rd16(c, kPlayerAngle));
    bool due = false;
    if (g_act.on()) {
        g_act.seen(g_frame);
        const int state = ph::prompt::link_state(peek);
        const bool busy = state == 2 || state == 3;
        if (ph::prompt::carrying(peek) || (g_act_busy && !busy)) g_act.end();  // (it is done)
        g_act_busy = busy;
        due = g_act.tap_due(g_frame);
    }
    const bool on_post = ph::prompt::on_post(peek);
    step_posts(c, on_post);
    due = due && g_act.on();
    if (on_post && pressed_for(kInteract, ntr::KeyA) && !(g_held & ntr::KeySelect)) {
        // (A with nothing to act on that way)
        const int way = pad_angle();
        const double to = way >= 0 ? double((way + camera_angle(c)) & 0xFFFF) : look;
        const auto [t, enemy] = ph::prompt::choose(peek, !g_map_types ? kNoTypes : *g_map_types, world(0), world(4),
                                                   world(8), float(to) * (6.283185307179586f / 65536.0f), 0);
        if ((!t.on || t.verb == ph::prompt::Verb::Blow) && !enemy) {
            take(kInteract, ntr::KeyA), take(kRoll, ntr::KeyA);
            g_post_off = g_frame;
            return 1;
        }
    }
    if (const int way = pad_angle(); way >= 0 && !due) {
        if ((!pressed_for(kInteract, ntr::KeyA) && !(g_kept[0] && pressed_for(kRoll, ntr::KeyA))) || (g_held & ntr::KeySelect)) return 1;
        look = double((way + camera_angle(c)) & 0xFFFF);
        if (ph::prompt::enemy_near(peek, world(0), world(4), world(8))) return 1;
        const auto t = ph::prompt::choose(peek, !g_map_types ? kNoTypes : *g_map_types, world(0), world(4), world(8),
                                          float(look) * (6.283185307179586f / 65536.0f), ph::prompt::held_target()).target;
        if (!t.on || t.verb == ph::prompt::Verb::Blow) return 1;  // (a roll)
        take(kInteract, ntr::KeyA), take(kRoll, ntr::KeyA);
        const double r = double(way) * (6.283185307179586 / 65536.0);
        g_act.begin(g_frame, float(std::sin(r)), float(std::cos(r)));
        g_act_ref = t.ref, g_act_look = look, g_act_busy = false;
        if (g_debug) std::fprintf(stderr, "pad: A with the stick acts (verb %d, frame %llu)\n", int(t.verb), (unsigned long long)g_frame);
        if (!g_act.tap_due(g_frame)) return 1;
        due = true;
    }
    if (due) g_act.tapped(g_frame), look = g_act_look;
    else if (!take(kInteract, ntr::KeyA)) return 1;
    if (g_debug) std::fprintf(stderr, "pad: A taken at the touch check\n");
    const int stored = int(ntr_rd16(c, kPlayerAngle)), cam = camera_angle(c);
    // What the prompt would name (ph_prompt's choose, the acting half of LinkFarore's design, whose showing half is the
    // prompt), or the enemy he faces. The map objects' types: ph_mapobj.hpp.
    // A candle or a windmill is blown at, which a tap does not do.
    uint32_t actor = 0;
    if (due && ph::prompt::is_post(peek, g_act_ref)) {
        const uint32_t up = uint32_t(std::lround(ph::prompt::kObjectTap * 4096));
        if (!tap_at(ntr_rd32(c, g_act_ref + 0x18), ntr_rd32(c, g_act_ref + 0x1C) + up, ntr_rd32(c, g_act_ref + 0x20))) g_act.end();
        return 1;
    }
    if (due || g_map_types) {
        const auto q12 = [](float v) { return uint32_t(int32_t(std::lround(v * 4096.0f))); };
        const auto [t, enemy] = ph::prompt::choose(peek, !g_map_types ? kNoTypes : *g_map_types, world(0), world(4),
                                                   world(8), float(look) * (6.283185307179586f / 65536.0f),
                                                   due ? g_act_ref : ph::prompt::held_target());
        if (due && !t.on) {  // (it is gone)
            g_act.end();
            return 1;
        }
        if (t.map_type < 0) {
            actor = t.on ? t.ref : enemy;
        } else if (t.verb != ph::prompt::Verb::Blow && tap_at(q12(t.x), q12(t.y + ph::prompt::kObjectTap), q12(t.z))) {
            if (g_debug)
                std::fprintf(stderr, "pad: A aims at a map object (type %d): link %d,%d -> touch %d,%d\n", t.map_type,
                             x, y, tx, ty);
            return 1;
        }
    }
    if (!actor) actor = aim_actor(c, stored);
    // Someone or something in reach the way he faces: a tap on them (on their middle, half a unit up).
    if (actor) {
        const uint32_t pos = actor + kActorPos;
        // (its hitbox's middle: the hitbox is that far above it; at most 2 units)
        int32_t up = std::clamp(int32_t(ntr_rd32(c, actor + kActorHitbox + 4)), 1024, 8192);
        // Someone to talk to whose hitbox is higher up than its own size (the mergirl in her pool): the game takes a tap on
        // the body under it, not on the hitbox's middle.
        const int32_t size = int32_t(ntr_rd32(c, actor + kActorHitboxSize));
        if (ntr_rd32(c, actor + kActorCategory) == kPerson && size > 0) up = std::min(up, std::max(int32_t(1024), size));
        if (tap_at(ntr_rd32(c, pos), ntr_rd32(c, pos + 4) + uint32_t(up), ntr_rd32(c, pos + 8))) {
            if (g_debug) std::fprintf(stderr, "pad: A aims at an actor: link %d,%d -> touch %d,%d\n", x, y, tx, ty);
            return 1;
        }
    }
    // Else: the way he faces, on the screen (his angle is the world's, the camera's angle in it); a step that way.
    // (Not the last touch's angle: after the analog stick, a stylus or a save state that is not where he looks.)
    const int a = (stored - cam) & 0xFFFF;
    // (exactly that way: 0 is down the screen, 0x4000 right)
    const double r = double(a) * (6.283185307179586 / 65536.0);
    const int dx = int(std::lround(std::sin(r) * kNear)), dy = int(std::lround(std::cos(r) * kNear));
    if (g_debug)
        std::fprintf(stderr, "pad: A at link %d,%d angle %04x camera %04x -> touch %d,%d\n", x, y, stored,
                     cam & 0xFFFF, x + dx, y + dy);
    // A tap there, on the touch screen itself, from the next frame (the game decides whom a touch is for before this
    // point of the frame, from the touch screen).
    g_tap_x = x + dx, g_tap_y = y + dy, g_tap_frames = kTapFrames;
    return 1;
}

// A message: A or B is a touch (its next page).
extern "C" int ph_pad_dialog(NtrCpu* c) {
    if (!g_active) return 0;
    R(1) = ntr_rd16(c, R(0) + 0x34);
    if (take(kDialog, ntr::KeyA | ntr::KeyB)) R(1) |= 1;
    return 1;
}

// A shop's ware, each frame (ActorShopItemBase::vfunc_14, on entry: r0 the ware), for the controller's shop selector
// (shop_select.hpp; frontend/src/main.cpp says when it is up): where the game takes a touch on it, found with the
// game's own checks - a ware: ActorShopItemBase::vfunc_b4's (a touch within 0x4CD of its position, as the screen shows
// it); the shop's three 2D buttons (ITBY Buy, ITCC and ITBK the Quits): ActorShopItemBK/CC/BY::vfunc_b4's. So the box is
// where the game, and the player's own finger, takes it. Only looks: the game's own work goes on as ever.
extern "C" void ph_shop_ware(NtrCpu* c) {
    const uint32_t ware = R(0);
    if (ware < 0x02000000 || ware >= 0x02400000) return;
    const uint32_t type = ntr_rd32(c, ware + kActorType);
    auto id = [](const char* t) { return uint32_t(t[0]) << 24 | uint32_t(t[1]) << 16 | uint32_t(t[2]) << 8 | uint32_t(t[3]); };
    if ((type >> 16) != ((uint32_t('I') << 8) | uint32_t('T'))) return;  // (the wares and buttons: 'IT..')
    // (a 2D button: its index in the shop's layout, as its own check asks; -1 a ware)
    const int button = type == id("ITBY") ? 0 : type == id("ITCC") ? 1 : type == id("ITBK") ? 2 : -1;
    ShopWareSpot spot;
    spot.actor = ware, spot.button = button >= 0;
    if (button >= 0) {
        // (shown and taking touches: ActorShopItemUnk +0x160 its fade, 0 = all there; +0x164 shown)
        if (int32_t(ntr_rd32(c, ware + 0x160)) != 0 || (ntr_rd8(c, ware + 0x164) & 0xFF) == 0) return;
    } else {
        spot.raised = (ntr_rd8(c, ware + 0x174) & 0xFF) != 0;  // ActorShopItem::mUnk_174: held up to look at
    }
    const uint32_t sp = R(13), call_sp = sp - 0x80;
    auto touches = [&](int x, int y) {
        if (button >= 0) return call_kept(c, A->touch_on_button, 0x5C, uint32_t(button), uint32_t(x), uint32_t(y)) != 0;
        ntr_wr32(c, call_sp, 1);  // (the 5th argument, as the ware's own check passes it)
        return call_kept(c, A->touch_on_point, ware + kActorPos, 0x4CD, uint32_t(x), uint32_t(y), call_sp) != 0;
    };
    // Where the game's world-to-screen puts the ware this frame (its 5th argument as the touch check's): the area is
    // found again when that changes (the ware or the camera moved), and the sweep for it starts there.
    int ex = -1, ey = -1;
    if (button < 0) {
        const uint32_t holder = ntr_rd32(c, kCameraHolder);
        const uint32_t camera = holder >= 0x02000000 && holder < 0x02800000 ? call_kept(c, A->camera_get, holder) : 0;
        const uint32_t point = sp - 0x40, out_x = sp - 0x48, out_y = sp - 0x44;
        if (camera >= 0x02000000 && camera < 0x02800000) {
            for (int k = 0; k < 3; k++) ntr_wr32(c, point + 4 * k, ntr_rd32(c, ware + kActorPos + 4 * k));
            ntr_wr32(c, call_sp, 1);
            if (call_kept(c, kWorldToScreen, camera, point, out_x, out_y, call_sp))
                ex = int(int32_t(ntr_rd32(c, out_x))), ey = int(int32_t(ntr_rd32(c, out_y)));
        }
    }
    // The shopkeeper's state: the areas are looked for only while the player chooses (2) - not while the camera
    // moves in, nor while a ware is held up and moves every frame.
    const uint32_t seller = call_kept(c, A->seller_get, 0);
    const int state = seller >= 0x02000000 && seller < 0x02400000 ? int(ntr_rd32(c, seller + 0x474)) : -1;
    // (the areas are this hook's alone: no lock is held while the game's code runs - it may switch to another of its
    // threads, on this same host thread, whose frame end takes g_shop_mutex. Nor is an area held across the game's
    // code: it is copied, and written back after.)
    g_areas.erase(std::remove_if(g_areas.begin(), g_areas.end(),
                                 [](const WareArea& a) { return a.seen + 120 < g_frame; }),
                  g_areas.end());
    WareArea area;
    area.actor = ware;
    for (const WareArea& a : g_areas)
        if (a.actor == ware) area = a;
    area.seen = g_frame;
    if (state == 2 && !spot.raised && (!area.found || area.pos[0] != ex || area.pos[1] != ey)) {
        area.pos[0] = ex, area.pos[1] = ey, area.found = false;
        // A point it takes: a ware, down or up its column from where the world-to-screen puts it; a button (found
        // once while it is shown), a sweep of the screen.
        int sx = -1, sy = -1;
        if (button < 0 && ex >= 0 && ex < 256)
            for (int d = 0; d < 96 && sx < 0; d += 2)
                for (int yy : {ey + d, ey - d})
                    if (sx < 0 && yy >= 0 && yy < 192 && touches(ex, yy)) sx = ex, sy = yy;
        if (button >= 0)
            for (int y = 2; y < 192 && sx < 0; y += 4)
                for (int x = 2; x < 256 && sx < 0; x += 4)
                    if (touches(x, y)) sx = x, sy = y;
        if (sx >= 0) {  // (none: not on the screen)
            // Its edges: as far as a touch still takes it each way from that point.
            int l = sx, r = sx;
            while (l > 0 && touches(l - 1, sy)) l--;
            while (r < 255 && touches(r + 1, sy)) r++;
            const int mx = (l + r) / 2;
            int t = sy, b = sy;
            while (t > 0 && touches(mx, t - 1)) t--;
            while (b < 191 && touches(mx, b + 1)) b++;
            area.x0 = l, area.x1 = r + 1, area.y0 = t, area.y1 = b + 1, area.found = true;
            if (g_debug)
                std::fprintf(stderr, "pad: shop %s %c%c%c%c takes touches at (%d,%d)-(%d,%d)\n",
                             button >= 0 ? "button" : "ware", char(type >> 24), char(type >> 16), char(type >> 8),
                             char(type), area.x0, area.y0, area.x1, area.y1);
        }
    }
    {
        bool kept = false;
        for (WareArea& a : g_areas)
            if (a.actor == ware) a = area, kept = true;
        if (!kept) g_areas.push_back(area);
    }
    if (area.found) spot.x0 = area.x0, spot.y0 = area.y0, spot.x1 = area.x1, spot.y1 = area.y1;
    // A ware's item and price (zeldaret-ph): ActorShopItemBase::mShopItemId (+0x158); the price from the ware's own
    // ActorShopItem::vfunc_c0 (vtable +0xC0: GetPrice, which has the seller's prices, less the shop's discount, rounded
    // to 10), as the game itself shows it. Every 'IT..' actor but the three buttons is an ActorShopItem. Not for a
    // sold-out space (1) or an id outside ShopItem's (2-22).
    if (button < 0) {
        spot.item = int(ntr_rd32(c, ware + 0x158));
        const uint32_t vt = ntr_rd32(c, ware);
        const uint32_t fn = vt >= 0x02000000 && vt < 0x02400000 ? ntr_rd32(c, vt + 0xC0) : 0;
        if (spot.item >= 2 && spot.item <= 22 && fn >= 0x02000000 && fn < 0x02400000) {
            const int price = int(call_kept(c, fn, ware, 0, 0, 0, (sp - 0x100) & ~7u));
            if (price > 0 && price < 100000) spot.price = price;
        }
    }
    std::lock_guard<std::mutex> lock(g_shop_mutex);  // (no more of the game's code from here)
    if (g_debug && state != g_seller_state)
        std::fprintf(stderr, "pad: shop seller state %d (frame %llu)\n", state, (unsigned long long)g_frame);
    g_seller_state = state, g_seller_frame = g_frame;
    for (SeenWare& w : g_wares)
        if (w.spot.actor == ware) {
            w.spot = spot, w.frame = g_frame;
            return;
        }
    g_wares.push_back({spot, g_frame});
}

// A block held (a rock, a box, a crate, after A walked Link to it): the stylus's arrows ask for a push or a pull each
// frame (the game's own check, kept). Where the stylus asks nothing, the D-pad or the stick towards the block pushes
// it, away from it pulls it, to the side lets go; B lets go. Select held: the D-pad is the game's screens', not the
// block's.
extern "C" int ph_pad_push(NtrCpu* c) {
    g_grab_frame = g_frame;  // (a block is held here, hooks on or off: holding_block())
    if (!g_active) return 0;
    const uint32_t out = R(3), block = R(4);
    const int facing = int(R(2) & 0xFFFF);  // Link's angle in the world (he faces the block)
    bl(c, A->push_site, A->push_check);
    if (R(0) == 0) return 1;  // (the stylus let go)
    if (ntr_rd32(c, out) != 0) {
        g_pad_grip = false;  // (the stylus asked)
        return 1;
    }
    if (take(kLetGo, ntr::KeyB)) {
        if (g_debug) std::fprintf(stderr, "pad: B lets go of the block\n");
        g_pad_grip = false;
        R(0) = 0;
        return 1;
    }
    if (g_held & ntr::KeySelect) return 1;  // (Select held: the D-pad is the screens', as for the movement)
    const int angle = pad_angle();
    if (angle < 0) return 1;
    const int step = grab_step((angle + camera_angle(c)) & 0xFFFF, facing);
    if (step == kGrabLetGo) {
        if (g_debug) std::fprintf(stderr, "pad: to the side, lets go of the block\n");
        g_pad_grip = false;
        R(0) = 0;
    } else if (step == kGrabPush || step == kGrabPull) {
        const bool can = ntr_rd8(c, block + (step == kGrabPush ? kBlockCanPush : kBlockCanPull)) != 0;
        if (g_debug)
            std::fprintf(stderr, "pad: block %s%s\n", step == kGrabPush ? "push" : "pull", can ? "" : " (it cannot)");
        if (can) {
            ntr_wr32(c, out, uint32_t(step == kGrabPush ? kBlockStep : -kBlockStep));
            g_pad_grip = true;
        }
    }
    return 1;
}

// A push or pull step: after it, Link lets go where the stylus is no longer down - not when the buttons asked for it.
extern "C" int ph_pad_push_hold(NtrCpu* c) {
    g_grab_frame = g_frame;  // (still holding it through the step, hooks on or off: holding_block())
    if (!g_active) return 0;
    bl(c, A->hold_site, A->not_touching);
    if (R(0) != 0 && g_pad_grip) R(0) = 0;  // (0: "touching", he keeps hold)
    return 1;
}

// A pull lever held (the red-handled wall levers: the first is the Mercay cave's block puzzle). The game asks the
// stylus the very question a held block asks - the same PlayerControl arrow check, with the same let-go return and
// the same step in the same place - but from LinkStateFollow, not LinkStateInteract, and only the block's site was
// hooked: the guest drew its down arrow and no direction on the buttons ever answered it. This is that second site,
// kept narrower than a block's on purpose. The guest's own check runs first and the stylus wins outright (its let-go,
// and any step it asks for); where it asks nothing, the D-pad or the stick away from the lever pulls it (down the
// screen at a far wall, up at a near one: lever_step, the camera's turn in the way), towards it and to the side ask
// for nothing, and B lets go with the return the guest check itself gives for a touch far away. Nothing of the
// block's is borrowed past the check: no actor, no can-push or can-pull flags, which are a block's and may not be a
// lever's. If another hold shares this site, the buttons can still only ask it for what its own stylus check would
// have given it: a pull step, or letting go. PH_PAD_DEBUG logs the site and each pull, so a hands-on run says
// whether the site is the lever's.
extern "C" int ph_pad_lever(NtrCpu* c) {
    const bool fresh = !holding_lever();
    g_lever_frame = g_frame;  // (a lever is held here, hooks on or off: holding_lever())
    if (g_debug && fresh)
        std::fprintf(stderr, "pad: lever arrow check (facing %04x, active %d, frame %llu)\n", unsigned(R(2) & 0xFFFF),
                     g_active ? 1 : 0, (unsigned long long)g_frame);
    if (!g_active) return 0;
    const uint32_t out = R(3);
    const int facing = int(R(2) & 0xFFFF);  // the angle the arrows are built from (Link at the lever)
    bl(c, A->lever_site, A->push_check);
    if (R(0) == 0) return 1;  // (the stylus let go)
    if (ntr_rd32(c, out) != 0) {
        g_lever_grip = false;  // (the stylus asked)
        return 1;
    }
    if (take(kLetGo, ntr::KeyB)) {
        if (g_debug) std::fprintf(stderr, "pad: B lets go of the lever\n");
        g_lever_grip = false;
        R(0) = 0;
        return 1;
    }
    if (g_held & ntr::KeySelect) return 1;  // (Select held: the D-pad is the game's screens', as for a block)
    const int angle = pad_angle();
    if (angle < 0) return 1;
    if (lever_step((angle + camera_angle(c)) & 0xFFFF, facing) == kGrabPull) {
        if (g_debug) std::fprintf(stderr, "pad: lever pull (way %04x, facing %04x)\n", unsigned(angle), unsigned(facing));
        ntr_wr32(c, out, uint32_t(-kBlockStep));  // (the pull step the check itself gives for its far arrow)
        g_lever_grip = true;
    }
    return 1;
}

// A lever pull step: after it, Link lets go where the stylus is no longer down - not when the buttons asked for it,
// as a block's step.
extern "C" int ph_pad_lever_hold(NtrCpu* c) {
    g_lever_frame = g_frame;  // (still holding it through the step, hooks on or off: holding_lever())
    if (!g_active) return 0;
    bl(c, A->lever_hold_site, A->not_touching);
    if (R(0) != 0 && g_lever_grip) R(0) = 0;  // (0: "touching", he keeps hold)
    return 1;
}

// ---- A patched ROM's button checks, as a clean dump's (frontend/config/azee/hooks.txt) ----
// StraDaMa's D-pad patch also opens the game's screens with Select + the D-pad, and Select + Up the Collection, in its
// own code, and reads the buttons on every frame. Button actions' Layout (ph_actions.hpp) gives the game the buttons a
// clean dump wants for these, so while it does, each hook below does the clean ROM's own instruction (on a clean ROM
// the same work as the instruction itself) and the patch's is skipped. With Button actions off, the patch's own code
// runs: its controls.
namespace {
constexpr uint32_t kKeys = 0x027E05F8;  // UnkStruct_027e05f8 (DTCM): u16 held +0, pressed +2, released +4
constexpr uint32_t kCollectionBranch = 0x0211B2B8, kCollectionBranchEurope = 0x0211B338;  // ov009: the branch after ph_keys_collection's tst
uint32_t keys_pressed(NtrCpu* c) { return ntr_rd16(c, kKeys + 2); }
// tst rN, #mask (an immediate with no rotation leaves C; a rotated one sets C to its bit 31: 0 here)
void tst(NtrCpu* c, uint32_t value, uint32_t mask, bool rotated) {
    ntr_nz(c, value & mask);
    if (rotated) c->c = 0;
}
}  // namespace

// Each frame's buttons: on a frame the game skips (r2 set), no new presses or releases (func_02037480), and no read.
// (The patch reads them on every frame.)
// The game's main loop is here once a frame, with nothing else of the frame begun: the place for load_item_picture's call.
extern "C" int ph_keys_read(NtrCpu* c) {
    if (const int item = std::exchange(g_item_picture, -1); item >= 0) {
        const bool there = item_picture_loader_at([c](uint32_t a) { return ntr_rd32(c, a); }, A->item_picture);
        if (there) call_kept(c, A->item_picture | 1u, uint32_t(item));
        if (g_debug) std::fprintf(stderr, "item picture: %d %s\n", item, there ? "loaded" : "not loaded (no item screen here)");
    }
    if (!g_clean_keys || R(2) == 0) return 0;
    ntr_wr16(c, R(0) + 2, 0);
    ntr_wr16(c, R(0) + 4, 0);
    return 1;
}

// ov009 (the game's screens from the buttons): the presses, then B or Down, then Left or Y.
extern "C" int ph_keys_screens_load(NtrCpu* c) {
    if (!g_clean_keys) return 0;
    R(2) = keys_pressed(c);
    return 1;
}
extern "C" int ph_keys_screens_down(NtrCpu* c) {
    if (!g_clean_keys) return 0;
    tst(c, R(2), 0x82, false);
    return 1;
}
extern "C" int ph_keys_screens_left(NtrCpu* c) {
    if (!g_clean_keys) return 0;
    tst(c, R(2), 0x820, true);
    return 1;
}

// ov009: Select pressed - the Collection. The branch after it is the clean ROM's beq or the patch's bne.
extern "C" int ph_keys_collection_load(NtrCpu* c) {
    if (!g_clean_keys) return 0;
    R(0) = keys_pressed(c);
    return 1;
}
// (The adventure menu: on a clean ROM the instruction is this same test of the presses, so it is done here with
// Button actions off too.)
extern "C" int ph_keys_collection(NtrCpu* c) {
    if (!g_clean_keys && !g_adventure_select) return 0;
    bool open = (R(0) & ntr::KeySelect) != 0;
    if (open && g_adventure_select) g_adventure_selected = true, open = false;
    c->n = 0;
    c->z = z_for_branch(ntr_rd32(c, g_europe ? kCollectionBranchEurope : kCollectionBranch), !open);
    return 1;
}

// ov014 (the game's screens from the buttons, elsewhere): the presses, then A or Right.
extern "C" int ph_keys_screens2_load(NtrCpu* c) {
    if (!g_clean_keys) return 0;
    R(0) = keys_pressed(c);
    return 1;
}
extern "C" int ph_keys_screens2_right(NtrCpu* c) {
    if (!g_clean_keys) return 0;
    tst(c, R(0), 0x11, false);
    return 1;
}
