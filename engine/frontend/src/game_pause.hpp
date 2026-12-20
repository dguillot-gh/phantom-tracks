// The game's own pause (Start) paired with the port's menu: opening the menu pauses the game too before holding
// emulation, and closing the menu unpauses it again (only when the game can pause and wasn't already paused).
#pragma once

namespace ntr {

class GamePause {
public:
    struct Step {
        bool start = false;  // Start is pressed this frame
        bool run = false;    // the game runs this frame though the menu is open
        bool block = false;  // the player's input is held back this frame
    };

    Step frame(bool menu, bool shown, bool may) {
        for (;;) {
            switch (state_) {
                case Idle:
                    if (loaded_ > 0) {
                        loaded_--;
                        if (shown && !menu) {
                            loaded_ = 0;
                            go(Closing);
                            continue;
                        }
                    }
                    if (!menu) return {};
                    ours_ = false;
                    go(shown || !may ? Held : Opening);
                    continue;
                case Opening:
                    if (shown) {
                        ours_ = true;
                        if (++settled_ > kSettle && frames_ >= kPress + kRelease) {
                            go(Held);
                            continue;
                        }
                    } else if (frames_ >= kPatience) {
                        go(Held);
                        continue;
                    }
                    return {frames_++ < kPress, true, true};
                case Held:
                    if (menu) return {};
                    if (ours_ && shown) {
                        go(Closing);
                        continue;
                    }
                    go(Idle);
                    return {};
                case Closing:
                    if (!shown && frames_ >= kPress) {
                        if (++settled_ > kSettle && frames_ >= kPress + kRelease) {
                            go(Idle);
                            continue;
                        }
                    } else if (frames_ >= kPatience) {
                        go(Idle);
                        continue;
                    }
                    return {frames_++ < kPress, true, true};
            }
        }
    }

    void loaded() {
        go(Idle);
        ours_ = false;
        loaded_ = kLoaded;
    }

    bool ours() const { return state_ == Opening || (state_ == Held && ours_); }
    // frame() has seen the menu open: until then the game runs on, so that the next frame() sees it (the phone's
    // menu opens from another thread, most often while the game thread waits for its next frame).
    bool seen() const { return state_ != Idle; }

private:
    enum State { Idle, Opening, Held, Closing };
    static constexpr int kPress = 3;
    static constexpr int kRelease = 4;
    static constexpr int kSettle = 2;
    static constexpr int kPatience = 40;
    static constexpr int kLoaded = 20;
    void go(State s) { state_ = s, frames_ = 0, settled_ = 0; }
    State state_ = Idle;
    bool ours_ = false;
    int frames_ = 0, settled_ = 0, loaded_ = 0;
};

}  // namespace ntr
