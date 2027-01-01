// The PC launcher's settings for an installed Korean Phantom Hourglass (AZEK): the rows the game ignores on it are
// off, as in the in-game menu (menu_model.cpp). Only what is shown changes: saved values are written on a change alone.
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

// `ph_scope`: the page shows Phantom Hourglass's own settings. Otherwise it shows All games, whose shared rows are
// Spirit Tracks' too: those keep working and only say so.
template <class Options>
void apply_korean_ph_limits(Options& options, bool ph_scope) {
    for (auto& o : options) {
        const std::string key = o.key;
        // every choice but the first (Off / Normal / the game's own bubble) is refused
        const auto off = [&o](const char* why) {
            o.chosen = 0;
            o.enabled.assign(o.choices.size(), false);
            if (!o.enabled.empty()) o.enabled[0] = true;
            o.sublabel = why;
        };
        if (key == "sail_speed") {
            off("Not on the Korean ROM (PH): normal speed");
        } else if (key == "auto_hourglass" || key == "goron_direct") {
            off("Not on the Korean ROM (PH)");
        } else if (key == "auto_puzzles") {
            o.sublabel = "Korean ROM: the first sea chart only (PH)";
        } else if (key == "rumble") {
            o.sublabel = "Korean ROM: the ship's cannon only (PH)";
        } else if (key == "adventure_menu" || key == "free_cam" || key == "action_prompt" || key == "prompt_style" ||
                   key == "button_text") {
            if (ph_scope)
                off("Not on the Korean ROM");
            else
                o.sublabel = "Spirit Tracks only: not on the Korean Phantom Hourglass";
        } else if (key == "language") {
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
}

}  // namespace ntr::launcher
