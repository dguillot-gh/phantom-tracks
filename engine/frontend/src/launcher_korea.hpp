// The PC launcher's settings for an installed Korean Phantom Hourglass (AZEK): its game text is Korean only, so the
// Language row is the menus' language there. Every other row works as on the other releases. Only what is shown
// changes: saved values are written on a change alone.
#pragma once

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace ntr::launcher {

// The header's game code (offset 0x0C) is the Korean Phantom Hourglass's.
inline bool is_korean_ph_rom(const std::filesystem::path& rom) {
    std::ifstream f(rom, std::ios::binary);
    char code[4] = {};
    return f && f.seekg(0x0C) && f.read(code, 4) && std::memcmp(code, "AZEK", 4) == 0;
}

// `ph_scope`: the page shows Phantom Hourglass's own settings. Otherwise it shows All games, whose Language row is
// Spirit Tracks' too: that keeps working and only says so.
template <class Options>
void apply_korean_ph_limits(Options& options, bool ph_scope) {
    for (auto& o : options) {
        if (std::string(o.key) != "language") continue;
        if (!ph_scope) {
            o.sublabel = "Korean Phantom Hourglass: game text stays Korean";
            continue;
        }
        // Auto, English and Spanish: the in-game menu's language there
        o.label = "Menu language";
        o.enabled = {true, false, true, false, false, false, true};
        if (o.chosen != 0 && o.chosen != 6) o.chosen = 2;
        o.sublabel = "Korean ROM: game text is Korean only";
    }
}

}  // namespace ntr::launcher
