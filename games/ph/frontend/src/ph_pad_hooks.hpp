// Button actions, in the game (ph_actions.hpp says what they do): "at" hooks on the instructions where Phantom
// Hourglass decides what the stylus does (frontend/config/<code>/hooks.txt). Each does that instruction's own work
// and then, while Button actions are on, what the buttons ask for. Written from the decomp (zeldaret/ph) and the
// places StraDaMa's D-pad patch showed; our own code (the patch has no licence and none of it is used here).
#pragma once

#include <cstdint>
#include <vector>

#include "ntr/recomp.h"

namespace ph::mapobj {
class Typer;
}

namespace ph::padhooks {

void set_release(bool europe);  // AZEP: the Europe release's addresses
// The map objects' types (ph_mapobj.hpp), for A's map-object stage (ph_pad_interact): the USA release's
// library, kept by the frontend (main.cpp) and noted here each frame. Nothing (and Europe, which has no
// library): that stage finds nothing.
void set_map_types(const ph::mapobj::Typer* types);
void set_placing(bool on);      // Button actions on, the pointer up or not: a gem let go at its pedestal goes in (ph_pad_release)
void set_active(bool on);       // Button actions on (and the pointer not up): Link's moves on the buttons
// Button actions' Layout gives the game its buttons (ph_actions.hpp): on a D-pad patched ROM the patch's own button
// checks are set aside then, and the game reads them as a clean dump does (frontend/config/azee/hooks.txt, ph_keys_*).
void set_clean_keys(bool on);
// The adventure menu (ph_adventure.hpp) takes Select's Collection: while on (the menu could open, and the ROM's own
// Select check is the clean one), the game's Select press does not open its Collection; it is noted instead, and
// taken once by take_adventure_select().
void set_adventure_select(bool on);
bool take_adventure_select();
// The adventure menu put `item` in Link's hand: the big picture of it (the orange button while it is out) is loaded by
// the game's own function as the next frame starts. The game does that where its own item screen is tapped
// (func_ov014_0213c0fc), so equipping it any other way left the old item's picture there.
void load_item_picture(int item);
// That function (func_ov014_021537c8(item), Thumb) is in overlay 14, which is not always loaded: is it there, at
// `address`? Its first words, and the literal it reads the game's state through.
template <class Peek32>
bool item_picture_loader_at(Peek32&& peek32, uint32_t address) {
    return peek32(address) == 0xB0FFB5F0u && peek32(address + 4) == 0xB089B0FFu &&
           peek32(address + 8) == 0x48321C05u && peek32(address + 0xD4) == 0x027E0D38u;
}
void set_debug(bool on);
bool debug();        // log A's presses and taps (PH_PAD_DEBUG, or pad-debug.txt in the data folder)
// Each frame, before the game runs: the DS buttons the player holds and pressed (before ph::actions::Layout takes
// them from the game).
void set_buttons(uint32_t held, uint32_t pressed);
// The analog stick (-1..1, y down; 0 0 at rest), before set_buttons: Link goes exactly that way, walking when it is
// pushed a little; it also counts as the D-pad's direction (a roll, a long slash).
void set_stick(float x, float y);
// Gongoron's strike (gongoron_ph.hpp), before each frame: at `target` (an actor) a tap on them, once when `fresh`, and
// the stick rests while the game rolls him there. With no target (0), or one that cannot be tapped, a run held that way
// in the world (0x10000 a turn), long enough at once for him to roll, whatever the stick says. Angle -1: no strike.
void set_strike(int angle, uint32_t target = 0, bool fresh = false);
uint32_t strike_refused();  // the strike's target, when it is off the touch screen or under one of its buttons; else 0
// The way the land camera looks (0x10000 a turn), as the movement last had it; -1: not known yet.
int last_camera();
// Locked on to something (ph_lock.hpp): how far away it is and the way there in the world (radians, 0 down the map), each
// frame; null: not. Link faces it, whichever way he walks, a little slower but towards it; the sword goes its way and so
// does what he throws; and link_facing() is that way, so an item is aimed there until the player aims it.
struct Locked {
    float angle = 0, distance = 0;
};
void set_lock(const Locked* to);
// How far from Link the stylus would be for the stick at this tilt (0 to 1), in the game's q12 pixels: from a walk to a run,
// the further the faster (LinkFarore's curve, PH-PC-Recomp), full speed from about 0.82 on.
uint32_t stick_distance(float tilt);
// A's tap in front of Link (ph_pad_interact): true, and where (DS pixels), while the touch screen should be touched.
bool tap(int& x, int& y);
// Where Link was on the touch screen when he last could move (DS pixels); false: not known yet.
bool link_on_screen(int& x, int& y);
// How many frames old that place is: the hook that writes it runs only while Button actions are live and
// the pointer is down, so after the pointer has been up (a menu, the map) it can be well out of date at the
// moment an item's aim takes it. (The largest value: never written.)
uint64_t link_anchor_age();
// The way Link faced on the touch screen then (a unit vector, y down); false: not known yet.
bool link_facing(float& x, float& y);
// Link holds a block (a rock, a box, a crate): both interact sites refresh it whether the buttons' hooks are on or
// not (ph_pad_push, ph_pad_push_hold), so it counts with Button actions off too. The controller's needed pointer
// stays away then (main.cpp), as the D-pad and the stick are the block's.
bool holding_block();
// Link holds a pull lever (LinkStateFollow's arrow check, ph_pad_lever): refreshed whether the buttons' hooks are on
// or not, like holding_block(), so the needed pointer stays away and the direction that pulls it is not taken from
// the hook by the pointer coming up first.
bool holding_lever();
// A RUB! clash is on (Bellum's on the Ghost Ship, Jolene's): its own state ran in the last ticks (ph_rub_clash), whether
// the buttons' hooks are on or not. Both releases.
bool rub_clash();
// Link is frozen and rubbing gets free: LinkStateDamage's frozen branch ran in the last ticks, rubbed or not
// (ph_rub_frozen). Kept apart from rub_clash():
// the clash's other readers (the pointer staying away, the walking stylus) must not change while frozen.
bool frozen();

// A block held: what the buttons' way (the world's angle, 0x10000 a turn) asks of it, with Link facing `facing` (at
// the block): towards it within 45 degrees a push, away from it a pull, 67.5 to 112.5 degrees off either side
// letting go, else nothing (between: a slip of the stick does not drop it).
enum GrabStep { kGrabNone, kGrabPush, kGrabPull, kGrabLetGo };
inline GrabStep grab_step(int way, int facing) {
    int off = (way - facing) & 0xFFFF;
    if (off > 0x8000) off = 0x10000 - off;  // 0 (towards the block) .. 0x8000 (away)
    if (off <= 0x2000) return kGrabPush;
    if (off >= 0x6000) return kGrabPull;
    if (off >= 0x3000 && off <= 0x5000) return kGrabLetGo;
    return kGrabNone;
}

// A pull lever held: only away from the way Link faces (the lever's wall) asks for anything, and it asks for the
// pull. Towards it, to the side and between ask for nothing: a wall lever has no push to invent, and a slip of the
// stick should not drop it (B lets go, ph_pad_lever). The same bands as a block's, so the pull is down the screen
// at a lever on the far wall, up at one on the near wall, and the camera's turn is already in `way`.
inline GrabStep lever_step(int way, int facing) { return grab_step(way, facing) == kGrabPull ? kGrabPull : kGrabNone; }

// Gongoron (the Goron Temple, the Goron Game) has no roll gesture: he rolls once the stylus has been held far from him
// for long enough (PlayerControl's touch duration at 21 or more, and the speed at 0.6 or more; ov023, EUR 02177e24).
// So a run held on the buttons counts its frames as the game counts a touch's: 0 on the first, then 2 a frame (`last`:
// the frame before's; -1: not running then). Anything else is 0: his walk stays a walk (from 4 on, the game takes the
// walk's distance for full speed).
constexpr int kGoronRolls = 21;
inline int goron_touch_duration(int last, bool run) {
    if (!run || last < 0) return 0;
    return last < 0x7FFD ? last + 2 : 0x7FFF;
}

// A patched dump where Button actions take over from the patch's own code (its SHA-1, lower-case hex): every place
// its patch changes has a hook (hooks.txt). So far StraDaMa's D-pad patch on the USA dump; the others (its PT-BR and
// Europe versions, the Button controls patch) are not checked and keep their own controls.
inline bool patch_takes_over(const char* sha1_hex) {
    static const char* const kChecked[] = {
        "7e0d26d143992f1eee182b24f1abb9e7f038eacf",  // USA, D-pad patch
    };
    if (!sha1_hex) return false;
    for (const char* s : kChecked) {
        const char* a = s;
        const char* b = sha1_hex;
        while (*a && (*b | 0x20) == *a) a++, b++;
        if (!*a && !*b) return true;
    }
    return false;
}

// A hook in place of the flag-setting instruction before a conditional branch (`branch`, the branch's ARM word): the Z
// flag to set so that the branch does what a clean ROM's beq does with `clean_z`. The patch's own code may have turned
// it into a bne (its test the other way round).
inline uint32_t z_for_branch(uint32_t branch, bool clean_z) {
    const uint32_t cond = branch >> 28;
    return (cond == 0x1) != clean_z ? 1u : 0u;  // (NE: the opposite Z takes the same way)
}

// A shop's ware or button as the game takes it (ph_shop_ware): the box on the touch screen where a touch is on it (DS
// pixels, x1 y1 past it - found with the game's own touch checks), a 2D button (Buy, Quit) or a ware, and a ware held
// up to look at.
struct ShopWareSpot {
    uint32_t actor = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool button = false;
    bool raised = false;
    int item = -1;   // a ware's ShopItem (ActorShopItemBase::mShopItemId); -1 a button
    int price = -1;  // what it costs, as the game works it out (ActorShopItem::vfunc_c0); -1 not known
};
// The wares seen in the last frames (none: not in a shop), and the shopkeeper's state then (ActorItemSellerBase
// +0x474: 2 while the player chooses; -1 not known).
bool shop_wares(std::vector<ShopWareSpot>& out, int& seller_state);

}  // namespace ph::padhooks

