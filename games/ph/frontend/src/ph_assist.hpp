// Phantom Hourglass's small helpers that read or change the game's state once a frame (game thread, Host::on_frame):
// faster sailing (the "Sailing speed" setting), the controller's rumble when Link is hurt (the "Rumble" setting), and
// closing a map the player opened in a conversation with B or A (MapInTalk). Pure: the game's memory through `peek` /
// `poke` (tests/test_assist.cpp).
//
// Ported from LinkFarore's PH-PC-Recomp (commit 4797c2a): runtime/src/assist.c sail_boost and the map opened in a
// conversation (assist_frame), and runtime/src/frontend_sdl.c rumble_frame's hearts. The sailing and hearts addresses
// are its (DTCM: the same in both releases). MapInTalk
// reads no address of its own (main.cpp gives it the conversation and the screens).
#pragma once

#include "ph_game_memory.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <vector>

#include "obj_rect.hpp"
#include "ph_sphere.hpp"

namespace ph::assist {

using Peek = std::function<uint32_t(uint32_t)>;
using Poke = std::function<bool(uint32_t, uint32_t)>;

constexpr uint32_t kPlayerPos = 0x027E0F94;  // gPlayerPos: x, y, z (Q12); at sea, the ship's (the ship follows it)
constexpr uint32_t kGameMode = game_memory::kUsa.game_mode;   // 2: in the game (not the title or the file screen)
// Before play: the start-up screens (Game::mModeId 1, zeldaret/ph GameMode.hpp), the title (mode 2 as in the game, but
// in a course of its own, "demo_title", a scene with Link at first counted as free) and the file select (3).
constexpr bool main_menu(uint32_t game_mode, bool title_course) {
    return game_mode == 1 || game_mode == 3 || (game_mode == 2 && title_course);
}
constexpr uint32_t kHearts = 0x027E0FBC;     // -> +0 most, +2 now (quarter hearts, 16 bits each)

// Dizziness off (adapted from LinkFarore's PH-PC-Recomp, commit 18e9e066, assist.c no_dizzy_frame).
// The roll meter also selects the Swordsman's Scroll attack. Two regular spins add 2 each and the third
// needs at least 3. Keep up to 4 so the next +2 stays below 7. Once the great spin starts, clear the
// meter before its final +5. Leave the turn count alone so both directions finish normally (15 or 17).
constexpr uint32_t kLinkStates = 0x027E0FDC;  // LinkStateBase*[], 1 item, 4 roll
inline void no_dizziness(uint32_t game_mode, const Peek& peek, const Poke& poke) {
    constexpr uint32_t current = 0x027E0FD0;  // active LinkStateBase* (DTCM, all three releases)
    const auto ram = [](uint32_t a, uint32_t last) { return a >= 0x02000000u && a <= 0x023FFFFCu - last && !(a & 3); };
    if (peek(game_mode) != 2) return;
    const uint32_t states = peek(kLinkStates);
    if (!ram(states, 16)) return;
    const uint32_t roll = peek(states + 16);
    if (!ram(roll, 0x14)) return;
    const uint32_t word = peek(roll + 0x10);
    const int meter = int16_t(word >> 16);
    if (meter <= 0) return;
    int limit = 0;
    if ((peek(roll + 0x14) >> 16) == 1) {  // roll + 0x16: 1 for spins, 2 for rolls
        const uint32_t item = peek(states + 4);
        const uint32_t kind = ram(item, 0x1C) && peek(current) == item ? peek(item + 0x1C) : 0;
        if (kind != 7 && kind != 8) limit = 4;
    }
    if (meter > limit) poke(roll + 0x10, (word & 0xFFFFu) | (uint32_t(limit) << 16));
}

// The setting's 0 Normal, 1 1.5x, 2 2x, as percent.
constexpr int sail_percent(int setting) { return setting == 2 ? 200 : setting == 1 ? 150 : 100; }

// Faster sailing: each frame the ship sails, the game's own step is added again in part, so it covers more sea at
// the same handling; big jumps (a warp, docking) are left alone.
class SailBoost {
public:
    void step(bool sailing, int percent, const Peek& peek, const Poke& poke) {
        int32_t x = int32_t(peek(kPlayerPos)), z = int32_t(peek(kPlayerPos + 8));
        if (sailing && have_ && percent > 100) {
            const int32_t dx = x - px_, dz = z - pz_;
            if (dx > -4096 && dx < 4096 && dz > -4096 && dz < 4096 && (dx || dz)) {
                x += int32_t(int64_t(dx) * (percent - 100) / 100);
                z += int32_t(int64_t(dz) * (percent - 100) / 100);
                poke(kPlayerPos, uint32_t(x)), poke(kPlayerPos + 8, uint32_t(z));
            }
        }
        px_ = x, pz_ = z, have_ = sailing;
    }

private:
    bool have_ = false;
    int32_t px_ = 0, pz_ = 0;
};

// A rumble: low and high motor strength (0..0xFFFF) for `ms` milliseconds; ms 0: none.
struct Pulse {
    uint16_t lo = 0, hi = 0;
    uint32_t ms = 0;
};

// The cannon's shot: 45% for 120 ms.
constexpr Pulse kCannonPulse{uint16_t(45 * 0xFFFF / 100), uint16_t(45 * 0xFFFF / 100), 120};

// Link hurt: harder for more hearts lost, long when he falls.
class HurtRumble {
public:
    // `game_mode`: where the release keeps it (ph_game_memory.hpp).
    Pulse step(const Peek& peek, uint32_t game_mode = kGameMode) {
        Pulse p;
        const uint32_t pm = peek(kHearts);
        if (peek(game_mode) != 2 || pm < 0x02000000u || pm >= 0x02400000u) {
            last_ = -1;
            return p;
        }
        const int most = half(peek, pm), now = half(peek, pm + 2);
        if (last_ >= 0 && now < last_ && most > 0 && most <= 80) {
            const int d = last_ - now;  // (quarter hearts)
            p.lo = uint16_t(d >= 8 ? 0xC000 : d >= 4 ? 0x9000 : 0x6000);
            p.hi = uint16_t(p.lo / 2);
            p.ms = now == 0 ? 600u : uint32_t(160 + 30 * (d > 8 ? 8 : d));
        }
        last_ = now;
        return p;
    }

private:
    static int half(const Peek& peek, uint32_t a) { return int((peek(a & ~3u) >> (8 * (a & 2))) & 0xFFFF); }
    int last_ = -1;
};

// The map opened by the player in the middle of a conversation (the DS's D-pad Down or B; the game allows it, e.g. at
// a mailbox's question). The game keeps the conversation going under the map, and PT keeps the pointer away while
// anyone talks, so B and A did nothing to the map (A only moved the talk on behind it): only the map's own button
// closed it. Now B or A taps the map's back arrow, and the talk goes on.
// Only a map the player opened: the touch screen's picture (engine A, the 3D) going up to the top screen within
// kAskFrames of the player's map key, while talking. A map or a screen change the game makes itself is left alone.
// The map takes taps only once it is fully open (touch-screen mode 4; it slides in through 2 and 3), so a press made
// while it is still coming up waits for that; and it stays closable until it has really gone (a tap the game didn't
// take no longer leaves it open for good). From LinkFarore's ST-PC-Recomp (commit 3c9ab82, runtime/src/assist.c).
class MapInTalk {
public:
    static constexpr int kAskFrames = 90;  // (the map takes a moment to come up)
    static constexpr int kTapFrames = 4;   // the back arrow's touch, as the pointer's B (pointer.hpp)
    struct In {
        bool talking = false;     // a message box is open
        bool engine_a_top = false;  // the 3D on the top screen (the map came down to the touch screen)
        bool map_key = false;     // the player's map key went down this frame (as the game sees it)
        bool busy = false;        // answers to choose from, a shop's wares, or a finger on the touch screen
        bool map_ready = true;    // the map fully open, taking taps (touch-screen mode 4)
        uint32_t held = 0, pressed = 0;  // the player's DS buttons
    };
    struct Out {
        bool touch = false;  // touch the back arrow (kBackX, kBackY) this frame
        uint32_t keys = 0;   // the buttons the game and the other selectors must not see this frame
    };
    static constexpr int kBackX = 16, kBackY = 180;  // the back arrow, bottom left (pointer.hpp's kBack)
    static constexpr uint32_t kKeyA = 1u << 0, kKeyB = 1u << 1;  // (DS bits: ntr::KeyA, ntr::KeyB)
    // The touch screen's UI mode (data_027e077c +0, DTCM: the same address on USA and Europe, zeldaret/ph; its low
    // byte): 4 once a map is fully open.
    static constexpr uint32_t kMapOpen = 4;

