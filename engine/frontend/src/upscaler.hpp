// Spatial upscalers (AMD FidelityFX FSR 1.0: EASU + RCAS; Snapdragon GSR 1: single pass) for GlPresenter.
// Pure C++ policy, constants, parsing and GLSL assembly live here alongside the GlUpscaler runtime
// helper (compiled when NTR_UPSCALER_NO_GL is not defined so unit tests need no GL headers).
#pragma once

#include <array>
#include <functional>
#include <string>
#include <string_view>

#include "layout.hpp"

namespace ntr {

enum class Upscaler {
    Off = 0,
    Fsr = 1,
    Gsr = 2,
    Count
};

constexpr int kUpscalerCount = int(Upscaler::Count);
constexpr int kUpscalerSharpnessDefault = 50;

const char* upscaler_name(Upscaler u);
const char* upscaler_key(Upscaler u);
const char* upscaler_help(Upscaler u, bool blocked_by_filter = false);
Upscaler parse_upscaler(std::string_view s);
int clamp_upscaler_sharpness(int v);

// Plain inputs to the "when does the upscaler run?" decision.
struct UpscalerInput {
    Upscaler mode = Upscaler::Off;
    int src_tex_w = 0;            // full GL_TEXTURE_2D_ARRAY width in texels
    int src_tex_h = 0;            // full GL_TEXTURE_2D_ARRAY height in texels
    float u0 = 0.0f;              // horizontal crop start (0..1)
    float v0 = 0.0f;              // vertical crop start (0..1)
    float u1 = 1.0f;              // horizontal crop end (0..1)
    float v1 = 1.0f;              // vertical crop end (0..1)
    float dst_w = 0.0f;           // target rect width in window pixels
    float dst_h = 0.0f;           // target rect height in window pixels
    bool software_frame = false;  // software renderer's 256 x 192 frame
    bool rounded = false;         // framed_screen / round_.alpha > 0
    bool offscreen = false;       // GlPresenter::offscreen_
    bool screen_filter_active = false;  // any ScreenFilter != None chosen
};

// Pure rule: true iff the upscaler should run for this draw.
bool should_run_upscaler(const UpscalerInput& in);

// Constants passed to FSR (EASU + RCAS) and GSR.
struct UpscalerConstants {
    // EASU uCon0: (cropW / dstW, cropH / dstH, 0.5 * cropW / dstW - 0.5, 0.5 * cropH / dstH - 0.5)
    float easu_con0[4] = {1.0f, 1.0f, 0.0f, 0.0f};
    // Inclusive texel clamp bounds in the source texture array layer: (x0, y0, x1, y1)
    int crop_bounds[4] = {0, 0, 0, 0};
    // Intermediate EASU texture size in pixels (rounded target size, >= 1)
    int dst_w = 1;
    int dst_h = 1;
    // RCAS sharpness constant: 0.0 when sharpness == 0, else exp2(-2 * (1 - sharpness / 100))
    float rcas_sharpness = 0.5f;
    // GSR edgeSharpness: linear map from 0..100% onto 1.0..2.0 (100% = 2.0)
    float gsr_sharpness = 1.5f;
};

UpscalerConstants compute_upscaler_constants(int src_tex_w, int src_tex_h, float u0, float v0, float u1, float v1,
                                             float dst_w, float dst_h, int sharpness_percent);

// Integer texel offset / coordinate helper used by GSR CPU verification tests.
struct UpscalerOffset {
    int dx = 0;
    int dy = 0;
};

// Returns the 12 texel offsets relative to `base = floor(vUV * cropSize - 0.5)` in GSR's
// textureGather replacement order: left.xyzw, right.xyzw, upDown.xy, upDown.zw.
std::array<UpscalerOffset, 12> gsr_gather_offsets();

// Mirrors GLSL `clamp(uCropBounds.xy + local_p, uCropBounds.xy, uCropBounds.zw)`.
UpscalerOffset clamp_to_crop_bounds(int local_x, int local_y, const int crop_bounds[4]);

// Complete GLSL sources for desktop GL 3.3 core (`es = false`) or GLSL ES 3.00 (`es = true`).
std::string upscaler_easu_vertex_glsl(bool es);
std::string upscaler_easu_fragment_glsl(bool es);
std::string upscaler_rcas_vertex_glsl(bool es);
std::string upscaler_rcas_fragment_glsl(bool es);
std::string upscaler_gsr_vertex_glsl(bool es);
std::string upscaler_gsr_fragment_glsl(bool es);

// OpenGL runtime helper owned by GlPresenter.
// Manages lazy shader compilation (log once on failure per upscaler, never black screen), FSR's one
// intermediate texture (freed when switched Off or to GSR), and full GL state save/restore.
class GlUpscaler {
public:
    void set(Upscaler mode, int sharpness_percent);
    Upscaler mode() const { return mode_; }
    int sharpness() const { return sharpness_; }

