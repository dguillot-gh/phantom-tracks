// Autosave (Game, every 5 minutes by default): a state by itself every so many minutes of play, at a moment worth coming back to. Only
// what is played counts -- not a pause, a menu, a cutscene, nor the game left alone, which would fill the few autosaves
// there are with the same moment. (Ported from Vizpok/phantom-hourglass-recomp pc-improvements.)
// They have files of their own (autosave-1..3), never a slot of the player's nor the resume state.
#pragma once

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <string>
#include <system_error>

namespace ntr {

constexpr int kAutosaves = 3;          // how many are kept: a new one takes the place of the oldest
constexpr int kAutosaveSlot = 90;      // their slot numbers to save and load by (90-92): not the player's 1-12
constexpr int kAutosaveMinutes[] = {0, 5, 10, 15, 30};  // the setting's choices (0: off)

constexpr bool is_autosave(int slot) { return slot >= kAutosaveSlot && slot < kAutosaveSlot + kAutosaves; }

inline std::string autosave_file(int slot, const char* ext) {
    return "autosave-" + std::to_string(slot - kAutosaveSlot + 1) + "." + ext;
}

// The choice (its place in kAutosaveMinutes) for a number of minutes, as a settings file has it.
inline int autosave_choice(int minutes) {
    int c = 0;
    for (int i = 0; i < int(std::size(kAutosaveMinutes)); i++)
        if (minutes >= kAutosaveMinutes[i]) c = i;
    return c;
}

// The one to write next: one not there yet, else the oldest by its file.
inline int next_autosave(const std::filesystem::path& dir) {
    int next = kAutosaveSlot;
    std::filesystem::file_time_type oldest{};
    for (int i = 0; i < kAutosaves; i++) {
        std::error_code ec;
        const auto at = std::filesystem::last_write_time(dir / autosave_file(kAutosaveSlot + i, "state"), ec);
        if (ec) return kAutosaveSlot + i;
        if (i == 0 || at < oldest) next = kAutosaveSlot + i, oldest = at;
    }
    return next;
}

// Counts the seconds actually played and says when an autosave is due; the caller takes the state and reports back
// (restart / failed).
class AutoSave {
public:
    static constexpr double kAlone = 60;  // seconds without a button or a touch: nobody is playing
    static constexpr double kRetry = 30;  // after one that could not be taken

    // Once a frame of the game, `dt` seconds long: whether the player does something, whether the game is being played
    // (not held, not in a menu of ours), whether this is a good moment (its HUD shown), and how often one is wanted, in
    // seconds (0: never). True: save now.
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
