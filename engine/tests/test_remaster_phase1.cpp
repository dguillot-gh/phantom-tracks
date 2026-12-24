#undef NDEBUG  // (a Release test must still run the assertions)
// Headless unit test for Phase 1 of the Phantom Tracks remaster stack:
//   - 3-stage Painted (Kuwahara) texture upscaler (2x Medium, 4x High, alpha cutout protection)
//   - Bounded multi-threaded RomBakePipeline integration + PaintedTextureRegistry interceptor
//   - Camera Suite (Zoom Out, Perspective/FOV, Connected Dual-Screen Merge + clean restore)
//   - PH and ST connected dual-screen detectors
// Compiles and passes strictly WITHOUT melonDS.
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <vector>

#include "camera_enhancements.hpp"
#include "null_backends.hpp"
#include "painted_upscaler.hpp"
#include "ph_connected_camera.hpp"
#include "rom_asset_cache.hpp"
#include "st_connected_camera.hpp"
#include "remaster_test_dir.hpp"

namespace fs = std::filesystem;
using namespace ntr::remaster;

static std::vector<uint8_t> make_cutout_grass_texture(uint32_t w, uint32_t h) {
    // Transparent background deliberately filled with bright MAGENTA (255, 0, 255, 0)
    // to prove premultiplied alpha prevents any magenta fringe bleeding onto opaque green blades.
    std::vector<uint8_t> img(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0u);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const size_t i = (static_cast<size_t>(y) * w + x) * 4u;
            const bool inside = (x >= w / 4 && x < (w * 3) / 4 && y >= h / 4 && y < (h * 3) / 4);
            if (inside) {
                img[i + 0] = 32;
                img[i + 1] = 192;
                img[i + 2] = 48;
                img[i + 3] = 255;
            } else {
                img[i + 0] = 255;
                img[i + 1] = 0;
                img[i + 2] = 255;
                img[i + 3] = 0;
            }
        }
    }
    return img;
}

static void test_painted_upscaler_and_alpha_safety() {
    const uint32_t w = 8, h = 8;
    const auto src = make_cutout_grass_texture(w, h);

    // Off mode returns false (bit-identical Classic fallback).
    PaintedUpscaleParams off_params{};
    assert(off_params.quality == PaintedQuality::Off);
    uint32_t ow = 0, oh = 0;
    std::vector<uint8_t> out;
    assert(!upscale_painted_rgba8(src.data(), w, h, off_params, ow, oh, out));

    // Medium 2x (Android): 16x16, 3x3 Kuwahara, hard alpha cutout, zero magenta fringe.
    PaintedUpscaleParams med{};
    med.quality = PaintedQuality::Medium2x;
    med.hard_alpha = true;
    assert(upscale_painted_rgba8(src.data(), w, h, med, ow, oh, out));
    assert(ow == w * 2 && oh == h * 2);
    assert(out.size() == static_cast<size_t>(ow) * oh * 4u);

    int opaque_count = 0;
    int transparent_count = 0;
    for (size_t i = 0; i < out.size(); i += 4) {
        const uint8_t r = out[i + 0];
        const uint8_t g = out[i + 1];
        const uint8_t b = out[i + 2];
        const uint8_t a = out[i + 3];
        // Hard alpha must be strictly 0 or 255.
        assert(a == 0u || a == 255u);
        if (a == 0u) {
            ++transparent_count;
            assert(r == 0u && g == 0u && b == 0u);
        } else {
            ++opaque_count;
            // Must remain greenish with zero magenta bleed (R and B must stay low relative to G).
            assert(g > r + 40 && g > b + 40);
        }
    }
    assert(opaque_count > 0 && transparent_count > 0);

    // High 4x (PC): 32x32, 5x5 Kuwahara.
    PaintedUpscaleParams high{};
    high.quality = PaintedQuality::High4x;
    high.hard_alpha = true;
    assert(upscale_painted_rgba8(src.data(), w, h, high, ow, oh, out));
    assert(ow == w * 4 && oh == h * 4);
    assert(out.size() == static_cast<size_t>(ow) * oh * 4u);
}