    Out step(const In& in) {
        Out o;
        if (in.map_key && in.talking && !in.engine_a_top) asked_ = kAskFrames;
        else if (!in.talking) asked_ = 0;  // (the talk over: a key from it is forgotten)
        else if (asked_ > 0) asked_--;
        if (!in.talking || !in.engine_a_top) opened_ = pend_ = false;
        else if (asked_ > 0) opened_ = true;
        if (opened_ && !in.busy && tap_ == 0 && (in.pressed & (kKeyA | kKeyB))) {
            pend_ = true, asked_ = 0;
            swallow_ = in.pressed & (kKeyA | kKeyB);
        }
        // (the tap once the map takes it; the map stays opened() until it has gone, so a press again taps again)
        if (pend_ && !in.busy && tap_ == 0 && in.map_ready) tap_ = kTapFrames, pend_ = false;
        if (tap_ > 0) tap_--, o.touch = true;
        swallow_ &= in.held | in.pressed;  // (taken until let go: the press is not also the talk's next page)
        o.keys = swallow_;
        return o;
    }
    bool opened() const { return opened_; }
    bool pending() const { return pend_; }
    void reset() { asked_ = tap_ = 0, opened_ = pend_ = false, swallow_ = 0; }

private:
    int asked_ = 0, tap_ = 0;
    bool opened_ = false, pend_ = false;
    uint32_t swallow_ = 0;
};

// The touch screen's modes with a back arrow at the bottom left: the land map, the sea chart, the
// Collection, the ship looked at up close, the chart of the seas. B taps it at once there, even just after a conversation, when the pointer still waits
// for the stick.
// (of those, the Collection's pages, and View Ship, 31)
constexpr bool collection_screen(uint32_t mode) { return (mode >= 19 && mode <= 21) || mode == 31; }
constexpr bool back_arrow(uint32_t mode) { return mode == 4 || mode == 17 || mode == 44 || collection_screen(mode); }

// The pages of things to tap that a conversation holds up: the shipyard's (Customize and View Ship, then the parts or
// the ship, on the Collection's own pages) and the Treasure Teller's (what to sell). They are played as the Collection is, with the
// pointer, though the talk goes on all the while; what looks like answers there (the Teller's two tabs) is tapped, too.
// A shop holds the same touch screen up (26) while its wares are chosen from and one is held up, and there the choice and
// shop selectors have the buttons. So 26 is a page only by what is on it: the shipyard's red back arrow in the corner,
// or the Teller's two tabs at the top (there before his buttons) or buttons at the bottom, and no ware in the room
// (`wares`: ph::padhooks::shop_wares).
constexpr uint32_t kTalkScreen = 26;
inline bool talk_screen_page(const std::vector<ntr::ObjRect>& objs) {
    constexpr int kRedArrow = 8, kButtons = 2, kTab = 3;  // (the palettes; the tab in front has the buttons')
    for (const ntr::ObjRect& o : objs) {
        if (o.affine || o.h() != 32) continue;
        if (o.palette == kRedArrow && o.w() == 32 && o.x0 >= -8 && o.x0 <= 8 && o.y0 >= 150 && o.y0 <= 168) return true;
        if (o.palette == kButtons && o.w() == 64 && o.y0 >= 152 && o.y0 <= 168) return true;
        if ((o.palette == kButtons || o.palette == kTab) && o.w() == 64 && o.y0 >= -32 && o.y0 <= 8) return true;
    }
    return false;
}
class TalkPage {
public:
    // Each frame. `talk`: a conversation is up, in play. Known once, the page stays one while its sprites slide about,
    // until the talk or the touch screen goes on to something else.
    bool step(bool talk, uint32_t mode, const std::vector<ntr::ObjRect>& objs, bool wares) {
        if (!talk || wares) on_ = false;
        else if (collection_screen(mode)) on_ = true;
        else if (mode == kTalkScreen + 1 || mode == kTalkScreen + 2) return on_;  // (fading out: a page to its end)
        else if (mode != kTalkScreen) on_ = false;
        else on_ = on_ || talk_screen_page(objs);
        return on_;
    }
    void reset() { on_ = false; }

private:
    bool on_ = false;
};
// Where B leaves such a page, or one of the Collection's, when that is not the red back arrow in the corner: a page under
// another (a part, a treasure) has a blue one a little higher, and the Treasure Teller's have a Quit at the bottom, the
// last of the buttons there. False: neither is up.
inline bool page_exit(uint32_t mode, const std::vector<ntr::ObjRect>& objs, int& x, int& y) {
    constexpr int kBlueArrow = 12, kButtons = 2;  // (the palettes)
    const ntr::ObjRect* found = nullptr;
    for (const ntr::ObjRect& o : objs) {
        if (o.affine || o.h() != 32) continue;
        if (collection_screen(mode) && o.w() == 32 && o.palette == kBlueArrow && o.x0 >= -8 && o.x0 <= 8 && o.y0 >= 120 && o.y0 <= 150)
            found = &o;
        else if (mode == 26 && o.w() == 64 && o.palette == kButtons && o.y0 >= 152 && o.y0 <= 168 && (!found || o.x0 > found->x0))
            found = &o;
    }
    if (!found) return false;
    x = int(found->x0 + found->x1) / 2, y = int(found->y0 + found->y1) / 2;
    return true;
}

// The postman's delivery slip, signed by hand: a field to write in, OK and Rewrite, on the touch screen. The game holds it
// up as a message box in the middle of the postman's talk, so the pointer stayed away as in any conversation, and A, which
// then taps the middle of the screen, left a dot in the field at best. The slip (made on the islands with a mailbox)
// hangs on the map's own object, +0x48; its message box at +0x554 is the message manager's first while it is up, and
// +0x58A says so.
constexpr int kSlipX = 128, kSlipY = 123;  // the middle of its field (DS pixels)
constexpr int kSlipOpens = 10;             // frames it takes to come up
template <class Peek32>
bool letter_slip(const Peek32& peek, uint32_t messages = game_memory::kUsa.messages) {
    const auto ram = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u && (a & 3) == 0; };
    const uint32_t keeper = peek(0x027E103Cu);
    const uint32_t map = ram(keeper) ? peek(keeper) : 0;
    const uint32_t slip = ram(map) ? peek(map + 0x48) : 0;
    const uint32_t box = ram(slip) ? peek(slip + 0x554) : 0;
    return ram(box) && box == peek(messages + 0x28) && ((peek(slip + 0x588) >> 16) & 0xFF) == 1;
}

