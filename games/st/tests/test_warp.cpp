// Spirit Tracks's developer warp (frontend/src/st_warp.cpp): the scene lookup over the whole scene table, the
// EntranceInfo rewrite, and that nothing changes unless a warp is armed and Link is in a scene; the Go now queue.
#include <cstdint>
#include <cstdio>
#include <string>

#include "st_hooks.hpp"
#include "st_scenes.hpp"
#include "st_warp.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace w = st::warp;

namespace {

// A guest memory with the current EntranceInfo at 0x02100000 (scene, room), or no scene state at all.
uint32_t g_state_ptr = 0, g_scene = 0, g_room = 0;
uint32_t peek(uint32_t a) {
    if (a == st::kSceneState) return g_state_ptr;
    if (a == 0x02100000u) return g_scene;
    if (a == 0x02100008u) return g_room << 16;
    return 0;
}
void in_scene(int scene, int room) {
    g_state_ptr = 0x02100000u, g_scene = uint32_t(scene), g_room = uint32_t(room);
    w::frame(peek);
}
void in_no_scene() {
    g_state_ptr = 0;
    w::frame(peek);
}

}  // namespace

int main() {
    // The scene lookup: every scene by number and by name, nothing outside the table.
    CHECK(w::kCourseCount == st::kSceneCount);
    for (int i = 0; i < w::kCourseCount; i++) {
        CHECK(w::course_name(i) != nullptr);
        CHECK(w::parse_course(std::to_string(i)) == i);
        // (names are unique in the table: a name finds its own scene)
        CHECK(w::parse_course(w::course_name(i)) == i);
    }
    CHECK(w::course_name(-1) == nullptr && w::course_name(w::kCourseCount) == nullptr);
    CHECK(w::parse_course("") == -1 && w::parse_course("-1") == -1 && w::parse_course("121") == -1);
    CHECK(w::parse_course("no_such_scene") == -1 && w::parse_course("41x") == -1);
    CHECK(w::parse_course("f_htown") == 41);

    // Where Link is.
    in_no_scene();
    CHECK(w::current_course() == -1 && w::where_text() == "scene: none");
    in_scene(41, 2);
    CHECK(w::current_course() == 41 && w::current_map() == 2);
    CHECK(w::where_text() == "scene 41 f_htown  room 2");

    // Unarmed: a scene change is left alone.
    CHECK(!w::armed() && w::armed_text().empty());
    w::Entrance e{40, 1, 3, 1, 5};
    CHECK(!w::rewrite(e, false) && !w::rewrite(e, true));
    CHECK(e.scene == 40 && e.room == 1 && e.spawn == 3 && e.cutscene == 1 && e.cutscene_index == 5);

    // Arming a scene that does not exist does nothing.
    w::arm(-1, 0, 0);
    w::arm(w::kCourseCount, 0, 0);
    CHECK(!w::armed());

    // Armed: the request is rewritten and leaves the warp armed; the load is rewritten too and spends it.
    w::arm(47, 4, 2);
    CHECK(w::armed() && !w::armed_text().empty());
    CHECK(w::rewrite(e, false));
    CHECK(e.scene == 47 && e.room == 4 && e.spawn == 2 && e.cutscene == 0 && e.cutscene_index == 0xFF);
    CHECK(w::armed());
    w::Entrance load{40, 1, 3, 1, 5};
    CHECK(w::rewrite(load, true));
    CHECK(load.scene == 47 && load.room == 4 && load.spawn == 2 && load.cutscene == 0 && load.cutscene_index == 0xFF);
    CHECK(!w::armed());
    w::Entrance after{40, 1, 3, 0, 0xFF};
    CHECK(!w::rewrite(after, true) && after.scene == 40);

    // A load with no request before it (the first of a game mode) is taken as well.
    w::arm(19, 0, 0);
    w::Entrance direct{41, 0, 0, 0, 0xFF};
    CHECK(w::rewrite(direct, true) && direct.scene == 19 && !w::armed());

    // Armed, but not in a scene (the title, the file select) or not a change to a real scene: left alone, still armed.
    w::arm(47, 300, -5);  // (room and spawn are kept to a byte)
    in_no_scene();
    w::Entrance title{40, 0, 0, 0, 0xFF};
    CHECK(!w::rewrite(title, true) && title.scene == 40 && w::armed());
    in_scene(41, 0);
    w::Entrance odd{-1, 0, 0, 0, 0xFF};
    CHECK(!w::rewrite(odd, false) && odd.scene == -1);
    odd.scene = w::kCourseCount;
    CHECK(!w::rewrite(odd, false) && w::armed());
    w::Entrance ok{40, 0, 0, 0, 0xFF};
    CHECK(w::rewrite(ok, true) && ok.scene == 47 && ok.room == 255 && ok.spawn == 0);

    // Cancelled: nothing.
    w::arm(47, 0, 0);
    w::disarm();
    w::Entrance c{40, 1, 3, 0, 0xFF};
    CHECK(!w::armed() && !w::rewrite(c, true) && c.scene == 40);

    // Go now: queued once, taken once (no cutscene), disarming an armed warp; dropped out of a scene.
    CHECK(!w::go_pending());
    w::Entrance g{1, 2, 3, 1, 5};
    CHECK(!w::take_go(g) && g.scene == 1);
    w::go(-1, 0, 0);
    CHECK(!w::go_pending());
    w::arm(19, 0, 0);
    w::go(47, 3, 300);
    CHECK(w::go_pending() && !w::armed());
    CHECK(w::take_go(g) && g.scene == 47 && g.room == 3 && g.spawn == 255 && g.cutscene == 0 && g.cutscene_index == 0xFF);
    CHECK(!w::go_pending() && !w::take_go(g));
    w::go(41, 0, 0);
    in_no_scene();
    CHECK(!w::take_go(g) && !w::go_pending());
    in_scene(41, 0);
    CHECK(w::kGoTransition == 7);

    // A mini-game's touch: near Link as it is; on the upper screen, the same way from him at the touch screen's top.
    float x = 60, y = 50;
    w::joined_touch(x, y, 128, 93);
    CHECK(x == 60 && y == 50);
    x = 60, y = -50;
    w::joined_touch(x, y, 128, 93);
    CHECK(y == 8 && x > 87 && x < 88);

    // The mini-games' scenes, where the quick wheel and the Adventure menu stay closed.
    for (const char* name : {"t_minigame", "f_forest3", "f_ajito2"}) CHECK(w::minigame(w::parse_course(name)));
    for (const char* name : {"t_area0", "f_htown", "f_ajito", "f_rabbit"}) CHECK(!w::minigame(w::parse_course(name)));
    CHECK(!w::minigame(-1));

    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::printf("st warp: ok\n");
    return 0;
}
