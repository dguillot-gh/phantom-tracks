// Developer warp for Spirit Tracks (st_warp.hpp).
#include "st_warp.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>

#include "st_hooks.hpp"
#include "st_scenes.hpp"

namespace {

static_assert(st::warp::kCourseCount == st::kSceneCount, "the warp list is the scene table");

std::atomic<int> g_scene{-1}, g_room{-1};
std::atomic<uint32_t> g_exits{0};
std::mutex g_mutex;
bool g_armed = false;
int g_dest_scene = 0, g_dest_room = 0, g_dest_spawn = 0;
bool g_go = false;
int g_go_scene = 0, g_go_room = 0, g_go_spawn = 0;

bool in_ram(uint32_t a) { return a - 0x02000000u < 0x00400000u; }  // (main RAM)

}  // namespace

namespace st::warp {

const char* course_name(int course) { return course >= 0 && course < kCourseCount ? st::scene_name(course) : nullptr; }
const char* course_label(int course) { return course_name(course); }

int parse_course(const std::string& text) {
    if (text.empty()) return -1;
    char* end = nullptr;
    const long n = std::strtol(text.c_str(), &end, 10);
    if (end && *end == 0) return n >= 0 && n < kCourseCount ? int(n) : -1;
    for (int i = 0; i < kCourseCount; i++)
        if (text == st::scene_name(i)) return i;
    return -1;
}

void frame(const std::function<uint32_t(uint32_t)>& peek32) {
    int scene = -1, room = -1;
    if (const uint32_t p = peek32(st::kSceneState); in_ram(p)) {
        const uint32_t idx = peek32(p);
        if (idx < uint32_t(kCourseCount)) {
            scene = int(idx);
            room = int((peek32(p + 0x08u) >> 16) & 0xFFu);  // (+0x0A)
        }
    }
    g_scene = scene;
    g_room = room;
}

int current_course() { return g_scene.load(); }
int current_map() { return g_room.load(); }
uint32_t exits_asked() { return g_exits.load(); }
void note_exit() { g_exits++; }

std::string where_text() {
    const int scene = g_scene.load();
    if (scene < 0) return "scene: none";
    char line[128];
    std::snprintf(line, sizeof line, "scene %d %s  room %d", scene, course_name(scene), g_room.load());
    return line;
}

void arm(int course, int map, int entrance) {
    if (!course_name(course)) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_armed = true;
    g_dest_scene = course;
    g_dest_room = std::clamp(map, 0, 255);
    g_dest_spawn = std::clamp(entrance, 0, 255);
    std::fprintf(stderr, "warp: armed scene %d %s room %d spawn %d (the next scene change)\n", course,
                 course_name(course), g_dest_room, g_dest_spawn);
}

void disarm() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_armed = false;
}

bool armed() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_armed;
}

std::string armed_text() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_armed) return {};
    char line[128];
    std::snprintf(line, sizeof line, "warp armed: %s room %d spawn %d (take any exit)", course_label(g_dest_scene),
                  g_dest_room, g_dest_spawn);
    return line;
}

void go(int course, int map, int entrance) {
    if (!course_name(course)) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_armed = false;
    g_go = true;
    g_go_scene = course;
    g_go_room = std::clamp(map, 0, 255);
    g_go_spawn = std::clamp(entrance, 0, 255);
    std::fprintf(stderr, "warp: go now to scene %d %s room %d spawn %d\n", course, course_name(course), g_go_room,
                 g_go_spawn);
}

bool go_pending() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_go;
}

bool take_go(Entrance& e) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_go) return false;
    g_go = false;
    if (g_scene.load() < 0) {  // (the title or the file select: no scene to leave)
        std::fprintf(stderr, "warp: go dropped: Link is in no scene\n");
        return false;
    }
    e = Entrance{};
    e.scene = g_go_scene;
    e.room = uint8_t(g_go_room);
    e.spawn = uint8_t(g_go_spawn);
    e.cutscene = 0;
    e.cutscene_index = 0xFF;
    return true;
}

bool rewrite(Entrance& e, bool load) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_armed) return false;
    // Only from a scene Link is in, and only a change to a real scene: the title and the file select load theirs
    // before there is a save to play.
    if (g_scene.load() < 0 || e.scene < 0 || e.scene >= kCourseCount) return false;
    std::fprintf(stderr, "warp: %s from scene %d -> scene %d room %d spawn %d (was scene %d room %d spawn %d)\n",
                 load ? "load" : "request", g_scene.load(), g_dest_scene, g_dest_room, g_dest_spawn, int(e.scene),
                 int(e.room), int(e.spawn));
    e.scene = g_dest_scene;
    e.room = uint8_t(g_dest_room);
    e.spawn = uint8_t(g_dest_spawn);
    e.cutscene = 0;
    e.cutscene_index = 0xFF;
    if (load) g_armed = false;
    return true;
}

}  // namespace st::warp