// What is up to be drawn on by hand in the middle of a scene, where the pointer otherwise stays away:
// - the number sign by Oshus's sword door (Mercay), its panel up close with the back arrow and Rewrite;
// - the doors opened by a symbol "in a single stroke" (Temple of the Ocean King, Isle of Ruins): no way out but to draw.
// Both are map objects (ph_mapobj.hpp), found by their class's own routines, and their state says when they take
// the pen: letting go ends a door's stroke, so a dot left by any A before it already failed it.
enum class DrawSpot { None, Sign, Door };
constexpr int kDrawX = 128, kDrawY = 100;  // the middle of either (DS pixels)
template <class Peek32>
DrawSpot draw_spot(const Peek32& peek, Release release = Release::Usa) {
    constexpr uint32_t kObjects = 0x027E0F68u;  // -> +0xC the objects, +0x10 how many
    constexpr uint32_t kDoorTakesPen = 11, kSignTakesPen = 5;
    const bool korea = release == Release::Korea;
    const uint32_t kDoorUse = korea ? 0x02129DD4u : 0x02128D20u;    // class +0x30
    const uint32_t kSignState = korea ? 0x02176138u : 0x02174C0Cu;  // class +0x80
    const auto ram = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u && (a & 3) == 0; };
    const uint32_t om = peek(kObjects);
    const uint32_t list = ram(om) ? peek(om + 0xC) : 0, count = ram(list) ? peek(om + 0x10) & 0xFFFF : 0;
    for (uint32_t i = 0; i < count && i < 512; i++) {
        const uint32_t obj = peek(list + 4 * i);
        if (!ram(obj)) continue;
        const uint32_t state = peek(obj + 8);
        if (state != kDoorTakesPen && state != kSignTakesPen) continue;
        const uint32_t cls = peek(obj);
        if (!ram(cls)) continue;
        if (state == kDoorTakesPen && (peek(cls + 0x30) & ~1u) == kDoorUse) return DrawSpot::Door;
        if (state == kSignTakesPen && (peek(cls + 0x80) & ~1u) == kSignState) return DrawSpot::Sign;
    }
    return DrawSpot::None;
}

