// Direct control of a possessed Phantom (Spirit Tracks' Phantom Zelda) with a gamepad or the mouse and keyboard, no
// stylus: the states, the gate and the adapter's interface. Nothing here knows the emulator, the game's memory or the
// frontend; the game's side is an IPhantomControlAdapter (backends/melonds/src/phantom_zelda_st.hpp).
//
//   Off              the gate is closed (phantom_gate): nothing is taken from the player, the game plays as ever
//   LinkActive       the stick is Link's; Zelda can be called, told to stay or sent somewhere
//   ZeldaDirect      the stick walks her; Link rests
//   ZeldaTacticalPath  a path is being drawn for her; she waits, Link rests
//
// While Link rides her shield the stick is hers by itself, and Link's again when he is off. She is given up at a room
// change, a cutscene, when she leaves the Phantom and when Link is hurt.
#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

#include "companion_control.hpp"

namespace ntr::remaster {

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

// (Herself: Zelda on her own feet, in no Phantom. She walks, follows a path, comes and stays; there is nothing for her to
// use, no sword and no shield.)
enum class PhantomForm : uint8_t { None, Normal, Torch, Warp, Wrecker, Herself };
const char* phantom_form_name(PhantomForm f);

// What the game says this frame.
struct PhantomContext {
    bool build_ok = false;    // a title, region and revision whose addresses are known
    bool on_foot = false;     // a field on foot: no train, cannon or whistle, no flute or duet
    bool ui_free = false;     // no pause, inventory, collection, map, shop, message, item aim or pointer
    bool cutscene = false;    // (a boss's intro and outro too)
    bool loading = false;     // a room change
    bool zelda = false;       // her actor is there
    bool possessing = false;  // she is in a Phantom, or as herself (not her ghost, not an enemy Phantom)
    PhantomForm form = PhantomForm::None;
    bool link_riding = false;  // Link stands on her shield
    bool link_hurt = false;
    bool busy = false;  // she cannot take an order now: warping, stunned, held by a scene
    int scene = -1, room = -1;
    bool view_on_her = false;
    Vec3 her, link;
    float link_dx = 0, link_dz = 1;  // the way Link faces
};

enum class PhantomGate : uint8_t { Open, Build, Scene, Interface, Cutscene, Loading, NoZelda, NotInPhantom };
PhantomGate phantom_gate(const PhantomContext& c);
inline bool can_control_phantom_now(const PhantomContext& c) { return phantom_gate(c) == PhantomGate::Open; }

enum class PhantomTargetKind : uint8_t { Switch, Torch, Door, Phantom, Enemy, Wall, Eye, Key, Lock };
struct PhantomTarget {
    uint32_t id = 0;  // (the same from frame to frame)
    PhantomTargetKind kind = PhantomTargetKind::Switch;
    Vec3 pos;
    bool projected = false;  // sx, sy hold (also a little off the picture)
    float sx = 0, sy = 0;    // touch-screen pixels (not projected: far outside, the way it lies from her)
};

// What every companion's side answers (companion_control.hpp), from hers; `eyes`: the ones she can warp to now.
CompanionContext companion_of(const PhantomContext& c, int eyes);

// The game's side. Every call is made on the game's thread, once a frame at most.
class IPhantomControlAdapter : public ICompanionControlAdapter {
public:
    CompanionContext companion() override;  // (from context() and targets())
    virtual PhantomContext context() = 0;
    // The things she can be sent to in her form (eyes for a Warp Phantom).
    virtual void targets(const PhantomContext& c, std::vector<PhantomTarget>& out) = 0;
    // A way on the screen (right, down) as a unit way on the ground.
    virtual void ground_dir(float sx, float sy, float& dx, float& dz) = 0;
    // The ground, at her height, under a touch-screen pixel.
    virtual bool ground_at(float px, float py, Vec3& out) = 0;

