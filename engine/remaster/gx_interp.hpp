// 60 FPS gx_match Matrix Interpolation, Per-Object Motion Vectors, and Host 60 Hz Pacer (Phase 5).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "i_render_scene_capture.hpp"
#include "remaster_types.hpp"

namespace ntr::remaster {

struct InterpSettings {
    bool enhanced_60fps_interp = false;  // Default OFF (0.0 ms Classic overhead)
    float interp_cut_threshold = 4.0f;   // Camera eye jump threshold (world units)
    float fov_cut_threshold = 0.15f;     // Projection FOV/scale jump threshold
    float draw_cliff_ratio = 0.45f;    // > 45% draw-count cliff triggers snap
    float snap_dist_sq = 4.0f;           // Per-object teleport guard (squared distance)
};

// Per-object screen-space velocity fed into Phase 2 MXAO / Post-FX temporal stability.
struct MotionVector {
    DrawCallKey key{};
    float vx = 0.0f;
    float vy = 0.0f;
    bool valid = false;
};

// Matrix interpolation: lerp translation, Gram-Schmidt rotation, and the axes' lengths (scale) blended and kept.
// alpha 0 / 1 return `a` / `b` exactly; sheared or mirrored-between matrices are blended element by element.
Mat4 lerp_rigid_matrix(const Mat4& a, const Mat4& b, float alpha) noexcept;

// A camera's eye in the world (view = [R | -R eye], R orthonormal). Its translation as loaded is not the eye: that moves
// with every turn, by the eye's distance from the world's origin (see gx_match.hpp camera_cut).
Vec3 view_eye(const Mat4& view) noexcept;
// A camera between two: the eye in a straight line, the rotation blended.
Mat4 lerp_view_matrix(const Mat4& a, const Mat4& b, float alpha) noexcept;

// Double-buffered 60 FPS matrix interpolator with O(N) sorted merge-join and zero per-frame
// steady-state heap allocations.
class GxInterpolator {
public:
    GxInterpolator() = default;

    void setSettings(const InterpSettings& settings) noexcept { settings_ = settings; }
    const InterpSettings& settings() const noexcept { return settings_; }

    void reserve(size_t max_vertices, size_t max_indices, size_t max_draw_calls);

    // Shifts curr_ -> prev_ and copies `scene` into curr_ (reusing capacities, sorting keys in place).
    void pushScene(const CapturedScene& scene);

    // Flushes prev_/curr_ snapshots (required on Android pause/resume, room transitions, warps).
    void flush() noexcept;

    bool hasPair() const noexcept { return have_prev_ && have_curr_; }
    bool detectCameraCut() const noexcept;

    // Executes O(N) sorted merge-join interpolation into `out_scene`.
    // Outputs the interpolated camera's eye (world space) into `out_shadow_target` for 60 FPS shadow tracking.
    // Returns false in Classic mode (enhanced_60fps_interp == false) or when no scene is present.
    bool buildInterpolatedScene(float alpha,
                                CapturedScene& out_scene,
                                Vec3& out_shadow_target);

    const std::vector<MotionVector>& motionVectors() const noexcept { return motion_vectors_; }

    // Diagnostic pointers/capacities for zero-allocation verification tests.
    size_t prevSortedCapacity() const noexcept { return prev_sorted_.capacity(); }
    size_t currSortedCapacity() const noexcept { return curr_sorted_.capacity(); }
    size_t motionVectorsCapacity() const noexcept { return motion_vectors_.capacity(); }

private:
    struct IndexedKey {
        uint64_t mesh_hash = 0;
        uint32_t instance_idx = 0;
        uint32_t draw_index = 0;

        bool operator<(const IndexedKey& o) const noexcept {
            if (mesh_hash != o.mesh_hash) return mesh_hash < o.mesh_hash;
            return instance_idx < o.instance_idx;
        }
    };

    static void sortDrawKeys(const CapturedScene& scene, std::vector<IndexedKey>& out_sorted);
    static void computeScreenVelocity(const Mat4& prev_m,
                                      const Mat4& curr_m,
                                      const Mat4& view,
                                      const Mat4& proj,
                                      float& out_vx,
                                      float& out_vy) noexcept;

    InterpSettings settings_{};
    CapturedScene prev_{};
    CapturedScene curr_{};
    bool have_prev_ = false;
    bool have_curr_ = false;

    std::vector<IndexedKey> prev_sorted_;
    std::vector<IndexedKey> curr_sorted_;
    std::vector<MotionVector> motion_vectors_;
};

// Host 60 Hz pacing state machine (30 Hz game logic stays locked):
//   - Sub-frame A (30 Hz tick):       alpha = 0.5f
//   - Sub-frame B (~16.67 ms later):  alpha = 1.0f, then advance to next 30 Hz tick.
// Safe on 60/120/144/240 Hz monitors and Steam Deck via std::chrono::steady_clock.
class Host60HzPacer {
public:
    static constexpr double kSubFrameIntervalMs = 16.6666667;

    struct StepResult {
        bool should_present = false;
        float alpha = 1.0f;
        bool is_subframe_b = false;
    };

    void reset() noexcept;
    void onPauseOrResume(GxInterpolator& interp) noexcept;
    void notifyLogicTick30Hz() noexcept;
    StepResult poll(std::chrono::steady_clock::time_point now) noexcept;

private:
    bool awaiting_subframe_b_ = false;
    bool has_tick_time_ = false;
    std::chrono::steady_clock::time_point tick_time_{};
};

}  // namespace ntr::remaster