// The Phantom Sphere (the battles with Bellum): with one charged, a tap on its icon opens the drawing (Open: the
// corners shown), and an hourglass drawn over the battle stops time. Link is free all the while, and the buttons have no
// way to do it: the right stick brings the pointer there, on the icon at first. The game's own object for it, in those
// battles' code only, so its class is checked first: +0x40 how long time still stands, +0x54 the drawing open, +0x55 the
// sphere given, +0x56 kept shut; the spheres charged are the item manager's. Time standing: None, A is the sword's again.
enum class Sphere { None, Ready, Open };
constexpr int kSphereX = 128, kSphereY = 176;  // the icon
template <class Peek32>
Sphere phantom_sphere(const Peek32& peek, sphere::Addresses at = sphere::addresses_for(Release::Usa)) {
    const uint32_t kSphere = at.ui, kClass = at.ui_class;
    constexpr uint32_t kItems = sphere::kItemManager;
    if (!kSphere || peek(kSphere) != kClass || int32_t(peek(kSphere + 0x40)) > 0 || peek(kSphere + 0x38) != 0) return Sphere::None;
    const uint32_t flags = peek(kSphere + 0x54);
    if (flags & 0xFF0000) return Sphere::None;
    if (flags & 0xFF) return Sphere::Open;
    const uint32_t items = peek(kItems);
    const bool ram = items >= 0x02000000u && items < 0x023FFF00u && !(items & 3);
    return (flags & 0xFF00) && ram && peek(items + 0xB8) >> 16 != 0 ? Sphere::Ready : Sphere::None;
}