    virtual void steer(float dx, float dz, float tilt) = 0;  // walk that way
    virtual void stop() = 0;                                 // stand, nothing queued
    virtual void draw_path(const std::vector<Vec3>& points) = 0;  // shown while she waits
    // As herself, before each draw_path: the path's pen (`start`: it goes down), put on the floor and into the room, with the
    // view kept on it.
    virtual void follow_pen(Vec3& pen, bool start) { (void)pen, (void)start; }
    virtual void walk_path(const std::vector<Vec3>& points) = 0;  // go
    virtual void act_on(const PhantomTarget& t) = 0;  // walk there and use it: strike, light, grab, talk
    virtual void attack() = 0;                        // her sword, or her torch
    virtual void roll(bool on) = 0;                   // a Wrecker's, as long as it is on
    virtual void shield(bool on) = 0;                 // stand and keep facing the same way
    virtual void call() = 0;                          // come to Link
    virtual void warp_to(const PhantomTarget& eye) = 0;
    virtual void hop_off(float sx, float sy) = 0;  // Link jumps off her shield that way
    virtual void focus(bool on_her) = 0;           // the camera
};

// The player, this frame. Held states; the controller finds the presses.
struct PhantomInput {
    float lx = 0, ly = 0, rx = 0, ry = 0;  // sticks (right, down; WASD or the arrows are the left one)
    bool swap = false;        // LT, R or the phone's button: a tap swaps, held it is a modifier
    bool swap_is_shield = false;  // (LT: held while she has the stick, it is the shield)
    bool shield = false;      // left Shift
    bool attack = false;      // B
    bool action = false;      // A
    bool eyes = false;        // Y
    bool call = false, stay = false, go = false;
    bool hold_call = false;   // the swap key held alone calls her (a controller whose D-pad cannot), and she is away
    bool mouse = false;       // the mouse is over the picture, at (mx, my) in touch-screen pixels
    float mx = 0, my = 0;
    bool right_button = false;
};

enum class PhantomState : uint8_t { Off, LinkActive, ZeldaDirect, ZeldaTacticalPath };
const char* phantom_state_name(PhantomState s);

struct PhantomOutput {
    PhantomState state = PhantomState::Off;
    // What the game must not see of the player's this frame. All false while the gate is closed.
    bool takes_stick = false;    // the walking stick, WASD, the arrows, A
    bool takes_attack = false;   // B
    bool takes_eyes = false;     // Y
    bool takes_dpad = false;     // the D-pad (a call, stay or go)
    bool takes_camera = false;   // the right stick (choosing an eye)
    bool swapped = false;        // the stick changed hands: presses held for Link are dropped
    bool aiming_eye = false;
    bool has_marker = false;     // the thing A, or a send, would use
    PhantomTarget marker;
    PhantomForm form = PhantomForm::None;
};

class PhantomControlController {
public:
    // One frame. With `enabled` false nothing is asked of the adapter but a stop, once, if she had the stick.
    PhantomOutput step(IPhantomControlAdapter& a, const PhantomInput& in, bool enabled);
    void reset() { *this = PhantomControlController{}; }  // (a state loaded, the game restarted)
    PhantomState state() const { return state_; }

    static constexpr int kTap = 20;       // frames: a shorter hold of the swap key is a tap
    static constexpr int kShieldAfter = 8;  // ...and a trigger held this long is the shield
    static constexpr float kDead = 0.3f;
    static constexpr float kPointGap = 0.5f;  // units between a path's points, as the DS lays them
    static constexpr size_t kMaxPoints = 99;

private:
    void leave(IPhantomControlAdapter& a);  // she stops, whatever she held is let go
    void give_to(IPhantomControlAdapter& a, PhantomState s, PhantomOutput& out);
    void extend_path(Vec3 to);
    void end_path(Vec3 to);  // ...and to the very spot
    void send(IPhantomControlAdapter& a, const PhantomContext& c, float dx, float dz);
    const PhantomTarget* nearest_pixel(float px, float py, float within) const;
    const PhantomTarget* beside(IPhantomControlAdapter& a, const PhantomInput& in, const PhantomContext& c) const;
    void link_active(IPhantomControlAdapter& a, const PhantomInput& in, const PhantomContext& c, PhantomOutput& out);
    void zelda_direct(IPhantomControlAdapter& a, const PhantomInput& in, const PhantomContext& c, PhantomOutput& out);
    bool mouse(IPhantomControlAdapter& a, const PhantomInput& in, const PhantomContext& c, PhantomOutput& out);
    void choose_eye(IPhantomControlAdapter& a, const PhantomInput& in, const PhantomContext& c, PhantomOutput& out);

    PhantomState state_ = PhantomState::Off;
    PhantomInput prev_;
    bool riding_ = false, steering_ = false, rolling_ = false, shield_ = false;
    int scene_ = -1, room_ = -1;
    int held_ = 0;        // frames the swap key has been held
    bool used_ = false;   // ...and it was a modifier: letting go does not swap
    std::vector<PhantomTarget> targets_;
    std::vector<Vec3> path_;
    Vec3 pen_;
    bool pen_down_ = false;  // (its first frame is over)
    bool mouse_path_ = false, mouse_down_ = false;
    float down_x_ = 0, down_y_ = 0;
    Vec3 drag_end_;
    PhantomState back_ = PhantomState::LinkActive;  // (after a path is drawn)
    bool eye_mode_ = false, eye_flick_ = false;
    uint32_t eye_ = 0;
};

// The eye to choose next from `from` the way (dx, dz) points on the ground (eyes off the picture count too);
// nullptr if none lies that way.
const PhantomTarget* eye_towards(const std::vector<PhantomTarget>& eyes, const PhantomTarget& from, float dx, float dz);
// The best target from `at` within a cone the way (dx, dz) points, nearest first; nullptr if none.
const PhantomTarget* target_in_cone(const std::vector<PhantomTarget>& targets, const Vec3& at, float dx, float dz,
                                    float reach = 14.0f, float cos_half = 0.8f);

}  // namespace ntr::remaster
