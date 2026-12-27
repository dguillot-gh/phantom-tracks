// Implementation of Billboard-to-3D Replacement Meshes (Phase 3).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "billboard_replacer.hpp"

#include <cmath>

namespace ntr::remaster {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

void build_lathe_primitive(int slices,
                           const std::vector<std::pair<float, float>>& profile,
                           ProceduralMesh& out) {
    out.vertices.clear();
    out.indices.clear();
    const int rings = static_cast<int>(profile.size());
    for (int r = 0; r < rings; ++r) {
        const float radius = profile[r].first;
        const float y = profile[r].second;
        const float v = (rings > 1) ? (static_cast<float>(r) / static_cast<float>(rings - 1)) : 0.0f;
        for (int s = 0; s <= slices; ++s) {
            const float u = static_cast<float>(s) / static_cast<float>(slices);
            const float ang = u * kTwoPi;
            const float nx = std::cos(ang);
            const float nz = std::sin(ang);
            Vertex vert{};
            vert.pos[0] = nx * radius;
            vert.pos[1] = y;
            vert.pos[2] = nz * radius;
            vert.normal[0] = nx;
            vert.normal[1] = 0.0f;
            vert.normal[2] = nz;
            vert.uv[0] = u;
            vert.uv[1] = v;
            out.vertices.push_back(vert);
        }
    }

    const int stride = slices + 1;
    for (int r = 0; r < rings - 1; ++r) {
        for (int s = 0; s < slices; ++s) {
            const uint32_t i0 = static_cast<uint32_t>(r * stride + s);
            const uint32_t i1 = i0 + 1u;
            const uint32_t i2 = static_cast<uint32_t>((r + 1) * stride + s);
            const uint32_t i3 = i2 + 1u;
            out.indices.push_back(i0); out.indices.push_back(i2); out.indices.push_back(i1);
            out.indices.push_back(i1); out.indices.push_back(i2); out.indices.push_back(i3);
        }
    }
}

Vec3 extract_scale(const Mat4& m) noexcept {
    auto col_len = [&](int base) -> float {
        const float x = m.m[base + 0];
        const float y = m.m[base + 1];
        const float z = m.m[base + 2];
        const float l = std::sqrt(x * x + y * y + z * z);
        return (l > 1e-4f) ? l : 1.0f;
    };
    return Vec3{col_len(0), col_len(4), col_len(8)};
}

}  // namespace

ProceduralMesh generate_primitive_mesh(BillboardPrimitiveKind kind) {
    ProceduralMesh mesh;
    switch (kind) {
        case BillboardPrimitiveKind::Pot:
            build_lathe_primitive(8, {{0.28f, 0.0f}, {0.48f, 0.35f}, {0.32f, 0.72f}, {0.38f, 0.85f}}, mesh);
            break;
        case BillboardPrimitiveKind::Barrel:
            build_lathe_primitive(8, {{0.40f, 0.0f}, {0.48f, 0.50f}, {0.40f, 1.0f}}, mesh);
            break;
        case BillboardPrimitiveKind::Rock:
            build_lathe_primitive(6, {{0.50f, 0.0f}, {0.42f, 0.45f}, {0.18f, 0.75f}}, mesh);
            break;
        case BillboardPrimitiveKind::TreeTrunk:
            build_lathe_primitive(8, {{0.45f, 0.0f}, {0.30f, 0.60f}, {0.26f, 1.0f}}, mesh);
            break;
        case BillboardPrimitiveKind::Bush:
            build_lathe_primitive(8, {{0.35f, 0.0f}, {0.55f, 0.35f}, {0.40f, 0.75f}, {0.12f, 0.95f}}, mesh);
            break;
    }
    return mesh;
}