    // Frees FSR's intermediate texture and FBO (called when switched off or to GSR). Keeps compiled shaders.
    void release_textures();
    // Frees all GL resources (shaders, FBO, intermediate textures).
    void shutdown();
    // The context was lost (GlPresenter::recover): forgets every GL name without deleting any, since the new context may
    // give the same numbers to other objects. All is made again when next needed.
    void abandon();

    // Runs the selected upscaler (FSR two-pass or GSR single-pass) into the current framebuffer at `where`.
    // Returns true if drawn; returns false if skipped by policy or if the selected shader failed to
    // compile/link (caller then draws as today; the other upscaler remains usable). `draw_quad` draws `where` with
    // texture coordinates 0..1 (GlPresenter::quad, which owns the vertex buffer).
    bool draw(const Rect& where, float u0, float v0, float u1, float v1, int tex_w, int tex_h, int layer, int swap,
              bool software_frame, bool rounded, bool offscreen, bool screen_filter_active, int view_w, int view_h,
              float shift, float fade, const std::function<void()>& draw_quad);

private:
    bool ensure_fsr_programs();
    bool ensure_gsr_programs();
    unsigned ensure_intermediate(int w, int h);
    unsigned size_intermediate();  // (makes the texture inter_w_ x inter_h_)

    Upscaler mode_ = Upscaler::Off;
    int sharpness_ = kUpscalerSharpnessDefault;

    bool fsr_tried_ = false;
    bool fsr_failed_ = false;
    unsigned easu_prog_ = 0;
    int easu_u_tex_ = -1;
    int easu_u_layer_ = -1;
    int easu_u_swap_ = -1;
    int easu_u_con0_ = -1;
    int easu_u_crop_ = -1;

    unsigned rcas_prog_ = 0;
    int rcas_u_view_ = -1;
    int rcas_u_shift_ = -1;
    int rcas_u_tex_ = -1;
    int rcas_u_dst_size_ = -1;
    int rcas_u_sharpness_ = -1;
    int rcas_u_fade_ = -1;

    bool gsr_tried_ = false;
    bool gsr_failed_ = false;
    unsigned gsr_prog_ = 0;
    int gsr_u_view_ = -1;
    int gsr_u_shift_ = -1;
    int gsr_u_tex_ = -1;
    int gsr_u_layer_ = -1;
    int gsr_u_swap_ = -1;
    int gsr_u_crop_ = -1;
    int gsr_u_sharpness_ = -1;
    int gsr_u_fade_ = -1;

    unsigned fbo_ = 0;
    // One texture for all of a frame's draws, as large as the largest of them; each uses its lower left part. (The
    // screens can have different sizes and the shop's board draws small parts: a texture of each one's own size would
    // be made again several times a frame.) Every kRecentDraws it shrinks to what those draws needed: a window made
    // smaller, a phone turned.
    static constexpr int kRecentDraws = 600;
    unsigned inter_tex_ = 0;
    int inter_w_ = 0, inter_h_ = 0;
    int recent_w_ = 0, recent_h_ = 0, recent_ = 0;
};

}  // namespace ntr
