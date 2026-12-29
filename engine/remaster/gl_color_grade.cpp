#include "gl_color_grade.hpp"

#include <cmath>
#include <cstdio>

#if !defined(PHANTOM_TRACKS_NO_GL_HEADERS)
#  include "OpenGLSupport.h"
#endif

namespace remaster {

namespace {

#if !defined(PHANTOM_TRACKS_NO_GL_HEADERS)
constexpr float kPi = 3.14159265358979323846f;
#endif

constexpr const char* kVertGl33 = R"GLSL(#version 330 core
out vec2 v_uv;
void main() {
    float x = float((gl_VertexID & 1) << 2) - 1.0;
    float y = float((gl_VertexID & 2) << 1) - 1.0;
    v_uv = vec2(x * 0.5 + 0.5, y * 0.5 + 0.5);
    gl_Position = vec4(x, y, 0.0, 1.0);
}
)GLSL";

constexpr const char* kVertGles32 = R"GLSL(#version 320 es
precision highp float;
out vec2 v_uv;
void main() {
    // Avoid bit-shift quirks on older Adreno drivers by using float arithmetic
    vec2 pos = vec2(
        (gl_VertexID == 1) ? 3.0 : -1.0,
        (gl_VertexID == 2) ? 3.0 : -1.0
    );
    v_uv = pos * 0.5 + 0.5;
    gl_Position = vec4(pos, 0.0, 1.0);
}
)GLSL";

constexpr const char* kFragGl33 = R"GLSL(#version 330 core
in vec2 v_uv;
layout(location = 0) out vec4 frag_color;

uniform sampler2D u_scene;
uniform vec4 u_grade_a; // x=exposure, y=contrast, z=highlights, w=shadows
uniform vec4 u_grade_b; // x=saturation, y=hue_shift_rad, z=warmth, w=unused

void main() {
    vec4 src = texture(u_scene, v_uv);
    vec3 c = src.rgb;

    float exposure   = u_grade_a.x;
    float contrast   = u_grade_a.y;
    float highlights = u_grade_a.z;
    float shadows    = u_grade_a.w;
    float saturation = u_grade_b.x;
    float hue_rad    = u_grade_b.y;
    float warmth     = u_grade_b.z;

    // 1. Exposure
    c *= exposure;

    // 2. Warmth
    c *= vec3(1.0 + 0.14 * warmth, 1.0 + 0.02 * warmth, 1.0 - 0.14 * warmth);
    c = clamp(c, 0.0, 1.0);

    // 3. Shadows & Highlights (Rec.709 luma masks)
    const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);
    float luma_tone = dot(c, kLuma);
    float shadow_w = 1.0 - smoothstep(0.0, 0.55, luma_tone);
    float highlight_w = smoothstep(0.45, 1.0, luma_tone);
    float sh = shadows * 0.25 * shadow_w;
    float hi = highlights * 0.25 * highlight_w;
    c += sh * (vec3(1.0) - c) + hi * c;

    // 4. Contrast around 0.5 pivot
    float c_factor = 1.0 + contrast * 0.5;
    c = vec3(0.5) + (c - vec3(0.5)) * c_factor;

    // 5. Saturation (Rec.709 luminance mix)
    float luma_sat = dot(c, kLuma);
    c = mix(vec3(luma_sat), c, saturation);

    // 6. Hue shift (Rodrigues rotation around (1,1,1)/sqrt(3))
    if (abs(hue_rad) > 1e-6) {
        const float kInvSqrt3 = 0.57735026918962576;
        float cos_a = cos(hue_rad);
        float sin_a = sin(hue_rad);
        float k_dot_v = (c.r + c.g + c.b) * kInvSqrt3;
        vec3 k_cross_v = vec3(c.b - c.g, c.r - c.b, c.g - c.r) * kInvSqrt3;
        c = c * cos_a + k_cross_v * sin_a + vec3(kInvSqrt3) * k_dot_v * (1.0 - cos_a);
    }

    // 7. Clamp to [0, 1]
    frag_color = vec4(clamp(c, 0.0, 1.0), src.a);
}
)GLSL";

constexpr const char* kFragGles32 = R"GLSL(#version 320 es
precision highp float;

in vec2 v_uv;
layout(location = 0) out vec4 frag_color;

uniform sampler2D u_scene;
uniform vec4 u_grade_a; // x=exposure, y=contrast, z=highlights, w=shadows
uniform vec4 u_grade_b; // x=saturation, y=hue_shift_rad, z=warmth, w=unused