BillboardMeshRegistry::BillboardMeshRegistry() {
    primitives_[static_cast<size_t>(BillboardPrimitiveKind::Pot)]       = generate_primitive_mesh(BillboardPrimitiveKind::Pot);
    primitives_[static_cast<size_t>(BillboardPrimitiveKind::Barrel)]    = generate_primitive_mesh(BillboardPrimitiveKind::Barrel);
    primitives_[static_cast<size_t>(BillboardPrimitiveKind::Rock)]      = generate_primitive_mesh(BillboardPrimitiveKind::Rock);
    primitives_[static_cast<size_t>(BillboardPrimitiveKind::TreeTrunk)] = generate_primitive_mesh(BillboardPrimitiveKind::TreeTrunk);
    primitives_[static_cast<size_t>(BillboardPrimitiveKind::Bush)]      = generate_primitive_mesh(BillboardPrimitiveKind::Bush);
}

void BillboardMeshRegistry::registerMapping(GameId game_id, uint64_t tex_hash, BillboardPrimitiveKind kind) {
    mappings_[MapKey{game_id, tex_hash}] = kind;
}

bool BillboardMeshRegistry::lookup(GameId game_id, uint64_t tex_hash, BillboardPrimitiveKind& out_kind) const noexcept {
    auto it = mappings_.find(MapKey{game_id, tex_hash});
    if (it == mappings_.end()) return false;
    out_kind = it->second;
    return true;
}

size_t BillboardMeshRegistry::applyReplacements(const CapturedScene& in_scene,
                                                CapturedScene& out_scene) const {
    out_scene.clear();
    out_scene.view = in_scene.view;
    out_scene.projection = in_scene.projection;
    out_scene.frame_serial = in_scene.frame_serial;
    out_scene.game_id = in_scene.game_id;
    out_scene.camera_valid = in_scene.camera_valid;
    out_scene.capture_pass = in_scene.capture_pass;

    if (!enabled_) {
        out_scene.vertices.insert(out_scene.vertices.end(), in_scene.vertices.begin(), in_scene.vertices.end());
        out_scene.indices.insert(out_scene.indices.end(), in_scene.indices.begin(), in_scene.indices.end());
        out_scene.draw_calls.insert(out_scene.draw_calls.end(), in_scene.draw_calls.begin(), in_scene.draw_calls.end());
        return 0;
    }

    size_t replaced = 0;
    out_scene.vertices.insert(out_scene.vertices.end(), in_scene.vertices.begin(), in_scene.vertices.end());
    out_scene.indices.insert(out_scene.indices.end(), in_scene.indices.begin(), in_scene.indices.end());

    for (const auto& dc : in_scene.draw_calls) {
        BillboardPrimitiveKind kind{};
        const bool is_billboard = (dc.flags & kDrawBillboard) != 0u;
        if (!is_billboard || !lookup(in_scene.game_id, dc.texture.tex_hash, kind)) {
            out_scene.draw_calls.push_back(dc);
            continue;
        }

        const auto& prim = primitives_[static_cast<size_t>(kind)];
        const uint32_t first_v = static_cast<uint32_t>(out_scene.vertices.size());
        const uint32_t first_i = static_cast<uint32_t>(out_scene.indices.size());

        out_scene.vertices.insert(out_scene.vertices.end(), prim.vertices.begin(), prim.vertices.end());
        for (uint32_t idx : prim.indices) {
            out_scene.indices.push_back(first_v + idx);
        }

        // Preserve billboard center and scale cleanly on an upright 3D mesh matrix.
        const Vec3 center{dc.model.m[12], dc.model.m[13], dc.model.m[14]};
        const Vec3 scale = extract_scale(dc.model);
        CapturedDrawCall repl = dc;
        repl.first_vertex = first_v;
        repl.vertex_count = static_cast<uint32_t>(prim.vertices.size());
        repl.first_index = first_i;
        repl.index_count = static_cast<uint32_t>(prim.indices.size());
        repl.flags = (dc.flags & ~kDrawBillboard) | static_cast<uint32_t>(DrawFlags::Opaque);
        repl.model = Mat4::identity();
        repl.model.m[0] = scale.x;
        repl.model.m[5] = scale.y;
        repl.model.m[10] = scale.z;
        repl.model.m[12] = center.x;
        repl.model.m[13] = center.y;
        repl.model.m[14] = center.z;

        out_scene.draw_calls.push_back(repl);
        ++replaced;
    }

    return replaced;
}

}  // namespace ntr::remaster
