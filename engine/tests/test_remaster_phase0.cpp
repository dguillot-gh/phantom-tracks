#undef NDEBUG  // (a Release test must still run the assertions)
// Headless unit test for Phase 0 of the Phantom Tracks remaster stack.
// Compiles and passes strictly WITHOUT melonDS.
#include <cassert>
#include <stdexcept>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "null_backends.hpp"
#include "remaster_types.hpp"
#include "rom_asset_cache.hpp"
#include "remaster_test_dir.hpp"

namespace fs = std::filesystem;
using namespace ntr::remaster;

static void test_defaults_are_classic() {
    RemasterConfig cfg{};
    assert(!cfg.hd_textures);
    assert(cfg.texture_pack_mode == 0);
    assert(!cfg.enhanced_lighting);
    assert(cfg.shadow_mode == 0);
    assert(!cfg.post_fx);
    assert(!cfg.hd_meshes);
    assert(!cfg.smooth_normals);
    assert(!cfg.enhanced_camera);
    assert(!cfg.hud_remaster);
    assert(!cfg.enhanced_audio);
    assert(!cfg.any_requires_rom_cache());
    assert(!cfg.any_enhanced_active());

    RemasterConfig hd{};
    hd.hd_textures = true;
    assert(hd.any_requires_rom_cache());
    assert(hd.any_enhanced_active());
}

static void test_null_backends() {
    NullTextureSource tex_src(GameId::PH, 0x1A2B3C4Du);
    assert(tex_src.activeGameId() == GameId::PH);
    assert(tex_src.activeRomCrc32() == 0x1A2B3C4Du);

    TextureKey key{GameId::PH, 0x1234ULL, 0x5678ULL};
    TextureKeyHash hasher{};
    assert(hasher(key) == hasher(TextureKey{GameId::PH, 0x1234ULL, 0x5678ULL}));

    uint32_t w = 99, h = 99;
    std::vector<uint8_t> rgba{1, 2, 3, 4};
    assert(!tex_src.fetchRgba8(key, w, h, rgba));
    assert(w == 0 && h == 0 && rgba.empty());

    assert(!tex_src.hasInterceptor());
    tex_src.setUploadInterceptor([](const TextureUploadEvent&) {});
    assert(tex_src.hasInterceptor());
    tex_src.setUploadInterceptor(nullptr);
    assert(!tex_src.hasInterceptor());

    NullSceneCapture scene_cap;
    CapturedScene scene;
    assert(!scene_cap.captureFrame(scene));
    assert(scene.empty());

    CameraOverride cam{};
    cam.active = true;
    cam.view.m[12] = 42.0f;
    scene_cap.setCameraOverride(cam);
    assert(scene_cap.cameraOverride().active);
    assert(scene_cap.cameraOverride().view.m[12] == 42.0f);
    assert(!scene_cap.submitRemasteredScene(scene));

    NullHudCompositorHook hud_hook;
    assert(!hud_hook.currentCullRule().enabled);
    HudCullRule rule{};
    rule.enabled = true;
    rule.engine = 0;
    rule.cull_bg_mask = 0x3;
    rule.cull_sprites = true;
    hud_hook.setCullRule(rule);
    assert(hud_hook.currentCullRule() == rule);
    hud_hook.clearCullRules();
    assert(!hud_hook.currentCullRule().enabled);
}

static void test_captured_scene_zero_per_frame_alloc() {
    CapturedScene scene;
    scene.reserve(128, 192, 16);

    const Vertex* const v_ptr = scene.vertices.data();
    const uint32_t* const i_ptr = scene.indices.data();
    const CapturedDrawCall* const d_ptr = scene.draw_calls.data();
    const size_t v_cap = scene.vertices.capacity();
    const size_t i_cap = scene.indices.capacity();
    const size_t d_cap = scene.draw_calls.capacity();

    for (int frame = 0; frame < 100; ++frame) {
        scene.clear();
        scene.frame_serial = static_cast<uint64_t>(frame);
        scene.game_id = GameId::ST;
        for (int v = 0; v < 64; ++v) {
            scene.vertices.push_back(Vertex{{float(v), 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}, {255, 255, 255, 255}});
        }
        for (uint32_t idx = 0; idx < 96; ++idx) {
            scene.indices.push_back(idx % 64);
        }
        CapturedDrawCall dc{};
        dc.key = DrawCallKey{0xCAFEULL, static_cast<uint32_t>(frame)};
        dc.flags = DrawFlags::Opaque | DrawFlags::Billboard;
        dc.first_vertex = 0;
        dc.vertex_count = 64;
        dc.first_index = 0;
        dc.index_count = 96;
        scene.draw_calls.push_back(dc);

        assert(has_flag(dc.flags, DrawFlags::Opaque));
        assert(has_flag(dc.flags, DrawFlags::Billboard));
        assert(!has_flag(dc.flags, DrawFlags::BlobShadow));

        // Backing storage pointers and capacities must never change across frames.
        assert(scene.vertices.data() == v_ptr);
        assert(scene.indices.data() == i_ptr);
        assert(scene.draw_calls.data() == d_ptr);
        assert(scene.vertices.capacity() == v_cap);
        assert(scene.indices.capacity() == i_cap);
        assert(scene.draw_calls.capacity() == d_cap);
    }
}