static void test_painted_multithreaded_bake_and_registry() {
    const fs::path temp_root = remaster_test_path("phantom_tracks_test_remaster_phase1");
    std::error_code ec;
    fs::remove_all(temp_root, ec);

    std::vector<BakedTextureInput> inputs;
    for (uint64_t i = 0; i < 12; ++i) {
        BakedTextureInput item;
        item.key = TextureKey{GameId::PH, 0x1000ULL + i, 0x2000ULL + i};
        item.width = 8;
        item.height = 8;
        item.hard_alpha = true;
        item.rgba8 = make_cutout_grass_texture(8, 8);
        inputs.push_back(std::move(item));
    }

    PaintedUpscaleParams params{};
    params.quality = PaintedQuality::Medium2x;

    RomBakePipeline pipeline;
    pipeline.setStages({make_painted_bake_stage(inputs, params, 4)});

    uint32_t last_current = 0;
    uint32_t progress_calls = 0;
    pipeline.setProgressCallback([&](const BakeProgress& p) {
        if (p.stage_name == "textures") {
            assert(p.current >= last_current);
            last_current = p.current;
            ++progress_calls;
        }
    });

    RemasterConfig cfg{};
    cfg.hd_textures = true;
    const uint32_t crc = 0xCAFEBABEu;
    assert(pipeline.bakeIfNeeded(temp_root, GameId::PH, crc, cfg));
    assert(progress_calls == 12);
    assert(last_current == 12);

    const fs::path tex_dir = romCacheDirectory(temp_root, GameId::PH, crc) / "textures";
    PaintedTextureRegistry registry;
    registry.setEnabled(true);
    const size_t loaded = registry.loadFromDirectory(tex_dir, GameId::PH);
    assert(loaded == 12);

    // Verify lookup returns 16x16 upscaled texture.
    uint32_t lw = 0, lh = 0;
    std::shared_ptr<const std::vector<uint8_t>> lrgba;
    assert(registry.lookup(TextureKey{GameId::PH, 0x1005ULL, 0x2005ULL}, lw, lh, lrgba));
    assert(lw == 16 && lh == 16 && lrgba && lrgba->size() == 16u * 16u * 4u);

    // Disabled registry returns false (0.0 ms Classic path).
    registry.setEnabled(false);
    assert(!registry.lookup(TextureKey{GameId::PH, 0x1005ULL, 0x2005ULL}, lw, lh, lrgba));

    // Attach/detach interceptor on NullTextureSource cleanly.
    NullTextureSource src(GameId::PH, crc);
    registry.setEnabled(true);
    registry.attachInterceptor(src, [](const TextureKey&, uint32_t, uint32_t, const std::vector<uint8_t>&) {});
    assert(src.hasInterceptor());
    registry.setEnabled(false);
    registry.attachInterceptor(src, nullptr);
    assert(!src.hasInterceptor());

    fs::remove_all(temp_root, ec);
}

