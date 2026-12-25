// Temple of the Ocean King floor checkpoints: the lobby's stairs down can lead to any floor Link has reached before.
//
// The game finds the exit Link takes in MapBase::FindExit (overlay 0 0x0208033C, hooked: ph_find_exit). Every exit
// into the temple (course 37, dngn_main) is recorded: its map (the floor) and entrance, kept in a file beside the
// settings. In the hall (course 38, dngn_main_f) a picker on the game screen chooses the floor (L and R), and 1F's stairs
// down (course 37, map 0) then lead there instead of B1: Link still passes through 1F, where the sand timer starts.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace ph::temple {

// Where the floors reached are kept (the data folder; the dev sandbox's own folder while it is on); loads them.
// all_floors (the dev sandbox): every floor is offered, as if each had been reached.
void set_dir(const std::filesystem::path& dir, bool all_floors = false);

// Once a frame (game thread): reads where Link is (peek32 reads the game's memory) and takes the DS buttons held
// (L and R choose the floor while the picker is shown). Returns the buttons the game must not see this frame.
uint32_t frame(const std::function<uint32_t(uint32_t)>& peek32, uint32_t held);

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

// The picker's text while Link is in the lobby, empty otherwise ("1F stairs lead to B4").
std::string picker_text();

// The picker's choices from the maps reached (map -> entrance): B1 (-1, the game's own), then every one past it, in
// order. Not the crest room once Link has been in the halfway room: the same place before, with no way down.
inline std::vector<int> picker_choices(const std::map<int, int>& reached) {
    std::vector<int> choices{-1};
    for (const auto& [map, entrance] : reached)
        if (map >= 2 && map <= kLastMap && !(map == kCrestRoom && reached.count(kHalfwayRoom))) choices.push_back(map);
    return choices;
}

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
