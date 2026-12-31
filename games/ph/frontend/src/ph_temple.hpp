// Temple of the Ocean King floor checkpoints: the lobby's stairs down can lead to any floor Link has reached before.
//
// The game finds the exit Link takes in MapBase::FindExit (overlay 0 0x0208033C, hooked: ph_find_exit). Every exit
// into the temple (course 37, dngn_main) is recorded: its map (the floor) and entrance, kept in a file beside the
// settings. In the hall (course 38, dngn_main_f) the Adventure menu's Fast Travel tab lists the floors reached
// (travel_view), and 1F's stairs down (course 37, map 0) then lead to the one chosen instead of B1: Link still passes
// through 1F, where the sand timer starts. A line on the game screen says which it is (picker_text), and a press on its
// halves steps through them. L and R stay the items'.
// The floor chosen starts with the time Link had when he last walked down to it (ph_temple_time.hpp), kept beside the
// floors in a file of its own (temple_times.txt: map, seconds used), which older versions do not read.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "fast_travel.hpp"
#include "ph_temple_time.hpp"

namespace ph::temple {

// Where the floors reached are kept (the data folder; the dev sandbox's own folder while it is on); loads them.
// all_floors (the dev sandbox): every floor is offered, as if each had been reached.
void set_dir(const std::filesystem::path& dir, bool all_floors = false);

// Once a frame (game thread): reads where Link is (peek32 reads the game's memory), keeps the time he reached a floor
// with, and gives a chosen floor its own (poke32). `step`, in the hall: 1 chooses the next floor down, -1 the one before.
void frame(const std::function<uint32_t(uint32_t)>& peek32, const std::function<void(uint32_t, uint32_t)>& poke32, int step);
void state_loaded();  // a save state was loaded, or the game started again: this visit's time is not kept

// The temple's maps that matter below: B6's red door leads to kCrestRoom until its crest is done, then to kHalfwayRoom
// (the yellow light) instead.
constexpr int kLastMap = 18, kCrestRoom = 8, kHalfwayRoom = 9;

// A map of the temple by the name the game's own map gives it, for the picker. Five of the 19 have none there (rooms
// between two floors, and the last stairs).
inline const char* floor_name(int map) {
    static constexpr const char* kNames[] = {
        "1F", "B1", "B2", "B3", "the room below B3", "B4", "B5", "B6", "the room below B6", "the halfway room",
        "B7", "B8", "B9", "the room below B9", "B10", "B11", "B12", "B13", "Bellum's stairs"};
    return map >= 0 && map < int(std::size(kNames)) ? kNames[map] : "?";
}

// The room's row on the tab once Link has the sea chart its chest holds (the ROM's map files), or null. `items`: the
// ItemManager's second word of item flags (ph_adventure.hpp, kImFlags + 4).
// (Short: "Chosen" must fit beside it in a column.)
inline const char* chart_label(int map, uint32_t items) {
    if (map == 4 && (items >> 2 & 1)) return "Below B3: Northwestern chart";
    if (map == 13 && (items >> 3 & 1)) return "Below B9: Southeastern chart";
    if (map == 17 && (items >> 4 & 1)) return "B13: Northeastern chart";
    return nullptr;
}

// The picker's text while Link is in the lobby, empty otherwise ("1F stairs lead to B4, 9:40").
std::string picker_text();

// The picker's choices from the maps reached (map -> entrance): B1 (-1, the game's own), then every one past it, in
// order. Not the crest room once Link has been in the halfway room: the same place before, with no way down.
inline std::vector<int> picker_choices(const std::map<int, int>& reached) {
    std::vector<int> choices{-1};
    for (const auto& [map, entrance] : reached)
        if (map >= 2 && map <= kLastMap && !(map == kCrestRoom && reached.count(kHalfwayRoom))) choices.push_back(map);
    return choices;
}

// The floors as the Fast Travel tab's rows (fast_travel.hpp), in one box: B1 is place 1.
// `times`: the seconds each starts with, by map (none: not shown).
inline ntr::travel::View floor_view(const std::vector<int>& choices, int selected, uint32_t items = 0,
                                    const std::map<int, int>& times = {}) {
    ntr::travel::View v;
    for (const int c : choices) {
        const int map = c < 1 ? 1 : c;
        v.places.push_back({map, floor_name(map), "Temple of the Ocean King", true, chart_label(map, items)});
        if (const auto t = times.find(map); t != times.end()) v.places.back().note = clock_text(t->second);
    }
    v.can = true;
    v.marked = selected < 2 ? 1 : selected, v.mark = "Chosen";
    v.go = "1F stairs lead to ", v.verb = "Choose";
    return v;
}
// In the hall, with a floor past B1 reached: the tab shows them, and choose() takes a place's id.
bool choosing();
bool in_temple();  // in the hall or on a floor: the Fast Travel tab shows the floors, chosen in the hall only
ntr::travel::View travel_view(uint32_t items);  // (items: chart_label)
void choose(int map);

// The choice after (dir 1) or before (dir -1) the one selected, around at the ends.
inline int next_floor(const std::vector<int>& choices, int selected, int dir) {
    if (choices.empty()) return selected;
    const int n = int(choices.size());
    int at = 0;
    for (int i = 0; i < n; i++)
        if (choices[size_t(i)] == selected) at = i;
    return choices[size_t((at + dir + n) % n)];
}

}  // namespace ph::temple
