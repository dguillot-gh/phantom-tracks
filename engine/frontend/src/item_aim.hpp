// Item-aware aiming (both games, with Button actions): while an item is held ready, the item's own way of being used
// on the touch screen, made from the gamepad's or the mouse's input, anchored on Link - instead of Button actions'
// pointer (pointer.hpp), which stays for everything else (the game's screens, the map, a conversation) and for every
// item with the "Classic pointer" setting.
//
//   Radial   (Bow, Bombs, Whirlwind)          the right stick turns the aim around Link; RT held: the pen there,
//                                              let go: it lifts (the arrow flies; the Whirlwind blows first)
//   Path     (Boomerang, Bombchu)             RT held, the pen up on Link until the right stick draws, let go: thrown
//   Reticle  (Grappling Hook, Hammer, Shovel, Whip)  a reticle Link carries with him, anywhere on the screen (the
//                                              reach ring is a guide only); RT tapped: a tap there; held, moved,
//                                              let go: a drag (a tightrope between two pegs)
//   Brush    (Sand Wand)                       RT held: painting at the reticle; LT: sand under Link's feet
//
// Use: RT (or A, or the mouse's left button); quick action: LT (or the right button); cancel: B. Aim: the right
// stick, the mouse over the touch screen (absolute: where it is, is where it aims), or the keyboard's direction keys
// (KeyAim: while they aim, they do not walk Link).
//
// Each game's adapter (ph_aim.cpp, st_aim.cpp) reads the item and where Link is from the game into an AimCtx every
// frame; the Host gives the player's input as an AimRaw; step() returns the touch, through a StrokeEmitter
// (stroke.hpp) so the game sees every press, move and lift. Plain logic, no SDL (tests/test_item_aim.cpp).
#pragma once

#include <cstdint>

#include "aim_hud.hpp"
#include "stroke.hpp"
#include "touch_seq.hpp"

