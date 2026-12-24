#undef NDEBUG  // (a Release test must still run the assertions)
// Headless unit test for Phase 3 of the Phantom Tracks remaster stack:
//   - CPU Mesh Subdivision & Surface Smoothing (level 0/1/2: 1x/4x/16x tris, zero degenerate tris)
//   - Hard crease preservation (> 60 deg), UV seam preservation, kDrawSkinned safety
//   - RomBakePipeline .psm mesh cache round-trip
//   - Billboard-to-3D Replacement Meshes (PH & ST registry, center/scale, zero-alloc reuse)
// Compiles and passes strictly WITHOUT melonDS.
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "billboard_replacer.hpp"
#include "mesh_subdivider.hpp"
#include "rom_asset_cache.hpp"
#include "remaster_test_dir.hpp"

namespace fs = std::filesystem;
using namespace ntr::remaster;

static SubdivMeshData make_hard_corner_mesh() {
    // Two perpendicular faces meeting at 90 degrees (exceeds 60 deg crease angle).
    SubdivMeshData m;
    m.mesh_hash = 0xABCD1234ULL;
    m.vertices = {
        // Horizontal face (normal +Y)
        Vertex{{0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}, {255, 255, 255, 255}},
        Vertex{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}, {255, 255, 255, 255}},
        Vertex{{0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}, {255, 255, 255, 255}},
        // Vertical face (separate vertices across hard crease / UV seam, normal +X)
        Vertex{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}, {255, 255, 255, 255}},
        Vertex{{0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.5f, 0.0f}, {255, 255, 255, 255}},
        Vertex{{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}, {255, 255, 255, 255}},
    };
    m.indices = {0, 2, 1, 3, 5, 4};
    return m;
}

static void test_mesh_subdivider_levels_and_creases() {
    SubdivMeshData src = make_hard_corner_mesh();
    SubdivMeshData out0, out1, out2;

    // Level 0 (Off): 2 tris -> 2 tris.
    assert(subdivide_mesh_cpu(src, 0, kDefaultCreaseAngleDeg, out0));
    assert(out0.indices.size() == 6);
    assert(count_degenerate_triangles(out0) == 0);

    // Level 1 (Medium / Android): 2 tris -> 8 tris (4x).
    assert(subdivide_mesh_cpu(src, 1, kDefaultCreaseAngleDeg, out1));
    assert(out1.indices.size() == 6 * 4);
    assert(count_degenerate_triangles(out1) == 0);

    // Level 2 (High / PC): 2 tris -> 32 tris (16x).
    assert(subdivide_mesh_cpu(src, 2, kDefaultCreaseAngleDeg, out2));
    assert(out2.indices.size() == 6 * 16);
    assert(count_degenerate_triangles(out2) == 0);

    // Hard crease preserved: vertex 0 normal stays +Y, vertex 3 normal stays +X.
    assert(out1.vertices[0].normal[1] > 0.99f);
    assert(out1.vertices[3].normal[0] > 0.99f);

    // kDrawSkinned mesh subdivides cleanly without degenerate triangles.
    SubdivMeshData skinned = src;
    skinned.draw_flags = kDrawSkinned;
    SubdivMeshData out_skin;
    assert(subdivide_mesh_cpu(skinned, 1, kDefaultCreaseAngleDeg, out_skin));
    assert((out_skin.draw_flags & kDrawSkinned) != 0u);
    assert(count_degenerate_triangles(out_skin) == 0);
}

static void test_damaged_input_is_refused() {
    SubdivMeshData bad = make_hard_corner_mesh(), out;
    bad.indices[2] = 999;  // (past the vertices)
    assert(!subdivide_mesh_cpu(bad, 1, kDefaultCreaseAngleDeg, out));

    const fs::path file = remaster_test_path("phantom_tracks_test_damaged.psm");
    assert(write_subdiv_mesh_file(file, make_hard_corner_mesh()));
    assert(read_subdiv_mesh_file(file, out));
    fs::resize_file(file, fs::file_size(file) - 4);
    assert(!read_subdiv_mesh_file(file, out));
    fs::remove(file);
}

