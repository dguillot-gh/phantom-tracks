// Implementation of 60 FPS gx_match Matrix Interpolation & Per-Object Motion Vectors (Phase 5).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "gx_interp.hpp"

#include <algorithm>
#include <cmath>

namespace ntr::remaster {

namespace {

inline float dot3(float ax, float ay, float az, float bx, float by, float bz) noexcept {
    return ax * bx + ay * by + az * bz;
}

inline void normalize3(float& x, float& y, float& z) noexcept {
    const float len = std::sqrt(x * x + y * y + z * z);
    if (len > 1e-6f) {
        const float inv = 1.0f / len;
        x *= inv;
        y *= inv;
        z *= inv;
    }
}

inline float dist_sq_translation(const Mat4& a, const Mat4& b) noexcept {
    const float dx = b.m[12] - a.m[12];
    const float dy = b.m[13] - a.m[13];
    const float dz = b.m[14] - a.m[14];
    return dx * dx + dy * dy + dz * dz;
}

inline void copy_scene_reuse(const CapturedScene& src, CapturedScene& dst) {
    dst.clear();
    dst.vertices.insert(dst.vertices.end(), src.vertices.begin(), src.vertices.end());
    dst.indices.insert(dst.indices.end(), src.indices.begin(), src.indices.end());
    dst.draw_calls.insert(dst.draw_calls.end(), src.draw_calls.begin(), src.draw_calls.end());
    dst.view = src.view;
    dst.projection = src.projection;
    dst.frame_serial = src.frame_serial;
    dst.game_id = src.game_id;
    dst.camera_valid = src.camera_valid;
    dst.capture_pass = src.capture_pass;
}

inline void project_origin_ndc(const Mat4& model,
                               const Mat4& view,
                               const Mat4& proj,
                               float& out_nx,
                               float& out_ny) noexcept {
    const float wx = model.m[12];
    const float wy = model.m[13];
    const float wz = model.m[14];

    const float vx = view.m[0] * wx + view.m[4] * wy + view.m[8] * wz + view.m[12];
    const float vy = view.m[1] * wx + view.m[5] * wy + view.m[9] * wz + view.m[13];
    const float vz = view.m[2] * wx + view.m[6] * wy + view.m[10] * wz + view.m[14];
    const float vw = view.m[3] * wx + view.m[7] * wy + view.m[11] * wz + view.m[15];

    const float cx = proj.m[0] * vx + proj.m[4] * vy + proj.m[8] * vz + proj.m[12] * vw;
    const float cy = proj.m[1] * vx + proj.m[5] * vy + proj.m[9] * vz + proj.m[13] * vw;
    const float cw = proj.m[3] * vx + proj.m[7] * vy + proj.m[11] * vz + proj.m[15] * vw;
    const float inv_w = (std::fabs(cw) > 1e-5f) ? (1.0f / cw) : 1.0f;
    out_nx = cx * inv_w;
    out_ny = cy * inv_w;
}

}  // namespace

Mat4 lerp_rigid_matrix(const Mat4& a, const Mat4& b, float alpha) noexcept {
    const float t = std::clamp(alpha, 0.0f, 1.0f);
    Mat4 out = Mat4::identity();

    // Linear blend of upper-left 3x3 followed by Gram-Schmidt orthonormalization.
    float c0x = a.m[0] + (b.m[0] - a.m[0]) * t;
    float c0y = a.m[1] + (b.m[1] - a.m[1]) * t;
    float c0z = a.m[2] + (b.m[2] - a.m[2]) * t;

    float c1x = a.m[4] + (b.m[4] - a.m[4]) * t;
    float c1y = a.m[5] + (b.m[5] - a.m[5]) * t;
    float c1z = a.m[6] + (b.m[6] - a.m[6]) * t;

    normalize3(c0x, c0y, c0z);
    const float d01 = dot3(c0x, c0y, c0z, c1x, c1y, c1z);
    c1x -= c0x * d01;
    c1y -= c0y * d01;
    c1z -= c0z * d01;
    normalize3(c1x, c1y, c1z);

    // c2 = c0 x c1
    const float c2x = c0y * c1z - c0z * c1y;
    const float c2y = c0z * c1x - c0x * c1z;
    const float c2z = c0x * c1y - c0y * c1x;

    out.m[0] = c0x; out.m[1] = c0y; out.m[2] = c0z;
    out.m[4] = c1x; out.m[5] = c1y; out.m[6] = c1z;
    out.m[8] = c2x; out.m[9] = c2y; out.m[10] = c2z;

    // Lerp translation.
    out.m[12] = a.m[12] + (b.m[12] - a.m[12]) * t;
    out.m[13] = a.m[13] + (b.m[13] - a.m[13]) * t;
    out.m[14] = a.m[14] + (b.m[14] - a.m[14]) * t;
    return out;
}

void GxInterpolator::reserve(size_t max_vertices, size_t max_indices, size_t max_draw_calls) {
    prev_.reserve(max_vertices, max_indices, max_draw_calls);
    curr_.reserve(max_vertices, max_indices, max_draw_calls);
    prev_sorted_.reserve(max_draw_calls);
    curr_sorted_.reserve(max_draw_calls);
    motion_vectors_.reserve(max_draw_calls);
}

void GxInterpolator::sortDrawKeys(const CapturedScene& scene, std::vector<IndexedKey>& out_sorted) {
    out_sorted.clear();
    const uint32_t n = static_cast<uint32_t>(scene.draw_calls.size());
    for (uint32_t i = 0; i < n; ++i) {
        const auto& key = scene.draw_calls[i].key;
        out_sorted.push_back(IndexedKey{key.mesh_hash, key.instance_idx, i});
    }
    std::sort(out_sorted.begin(), out_sorted.end());
}

void GxInterpolator::pushScene(const CapturedScene& scene) {
    if (!settings_.enhanced_60fps_interp) {
        return;
    }
    if (have_curr_) {
        copy_scene_reuse(curr_, prev_);
        prev_sorted_.clear();
        prev_sorted_.insert(prev_sorted_.end(), curr_sorted_.begin(), curr_sorted_.end());
        have_prev_ = true;
    }
    copy_scene_reuse(scene, curr_);
    sortDrawKeys(curr_, curr_sorted_);
    have_curr_ = true;
}

void GxInterpolator::flush() noexcept {
    prev_.clear();
    curr_.clear();
    prev_sorted_.clear();
    curr_sorted_.clear();
    motion_vectors_.clear();
    have_prev_ = false;
    have_curr_ = false;
}

bool GxInterpolator::detectCameraCut() const noexcept {
    if (!have_prev_ || !have_curr_) {
        return true;
    }

    // 1. Camera translation jump (> interp_cut_threshold).
    const float cam_dist_sq = dist_sq_translation(prev_.view, curr_.view);
    const float cut_sq = settings_.interp_cut_threshold * settings_.interp_cut_threshold;
    if (cam_dist_sq > cut_sq) {
        return true;
    }

    // 2. FOV / projection scale jump (> 0.15).
    const float fov_delta_x = std::fabs(curr_.projection.m[0] - prev_.projection.m[0]);
    const float fov_delta_y = std::fabs(curr_.projection.m[5] - prev_.projection.m[5]);
    if (fov_delta_x > settings_.fov_cut_threshold || fov_delta_y > settings_.fov_cut_threshold) {
        return true;
    }

    // 3. > 45% draw-count cliff.
    const size_t n_prev = prev_.draw_calls.size();
    const size_t n_curr = curr_.draw_calls.size();
    const size_t max_n = std::max(n_prev, n_curr);
    if (max_n > 0) {
        const size_t diff = (n_curr > n_prev) ? (n_curr - n_prev) : (n_prev - n_curr);
        if (static_cast<float>(diff) / static_cast<float>(max_n) > settings_.draw_cliff_ratio) {
            return true;
        }
    }

    return false;
}

void GxInterpolator::computeScreenVelocity(const Mat4& prev_m,
                                           const Mat4& curr_m,
                                           const Mat4& view,
                                           const Mat4& proj,
                                           float& out_vx,
                                           float& out_vy) noexcept {
    float px = 0.0f, py = 0.0f;
    float cx = 0.0f, cy = 0.0f;
    project_origin_ndc(prev_m, view, proj, px, py);
    project_origin_ndc(curr_m, view, proj, cx, cy);
    out_vx = (cx - px) * 0.5f;
    out_vy = (cy - py) * 0.5f;
}

bool GxInterpolator::buildInterpolatedScene(float alpha,
                                            CapturedScene& out_scene,
                                            Vec3& out_shadow_target) {
    // Classic mode fast path: 0.0 ms overhead.
    if (!settings_.enhanced_60fps_interp || !have_curr_) {
        return false;
    }

    const bool cut = detectCameraCut();
    const float eff_alpha = cut ? 1.0f : std::clamp(alpha, 0.0f, 1.0f);

    copy_scene_reuse(curr_, out_scene);
    motion_vectors_.clear();

    if (have_prev_ && !cut) {
        out_scene.view = lerp_rigid_matrix(prev_.view, curr_.view, eff_alpha);
    }

    // Interpolated camera focus point keeps Phase 2 directional shadow frustum moving at 60 FPS.
    out_shadow_target = Vec3{out_scene.view.m[12], out_scene.view.m[13], out_scene.view.m[14]};

    // O(N) sorted merge-join over prev_sorted_ and curr_sorted_.
    size_t ip = 0;
    size_t ic = 0;
    const size_t np = cut ? 0 : prev_sorted_.size();
    const size_t nc = curr_sorted_.size();

    while (ic < nc) {
        const auto& c_entry = curr_sorted_[ic];
        while (ip < np && prev_sorted_[ip] < c_entry) {
            ++ip;
        }

        auto& out_draw = out_scene.draw_calls[c_entry.draw_index];
        const auto& curr_draw = curr_.draw_calls[c_entry.draw_index];

        MotionVector mv{};
        mv.key = curr_draw.key;

        if (ip < np &&
            prev_sorted_[ip].mesh_hash == c_entry.mesh_hash &&
            prev_sorted_[ip].instance_idx == c_entry.instance_idx) {
            const auto& prev_draw = prev_.draw_calls[prev_sorted_[ip].draw_index];
            const float d2 = dist_sq_translation(prev_draw.model, curr_draw.model);
            if (d2 <= settings_.snap_dist_sq) {
                out_draw.model = lerp_rigid_matrix(prev_draw.model, curr_draw.model, eff_alpha);
                computeScreenVelocity(prev_draw.model, curr_draw.model,
                                      out_scene.view, out_scene.projection, mv.vx, mv.vy);
                mv.valid = true;
            } else {
                // Teleport guard: snap to curr_.
                out_draw.model = curr_draw.model;
                mv.valid = false;
            }
            ++ip;
        } else {
            // Unmatched/new mesh: snap to curr_ (alpha = 1.0f) to prevent ghosting.
            out_draw.model = curr_draw.model;
            mv.valid = false;
        }

        motion_vectors_.push_back(mv);
        ++ic;
    }

    return true;
}

void Host60HzPacer::reset() noexcept {
    awaiting_subframe_b_ = false;
    has_tick_time_ = false;
}

void Host60HzPacer::onPauseOrResume(GxInterpolator& interp) noexcept {
    interp.flush();
    reset();
}

void Host60HzPacer::notifyLogicTick30Hz() noexcept {
    has_tick_time_ = true;
    awaiting_subframe_b_ = true;
    tick_time_ = std::chrono::steady_clock::now();
}

Host60HzPacer::StepResult Host60HzPacer::poll(std::chrono::steady_clock::time_point now) noexcept {
    StepResult r{};
    if (!has_tick_time_) {
        return r;
    }
    if (awaiting_subframe_b_) {
        const double elapsed_ms =
            std::chrono::duration<double, std::milli>(now - tick_time_).count();
        if (elapsed_ms >= kSubFrameIntervalMs) {
            awaiting_subframe_b_ = false;
            r.should_present = true;
            r.alpha = 1.0f;
            r.is_subframe_b = true;
            return r;
        }
        return r;
    }
    return r;
}

}  // namespace ntr::remaster
