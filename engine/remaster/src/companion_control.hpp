// A companion the player can take over without the stylus: Gongoron (Phantom Hourglass) and Phantom Zelda (Spirit
// Tracks). What both games' sides answer (ICompanionControlAdapter), the gate, and the controls of a companion that is
// swapped in for Link and rolls (CompanionControlController: Gongoron). Zelda's own orders are phantom_control.hpp,
// whose adapter is one of these too. Nothing here knows the emulator, the game's memory or the frontend.
#pragma once

#include <cstdint>

namespace ntr::remaster {

enum class CompanionKind : uint8_t { None, PhGongoron, StPhantomNormal, StPhantomTorch, StPhantomWarp, StPhantomWrecker, StZelda };
const char* companion_kind_name(CompanionKind k);

// What the game says of the companion this frame. As it is made, nothing can be controlled.
struct CompanionContext {
    bool can_control_now = false;      // known release, right place, the player free to act, the companion there
    CompanionKind kind = CompanionKind::None;
    bool is_companion_active = false;  // the player's controls are the companion's (not Link's)
    bool is_rolling = false;
    bool is_link_mounted = false;      // Link rides on the companion
    bool is_busy_or_locked = false;    // a scene, a knock-back, a warp: no order now
    int available_warp_eyes = 0;
};

// May the companion's controls take anything from the player? No, unless everything says yes.
inline bool can_control_companion_now(const CompanionContext& c) {
    return c.can_control_now && c.kind != CompanionKind::None;
}

// The game's side. Called on the game's thread.
class ICompanionControlAdapter {
public:
    virtual ~ICompanionControlAdapter() = default;
    virtual CompanionContext companion() = 0;
};

// ...of a companion the player becomes, and Link waits meanwhile.
class ISwapCompanionAdapter : public ICompanionControlAdapter {
public:
    virtual void ask_swap() = 0;  // as the game's own portrait does; asked again until it is done
    // Attack an enemy in reach (true: the game does it from here), or roll straight on (false). Every frame it lasts.
    // (sx, sy) is the walking stick, right and down.
    virtual bool strike(float sx, float sy) = 0;
    virtual void end_strike() = 0;
};

// The player, this frame. Held states; the controller finds the presses.
struct CompanionInput {
    bool swap = false;    // LT, or R on the keyboard
    bool attack = false;  // B
    float lx = 0, ly = 0, rx = 0, ry = 0;  // sticks (right, down)
};

struct CompanionOutput {
    CompanionKind kind = CompanionKind::None;  // None: the gate is closed, and nothing is taken
    bool active = false;        // the companion has the controls
    bool takes_attack = false;  // B is the companion's
    bool takes_camera = false;  // the right stick rests: it would bring a touch up in the middle of a roll
    bool striking = false;
    bool swapped = false;       // the controls changed hands this frame
};

class CompanionControlController {
public:
    // One frame. With `enabled` false the adapter is not asked anything (but to end a strike, once).
    CompanionOutput step(ISwapCompanionAdapter& a, const CompanionInput& in, bool enabled);
    void reset() { *this = CompanionControlController{}; }  // (a state loaded, the game restarted)

    static constexpr int kTap = 20;        // frames: a longer hold of the swap key is no tap
    static constexpr int kPatience = 30;   // ...a swap is asked for (the game does not take it while he is knocked back)
    static constexpr int kStrike = 40;     // ...a press of B rolls on for; held, for as long as it is
    static constexpr int kHoming = 90;     // ...a strike at an enemy may take, wherever they are
    static constexpr int kWindUp = 30;     // ...he has to start rolling: else something is in his way
    static constexpr float kRest = 0.3f;

private:
    void stop(ISwapCompanionAdapter& a);

    CompanionInput prev_;
    int held_ = 0;         // frames the swap key has been held; -1: that hold does not count
    int pending_ = 0;      // frames left to ask for a swap
    bool was_active_ = false, open_ = false;
    int strike_ = 0;       // frames of the strike now, 0: none
    bool rolled_ = false;  // ...and he has rolled in it
    bool homing_ = false;  // ...and it is at an enemy
    bool drop_attack_ = false;  // B was held through a swap: not a strike until pressed again
    bool camera_ = false;  // the right stick was held through a roll: it rests until let go
};

}  // namespace ntr::remaster
