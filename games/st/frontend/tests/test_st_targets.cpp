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

    std::puts("test_st_targets: ALL PASSED");
    return 0;
}