static void test_rom_bake_pipeline_versioning() {
    const fs::path temp_root = remaster_test_path("phantom_tracks_test_remaster_phase0");
    std::error_code ec;
    fs::remove_all(temp_root, ec);

    const uint32_t crc = 0xDEADBEEFu;
    const fs::path rom_dir = romCacheDirectory(temp_root, GameId::PH, crc);
    assert(rom_dir.filename().string() == "ph_deadbeef");

    RomBakePipeline pipeline;
    LoadingScreenPresenter presenter;
    pipeline.setLoadingScreenPresenter(&presenter);

    std::mutex cb_mutex;
    std::vector<BakeProgress> events;
    pipeline.setProgressCallback([&](const BakeProgress& p) {
        std::lock_guard<std::mutex> lock(cb_mutex);
        events.push_back(p);
    });

    // 1. Classic mode: must NOT need bake, must NOT create directories or invoke loading screen.
    RemasterConfig classic_cfg{};
    assert(!pipeline.needsBake(temp_root, GameId::PH, crc, classic_cfg));
    assert(pipeline.bakeIfNeeded(temp_root, GameId::PH, crc, classic_cfg));
    assert(!fs::exists(rom_dir));
    assert(events.empty());
    assert(!presenter.snapshot().active);

    // 2. Enhanced mode with missing cache: must bake and create subdirs + manifest.
    RemasterConfig hd_cfg{};
    hd_cfg.hd_textures = true;
    assert(pipeline.needsBake(temp_root, GameId::PH, crc, hd_cfg));
    assert(pipeline.bakeIfNeeded(temp_root, GameId::PH, crc, hd_cfg));

    assert(fs::is_directory(rom_dir / "textures"));
    assert(fs::is_directory(rom_dir / "meshes"));
    assert(fs::is_directory(rom_dir / "icons"));
    assert(fs::is_regular_file(rom_dir / kCacheManifestFilename));
    assert(!events.empty());
    assert(std::fabs(events.back().percent - 100.0f) < 0.01f);
    assert(presenter.snapshot().title == kLoadingScreenTitle);
    assert(!presenter.snapshot().active);

    CacheManifest manifest{};
    assert(readCacheManifest(rom_dir / kCacheManifestFilename, manifest));
    assert(manifest.cache_version == kRomAssetCacheVersion);
    assert(manifest.game_id == GameId::PH);
    assert(manifest.rom_crc32 == crc);

    // 3. Up-to-date cache: must NOT re-bake.
    events.clear();
    assert(!pipeline.needsBake(temp_root, GameId::PH, crc, hd_cfg));
    assert(pipeline.bakeIfNeeded(temp_root, GameId::PH, crc, hd_cfg));
    assert(events.empty());

    // 4. Outdated cache_version: must detect and re-bake to required version.
    assert(pipeline.needsBake(temp_root, GameId::PH, crc, hd_cfg, kRomAssetCacheVersion + 1));
    assert(pipeline.bakeIfNeeded(temp_root, GameId::PH, crc, hd_cfg, kRomAssetCacheVersion + 1));
    assert(!events.empty());
    assert(readCacheManifest(rom_dir / kCacheManifestFilename, manifest));
    assert(manifest.cache_version == kRomAssetCacheVersion + 1);

    // 5. Corrupted manifest: must detect and re-bake.
    {
        std::ofstream bad(rom_dir / kCacheManifestFilename, std::ios::trunc);
        bad << "{ broken json";
    }
    assert(pipeline.needsBake(temp_root, GameId::PH, crc, hd_cfg, kRomAssetCacheVersion + 1));
    assert(pipeline.bakeIfNeeded(temp_root, GameId::PH, crc, hd_cfg, kRomAssetCacheVersion + 1));
    assert(!pipeline.needsBake(temp_root, GameId::PH, crc, hd_cfg, kRomAssetCacheVersion + 1));

    // A user folder whose name the ANSI code page can't hold, and another ROM's manifest copied in.
    const fs::path wide_root = temp_root / fs::path(u"\u30bc\u30eb\u30c0");
    assert(pipeline.bakeIfNeeded(wide_root, GameId::ST, crc, hd_cfg));
    assert(!pipeline.needsBake(wide_root, GameId::ST, crc, hd_cfg));
    manifest.game_id = GameId::PH;
    assert(writeCacheManifest(romCacheDirectory(wide_root, GameId::ST, crc) / kCacheManifestFilename, manifest));
    assert(pipeline.needsBake(wide_root, GameId::ST, crc, hd_cfg, manifest.cache_version));

    // A stage that throws is a failed bake, and the loading screen ends.
    RomBakePipeline throwing;
    throwing.setLoadingScreenPresenter(&presenter);
    throwing.setStages({BakeStage{"bad", [](const fs::path&, const std::function<void(uint32_t, uint32_t)>&) -> bool {
        throw std::runtime_error("full");
    }}});
    assert(!throwing.bakeIfNeeded(temp_root / "throwing", GameId::PH, crc, hd_cfg));
    assert(!presenter.snapshot().active);

    // 6. Platform cache root override (Android JNI path setter) works cleanly.
    const fs::path android_dir = temp_root / "android_cache";
    setAndroidCacheDir(android_dir);
    assert(resolveCacheRoot() == android_dir);
    setAndroidCacheDir({});
    assert(!resolveCacheRoot().empty());

    fs::remove_all(temp_root, ec);
}

int main() {
    test_defaults_are_classic();
    test_null_backends();
    test_captured_scene_zero_per_frame_alloc();
    test_rom_bake_pipeline_versioning();
    std::printf("test_remaster_phase0: all checks passed\n");
    return 0;
}
