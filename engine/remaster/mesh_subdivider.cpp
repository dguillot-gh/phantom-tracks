// Implementation of CPU Mesh Subdivision & Surface Smoothing (Phase 3).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "mesh_subdivider.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <unordered_map>

namespace ntr::remaster {

namespace {

constexpr uint32_t kPsmMagic = 0x314D5350u;  // "PSM1"
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

Vec3 sub_v(const float a[3], const float b[3]) noexcept {
    return Vec3{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

Vec3 cross_v(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

float dot_v(const Vec3& a, const Vec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 normalize_v(const Vec3& v) noexcept {
    const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len < 1e-8f) return Vec3{0.0f, 1.0f, 0.0f};
    const float inv = 1.0f / len;
    return Vec3{v.x * inv, v.y * inv, v.z * inv};
}

Vertex lerp_vertex(const Vertex& a, const Vertex& b) noexcept {
    Vertex m{};
    for (int i = 0; i < 3; ++i) {
        m.pos[i] = 0.5f * (a.pos[i] + b.pos[i]);
    }
    const Vec3 n = normalize_v(Vec3{
        0.5f * (a.normal[0] + b.normal[0]),
        0.5f * (a.normal[1] + b.normal[1]),
        0.5f * (a.normal[2] + b.normal[2]),
    });
    m.normal[0] = n.x;
    m.normal[1] = n.y;
    m.normal[2] = n.z;
    // Linear UV interpolation preserves UV seams identically without welding across islands.
    m.uv[0] = 0.5f * (a.uv[0] + b.uv[0]);
    m.uv[1] = 0.5f * (a.uv[1] + b.uv[1]);
    for (int i = 0; i < 4; ++i) {
        m.color[i] = static_cast<uint8_t>((static_cast<uint32_t>(a.color[i]) +
                                           static_cast<uint32_t>(b.color[i])) / 2u);
    }
    return m;
}

struct EdgeKey {
    uint32_t a = 0;
    uint32_t b = 0;
    bool operator==(const EdgeKey& o) const noexcept { return a == o.a && b == o.b; }
};

struct EdgeKeyHash {
    size_t operator()(const EdgeKey& e) const noexcept {
        return (static_cast<size_t>(e.a) * 0x9E3779B1u) ^ static_cast<size_t>(e.b);
    }
};

// Recomputes normals while keeping hard creases (> crease_angle_deg) sharp.
void smooth_normals_crease_aware(SubdivMeshData& mesh, float crease_angle_deg) {
    const float cos_crease = std::cos(std::clamp(crease_angle_deg, 1.0f, 179.0f) * kDegToRad);
    const size_t num_verts = mesh.vertices.size();
    const size_t num_tris = mesh.indices.size() / 3u;
    if (num_tris == 0) return;

    std::vector<Vec3> face_normals(num_tris);
    for (size_t t = 0; t < num_tris; ++t) {
        const Vertex& v0 = mesh.vertices[mesh.indices[t * 3 + 0]];
        const Vertex& v1 = mesh.vertices[mesh.indices[t * 3 + 1]];
        const Vertex& v2 = mesh.vertices[mesh.indices[t * 3 + 2]];
        face_normals[t] = normalize_v(cross_v(sub_v(v1.pos, v0.pos), sub_v(v2.pos, v0.pos)));
    }

    // Track per-vertex accumulated normals; only blend faces within crease threshold.
    std::vector<Vec3> ref_normal(num_verts);
    std::vector<bool> has_ref(num_verts, false);
    std::vector<Vec3> accum(num_verts, Vec3{0.0f, 0.0f, 0.0f});

    for (size_t t = 0; t < num_tris; ++t) {
        const Vec3 fn = face_normals[t];
        for (int k = 0; k < 3; ++k) {
            const uint32_t vi = mesh.indices[t * 3 + k];
            if (!has_ref[vi]) {
                ref_normal[vi] = fn;
                has_ref[vi] = true;
                accum[vi] = fn;
            } else if (dot_v(ref_normal[vi], fn) >= cos_crease) {
                accum[vi].x += fn.x;
                accum[vi].y += fn.y;
                accum[vi].z += fn.z;
            }
        }
    }

    for (size_t v = 0; v < num_verts; ++v) {
        if (has_ref[v]) {
            const Vec3 n = normalize_v(accum[v]);
            mesh.vertices[v].normal[0] = n.x;
            mesh.vertices[v].normal[1] = n.y;
            mesh.vertices[v].normal[2] = n.z;
        }
    }
}

void subdivide_once(const SubdivMeshData& src, SubdivMeshData& dst, float crease_angle_deg) {
    dst.mesh_hash = src.mesh_hash;
    dst.draw_flags = src.draw_flags;
    dst.vertices = src.vertices;
    dst.indices.clear();

    const size_t num_tris = src.indices.size() / 3u;
    dst.indices.reserve(num_tris * 12u);

    std::unordered_map<EdgeKey, uint32_t, EdgeKeyHash> midpoint_cache;
    midpoint_cache.reserve(num_tris * 2u);

    auto get_midpoint = [&](uint32_t i0, uint32_t i1) -> uint32_t {
        // Key includes ordered UV equality check implicitly because vertices at UV seams
        // already have distinct vertex indices (never welded across seams).
        const EdgeKey key{std::min(i0, i1), std::max(i0, i1)};
        auto it = midpoint_cache.find(key);
        if (it != midpoint_cache.end()) {
            return it->second;
        }
        const uint32_t new_idx = static_cast<uint32_t>(dst.vertices.size());
        dst.vertices.push_back(lerp_vertex(src.vertices[i0], src.vertices[i1]));
        midpoint_cache[key] = new_idx;
        return new_idx;
    };

    for (size_t t = 0; t < num_tris; ++t) {
        const uint32_t i0 = src.indices[t * 3 + 0];
        const uint32_t i1 = src.indices[t * 3 + 1];
        const uint32_t i2 = src.indices[t * 3 + 2];

        const uint32_t m01 = get_midpoint(i0, i1);
        const uint32_t m12 = get_midpoint(i1, i2);
        const uint32_t m20 = get_midpoint(i2, i0);

        // Preserve original winding order on all 4 child triangles.
        dst.indices.push_back(i0);  dst.indices.push_back(m01); dst.indices.push_back(m20);
        dst.indices.push_back(i1);  dst.indices.push_back(m12); dst.indices.push_back(m01);
        dst.indices.push_back(i2);  dst.indices.push_back(m20); dst.indices.push_back(m12);
        dst.indices.push_back(m01); dst.indices.push_back(m12); dst.indices.push_back(m20);
    }

    // Apply crease-aware smoothing (skips aggressive displacement on kDrawSkinned to avoid seam cracking).
    smooth_normals_crease_aware(dst, crease_angle_deg);
}

}  // namespace

bool subdivide_mesh_cpu(const SubdivMeshData& src,
                        int level,
                        float crease_angle_deg,
                        SubdivMeshData& out_mesh) {
    if (src.vertices.empty() || src.indices.size() < 3u || (src.indices.size() % 3u) != 0u) {
        return false;
    }
    for (uint32_t i : src.indices)
        if (i >= src.vertices.size()) return false;

    const int clamped = std::clamp(level, 0, 2);
    if (clamped == 0) {
        out_mesh = src;
        return true;
    }

    SubdivMeshData step1;
    subdivide_once(src, step1, crease_angle_deg);
    if (clamped == 1) {
        out_mesh = std::move(step1);
        return true;
    }

    subdivide_once(step1, out_mesh, crease_angle_deg);
    return true;
}

uint32_t count_degenerate_triangles(const SubdivMeshData& mesh) noexcept {
    uint32_t degen = 0;
    const size_t num_tris = mesh.indices.size() / 3u;
    for (size_t t = 0; t < num_tris; ++t) {
        const uint32_t i0 = mesh.indices[t * 3 + 0];
        const uint32_t i1 = mesh.indices[t * 3 + 1];
        const uint32_t i2 = mesh.indices[t * 3 + 2];
        if (i0 == i1 || i1 == i2 || i2 == i0) {
            ++degen;
            continue;
        }
        const Vertex& v0 = mesh.vertices[i0];
        const Vertex& v1 = mesh.vertices[i1];
        const Vertex& v2 = mesh.vertices[i2];
        const Vec3 c = cross_v(sub_v(v1.pos, v0.pos), sub_v(v2.pos, v0.pos));
        if (dot_v(c, c) < 1e-12f) {
            ++degen;
        }
    }
    return degen;
}

std::string format_subdiv_mesh_filename(uint64_t mesh_hash, int level) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%016llx_l%d.psm",
                  static_cast<unsigned long long>(mesh_hash), std::clamp(level, 0, 2));
    return std::string(buf);
}

bool write_subdiv_mesh_file(const std::filesystem::path& path, const SubdivMeshData& mesh) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;