// The page drawn on with A outside any scene: the Cyclone Slate (59, WallPicture::kSlate).
constexpr bool draw_page(uint32_t mode) { return mode == 59; }

// A picture on a wall looked at up close (the Temple of Fire's "1 4 2 3", the smith's Triforce, the sun crest's tablet):
// the picture fills the touch screen, with the back arrow at its bottom left and a green Map (or Sea Chart) button at
// its bottom right. The game says Link may walk all the while, so nothing knew that a screen was up: no pointer, B was
// the sword's, and only a finger or the mouse got out. Now B taps the arrow and the player's map key the Map button,
// whatever the Controls and Virtual stylus settings; the map key again closes the map the button opened. The buttons
// are found by their sprites, else touched where the game has them.
class WallPicture {
public:
    static constexpr uint32_t kUp = 55;        // the touch screen's mode: the picture, taking taps
    static constexpr uint32_t kSlate = 59;     // ... the Cyclone Slate at sea, taking taps: the same two buttons (Sea Chart)
    static constexpr uint32_t kChartIn = 40, kChartOpen = 44;  // the chart it opens: sliding in (then as the map), and up
    static constexpr uint32_t kMapFirst = 2;   // the land map: 2 and 3 as it slides in, 4 (MapInTalk::kMapOpen) taking taps
    static constexpr int kTapFrames = 4;       // as the pointer's B (pointer.hpp)
    static constexpr int kBackX = 16, kBackY = 180, kMapX = 233, kMapY = 175;
    struct In {
        uint32_t mode = 0;                  // the touch screen's mode, 0 when not in the game
        const std::vector<ntr::ObjRect>* objs = nullptr;  // the touch screen's sprites
        bool map_key = false;               // the player's map key went down
        bool no_map = false;                // the number sign: Rewrite is where the Map button would be
        bool busy = false;                  // a message, or a finger on the touch screen
        uint32_t held = 0, pressed = 0;     // the player's DS buttons
    };
    struct Out {
        bool touch = false;
        int x = 0, y = 0;    // DS pixels
        uint32_t keys = 0;   // the buttons nothing else must see this frame
    };
    static constexpr uint32_t kKeyB = 1u << 1, kKeySelect = 1u << 2, kKeyDown = 1u << 7;  // (DS bits: ntr::Key)

