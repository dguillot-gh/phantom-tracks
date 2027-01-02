// Phantom Hourglass's own code that the recompiled game calls: the hooks of frontend/config/<code>/hooks.txt.
#pragma once

#include <string>

namespace ph {

// Picks the addresses for the release with this game code ("AZEE": USA, "AZEP": Europe). False for any other.
bool select_release(const std::string& game_code);

// A hook of hooks.txt by name, for the game module; null if there is none of that name.
void* find_hook(const char* name);

// Widescreen (a test): the 3D drawn `extra` DS pixels wider on each side (0: 4:3). Set with the runtime's
// VideoSettings::wide_extra (the GPU and Compute renderers).
void set_wide_extra(int extra);

// Hero Mode (ph_hero_mode.hpp): double damage to Link and suppress recovery-heart world drops.
void set_hero_mode(bool on);

// Once a frame (the frontend): whether the player shouts. A shout's start is given Link's cry (ShoutCry), played from the
// camera's hook, in the game's own time.
void shout_frame(bool shout);

// The DS clock setting (ph_clock.hpp). `on`: days were ever chosen, so letters dated ahead are brought back to today.
void clock_moved(bool on);
// The date was changed while the game runs: the game's own start of a day, from the camera's hook, in the game's time.
void clock_new_day();

// When Link cries out: as a shout begins, at most once in kApart frames, and only if the game takes it within kWait (a
// press in a menu or a pause is dropped, not heard later). Pure (tests/test_assist.cpp).
struct ShoutCry {
    static constexpr int kWait = 4, kApart = 30;
    int wait = 0, apart = 0;
    bool last = false;
    void step(bool shout) {
        if (wait > 0) wait--;
        if (apart > 0) apart--;
        if (shout && !last && !apart) wait = kWait, apart = kApart;
        last = shout;
    }
    bool take() { return wait > 0 ? (wait = 0, true) : false; }
};

}  // namespace ph
