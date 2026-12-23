// Backend-agnostic core types for the Phantom Tracks remaster stack.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>

namespace ntr::remaster {

// Active game supported by Phantom Tracks.
enum class GameId : uint8_t {
    Unknown = 0,
    PH = 1,  // The Legend of Zelda: Phantom Hourglass
    ST = 2,  // The Legend of Zelda: Spirit Tracks
};

inline constexpr const char* game_id_code(GameId id) noexcept {
    switch (id) {
        case GameId::PH: return "ph";
        case GameId::ST: return "st";
        default: return "unknown";
    }
}

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr bool operator==(const Vec3& o) const noexcept {
        return x == o.x && y == o.y && z == o.z;
    }
};

// Column-major 4x4 transformation matrix.
struct Mat4 {
    float m[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };

    static constexpr Mat4 identity() noexcept { return Mat4{}; }

    bool operator==(const Mat4& o) const noexcept {
        return std::memcmp(m, o.m, sizeof(m)) == 0;
    }
};

// Backend-agnostic vertex layout for captured and remastered 3D geometry.
struct Vertex {
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float normal[3] = {0.0f, 1.0f, 0.0f};
    float uv[2] = {0.0f, 0.0f};
    uint8_t color[4] = {255, 255, 255, 255};
};

// Unique identifier for a decoded DS texture/palette pair.
struct TextureKey {
    GameId game_id = GameId::Unknown;
    uint64_t tex_hash = 0;
    uint64_t pal_hash = 0;

    constexpr bool operator==(const TextureKey& o) const noexcept {
        return game_id == o.game_id && tex_hash == o.tex_hash && pal_hash == o.pal_hash;
    }
};

struct TextureKeyHash {
    size_t operator()(const TextureKey& k) const noexcept {
        uint64_t h = static_cast<uint64_t>(k.game_id) * 0x9E3779B97F4A7C15ULL;
        h ^= k.tex_hash + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
        h ^= k.pal_hash + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
        return static_cast<size_t>(h);
    }
};

// Unique identifier for a submitted draw call instance within a frame.
struct DrawCallKey {
    uint64_t mesh_hash = 0;
    uint32_t instance_idx = 0;

    constexpr bool operator==(const DrawCallKey& o) const noexcept {
        return mesh_hash == o.mesh_hash && instance_idx == o.instance_idx;
    }
};

struct DrawCallKeyHash {
    size_t operator()(const DrawCallKey& k) const noexcept {
        uint64_t h = k.mesh_hash;
        h ^= static_cast<uint64_t>(k.instance_idx) + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
        return static_cast<size_t>(h);
    }
};

// Remaster configuration snapshot. Every Enhanced toggle MUST default to OFF (false / Classic / 0)
// so Classic mode incurs 0.0 ms overhead and never triggers first-boot ROM baking.
struct RemasterConfig {
    // Phase 1: HD Texture / Asset Replacement
    bool hd_textures = false;
    int texture_pack_mode = 0;  // 0 = Classic, 1 = Enhanced

    // Phase 2: Remastered Lighting / Shadows / Post-FX
    bool enhanced_lighting = false;
    int shadow_mode = 0;  // 0 = Classic
    bool post_fx = false;

    // Phase 3: Geometry / Material / Mesh Replacement
    bool hd_meshes = false;
    bool smooth_normals = false;

    // Phase 4: Camera / Presentation / HUD
    bool enhanced_camera = false;
    bool hud_remaster = false;

    // Phase 5: Audio / Extras
    bool enhanced_audio = false;

    constexpr bool any_requires_rom_cache() const noexcept {
        return hd_textures || texture_pack_mode != 0 || hd_meshes || hud_remaster;
    }

    constexpr bool any_enhanced_active() const noexcept {
        return hd_textures || texture_pack_mode != 0 || enhanced_lighting || shadow_mode != 0 ||
               post_fx || hd_meshes || smooth_normals || enhanced_camera || hud_remaster ||
               enhanced_audio;
    }
};

}  // namespace ntr::remaster
