// Temple of the Ocean King floor checkpoints (ph_temple.hpp).
#include "ph_temple.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <system_error>
#include <vector>

#include "ntr/recomp.h"
#include "ph_warp.hpp"

namespace {

constexpr int32_t kTempleCourse = 37;  // dngn_main: the temple's floors (one map each)
constexpr int32_t kLobbyCourse = 38;   // dngn_main_f: the lobby
// The temple's maps: 1F (map 0) to Bellum's stairs, with rooms between the floors (floor_name). Each floor's stairs down arrive at the next floor's entrance 0 (the ROM's
// exit tables, Map/dngn_main/mapNN.bin: every floor's exit down leads to map NN+1 entrance 0).
constexpr int kStairsEntrance = 0;
using ph::kMapManager;

std::mutex g_mutex;
std::map<int, int> g_floors;  // map -> the entrance Link first arrived at (from the stairs above)
std::filesystem::path g_file;
int g_selected = -1;           // the map the lobby's stairs lead to; -1: the game's own (the first floor)
std::atomic<int> g_course{-1};  // the course Link is in (from the last frame)
ph::temple::FloorTimes g_times;  // the time each floor was reached with
std::filesystem::path g_times_file;
uint32_t g_owned = 0;            // the sand Link owns, frames (from the last frame)

void save_times_locked() {
    if (g_times_file.empty()) return;
    std::ofstream f(g_times_file, std::ios::trunc);
    for (const auto& [map, used] : g_times.used) f << map << " " << used << "\n";
}

// What each floor past B1 starts with, seconds (one without a time kept: all of it).
std::map<int, int> starts_locked() {
    std::map<int, int> t;
    if (g_owned)
        for (const auto& [map, entrance] : g_floors) {
            const auto it = g_times.used.find(map);
            if (map >= 2) t[map] = ph::temple::start_seconds(g_owned, it == g_times.used.end() ? 0 : it->second);
        }
    return t;
}

void save_locked() {
    if (g_file.empty()) return;
    std::ofstream f(g_file, std::ios::trunc);
    for (const auto& [map, entrance] : g_floors) f << map << " " << entrance << "\n";
}

// Link is in the hall, and has been past B1.
bool choosing_locked() { return g_course.load() == kLobbyCourse && !g_floors.empty() && g_floors.rbegin()->first >= 2; }

// The current course's index, or -1. The MapManager's first field is the Course (whose first field is its index).
int32_t course_index(uint32_t mm_field0, uint32_t deref) {
    // 0x027E0E60 holds the MapManager itself (its first field: the Course pointer) or a pointer to it.
    if (deref < 0x100u) return int32_t(deref);  // (it held the Course: deref is its index)
    return -1;
}

}  // namespace

// Overlay 0 0x0208033C: MapBase::FindExit(this, id, Exit* out). The game's own search (exits at this + 0x118, count at
// + 0x11C, 0x18 bytes each, id at + 0x14), plus the floor records and the lobby's redirect.
extern "C" int ph_find_exit(NtrCpu* c) {
    const uint32_t self = c->r[0], id = c->r[1], out = c->r[2];
    c->r[0] = 0;
    if (int32_t(id) < 1) return 1;
    const uint32_t begin = ntr_rd32(c, self + 0x118u), count = ntr_rd32(c, self + 0x11Cu);
    uint32_t found = 0;
    for (uint32_t i = 0; i < count && i < 256; i++) {
        const uint32_t e = begin + i * 0x18u;
        if (ntr_rd8(c, e + 0x14u) == (id & 0xFFu)) {
            found = e;
            break;
        }
    }
    if (!found) return 1;
    for (uint32_t k = 0; k < 0x18u; k += 4) ntr_wr32(c, out + k, ntr_rd32(c, found + k));
    c->r[0] = 1;
    ph::warp::note_exit();
    const int32_t from = g_course.load();
    const int from_map = ph::warp::current_map();
    if (ph::warp::take(c, out)) {  // (developer: an armed warp takes this exit)
        std::lock_guard<std::mutex> lock(g_mutex);
        g_times.exit(-1, 0, int(ntr_rd32(c, out + 0x00u)), ntr_rd8(c, out + 0x12u), false);
        return 1;
    }

    const int32_t dest = int32_t(ntr_rd32(c, out + 0x00u));
    const int map = ntr_rd8(c, out + 0x12u), entrance = ntr_rd8(c, out + 0x13u);
    // (The game asks again every few frames while Link walks through: logged once per change.)
    static uint32_t s_last = 0;
    const uint32_t key = (uint32_t(from & 0xFF) << 24) | (uint32_t(dest & 0xFF) << 16) | (uint32_t(map) << 8) | uint32_t(entrance);
    if (key != s_last) {
        s_last = key;
        std::fprintf(stderr, "temple: exit %u from course %d -> course %d map %d entrance %d\n", id, from, dest, map,
                     entrance);
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_times.exit(from, from_map, dest, map, false);
    if (dest != kTempleCourse) return 1;
    if (!g_floors.count(map)) {
        g_floors[map] = entrance;
        save_locked();
    }
    // The redirect is on 1F's stairs down (to B1, map 1, at the entrance Link first came down to), not the hall's: the
    // sand timer starts when Link enters 1F, and a floor reached without passing through 1F has none.
    const auto first_b1 = g_floors.find(1);
    if (from == kTempleCourse && map == 1 && first_b1 != g_floors.end() && entrance == first_b1->second &&
        g_selected > 1) {
        const auto it = g_floors.find(g_selected);
        if (it != g_floors.end()) {
            ntr_wr8(c, out + 0x12u, uint8_t(it->first));
            ntr_wr8(c, out + 0x13u, uint8_t(it->second));
            g_times.exit(from, from_map, dest, it->first, true);
            std::fprintf(stderr, "temple: 1F stairs -> map %d entrance %d\n", it->first, it->second);
        }
    }
    return 1;
}

namespace ph::temple {

void set_dir(const std::filesystem::path& dir, bool all_floors) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);  // (the dev sandbox's folder may not be there yet)
    g_file = dir / "temple_floors.txt";
    g_floors.clear();
    g_selected = -1;  // (another save's floors: the game's own stairs until one is chosen)
    std::ifstream f(g_file);
    int map = 0, entrance = 0;
    while (f >> map >> entrance)
        if (map >= 0 && map < 256 && entrance >= 0 && entrance < 256) g_floors[map] = entrance;
    g_times = {};
    g_times_file = dir / "temple_times.txt";
    std::ifstream t(g_times_file);
    int used = 0;
    while (t >> map >> used)
        if (map >= 2 && map <= kLastMap && used >= 0 && used < 6000) g_times.used[map] = used;
    if (all_floors)  // (the dev sandbox: any floor, from any story save; arriving by the stairs from the floor above)
        for (int map = 0; map <= ph::temple::kLastMap; map++) g_floors[map] = kStairsEntrance;
}