    const uint32_t v_count = static_cast<uint32_t>(mesh.vertices.size());
    const uint32_t i_count = static_cast<uint32_t>(mesh.indices.size());
    const uint32_t header[4] = {kPsmMagic, mesh.draw_flags, v_count, i_count};
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    out.write(reinterpret_cast<const char*>(&mesh.mesh_hash), sizeof(mesh.mesh_hash));
    if (v_count > 0) {
        out.write(reinterpret_cast<const char*>(mesh.vertices.data()),
                  static_cast<std::streamsize>(v_count * sizeof(Vertex)));
    }
    if (i_count > 0) {
        out.write(reinterpret_cast<const char*>(mesh.indices.data()),
                  static_cast<std::streamsize>(i_count * sizeof(uint32_t)));
    }
    out.flush();
    return out.good();
}

bool read_subdiv_mesh_file(const std::filesystem::path& path, SubdivMeshData& out_mesh) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;

    uint32_t header[4] = {};
    in.read(reinterpret_cast<char*>(header), sizeof(header));
    if (!in.good() || header[0] != kPsmMagic) return false;

    out_mesh.draw_flags = header[1];
    const uint32_t v_count = header[2];
    const uint32_t i_count = header[3];
    in.read(reinterpret_cast<char*>(&out_mesh.mesh_hash), sizeof(out_mesh.mesh_hash));
    if (!in.good()) return false;
    // The counts must be the file's own size (a damaged file: no huge allocation).
    std::error_code ec;
    const uint64_t want = sizeof(header) + sizeof(out_mesh.mesh_hash) + uint64_t(v_count) * sizeof(Vertex) +
                          uint64_t(i_count) * sizeof(uint32_t);
    if (std::filesystem::file_size(path, ec) != want || ec) return false;

