// Backend-agnostic 3D scene capture and submission interface for the remaster stack.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "remaster_types.hpp"

namespace ntr::remaster {

// Classification flags attached to each captured draw call.
enum class DrawFlags : uint32_t {
    None        = 0u,
    Opaque      = 1u << 0,
    Translucent = 1u << 1,
    Billboard   = 1u << 2,
    BlobShadow  = 1u << 3,
    Skinned     = 1u << 4,
};

constexpr uint32_t operator|(DrawFlags a, DrawFlags b) noexcept {
    return static_cast<uint32_t>(a) | static_cast<uint32_t>(b);
}
constexpr uint32_t operator|(uint32_t a, DrawFlags b) noexcept {
    return a | static_cast<uint32_t>(b);
}
constexpr uint32_t operator&(uint32_t a, DrawFlags b) noexcept {
    return a & static_cast<uint32_t>(b);
}
constexpr bool has_flag(uint32_t mask, DrawFlags f) noexcept {
    return (mask & static_cast<uint32_t>(f)) != 0u;
}

struct CapturedDrawCall {
    DrawCallKey key{};
    TextureKey texture{};
    Mat4 model = Mat4::identity();
    uint32_t first_vertex = 0;
    uint32_t vertex_count = 0;
    uint32_t first_index = 0;
    uint32_t index_count = 0;
    uint32_t flags = static_cast<uint32_t>(DrawFlags::None);
    uint32_t polygon_attr = 0;
    int32_t layer_hint = 0;
};

// Flat, reusable per-frame scene buffer.
// Calling clear() resets sizes to 0 while keeping backing capacities intact so steady-state
// capture performs zero per-frame heap allocations.
struct CapturedScene {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<CapturedDrawCall> draw_calls;

    Mat4 view = Mat4::identity();
    Mat4 projection = Mat4::identity();
    uint64_t frame_serial = 0;
    GameId game_id = GameId::Unknown;
    bool camera_valid = false;
    bool capture_pass = false;

    void reserve(size_t max_vertices, size_t max_indices, size_t max_draw_calls) {
        vertices.reserve(max_vertices);
        indices.reserve(max_indices);
        draw_calls.reserve(max_draw_calls);
    }

    void clear() noexcept {
        vertices.clear();
        indices.clear();
        draw_calls.clear();
        view = Mat4::identity();
        projection = Mat4::identity();
        frame_serial = 0;
        game_id = GameId::Unknown;
        camera_valid = false;
        capture_pass = false;
    }

    bool empty() const noexcept { return draw_calls.empty(); }
};

struct CameraOverride {
    bool active = false;
    Mat4 view = Mat4::identity();
    Mat4 projection = Mat4::identity();
};

// Abstracts capturing a 3D frame from the emulation backend and submitting a remastered scene.
class IRenderSceneCapture {
public:
    virtual ~IRenderSceneCapture() = default;

    // Captures the latest 3D frame into `out_scene`, reusing its flat vector capacities.
    // Returns false when disabled (Classic mode) or no new scene is available.
    virtual bool captureFrame(CapturedScene& out_scene) = 0;

    // Applies or clears an external camera override for the remastered pass.
    virtual void setCameraOverride(const CameraOverride& override_cam) = 0;

    // Submits a remastered scene back to the backend/presenter.
    // Returns false when disabled or unsupported.
    virtual bool submitRemasteredScene(const CapturedScene& scene) = 0;
};

}  // namespace ntr::remaster