namespace ntr {

enum class AimProfile : uint8_t { None, Radial, Path, Reticle, Brush };
const char* aim_profile_name(AimProfile p);

// The game's side, every frame (the adapter's). DS pixels of the touch screen; directions are unit vectors, y down.
struct AimCtx {
    AimProfile profile = AimProfile::None;  // None: the Classic pointer
    int item = -1;                          // the game's own item number (the debug line)
    bool item_out = false;                  // held ready
    float anchor_x = 128, anchor_y = 96;    // Link on the touch screen
    bool anchor_valid = false;              // ... known (else the screen's middle)
    float origin_x = 128, origin_y = 96;    // where the game measures the aim from (Radial)
    float facing_x = 0, facing_y = -1;      // the way Link faces, on the screen
    float radius_px = 40;                   // Radial: the pen's distance from the origin at rest (a push takes it out)
    static constexpr float kWholeScreen = 320;  // a reach with no end but the screen's edges, as the stylus has
    float range_px = 96;                    // Radial: the pen's distance at a full push; Reticle/Brush: the reach
                                            // ring's radius (a guide - the game applies its own reach)
    float max_step = 0;                     // the pen's speed cap for this item (0: StrokeEmitter's)
    bool lock = false;                      // locked on to something, there: aimed at until the player aims
    float lock_x = 0, lock_y = 0;
    bool target = false;                    // Targets (item_targets.hpp): a target chosen, at (lock_x, lock_y): the pen goes
                                            // right there, whatever the stick or the mouse did before
    static constexpr int kMaxRoute = 32;  // (kMaxWayPoints, throw_way.hpp)
    int route = 0;                          // ... Path: the stroke to draw now, by itself, from Link through these and lifted
    float route_x[kMaxRoute] = {}, route_y[kMaxRoute] = {};  // at the last; Reticle: the pen, down, is drawn on to the first
    bool route_waits = false;               // ... to orbs: one a little off the picture is waited for at its edge
    bool needs_mic = false;                 // Radial: blows on release (the Whirlwind)
    bool blowing = false;                   // ... the player blows too, by the Blow button or key
    bool camera_turned = false;             // ... the game itself has the camera turned here (as in Stagnox's room)
    bool throws = false;                    // Radial: a tap at the aim instead of a hold (bombs; LT drops at Link)
    bool hold_charges = false;              // Reticle: held still is a charge (the Hammer), not a drag
    bool move_while_down = false;           // Link may walk while the pen is down
    float sight_y = 0;                      // Radial: below 0, the aim is drawn on to this height, over the top screen
                                            // joined above (the mouse: to where it is), the pen still near Link
    float start_px = 24;           // Reticle, Brush: how far in front of Link it begins (no further than range_px)
    bool stand = false;            // Link stands still with it out (Phantom Hourglass's bow: the game shoots on a walk)
    static constexpr int kMaxTargets = 8;
    int target_count = 0;                   // things to snap to (pegs, switches), DS pixels
    float target_x[kMaxTargets] = {}, target_y[kMaxTargets] = {};
};

// The player's side, every frame. Sticks -1..1, y down; triggers 0..1; the mouse in DS pixels of the touch screen,
// widescreen margins included (x may be -extra..255 + extra: only directions are taken from beyond the DS's 256).
struct AimRaw {
    float lx = 0, ly = 0, rx = 0, ry = 0;
    float kx = 0, ky = 0;      // the keyboard's direction keys, when they aim (KeyAim): -1, 0 or 1
    float lt = 0, rt = 0;
    bool a_held = false, b_pressed = false;
    float mouse_x = 0, mouse_y = 0;
    bool mouse_valid = false;  // the mouse is over the touch screen
    bool mouse_left = false, mouse_right = false;
};

struct AimTuning {
    float dead_zone = 0.20f;      // radial, of a stick's travel
    float trigger_on = 0.50f;     // a trigger this far is held...
    float trigger_off = 0.30f;    // ...and let go back this far
    float trace_speed = 4.0f;     // Path: pixels a frame, the stick all the way (the aim speed setting)
    float reticle_speed = 4.0f;   // Reticle, Brush: the same for the reticle
    float slow_factor = 0.5f;     // LT held while drawing, or near a target
    float snap_radius = 12.0f;    // a target this near slows the pen and pulls it in
    int blow_frames = 4;          // the Whirlwind's blow after the release (long enough for the guest to read, no longer: stroke.hpp's tap)
    int turn_frames = 60;         // ...and the longest it waits for Link to face the aim first
    int blow_gap = 40;            // ...and, where the game turned the camera, for so long since the player's own blow (one joined to it gives no gust)
    float key_turn = 0.07f;       // Radial: radians a frame the direction keys turn the aim (about 4 degrees)
};
// The aim speed setting's five steps (0..4, 2 the default) -> pixels a frame.
float aim_speed_px(int step);

struct AimOut {
    TouchPoint touch;            // the touch screen this frame
    bool blow = false;           // the microphone's blow sample this frame
    bool suppress_move = false;  // the stick must not walk Link this frame (the pen is down)
    AimHud hud;
};

// The Item hold setting's Toggle: a press of L or R holds the item ready - that button kept held for the game - until
// it is pressed again, or Link cannot move for a while (a screen, a conversation, a cutscene). Hold: as the buttons
// are. `item_keys`: the DS's L and R bits.
class ItemHold {
public:
    static constexpr int kLetGo = 20;  // frames Link may not move (an item's own action) before the latch lets go
    // One frame: the player's buttons -> what the game gets (the latched button added to `held`; while one is
    // latched, L and R's presses are the latch's own, not the game's).
    void step(bool toggle, bool link_free, uint32_t item_keys, uint32_t& held, uint32_t& pressed);
    bool latched() const { return key_ != 0; }
    // Put away: what was held ready has been drawn its way - once the game has thrown it. (Seen in the game: 10 frames after
    // the pen is up; let go sooner, the game puts the item away unthrown.) A press meanwhile keeps the item ready.
    static constexpr int kThrown = 18;
    void let_go() { if (key_) letting_ = kThrown; }

private:
    uint32_t key_ = 0;  // the button kept held, 0 none
    int not_free_ = 0;
    int letting_ = 0;  // frames until it lets go by itself, 0: it does not
};

// Whether the keyboard's direction keys aim the item held ready, or walk Link as they always do. A player with the mouse
// aims with it and walks with the keys, so the keys aim only once the mouse has rested for a while, and go back to
// walking the moment it moves or its left or right button is pressed.
class KeyAim {
public:
    static constexpr uint64_t kMouseRestMs = 1500;
    // Is the mouse in use for aiming: moved, or its left or right button down (SDL's masks: bit 0 left, bit 2 right). The
    // middle and side buttons never aim; they can be DS buttons (button_map.hpp), held while the direction keys aim.
    static constexpr bool mouse_aims(uint32_t buttons, float moved) { return (buttons & 0x5u) != 0 || moved > 0.5f; }
    // One look: an item is out and aimed; the direction keys held (-1..1); the mouse moved or is pressed; the time.
    void step(bool aiming, int x, int y, bool mouse_used, uint64_t now_ms) {
        if (mouse_used) mouse_ms_ = now_ms, mouse_seen_ = true, on_ = false;
        if (!aiming) on_ = false;
        else if (!mouse_used && (x || y) && (!mouse_seen_ || now_ms - mouse_ms_ >= kMouseRestMs)) on_ = true;
        x_ = on_ ? x : 0, y_ = on_ ? y : 0;
    }
    int x() const { return x_; }
    int y() const { return y_; }

private:
    bool on_ = false, mouse_seen_ = false;
    uint64_t mouse_ms_ = 0;
    int x_ = 0, y_ = 0;
};

class ItemAim {
public:
    // Profiles done so far: any other falls back to the Classic pointer.
    static bool supports(AimProfile p);