void state_loaded() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_times.forget();
}

void frame(const std::function<uint32_t(uint32_t)>& peek32, const std::function<void(uint32_t, uint32_t)>& poke32, int step) {
    const uint32_t field0 = peek32(kMapManager);
    int32_t course = -1;
    if (field0 >= 0x02000000u && field0 < 0x02400000u) {
        course = course_index(field0, peek32(field0));
        if (course < 0) {  // (a pointer to the MapManager: its first field is the Course)
            const uint32_t c2 = peek32(field0);
            if (c2 >= 0x02000000u && c2 < 0x02400000u) {
                const uint32_t idx = peek32(c2);
                if (idx < 0x100u) course = int32_t(idx);
            }
        }
    }
    g_course = course;
    std::lock_guard<std::mutex> lock(g_mutex);
    const int map = ph::warp::current_map();
    const Sand sand = course == kTempleCourse || course == kLobbyCourse ? read_sand(peek32) : Sand{};
    g_owned = sand.owned;
    std::optional<uint32_t> set;
    if (g_times.frame(course, map, sand, set)) {
        save_times_locked();
        std::fprintf(stderr, "temple: %s reached with %s used, %s left\n", floor_name(map),
                     clock_text(g_times.used[map]).c_str(), clock_text(int(sand.left / kSecond)).c_str());
    }
    if (set) {
        poke32(sand.at, *set);
        std::fprintf(stderr, "temple: %s starts with %s (it was %s)\n", floor_name(map),
                     clock_text(int(*set / kSecond)).c_str(), clock_text(int(sand.left / kSecond)).c_str());
    }
    if (course != kLobbyCourse || !step) return;
    if (choosing_locked()) g_selected = next_floor(picker_choices(g_floors), g_selected, step);
}

bool choosing() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return choosing_locked();
}

ntr::travel::View travel_view(uint32_t items) {
    std::lock_guard<std::mutex> lock(g_mutex);
    ntr::travel::View v = floor_view(picker_choices(g_floors), g_selected, items, starts_locked());
    v.can = choosing_locked();
    if (!v.can) v.why = v.places.size() > 1 ? "Chosen in the Entry Hall." : "No floor below B1 reached yet.";
    return v;
}

bool in_temple() { return g_course == kTempleCourse || g_course == kLobbyCourse; }

void choose(int map) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!choosing_locked()) return;
    const std::vector<int> choices = picker_choices(g_floors);
    const int want = map < 2 ? -1 : map;
    if (std::find(choices.begin(), choices.end(), want) == choices.end()) return;
    g_selected = want;
    std::fprintf(stderr, "temple: 1F stairs to lead to %s\n", floor_name(want < 2 ? 1 : want));
}

std::string picker_text() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!choosing_locked()) return {};
    const std::map<int, int> starts = starts_locked();
    const auto t = starts.find(g_selected);
    return std::string("1F stairs lead to ") + floor_name(g_selected < 2 ? 1 : g_selected) +
           (t == starts.end() ? "" : ", " + clock_text(t->second));
}

}  // namespace ph::temple
