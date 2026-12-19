// The new controls' rules (ph_direct.hpp), what of them does not need the game: the tests check them.
// The moves (Move, move_bit), angles and speeds from a stick, Rub (rubbing the stylus), Pending (presses kept for the game),
// and the scores that choose what Link acts on, targets or locks on to. Header only, standard library only
// (tests/test_controls.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace ph::direct {

// The things a button makes Link do; Input::pressed holds them as move_bit()s.
enum class Move : uint8_t {
    Slash,   // the sword, to one side and then the other
    Thrust,  // straight ahead; with an enemy there, a little away, a jump at it (as tapping it does)
    Spin,    // all the way round
    Target,  // at the nearest enemy, the jump whatever it is
    Roll,    // with something in his hands: put down
    Act,     // talk, read, open, lift, grab; with something in his hands, throw it or put it down; nothing there: a roll
    Count
};
constexpr int kMoves = int(Move::Count);
constexpr uint32_t move_bit(Move m) { return 1u << int(m); }

// The game's angles: a turn is 0x10000, 0 down, 0x4000 right, 0x8000 up.
// (angle_of: the way a stick points, x right, y down.)
uint16_t angle_of(float x, float y);
// How fast, of 0x1000: none inside the dead zone, a walk just past it, a run near the edge.
uint32_t speed_of(float x, float y, float dead);
// How far apart two angles are, 0..0x8000.
int apart(uint16_t a, uint16_t b);

// The stylus rubbed (something holds Link, or he is dizzy): what the sticks and the buttons do instead, whichever, however.
class Rub {
public:
    static constexpr float kEnough = 0.16f;
    // A frame: where the sticks are, and whether a button went down.
    // (It adds up how much they moved, decaying each frame; fast(): enough of it to count as rubbing.)
    void frame(float lx, float ly, float rx, float ry, bool pressed) {
        const float moved = std::hypot(lx - lx_, ly - ly_) + std::hypot(rx - rx_, ry - ry_);
        const float held = std::max(0.0f, std::hypot(lx, ly) - 0.25f) + std::max(0.0f, std::hypot(rx, ry) - 0.25f);
        lx_ = lx, ly_ = ly, rx_ = rx, ry_ = ry;
        much_ = much_ * 0.86f + std::max(0.0f, moved - 0.03f) + 0.05f * held + (pressed ? 0.6f : 0.0f);  // (a stick's trembling: not it)
    }
    bool fast() const { return much_ > kEnough; }

private:
    float lx_ = 0, ly_ = 0, rx_ = 0, ry_ = 0, much_ = 0;
};

// What was pressed, kept until the game asks for it: it looks every second or third frame, and not while Link is busy.
class Pending {
public:
    static constexpr int kKept = 14;  // frames: a button pressed a little early still counts
    // press: move_bit()s just pressed, each kept kKept frames; frame: once a frame, they age; has / take: whether one is
    // pending (take also clears it, and says whether it was).
    void press(uint32_t moves);
    void frame();
    bool has(Move m) const { return left_[size_t(m)] > 0; }
    bool take(Move m);
    void clear() { left_.fill(0); }

private:
    std::array<int, size_t(kMoves)> left_{};
};

// Of what is around Link, the one he would act on: the lowest score, or < 0 for one out of reach. `forward` and `side`:
// how far it is ahead of him and to his side, in the game's units (a tile is 1).
// act_score: what Act reaches (within 2.2, ahead); target_score: the enemy Target goes for (within 5.5, ahead first).
float act_score(float forward, float side, float height);
float target_score(float forward, float side, float height);
// And of the enemies, the one to lock on to: any way round him, the ones ahead before.
float lock_score(float forward, float side, float height);
// Whether Thrust is a jump, at one so far: not at one within the sword's reach.
inline bool jumps_at(float far, bool locked) { return far > 1.15f && far < (locked ? 6.5f : 4.0f); }
constexpr float kLockFar = 8.5f, kLockLost = 11.0f;  // (as far as one is looked for; as it is lost)
// The next of his items after `item` (of the game's 2..8, `has` a bit each), or before it; the same when there is no other.
int next_item(uint32_t has, int item, int step);

inline uint16_t angle_of(float x, float y) {
    return uint16_t(int(std::lround(std::atan2(x, y) * (65536.0f / 6.28318531f))) & 0xFFFF);
}

inline uint32_t speed_of(float x, float y, float dead) {
    const float push = std::min(1.0f, std::hypot(x, y));
    if (push < dead) return 0;
    // (the game's own curve is the square of how far the stylus is, all the way at 80 pixels: a stick wants a run before
    // its very edge, where few sticks reach in every direction)
    const float t = std::clamp((push - dead) / std::max(0.05f, 0.9f - dead), 0.0f, 1.0f);
    return uint32_t(std::lround(4096.0f * (0.16f + 0.84f * t * t)));
}

inline int apart(uint16_t a, uint16_t b) { return std::abs(int(int16_t(a - b))); }

inline void Pending::press(uint32_t moves) {
    for (int m = 0; m < kMoves; m++)
        if (moves & (1u << m)) left_[size_t(m)] = kKept;
}
inline void Pending::frame() {
    for (int& n : left_) n = std::max(0, n - 1);
}
inline bool Pending::take(Move m) {
    const bool had = has(m);
    left_[size_t(m)] = 0;
    return had;
}

inline float act_score(float forward, float side, float height) {
    const float d = std::hypot(forward, side);
    if (std::abs(height) > 1.6f || d > 2.2f) return -1.0f;
    // (beside or behind him is not it, unless he stands on it: walking against a wall he does not quite look at it)
    if (d > 0.45f && forward < (d < 1.25f ? 0.2f : 0.5f) * d) return -1.0f;
    if (d > 1.5f && std::abs(side) > 0.7f) return -1.0f;      // (a shop's counter between them: straight ahead)
    return d + std::abs(side) * 0.8f;
}

inline float lock_score(float forward, float side, float height) {
    const float d = std::hypot(forward, side);
    if (std::abs(height) > 2.5f || d > kLockFar) return -1.0f;
    return d * (1.0f + 0.5f * (1.0f - forward / std::max(0.1f, d)));
}

inline int next_item(uint32_t has, int item, int step) {
    constexpr int kFirst = 2, kItems = 7;  // boomerang, shovel, bombs, bow, grappling hook, bombchus, hammer
    const bool none = item < kFirst || item >= kFirst + kItems;
    int at = none ? (step > 0 ? -1 : 0) : item - kFirst;
    for (int i = 0; i < kItems; i++) {
        at = (at + (step > 0 ? 1 : kItems - 1)) % kItems;
        if (has & (1u << (kFirst + at))) return kFirst + at;
    }
    return item;
}

inline float target_score(float forward, float side, float height) {
    const float d = std::hypot(forward, side);
    if (std::abs(height) > 1.1f || d > 5.5f) return -1.0f;  // (not one up on a ledge)
    if (d > 2.0f && forward < -0.2f * d) return -1.0f;
    return d * (forward >= 0 ? 1.0f : 1.6f) + std::abs(side) * 0.35f;
}

}  // namespace ph::direct
