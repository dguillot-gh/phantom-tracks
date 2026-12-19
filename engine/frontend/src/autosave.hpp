// When the program saves a state by itself: every so many minutes of play, at a moment worth coming back to. Only what is
// played counts -- not a pause, a menu, a cutscene, nor the game left alone, which would fill the few autosaves there are
// with the same moment. (Ported from Vizpok/phantom-hourglass-recomp pc-improvements.)
#pragma once

namespace ntr {

// Counts the seconds actually played and says when an autosave is due; the caller takes the state and reports back
// (restart / failed).
class AutoSave {
public:
    static constexpr double kAlone = 60;  // seconds without a button or a touch: nobody is playing
    static constexpr double kRetry = 30;  // after one that could not be taken

    // Once a frame of the game, `dt` seconds long: whether the player does something, whether the game is being played
    // (in an adventure, not held, not in its pause), whether this is a good moment (its HUD shown), and how often one is
    // wanted, in seconds (0: never). True: save now.
    bool frame(double dt, bool input, bool playing, bool good, double every) {
        since_input_ = input ? 0 : since_input_ + dt;
        if (every <= 0) return played_ = 0, false;
        if (!playing) return false;
        if (since_input_ < kAlone) played_ += dt;
        if (played_ < every || !good || since_input_ >= kAlone) return false;
        played_ = 0;
        return true;
    }
    // A state was loaded, or the player saved one: from there again.
    void restart() { played_ = 0; }
    // It could not be taken after all: soon again.
    void failed(double every) { played_ = every > kRetry ? every - kRetry : 0; }

private:
    double played_ = 0, since_input_ = 0;
};

}  // namespace ntr
