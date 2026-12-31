#include "ph_aim.hpp"

#include <cstdio>

#include "ntr/runtime.hpp"
#include "ph_pad_hooks.hpp"
#include "ph_temple.hpp"

namespace ph::aim {
namespace {
constexpr uint32_t kItemManager = 0x027E0FB4;    // gItemManager (DTCM): ItemManager*
constexpr uint32_t kPlayerControl = 0x027E0FB8;  // gPlayerControl (DTCM): PlayerControl*
constexpr uint32_t kEquippedItem = 0x00;         // ItemManager::mEquippedItem (ItemFlag)
constexpr uint32_t kItemOut = 0x08;              // ItemManager: the item out now, equipped or lent (-1: none)
constexpr uint32_t kUsingEquipItem = 0x79;       // PlayerControl::mUsingEquipItem (bool)

bool guest(uint32_t a) { return a - 0x02000000u < 0x400000u; }

int g_item = -1, g_using = -1;
bool g_out = false;
float g_ax = -1, g_ay = -1;
// The seed wait (in context()): the ready edge's frames still to hold, whether this ready's seed is
// settled, whether the context just built holds the pen up, and the item's being out on the frame before.
constexpr uint64_t kAnchorFresh = 2;  // frames: in the field the hooks write Link's place every other frame or so
constexpr int kSeedHold = 4;          // frames the pen waits for a fresh anchor before the stale one is used
int g_seed_wait = 0;
bool g_seed_settled = true, g_seed_hold = false, g_out_was = false;
}  // namespace

bool bow_in_hand(const std::function<uint32_t(uint32_t)>& peek32) {
    const uint32_t im = peek32(kItemManager);
    return guest(im) && peek32(im + kItemOut) == uint32_t(kBow);
}

int equipped(const std::function<uint32_t(uint32_t)>& peek32) {
    const uint32_t im = peek32(kItemManager);
    return guest(im) ? int(int32_t(peek32(im + kEquippedItem))) : -1;
}

ntr::AimCtx context(const std::function<uint32_t(uint32_t)>& peek32, uint32_t held, bool link_free) {
    ntr::AimCtx c;
    const uint32_t im = peek32(kItemManager);
    c.item = guest(im) ? int(int32_t(peek32(im + kEquippedItem))) : -1;
    if (guest(im) && peek32(im + kItemOut) == uint32_t(kBow)) c.item = kBow;  // (lent: the Shooting Range)
    const uint32_t pc = peek32(kPlayerControl);
    g_using = guest(pc) ? int((peek32(pc + (kUsingEquipItem & ~3u)) >> (8 * (kUsingEquipItem & 3))) & 0xFF) : -1;
    c.item_out = link_free && (held & (ntr::KeyL | ntr::KeyR));
    g_item = c.item, g_out = c.item_out;
    int lx = 0, ly = 0;
    c.anchor_valid = ph::padhooks::link_on_screen(lx, ly);
    if (c.anchor_valid) c.anchor_x = float(lx), c.anchor_y = float(ly);
    g_ax = c.anchor_valid ? c.anchor_x : -1, g_ay = c.anchor_valid ? c.anchor_y : -1;
    // (where the game measures an aim from: the screen's middle, the plan's lead - compare with Link in the debug line)
    c.origin_x = 128, c.origin_y = 96;
    if (!ph::padhooks::link_facing(c.facing_x, c.facing_y)) c.facing_x = 0, c.facing_y = -1;
    if (!c.item_out) g_out_was = false, g_seed_wait = 0, g_seed_settled = true;
    if (!c.item_out) {
        g_seed_hold = false;
        return c;
    }
    c.profile = profile_of(c.item);
    switch (c.item) {
        case kBow: c.radius_px = 48, c.range_px = 96, c.stand = true; break;
        case kBombBag: c.radius_px = 24, c.range_px = ntr::AimCtx::kWholeScreen, c.throws = true; break;
        case kBoomerang: c.range_px = 128; break;
        case kBombchuBag: c.range_px = 128, c.max_step = 4; break;  // (its path: points 1 unit apart at least)
        case kGrapplingHook: c.range_px = 96; break;
        case kHammer: c.range_px = 128, c.hold_charges = true; break;  // (40 was much too short to play with)
        case kShovel: c.range_px = 24; break;
        default: break;
    }
    // A Path stroke's first point is this anchor, taken exactly as it lies on the press frame
    // (item_aim.cpp), and the cache behind it is written only while Button actions' hooks run - never
    // while the pointer is up (a menu, the map, a conversation). So at the moment an item comes out the
    // anchor can be a place Link has long left, and the draw runs from there: the up-left first leg a
    // player reported, whose held-direction case drew clean because walking Link first refreshes the
    // cache. While the anchor is older than the hooks' cadence the pen is held up (seed_hold(): the
    // caller skips the aim step, so the pointer stays down and the hooks run) until a fresh one lands -
    // a frame or two in the field. The wait is bounded: if none lands, the stale anchor is used, exactly
    // as before, rather than the press being swallowed. It arms only at the ready edge and settles for
    // the whole ready, so a stroke already drawing is never held.
    if (c.profile == ntr::AimProfile::Path) {
        const bool fresh = c.anchor_valid && ph::padhooks::link_anchor_age() <= kAnchorFresh;
        if (!g_out_was) g_seed_settled = false, g_seed_wait = fresh ? 0 : kSeedHold;  // (the ready edge)
        if (!g_seed_settled) {
            if (fresh) g_seed_settled = true, g_seed_wait = 0, g_seed_hold = false;
            else if (g_seed_wait > 0) g_seed_hold = true, g_seed_settled = --g_seed_wait == 0;
            else g_seed_settled = true, g_seed_hold = false;
        } else {
            g_seed_hold = false;
        }
        g_out_was = true;
    } else {
        g_seed_hold = false, g_seed_settled = true, g_seed_wait = 0;
    }
    return c;
}

bool using_item() { return g_using > 0; }

bool range_bow(int course, int map, const std::function<uint32_t(uint32_t)>& peek32) {
    return course == 12 && map == 11 && peek32 && bow_in_hand(peek32);
}

bool seed_hold() { return g_seed_hold; }

std::string debug_text() {
    char b[160];
    std::snprintf(b, sizeof b, "item %d out %d using %d link %.0f,%.0f", g_item, g_out ? 1 : 0, g_using, double(g_ax),
                  double(g_ay));
    return b;
}

}  // namespace ph::aim