void main() {
    vec4 src = texture(u_scene, v_uv);
    vec3 c = src.rgb;

    float exposure   = u_grade_a.x;
    float contrast   = u_grade_a.y;
    float highlights = u_grade_a.z;
    float shadows    = u_grade_a.w;
    float saturation = u_grade_b.x;
    float hue_rad    = u_grade_b.y;
    float warmth     = u_grade_b.z;

    // 1. Exposure
    c *= exposure;

    // 2. Warmth
    c *= vec3(1.0 + 0.14 * warmth, 1.0 + 0.02 * warmth, 1.0 - 0.14 * warmth);
    c = clamp(c, 0.0, 1.0);

    // 3. Shadows & Highlights (Rec.709 luma masks)
    const vec3 kLuma = vec3(0.2126, 0.7152, 0.0722);
    float luma_tone = dot(c, kLuma);
    float shadow_w = 1.0 - smoothstep(0.0, 0.55, luma_tone);
    float highlight_w = smoothstep(0.45, 1.0, luma_tone);
    float sh = shadows * 0.25 * shadow_w;
    float hi = highlights * 0.25 * highlight_w;
    c += sh * (vec3(1.0) - c) + hi * c;

    // 4. Contrast around 0.5 pivot
    float c_factor = 1.0 + contrast * 0.5;
    c = vec3(0.5) + (c - vec3(0.5)) * c_factor;

    // 5. Saturation (Rec.709 luminance mix)
    float luma_sat = dot(c, kLuma);
    c = mix(vec3(luma_sat), c, saturation);

    // 6. Hue shift (Rodrigues rotation around (1,1,1)/sqrt(3))
    if (abs(hue_rad) > 1e-6) {
        const float kInvSqrt3 = 0.57735026918962576;
        float cos_a = cos(hue_rad);
        float sin_a = sin(hue_rad);
        float k_dot_v = (c.r + c.g + c.b) * kInvSqrt3;
        vec3 k_cross_v = vec3(c.b - c.g, c.r - c.b, c.g - c.r) * kInvSqrt3;
        c = c * cos_a + k_cross_v * sin_a + vec3(kInvSqrt3) * k_dot_v * (1.0 - cos_a);
    }

    // 7. Clamp to [0, 1]
    frag_color = vec4(clamp(c, 0.0, 1.0), src.a);
}
)GLSL";

#if !defined(PHANTOM_TRACKS_NO_GL_HEADERS)
GLuint compile_shader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    if (!sh) return 0;
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[color_grade] shader compile failed: %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}
#endif

}  // namespace

const char* GlColorGrade::vertex_shader_source(bool is_gles) noexcept {
    return is_gles ? kVertGles32 : kVertGl33;
}

const char* GlColorGrade::fragment_shader_source(bool is_gles) noexcept {
    return is_gles ? kFragGles32 : kFragGl33;
}

GlColorGrade::~GlColorGrade() {
    shutdown();
}

bool GlColorGrade::init(bool is_gles) {
#if defined(PHANTOM_TRACKS_NO_GL_HEADERS)
    (void)is_gles;
    return false;
#else
    if (program_ != 0) return true;

    GLuint vs = compile_shader(GL_VERTEX_SHADER, vertex_shader_source(is_gles));
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fragment_shader_source(is_gles));
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[color_grade] program link failed: %s\n", log);
        glDeleteProgram(prog);
        return false;
    }

    glGenVertexArrays(1, &vao_);
    program_ = static_cast<std::uint32_t>(prog);
    loc_scene_   = glGetUniformLocation(prog, "u_scene");
    loc_grade_a_ = glGetUniformLocation(prog, "u_grade_a");
    loc_grade_b_ = glGetUniformLocation(prog, "u_grade_b");
    return true;
#endif
}

void GlColorGrade::shutdown() {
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
    loc_scene_ = -1;
    loc_grade_a_ = -1;
    loc_grade_b_ = -1;
}

bool GlColorGrade::apply(std::uint32_t src_color_tex,
                         int width,
                         int height,
                         const ColorGradeParams& raw_params,
                         bool is_gles) {
    // Hard zero-GL-call bypass whenever neutral or invalid target.
    if (is_neutral(raw_params) || src_color_tex == 0 || width <= 0 || height <= 0) {
        skipped_last_frame_ = true;
        return false;
    }

#if defined(PHANTOM_TRACKS_NO_GL_HEADERS)
    (void)is_gles;
    skipped_last_frame_ = true;
    return false;
#else
    if (program_ == 0 && !init(is_gles)) {
        skipped_last_frame_ = true;
        return false;
    }

    const ColorGradeParams p = clamp_grade(raw_params);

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
    if (loc_grade_a_ >= 0) {
        glUniform4f(loc_grade_a_, p.exposure, p.contrast, p.highlights, p.shadows);
    }
    if (loc_grade_b_ >= 0) {
        const float hue_rad = p.hue_shift * (kPi / 180.0f);
        glUniform4f(loc_grade_b_, p.saturation, hue_rad, p.warmth, 0.0f);
    }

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
