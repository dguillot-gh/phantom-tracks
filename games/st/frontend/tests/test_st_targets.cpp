#include "st_targets.hpp"

#include <cassert>
#include <cstdio>

int main() {
    // Release support table
    assert(st::st_targets_release_supported("bkie"));
    assert(st::st_targets_release_supported("bkip"));
    assert(st::st_targets_release_supported("bkip1"));
    assert(!st::st_targets_release_supported("unknown_rev"));

    st::StWorldEntity ents[4]{};
    // 0: living enemy in whip range
    ents[0] = {200, 0x20, false, true, false, false, false, 1.5f, 0.0f, 3.0f, 135.0f, 75.0f, true, 12.0f};
    // 1: completed/done enemy
    ents[1] = {201, 0x20, false, true, false, false, true, 1.0f, 0.0f, 2.0f, 128.0f, 80.0f, true, 12.0f};
    // 2: boss without weak-point offset
    ents[2] = {202, 0x88, false, true, true, false, false, 0.0f, 0.0f, 4.0f, 128.0f, 60.0f, true, 24.0f};
    // 3: unknown object
    ents[3] = {203, 0xBEEF, true, false, false, false, false, 0.0f, 0.0f, 2.0f, 128.0f, 80.0f, true, 10.0f};

    ntr::TargetList out;
    st::st_build_target_list(ntr::TargetItemKind::Whip, 0.0f, 0.0f, ents, 4, out);
    assert(out.count == 1);
    assert(out.items[0].id == 200);

    // Sand Wand produces zero targets.
    st::st_build_target_list(ntr::TargetItemKind::Sand, 0.0f, 0.0f, ents, 4, out);
    assert(out.count == 0);

    // Bomb respects throw reach (7.5f).
    ents[0].world_z = 11.0f;
    st::st_build_target_list(ntr::TargetItemKind::Bomb, 0.0f, 0.0f, ents, 4, out);
    assert(out.count == 0);

    // A bomb goes where the pen is: not on a wide picture's sides, off the touch screen; an arrow only needs the way there.
    ents[0].world_z = 2.0f, ents[0].screen_x = 270.0f, ents[0].level_x = 268.0f, ents[0].level_y = 80.0f;
    st::st_build_target_list(ntr::TargetItemKind::Bomb, 0.0f, 0.0f, ents, 1, out);
    assert(out.count == 0);
    st::st_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, ents, 1, out);
    assert(out.count == 1 && out.items[0].has_aim && out.items[0].aim_x == 268.0f);

    // A crystal switch, for what was seen to work it; a torch for the boomerang only, which takes its fire along.
    st::StWorldEntity crystal{204, 0x53574854, true, false, false, false, false, 0.0f, 0.0f, 3.0f, 128.0f, 80.0f, true, 10.0f, 128.0f, 80.0f};
    for (const auto item : {ntr::TargetItemKind::Bow, ntr::TargetItemKind::Boomerang, ntr::TargetItemKind::Whip}) {
        st::st_build_target_list(item, 0.0f, 0.0f, &crystal, 1, out);
        assert(out.count == 1 && out.items[0].kind == ntr::TargetKind::Switch);
    }
    st::st_build_target_list(ntr::TargetItemKind::Whirlwind, 0.0f, 0.0f, &crystal, 1, out);
    assert(out.count == 0);
    crystal.type_id = st::kStTorch;
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, &crystal, 1, out);
    assert(out.count == 1);
    st::st_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, &crystal, 1, out);
    assert(out.count == 0);

    // In a boss's room only the boss's known parts: a torch and Fraaz for the boomerang, not the enemies or the pots about.
    st::StWorldEntity room[4]{};
    const uint32_t types[4] = {0x534B4449u, 0x49434253u, 0x10u, 0x54535542u};
    for (int i = 0; i < 4; i++) {
        room[i].stable_id = uint64_t(200 + i), room[i].type_id = types[i], room[i].is_map_object = i == 0 || i == 3, room[i].is_enemy = i == 1 || i == 2;
        room[i].world_x = float(i), room[i].world_z = 3.0f, room[i].on_screen = true;
        room[i].screen_x = room[i].level_x = 100.0f + 20.0f * i, room[i].screen_y = room[i].level_y = 70.0f;
    }
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, room, 4, out, 0, true);
    assert(out.count == 2 && out.items[0].id == 200 && out.items[1].id == 201);
    st::st_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, room, 4, out, 0, true);
    assert(out.count == 0);
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, room, 4, out);
    assert(out.count == 4);

    // Stagnox for the whirlwind alone.
    room[1].type_id = 0x46524253u;
    st::st_build_target_list(ntr::TargetItemKind::Whirlwind, 0.0f, 0.0f, room, 4, out, 0, true);
    assert(out.count == 1 && out.items[0].id == 201);
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, room, 4, out, 0, true);
    assert(out.count == 1 && out.items[0].id == 200);

    // One that runs out of the touch screen is thrown at by its edge while it is still there itself, and let go after that.
    room[0] = room[1], room[0].type_id = 0x49434253u;
    room[0].screen_x = 243.0f, room[0].level_x = 262.0f;
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, room, 1, out, 0, true);
    assert(out.count == 1 && out.items[0].aim_x == 253.0f);
    room[0].screen_x = 290.0f, room[0].level_x = 300.0f;
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, room, 1, out, 0, true);
    assert(out.count == 0);

    // An orb a little off the picture: for the boomerang only, whose path takes the picture along. Farther off it is only in
    // the way, and so is one that is lit.
    st::StWorldEntity orb{205, 0x53574854, true, false, false, false, false, 0.0f, 0.0f, -5.0f, 128.0f, 12.0f, false, 10.0f, 128.0f, -20.0f, true};
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, &orb, 1, out);
    assert(out.count == 1 && out.items[0].at_edge && out.items[0].aim_y == -20.0f && out.in_way_count == 1);
    st::st_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, &orb, 1, out);
    assert(out.count == 0);
    orb.done = true;
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, &orb, 1, out);
    assert(out.count == 0 && out.in_way_count == 1);
    orb.done = false, orb.at_edge = false;
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, &orb, 1, out);
    assert(out.count == 0 && out.in_way_count == 1);
    // In a wide picture's side, off the touch screen: the same.
    orb.on_screen = true, orb.screen_x = 272.0f, orb.level_x = 270.0f, orb.level_y = 80.0f;
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, &orb, 1, out);
    assert(out.count == 1 && out.items[0].at_edge);
    orb.type_id = 0x54535542u;  // (not a pot or the like: there are too many, and walls before them)
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, &orb, 1, out);
    assert(out.count == 0);
    orb.on_screen = false, orb.at_edge = true;
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, &orb, 1, out);
    assert(out.count == 0);

    // A torch is not passed by, nor marked off the picture: only the orbs are.
    orb.type_id = st::kStTorch;
    st::st_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, &orb, 1, out);
    assert(out.count == 0 && out.in_way_count == 0);

    std::puts("test_st_targets: ALL PASSED");
    return 0;
}
