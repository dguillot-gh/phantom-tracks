// Billboard-to-3D Replacement Meshes (Phase 3).
// Replaces matched kDrawBillboard entries with procedural low-poly 3D primitives UV-mapped
// using the original ROM texture (or its Phase 1 Painted upscale) — zero copyrighted art shipped.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "i_render_scene_capture.hpp"
#include "remaster_types.hpp"

namespace ntr::remaster {

inline constexpr uint32_t kDrawBillboard = static_cast<uint32_t>(DrawFlags::Billboard);

enum class BillboardPrimitiveKind : uint8_t {
    Pot       = 0,
    Barrel    = 1,
    Rock      = 2,
    TreeTrunk = 3,
    Bush      = 4,
};

struct ProceduralMesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};

// Generates a clean procedural low-poly 3D primitive with [0,1] UVs mapped for the ROM texture.
ProceduralMesh generate_primitive_mesh(BillboardPrimitiveKind kind);

class BillboardMeshRegistry {
public:
    BillboardMeshRegistry();

    // Default OFF (false): 0.0 ms Classic overhead.
    void setEnabled(bool enabled) noexcept { enabled_ = enabled; }
    bool enabled() const noexcept { return enabled_; }

    // Registers a (game_id, tex_hash) billboard mapping.
    void registerMapping(GameId game_id, uint64_t tex_hash, BillboardPrimitiveKind kind);
    bool lookup(GameId game_id, uint64_t tex_hash, BillboardPrimitiveKind& out_kind) const noexcept;

    // Copies `in_scene` into `out_scene` (reusing pre-allocated capacities), replacing matched
    // kDrawBillboard calls with positioned/scaled 3D primitives. Unmatched billboards and UI/
    // particle sprites pass through untouched.
    // Returns number of billboards replaced.
    size_t applyReplacements(const CapturedScene& in_scene, CapturedScene& out_scene) const;

private:
    struct MapKey {
        GameId game_id = GameId::Unknown;
        uint64_t tex_hash = 0;

        bool operator==(const MapKey& o) const noexcept {
            return game_id == o.game_id && tex_hash == o.tex_hash;
        }
    };

    struct MapKeyHash {
        size_t operator()(const MapKey& k) const noexcept {
            return (static_cast<size_t>(k.game_id) * 0x9E3779B97F4A7C15ULL) ^ static_cast<size_t>(k.tex_hash);
        }
    };

    bool enabled_ = false;
    std::unordered_map<MapKey, BillboardPrimitiveKind, MapKeyHash> mappings_;
    ProceduralMesh primitives_[5];
};

}  // namespace ntr::remaster
