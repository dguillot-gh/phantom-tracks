// Cinema effects on the finished 3D picture, before engine A composites it with its 2D (so dialogue text and the HUD
// stay on top): black bars above and below, and a depth of field focused on what is in the middle of the picture
// (OpenGL renderer: it needs the depth buffer). Run from the 3D renderers' end (FfccPost3DHook, third_party/CMakeLists.txt).
#pragma once

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "color_grade.hpp"
#include "gl_color_grade.hpp"
#include "gl_studio_shader.hpp"

namespace ntr {

class GlCinema {
public:
    GlCinema() = default;
    GlCinema(const GlCinema&) = delete;
    GlCinema& operator=(const GlCinema&) = delete;
    ~GlCinema();  // needs the GL context current

    // 0 off, 1 in cutscenes (the game's HUD gone), 2 always.
    int bars_mode = 0, dof_mode = 0;

    // Once per emulated frame: moves the bars and the blur towards what they should be (in or out over half a
    // second). True while they change: the 3D must be drawn again even if the game's scene did not change.
    bool frame(bool cutscene);
    bool active() const {
        return bars_ > 0 || dof_ > 0 || !::remaster::is_neutral(grade_params_) ||
               (studio_shader_.is_active() && studio_intensity_ > 1e-5f);
    }

    // Stage 1: PT Shader Studio user pass (runs on raw 3D picture before built-in grade, DoF, and bars).
    bool load_studio_pack(const ::remaster::StudioLookPack& pack);
    void unload_studio_pack();
    void set_studio_intensity(float intensity) { studio_intensity_ = intensity; }
    void set_studio_clock(float emulated_time_sec, float day_time_01) {
        emulated_time_sec_ = emulated_time_sec;
        day_time_01_ = day_time_01;
    }
    const std::string& studio_last_error() const { return studio_shader_.last_error(); }
    bool studio_active() const { return studio_shader_.is_active(); }
    bool studio_needs_depth() const { return studio_shader_.active_needs_depth(); }

    // Stage 2: Built-in Colour Grade (composed day/night + player look).
    void set_color_grade(const ::remaster::ColorGradeParams& params) { grade_params_ = params; }
    const ::remaster::ColorGradeParams& color_grade() const { return grade_params_; }
    bool has_color_grade() const { return !::remaster::is_neutral(grade_params_); }

    // The hook: the 3D picture in `color` (its depth in `depth`, or 0), `w` x `h` pixels.
    // Exact 4-stage order: 1) User Studio Shader, 2) Colour Grade, 3) Depth of Field, 4) Cinema Bars.
    void post(unsigned color, unsigned depth, int w, int h, int scale);
    // The GL context was made again (another renderer): its objects are gone, make them again when next needed.
    void forget() {
        program_ = tile_program_ = focus_program_ = vao_ = fb_ = copy_fb_ = copy_tex_ = tile_tex_ = 0;
        ping_tex_ = pong_tex_ = 0;
        focus_tex_[0] = focus_tex_[1] = focus_tex_[2] = 0;
        w_ = h_ = tile_w_ = tile_h_ = 0, failed_ = false, focus_fresh_ = true;
        color_grade_.shutdown();
        studio_shader_.unload();
    }
    // Where the depth of field focuses, in the picture's 0-1 (y down): its middle a little low by default. `x`, `y`:
    // the point shown (the debug views); `target_x`, `target_y`: where the depth in focus is taken. `mix`: while the
    // target changes, how far the depth in focus is from the one it had then to the target's (1: the target's);
    // `transition`: a new value starts a change.
    void set_focus_point(float x, float y, float target_x, float target_y, float mix, int transition) {
        focus_x_ = x, focus_y_ = y, target_x_ = target_x, target_y_ = target_y, focus_mix_ = mix;
        focus_transition_ = transition;
    }
    // ST_DOF_DEBUG: the debug views (1-5) instead of the picture; and the objects the focus considered, drawn on them.
    static int debug_view();
    // (Each u, v on the picture and its kind: 0 an object it saw, 1 a candidate, 2 the one chosen.)
    void set_focus_spots(std::vector<std::array<float, 3>> s) { spots_ = std::move(s); }

private:
    void release();
    bool ensure(int w, int h, int tile);

    float bars_ = 0, dof_ = 0;  // 0 to 1: how far in
    unsigned program_ = 0, vao_ = 0, fb_ = 0, copy_fb_ = 0, copy_tex_ = 0;
    unsigned tile_program_ = 0, tile_tex_ = 0;  // the foreground's largest blur, a tile a pixel
    unsigned focus_program_ = 0, focus_tex_[3] = {0, 0, 0};  // the depth in focus: this frame's, the last one's, and
                                                             // the one when the target last changed
    int focus_cur_ = 0;
    bool focus_fresh_ = true;  // no depth in focus from the frame before: take the one there
    int w_ = 0, h_ = 0, tile_w_ = 0, tile_h_ = 0;
    float focus_x_ = 0.5f, focus_y_ = 0.55f, target_x_ = 0.5f, target_y_ = 0.55f, focus_mix_ = 1;
    int focus_transition_ = 0, transition_seen_ = 0;
    std::vector<std::array<float, 3>> spots_;
    bool failed_ = false;
    unsigned ping_tex_ = 0, pong_tex_ = 0;
    ::remaster::ColorGradeParams grade_params_{};
    ::remaster::GlColorGrade color_grade_;
    ::remaster::GlStudioShader studio_shader_;
    float studio_intensity_ = 0.0f;
    float emulated_time_sec_ = 0.0f;
    float day_time_01_ = 0.5f;
};

}  // namespace ntr