    // The picture's own buttons among the sprites: the arrow is one 32x32 sprite in a bottom corner, the Map button is
    // put together from several in the other. False: not there (it is sliding in or out).
    static bool up(uint32_t mode) { return mode == kUp || mode == kSlate; }
    // (The number sign's Rewrite, in the other corner, has the arrow's palette but is wider: the narrower of the two.)
    static bool find(const std::vector<ntr::ObjRect>& objs, bool back, int& x, int& y) {
        constexpr int kBackPalette = 7, kMapPalette = 10;  // (the art's: the same on either side)
        struct Box { float x0 = 256, y0 = 192, x1 = 0, y1 = 0; } side[2];
        for (const ntr::ObjRect& o : objs) {
            if (o.palette != (back ? kBackPalette : kMapPalette) || o.h() < 32 || o.y1 < 184 || o.y0 >= 192) continue;
            Box& b = side[o.x0 + o.x1 > 256 ? 1 : 0];
            b.x0 = std::min(b.x0, float(o.x0)), b.y0 = std::min(b.y0, float(o.y0));
            b.x1 = std::max(b.x1, float(o.x1)), b.y1 = std::max(b.y1, float(o.y1));
        }
        const auto there = [](const Box& b) { return b.x1 > b.x0 && b.y1 > b.y0; };
        if (!there(side[0]) && !there(side[1])) return false;
        const Box& b = !there(side[1]) || (there(side[0]) && side[0].x1 - side[0].x0 <= side[1].x1 - side[1].x0) ? side[0]
                                                                                                                 : side[1];
        x = int(b.x0 + b.x1) / 2, y = int(b.y0 + b.y1) / 2;
        x = std::clamp(x, 0, 255), y = std::min(y, 191);
        return true;
    }

    Out step(const In& in) {
        Out o;
        const bool up = WallPicture::up(in.mode), map_open = in.mode == MapInTalk::kMapOpen || in.mode == kChartOpen;
        const bool map = map_open || in.mode == kChartIn || (in.mode >= kMapFirst && in.mode < MapInTalk::kMapOpen);
        if (up) from_picture_ = true;
        else if (!map) from_picture_ = false;  // (back in play, or another screen)
        const bool map_up = map && from_picture_;
        if (!up && !map_up) {
            want_ = None, tap_ = 0;
        } else if (!in.busy && tap_ == 0) {
            // (the map's own B is the pointer's, or the game's)
            if (up && (in.pressed & kKeyB)) want_ = Back, swallow_ |= kKeyB;
            else if (in.map_key && !(up && in.no_map)) want_ = up ? Map : Back, swallow_ |= in.pressed & (kKeySelect | kKeyDown);
            if (want_ != None && (up || map_open)) {
                x_ = want_ == Back ? kBackX : kMapX, y_ = want_ == Back ? kBackY : kMapY;
                if (in.mode == kUp && in.objs) find(*in.objs, want_ == Back, x_, y_);
                tap_ = kTapFrames, want_ = None;
            }
        }
        if (tap_ > 0) tap_--, o.touch = true, o.x = x_, o.y = y_;
        swallow_ &= in.held | in.pressed;  // (until let go: that B is not also the sword's)
        o.keys = swallow_;
        return o;
    }
    // The picture, or the map opened from it: the map key is this class's.
    bool active() const { return from_picture_; }

private:
    enum Want { None, Back, Map };
    Want want_ = None;
    bool from_picture_ = false;
    int tap_ = 0, x_ = 0, y_ = 0;
    uint32_t swallow_ = 0;
};

}  // namespace ph::assist
