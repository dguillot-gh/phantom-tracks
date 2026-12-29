#pragma once

#include "studio_look_packs.hpp"
#include "studio_shader_validator.hpp"

#include <cstdint>
#include <string>

namespace remaster {

// Stage-1 post-3D user-shader pass inside GlCinema::post (before built-in colour grade,
// DoF, and cinema bars, per PT-SHADER-STUDIO-DESIGN-2026-12-28 Section 2).
//
// Invariants:
//   - Compiles ONLY at load/selection or when a rescan detects a changed content_hash;
//     NEVER compiles mid-frame.
//   - If a rescan reload fails, the previously compiled good program stays active, and
//     `last_error()` holds the mapped `file:line: message` diagnostic for the menu help line.
//   - When inactive (Off) or intensity <= 0, `apply(...)` issues ZERO OpenGL calls.
class GlStudioShader {
public:
    GlStudioShader() = default;
    ~GlStudioShader();

    GlStudioShader(const GlStudioShader&) = delete;
    GlStudioShader& operator=(const GlStudioShader&) = delete;

    // Validates and compiles a StudioLookPack. If the pack has the same id & content_hash
    // as the currently active program, returns true immediately without recompiling.
    // On failure, preserves any previously compiled good program and populates `last_error()`.
    bool load_pack(const StudioLookPack& pack, StudioDialect dialect);

    // Disables the studio stage and releases the active GL program.
    void unload();

    bool is_active() const noexcept { return program_ != 0; }
    const std::string& active_id() const noexcept { return active_id_; }
    const std::string& last_error() const noexcept { return last_error_; }
    bool active_needs_depth() const noexcept { return active_needs_depth_; }

    // Runs the user shader stage over `src_color_tex` (and optional `depth_tex`, or 0).
    // `emulated_time_sec`: emulated frames / 60.0 (freezes on pause).
    // `day_time_01`:       time of day in [0, 1) from DS clock / DayClock.
    // `intensity`:         [0, 1] host mix factor.
    // Returns false with ZERO GL calls when inactive or intensity <= 1e-5f.
    bool apply(std::uint32_t src_color_tex,
               std::uint32_t depth_tex,
               int width,
               int height,
               float emulated_time_sec,
               float day_time_01,
               float intensity);

    std::uint64_t draw_count() const noexcept { return draw_count_; }
    bool was_skipped_last_frame() const noexcept { return skipped_last_frame_; }
    void reset_counters() noexcept {
        draw_count_ = 0;
        skipped_last_frame_ = true;
    }

private:
    std::uint32_t program_ = 0;
    std::uint32_t vao_ = 0;
    std::string active_id_;
    std::uint64_t active_hash_ = 0;
    bool active_needs_depth_ = false;
    std::string last_error_;

    int loc_scene_     = -1;
    int loc_depth_     = -1;
    int loc_has_depth_ = -1;
    int loc_pixel_     = -1;
    int loc_time_      = -1;
    int loc_day_time_  = -1;
    int loc_intensity_ = -1;

    std::uint64_t draw_count_ = 0;
    bool skipped_last_frame_ = true;
};

}  // namespace remaster
