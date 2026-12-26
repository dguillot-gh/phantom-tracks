// Developer warp for Spirit Tracks (--dev or --warp only; the same interface as ph_warp.hpp). An "armed"
// destination: the next scene change the game asks for (a door, stairs, a map's edge, boarding the train) goes there
// instead, so the game's own transition loads the place.
//
// Every scene change goes through UnkStruct_027e09a4::func_ov001_020b6924(const EntranceInfo* next, bool) (the
// request), which calls the loader func_ov001_020b6758 with the same EntranceInfo; the first load of a game mode calls
// the loader directly. Both are hooked (hooks.txt: st_warp_scene_request, st_warp_scene_load) and rewrite the
// EntranceInfo in r1 while a warp is armed. The method and the EntranceInfo layout are LinkFarore's
// (PH-PC-Recomp runtime/src/st_warp.c, GPL-2.0-or-later), the names zeldaret/st's
// (include/Unknown/UnkStruct_027e09a4.hpp; include/Course/Course.hpp for the scenes).
//
// EntranceInfo (0x14 bytes): +0x00 s32 scene, +0x0A u8 room (0xFF: the scene's default), +0x0B u8 spawn,
// +0x0C bool cutscene, +0x0E u8 cutscene index (0xFF: none).
//
// Go now (the Dev menu's "Go now", the phone's too): the reference's immediate "goto" (LinkFarore, st_goto in
// PH-PC-Recomp runtime/src/assist_st.c). The next adventure update (UnkStruct_027e09a4::func_ov017_020bb660, hooked
// `before`: st_warp_adv_update) calls the game's own warp handler (func_ov000_02071000), as a door does, with the
// scene's UnkStruct_WarpUnk1 (UnkStruct_027e09a4 +0x58, mpWarpUnk1), a built EntranceInfo and transition type 7; the
// game then changes scene at the end of the frame through its usual request and loader.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

struct NtrCpu;

namespace st::warp {

constexpr int kCourseCount = 0x79;  // (st::kSceneCount: every scene of include/Course/Course.hpp)

// A scene's internal name ("f_htown"); nullptr if out of range. The label is the same until the list is curated.
const char* course_name(int course);
const char* course_label(int course);
// A scene from a number or an internal name ("41", "f_htown"); -1 if neither.
int parse_course(const std::string& text);

// Once a frame (game thread): reads where Link is (the current EntranceInfo, st_hooks.hpp kSceneState).
void frame(const std::function<uint32_t(uint32_t)>& peek32);
int current_course();  // -1: none (title, file select)
int current_map();     // the room
// The mini-games drawn as one view over both screens: the Whip Race (f_forest3) and the Pirate Hideout.
constexpr bool joined_minigame(int course) { return course == 56 || course == 59; }
// The Tower of Spirits' scenes drawn as one view over both screens: the outer stairs (d_main_s), the top (d_main_a), the
// stairwell (d_main_w) and the boss room behind the outer stairs (b_deago). Its floors have their 3D on one screen.
constexpr bool joined_tower(int course) { return (course >= 21 && course <= 23) || course == 35; }
// A touch on its upper screen (y below 0): the point on the touch screen the same way from Link, so that a finger on a
// pirate aims at him as one near Link does.
inline void joined_touch(float& x, float& y, float link_x, float link_y) {
    constexpr float kTop = 8;
    if (y >= kTop || link_y <= kTop) return;
    x = link_x + (x - link_x) * (link_y - kTop) / (link_y - y), y = kTop;
}
// A mini-game's own scene: during its round the game has no Menu button up, and the quick wheel and the Adventure menu stay
// closed too.
// The Goron Target Range (t_minigame), the Whip Race (f_forest3) and the Pirate Hideout (f_ajito2).
constexpr bool minigame(int course) { return course == 14 || course == 56 || course == 59; }

// How often the game has asked for another scene or room (a door, a map's edge).
uint32_t exits_asked();
void note_exit();  // (the scene-change hooks)

// "scene 41 f_htown  room 0", or "scene: none".
std::string where_text();

// The destination for the next scene change: scene, room, spawn.
void arm(int course, int map, int entrance);
void disarm();
bool armed();
std::string armed_text();  // "warp armed: ... (take any exit)", empty if none

// Go there at once: queued for the next adventure update (st_warp_adv_update). Disarms an armed warp.
void go(int course, int map, int entrance);
// Whether a go is queued (for the overlay; the hook takes it).
bool go_pending();

// The fields of an EntranceInfo a warp changes.
struct Entrance {
    int32_t scene = 0;
    uint8_t room = 0, spawn = 0;
    uint8_t cutscene = 0, cutscene_index = 0xFF;
};
// The hooks' work, apart from guest memory: while a warp is armed and Link is in a scene, changes `e` to the
// destination (no cutscene) and returns true. `load`: the loader's hook, after which the warp is spent (the request
// before it, if there was one, was rewritten too and left it armed).
bool rewrite(Entrance& e, bool load);
// From the hooks: rewrites the EntranceInfo at guest address `entrance` (the request's or loader's r1).
bool take(NtrCpu* c, uint32_t entrance, bool load);

// The queued go, taken once (by the adventure update's hook): fills `e` (no cutscene) and returns true; false if none
// is queued or Link is in no scene (the queue is emptied either way).
bool take_go(Entrance& e);
// The transition type the reference passes the warp handler (the one func_ov000_02070bd0 builds a warp with).
constexpr uint32_t kGoTransition = 7;
// From the hook: starts the queued go, calling the game's warp handler at `handler` (st::Addresses::warp_handler).
bool go_now(NtrCpu* c, uint32_t handler);

}  // namespace st::warp
