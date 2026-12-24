#undef NDEBUG  // (a Release test must still run the assertions)
// The melonDS adapters' own logic that needs no melonDS (backends/melonds): the scene capture and the 2D cull rule.
#include <cassert>
#include <cstdio>
#include <vector>

#include "melonds_2d_cull.hpp"
#include "melonds_scene_capture.hpp"

using namespace ntr::remaster;

static void test_scene_capture() {
    std::vector<ntr::gx::Entry> e;
    const auto op = [&](uint8_t o, std::vector<int> params) {
        for (int v : params) e.push_back({o, uint32_t(v)});
    };
    const auto triangle = [&](int x) {
        op(0x1C, {x * 4096, 0, 0});  // MTX_TRANS
        op(0x40, {0});
        op(0x23, {0, 0});
        op(0x41, {0});
    };
    op(0x10, {2});
    // A camera whose first row is (0, 1, 0): the DS draws x at that row, so x goes up.
    op(0x17, {0, 4096, 0, -4096, 0, 0, 0, 0, 4096, 4096, 8192, 12288});
    triangle(1);
    triangle(2);

    melonds::MelonDSSceneCapture cap;
    CapturedScene scene;
    cap.setLatestGxStream(&e, 1, false);
    assert(!cap.captureFrame(scene));  // (off: Classic)
    assert(!cap.submitRemasteredScene(scene));

    cap.setEnabled(true);
    cap.setLatestGxStream(&e, 7, false);
    assert(cap.captureFrame(scene));
    assert(scene.camera_valid && scene.frame_serial == 7);
    assert(scene.view.m[0] == 0.0f && scene.view.m[1] == 1.0f && scene.view.m[4] == -1.0f);
    assert(scene.view.m[12] == 1.0f && scene.view.m[13] == 2.0f && scene.view.m[14] == 3.0f);
    // Instances are counted per mesh, so an object more elsewhere does not rename the others.
    for (const auto& d : scene.draw_calls) {
        uint32_t same_before = 0;
        for (const auto* p = scene.draw_calls.data(); p != &d; ++p) same_before += p->key.mesh_hash == d.key.mesh_hash;
        assert(d.key.instance_idx == same_before);
    }
    assert(!cap.submitRemasteredScene(scene));  // (nothing draws it yet)
}

static void test_cull_rule_keeps_world_sprites() {
    GameHudState play{};
    play.context.in_active_gameplay = true;
    play.suppress_ds_hud = true;
    melonds::MelonDS2DCull cull;
    assert(!cull.isSpriteCulled(0, 0, 16, 16) && !cull.isLayerCulled(0, 1));
    apply_hud_cull_hook(cull, HudMode::Remastered, play, 0x0F);
    assert(!cull.isLayerCulled(0, 0) && cull.isLayerCulled(0, 1));
    // The adapter agrees with should_cull_oam_sprite everywhere.
    for (int engine = 0; engine < 2; engine++)
        for (int prio = 0; prio < 4; prio++)
            for (int y = 0; y < 192; y += 8)
                for (int x = 0; x < 256; x += 8)
                    assert(cull.isSpriteCulled(engine, prio, x, y) ==
                           should_cull_oam_sprite(HudMode::Remastered, play, engine, prio, x, y));
    apply_hud_cull_hook(cull, HudMode::Classic, play);
    assert(!cull.isSpriteCulled(0, 0, 16, 16));
}

int main() {
    test_scene_capture();
    test_cull_rule_keeps_world_sprites();
    std::printf("test_remaster_backend: all checks passed\n");
    return 0;
}
