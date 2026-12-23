// The achievements list the menus show (the PC menu's Trophies page, the Android app's page): plain data, filled by
// the game's own achievements code. A game without achievements leaves it empty, and the page says "Coming soon".
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ntr {

struct AchievementView {
    int number = 0;
    std::string id;
    std::string title;
    std::string description;
    int points = 0;
    const char* category = "";    // the game's name for its group ("Story", "Bosses", ...)
    bool unlocked = false;
    int64_t unlocked_at = 0;      // unix epoch seconds (0 if locked)
    int progress_cur = 0;
    int progress_max = 0;
};

struct AchievementsSnapshot {
    std::vector<AchievementView> items;
    int unlocked_count = 0;
    int total_count = 0;          // 0: the game has none (yet)
    int unlocked_points = 0;
    int total_points = 0;
};

// How the player's RetroAchievements account stands (retro_achievements.hpp), for the menus.
struct RetroView {
    enum State {
        NotHere,     // this system has no RetroAchievements
        SignedOut,
        SigningIn,   // asking the site (signing in, or reading the game's set)
        Ready,       // the set is loaded and counting
        UnknownRom,  // signed in, but the site has no set for this ROM (a patched one)
        Offline,     // the site can't be reached and nothing is kept from before: tried again by itself
        Refused,     // the site did not take the name and password (or the token is no longer good)
    };
    int state = NotHere;
    std::string user;
    int waiting = 0;  // achievements earned that the site has not confirmed yet
    bool here() const { return state != NotHere; }
    bool signed_in() const { return state == SigningIn || state == Ready || state == UnknownRom || state == Offline; }
};

}  // namespace ntr