static void test_camera_suite_and_dual_screen_merge() {
    CameraEnhancer enhancer;
    NullSceneCapture cap;

    const Mat4 base_view = Mat4::identity();
    const Mat4 base_proj = Mat4::identity();
    ConnectedScreenState normal_state{};
    normal_state.room_id = 1;

    // 1. Default Classic: override MUST remain inactive (0.0 ms overhead, bit-identical).
    assert(!enhancer.updateAndApply(cap, base_view, base_proj, normal_state));
    assert(!cap.cameraOverride().active);

    // 2. Clamp bounds verification.
    assert(std::fabs(CameraEnhancer::clampZoomOut(0.5f) - 1.0f) < 1e-5f);
    assert(std::fabs(CameraEnhancer::clampZoomOut(2.5f) - 1.45f) < 1e-5f);
    assert(std::fabs(CameraEnhancer::clampPerspective(0.2f) - 1.0f) < 1e-5f);
    assert(std::fabs(CameraEnhancer::clampPerspective(3.0f) - 1.35f) < 1e-5f);

    // 3. Zoom Out + Perspective override applied via IRenderSceneCapture::setCameraOverride().
    CameraSuiteSettings cfg{};
    cfg.enhanced_camera_override = true;
    cfg.camera_zoom_out = 1.45f;
    cfg.camera_perspective = 1.20f;
    cfg.enhanced_connected_screens = true;
    enhancer.setSettings(cfg);

    assert(enhancer.updateAndApply(cap, base_view, base_proj, normal_state));
    assert(cap.cameraOverride().active);
    assert(cap.cameraOverride().projection.m[0] < base_proj.m[0]);
    assert(cap.cameraOverride().projection.m[5] < base_proj.m[5]);
    assert(!enhancer.isMergedActive());

    // 4. Stacked 3D dual-screen merge activates cleanly.
    ConnectedScreenState stacked{};
    stacked.room_id = 1;
    stacked.stacked_3d_active = true;
    stacked.merge_scale = 1.90f;
    stacked.merge_y_offset = 0.5f;
    assert(enhancer.updateAndApply(cap, base_view, base_proj, stacked));
    assert(enhancer.isMergedActive());
    assert(cap.cameraOverride().active);
    {   // the merge's offset is scaled once, with its row
        CameraEnhancer merge_only;
        CameraSuiteSettings mc{};
        mc.enhanced_connected_screens = true;
        merge_only.setSettings(mc);
        ConnectedScreenState half = stacked;
        half.merge_scale = 2.0f;
        Mat4 p;
        merge_only.applyToProjection(base_proj, half, p);
        assert(std::fabs(p.m[9] + 0.25f) < 1e-5f && std::fabs(p.m[5] - 0.5f) < 1e-5f);
    }

    // 5. Menu/map cleanly restores normal frustum.
    ConnectedScreenState menu = stacked;
    menu.in_menu_or_map = true;
    assert(!enhancer.updateAndApply(cap, base_view, base_proj, menu));
    assert(!cap.cameraOverride().active);
    assert(!enhancer.isMergedActive());

    // 6. Room transition cleanly resets frustum for one frame.
    ConnectedScreenState next_room = stacked;
    next_room.room_id = 2;
    assert(!enhancer.updateAndApply(cap, base_view, base_proj, next_room));
    assert(!cap.cameraOverride().active);
    assert(enhancer.updateAndApply(cap, base_view, base_proj, next_room));
    assert(enhancer.isMergedActive());
}

static void test_ph_and_st_connected_detectors() {
    // PH detector using verified zeldaret/ph addresses.
    std::map<uint32_t, uint32_t> mem;
    mem[ph::freecam::kGameMode] = ph::connected_camera::kGameModeInGame;
    mem[ph::freecam::kUiMode] = ph::connected_camera::kUiModePlay;
    mem[ph::freecam::kCameraTableUsa] = 0u;
    mem[ph::freecam::kCameraManager] = 0x02100000u;
    mem[0x02100004u] = 0x02200000u;  // active field camera pointer

    auto peek = [&](uint32_t addr) -> uint32_t {
        auto it = mem.find(addr);
        return (it != mem.end()) ? it->second : 0u;
    };

    auto ph_play = ph::connected_camera::probe(peek, {true, false, 10});
    assert(!ph_play.in_menu_or_map);
    assert(ph_play.stacked_3d_active);
    assert(ph_play.room_id == 10);

    mem[ph::freecam::kUiMode] = 0u;  // menu/map open
    auto ph_menu = ph::connected_camera::probe(peek, {true, false, 10});
    assert(ph_menu.in_menu_or_map);
    assert(!ph_menu.stacked_3d_active);

    // ST detector.
    auto st_play = st::connected_camera::probe({true, true, true, 42});
    assert(!st_play.in_menu_or_map);
    assert(st_play.stacked_3d_active);
    assert(st_play.room_id == 42);

    auto st_map = st::connected_camera::probe({true, false, true, 42});
    assert(st_map.in_menu_or_map);
    assert(!st_map.stacked_3d_active);
}

int main() {
    test_painted_upscaler_and_alpha_safety();
    test_painted_multithreaded_bake_and_registry();
    test_camera_suite_and_dual_screen_merge();
    test_ph_and_st_connected_detectors();
    std::printf("test_remaster_phase1: all checks passed\n");
    return 0;
}