    AimOut step(const AimCtx& ctx, const AimRaw& raw, const AimTuning& tune);
    // The aiming handed back to the pointer (no item, a screen, the setting): the pen up at once, all forgotten.
    void reset();
    AimProfile profile() const { return profile_; }
    // The pad-debug line's fields (the games'): where the pen is wanted, where it is, whether it is
    // down, whether a Path stroke is still only its seed, and the aim stick's magnitude last frame.
    float want_x() const { return want_x_; }
    float want_y() const { return want_y_; }
    float pen_x() const { return pen_.pen_x(); }
    float pen_y() const { return pen_.pen_y(); }
    bool pen_down() const { return pen_.pen_down(); }
    bool seeded() const { return seeded_; }
    float stick_am() const { return last_am_; }
    bool by_keys() const { return keys_; }
    bool routing() const { return routing_; }  // a stroke by itself (AimCtx::route) under way, until the pen is up
    // The mouse aims and no mark shows where: a Path's stroke begins where the mouse is, its mark on Link until then.
    bool mouse_unmarked() const { return profile_ == AimProfile::Path && mouse_src_ && !pen_down(); }
    // Frames a dropped input may last before it counts as a let-go: a Path stroke's end is debounced
    // over it (path()), and the games hold the pen through an aiming gap of the same span.
    static constexpr int kDipFrames = 3;

private:
    // One frame's input, read once (the edges against the last frame).
    struct In {
        bool use = false, use_pressed = false, use_released = false;
        bool quick = false, quick_pressed = false;
        bool cancel = false;
        bool slow = false;          // LT held (with the stick drawing: slower)
        float ax = 0, ay = 0, am = 0;  // the aim stick past its dead zone (direction, 0..1 magnitude)
        bool mouse = false;         // the mouse is the aim
        bool mouse_draw = false;    // ...and it is drawing this frame (moved, or a button down), not just hovering
        float mx = 0, my = 0;
        bool keys = false;          // ax, ay are the keyboard's
    };
    In read(const AimCtx& ctx, const AimRaw& raw, const AimTuning& tune);
    void radial(const AimCtx& ctx, const In& in, const AimTuning& tune, AimOut& out);
    void path(const AimCtx& ctx, const In& in, const AimTuning& tune, AimOut& out);
    void reticle(const AimCtx& ctx, const In& in, const AimTuning& tune, AimOut& out);
    void brush(const AimCtx& ctx, const In& in, const AimTuning& tune, AimOut& out);
    void trail_add(float x, float y);

    AimProfile profile_ = AimProfile::None;
    StrokeEmitter pen_;
    bool rt_on_ = false, lt_on_ = false;  // the triggers past their hysteresis
    bool use_ = false, quick_ = false;     // last frame's
    bool mouse_src_ = false;
    bool keys_ = false;  // the direction keys have aimed during this hold: they do not walk Link until it ends
    float mouse_last_x_ = -1000, mouse_last_y_ = -1000;
    // Radial
    float dir_x_ = 0, dir_y_ = -1;
    bool dir_kept_ = false;  // turned by the stick or the mouse during this hold (kept when the stick springs back)
    float dist_ = 0;         // the pen's distance at the stick's last push...
    bool dist_kept_ = false;  // ...kept with the direction for the rest of the hold
    int blow_left_ = 0, turn_left_ = 0;
    int quiet_left_ = 0;     // since the player's own blow
    bool turned_ = false;    // the camera was turned during this hold
    bool hold_cancelled_ = false;  // B during this hold: nothing more until the use button is let go
    // Path, Reticle, Brush
    float want_x_ = 128, want_y_ = 96;
    bool drawing_ = false, walking_back_ = false;
    int use_drop_ = 0;  // frames the use input has been dropped mid-stroke (the dip debounce)
    bool seeded_ = false;  // Path: the stroke is still only its seed - the pen stays up (want_ on the anchor) until drawn
    bool to_lock_ = false;  // Path: drawn by itself to what Link is locked on to (AimCtx::lock), until the player draws
    bool routing_ = false, route_had_ = false;  // Path: a stroke by itself (AimCtx::route) under way; the last one's asked for still
    int leg_ = 0, leg_hold_ = 0;                // ... the point it goes to, and the frames the pen has been there
    int leg_near_ = 0;                          // ... or a step behind it (it walks away)
    int leg_still_ = 0;                         // ... or has waited at the picture's edge for it, and it came no nearer
    float leg_off_ = 0;                         // ... how far off the picture it was at its nearest
    bool route_step(const AimCtx& c, const In& in);
    float last_am_ = 0;    // the aim stick's magnitude, last frame (the debug line)
    float ret_dx_ = 0, ret_dy_ = -24;  // the reticle, from Link
    bool ret_kept_ = false;             // the player has moved it since (it leaves what he is locked on to)
    bool ret_set_ = false;              // (placed in front of Link when the item comes out)
    int held_frames_ = 0;               // frames RT has been held this time
    bool held_moved_ = false;           // the reticle moved while held (a drag, not a tap)
    int tap_left_ = 0;                  // frames more a quick tap keeps the pen down (a 4-frame tap)
    // The reticle's point (from Link while the pen is up, kept to the reach and the screen), and the stick or mouse
    // moving it (Reticle, Brush).
    void move_reticle(const AimCtx& c, const In& in, const AimTuning& t, bool fixed);
    float trail_x_[AimHud::kTrail] = {}, trail_y_[AimHud::kTrail] = {};
    int trail_n_ = 0;
};

}  // namespace ntr
