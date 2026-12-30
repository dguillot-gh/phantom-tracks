// Phantom Hourglass's side of the companion controls (engine/remaster/src/companion_control.hpp): Gongoron, in the Goron
// Temple and against Dongorongo. A swap is asked for as the game's own portrait asks for it, and the game does it; a
// strike is a tap on an enemy in reach, as with the stylus (ph_pad_hooks.hpp, set_strike): he rolls at them and jumps, and
// with nobody in reach a roll straight on.
//
// The data is at the same addresses in the USA, Europe and Korea releases (zeldaret/ph; measured on the USA one, and seen
// in the running Korean one). No other release is let through.
//   gPlayerLink          -> +0x5D: "swap asked for" (a byte). PlayerLink's update makes its own checks (his health, what
//                        he is doing, the story's flags), swaps or not, and clears it.
//   data_027e103c        -> the HUD: +0x26 its kind (1 to 3 have the portrait), +0 its parts, there +0x30 the portrait,
//                        +0xA3 of that: shown. Hidden, a tap there does nothing, and neither does our swap.
//   gPlayerControlData   -> the character played now
//   gPlayerControlDatas  -> {Link's, Gongoron's}; no Gongoron: 0
//   gLinkState, gLinkStates: the state now, and the table: 0 stand and walk, 3 follow, 4 roll, 5 hurt, 6 scene. For
//                        Gongoron, 4 with +4 = 9 is his roll, and what he touches in it is attacked.
//   gActorManager        -> +0 the count (u16), +0x10 the actors. 'PLDM' is the one of the two who waits.
#pragma once

#include <cstdint>
#include <functional>

#include "companion_control.hpp"

namespace ph::gongoron {

struct Mem {
    std::function<uint32_t(uint32_t)> rd;
    std::function<void(uint32_t, uint32_t)> wr;
};

constexpr int kGoronTemple = 32, kDongorongo = 46;  // (ph_warp.cpp's courses)

class GongoronAdapter : public ntr::remaster::ISwapCompanionAdapter {
public:
    // What the frontend knows this frame.
    struct Frame {
        bool build_ok = false;  // a supported release
        bool free = false;      // the player may act: no menu, message, scene, item, pointer or touch of the game's own
        int course = -1;
        int camera = -1;        // the way the camera looks (0x10000 a turn), -1 not known
        uint32_t refused = 0;   // the target that could not be tapped (ph_pad_hooks.hpp, strike_refused)
    };
    void begin(Mem m, const Frame& f) { m_ = std::move(m), f_ = f; }

    ntr::remaster::CompanionContext companion() override;
    void ask_swap() override;
    bool strike(float sx, float sy) override;
    void end_strike() override { strike_ = -1, target_ = 0, straight_ = false; }

    // The way he is to roll in the world (0x10000 a turn, 0 to +z), -1: no strike.
    int strike_angle() const { return strike_; }
    // Whom he strikes at (an actor), 0 nobody; and whether that strike began this frame.
    uint32_t strike_target() const { return target_; }
    bool strike_fresh() const { return fresh_; }

private:
    bool portrait() const;
    uint32_t r32(uint32_t a) const { return m_.rd(a & ~3u); }

    Mem m_;
    Frame f_;
    int strike_ = -1;
    uint32_t target_ = 0;
    bool fresh_ = false;
    bool straight_ = false;  // this strike's target was refused: a roll, to its end
};

}  // namespace ph::gongoron
