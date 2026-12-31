// Hopping off the corner of a ledge with the direction keys (Button actions, both games).
//
// At a ledge the game has Link hop once he runs at it straight enough, up to about 37 degrees to either side. Two keys
// held point exactly 45 degrees between the axes, and most ledges lie along them: at the corner of one that is too slant
// for either edge, and he ran on the spot there for as long as the keys were held. A stylus or a stick only has to be
// a little off the diagonal to hop, and the keys cannot be.
//
// So when a diagonal of the keys has him stuck on the spot, his run is turned a little, to one side and then to the
// other, as a stick would be (kTurn). Whether he hops, and where to, is the game's own. Each side is tried once: in the
// corner of two walls he then runs on the spot as before, until he has got away from it or the keys change.
//
// Pure: no game memory (engine/tests/test_corner_hop.cpp). Positions are the game's (4096 = 1), and so are the angles
// (0 down the screen, 0x4000 right, 0x10000 all round).
#pragma once

#include <cmath>
#include <cstdint>

namespace ntr {

class CornerHop {
public:
    static constexpr int kStuck = 3;      // updates of Link he has to be stuck for
    static constexpr int kTry = 5;        // updates each side is tried for
    static constexpr int kTurn = 0x800;   // 11.25 degrees: 33.75 from straight over the edge
    static constexpr double kStill = 0.03;  // units he may move in an update and still be stuck (a run is about 0.17)
    static constexpr double kAway = 0.5;  // units from where both sides were tried until they are again
    static constexpr uint64_t kGap = 4;   // frames between two updates; more, and it begins again

    // Each update the direction keys run Link the way `way`, from where he is: the way to run him.
    int run(uint64_t frame, int way, int32_t x, int32_t z) {
        if (!ran_ || way != way_ || frame - frame_ > kGap) stuck_ = 0, try_ = 0, tried_ = false;
        else if (try_) try_ = try_ < 2 * kTry ? try_ + 1 : 0;
        else stuck_ = apart(x, z, x_, z_) < kStill ? stuck_ + 1 : 0;
        ran_ = true, frame_ = frame, way_ = way, x_ = x, z_ = z;
        if (tried_ && apart(x, z, spot_x_, spot_z_) > kAway) try_ = 0, tried_ = false;
        if ((way & 0x3FFF) != 0x2000) return way;
        if (!try_ && !tried_ && stuck_ >= kStuck) stuck_ = 0, try_ = 1, tried_ = true, spot_x_ = x, spot_z_ = z;
        if (!try_) return way;
        return (way + (try_ <= kTry ? kTurn : -kTurn)) & 0xFFFF;
    }
    // Something else moves him (the stick, the stylus, a walk), or nothing does.
    void stop() { ran_ = false; }

private:
    static double apart(int32_t ax, int32_t az, int32_t bx, int32_t bz) {
        return std::hypot(double(ax) - double(bx), double(az) - double(bz)) / 4096.0;
    }
    bool ran_ = false, tried_ = false;
    int stuck_ = 0, try_ = 0, way_ = 0;
    uint64_t frame_ = 0;
    int32_t x_ = 0, z_ = 0, spot_x_ = 0, spot_z_ = 0;
};

}  // namespace ntr
