// Both screens in 3D: whether they are one tall picture or two. The game has a camera for each; where one screen goes on
// with the other's picture (the intro, the title) both look from the same place, one tilted over the other by the height of
// a screen; else (a boss and Link, a shop's keeper and its counter) each looks from its own.
// Ported from Vizpok/phantom-hourglass-recomp (b72356d).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace ntr {

// A camera as the game has it: the view's matrix, 4 rows of 3 (the last the translation), 20.12.
struct Camera {
    std::array<int32_t, 12> m{};
};

// The two go on with each other: one picture. (Each is the game's of another frame: one that moves is a little behind.)
// True when the eyes (from each matrix's translation) are within kNear and their right axes nearly parallel (cosine >= kAlike).
inline bool one_picture(const Camera& a, const Camera& b) {
    const auto at = [](const Camera& c, int row, int column) { return float(c.m[size_t(row * 3 + column)]) / 4096.0f; };
    float apart = 0, right = 0;
    for (int axis = 0; axis < 3; axis++) {
        float eye[2] = {0, 0};
        for (int i = 0; i < 3; i++) eye[0] -= at(a, 3, i) * at(a, axis, i), eye[1] -= at(b, 3, i) * at(b, axis, i);
        apart += (eye[0] - eye[1]) * (eye[0] - eye[1]);
        right += at(a, axis, 0) * at(b, axis, 0);
    }
    constexpr float kNear = 0.75f, kAlike = 0.97f;  // (the game's units: Link is about one)
    return std::sqrt(apart) <= kNear && right >= kAlike;
}

// Whether the two are two pictures, told a frame at a time while both screens are in 3D. Only where the engine has just gone
// from one to the other does it say so (as such a scene ends the cameras are already the next one's), and a few times alike.
class TwoPictures {
public:
    // kAgree: turns in a row on which two() says otherwise, to change the answer.
    static constexpr int kAgree = 6;
    // Once a frame: whether both screens are in 3D, and whether engine A is on top. True: two pictures.
    template <class Two>  // two(): as the cameras are now
    bool frame(bool dual_3d, bool engine_a_top, Two two) {
        const bool turned = engine_a_top != top_;
        top_ = engine_a_top;
        if (!dual_3d) return agree_ = 0, now_ = false;
        if (turned) {
            agree_ = two() != now_ ? agree_ + 1 : 0;
            if (agree_ >= kAgree) agree_ = 0, now_ = !now_;
        }
        return now_;
    }

private:
    bool top_ = false, now_ = false;
    int agree_ = 0;
};

}  // namespace ntr
