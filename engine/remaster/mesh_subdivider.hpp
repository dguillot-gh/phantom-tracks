// Upfront ROM-cached CPU Mesh Subdivision & Surface Smoothing (Phase 3).
// NO GL 4.0 tessellation shaders (unsupported on Android GLES 3.2).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "i_render_scene_capture.hpp"
#include "remaster_types.hpp"
#include "rom_asset_cache.hpp"

namespace ntr::remaster {

inline constexpr uint32_t kDrawSkinned = static_cast<uint32_t>(DrawFlags::Skinned);
inline constexpr float kDefaultCreaseAngleDeg = 60.0f;

struct SubdivMeshData {
    uint64_t mesh_hash = 0;
    uint32_t draw_flags = 0;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;  // Triangle list (multiple of 3)
};

// Pure CPU 1-to-4 midpoint subdivision:
//   level 0: Off (returns copy unchanged)
//   level 1: Medium / Android (4 tris per input tri)
//   level 2: High / PC (16 tris per input tri)
// Preserves UV seams, triangle winding, hard creases (> crease_angle_deg), and kDrawSkinned safety.
bool subdivide_mesh_cpu(const SubdivMeshData& src,
                        int level,
                        float crease_angle_deg,
                        SubdivMeshData& out_mesh);

// Returns the number of degenerate (zero-area) triangles in `mesh`.
uint32_t count_degenerate_triangles(const SubdivMeshData& mesh) noexcept;

// Binary cache format (.psm) stored in <rom_cache_dir>/meshes/.
std::string format_subdiv_mesh_filename(uint64_t mesh_hash, int level);
bool write_subdiv_mesh_file(const std::filesystem::path& path, const SubdivMeshData& mesh);
bool read_subdiv_mesh_file(const std::filesystem::path& path, SubdivMeshData& out_mesh);

// Registers an upfront CPU subdivision stage into RomBakePipeline.
BakeStage make_mesh_subdiv_bake_stage(std::vector<SubdivMeshData> inputs,
                                      int level,
                                      float crease_angle_deg = kDefaultCreaseAngleDeg);

}  // namespace ntr::remaster
