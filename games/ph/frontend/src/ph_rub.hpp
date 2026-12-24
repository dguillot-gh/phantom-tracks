#pragma once
// The RUB! prompt of a sword clash (Bellum's on the Ghost Ship's deck, Jolene's on her ship's): the stylus rubbed left
// and right before the time is up wins it. With a controller or the keyboard, mashing A or B rubs. When one is on:
// ph_pad_hooks.hpp, rub_clash(). The same sweep answers Link frozen (LinkStateDamage rubbing to get free),
// which counts the same turns (15 of them): ph_pad_hooks.hpp, frozen(). And an enemy that has hold of him: held_by().
#include <cstdint>

#include "touch_seq.hpp"

namespace ph::rub {

// The game counts turns of the stylus (USA PlayerControl::func_020b12ec), each within 7 ticks of the one before: a clash
// wants 30 of them. Bellum's gives 150 ticks (5 seconds), Jolene's 120; RYDM's hurts Link every 90 until they are done,
// so a stroke takes two ticks: 30 in about 2. It only compares two moves when the one before went both across and up or
// down: a level stroke never turns, so the sweep slants (kSlant pixels across for each one down).
constexpr int kX0 = 86, kX1 = 170, kY = 110;  // the sweep, DS pixels
constexpr int kStep = 21;                     // pixels across a frame
constexpr int kSlant = 7;
constexpr int kHold = 20;                     // frames a press keeps the stylus down

// What has hold of Link: PlayerLinkBase + 0x48 (u16), at gPlayerLink (DTCM, the same in both releases). LinkStateRoll
// answers the stylus's turns for each of these (USA func_ov005_02108014): Gels and Phantom Eyes stuck to him (each turn
// shakes, one falls off at a time), a sandworm's mouth, a Like Like's (each turn takes 20 ticks off his time inside;
// out before it ends, he keeps his shield).
constexpr uint32_t kPlayerLink = 0x027E0FC8, kHeldFlags = 0x48;
constexpr uint32_t kStuckOn = 0x02, kSandworm = 0x08, kSwallowed = 0x10;
template <class Peek>
bool held_by(const Peek& peek) {
    const uint32_t link = peek(kPlayerLink);
    return link >= 0x02000000u && link < 0x02400000u && (peek(link + kHeldFlags) & (kStuckOn | kSandworm | kSwallowed)) != 0;
}

// While the buttons are mashed (a press in the last kHold frames) the stylus stays down and sweeps left and right: one
// long touch, as a hand rubs.
class Rub {
public:
    ntr::TouchPoint step(bool prompt, bool pressed) {
        if (!prompt) {
            left_ = 0, x_ = kX0, dir_ = 1;
            return {};
        }
        if (pressed) left_ = kHold;
        if (left_ <= 0) return {};
        left_--;
        x_ += dir_ * kStep;
        if (x_ >= kX1) x_ = kX1, dir_ = -1;
        if (x_ <= kX0) x_ = kX0, dir_ = 1;
        return {true, x_, kY + (x_ - (kX0 + kX1) / 2) / kSlant};
    }

private:
    int left_ = 0;  // frames the stylus stays down
    int x_ = kX0, dir_ = 1;
};

}  // namespace ph::rub