extern "C" int ph_pad_move(NtrCpu* c);      // PlayerControl::func_020b7924: bl InitTouchMovement
extern "C" int ph_pad_slash(NtrCpu* c);     // PlayerControl::func_020b0b0c: mov r0, #0 (no sword stroke)
extern "C" int ph_pad_spin(NtrCpu* c);      // TouchGesture::Update: strb r1, [r0, #4] (the circle drawn)
extern "C" int ph_pad_roll(NtrCpu* c);      // LinkStateRoll::vfunc_20: bl (the stylus asks for a roll)
extern "C" int ph_pad_interact(NtrCpu* c);  // PlayerControl::func_020b7924: strh r1, [r4, #0x62]
extern "C" int ph_pad_throw(NtrCpu* c);     // PlayerControl::func_020b049c (instead): is what he carries thrown, and where?
extern "C" void ph_pad_release(NtrCpu* c);  // LinkStateInteract::func_ov00_020ab9b8 (before): what he throws leaves his hands
extern "C" void ph_pad_face(NtrCpu* c);
extern "C" int ph_pad_post(NtrCpu* c);
extern "C" int ph_pad_put(NtrCpu* c);       // PlayerControl::func_020b05e8 (instead): is it put down, and where?
extern "C" int ph_pad_dialog(NtrCpu* c);    // UnkStruct_020397f8::vfunc_44: ldrh r1, [r0, #0x34] (a message)
extern "C" void ph_rub_clash(NtrCpu* c);    // a RUB! clash's state (before): it counts the stylus's turns, each tick
extern "C" int ph_rub_frozen(NtrCpu* c);    // LinkStateDamage's frozen branch (at): its start, each tick
extern "C" void ph_shop_ware(NtrCpu* c);    // ActorShopItemBase::vfunc_14 (before): a shop's ware, each frame
extern "C" int ph_pad_push(NtrCpu* c);      // LinkStateInteract (block held, ov005): bl PlayerControl::func_020b0778
extern "C" int ph_pad_push_hold(NtrCpu* c); // LinkStateInteract (a push step, ov005): bl CheckNotTouching
extern "C" int ph_pad_lever(NtrCpu* c);     // LinkStateFollow (a pull lever held, ov005): bl PlayerControl::func_020b0778
extern "C" int ph_pad_lever_hold(NtrCpu* c); // LinkStateFollow (a pull step, ov005): bl CheckNotTouching
// A patched ROM's button checks, as a clean dump's (hooks.txt says each place; USA).
extern "C" int ph_keys_read(NtrCpu* c);             // UnkStruct_027e05f8::func_0202adf4 (instead)
extern "C" int ph_keys_screens_load(NtrCpu* c);     // ov009: ldrh r2, [r0, #2]
extern "C" int ph_keys_screens_down(NtrCpu* c);     // ov009: tst r2, #0x82
extern "C" int ph_keys_screens_left(NtrCpu* c);     // ov009: tst r2, #0x820
extern "C" int ph_keys_collection_load(NtrCpu* c);  // ov009: ldrh r0, [r0, #2]
extern "C" int ph_keys_collection(NtrCpu* c);       // ov009: tst r0, #4 (then beq)
extern "C" int ph_keys_screens2_load(NtrCpu* c);    // ov014: ldrh r0, [r0, #2]
extern "C" int ph_keys_screens2_right(NtrCpu* c);   // ov014: tst r0, #0x11