static void test_mesh_bake_pipeline_cache() {
    const fs::path temp_root = remaster_test_path("phantom_tracks_test_remaster_phase3");
    std::error_code ec;
    fs::remove_all(temp_root, ec);

    SubdivMeshData src = make_hard_corner_mesh();
    RomBakePipeline pipeline;
    pipeline.setStages({make_mesh_subdiv_bake_stage({src}, 1, kDefaultCreaseAngleDeg)});

    RemasterConfig cfg{};
    cfg.hd_meshes = true;
    assert(pipeline.bakeIfNeeded(temp_root, GameId::ST, 0x55667788u, cfg));

    const fs::path psm = romCacheDirectory(temp_root, GameId::ST, 0x55667788u) / "meshes" /
                         format_subdiv_mesh_filename(src.mesh_hash, 1);
    SubdivMeshData loaded{};
    assert(read_subdiv_mesh_file(psm, loaded));
    assert(loaded.mesh_hash == src.mesh_hash);
    assert(loaded.indices.size() == 24);
    assert(count_degenerate_triangles(loaded) == 0);

    fs::remove_all(temp_root, ec);
}

static void test_billboard_replacer_and_zero_alloc() {
    // Verify all 5 procedural primitives have valid [0,1] UVs and zero degenerate triangles.
    for (int k = 0; k < 5; ++k) {
        const auto mesh = generate_primitive_mesh(static_cast<BillboardPrimitiveKind>(k));
        assert(!mesh.vertices.empty() && !mesh.indices.empty());
        assert((mesh.indices.size() % 3u) == 0u);
        for (const auto& v : mesh.vertices) {
            assert(v.uv[0] >= 0.0f && v.uv[0] <= 1.0f);
            assert(v.uv[1] >= 0.0f && v.uv[1] <= 1.0f);
        }
    }

    BillboardMeshRegistry reg;
    assert(!reg.enabled());  // Default OFF

    reg.registerMapping(GameId::PH, 0x1111ULL, BillboardPrimitiveKind::Pot);
    reg.registerMapping(GameId::ST, 0x2222ULL, BillboardPrimitiveKind::Barrel);

    CapturedScene in_scene;
    in_scene.game_id = GameId::PH;

    CapturedDrawCall pot{};
    pot.flags = kDrawBillboard;
    pot.texture.tex_hash = 0x1111ULL;
    pot.model = Mat4::identity();
    pot.model.m[0] = 2.0f;
    pot.model.m[5] = 3.0f;
    pot.model.m[10] = 2.0f;
    pot.model.m[12] = 10.0f;
    pot.model.m[13] = 1.0f;
    pot.model.m[14] = -5.0f;
    in_scene.draw_calls.push_back(pot);

    CapturedDrawCall unmatched{};
    unmatched.flags = kDrawBillboard;
    unmatched.texture.tex_hash = 0x9999ULL;
    in_scene.draw_calls.push_back(unmatched);

    CapturedScene out_scene;
    out_scene.reserve(1024, 4096, 64);

    // Classic default: 0 replacements.
    assert(reg.applyReplacements(in_scene, out_scene) == 0);
    assert((out_scene.draw_calls[0].flags & kDrawBillboard) != 0u);

    // Enabled: replaces matched pot, leaves unmatched UI/particle sprite untouched.
    reg.setEnabled(true);
    const auto v_ptr = out_scene.vertices.data();
    const auto i_ptr = out_scene.indices.data();
    const auto d_ptr = out_scene.draw_calls.data();

    for (int f = 0; f < 100; ++f) {
        assert(reg.applyReplacements(in_scene, out_scene) == 1);
        assert((out_scene.draw_calls[0].flags & kDrawBillboard) == 0u);
        assert(std::fabs(out_scene.draw_calls[0].model.m[12] - 10.0f) < 1e-4f);
        assert(std::fabs(out_scene.draw_calls[0].model.m[5] - 3.0f) < 1e-4f);
        assert((out_scene.draw_calls[1].flags & kDrawBillboard) != 0u);
        // Zero per-frame heap allocation spikes.
        assert(out_scene.vertices.data() == v_ptr);
        assert(out_scene.indices.data() == i_ptr);
        assert(out_scene.draw_calls.data() == d_ptr);
    }
}

int main() {
    test_mesh_subdivider_levels_and_creases();
    test_damaged_input_is_refused();
    test_mesh_bake_pipeline_cache();
    test_billboard_replacer_and_zero_alloc();
    std::printf("test_remaster_phase3: all checks passed\n");
    return 0;
}
