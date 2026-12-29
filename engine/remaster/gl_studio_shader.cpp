#include "gl_studio_shader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#if !defined(PHANTOM_TRACKS_NO_GL_HEADERS)
#  include "OpenGLSupport.h"
#endif

namespace remaster {

#if !defined(PHANTOM_TRACKS_NO_GL_HEADERS)
namespace {

GLuint compile_studio_stage(GLenum type, const char* src, std::string& out_log) {
    GLuint sh = glCreateShader(type);
    if (!sh) {
        out_log = "glCreateShader failed";
        return 0;
    }
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        glGetShaderInfoLog(sh, sizeof(buf), nullptr, buf);
        out_log = format_studio_driver_log(buf);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

}  // namespace
#endif

GlStudioShader::~GlStudioShader() {
    unload();
}

bool GlStudioShader::load_pack(const StudioLookPack& pack, StudioDialect dialect) {
    if (program_ != 0 && active_id_ == pack.meta.id && active_hash_ == pack.content_hash) {
        last_error_.clear();
        return true;
    }

    StudioValidationResult val = validate_studio_shader_sources(pack.common_glsl, pack.post_frag);
    if (!val.ok) {
        // Preserve any previously compiled good program on reload failure!
        last_error_ = val.error;
        return false;
    }

    const std::string frag_src = assemble_studio_fragment_shader(val, dialect);

#if defined(PHANTOM_TRACKS_NO_GL_HEADERS)
    (void)frag_src;
    last_error_.clear();
    return false;
#else
    std::string log;
    GLuint vs = compile_studio_stage(GL_VERTEX_SHADER, studio_vertex_shader_source(dialect), log);
    if (!vs) {
        last_error_ = "vertex: " + log;
        return false;
    }
    GLuint fs = compile_studio_stage(GL_FRAGMENT_SHADER, frag_src.c_str(), log);
    if (!fs) {
        glDeleteShader(vs);
        last_error_ = log;
        return false;
    }

    GLuint new_prog = glCreateProgram();
    glAttachShader(new_prog, vs);
    glAttachShader(new_prog, fs);
    glLinkProgram(new_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(new_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        glGetProgramInfoLog(new_prog, sizeof(buf), nullptr, buf);
        last_error_ = format_studio_driver_log(buf);
        glDeleteProgram(new_prog);
        return false;
    }

    // Swap in the newly compiled program only after link succeeds.
    if (program_ != 0) {
        glDeleteProgram(static_cast<GLuint>(program_));
    }
    if (vao_ == 0) {
        GLuint v = 0;
        glGenVertexArrays(1, &v);
        vao_ = static_cast<std::uint32_t>(v);
    }

    program_ = static_cast<std::uint32_t>(new_prog);
    active_id_ = pack.meta.id;
    active_hash_ = pack.content_hash;
    active_needs_depth_ = pack.meta.needs_depth;
    last_error_.clear();

    loc_scene_     = glGetUniformLocation(new_prog, "u_pt_scene");
    loc_depth_     = glGetUniformLocation(new_prog, "u_pt_depth");
    loc_has_depth_ = glGetUniformLocation(new_prog, "u_pt_has_depth");
    loc_pixel_     = glGetUniformLocation(new_prog, "u_pt_pixel");
    loc_time_      = glGetUniformLocation(new_prog, "u_pt_time");
    loc_day_time_  = glGetUniformLocation(new_prog, "u_pt_day_time");
    loc_intensity_ = glGetUniformLocation(new_prog, "u_pt_intensity");
    return true;
#endif
}

void GlStudioShader::unload() {
#if !defined(PHANTOM_TRACKS_NO_GL_HEADERS)
    if (vao_ != 0) {
        GLuint v = static_cast<GLuint>(vao_);
        glDeleteVertexArrays(1, &v);
        vao_ = 0;
    }
    if (program_ != 0) {
        glDeleteProgram(static_cast<GLuint>(program_));
        program_ = 0;
    }
#else
    vao_ = 0;
    program_ = 0;
#endif
    active_id_.clear();
    active_hash_ = 0;
    active_needs_depth_ = false;
    last_error_.clear();
    loc_scene_ = loc_depth_ = loc_has_depth_ = loc_pixel_ = -1;
    loc_time_ = loc_day_time_ = loc_intensity_ = -1;
}

bool GlStudioShader::apply(std::uint32_t src_color_tex,
                           std::uint32_t depth_tex,
                           int width,
                           int height,
                           float emulated_time_sec,
                           float day_time_01,
                           float intensity) {
    if (program_ == 0 || src_color_tex == 0 || width <= 0 || height <= 0 ||
        !std::isfinite(intensity) || intensity <= 1e-5f) {
        skipped_last_frame_ = true;
        return false;
    }

#if defined(PHANTOM_TRACKS_NO_GL_HEADERS)
    (void)depth_tex;
    (void)emulated_time_sec;
    (void)day_time_01;
    skipped_last_frame_ = true;
    return false;
#else
    GLint prev_prog = 0;
    GLint prev_vao = 0;
    GLint prev_active_tex = 0;
    GLboolean prev_depth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prev_blend = glIsEnabled(GL_BLEND);
    GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active_tex);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, width, height);

    glUseProgram(static_cast<GLuint>(program_));
    glBindVertexArray(static_cast<GLuint>(vao_));

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(src_color_tex));
    if (loc_scene_ >= 0) glUniform1i(loc_scene_, 0);

    const int has_depth = (depth_tex != 0) ? 1 : 0;
    if (has_depth) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(depth_tex));
    }
    if (loc_depth_ >= 0)     glUniform1i(loc_depth_, 1);
    if (loc_has_depth_ >= 0) glUniform1i(loc_has_depth_, has_depth);
    if (loc_pixel_ >= 0)     glUniform2f(loc_pixel_, 1.0f / static_cast<float>(width),
                                         1.0f / static_cast<float>(height));
    if (loc_time_ >= 0)      glUniform1f(loc_time_, std::isfinite(emulated_time_sec) ? emulated_time_sec : 0.0f);
    if (loc_day_time_ >= 0)  glUniform1f(loc_day_time_, std::clamp(day_time_01, 0.0f, 1.0f));
    if (loc_intensity_ >= 0) glUniform1f(loc_intensity_, std::clamp(intensity, 0.0f, 1.0f));

    glDrawArrays(GL_TRIANGLES, 0, 3);

    glActiveTexture(static_cast<GLenum>(prev_active_tex));
    glBindVertexArray(static_cast<GLuint>(prev_vao));
    glUseProgram(static_cast<GLuint>(prev_prog));
    if (prev_depth)   glEnable(GL_DEPTH_TEST);
    if (prev_blend)   glEnable(GL_BLEND);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST);

    ++draw_count_;
    skipped_last_frame_ = false;
    return true;
#endif
}

}  // namespace remaster
