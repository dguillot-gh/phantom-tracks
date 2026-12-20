// The touch screen has two to touch it: the player (the mouse, a finger) and the analog stick or the keys that move Link,
// which hold a stylus beside him (ph_stick.hpp). The game must see the one lifted before the other comes down: a stylus
// that jumps from Link to a button, down all the while, is one long touch to it, and the button is not pressed.
// (Ported from Vizpok/phantom-hourglass-recomp pc-improvements.)
#pragma once

#include <algorithm>
#include <cstdlib>

namespace ntr {

// A stylus on the touch screen this frame: down or not, and where.
struct Touch {
    bool down = false;
    int x = 0, y = 0;  // DS pixels
    bool operator==(const Touch& o) const { return down == o.down && x == o.x && y == o.y; }
};

// Merges the player's touch and the stick's stylus into the one Touch the game sees, with a lift (kGap frames) between
// the two. Frames are the game's.
class TouchTurns {
public:
    // Frames without a touch between one's and the other's (the game may look every second or third).
    static constexpr int kGap = 3;
    // A touch of the player's that waited for that lasts at least so long, though it was let go meanwhile.
    static constexpr int kTap = 3;

    // Whether a touch of the stick's would go through now, with the player touching or not.
    bool stick_free(bool player) const { return !player && owed_ == 0 && (last_ != Who::Player || up_ >= kGap); }

    // A touch of the player's that stays put so long, and the stick's comes down: it was the player's no more (a finger or a
    // button whose letting go was lost, or forgotten there). It is lifted, till it is let go or moves.
    static constexpr int kStale = 120;

    // A frame: what each would touch; what is touched. The player comes first, and begins where they pressed.
    Touch frame(const Touch& held, const Touch& stick) {
        const bool moved = held.down && (!put_.down || std::abs(held.x - put_.x) > 2 || std::abs(held.y - put_.y) > 2);
        if (!held.down || moved) put_ = held, still_ = 0, lifted_ = false;
        else still_ = std::min(still_ + 1, kStale);
        if (still_ >= kStale && stick.down && !stick_was_) lifted_ = true;
        stick_was_ = stick.down;
        const Touch player = lifted_ ? Touch{} : held;
        if (player.down) {
            if (owed_ == 0 && waits()) from_ = player;
            at_ = player;
        }
        if (player.down || owed_ > 0) {
            if (waits()) {
                up_++, owed_ = kTap;
                return {};
            }
            const bool begins = last_ != Who::Player && owed_ > 0;
            last_ = Who::Player, up_ = 0;
            if (owed_ > 0) owed_--;
            return begins ? from_ : at_;
        }
        if (stick.down && stick_free(false)) {
            last_ = Who::Stick, up_ = 0;
            return stick;
        }
        up_ = std::min(up_ + 1, kGap);
        return {};
    }
    // Nobody plays (a menu, a script's run): what was let go before its time is not touched any more.
    void drop() { owed_ = 0; }

private:
    enum class Who { Nobody, Player, Stick };
    bool waits() const { return last_ == Who::Stick && up_ < kGap; }
    Who last_ = Who::Nobody;  // the last to touch
    int up_ = kGap;           // frames since (kGap: or more)
    int owed_ = 0;            // frames the player's touch must last still
    Touch from_, at_;         // where the player pressed, and is (or was last)
    Touch put_;               // where the player's touch has stayed, for still_ frames; lifted_: taken for stale
    int still_ = 0;
    bool lifted_ = false, stick_was_ = false;
};

}  // namespace ntr
