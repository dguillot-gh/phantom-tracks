// Link goes through a door (both games): from the game's asking for the next place until he is the player's again there.
// The controller's pointer stays away meanwhile. He is held then with no scene the pointer's rules know, and a stick kept
// pushed through the door - the walk in, or the camera - would bring it up over the black screen.
// Plain logic, no SDL (engine/tests/test_scene_change.cpp).
#pragma once

namespace ntr {

class SceneChange {
public:
    static constexpr int kFree = 60;   // frames: asked for, and Link still walks about: it came to nothing
    static constexpr int kLong = 900;  // the longest it lasts, whatever comes

    // One frame. `asked`: the game asked for another place since the last one; `link_free`: Link is the player's;
    // `page`: something of the game's own is up to be played (a screen with a back arrow, the ship, the train).
    bool step(bool asked, bool link_free, bool page) {
        if (asked) {
            if (!on_) held_ = false;
            on_ = true, frames_ = 0;
        }
        if (!on_) return false;
        if (!link_free) held_ = true;
        if (page || (link_free && held_ && !asked) || (!held_ && frames_ >= kFree) || frames_ >= kLong) on_ = false;
        frames_++;
        return on_;
    }
    void reset() { *this = SceneChange(); }

private:
    bool on_ = false, held_ = false;  // held_: he has been held since it was asked for
    int frames_ = 0;
};

}  // namespace ntr
