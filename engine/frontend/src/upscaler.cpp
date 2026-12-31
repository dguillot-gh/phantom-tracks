#include "upscaler.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "tr.hpp"
#include "upscaler_glsl.hpp"
#ifndef NTR_UPSCALER_NO_GL
#include "frontend/glad/glad.h"
#endif

namespace ntr {

const char* upscaler_name(Upscaler u) {
    switch (u) {
        case Upscaler::Off: return tr_c("Off", "Apagado");
        case Upscaler::Fsr: return "FSR";
        case Upscaler::Gsr: return "GSR";
        default: return "?";
    }
}

const char* upscaler_key(Upscaler u) {
    switch (u) {
        case Upscaler::Off: return "off";
        case Upscaler::Fsr: return "fsr";
        case Upscaler::Gsr: return "gsr";
        default: return "off";
    }
}

const char* upscaler_help(Upscaler u, bool blocked_by_filter) {
    if (blocked_by_filter) {
        return tr_c("Paused while a Screen filter is active. Set Screen filter to None to use the upscaler.",
                    "En pausa mientras haya un filtro de pantalla activo. Pon el filtro en Ninguno para usar el escalador.");
    }
    switch (u) {
        case Upscaler::Off:
            return tr_c("Makes a picture drawn at a low Resolution sharper when it fills a big screen. On a phone try GSR, on a PC FSR.",
                        "Hace más nítida una imagen de baja Resolución al llenar una pantalla grande. En un teléfono prueba GSR, en un PC FSR.");
        case Upscaler::Fsr:
            return tr_c("AMD FSR 1: the smoothest edges. Costs a PC very little, but slows a phone down: use GSR there.",
                        "AMD FSR 1: los bordes más suaves. A un PC le cuesta muy poco, pero hace más lento un teléfono: usa GSR ahí.");
        case Upscaler::Gsr:
            return tr_c("Snapdragon GSR 1: nearly the same picture as FSR for much less work. The one for phones.",
                        "Snapdragon GSR 1: casi la misma imagen que FSR con mucho menos trabajo. La opción para teléfonos.");
        default: return "";
    }
}

Upscaler parse_upscaler(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    if (!s.empty() && s.front() == '-') return Upscaler::Off;
    std::string k;
    k.reserve(s.size());
    for (unsigned char c : s) {
        if (std::isalnum(c)) k += char(std::tolower(c));
    }
    if (k == "fsr" || k == "fsr1" || k == "1") return Upscaler::Fsr;
    if (k == "gsr" || k == "gsr1" || k == "sgsr" || k == "sgsr1" || k == "2") return Upscaler::Gsr;
    return Upscaler::Off;
}

int clamp_upscaler_sharpness(int v) { return std::clamp(v, 0, 100); }

bool should_run_upscaler(const UpscalerInput& in) {
    if (in.mode == Upscaler::Off) return false;
    if (in.software_frame) return false;
    if (in.src_tex_w <= 256 && in.src_tex_h <= 192) return false;
    if (in.src_tex_w <= 0 || in.src_tex_h <= 0) return false;
    if (in.rounded) return false;
    if (in.offscreen) return false;
    if (in.screen_filter_active) return false;
    const float span_u = std::abs(in.u1 - in.u0);
    const float span_v = std::abs(in.v1 - in.v0);
    const float vis_w = float(in.src_tex_w) * span_u;
    const float vis_h = float(in.src_tex_h) * span_v;
    if (vis_w < 1.0f || vis_h < 1.0f) return false;
    if (in.dst_w <= vis_w || in.dst_h <= vis_h) return false;
    return true;
}

UpscalerConstants compute_upscaler_constants(int src_tex_w, int src_tex_h, float u0, float v0, float u1, float v1,
                                             float dst_w, float dst_h, int sharpness_percent) {
    UpscalerConstants c{};
    const int tw = std::max(1, src_tex_w);
    const int th = std::max(1, src_tex_h);
    const float lo_u = std::clamp(std::min(u0, u1), 0.0f, 1.0f);
    const float hi_u = std::clamp(std::max(u0, u1), 0.0f, 1.0f);
    const float lo_v = std::clamp(std::min(v0, v1), 0.0f, 1.0f);
    const float hi_v = std::clamp(std::max(v0, v1), 0.0f, 1.0f);

    const int x0 = std::clamp(int(std::floor(lo_u * float(tw) + 0.001f)), 0, tw - 1);
    const int y0 = std::clamp(int(std::floor(lo_v * float(th) + 0.001f)), 0, th - 1);
    const int crop_w = std::clamp(int(std::lround((hi_u - lo_u) * float(tw))), 1, tw - x0);
    const int crop_h = std::clamp(int(std::lround((hi_v - lo_v) * float(th))), 1, th - y0);

    const int out_w = std::max(1, int(std::lround(dst_w)));
    const int out_h = std::max(1, int(std::lround(dst_h)));

    const float sx = float(crop_w) / float(out_w);
    const float sy = float(crop_h) / float(out_h);
    c.easu_con0[0] = sx;
    c.easu_con0[1] = sy;
    c.easu_con0[2] = 0.5f * sx - 0.5f;
    c.easu_con0[3] = 0.5f * sy - 0.5f;

    c.crop_bounds[0] = x0;
    c.crop_bounds[1] = y0;
    c.crop_bounds[2] = x0 + crop_w - 1;
    c.crop_bounds[3] = y0 + crop_h - 1;

    c.dst_w = out_w;
    c.dst_h = out_h;

    const int s = clamp_upscaler_sharpness(sharpness_percent);
    if (s <= 0) {
        c.rcas_sharpness = 0.0f;
    } else {
        const float stops = 2.0f * (1.0f - float(s) / 100.0f);
        c.rcas_sharpness = std::exp2(-stops);
    }
    c.gsr_sharpness = 1.0f + float(s) / 100.0f;
    return c;
}

std::array<UpscalerOffset, 12> gsr_gather_offsets() {
    // textureGather returns x = (0,1), y = (1,1), z = (1,0), w = (0,0),
    // as offsets from the lower left texel of the 2 x 2 block.
    constexpr auto gather_at = [](int lx, int ly) {
        return std::array<UpscalerOffset, 4>{{
            {lx + 0, ly + 1},  // x
            {lx + 1, ly + 1},  // y
            {lx + 1, ly + 0},  // z
            {lx + 0, ly + 0},  // w
        }};
    };
    const auto left = gather_at(-1, 0);
    const auto right = gather_at(1, 0);
    const auto up = gather_at(0, -1);    // .wz
    const auto down = gather_at(0, 1);   // .yx
    return {{
        left[0], left[1], left[2], left[3],
        right[0], right[1], right[2], right[3],
        up[3], up[2],
        down[1], down[0],
    }};
}

UpscalerOffset clamp_to_crop_bounds(int local_x, int local_y, const int crop_bounds[4]) {
    const int tx = std::clamp(crop_bounds[0] + local_x, crop_bounds[0], crop_bounds[2]);
    const int ty = std::clamp(crop_bounds[1] + local_y, crop_bounds[1], crop_bounds[3]);
    return {tx, ty};
}

std::string upscaler_easu_vertex_glsl(bool es) {
    return std::string(es ? detail::kUpscalerGlHeaderEs : detail::kUpscalerGlHeaderDesktop) + detail::kUpscalerEasuVert;
}

std::string upscaler_easu_fragment_glsl(bool es) {
    return std::string(es ? detail::kUpscalerGlHeaderEs : detail::kUpscalerGlHeaderDesktop) + detail::kUpscalerEasuFrag;
}

std::string upscaler_rcas_vertex_glsl(bool es) {
    return std::string(es ? detail::kUpscalerGlHeaderEs : detail::kUpscalerGlHeaderDesktop) + detail::kUpscalerRcasVert;
}

std::string upscaler_rcas_fragment_glsl(bool es) {
    return std::string(es ? detail::kUpscalerGlHeaderEs : detail::kUpscalerGlHeaderDesktop) + detail::kUpscalerRcasFrag;
}

std::string upscaler_gsr_vertex_glsl(bool es) {
    return std::string(es ? detail::kUpscalerGlHeaderEs : detail::kUpscalerGlHeaderDesktop) + detail::kUpscalerRcasVert;
}

std::string upscaler_gsr_fragment_glsl(bool es) {
    return std::string(es ? detail::kUpscalerGlHeaderEs : detail::kUpscalerGlHeaderDesktop) + detail::kUpscalerGsrFrag;
}

#ifdef NTR_UPSCALER_NO_GL

void GlUpscaler::set(Upscaler mode, int sharpness_percent) {
    mode_ = mode;
    sharpness_ = clamp_upscaler_sharpness(sharpness_percent);
}
void GlUpscaler::release_textures() {}
void GlUpscaler::shutdown() {}
void GlUpscaler::abandon() {}
bool GlUpscaler::ensure_fsr_programs() { return false; }
bool GlUpscaler::ensure_gsr_programs() { return false; }
unsigned GlUpscaler::ensure_intermediate(int, int) { return 0; }
bool GlUpscaler::draw(const Rect&, float, float, float, float, int, int, int, int, bool, bool, bool, bool, int, int,
                      float, float, const std::function<void()>&) {
    return false;
}

#else

namespace {

#ifdef __ANDROID__
constexpr bool kUpscalerEs = true;
#else
constexpr bool kUpscalerEs = false;
#endif

unsigned compile_upscaler_shader(GLenum type, const std::string& src, const char* tag) {
    const unsigned s = glCreateShader(type);
    const char* ptr = src.c_str();
    glShaderSource(s, 1, &ptr, nullptr);
    glCompileShader(s);
    int ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "upscaler: compile %s failed: %s\n", tag, log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

unsigned link_upscaler_program(const std::string& vs_src, const std::string& fs_src, const char* tag) {
    const unsigned vs = compile_upscaler_shader(GL_VERTEX_SHADER, vs_src, tag);
    const unsigned fs = vs ? compile_upscaler_shader(GL_FRAGMENT_SHADER, fs_src, tag) : 0;
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    const unsigned prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    int ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512] = {};
        glGetProgramInfoLog(prog, sizeof log, nullptr, log);
        std::fprintf(stderr, "upscaler: link %s failed: %s\n", tag, log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

}  // namespace

void GlUpscaler::set(Upscaler mode, int sharpness_percent) {
    mode_ = mode;
    sharpness_ = clamp_upscaler_sharpness(sharpness_percent);
    if (mode_ != Upscaler::Fsr) release_textures();
}

void GlUpscaler::release_textures() {
    if (inter_tex_) glDeleteTextures(1, &inter_tex_);
    inter_tex_ = 0, inter_w_ = inter_h_ = 0;
    if (fbo_) {
        glDeleteFramebuffers(1, &fbo_);
        fbo_ = 0;
    }
}

void GlUpscaler::shutdown() {
    release_textures();
    if (easu_prog_) glDeleteProgram(easu_prog_);
    if (rcas_prog_) glDeleteProgram(rcas_prog_);
    if (gsr_prog_) glDeleteProgram(gsr_prog_);
    easu_prog_ = 0;
    rcas_prog_ = 0;
    gsr_prog_ = 0;
    fsr_tried_ = false;
    fsr_failed_ = false;
    gsr_tried_ = false;
    gsr_failed_ = false;
}

void GlUpscaler::abandon() {
    inter_tex_ = 0, inter_w_ = inter_h_ = 0;
    fbo_ = 0;
    easu_prog_ = rcas_prog_ = gsr_prog_ = 0;
    fsr_tried_ = fsr_failed_ = false;
    gsr_tried_ = gsr_failed_ = false;
}

bool GlUpscaler::ensure_fsr_programs() {
    if (fsr_tried_) return !fsr_failed_;
    fsr_tried_ = true;

    easu_prog_ = link_upscaler_program(upscaler_easu_vertex_glsl(kUpscalerEs),
                                       upscaler_easu_fragment_glsl(kUpscalerEs), "fsr_easu");
    rcas_prog_ = easu_prog_ ? link_upscaler_program(upscaler_rcas_vertex_glsl(kUpscalerEs),
                                                    upscaler_rcas_fragment_glsl(kUpscalerEs), "fsr_rcas")
                            : 0;
    if (!easu_prog_ || !rcas_prog_) {
        if (easu_prog_) glDeleteProgram(easu_prog_), easu_prog_ = 0;
        if (rcas_prog_) glDeleteProgram(rcas_prog_), rcas_prog_ = 0;
        fsr_failed_ = true;
        return false;
    }

    easu_u_tex_ = glGetUniformLocation(easu_prog_, "uTex");
    easu_u_layer_ = glGetUniformLocation(easu_prog_, "uLayer");
    easu_u_swap_ = glGetUniformLocation(easu_prog_, "uSwap");
    easu_u_con0_ = glGetUniformLocation(easu_prog_, "uCon0");
    easu_u_crop_ = glGetUniformLocation(easu_prog_, "uCropBounds");

    rcas_u_view_ = glGetUniformLocation(rcas_prog_, "uView");
    rcas_u_shift_ = glGetUniformLocation(rcas_prog_, "uShift");
    rcas_u_tex_ = glGetUniformLocation(rcas_prog_, "uEasuTex");
    rcas_u_dst_size_ = glGetUniformLocation(rcas_prog_, "uDstSize");
    rcas_u_sharpness_ = glGetUniformLocation(rcas_prog_, "uSharpness");
    rcas_u_fade_ = glGetUniformLocation(rcas_prog_, "uFade");
    return true;
}

bool GlUpscaler::ensure_gsr_programs() {
    if (gsr_tried_) return !gsr_failed_;
    gsr_tried_ = true;

    gsr_prog_ = link_upscaler_program(upscaler_gsr_vertex_glsl(kUpscalerEs),
                                      upscaler_gsr_fragment_glsl(kUpscalerEs), "gsr1");
    if (!gsr_prog_) {
        gsr_failed_ = true;
        return false;
    }

    gsr_u_view_ = glGetUniformLocation(gsr_prog_, "uView");
    gsr_u_shift_ = glGetUniformLocation(gsr_prog_, "uShift");
    gsr_u_tex_ = glGetUniformLocation(gsr_prog_, "uTex");
    gsr_u_layer_ = glGetUniformLocation(gsr_prog_, "uLayer");
    gsr_u_swap_ = glGetUniformLocation(gsr_prog_, "uSwap");
    gsr_u_crop_ = glGetUniformLocation(gsr_prog_, "uCropBounds");
    gsr_u_sharpness_ = glGetUniformLocation(gsr_prog_, "uSharpness");
    gsr_u_fade_ = glGetUniformLocation(gsr_prog_, "uFade");
    return true;
}

unsigned GlUpscaler::ensure_intermediate(int w, int h) {
    recent_w_ = std::max(recent_w_, w), recent_h_ = std::max(recent_h_, h);
    if (++recent_ >= kRecentDraws) {
        const bool smaller = recent_w_ < inter_w_ || recent_h_ < inter_h_;
        if (smaller) inter_w_ = recent_w_, inter_h_ = recent_h_;  // (this draw's w and h are among them)
        recent_ = recent_w_ = recent_h_ = 0;
        if (smaller) return size_intermediate();
    }
    if (inter_tex_ && w <= inter_w_ && h <= inter_h_) return inter_tex_;
    inter_w_ = std::max(w, inter_w_), inter_h_ = std::max(h, inter_h_);
    return size_intermediate();
}

unsigned GlUpscaler::size_intermediate() {
    if (!inter_tex_) glGenTextures(1, &inter_tex_);
    glBindTexture(GL_TEXTURE_2D, inter_tex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, inter_w_, inter_h_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return inter_tex_;
}

bool GlUpscaler::draw(const Rect& where, float u0, float v0, float u1, float v1, int tex_w, int tex_h, int layer,
                      int swap, bool software_frame, bool rounded, bool offscreen, bool screen_filter_active,
                      int view_w, int view_h, float shift, float fade,
                      const std::function<void()>& draw_quad) {
    if (screen_filter_active) {
        release_textures();
        return false;
    }
    UpscalerInput in{};
    in.mode = mode_;
    in.src_tex_w = tex_w;
    in.src_tex_h = tex_h;
    in.u0 = u0;
    in.v0 = v0;
    in.u1 = u1;
    in.v1 = v1;
    in.dst_w = where.w;
    in.dst_h = where.h;
    in.software_frame = software_frame;
    in.rounded = rounded;
    in.offscreen = offscreen;
    in.screen_filter_active = screen_filter_active;
    if (!should_run_upscaler(in)) return false;

    const UpscalerConstants con =
        compute_upscaler_constants(tex_w, tex_h, u0, v0, u1, v1, where.w, where.h, sharpness_);

    // Single-pass Snapdragon GSR 1: directly into the current framebuffer at `where`.
    if (mode_ == Upscaler::Gsr) {
        if (!ensure_gsr_programs()) return false;

        GLint prev_prog = 0;
        GLint prev_active_tex = GL_TEXTURE0;
        GLint prev_tex_arr = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active_tex);
        glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &prev_tex_arr);
        const GLboolean prev_blend = glIsEnabled(GL_BLEND);

        glDisable(GL_BLEND);
        glUseProgram(gsr_prog_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D_ARRAY, unsigned(prev_tex_arr));
        glUniform2f(gsr_u_view_, float(view_w), float(view_h));
        glUniform1f(gsr_u_shift_, shift);
        glUniform1i(gsr_u_tex_, 0);
        glUniform1i(gsr_u_layer_, layer);
        glUniform1i(gsr_u_swap_, swap);
        glUniform4iv(gsr_u_crop_, 1, con.crop_bounds);
        glUniform1f(gsr_u_sharpness_, con.gsr_sharpness);
        glUniform1f(gsr_u_fade_, fade);

        draw_quad();

        glBindTexture(GL_TEXTURE_2D_ARRAY, unsigned(prev_tex_arr));
        glActiveTexture(unsigned(prev_active_tex));
        glUseProgram(unsigned(prev_prog));
        if (prev_blend) glEnable(GL_BLEND);
        else glDisable(GL_BLEND);
        return true;
    }

    if (!ensure_fsr_programs()) return false;

    // Save GL state touched by the two-pass FSR pipeline.
    GLint prev_fbo = 0;
    GLint prev_vp[4] = {0, 0, 0, 0};
    GLint prev_prog = 0;
    GLint prev_active_tex = GL_TEXTURE0;
    GLint prev_tex_2d = 0;
    GLint prev_tex_arr = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active_tex);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex_2d);
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &prev_tex_arr);
    const GLboolean prev_blend = glIsEnabled(GL_BLEND);
    const GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);

    glActiveTexture(GL_TEXTURE0);
    const unsigned inter_tex = ensure_intermediate(con.dst_w, con.dst_h);
    if (!fbo_) glGenFramebuffers(1, &fbo_);

    // Pass 1: EASU into intermediate FBO (target's size).
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, inter_tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glBindFramebuffer(GL_FRAMEBUFFER, unsigned(prev_fbo));
        glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
        glBindTexture(GL_TEXTURE_2D, unsigned(prev_tex_2d));
        glBindTexture(GL_TEXTURE_2D_ARRAY, unsigned(prev_tex_arr));
        glActiveTexture(unsigned(prev_active_tex));
        glUseProgram(unsigned(prev_prog));
        if (prev_blend) glEnable(GL_BLEND);
        else glDisable(GL_BLEND);
        if (prev_scissor) glEnable(GL_SCISSOR_TEST);
        else glDisable(GL_SCISSOR_TEST);
        return false;
    }

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, con.dst_w, con.dst_h);

    glUseProgram(easu_prog_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, unsigned(prev_tex_arr));
    glUniform1i(easu_u_tex_, 0);
    glUniform1i(easu_u_layer_, layer);
    glUniform1i(easu_u_swap_, swap);
    glUniform4fv(easu_u_con0_, 1, con.easu_con0);
    glUniform4iv(easu_u_crop_, 1, con.crop_bounds);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // Pass 2: RCAS from intermediate texture into the caller's framebuffer at `where`.
    glBindFramebuffer(GL_FRAMEBUFFER, unsigned(prev_fbo));
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST);

    glUseProgram(rcas_prog_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, inter_tex);
    glUniform2f(rcas_u_view_, float(view_w), float(view_h));
    glUniform1f(rcas_u_shift_, shift);
    glUniform1i(rcas_u_tex_, 0);
    glUniform2i(rcas_u_dst_size_, con.dst_w, con.dst_h);
    glUniform1f(rcas_u_sharpness_, con.rcas_sharpness);
    glUniform1f(rcas_u_fade_, fade);

    draw_quad();

    // Restore all modified GL state (GlPresenter expects blending on and program_ in use).
    glBindTexture(GL_TEXTURE_2D, unsigned(prev_tex_2d));
    glBindTexture(GL_TEXTURE_2D_ARRAY, unsigned(prev_tex_arr));
    glActiveTexture(unsigned(prev_active_tex));
    glUseProgram(unsigned(prev_prog));
    if (prev_blend) glEnable(GL_BLEND);
    else glDisable(GL_BLEND);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST);
    else glDisable(GL_SCISSOR_TEST);
    return true;
}

#endif

}  // namespace ntr
