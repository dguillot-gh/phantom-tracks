#pragma once

#include "color_grade.hpp"

#include <cstdint>

namespace remaster {

// Single-pass post-3D colour grade renderer (OpenGL 3.3 Core & OpenGL ES 3.2).
//
// Integration seam:
//   Call `apply(...)` inside FfccPost3DHook (runtime.cpp:1560), immediately after
//   lighting, glow, and depth of field and BEFORE black bars / 2D UI / menus.
//   Also call `apply(...)` in `render_between` so interpolated frames match.
//
// Zero-overhead invariant:
//   When `is_neutral(params)` is true, `apply(...)` returns immediately without
//   issuing a single OpenGL call, and does not increment `draw_count()`.
//   `was_skipped_last_frame()` returns true for unit-test verification.
class GlColorGrade {
public:
    GlColorGrade() = default;
    ~GlColorGrade();

    GlColorGrade(const GlColorGrade&) = delete;
    GlColorGrade& operator=(const GlColorGrade&) = delete;

    // Compiles shaders (GL 3.3 Core or GLES 3.2) and creates an empty VAO.
    // Call lazily only when grading is actually enabled (never when Off).
    bool init(bool is_gles);
    void shutdown();

    bool is_initialized() const noexcept { return program_ != 0; }

    // Runs the single fullscreen-triangle pass reading `src_color_tex` into the
    // currently bound FBO viewport `(0, 0, width, height)`.
    //
    // Returns false and issues ZERO GL calls if `is_neutral(params)` is true.
    // If `src_color_tex == 0` or `width <= 0` or `height <= 0`, returns false with zero GL calls.
    bool apply(std::uint32_t src_color_tex,
               int width,
               int height,
               const ColorGradeParams& params,
               bool is_gles);

    // Instrumentation for "Setting Off: not one GL call more than now" test.
    std::uint64_t draw_count() const noexcept { return draw_count_; }
    bool was_skipped_last_frame() const noexcept { return skipped_last_frame_; }
    void reset_counters() noexcept {
        draw_count_ = 0;
        skipped_last_frame_ = true;
    }

    // Exposed shader sources for offline verification (e.g. check_gles_shaders.py).
    static const char* vertex_shader_source(bool is_gles) noexcept;
    static const char* fragment_shader_source(bool is_gles) noexcept;

private:
    std::uint32_t program_ = 0;
    std::uint32_t vao_ = 0;

    int loc_scene_      = -1;
    int loc_grade_a_    = -1;  // (exposure, contrast, highlights, shadows)
    int loc_grade_b_    = -1;  // (saturation, hue_shift_rad, warmth, 0.0)

    std::uint64_t draw_count_ = 0;
    bool skipped_last_frame_ = true;
};

}  // namespace remaster
