// The fog of the north-west sea (Phantom Hourglass): the ship must cross seven gates between the rocks in order (the
// route of the memo from Molida), or it is sent back as it leaves. The game's object for it (GSMG, overlay 15
// 0x0214F954) counts a gate when the ship's step of this frame crosses it. The step alone: where the ship is moved from
// outside between two frames, by Faster sailing (ph_assist.hpp, SailBoost) or while it backs up (ph_sailing.hpp,
// Reverse), a gate crossed there went by unseen, the count was wrong from then on, and the right route led back to the
// start. Here the game's own count is given the whole way since it last looked. Pure: the game's memory through `peek`
// / `poke` (tests/test_sailing.cpp). The hooks: ph_hooks.cpp, config/azee/hooks.txt (the USA release alone: neither
// moves the ship on the Europe release).
#pragma once

#include <cstdint>

namespace ph::fog {

constexpr uint32_t kShipPos = 0x027E0F94;   // gPlayerPos: x, y, z (Q12)
constexpr uint32_t kShip = 0x027E10A4;      // -> the ship; +0x14: its place before its step of this frame
constexpr uint32_t kGates = 0x1A4;          // in the object: +0 how many gates (7), +1 how many crossed (bytes)
constexpr int32_t kNear = 512;              // Q12: the most it is moved between two frames (2x: some 135), with room to
                                            // spare; more is a jump (sent back, a warp, a state loaded), not a way sailed

class Gates {
public:
    // The ship was moved astern since the last count.
    void backed() { backing_ = true; }

    // Around the game's count, for its object at `obj`.
    template <class Peek, class Poke>
    void before(uint32_t obj, const Peek& peek, const Poke& poke) {
        was_ = crossed(obj, peek);
        const uint32_t ship = peek(kShip);
        prev_ = in_ram(ship) ? ship + 0x14 : 0;
        if (prev_) {
            px_ = peek(prev_), pz_ = peek(prev_ + 8);
            if (obj == obj_ && near(px_, x_) && near(pz_, z_) && (px_ != x_ || pz_ != z_)) poke(prev_, x_), poke(prev_ + 8, z_);
            else prev_ = 0;
        }
        // Astern, the last gate crossed is taken back, so that it counts again on the way ahead: the count is put one
        // lower, and the game finds that gate crossed or not.
        stern_ = backing_ && was_ > 0, backing_ = false;
        if (stern_) set_crossed(obj, was_ - 1, peek, poke);
    }
    // How many gates are crossed now, or -1 if as many as before.
    template <class Peek, class Poke>
    int after(uint32_t obj, const Peek& peek, const Poke& poke) {
        if (prev_) poke(prev_, px_), poke(prev_ + 8, pz_);
        if (stern_) set_crossed(obj, crossed(obj, peek) == was_ ? was_ - 1 : was_, peek, poke);
        obj_ = obj, x_ = peek(kShipPos), z_ = peek(kShipPos + 8);
        const int now = crossed(obj, peek);
        return now != was_ ? now : -1;
    }

private:
    static bool in_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
    static bool near(uint32_t a, uint32_t b) {
        const int32_t d = int32_t(a - b);
        return d > -kNear && d < kNear;
    }
    template <class Peek>
    static int crossed(uint32_t obj, const Peek& peek) { return int(peek(obj + kGates) >> 8 & 0xFF); }
    template <class Peek, class Poke>
    static void set_crossed(uint32_t obj, int n, const Peek& peek, const Poke& poke) {
        poke(obj + kGates, (peek(obj + kGates) & ~0xFF00u) | uint32_t(n) << 8);
    }

    uint32_t obj_ = 0, x_ = 0, z_ = 0;         // the object, and where the ship was as it last counted
    uint32_t prev_ = 0, px_ = 0, pz_ = 0;      // the game's word for "before", lent for the count (0: not)
    int was_ = 0;
    bool backing_ = false, stern_ = false;
};

Gates& gates();  // ph_hooks.cpp

}  // namespace ph::fog