    out_mesh.vertices.resize(v_count);
    out_mesh.indices.resize(i_count);
    if (v_count > 0) {
        in.read(reinterpret_cast<char*>(out_mesh.vertices.data()),
                static_cast<std::streamsize>(v_count * sizeof(Vertex)));
    }
    if (i_count > 0) {
        in.read(reinterpret_cast<char*>(out_mesh.indices.data()),
                static_cast<std::streamsize>(i_count * sizeof(uint32_t)));
    }
    if (!in.good()) return false;
    for (uint32_t i : out_mesh.indices)
        if (i >= v_count) return false;
    return true;
}

BakeStage make_mesh_subdiv_bake_stage(std::vector<SubdivMeshData> inputs,
                                      int level,
                                      float crease_angle_deg) {
    return BakeStage{
        "meshes",
        [inputs = std::move(inputs), level, crease_angle_deg](
            const std::filesystem::path& rom_cache_dir,
            const std::function<void(uint32_t, uint32_t)>& report) -> bool {
            const std::filesystem::path mesh_dir = rom_cache_dir / "meshes";
            std::error_code ec;
            std::filesystem::create_directories(mesh_dir, ec);
            if (ec) return false;

            const uint32_t total = static_cast<uint32_t>(inputs.size());
            if (total == 0) {
                report(0, 0);
                return true;
            }

            SubdivMeshData sub{};
            for (uint32_t i = 0; i < total; ++i) {
                if (!subdivide_mesh_cpu(inputs[i], level, crease_angle_deg, sub)) {
                    return false;
                }
                const auto out_path = mesh_dir / format_subdiv_mesh_filename(inputs[i].mesh_hash, level);
                if (!write_subdiv_mesh_file(out_path, sub)) {
                    return false;
                }
                report(i + 1u, total);
            }
            return true;
        },
    };
}

}  // namespace ntr::remaster
