#include "ph_targets.hpp"

#include <cassert>
#include <cstdio>

int main() {
    // Release support table
    assert(ph::ph_targets_release_supported("azee"));
    assert(ph::ph_targets_release_supported("azep"));
    assert(!ph::ph_targets_release_supported("unknown_rev"));

    // Build target list for PH Bow
    ph::PhWorldEntity ents[5]{};
    // 0: living enemy in range
    ents[0] = {100, 0x10, false, true, false, false, false, 2.0f, 0.0f, 4.0f, 140.0f, 70.0f, true, 12.0f};
    // 1: dead/done enemy (excluded)
    ents[1] = {101, 0x10, false, true, false, false, true, 1.0f, 0.0f, 2.0f, 120.0f, 80.0f, true, 12.0f};
    // 2: hidden enemy (excluded)
    ents[2] = {102, 0x10, false, true, false, true, false, 1.0f, 0.0f, 2.0f, 120.0f, 80.0f, true, 12.0f};
    // 3: boss/large enemy without weak-point offset (excluded -> free aim)
    ents[3] = {103, 0x99, false, true, true, false, false, 0.0f, 0.0f, 5.0f, 128.0f, 60.0f, true, 24.0f};
    // 4: unknown non-enemy object (excluded)
    ents[4] = {104, 0xABCD, true, false, false, false, false, 0.0f, 0.0f, 3.0f, 128.0f, 80.0f, true, 10.0f};

    ntr::TargetList out;
    ph::ph_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, 100, ents, 5, out);
    assert(out.count == 1);
    assert(out.items[0].id == 100);
    assert(out.items[0].is_lock_target);

    // Shovel and Bombchu produce zero targets.
    ph::ph_build_target_list(ntr::TargetItemKind::Shovel, 0.0f, 0.0f, 0, ents, 5, out);
    assert(out.count == 0);
    ph::ph_build_target_list(ntr::TargetItemKind::Bombchu, 0.0f, 0.0f, 0, ents, 5, out);
    assert(out.count == 0);

    // Bomb respects throw reach (7.5f): out-of-range enemy excluded.
    ents[0].world_z = 12.0f;
    ph::ph_build_target_list(ntr::TargetItemKind::Bomb, 0.0f, 0.0f, 0, ents, 5, out);
    assert(out.count == 0);

    // Bombs and the hammer go where the pen is: not on a wide picture's sides, off the touch screen; an arrow only needs the way.
    ents[0].world_z = 2.0f, ents[0].screen_x = 270.0f, ents[0].level_x = 268.0f, ents[0].level_y = 80.0f;
    ph::ph_build_target_list(ntr::TargetItemKind::Bomb, 0.0f, 0.0f, 0, ents, 1, out);
    assert(out.count == 0);
    ph::ph_build_target_list(ntr::TargetItemKind::Hammer, 0.0f, 0.0f, 0, ents, 1, out);
    assert(out.count == 0);
    ph::ph_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, 0, ents, 1, out);
    assert(out.count == 1 && out.items[0].has_aim && out.items[0].aim_x == 268.0f);

    // A pot is a target up to the item's own reach, and none of the hook's.
    ph::PhWorldEntity pot{104, 14, true, false, false, false, false, 0.0f, 0.0f, 3.0f, 128.0f, 80.0f, true, 10.0f, 128.0f, 80.0f};
    ph::ph_build_target_list(ntr::TargetItemKind::Hammer, 0.0f, 0.0f, 0, &pot, 1, out);
    assert(out.count == 1);
    ph::ph_build_target_list(ntr::TargetItemKind::GrappleHook, 0.0f, 0.0f, 0, &pot, 1, out);
    assert(out.count == 0);
    pot.world_z = 9.0f;
    ph::ph_build_target_list(ntr::TargetItemKind::Hammer, 0.0f, 0.0f, 0, &pot, 1, out);
    assert(out.count == 0);

    // A crystal switch, until it is lit; a torch for the boomerang only; the shooting range's ghosts for the bow, though the
    // game does not count them as enemies.
    ph::PhWorldEntity thing{105, 16, true, false, false, false, false, 0.0f, 0.0f, 3.0f, 128.0f, 80.0f, true, 10.0f, 128.0f, 80.0f};
    ph::ph_build_target_list(ntr::TargetItemKind::GrappleHook, 0.0f, 0.0f, 0, &thing, 1, out);
    assert(out.count == 1 && out.items[0].kind == ntr::TargetKind::Switch);
    thing.done = true;
    ph::ph_build_target_list(ntr::TargetItemKind::GrappleHook, 0.0f, 0.0f, 0, &thing, 1, out);
    assert(out.count == 0);
    thing.done = false, thing.type_id = 59;
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, &thing, 1, out);
    assert(out.count == 1);
    ph::ph_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, 0, &thing, 1, out);
    assert(out.count == 0);
    thing.type_id = 0x4D544748, thing.is_map_object = false, thing.world_z = -10.0f;
    ph::ph_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, 0, &thing, 1, out);
    assert(out.count == 1);

    // An eye on a wall, while it is open: the bow's only.
    thing.type_id = 62, thing.is_map_object = true;
    for (const ntr::TargetItemKind k : {ntr::TargetItemKind::Bow, ntr::TargetItemKind::Boomerang, ntr::TargetItemKind::GrappleHook}) {
        ph::ph_build_target_list(k, 0.0f, 0.0f, 0, &thing, 1, out);
        assert(out.count == (k == ntr::TargetItemKind::Bow ? 1 : 0));
    }
    thing.done = true;
    ph::ph_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, 0, &thing, 1, out);
    assert(out.count == 0);

    // In a boss's room only the boss's known parts: Blaaz's three for the boomerang, not the enemies or the pots about.
    ph::PhWorldEntity room[5]{};
    for (int i = 0; i < 3; i++)
        room[i] = {uint64_t(200 + i), 0x46425331u, false, false, false, false, false, float(i), 0.0f, 3.0f, 100.0f + 20.0f * i, 70.0f, true, 12.0f, 100.0f + 20.0f * i, 72.0f};
    room[3] = {203, 0x10, false, true, false, false, false, 1.0f, 0.0f, 2.0f, 120.0f, 80.0f, true, 12.0f, 120.0f, 80.0f};
    room[4] = {204, 14, true, false, false, false, false, 0.0f, 0.0f, 3.0f, 128.0f, 80.0f, true, 10.0f, 128.0f, 80.0f};
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, room, 5, out, true);
    assert(out.count == 3 && out.items[0].id == 200 && out.items[2].id == 202 && out.items[0].kind == ntr::TargetKind::Enemy);
    ph::ph_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, 0, room, 5, out, true);
    assert(out.count == 0);
    ph::ph_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, 0, room, 5, out);
    assert(out.count == 1 && out.items[0].id == 203);

    // Gleeok's posts are there for the hook's rope, and only for the hook.
    room[4] = {204, 25, true, false, false, false, false, 0.0f, 0.0f, 3.0f, 128.0f, 80.0f, true, 10.0f, 128.0f, 80.0f};
    ph::ph_build_target_list(ntr::TargetItemKind::GrappleHook, 0.0f, 0.0f, 0, room, 5, out, true);
    assert(out.count == 1 && out.items[0].id == 204 && out.items[0].can_link_pair);

    // One that runs out of the touch screen is thrown at by its edge while it is still there itself, and let go after that.
    room[0].screen_x = 243.0f, room[0].level_x = 262.0f;
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, room, 1, out, true);
    assert(out.count == 1 && out.items[0].aim_x == 253.0f);
    room[0].screen_x = 290.0f, room[0].level_x = 300.0f;
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, room, 1, out, true);
    assert(out.count == 0);

    // An orb a little off the picture: for the boomerang only, whose path takes the picture along. Farther off it is only in
    // the way, and so is one that is lit.
    ph::PhWorldEntity orb{205, 16, true, false, false, false, false, 0.0f, 0.0f, -5.0f, 128.0f, 12.0f, false, 10.0f, 128.0f, -20.0f, true};
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, &orb, 1, out);
    assert(out.count == 1 && out.items[0].at_edge && out.items[0].aim_y == -20.0f && out.in_way_count == 1);
    ph::ph_build_target_list(ntr::TargetItemKind::Bow, 0.0f, 0.0f, 0, &orb, 1, out);
    assert(out.count == 0);
    orb.done = true;
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, &orb, 1, out);
    assert(out.count == 0 && out.in_way_count == 1);
    orb.done = false, orb.at_edge = false;
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, &orb, 1, out);
    assert(out.count == 0 && out.in_way_count == 1);
    // In a wide picture's side, off the touch screen: the same.
    orb.on_screen = true, orb.screen_x = 272.0f, orb.level_x = 270.0f, orb.level_y = 80.0f;
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, &orb, 1, out);
    assert(out.count == 1 && out.items[0].at_edge);
    orb.type_id = 14;  // (not a pot or the like: there are too many, and walls before them)
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, &orb, 1, out);
    assert(out.count == 0);
    orb.on_screen = false, orb.at_edge = true;
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, &orb, 1, out);
    assert(out.count == 0);

    // A torch is not passed by, nor marked off the picture: only the orbs are.
    orb.type_id = 59;
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, &orb, 1, out);
    assert(out.count == 0 && out.in_way_count == 0);
    // Nor is a part of Blaaz.
    orb.type_id = 0x46425331u, orb.is_map_object = false, orb.on_screen = true, orb.at_edge = false, orb.screen_x = orb.level_x = 128.0f;
    ph::ph_build_target_list(ntr::TargetItemKind::Boomerang, 0.0f, 0.0f, 0, &orb, 1, out, true);
    assert(out.count == 1 && out.in_way_count == 0);

    std::puts("test_ph_targets: ALL PASSED");
    return 0;
}
