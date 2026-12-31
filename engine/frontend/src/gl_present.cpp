#include "gl_present.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "continue_capture.hpp"
#include "font8x8_basic.h"
#include "font8x8_ext_latin.h"
#include "frontend/glad/glad.h"  // (melonDS's GL loader, which the runtime's GPU renderer uses too)
#include "hd_layout.hpp"
#include "screen_filter_glsl.hpp"
#include "stb_truetype.h"
#include "ui_text.hpp"
#if defined(__ANDROID__) || defined(NTR_GLES_TEST)
#include "gles_compat.hpp"
#ifdef __ANDROID__
#include <EGL/egl.h>
#endif
#endif

namespace ntr {
namespace {

// The shaders' first lines: desktop GLSL 3.30, or GLSL ES 3.00 on the phone.
#ifdef __ANDROID__
constexpr bool kEs = true;
const char* kHeader = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp sampler2DArray;\n";
#else
constexpr bool kEs = false;
const char* kHeader = "#version 330 core\n";
#endif

const char* kVertex = R"(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
uniform vec2 uView;
uniform float uShift;
out vec2 vUV;
out vec2 vPos;
void main() {
    vUV = aUV;
    vPos = aPos;
    gl_Position = vec4(aPos.x / uView.x * 2.0 - 1.0, 1.0 - (aPos.y + uShift) / uView.y * 2.0, 0.0, 1.0);
}
)";

// uMode 0: a DS screen (a layer of the screens' array texture); 1: a filled box; 2: text (the font's coverage);
// 3: a box with rounded corners (uRect x, y, w, h in window pixels, uRadius; uBorder > 0: its outline only), its edge
// smoothed; 4: a picture (uImage, RGBA), uColor.a over its own alpha; 5: a layer job's picture (Frame::layer) or a
// CPU-made one (image()), its alpha kept, times uColor; 6: soft shadow around uRect (x0, y0, x1, y1), reach uRadius;
// 7: a ROM sprite (uImage, RGBA): in its colours (alpha uBorder), or as a silhouette in uColor (uRadius > 0.5).
// 9: a DS screen (as 0) with rounded corners (uRect, uRadius) at uColor.a.
// 8: a wide picture's bare sides (continue_sides): where uTex shows only the backdrop beyond the scene's own edge, that
// edge's colours carried on, toward uColor. uRect: the edge from the left (0..1), a DS pixel across, a DS pixel down.
// uSwap: the texture holds the software renderer's BGRA bytes uploaded as RGBA (ES has no GL_BGRA uploads).
const char* kFragment = R"(
in vec2 vUV;
in vec2 vPos;
out vec4 oColor;
uniform int uMode;
uniform sampler2DArray uTex;
uniform sampler2D uFont;
uniform sampler2D uImage;
uniform float uLayer;
uniform vec4 uColor;
uniform int uSwap;
uniform vec4 uRect;
uniform float uRadius;
uniform float uBorder;
uniform float uFade;
uniform vec2 uView;  // (the vertex shader's: window size, for uMode 6's gl_FragCoord flip)
// uMode 8's backdrop, a on the left and b on the right: as it is, as the floor's haze darkens it, or with a fish's white
// jet over it.
vec3 bluer(vec3 a, vec3 b) { return b.b > a.b + 0.02 && b.r < 0.75 * b.b ? b : a; }
bool is_backdrop(vec3 c, vec3 a, vec3 b) {
    float ka = dot(c, a) / max(dot(a, a), 0.0001), kb = dot(c, b) / max(dot(b, b), 0.0001);
    vec3 w = vec3(1.0) - a;
    float kw = dot(c - a, w) / max(dot(w, w), 0.0001);
    return min(distance(c, a), distance(c, b)) <= 0.04 || (ka > 0.6 && ka < 1.0 && distance(c, a * ka) < 0.05) ||
           (kb > 0.6 && kb < 1.0 && distance(c, b * kb) < 0.05) ||
           (kw > 0.0 && kw < 0.8 && distance(c, a + w * kw) < 0.06);
}
// (a whole column of it: most of the heights looked at, since the HUD or a fish may be over one)
bool bare_column(float x, vec3 a, vec3 b) {
    int n = 0;
    for (int i = 0; i < 5; i++) n += is_backdrop(texture(uTex, vec3(x, 0.3 + 0.12 * float(i), uLayer)).rgb, a, b) ? 1 : 0;
    return n >= 3;
}

// (as the dive begins, with the sea's surface at the top: the scene's own wall hides the surface's lower part, the bare
// sides do not. So where the edge is the wall's dark blue from this height down, the surface beyond it goes as well; not
// the HUD's top left corner, nor anything that is not the sea's colours)
bool below_surface(vec3 c, float out_by, bool left, vec3 a, vec3 b) {
    if (out_by <= 0.0 || vUV.y > 0.4 || (left && vUV.y < 17.0 * uRect.z) || c.r > c.g + 0.04) return false;
    if (is_backdrop(texture(uTex, vec3(left ? 0.5 * uRect.y : 1.0 - 0.5 * uRect.y, 0.5 * uRect.z, uLayer)).rgb, a, b)) return false;
    for (int i = 0; i < 8; i++) {
        float y = vUV.y + float(i) * 2.5 * uRect.z;
        for (int k = 0; k < 3; k++) {
            float x = uRect.x + (3.0 + 5.0 * float(k)) * uRect.y;
            vec3 w = texture(uTex, vec3(left ? x : 1.0 - x, y, uLayer)).rgb;
            if (max(w.r, w.g) > 0.16) return false;
        }
    }
    return true;
}

void main() {
    if (uMode == 0) {
        vec3 c = texture(uTex, vec3(vUV, uLayer)).rgb;
        oColor = vec4(uSwap == 1 ? c.bgr : c, 1.0);
    }
    else if (uMode == 1) oColor = uColor;
    else if (uMode == 3) {
        vec2 h = uRect.zw * 0.5;
        vec2 q = abs(vPos - uRect.xy - h) - (h - vec2(uRadius));
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - uRadius;
        float a = clamp(0.5 - d, 0.0, 1.0);
        if (uBorder > 0.0) a *= clamp(0.5 + d + uBorder, 0.0, 1.0);
        oColor = vec4(uColor.rgb, uColor.a * a);
    }
    else if (uMode == 4) {
        vec4 c = texture(uImage, vUV);
        oColor = vec4(c.rgb, c.a * uColor.a);
    }
    else if (uMode == 5) {
        vec4 c = texture(uTex, vec3(vUV, 0.0));
        oColor = (uSwap == 1 ? c.bgra : c) * uColor;
    }
    else if (uMode == 6) {
        vec2 px = vec2(gl_FragCoord.x, uView.y - gl_FragCoord.y);
        vec2 d = max(uRect.xy - px, px - uRect.zw);
        float dist = length(max(d, 0.0));
        oColor = vec4(uColor.rgb, uColor.a * (1.0 - smoothstep(0.0, uRadius, dist)));
    }
    else if (uMode == 7) {
        vec4 t = texture(uImage, vUV);
        oColor = uRadius > 0.5 ? vec4(uColor.rgb, uColor.a * t.a) : vec4(t.rgb, t.a * uBorder);
    }
    else if (uMode == 8) {
        vec3 c = texture(uTex, vec3(vUV, uLayer)).rgb;
        bool left = vUV.x < 0.5;
        float out_by = uRect.x - (left ? vUV.x : 1.0 - vUV.x);  // (how far beyond the edge)
        // The backdrop: the outermost pixels near the top, on either side (something may be passing one of them; the sea's
        // floor comes up to a quarter of the way down).
        // As the dive begins it is the other way round: the sea's surface is at the top, the backdrop from there down. So
        // the bluest of a few heights (the backdrop is a light blue; the sea is dark, a jet white).
        vec3 a = texture(uTex, vec3(0.5 * uRect.y, 0.5 * uRect.z, uLayer)).rgb;
        vec3 b = texture(uTex, vec3(1.0 - 0.5 * uRect.y, 0.1, uLayer)).rgb;
        for (int i = 1; i <= 4; i++) {
            float v = 0.2 * float(i);
            a = bluer(a, texture(uTex, vec3(0.5 * uRect.y, v, uLayer)).rgb);
            b = bluer(b, texture(uTex, vec3(1.0 - 0.5 * uRect.y, v, uLayer)).rgb);
        }
        // (a mine's blow shakes the scene sideways, and for a moment the backdrop shows within its edge as well: a column
        // of it, or the one its smoothing mixes with it)
        float outward = left ? -uRect.y : uRect.y;
        if (out_by <= 0.0 && !bare_column(vUV.x, a, b) && !bare_column(vUV.x + outward, a, b)) discard;
        float x = left ? uRect.x + 2.0 * uRect.y : 1.0 - uRect.x - 2.0 * uRect.y;
        if (bare_column(x, a, b)) x -= 3.0 * outward;
        // (the left one's corners may hold the HUD, moved clear of a phone's buttons: the rows beside it instead)
        float v0 = left ? 46.0 * uRect.z : 0.0, v1 = left ? 1.0 - 34.0 * uRect.z : 1.0;
        vec3 sum = vec3(0.0);
        for (int i = -4; i <= 4; i++) sum += texture(uTex, vec3(x, clamp(vUV.y + float(i) * 3.0 * uRect.z, v0, v1), uLayer)).rgb;
        // (at the edge itself its smoothing mixes the scene and the backdrop: any mix of the two, but not the HUD over it)
        vec3 e = sum / 9.0;
        e.rg = min(e.rg, vec2(1.0, 1.25) * e.b);  // (always the sea's blues: a fish's yellow eye at the edge is not carried on)
        vec3 d = a - e;
        float t = clamp(dot(c - e, d) / max(dot(d, d), 0.0001), 0.0, 1.0);
        vec3 mixed = e + d * t;
        bool bare = is_backdrop(c, a, b) || below_surface(c, out_by, left, a, b);
        // (shaken the other way, the scene's own edge comes further out: its last column, with only the backdrop beyond)
        bool last = out_by < 7.0 * uRect.y && bare_column(vUV.x + outward, a, b) && !bare_column(vUV.x - outward, a, b);
        if (!bare && out_by >= 3.0 * uRect.y && !last) discard;
        if (!bare && (t < 0.15 || distance(c, mixed) > 0.1)) {
            // (the scene itself, but the smooth filter mixed the backdrop into its last pixel: that pixel as it was)
            oColor = vec4(c, uFade);
            return;
        }
        oColor = vec4(mix(e, uColor.rgb, clamp(out_by / uRect.x, 0.0, 1.0) * 0.7), 1.0);
    }
    else if (uMode == 9) {
        vec2 h = uRect.zw * 0.5;
        vec2 q = abs(vPos - uRect.xy - h) - (h - vec2(uRadius));
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - uRadius;
        vec3 c = texture(uTex, vec3(vUV, uLayer)).rgb;
        oColor = vec4(uSwap == 1 ? c.bgr : c, uColor.a * clamp(0.5 - d, 0.0, 1.0));
    }
    else if (uMode == 10) {
        // A picture's own pixels, sharp at any size: only the one screen pixel that a border runs through mixes the two.
        ivec2 size = textureSize(uImage, 0);
        vec2 at = vUV * vec2(size) - 0.5, base = floor(at);
        vec2 f = clamp((at - base - 0.5) / clamp(fwidth(at), 0.0001, 1.0) + 0.5, 0.0, 1.0);
        vec4 c = vec4(0.0);
        for (int i = 0; i < 4; i++) {
            ivec2 d = ivec2(i & 1, i >> 1);
            vec4 t = texelFetch(uImage, clamp(ivec2(base) + d, ivec2(0), size - 1), 0);
            c += vec4(t.rgb * t.a, t.a) * (d.x == 1 ? f.x : 1.0 - f.x) * (d.y == 1 ? f.y : 1.0 - f.y);
        }
        oColor = vec4(c.rgb / max(c.a, 0.0001), c.a * uColor.a);
    }
    else if (uMode == 11) {  // (a drawing, premultiplied: its edges keep their colour)
        vec4 c = texture(uImage, vUV);
        oColor = vec4(c.rgb / max(c.a, 0.0001), c.a * uColor.a);
    }
    else oColor = vec4(uColor.rgb, uColor.a * texture(uFont, vUV).r);
    oColor.a *= uFade;
}
)";

unsigned compile(unsigned type, const char* body, std::string& error) {
    const unsigned s = glCreateShader(type);
    const char* src[2] = {kHeader, body};
    glShaderSource(s, 2, src, nullptr);
    glCompileShader(s);
    int ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        error = std::string("shader: ") + log;
        glDeleteShader(s);
        return 0;
    }
    return s;
}

void set_color(int location, uint32_t argb) {
    glUniform4f(location, float((argb >> 16) & 0xFF) / 255.0f, float((argb >> 8) & 0xFF) / 255.0f,
                float(argb & 0xFF) / 255.0f, float(argb >> 24) / 255.0f);
}

}  // namespace

bool GlPresenter::init(SDL_Window* window, std::string& error) {
    window_ = window;
#ifdef __ANDROID__
    // OpenGL ES (the attributes were set before the window was made, see set_gl_attributes): 3.2 for the GPU
    // renderer, else 3.0 for the software renderer's picture.
    const int versions[][2] = {{3, 2}, {3, 0}};
#else
    set_gl_attributes();
    const int versions[][2] = {{4, 3}, {3, 3}};
#endif
    for (const auto& v : versions) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, v[0]);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, v[1]);
        if ((context_ = SDL_GL_CreateContext(window))) break;
    }
    if (!context_) {
        error = std::string(kEs ? "OpenGL ES 3.0" : "OpenGL 3.3") + " is not available: " + SDL_GetError();
        return false;
    }
    SDL_GL_MakeCurrent(window, context_);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(SDL_GL_GetProcAddress))) {
        error = "cannot load the OpenGL functions";
        return false;
    }
    SDL_GL_SetSwapInterval(0);  // (the game paces itself to the DS's 59.83 Hz; set_vsync turns the wait on)
    vsync_asked_ = vsync_ = false;
    if (const char* v = reinterpret_cast<const char*>(glGetString(GL_VERSION))) version_ = v;
    if (const char* r = reinterpret_cast<const char*>(glGetString(GL_RENDERER))) version_ += std::string(" (") + r + ")";
#if defined(__ANDROID__)
    gpu_ok_ = GLAD_GL_VERSION_3_2 && ntr::install_gles_compat();
#elif defined(NTR_GLES_TEST)
    gpu_ok_ = ntr::install_gles_compat();  // (the phone's shims, on desktop GL: the gles-test build)
    std::fprintf(stderr, "video: gles-test build: the phone's ES shaders and shims\n");
#else
    gpu_ok_ = true;
#endif

    const unsigned vs = compile(GL_VERTEX_SHADER, kVertex, error);
    const unsigned fs = vs ? compile(GL_FRAGMENT_SHADER, kFragment, error) : 0;
    if (!vs || !fs) return false;
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);
    int ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        error = "cannot link the display shader";
        return false;
    }
    u_view_ = glGetUniformLocation(program_, "uView");
    u_mode_ = glGetUniformLocation(program_, "uMode");
    u_layer_ = glGetUniformLocation(program_, "uLayer");
    u_color_ = glGetUniformLocation(program_, "uColor");
    u_tex_ = glGetUniformLocation(program_, "uTex");
    u_font_ = glGetUniformLocation(program_, "uFont");
    u_swap_ = glGetUniformLocation(program_, "uSwap");
    u_fade_ = glGetUniformLocation(program_, "uFade");
    u_shift_ = glGetUniformLocation(program_, "uShift");
    u_rect_ = glGetUniformLocation(program_, "uRect");
    u_radius_ = glGetUniformLocation(program_, "uRadius");
    u_border_ = glGetUniformLocation(program_, "uBorder");
    u_image_ = glGetUniformLocation(program_, "uImage");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 4 * kVertices, nullptr, GL_STREAM_DRAW);
    vertex_at_ = 0;
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<void*>(0));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<void*>(sizeof(float) * 2));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);

    // The software renderer's two screens.
    glGenTextures(1, &soft_tex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, soft_tex_);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 256, 192, 2, 0, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // The font: 256 characters of 8x8 in a 16 x 16 grid (ASCII + Latin-1 U+00A0-U+00FF).
    std::vector<uint8_t> atlas(128 * 128, 0);
    for (int c = 0; c < 128; c++)
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                if (font8x8_basic[c][y] & (1u << x)) atlas[size_t((c / 16) * 8 + y) * 128 + size_t((c % 16) * 8 + x)] = 255;
    for (int c = 0xA0; c <= 0xFF; c++)
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                if (font8x8_ext_latin[c - 0xA0][y] & (1u << x))
                    atlas[size_t((c / 16) * 8 + y) * 128 + size_t((c % 16) * 8 + x)] = 255;
    glGenTextures(1, &font_tex_);
    glBindTexture(GL_TEXTURE_2D, font_tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 128, 128, 0, GL_RED, GL_UNSIGNED_BYTE, atlas.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // The save state slots' pictures: both screens of each, two layers a slot.
    glGenTextures(1, &thumb_tex_);
    glBindTexture(GL_TEXTURE_2D_ARRAY, thumb_tex_);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 256, 192, kThumbLayers, 0, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE,
                 nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenFramebuffers(1, &read_fbo_);
    return true;
}

void GlPresenter::shutdown() {
    if (!context_) return;
    glDeleteFramebuffers(1, &read_fbo_);
    if (held_fbo_) glDeleteFramebuffers(1, &held_fbo_);
    glDeleteTextures(2, held_tex_);  // (0s are left alone)
    held_tex_[0] = held_tex_[1] = 0, held_w_ = held_h_ = 0;
    drop_ahead(true);
    held_fbo_ = 0;
    if (wait_tex_) glDeleteTextures(1, &wait_tex_);
    wait_tex_ = 0, waiting_ = false;
    drop_next();
    if (blur_tex_[0]) glDeleteTextures(kBlurSteps, blur_tex_);
    for (unsigned& t : blur_tex_) t = 0;
    if (kept_tex_) glDeleteTextures(1, &kept_tex_);
    kept_tex_ = 0, kept_w_ = kept_h_ = 0;
    glDeleteTextures(1, &soft_tex_);
    glDeleteTextures(1, &thumb_tex_);
    glDeleteTextures(1, &font_tex_);
    if (hd_font_tex_) glDeleteTextures(1, &hd_font_tex_);
    hd_font_tex_ = 0;
    if (ui_font_tex_) glDeleteTextures(1, &ui_font_tex_);
    ui_font_tex_ = 0;
    ui_glyphs_.clear();
    for (unsigned& t : ui_image_tex_)
        if (t) glDeleteTextures(1, &t), t = 0;
    if (label_tex_) glDeleteTextures(1, &label_tex_);
    if (sprite_tex_) glDeleteTextures(1, &sprite_tex_), sprite_tex_ = 0, sprite_w_ = sprite_h_ = 0;
    if (rom_font_tex_) glDeleteTextures(1, &rom_font_tex_), rom_font_tex_ = 0;
    rom_font_ = RomFont{};
    for (int i = 0; i < kImageSlots; i++)
        if (image_tex_[i]) glDeleteTextures(1, &image_tex_[i]), image_tex_[i] = 0, image_w_[i] = image_h_[i] = 0;
    label_tex_ = 0;
    label_glyphs_.clear();
    hd_atlas_px_ = 0.0f;
    hd_glyphs_.clear();
    glDeleteBuffers(1, &vbo_);
    glDeleteVertexArrays(1, &vao_);
    for (FilterProgram& fp : filter_programs_) {
        if (fp.program) glDeleteProgram(fp.program);
        fp = FilterProgram{};
    }
    upscaler_.shutdown();
    glDeleteProgram(program_);
    SDL_GL_MakeCurrent(window_, nullptr);
    SDL_GL_DestroyContext(context_);
    context_ = nullptr;
}


void GlPresenter::begin(int width, int height) { begin_to(0, width, height); }

void GlPresenter::begin_to(unsigned framebuffer, int width, int height) {
    offscreen_ = framebuffer != 0;
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    if (!max_texture_) glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_);
    // The runtime's GPU renderer leaves its own state behind: set everything this draw relies on.
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, width_, height_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(program_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glUniform2f(u_view_, float(width_), float(height_));
    glUniform1i(u_tex_, 0);
    glUniform1i(u_font_, 1);
    glUniform1i(u_image_, 2);
    glUniform1i(u_swap_, 0);
    ui_layer(1, 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void GlPresenter::ui_layer(float alpha, float dy) {
    shift_ = dy;
    fade_ = std::clamp(alpha, 0.0f, 1.0f);
    glUniform1f(u_fade_, fade_);
    glUniform1f(u_shift_, dy);
}

// Puts `count` vertices (x, y, u, v) where no earlier draw has its own, and returns the first one's number. (One small
// buffer, written again for each quad, makes a driver wait until the GPU has drawn the one before, or copy it: Apple's.)
int GlPresenter::vertices(const float* v, int count) {
    const GLsizeiptr size = sizeof(float) * 4;
#ifdef __ANDROID__
    // (An Adreno is the other way round: a map for each quad took 10 ms a frame at sea, and the small buffer nothing.)
    glBufferSubData(GL_ARRAY_BUFFER, 0, size * count, v);
    return 0;
#else
    if (vertex_at_ + count > kVertices) {
        glBufferData(GL_ARRAY_BUFFER, size * kVertices, nullptr, GL_STREAM_DRAW);  // (new storage; the old one is the GPU's)
        vertex_at_ = 0;
    }
    const int first = vertex_at_;
    vertex_at_ += count;
    if (void* to = glMapBufferRange(GL_ARRAY_BUFFER, size * first, size * count,
                                    GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_INVALIDATE_RANGE_BIT)) {
        std::memcpy(to, v, size_t(size * count));
        if (glUnmapBuffer(GL_ARRAY_BUFFER)) return first;
    }
    glBufferSubData(GL_ARRAY_BUFFER, size * first, size * count, v);
    return first;
#endif
}

void GlPresenter::quad(const Rect& r, float u0, float v0, float u1, float v1, float angle) {
    const float x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
    float v[24] = {x0, y0, u0, v0, x1, y0, u1, v0, x1, y1, u1, v1,
                   x0, y0, u0, v0, x1, y1, u1, v1, x0, y1, u0, v1};
    if (angle != 0.0f) {
        const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f, c = std::cos(angle), s = std::sin(angle);
        for (int i = 0; i < 24; i += 4) {
            const float dx = v[i] - cx, dy = v[i + 1] - cy;
            v[i] = cx + dx * c - dy * s;
            v[i + 1] = cy + dx * s + dy * c;
        }
    }
    if (over_bend_ > 0.0f)
        for (int i = 0; i < 24; i += 4) unbend_point(over_, over_bend_, v[i], v[i + 1]);
    glDrawArrays(GL_TRIANGLES, vertices(v, 6), 6);
}

// Two-screen 3D at the display's rate: a screen's picture for a moment of the next frame, kept beside the held one.
void GlPresenter::keep_ahead(const ntr::Frame& frame, int slot) {
    if (slot < 0 || slot >= kAhead || (frame.wide_layer != 0 && frame.wide_layer != 1) || !frame.gl_texture) return;
    int w = 0, h = 0;
    glBindTexture(GL_TEXTURE_2D_ARRAY, frame.gl_texture);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_HEIGHT, &h);
    if (w <= 0 || h <= 0) return;
    if (w != ahead_w_ || h != ahead_h_) drop_ahead(true);
    ahead_w_ = w, ahead_h_ = h;
    if (!held_fbo_) glGenFramebuffers(1, &held_fbo_);
    unsigned& to = ahead_tex_[frame.wide_layer][slot];
    if (!to) {
        glGenTextures(1, &to);
        glBindTexture(GL_TEXTURE_2D_ARRAY, to);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, w, h, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
    glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, frame.gl_texture, 0, frame.wide_layer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, held_fbo_);
    glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, to, 0, 0);
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &attachment);
    glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 1, &attachment);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    ahead_have_[frame.wide_layer][slot] = true;
}

bool GlPresenter::hold_ahead(int layer, int slot) {
    if (slot < 0 || slot >= kAhead || layer < 0 || layer > 1 || !ahead_have_[layer][slot]) return false;
    // (the width is changing, or has just changed: the kept pair is the one to show)
    if (changing_ || waiting_ || !held_tex_[layer] || ahead_w_ != held_w_ || ahead_h_ != held_h_) return false;
    std::swap(held_tex_[layer], ahead_tex_[layer][slot]);
    ahead_have_[layer][slot] = false;
    return true;
}

void GlPresenter::drop_ahead(bool delete_them) {
    if (delete_them) glDeleteTextures(2 * kAhead, ahead_tex_[0]);  // (0s are left alone)
    for (int i = 0; i < 2; i++) {
        for (unsigned& t : ahead_tex_[i]) t = 0;
        forget_ahead(i);
    }
    ahead_w_ = ahead_h_ = 0;
}

void GlPresenter::drop_next() {
    for (unsigned& t : next_tex_)
        if (t) glDeleteTextures(1, &t), t = 0;
    changing_ = next_touch_ = false;
    next_run_ = 0;
}

// The width has changed, or is changing: true while the old pair is still shown. A pair is a tick's: the touch screen's
// picture, then the top one's.
bool GlPresenter::hold_next(const ntr::Frame& frame, int w, int h, uint64_t tick) {
    if (!changing_) {
        const auto fresh = [&](int i) { return held_tex_[i] && held_at_[i] && tick - held_at_[i] <= 3; };
        if (!fresh(0) || !fresh(1)) return false;
        waiting_ = false;  // (the pair shown stays as it is)
    }
    if (!changing_ || w != next_w_ || h != next_h_ || frame.wide_extra != next_extra_) {
        drop_next();
        next_w_ = w, next_h_ = h, next_extra_ = frame.wide_extra;
        changing_ = true;
    }
    if (++next_run_ <= kNextSkip) return true;
    const int layer = frame.wide_layer;
    if (next_run_ > kNextMax) return drop_next(), false;  // (one screen gets no new picture)
    if (layer == 0 && !next_touch_) return true;
    if (!next_tex_[layer]) {
        glGenTextures(1, &next_tex_[layer]);
        glBindTexture(GL_TEXTURE_2D_ARRAY, next_tex_[layer]);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, w, h, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
    glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, frame.gl_texture, 0, layer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, held_fbo_);
    glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, next_tex_[layer], 0, 0);
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &attachment);
    glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 1, &attachment);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    if (layer == 1) return next_touch_ = true;
    std::swap(held_tex_, next_tex_);
    held_w_ = w, held_h_ = h, held_extra_ = frame.wide_extra;
    held_at_[0] = held_at_[1] = tick;
    if (wait_tex_) glDeleteTextures(1, &wait_tex_), wait_tex_ = 0;
    drop_next();
    return true;
}

void GlPresenter::hold_wide(const ntr::Frame& frame, bool pair, uint64_t tick) {
    if (!frame.gl_texture || frame.wide_layer < 0 || frame.wide_layer > 1) return;
    int w = 0, h = 0;
    glBindTexture(GL_TEXTURE_2D_ARRAY, frame.gl_texture);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_HEIGHT, &h);
    if (w <= 0 || h <= 0) return;
    if (!tick && changing_) drop_next();
    if (tick && (changing_ || w != held_w_ || h != held_h_ || frame.wide_extra != held_extra_) &&
        hold_next(frame, w, h, tick))
        return;
    held_extra_ = std::max(0, frame.wide_extra), held_at_[frame.wide_layer] = tick;
    const auto make = [&](unsigned& t) {
        if (!t) glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D_ARRAY, t);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, w, h, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    };
    // (what waited is the touch screen's picture now; `pair` or not, so nothing old is left when it ends)
    if (waiting_) std::swap(held_tex_[1], wait_tex_), waiting_ = false;
    bool wait = pair && frame.wide_layer == 1;
    if (!held_tex_[0] || w != held_w_ || h != held_h_) {
        if (!held_fbo_) glGenFramebuffers(1, &held_fbo_);
        // (the new ones begin with the pictures there were, or black: a new texture's content is
        // whatever the driver had there, and the other screen's is shown before this one's next)
        glDisable(GL_SCISSOR_TEST);
        for (unsigned& t : held_tex_) {
            const unsigned old = t;
            t = 0, make(t);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, held_fbo_);
            glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, t, 0, 0);
            const GLenum to = GL_COLOR_ATTACHMENT0;
            glDrawBuffers(1, &to);
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            if (!old) continue;
            if (held_w_ > 0 && held_h_ > 0) {
                const int as_wide = int(int64_t(held_w_) * h / held_h_), x0 = (w - as_wide) / 2;
                glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
                glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, old, 0, 0);
                glReadBuffer(GL_COLOR_ATTACHMENT0);
                glBlitFramebuffer(0, 0, held_w_, held_h_, x0, 0, x0 + as_wide, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
                if (x0 > 0) {  // (wider now: its edges carried on to the new sides)
                    glBlitFramebuffer(0, 0, 1, held_h_, 0, 0, x0, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                    glBlitFramebuffer(held_w_ - 1, 0, held_w_, held_h_, x0 + as_wide, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                }
            }
            glDeleteTextures(1, &old);
        }
        if (wait_tex_) glDeleteTextures(1, &wait_tex_), wait_tex_ = 0;
        held_w_ = w, held_h_ = h;
        wait = false;  // (no picture before this one)
    }
    if (wait && !wait_tex_) make(wait_tex_);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
    glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, frame.gl_texture, 0, frame.wide_layer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, held_fbo_);
    glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                              wait ? wait_tex_ : held_tex_[frame.wide_layer], 0, 0);
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &attachment);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    waiting_ = wait;
}

bool GlPresenter::keep_screen(const ntr::Frame& frame, int layer, bool held) {
    if (!frame.gl_texture || layer < 0 || layer > 1) return false;
    const bool from_held = held && held_tex_[layer];
    const unsigned from = from_held ? held_tex_[layer] : frame.gl_texture;
    int w = 0, h = 0;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, from);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_HEIGHT, &h);
    // (a wide picture: the DS's 256 pixels are its middle ones)
    const int extra = ds_extra(frame, from_held);
    const int x0 = w * extra / (256 + 2 * extra), cw = w - 2 * x0;
    if (cw <= 0 || h <= 0) return false;
    if (!held_fbo_) glGenFramebuffers(1, &held_fbo_);
    if (!kept_tex_ || cw != kept_w_ || h != kept_h_) {
        if (!kept_tex_) glGenTextures(1, &kept_tex_);
        glBindTexture(GL_TEXTURE_2D_ARRAY, kept_tex_);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, cw, h, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        kept_w_ = cw, kept_h_ = h;
    }
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
    glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, from, 0, from_held ? 0 : layer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, held_fbo_);
    glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, kept_tex_, 0, 0);
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &attachment);
    glBlitFramebuffer(x0, 0, x0 + cw, h, 0, 0, cw, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    return true;
}

const GlPresenter::FilterProgram* GlPresenter::ensure_filter_program(ScreenFilter filter) {
    const int idx = int(filter);
    if (idx <= 0 || idx >= kScreenFilterCount) return nullptr;
    FilterProgram& fp = filter_programs_[idx];
    if (fp.tried) return fp.program ? &fp : nullptr;
    fp.tried = true;
    const char* body = screen_filter_fragment_source(filter);
    if (!body) return nullptr;
    const std::string frag_src = std::string(detail::kFilterCommon) + body;
    std::string err;
    const unsigned vs = compile(GL_VERTEX_SHADER, kVertex, err);
    const unsigned fs = vs ? compile(GL_FRAGMENT_SHADER, frag_src.c_str(), err) : 0;
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        std::fprintf(stderr, "screen_filter: compile %s failed: %s\n", screen_filter_key(filter), err.c_str());
        return nullptr;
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
        std::fprintf(stderr, "screen_filter: link %s failed: %s\n", screen_filter_key(filter), log);
        glDeleteProgram(prog);
        return nullptr;
    }
    fp.program = prog;
    fp.u_view = glGetUniformLocation(prog, "uView");
    fp.u_shift = glGetUniformLocation(prog, "uShift");
    fp.u_tex = glGetUniformLocation(prog, "uTex");
    fp.u_layer = glGetUniformLocation(prog, "uLayer");
    fp.u_swap = glGetUniformLocation(prog, "uSwap");
    fp.u_fade = glGetUniformLocation(prog, "uFade");
    fp.u_src = glGetUniformLocation(prog, "uSrc");
    fp.u_grid = glGetUniformLocation(prog, "uGrid");
    fp.u_dst = glGetUniformLocation(prog, "uDst");
    fp.u_opts = glGetUniformLocation(prog, "uOpts");
    fp.u_crop = glGetUniformLocation(prog, "uCrop");
    fp.u_tex_info = glGetUniformLocation(prog, "uTexInfo");
    return &fp;
}

float GlPresenter::screen_bend() {
    if (offscreen_ || flat_ || screen_filter_ != ScreenFilter::CrtPlus || filter_strength_ <= 0.0f) return 0.0f;
    return ensure_filter_program(screen_filter_) ? filter_strength_ : 0.0f;
}

bool GlPresenter::draw_screen_filtered(const Rect& where, float u0, float v0, float u1, float v1, int tex_w, int tex_h,
                                       int grid_w, int grid_h, float layer_idx, int swap) {
    if (offscreen_ || screen_filter_ == ScreenFilter::None) return false;
    if (screen_filter_has_strength(screen_filter_) && filter_strength_ <= 0.0f) return false;
    const FilterProgram* fp = ensure_filter_program(screen_filter_);
    if (!fp) return false;

    const int filter_mode = screen_filter_uses_nearest(screen_filter_) ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, filter_mode);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, filter_mode);

    const float span_u = std::max(1e-6f, std::abs(u1 - u0));
    const float span_v = std::max(1e-6f, std::abs(v1 - v0));
    const float vis_w = std::max(1.0f, float(tex_w) * span_u);
    const float vis_h = std::max(1.0f, float(tex_h) * span_v);
    const float ds_w = std::max(1.0f, float(grid_w) * span_u);
    const float ds_h = std::max(1.0f, float(grid_h) * span_v);
    const float dst_w = std::max(1.0f, where.w);
    const float dst_h = std::max(1.0f, where.h);

    glUseProgram(fp->program);
    glUniform2f(fp->u_view, float(width_), float(height_));
    glUniform1f(fp->u_shift, shift_);
    glUniform1i(fp->u_tex, 0);
    glUniform1f(fp->u_layer, layer_idx);
    glUniform1i(fp->u_swap, swap);
    glUniform1f(fp->u_fade, fade_);
    glUniform4f(fp->u_src, vis_w, vis_h, 1.0f / vis_w, 1.0f / vis_h);
    glUniform4f(fp->u_grid, ds_w, ds_h, 1.0f / ds_w, 1.0f / ds_h);
    glUniform4f(fp->u_dst, dst_w, dst_h, 1.0f / dst_w, 1.0f / dst_h);
    glUniform4f(fp->u_opts, filter_strength_, 0.0f, 0.0f, 0.0f);
    glUniform4f(fp->u_crop, u0, v0, span_u, span_v);
    glUniform4f(fp->u_tex_info, float(tex_w), float(tex_h), 0.0f, 0.0f);

    glDisable(GL_BLEND);
    quad(where, u0, v0, u1, v1);
    glEnable(GL_BLEND);
    glUseProgram(program_);
    return true;
}

bool GlPresenter::kept_screen(const Rect& where, bool smooth, float u0, float v0, float u1, float v1) {
    if (!kept_tex_) return false;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, kept_tex_);
    if (draw_screen_filtered(where, u0, v0, u1, v1, kept_w_, kept_h_, 256, 192, 0.0f, 0)) return true;
    // (before the upscaler too: a kept picture has no filter of its own yet, and reads as black without one)
    const int f = smooth ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, f);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, f);
    if (upscaler_.draw(where, u0, v0, u1, v1, kept_w_, kept_h_, 0, 0, false, false, offscreen_,
                       screen_filter_ != ScreenFilter::None, width_, height_, shift_, fade_,
                       [&] { quad(where, 0, 0, 1, 1); }))
        return true;
    glUniform1i(u_mode_, 0);
    glUniform1f(u_layer_, 0.0f);
    glUniform1i(u_swap_, 0);
    glDisable(GL_BLEND);
    quad(where, u0, v0, u1, v1);
    glEnable(GL_BLEND);
    return true;
}

void GlPresenter::screen(const ntr::Frame& frame, int layer, const Rect& where, bool smooth, bool wide, bool held,
                         float v0, float v1, float c0, float c1) {
    glActiveTexture(GL_TEXTURE0);
    const bool from_held = held && layer >= 0 && layer <= 1 && held_tex_[layer];
    int tex_w = 256, tex_h = 192, ds_w = 256;
    if (from_held) {
        glBindTexture(GL_TEXTURE_2D_ARRAY, held_tex_[layer]);
        tex_w = held_w_ > 0 ? held_w_ : 256;
        tex_h = held_h_ > 0 ? held_h_ : 192;
        ds_w = 256 + 2 * ds_extra(frame, true);
    } else if (frame.top && frame.bottom) {
        glBindTexture(GL_TEXTURE_2D_ARRAY, soft_tex_);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, 256, 192, 1, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE,
                        layer == 0 ? frame.top : frame.bottom);
    } else if (frame.gl_texture) {
        glBindTexture(GL_TEXTURE_2D_ARRAY, frame.gl_texture);
        const int sc = std::max(1, frame.scale);
        ds_w = 256 + 2 * std::max(0, frame.wide_extra);
        tex_w = ds_w * sc;
        tex_h = 192 * sc;
    } else {
        return;
    }
    // A widened picture (the GPU renderer's wide_extra) has the screen's 256 pixels in the middle; the wide screen
    // itself is shown whole when asked for (widescreen).
    float u0 = 0, u1 = 1;
    if (const int more = ds_extra(frame, from_held); more > 0 && !(wide && (layer == frame.wide_layer || from_held))) {
        const float total = 256.0f + 2.0f * float(more);
        u0 = float(more) / total;
        u1 = 1 - u0;
    }
    if (c0 != 0.0f || c1 != 1.0f) {  // (a part of the picture across: the Single layout's minimap)
        const float span = u1 - u0;
        u1 = u0 + span * c1;
        u0 = u0 + span * c0;
    }
    const float layer_idx = from_held ? 0.0f : float(layer);
    const int swap = kEs && frame.top && frame.bottom ? 1 : 0;
    const bool rounded = round_.alpha > 0.0f;
    if (!rounded && draw_screen_filtered(where, u0, v0, u1, v1, tex_w, tex_h, ds_w, 192, layer_idx, swap)) return;
    // (before the upscaler too: a kept picture has no filter of its own yet, and reads as black without one)
    const int f = smooth ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, f);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, f);
    if (!rounded &&
        upscaler_.draw(where, u0, v0, u1, v1, tex_w, tex_h, int(layer_idx + 0.5f), swap, frame.top && frame.bottom,
                       rounded, offscreen_, screen_filter_ != ScreenFilter::None, width_, height_, shift_, fade_,
                       [&] { quad(where, 0, 0, 1, 1); }))
        return;
    glUniform1i(u_mode_, rounded ? 9 : 0);
    glUniform1f(u_layer_, layer_idx);
    glUniform1i(u_swap_, swap);
    if (rounded) {
        glUniform4f(u_rect_, where.x, where.y, where.w, where.h);
        glUniform1f(u_radius_, round_.radius);
        glUniform4f(u_color_, 1.0f, 1.0f, 1.0f, std::clamp(round_.alpha, 0.0f, 1.0f));
    } else {
        glDisable(GL_BLEND);
    }
    quad(where, u0, v0, u1, v1);
    glEnable(GL_BLEND);
    glUniform1i(u_swap_, 0);
}

void GlPresenter::framed_screen(const ntr::Frame& frame, int layer, const Rect& where, float unit, float alpha,
                                bool wide, bool held, float v0, float v1, float c0, float c1, const Rect* inside,
                                int inside_layer) {
    if (where.w <= 0 || where.h <= 0 || alpha <= 0.0f) return;
    const auto a = [&](float k) { return uint32_t(std::clamp(alpha * k, 0.0f, 1.0f) * 255.0f + 0.5f) << 24; };
    const float radius = unit * 0.02f, b = std::max(1.0f, unit * 0.006f);
    const Rect rim{where.x - b, where.y - b, where.w + 2 * b, where.h + 2 * b};
    round_rect({rim.x + unit * 0.006f, rim.y + unit * 0.008f, rim.w, rim.h}, radius + b, a(1.0f / 3.0f));
    round_rect(rim, radius + b, a(1.0f) | 0x2A2018u);
    round_ = {radius, alpha};
    // (in whole pixels, each drawn once: the part inside, and the four sides round it)
    const int x0 = inside ? std::clamp(int(std::lround(inside->x)), 0, width_) : 0;
    const int x1 = inside ? std::clamp(int(std::lround(inside->x + inside->w)), 0, width_) : 0;
    const int y0 = inside ? std::clamp(int(std::lround(inside->y + shift_)), 0, height_) : 0;
    const int y1 = inside ? std::clamp(int(std::lround(inside->y + inside->h + shift_)), 0, height_) : 0;
    if (x1 <= x0 || y1 <= y0 || inside_layer < 0 || inside_layer >= frame.layer_count ||
        !frame.layer[inside_layer].gl_texture) {
        screen(frame, layer, where, true, wide, held, v0, v1, c0, c1);
    } else {
        const auto part = [&](int l, int t, int r, int b) {
            glScissor(l, height_ - b, std::max(0, r - l), std::max(0, b - t));
            return r > l && b > t;
        };
        glEnable(GL_SCISSOR_TEST);
        if (part(0, 0, width_, y0)) screen(frame, layer, where, true, wide, held, v0, v1, c0, c1);
        if (part(0, y1, width_, height_)) screen(frame, layer, where, true, wide, held, v0, v1, c0, c1);
        if (part(0, y0, x0, y1)) screen(frame, layer, where, true, wide, held, v0, v1, c0, c1);
        if (part(x1, y0, width_, y1)) screen(frame, layer, where, true, wide, held, v0, v1, c0, c1);
        if (part(x0, y0, x1, y1)) this->layer(frame, inside_layer, where, true, wide, c0, v0, c1, v1);
        glDisable(GL_SCISSOR_TEST);
    }
    round_ = {};
}

void GlPresenter::round_glass(const ntr::Frame& frame, int layer, const Rect& where, float unit, bool wide, bool held) {
    const float d = where.h, rim = unit * 0.012f;
    if (d <= 0) return;
    const auto disc = [&](float grow, float dx, float dy, uint32_t argb) {
        round_rect({where.x - grow + dx, where.y - grow + dy, d + 2 * grow, d + 2 * grow}, d * 0.5f + grow, argb);
    };
    disc(rim * 1.6f, unit * 0.006f, unit * 0.01f, 0x5A2A2018u);
    disc(rim, 0, 0, 0xFF2A2018u);
    round_ = {d * 0.5f, 1.0f};
    // (the DS picture's middle 192 columns: a square)
    screen(frame, layer, {where.x, where.y, d, d}, true, false, held, 0.0f, 1.0f, 0.125f, 0.875f);
    round_ = {};
    (void)wide;
}

void GlPresenter::backdrop(const ntr::Frame& frame, int layer, const Rect& where, float light, bool wide, bool held) {
    fill(where, 0xFF000000u);
    if (!frame.gl_texture || layer < 0 || layer > 1) return;
    const bool from_held = held && held_tex_[layer];
    int w = 0, h = 0;
    const unsigned from = from_held ? held_tex_[layer] : frame.gl_texture;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, from);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_HEIGHT, &h);
    int x0 = 0, x1 = w;
    if (const int more = ds_extra(frame, from_held); more > 0 && !wide) {  // (the DS's 256 pixels, the middle ones)
        x0 = w * more / (256 + 2 * more);
        x1 = w - x0;
    }
    if (x1 <= x0 || h <= 0) return;
    if (!held_fbo_) glGenFramebuffers(1, &held_fbo_);
    // (halved until 32 x 24 is left, so each of its pixels is the mean of what it stands for)
    static constexpr int kSizes[kBlurSteps][2] = {{256, 192}, {128, 96}, {64, 48}, {32, 24}};
    if (!blur_tex_[0]) {
        glGenTextures(kBlurSteps, blur_tex_);
        for (int i = 0; i < kBlurSteps; i++) {
            glBindTexture(GL_TEXTURE_2D_ARRAY, blur_tex_[i]);
            glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, kSizes[i][0], kSizes[i][1], 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }
    int draw_fbo = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fbo);
    glDisable(GL_SCISSOR_TEST);
    for (int i = 0; i < kBlurSteps; i++) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
        if (i == 0) glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, from, 0, from_held ? 0 : layer);
        else glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, blur_tex_[i - 1], 0, 0);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, held_fbo_);
        glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, blur_tex_[i], 0, 0);
        const GLenum attachment = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &attachment);
        glBlitFramebuffer(i ? 0 : x0, 0, i ? kSizes[i - 1][0] : x1, i ? kSizes[i - 1][1] : h, 0, 0, kSizes[i][0],
                          kSizes[i][1], GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, unsigned(draw_fbo));
    glBindTexture(GL_TEXTURE_2D_ARRAY, blur_tex_[kBlurSteps - 1]);
    glUniform1i(u_mode_, 5);
    glUniform1f(u_layer_, 0.0f);
    glUniform1i(u_swap_, 0);
    glUniform4f(u_color_, light, light, light, 1.0f);
    quad(where, 0.0f, 0.0f, 1.0f, 1.0f);
}

void GlPresenter::continue_sides(const ntr::Frame& frame, int layer, const Rect& where, bool held, int half, uint32_t deep) {
    const bool from_held = held && layer >= 0 && layer <= 1 && held_tex_[layer];
    const int extra = ds_extra(frame, from_held), edge = 128 + extra - half;
    if (edge <= 0 || (!from_held && !frame.gl_texture)) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, from_held ? held_tex_[layer] : frame.gl_texture);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    const float total = 256.0f + 2.0f * float(extra), in = float(edge) / total;
    glUniform1i(u_mode_, 8);
    glUniform1f(u_layer_, from_held ? 0.0f : float(layer));
    glUniform4f(u_rect_, in, 1.0f / total, 1.0f / 192.0f, 0.0f);
    set_color(u_color_, deep);
    const float to = in + 4.0f / total;  // (and a little within the edge, for when the scene shakes)
    quad({where.x, where.y, where.w * to, where.h}, 0, 0, to, 1);
    quad({where.x + where.w * (1 - to), where.y, where.w * to, where.h}, 1 - to, 0, 1, 1);
}

bool GlPresenter::layer(const ntr::Frame& frame, int index, const Rect& where, bool smooth, bool wide, float u0,
                        float v0, float u1, float v1, float alpha) {
    if (index < 0 || index >= frame.layer_count) return false;
    const ntr::Frame::LayerPicture& p = frame.layer[index];
    if (!p.gl_texture || p.width <= 0) return false;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, p.gl_texture);
    const int f = smooth ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, f);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, f);
    // (a wide picture, engine A's in widescreen: its DS 256 pixels are in the middle unless the whole is asked for)
    float a = 0, b = 1;
    if (p.width > 256 && !wide) {
        a = float(p.width - 256) * 0.5f / float(p.width);
        b = 1 - a;
    }
    const bool rounded = round_.alpha > 0.0f;  // (a part of a framed screen: its corners, as see-through as it)
    glUniform1i(u_mode_, rounded ? 9 : 5);
    glUniform1f(u_layer_, 0.0f);
    if (rounded) {
        glUniform1i(u_swap_, 0);
        glUniform4f(u_rect_, where.x, where.y, where.w, where.h);
        glUniform1f(u_radius_, round_.radius);
    }
    glUniform4f(u_color_, 1.0f, 1.0f, 1.0f, std::clamp(rounded ? round_.alpha : alpha, 0.0f, 1.0f));
    quad(where, a + (b - a) * u0, v0, a + (b - a) * u1, v1);
    return true;
}

void GlPresenter::image(int slot, const uint32_t* argb, int w, int h, const Rect& where, bool smooth, float alpha,
                        float u0, float v0, float u1, float v1) {
    if (slot < 0 || slot >= kImageSlots || w <= 0 || h <= 0) return;
    if (!argb && (!image_tex_[slot] || image_w_[slot] != w || image_h_[slot] != h)) return;
    glActiveTexture(GL_TEXTURE0);
    if (!image_tex_[slot]) {
        glGenTextures(1, &image_tex_[slot]);
        glBindTexture(GL_TEXTURE_2D_ARRAY, image_tex_[slot]);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY, image_tex_[slot]);
    // (0xAARRGGBB words are B, G, R, A bytes: BGRA, or on ES uploaded as RGBA and swapped back by the shader)
    if (!argb) {
        // (drawn again as uploaded before)
    } else if (image_w_[slot] != w || image_h_[slot] != h) {
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, w, h, 1, 0, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, argb);
        image_w_[slot] = w, image_h_[slot] = h;
    } else {
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, w, h, 1, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, argb);
    }
    const int f = smooth ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, f);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, f);
    glUniform1i(u_mode_, 5);
    glUniform1f(u_layer_, 0.0f);
    glUniform1i(u_swap_, kEs ? 1 : 0);
    glUniform4f(u_color_, 1.0f, 1.0f, 1.0f, std::clamp(alpha, 0.0f, 1.0f));
    quad(where, u0, v0, u1, v1);
    glUniform1i(u_swap_, 0);
}

// The HD font has one weight and sets its letters close, where the DS's are heavier and further apart: each letter is
// made this much thicker all round (of a capital's height), and in a remark's pale box this much is added after it (DS
// pixels, 16-high cell).
static constexpr float kHdWeight = 0.013f;
static constexpr float kHdLoose = 0.35f;

// `bmp` (`w` x `h`) made `reach` pixels thicker all round, with the room for it added on every side (the result: how
// much).
static int thicken(const unsigned char* bmp, int& w, int& h, float reach, std::vector<unsigned char>& out) {
    const int r = int(std::ceil(reach)), tw = w + 2 * r, th = h + 2 * r;
    out.assign(size_t(tw) * size_t(th), 0);
    for (int dy = -r; dy <= r; ++dy)
        for (int dx = -r; dx <= r; ++dx) {
            const float k = std::clamp(reach + 1.0f - std::hypot(float(dx), float(dy)), 0.0f, 1.0f);
            if (k <= 0.0f) continue;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    unsigned char& t = out[size_t(y + r + dy) * size_t(tw) + size_t(x + r + dx)];
                    t = std::max(t, static_cast<unsigned char>(float(bmp[y * w + x]) * k));
                }
        }
    w = tw, h = th;
    return r;
}

// The HD font's e has a gap where its bar meets the bowl, a hair wide: seen as a notch once a letter is large. Filled in as
// the bar goes on, its top rising to the right (`left`, `base`: the letter's left side and its line in the bitmap; the
// parts are of a capital's height, `cap`).
static void join_e(int codepoint, unsigned char* bmp, int w, int h, float left, float base, float cap) {
    if (codepoint != 'e' && !(codepoint >= 0xE8 && codepoint <= 0xEB)) return;
    const float x0 = left + 0.15f * cap, x1 = left + 0.26f * cap, y1 = base - 0.3227f * cap;
    const auto share = [](float a, float b, int at) { return std::clamp(std::min(b, float(at + 1)) - std::max(a, float(at)), 0.0f, 1.0f); };
    for (int x = std::max(0, int(x0)); x < std::min(w, int(std::ceil(x1))); ++x) {
        const float y0 = base - (0.4135f + ((float(x) + 0.5f - left) / cap - 0.17f) * 0.0825f) * cap;
        for (int y = std::max(0, int(y0)); y < std::min(h, int(std::ceil(y1))); ++y) {
            unsigned char& p = bmp[y * w + x];
            p = std::max(p, static_cast<unsigned char>(255.0f * share(x0, x1, x) * share(y0, y1, y)));
        }
    }
}

void GlPresenter::reset_hd_atlas(float px_height) {
    if (!hd_font_tex_) glGenTextures(1, &hd_font_tex_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, hd_font_tex_);
    std::vector<uint8_t> zeros(size_t(kHdAtlasSize) * size_t(kHdAtlasSize), 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kHdAtlasSize, kHdAtlasSize, 0, GL_RED, GL_UNSIGNED_BYTE, zeros.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
    hd_atlas_px_ = px_height;
    hd_pen_x_ = 1;
    hd_pen_y_ = 1;
    hd_row_h_ = 0;
    hd_glyphs_.clear();
}

const GlPresenter::HdAtlasGlyph* GlPresenter::get_hd_glyph(uint16_t codepoint, bool thin) {
    const uint32_t key = codepoint | (thin ? 0x10000u : 0u);
    if (auto it = hd_glyphs_.find(key); it != hd_glyphs_.end()) return &it->second;
    const stbtt_fontinfo* font = game::hd_font_info();
    if (!font || !hd_font_tex_ || hd_atlas_px_ <= 0.0f) return nullptr;

    // Calibrate scale on capital 'H' height so the HD font matches the DS dialogue box proportions cleanly.
    int hx0 = 0, hy0 = 0, hx1 = 0, hy1 = 0;
    stbtt_GetCodepointBox(font, 'H', &hx0, &hy0, &hx1, &hy1);
    const float cap_units = float(hy1 - hy0);
    const float scale = (cap_units > 10.0f) ? (hd_atlas_px_ / cap_units) : stbtt_ScaleForPixelHeight(font, hd_atlas_px_ * 1.5f);
    int w = 0, h = 0, xoff = 0, yoff = 0;
    unsigned char* bmp = icons::is_icon(codepoint)  // (a button's icon, button_icons.hpp)
                             ? icons::bitmap(codepoint, hd_atlas_px_, &w, &h, &xoff, &yoff)
                             : stbtt_GetCodepointBitmap(font, scale, scale, int(codepoint), &w, &h, &xoff, &yoff);
    if (bmp && w > 0 && h > 0 && !icons::is_icon(codepoint)) {
        int ex0 = 0, ey0 = 0, ex1 = 0, ey1 = 0;
        stbtt_GetCodepointBox(font, int(codepoint), &ex0, &ey0, &ex1, &ey1);
        join_e(int(codepoint), bmp, w, h, float(ex0) * scale - float(xoff), float(-yoff), hd_atlas_px_);
    }
    std::vector<unsigned char> thick;
    HdAtlasGlyph g;
    if (bmp && w > 0 && h > 0 && !thin && !icons::is_icon(codepoint)) {
        const float reach = kHdWeight * hd_atlas_px_;
        const int r = thicken(bmp, w, h, reach, thick);
        xoff -= r, yoff -= r;
        g.pad = float(r) - reach;
    }
    g.w = w;
    g.h = h;
    g.xoff = xoff;
    g.yoff = yoff;
    if (icons::is_icon(codepoint)) {
        g.advance = float(w + std::max(0, xoff));
    } else {
        int advance = 0, bearing = 0;
        stbtt_GetCodepointHMetrics(font, int(codepoint), &advance, &bearing);
        g.advance = float(advance) * scale;
    }
    if (bmp && w > 0 && h > 0) {
        if (hd_pen_x_ + w + 1 > kHdAtlasSize) {
            hd_pen_x_ = 1;
            hd_pen_y_ += hd_row_h_ + 1;
            hd_row_h_ = 0;
        }
        if (hd_pen_y_ + h + 1 <= kHdAtlasSize) {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, hd_font_tex_);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexSubImage2D(GL_TEXTURE_2D, 0, hd_pen_x_, hd_pen_y_, w, h, GL_RED, GL_UNSIGNED_BYTE,
                            thick.empty() ? bmp : thick.data());
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glActiveTexture(GL_TEXTURE0);
            const float inv = 1.0f / float(kHdAtlasSize);
            g.u0 = float(hd_pen_x_) * inv;
            g.v0 = float(hd_pen_y_) * inv;
            g.u1 = float(hd_pen_x_ + w) * inv;
            g.v1 = float(hd_pen_y_ + h) * inv;
            g.empty = false;
            hd_pen_x_ += w + 1;
            hd_row_h_ = std::max(hd_row_h_, h);
        }
    }
    if (bmp) stbtt_FreeBitmap(bmp, nullptr);
    auto [it, _] = hd_glyphs_.emplace(key, g);
    return &it->second;
}

void GlPresenter::draw_hd_text(int layer, const Rect& where, int wide_extra, const HudMove* hud, int hud_count,
                               const Rect* clip) {
    game::hd_text_draw_list(layer, hd_scratch_);
    if (hd_scratch_.empty() || where.w <= 0.0f || where.h <= 0.0f) return;
    if (!game::hd_font_info()) return;

    const float sx = where.w / (256.0f + 2.0f * float(wide_extra));
    const float sy = where.h / 192.0f;
    // A capital's height in DS pixels (for a 16-DS-px cell): the DS letters', less what kHdWeight adds. A button's icon
    // has its own (button_icons.hpp: it stands beside the DS's letters too, with HD text off).
    constexpr float kCapDsPx = 10.6f, kIconCapDsPx = 9.2f;
    const bool letters = std::any_of(hd_scratch_.begin(), hd_scratch_.end(),
                                     [](const HdGlyph& g) { return !g.ds_drawn && !icons::is_icon(g.codepoint); });
    const float target_cap_px = std::clamp(std::round((letters ? kCapDsPx : kIconCapDsPx) * sy), 16.0f, 96.0f);
    // The atlas only grows: its glyphs are scaled to the place drawn, so a bigger atlas draws a small place
    // (the Single minimap) well, where shrinking it there and growing it back for the main screen would
    // rebuild it twice a frame.
    if (!hd_font_tex_ || target_cap_px - hd_atlas_px_ > std::max(3.0f, hd_atlas_px_ * 0.15f)) {
        reset_hd_atlas(target_cap_px);
    }

    // Clip HD text strictly to the DS screen rectangle, or the part of it shown (OpenGL scissor Y originates at window
    // bottom).
    const Rect& cr = clip ? *clip : where;
    const int sc_x = std::clamp(int(std::floor(cr.x)), 0, width_);
    const int sc_y = std::clamp(int(std::floor(float(height_) - (cr.y + cr.h))), 0, height_);
    const int sc_w = std::clamp(int(std::ceil(cr.w)), 0, width_ - sc_x);
    const int sc_h = std::clamp(int(std::ceil(cr.h)), 0, height_ - sc_y);
    glEnable(GL_SCISSOR_TEST);
    glScissor(sc_x, sc_y, sc_w, sc_h);
    const BentOver bent(*this, cr);

    glUniform1i(u_mode_, 2);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, hd_font_tex_);
    glActiveTexture(GL_TEXTURE0);

    // Each letter's DS x after any HUD move. A letter fills the place the DS gives it (hd_layout::fit), so a line has the
    // DS's length, gaps and letter widths; a button's icon keeps the game's step.
    const size_t count = hd_scratch_.size();
    hd_xs_.resize(count);
    for (size_t k = 0; k < count; ++k) {
        const HdGlyph& g = hd_scratch_[k];
        float ds_x = g.ds_x;
        for (int i = 0; i < hud_count; ++i) {
            const HudMove& m = hud[i];
            // (The whole box inside the moved piece, not just this letter: hd_text.hpp.)
            if (g.box_x0 >= float(m.x0) - 1.0f && g.box_x1 <= float(m.x1) + 1.0f && g.box_y0 >= float(m.y0) - 1.0f &&
                g.box_y1 <= float(m.y1) + 1.0f) {
                ds_x += float(m.dx);
                break;
            }
        }
        hd_xs_[k] = ds_x;
    }

    for (size_t k = 0; k < count; ++k) {
        const HdGlyph& g = hd_scratch_[k];
        if (g.ds_drawn) continue;  // (its DS pixels are in the picture; recorded for the subtitles alone)
        const HdAtlasGlyph* ag = get_hd_glyph(g.codepoint);
        if (!ag || ag->empty) continue;
        const float ds_y = g.ds_y;

        const float cell_ratio = g.cell_h / 16.0f;
        const bool icon = icons::is_icon(g.codepoint);
        const float cap = (icon ? kIconCapDsPx : kCapDsPx) * cell_ratio / hd_atlas_px_;
        const float scale_y = cap * sy;
        const float left = where.x + (hd_xs_[k] + float(wide_extra)) * sx;
        const float ink = float(ag->w) - 2.0f * ag->pad;  // (atlas pixels: without the thickening's spare edge)
        const float fit = icon ? ink * cap : hd_layout::fit(ink * cap, g.slot_w);  // DS pixels
        const float scale_x = fit * sx / std::max(ink, 1.0f);
        const float draw_w = float(ag->w) * scale_x;
        const float draw_h = float(ag->h) * scale_y;
        // (a letter in the middle of its place, an icon of its step)
        const float draw_x = left + ((icon ? std::max(1.0f, g.char_w) : g.slot_w) * sx - draw_w) * 0.5f;
        // (the DS's letters stand on the base line; ours reach a little under it)
        const float base_y = where.y + (ds_y + g.baseline - (icon ? 1.5f : 0.3f * cell_ratio)) * sy;
        const float draw_y = base_y + float(ag->yoff) * scale_y;
        // (the part of it no sprite covers: hd_cover.hpp)
        const float cut_y0 = std::max(draw_y, where.y + g.clip_y0 * sy), cut_y1 = std::min(draw_y + draw_h, where.y + g.clip_y1 * sy);
        if (cut_y1 <= cut_y0 || draw_h <= 0.0f) continue;
        const float dv = (ag->v1 - ag->v0) / draw_h, v0 = ag->v0 + (cut_y0 - draw_y) * dv, v1 = ag->v0 + (cut_y1 - draw_y) * dv;

        // Add a subtle dark shadow behind light text (white/colored on dark boxes); keep dark ink crisp on parchment.
        const float r = float((g.argb >> 16) & 0xFFu) / 255.0f;
        const float gr = float((g.argb >> 8) & 0xFFu) / 255.0f;
        const float b = float(g.argb & 0xFFu) / 255.0f;
        const float luma = 0.299f * r + 0.587f * gr + 0.114f * b;
        if (luma > 0.45f) {
            set_color(u_color_, 0x80000000u);
            quad({draw_x + 0.45f * sx, cut_y0 + 0.65f * sy, draw_w, cut_y1 - cut_y0}, ag->u0, v0, ag->u1, v1);
        }

        set_color(u_color_, g.argb);
        if (g.bold) {  // (thicker: the letter again all round its place, as the HD menus' labels are)
            static constexpr float kRound[][2] = {{-1.0f, 0.0f},  {1.0f, 0.0f},  {0.0f, -1.0f}, {0.0f, 1.0f},
                                                  {-0.7f, -0.7f}, {0.7f, -0.7f}, {-0.7f, 0.7f}, {0.7f, 0.7f}};
            const float thick = 0.18f * cell_ratio;  // DS pixels
            for (const auto& [ox, oy] : kRound)
                quad({draw_x + ox * thick * sx, cut_y0 + oy * thick * sy, draw_w, cut_y1 - cut_y0}, ag->u0, v0, ag->u1, v1);
        }
        quad({draw_x, cut_y0, draw_w, cut_y1 - cut_y0}, ag->u0, v0, ag->u1, v1);
    }

    glDisable(GL_SCISSOR_TEST);
}

void GlPresenter::draw_top_subtitles_on_bottom(const Rect& where, int wide_extra, float ui, float box) {
    game::hd_text_draw_list(0, hd_scratch_);
    if (hd_scratch_.empty() || where.w <= 0.0f || where.h <= 0.0f || !game::hd_font_info()) return;

    // Layout & styling constants (in DS screen coordinates: 256x192)
    constexpr float kDsW = 256.0f;
    constexpr float kDsH = 192.0f;
    constexpr float kBoxY0 = 139.0f;
    constexpr float kLineTopPad = 5.0f;
    constexpr float kLineSpacing = 13.5f;
    constexpr float kLineMergeTol = 3.5f;
    const float kCapDsPx = box != 0 ? 9.0f : 7.4f;
    constexpr uint32_t kOutlineColor = 0xF0000000u;

    const float sx = where.w / (kDsW + 2.0f * float(wide_extra));
    const float sy = where.h / kDsH;

    // Ensure the HD font atlas is sized for the current window scale before measuring glyphs
    const float target_cap_px = std::clamp(std::round(kCapDsPx * sy), 14.0f, 76.0f);
    if (!hd_font_tex_ || target_cap_px - hd_atlas_px_ > std::max(3.0f, hd_atlas_px_ * 0.15f)) {
        reset_hd_atlas(target_cap_px);
    }

    // In the pale box each line is laid out again at the HD font's own widths (hd_layout::tighten, #271): the
    // DS's slots are for wider letters. (HD text off, the letters the DS drew: as they ever were.)
    const bool laid = box != 0 && std::none_of(hd_scratch_.begin(), hd_scratch_.end(), [](const HdGlyph& g) { return g.ds_drawn; });
    if (laid) {
        const stbtt_fontinfo* font = game::hd_font_info();
        int hx0 = 0, hy0 = 0, hx1 = 0, hy1 = 0, space = 0, lsb = 0;
        stbtt_GetCodepointBox(font, 'H', &hx0, &hy0, &hx1, &hy1);
        const float to_ds = kCapDsPx / std::max(1.0f, float(hy1 - hy0));
        stbtt_GetCodepointHMetrics(font, ' ', &space, &lsb);
        const size_t count = hd_scratch_.size();
        hd_xs_.resize(count);
        hd_adv_.resize(count);
        for (size_t k = 0; k < count; ++k) {
            const HdGlyph& g = hd_scratch_[k];
            hd_xs_[k] = g.ds_x;
            hd_adv_[k] = std::max(1.0f, g.char_w);
            if (icons::is_icon(g.codepoint)) continue;
            int adv = 0;
            stbtt_GetCodepointHMetrics(font, int(g.codepoint), &adv, &lsb);
            if (k + 1 < count) adv += stbtt_GetCodepointKernAdvance(font, int(g.codepoint), int(hd_scratch_[k + 1].codepoint));
            hd_adv_[k] = (float(adv) * to_ds + kHdLoose) * g.cell_h / 16.0f;
        }
        hd_layout::tighten(hd_scratch_, hd_xs_, hd_adv_, float(space) * to_ds, hd_left_);
    }

    // 1. Group glyphs into horizontal lines by ds_y
    struct SubLine {
        float y = 0.0f;
        float min_x = 9999.0f;
        float max_x = -9999.0f;
        float shift_x = 0.0f;
        std::vector<size_t> indices;
    };
    std::vector<SubLine> lines;
    lines.reserve(4);

    for (size_t i = 0; i < hd_scratch_.size(); ++i) {
        const HdGlyph& g = hd_scratch_[i];
        auto it = std::find_if(lines.begin(), lines.end(),
                               [&](const SubLine& l) { return std::fabs(g.ds_y - l.y) <= kLineMergeTol; });
        if (it != lines.end()) {
            it->indices.push_back(i);
        } else {
            SubLine nl;
            nl.y = g.ds_y;
            nl.indices.reserve(32);
            nl.indices.push_back(i);
            lines.push_back(std::move(nl));
        }
    }
    if (lines.empty()) return;
    std::sort(lines.begin(), lines.end(), [](const SubLine& a, const SubLine& b) { return a.y < b.y; });

    // 2. Measure visible width per line and compute horizontal centering offset
    bool has_visible_text = false;
    for (SubLine& line : lines) {
        for (size_t idx : line.indices) {
            const HdGlyph& g = hd_scratch_[idx];
            const HdAtlasGlyph* ag = get_hd_glyph(g.codepoint, g.ds_drawn);
            if (!ag || ag->empty) continue;
            line.min_x = std::min(line.min_x, laid ? hd_left_[idx] : g.ds_x);
            line.max_x = std::max(line.max_x, laid ? hd_left_[idx] + hd_adv_[idx]
                                                       : g.ds_x + std::max(g.slot_w, float(g.char_w)));
        }
        if (line.max_x > line.min_x) {
            has_visible_text = true;
            const float lw = line.max_x - line.min_x;
            line.shift_x = (kDsW - lw) * 0.5f - line.min_x;
        }
    }
    if (!has_visible_text) return;

    // (`box`: a remark's own pale box, as LinkFarore's top_remark, PH-PC-Recomp runtime/src/single.c)
    constexpr uint32_t kInk = 0xFF2A241Au;
    float box_dy = 0;
    if (box != 0) {
        float widest = 0;
        for (const SubLine& line : lines) widest = std::max(widest, line.max_x - line.min_x);
        const float pad = 7.0f * sy, bw = widest * sx + 2 * pad, bh = (float(lines.size()) * kLineSpacing + 6.0f) * sy;
        const float by = box > 0 ? where.y + where.h * box - bh : where.y - where.h * box;
        const Rect b{where.x + (where.w - bw) * 0.5f, by, bw, bh};
        round_rect({b.x + sy * 0.6f, b.y + sy * 1.2f, b.w, b.h}, bh * 0.3f, 0x5A10140Cu);
        round_rect(b, bh * 0.3f, 0xF0F3F0E2u);
        box_dy = by - (where.y + (kBoxY0 + kLineTopPad - 2.0f) * sy);
    }

    // 3. Render centered HD glyphs with multi-directional outline + drop shadow
    const int sc_x = std::clamp(int(std::floor(where.x)), 0, width_);
    const int sc_y = std::clamp(int(std::floor(float(height_) - (where.y + where.h))), 0, height_);
    const int sc_w = std::clamp(int(std::ceil(where.w)), 0, width_ - sc_x);
    const int sc_h = std::clamp(int(std::ceil(where.h)), 0, height_ - sc_y);
    glEnable(GL_SCISSOR_TEST);
    glScissor(sc_x, sc_y, sc_w, sc_h);

    glUniform1i(u_mode_, 2);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, hd_font_tex_);
    glActiveTexture(GL_TEXTURE0);

    static constexpr float kOutlineOffsets[][2] = {
        {-1.0f, 0.0f},  {1.0f, 0.0f},  {0.0f, -1.0f}, {0.0f, 1.0f},
        {-0.7f, -0.7f}, {0.7f, -0.7f}, {-0.7f, 0.7f}, {0.7f, 0.7f},
        {1.4f, 1.6f},  // drop shadow
    };
    const float inv_atlas_px = 1.0f / hd_atlas_px_;
    const float baseline_scale = kCapDsPx / 9.2f;

    for (size_t l = 0; l < lines.size(); ++l) {
        const SubLine& line = lines[l];
        const float line_ds_y = kBoxY0 + kLineTopPad + float(l) * kLineSpacing;
        for (size_t idx : line.indices) {
            const HdGlyph& g = hd_scratch_[idx];
            const HdAtlasGlyph* ag = get_hd_glyph(g.codepoint, g.ds_drawn);
            if (!ag || ag->empty) continue;

            const float cell_ratio = g.cell_h / 16.0f;
            const float scale_x = kCapDsPx * cell_ratio * sx * inv_atlas_px;
            const float scale_y = kCapDsPx * cell_ratio * sy * inv_atlas_px;
            const float slot_left = where.x + (g.ds_x + line.shift_x + float(wide_extra)) * sx;
            const float slot_w = std::max(1.0f, g.slot_w) * sx;
            const float max_w = std::max(slot_w, std::max(1.0f, g.char_w) * sx) * 1.08f;

            const float draw_w = std::min(float(ag->w) * scale_x, max_w);
            const float draw_h = float(ag->h) * scale_y;
            const float draw_x = slot_left + (slot_w - draw_w) * 0.5f;
            const float base_y = where.y + (line_ds_y + g.baseline * baseline_scale - 1.0f) * sy + box_dy;
            const float draw_y = base_y + float(ag->yoff) * scale_y;
            if (box != 0) {  // (dark letters; a coloured word keeps its colour)
                const int r = int(g.argb >> 16 & 0xFF), gr = int(g.argb >> 8 & 0xFF), bl = int(g.argb & 0xFF);
                const bool plain = std::max({r, gr, bl}) - std::min({r, gr, bl}) < 48;
                set_color(u_color_, plain ? kInk : g.argb);
                if (!laid) {
                    quad({draw_x, draw_y, draw_w, draw_h}, ag->u0, ag->v0, ag->u1, ag->v1);
                    continue;
                }
                const float full_w = float(ag->w) * scale_x;
                const float left = where.x + (hd_left_[idx] + line.shift_x + float(wide_extra)) * sx;
                const float at = icons::is_icon(g.codepoint) ? left + (hd_adv_[idx] * sx - full_w) * 0.5f
                                                             : left + float(ag->xoff) * scale_x;
                quad({at, draw_y, full_w, draw_h}, ag->u0, ag->v0, ag->u1, ag->v1);
                continue;
            }

            set_color(u_color_, kOutlineColor);
            for (const auto& [ox, oy] : kOutlineOffsets) {
                quad({draw_x + ox * ui, draw_y + oy * ui, draw_w, draw_h}, ag->u0, ag->v0, ag->u1, ag->v1);
            }

            const uint32_t color = (g.argb & 0x00FFFFFFu) == 0 ? 0xFFFFFFFFu : g.argb;
            set_color(u_color_, color);
            quad({draw_x, draw_y, draw_w, draw_h}, ag->u0, ag->v0, ag->u1, ag->v1);
        }
    }

    glDisable(GL_SCISSOR_TEST);
}

void GlPresenter::fill(const Rect& where, uint32_t argb) {
    glUniform1i(u_mode_, 1);
    set_color(u_color_, argb);
    quad(where, 0, 0, 0, 0);
}

void GlPresenter::soft_shadow(const Rect& box, float reach, uint32_t argb) {
    glUniform1i(u_mode_, 6);
    set_color(u_color_, argb);
    glUniform4f(u_rect_, box.x, box.y, box.x + box.w, box.y + box.h);
    glUniform1f(u_radius_, reach);
    quad({box.x - reach, box.y - reach, box.w + 2.0f * reach, box.h + 2.0f * reach}, 0, 0, 1, 1);
}

void GlPresenter::set_sprite_atlas(const SpriteAtlas& atlas) {
    if (atlas.width <= 0 || atlas.height <= 0) return;
    if (!sprite_tex_) glGenTextures(1, &sprite_tex_);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, sprite_tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, atlas.width, atlas.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas.rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
    sprite_w_ = atlas.width, sprite_h_ = atlas.height;
}

void GlPresenter::update_sprite(const SpriteRect& r, const uint32_t* rgba) {
    if (!sprite_tex_ || r.w <= 0 || !rgba) return;
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, sprite_tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, r.x, r.y, r.w, r.h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glActiveTexture(GL_TEXTURE0);
}

void GlPresenter::sprite(const SpriteRect& src, const Rect& dst, bool silhouette, uint32_t silhouette_argb, float alpha,
                         float angle) {
    if (!sprite_tex_ || src.w <= 0) return;
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, sprite_tex_);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(u_mode_, 7);
    set_color(u_color_, silhouette_argb);
    glUniform1f(u_radius_, silhouette ? 1.0f : 0.0f);
    glUniform1f(u_border_, alpha);
    const float sw = float(sprite_w_), sh = float(sprite_h_);
    quad(dst, float(src.x) / sw, float(src.y) / sh, float(src.x + src.w) / sw, float(src.y + src.h) / sh, angle);
}

void GlPresenter::set_rom_font(const RomFont& font) {
    if (!font.ok()) return;
    if (!rom_font_tex_) glGenTextures(1, &rom_font_tex_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, rom_font_tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, font.atlas_w, font.atlas_h, 0, GL_RED, GL_UNSIGNED_BYTE, font.coverage.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
    rom_font_ = font;
    rom_font_.coverage.assign(1, 0);
}

float GlPresenter::rom_text_width(float scale, const std::string& s) const {
    if (!rom_font_tex_) return 10.0f * scale * float(s.size());
    float w = 0;
    for (const unsigned char c : s) {
        const RomFont::Glyph& g = rom_font_.glyph[c];
        w += float(g.ok ? g.advance : rom_font_.cell_w / 2) * scale;
    }
    return w;
}

float GlPresenter::rom_text(float x, float y, float scale, const std::string& s, uint32_t argb) {
    if (!rom_font_tex_) return text(x, y + 3.0f * scale, 10.0f * scale, s, argb);
    glUniform1i(u_mode_, 2);
    set_color(u_color_, argb);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, rom_font_tex_);
    glActiveTexture(GL_TEXTURE0);
    const float aw = float(rom_font_.atlas_w), ah = float(rom_font_.atlas_h);
    float cx = x;
    for (const unsigned char c : s) {
        const RomFont::Glyph& g = rom_font_.glyph[c];
        if (g.ok && g.width > 0) {
            const float u0 = float(rom_font_.cell_x(c)), v0 = float(rom_font_.cell_y(c));
            quad({cx + float(g.left) * scale, y, float(g.width) * scale, float(rom_font_.cell_h) * scale}, u0 / aw, v0 / ah,
                 (u0 + float(g.width)) / aw, (v0 + float(rom_font_.cell_h)) / ah);
        }
        cx += float(g.ok ? g.advance : rom_font_.cell_w / 2) * scale;
    }
    return cx - x;
}

const GlPresenter::LabelGlyph* GlPresenter::get_label_glyph(uint32_t codepoint) {
    if (auto it = label_glyphs_.find(codepoint); it != label_glyphs_.end()) return &it->second;
    const stbtt_fontinfo* font = game::ui_font_info();
    if (!font) return nullptr;
    if (!label_tex_) {
        glGenTextures(1, &label_tex_);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, label_tex_);
        std::vector<uint8_t> zeros(size_t(kLabelAtlas) * size_t(kLabelAtlas), 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kLabelAtlas, kLabelAtlas, 0, GL_RED, GL_UNSIGNED_BYTE, zeros.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glActiveTexture(GL_TEXTURE0);
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetCodepointBox(font, 'H', &x0, &y0, &x1, &y1);
        label_scale_ = y1 - y0 > 10 ? kLabelPx / float(y1 - y0) : stbtt_ScaleForPixelHeight(font, kLabelPx * 1.4f);
    }
    LabelGlyph lg;
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(font, int(codepoint), &adv, &lsb);
    const bool icon = icons::is_icon(codepoint);  // (a button's, button_icons.hpp)
    lg.advance = icon ? icons::advance(codepoint, kLabelPx) : float(adv) * label_scale_;
    int w = 0, h = 0, xoff = 0, yoff = 0;
    unsigned char* bmp = icon ? icons::bitmap(codepoint, kLabelPx, &w, &h, &xoff, &yoff)
                              : stbtt_GetCodepointBitmap(font, label_scale_, label_scale_, int(codepoint), &w, &h, &xoff, &yoff);
    HdAtlasGlyph& g = lg.g;
    g.w = w, g.h = h, g.xoff = xoff, g.yoff = yoff;
    if (bmp && w > 0 && h > 0) {
        if (label_pen_x_ + w + 1 > kLabelAtlas) label_pen_x_ = 1, label_pen_y_ += label_row_h_ + 1, label_row_h_ = 0;
        if (label_pen_y_ + h + 1 <= kLabelAtlas) {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, label_tex_);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexSubImage2D(GL_TEXTURE_2D, 0, label_pen_x_, label_pen_y_, w, h, GL_RED, GL_UNSIGNED_BYTE, bmp);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glActiveTexture(GL_TEXTURE0);
            const float inv = 1.0f / float(kLabelAtlas);
            g.u0 = float(label_pen_x_) * inv, g.v0 = float(label_pen_y_) * inv;
            g.u1 = float(label_pen_x_ + w) * inv, g.v1 = float(label_pen_y_ + h) * inv;
            g.empty = false;
            label_pen_x_ += w + 1;
            label_row_h_ = std::max(label_row_h_, h);
        }
    }
    if (bmp) stbtt_FreeBitmap(bmp, nullptr);
    return &label_glyphs_.emplace(codepoint, lg).first->second;
}

float GlPresenter::label(float x, float y, float cap, const std::string& s, uint32_t fill, uint32_t fill_top,
                         uint32_t outline, float outline_px, float alpha, bool draw) {
    // (UTF-8 to code points: the copyright sign and the like)
    std::vector<uint32_t> cps;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = c;
        int n = 1;
        if (c >= 0xF0 && i + 3 < s.size()) cp = c & 7u, n = 4;
        else if (c >= 0xE0 && i + 2 < s.size()) cp = c & 15u, n = 3;
        else if (c >= 0xC0 && i + 1 < s.size()) cp = c & 31u, n = 2;
        for (int k = 1; k < n; k++) cp = cp << 6 | (static_cast<unsigned char>(s[i + size_t(k)]) & 63u);
        cps.push_back(cp);
        i += size_t(n);
    }
    const float k = cap / kLabelPx;
    float w = 0;
    for (uint32_t cp : cps)
        if (const LabelGlyph* g = get_label_glyph(cp)) w += g->advance * k;
    if (!draw || w <= 0 || alpha <= 0) return w;
    glUniform1i(u_mode_, 2);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, label_tex_);
    glActiveTexture(GL_TEXTURE0);
    const auto pass = [&](float dx, float dy, uint32_t argb) {
        set_color(u_color_, (argb & 0x00FFFFFFu) | uint32_t(float(argb >> 24) * std::clamp(alpha, 0.0f, 1.0f)) << 24);
        float pen = x;
        for (uint32_t cp : cps) {
            const LabelGlyph* lg = get_label_glyph(cp);
            if (!lg) continue;
            const HdAtlasGlyph& g = lg->g;
            if (!g.empty)  // (the baseline is `cap` below y: the capitals' tops at y)
                quad({pen + float(g.xoff) * k + dx, y + cap + float(g.yoff) * k + dy, float(g.w) * k, float(g.h) * k}, g.u0,
                     g.v0, g.u1, g.v1);
            pen += lg->advance * k;
        }
    };
    if (outline >> 24 && outline_px > 0) {
        const float o = outline_px, d = outline_px * 0.7071f;
        const float offs[8][2] = {{o, 0}, {-o, 0}, {0, o}, {0, -o}, {d, d}, {-d, d}, {d, -d}, {-d, -d}};
        for (const auto& f : offs) pass(f[0], f[1], outline);
    }
    pass(0, 0, fill);
    if (fill_top >> 24 && fill_top != fill) {  // (the upper half of the capitals in the other colour)
        const int sy = std::clamp(int(std::lround(float(height_) - (y + cap * 0.5f))), 0, height_);
        glEnable(GL_SCISSOR_TEST);
        glScissor(0, sy, width_, height_ - sy);
        pass(0, 0, fill_top);
        glDisable(GL_SCISSOR_TEST);
    }
    return w;
}

void GlPresenter::round_box(const Rect& r, float radius, uint32_t argb) {
    radius = std::clamp(radius, 0.0f, std::min(r.w, r.h) * 0.5f);
    if (radius < 1.0f) return fill(r, argb);
    // (the middle, then the side bands, then each corner as rows of a quarter circle)
    fill({r.x, r.y + radius, r.w, r.h - 2 * radius}, argb);
    const int rows = std::max(2, int(radius / 1.5f));
    const float step = radius / float(rows);
    for (int i = 0; i < rows; i++) {
        const float yc = radius - (float(i) + 0.5f) * step;  // (from the circle's centre)
        const float inset = radius - std::sqrt(std::max(0.0f, radius * radius - yc * yc));
        const float top = r.y + float(i) * step, bottom = r.y + r.h - float(i + 1) * step;
        fill({r.x + inset, top, r.w - 2 * inset, step}, argb);
        fill({r.x + inset, bottom, r.w - 2 * inset, step}, argb);
    }
}

float GlPresenter::text(float x, float y, float size, const std::string& s, uint32_t argb) {
    const auto letters = [&] {
        glUniform1i(u_mode_, 2);
        set_color(u_color_, argb);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, font_tex_);
        glActiveTexture(GL_TEXTURE0);
    };
    letters();
    float cx = x;
    for (size_t i = 0; i < s.size(); i++) {
        if (const std::string icon = s.substr(i, 3); icons::starts_with_icon(icon)) {  // (a button's, button_icons.hpp)
            const float cap = size * 1.6f / icons::kTimesCapital, w = label(0, 0, cap, icon, 0, 0, 0, 0, 1, false);
            label(cx + (icons::kCells * size - w) / 2, y + (size - cap) / 2, cap, icon, argb);
            letters();
            cx += icons::kCells * size;
            i += 2;
            continue;
        }
        const unsigned char b0 = static_cast<unsigned char>(s[i]);
        uint32_t cp = b0;
        if (b0 >= 0xC0) {
            if ((b0 & 0xE0) == 0xC0 && i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xC0) == 0x80) {
                cp = ((b0 & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
                i += 1;
            } else {
                while (i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xC0) == 0x80) i++;
                cp = '?';
            }
        }
        const unsigned char c = (cp < 128 || (cp >= 0xA0 && cp <= 0xFF)) ? static_cast<unsigned char>(cp) : '?';
        const float u0 = float(c % 16) * 8.0f / 128.0f, v0 = float(c / 16) * 8.0f / 128.0f;
        quad({cx, y, size, size}, u0, v0, u0 + 8.0f / 128.0f, v0 + 8.0f / 128.0f);
        cx += size;
    }
    return cx - x;
}

void GlPresenter::round_rect(const Rect& where, float radius, uint32_t argb, float border) {
    if (where.w <= 0 || where.h <= 0) return;
    glUniform1i(u_mode_, 3);
    set_color(u_color_, argb);
    glUniform4f(u_rect_, where.x, where.y, where.w, where.h);
    glUniform1f(u_radius_, std::clamp(radius, 0.0f, std::min(where.w, where.h) / 2));
    glUniform1f(u_border_, border);
    quad(where, 0, 0, 0, 0);
}

void GlPresenter::triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t argb) {
    glUniform1i(u_mode_, 1);
    set_color(u_color_, argb);
    const float v[12] = {x0, y0, 0, 0, x1, y1, 0, 0, x2, y2, 0, 0};
    glDrawArrays(GL_TRIANGLES, vertices(v, 3), 3);
}

void GlPresenter::clip(const Rect* where) {
    if (!where) {
        glDisable(GL_SCISSOR_TEST);
        return;
    }
    // (window pixels, top down; the scissor counts from the bottom)
    const int x0 = std::max(0, int(std::floor(where->x))), x1 = std::min(width_, int(std::ceil(where->x + where->w)));
    const int y0 = std::max(0, int(std::floor(where->y + shift_)));
    const int y1 = std::min(height_, int(std::ceil(where->y + shift_ + where->h)));
    glEnable(GL_SCISSOR_TEST);
    glScissor(x0, height_ - y1, std::max(0, x1 - x0), std::max(0, y1 - y0));
}

const GlPresenter::HdAtlasGlyph* GlPresenter::ui_glyph(uint32_t codepoint, int px) {
    const uint64_t key = uint64_t(px) << 32 | codepoint;
    if (auto it = ui_glyphs_.find(key); it != ui_glyphs_.end()) return &it->second;
    const stbtt_fontinfo* font = game::ui_font_info();
    if (!font) return nullptr;
    if (!ui_font_tex_) {
        glGenTextures(1, &ui_font_tex_);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, ui_font_tex_);
        std::vector<uint8_t> zeros(size_t(kUiAtlasSize) * size_t(kUiAtlasSize), 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kUiAtlasSize, kUiAtlasSize, 0, GL_RED, GL_UNSIGNED_BYTE, zeros.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glActiveTexture(GL_TEXTURE0);
    }
    const float scale = ui_font_scale(font, float(px));
    int w = 0, h = 0, xoff = 0, yoff = 0;
    unsigned char* bmp = px & kCrisp ? crisp_bitmap(font, px & ~kCrisp, codepoint, &w, &h, &xoff, &yoff)
                         : icons::is_icon(codepoint)  // (a button's icon, button_icons.hpp)
                             ? icons::bitmap(codepoint, ui_cap_height(font, float(px)), &w, &h, &xoff, &yoff)
                             : stbtt_GetCodepointBitmap(font, scale, scale, int(codepoint), &w, &h, &xoff, &yoff);
    HdAtlasGlyph g;
    g.w = w, g.h = h, g.xoff = xoff, g.yoff = yoff;
    if (bmp && w > 0 && h > 0) {
        if (ui_pen_x_ + w + 1 > kUiAtlasSize) ui_pen_x_ = 1, ui_pen_y_ += ui_row_h_ + 1, ui_row_h_ = 0;
        if (ui_pen_y_ + h + 1 > kUiAtlasSize) {  // full: start again (what is drawn this frame is drawn already)
            ui_glyphs_.clear();
            ui_pen_x_ = ui_pen_y_ = 1, ui_row_h_ = 0;
        }
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, ui_font_tex_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, ui_pen_x_, ui_pen_y_, w, h, GL_RED, GL_UNSIGNED_BYTE, bmp);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glActiveTexture(GL_TEXTURE0);
        const float inv = 1.0f / float(kUiAtlasSize);
        g.u0 = float(ui_pen_x_) * inv, g.v0 = float(ui_pen_y_) * inv;
        g.u1 = float(ui_pen_x_ + w) * inv, g.v1 = float(ui_pen_y_ + h) * inv;
        g.empty = false;
        ui_pen_x_ += w + 1;
        ui_row_h_ = std::max(ui_row_h_, h);
    }
    if (bmp) stbtt_FreeBitmap(bmp, nullptr);
    return &ui_glyphs_.emplace(key, g).first->second;
}

float GlPresenter::sharp_label(float x, float cy, float cap, const std::string& s, uint32_t fill, uint32_t outline,
                               float outline_px, bool draw) {
    const stbtt_fontinfo* font = game::ui_font_info();
    if (!font) return 0;
    const std::vector<uint32_t> cps = utf8_codepoints(s);
    // (an icon alone is as high as asked; letters, the height that fits their stems)
    const int rows = cps.size() == 1 && icons::is_icon(cps[0]) ? std::max(1, int(std::lround(cap))) : crisp_cap(font, cap);
    const float left = std::round(x), baseline = std::round(cy - float(rows) / 2) + float(rows);
    const auto pass = [&](float dx, float dy, uint32_t argb, bool show) {
        float pen = 0;
        for (size_t i = 0; i < cps.size(); i++) {
            const HdAtlasGlyph* g = show ? ui_glyph(cps[i], rows | kCrisp) : nullptr;
            if (g && !g->empty) {
                glUniform1i(u_mode_, 2);
                set_color(u_color_, argb);
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, ui_font_tex_);
                glActiveTexture(GL_TEXTURE0);
                quad({left + std::round(pen) + float(g->xoff) + dx, baseline + float(g->yoff) + dy, float(g->w), float(g->h)}, g->u0, g->v0,
                     g->u1, g->v1);
            }
            pen += crisp_advance(font, rows, cps[i], i + 1 < cps.size() ? cps[i + 1] : 0);
        }
        return pen;
    };
    if (!draw) return pass(0, 0, 0, false);
    if (const float o = std::round(outline_px); outline >> 24 && o > 0) {
        const float d = std::max(1.0f, std::round(o * 0.7071f));
        const float offs[8][2] = {{o, 0}, {-o, 0}, {0, o}, {0, -o}, {d, d}, {-d, d}, {d, -d}, {-d, -d}};
        for (const auto& f : offs) pass(f[0], f[1], outline, true);
    }
    return pass(0, 0, fill, true);
}

float GlPresenter::ui_text(float x, float cy, float px, const std::string& s, uint32_t argb, int align) {
    const float width = ui_text_width(px, s);
    if (align == 1) x -= width / 2;
    else if (align == 2) x -= width;
    const stbtt_fontinfo* font = game::ui_font_info();
    if (!font) {  // (the 8x8 font: its letters as wide as tall)
        const float size = px * kUiFallbackScale;
        text(std::round(x), std::round(cy - size / 2), size, s, argb);
        return width;
    }
    const int ipx = ui_font_px(px);
    const float scale = ui_font_scale(font, float(ipx));
    const float baseline = std::round(cy + ui_cap_height(font, float(ipx)) / 2);
    float pen = x;
    uint32_t prev = 0;
    for (uint32_t c : utf8_codepoints(s)) {
        if (prev) pen += float(stbtt_GetCodepointKernAdvance(font, int(prev), int(c))) * scale;
        const HdAtlasGlyph* g = ui_glyph(c, ipx);
        if (g && !g->empty) {
            glUniform1i(u_mode_, 2);
            set_color(u_color_, argb);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, ui_font_tex_);
            glActiveTexture(GL_TEXTURE0);
            quad({std::round(pen) + float(g->xoff), baseline + float(g->yoff), float(g->w), float(g->h)}, g->u0, g->v0,
                 g->u1, g->v1);
        }
        pen += ui_advance(font, float(ipx), c);
        prev = c;
    }
    return width;
}

void GlPresenter::set_ui_image(int slot, int w, int h, const uint32_t* argb, bool smooth, UiImageLook look) {
    if (slot < 0 || slot >= kUiImages) return;
    unsigned& t = ui_image_tex_[slot];
    ui_image_w_[slot] = w > 0 && h > 0 && argb ? w : 0;
    ui_image_smooth_[slot] = smooth;
    ui_image_look_[slot] = look;
    if (w <= 0 || h <= 0 || !argb) {
        if (t) glDeleteTextures(1, &t), t = 0;
        return;
    }
    std::vector<uint8_t> rgba(size_t(w) * size_t(h) * 4);
    for (size_t i = 0; i < size_t(w) * size_t(h); i++) {
        const uint32_t p = argb[i];
        rgba[i * 4 + 0] = uint8_t(p >> 16), rgba[i * 4 + 1] = uint8_t(p >> 8), rgba[i * 4 + 2] = uint8_t(p);
        rgba[i * 4 + 3] = uint8_t(p >> 24);
        if (look == UiImageLook::kDrawing)
            for (size_t c = 0; c < 3; c++) rgba[i * 4 + c] = uint8_t((rgba[i * 4 + c] * (p >> 24) + 127) / 255);
    }
    if (!t) glGenTextures(1, &t);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (smooth) glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
}

void GlPresenter::ui_image(int slot, const Rect& where, float alpha) {
    if (slot < 0 || slot >= kUiImages || !ui_image_tex_[slot]) return;
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, ui_image_tex_[slot]);
    // (drawn smaller than it is: smooth, else its pixels stay sharp)
    const GLint filter = where.w < float(ui_image_w_[slot]) - 0.5f ? GL_LINEAR : GL_NEAREST;
    if (!ui_image_smooth_[slot]) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    }
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(u_mode_, ui_image_look_[slot] == UiImageLook::kPixels ? 10 : ui_image_look_[slot] == UiImageLook::kDrawing ? 11 : 4);
    set_color(u_color_, (uint32_t(std::clamp(alpha, 0.0f, 1.0f) * 255.0f) << 24) | 0xFFFFFF);
    quad(where, 0, 0, 1, 1);
}

void GlPresenter::ui_image_part(int slot, const Rect& where, float u0, float v0, float u1, float v1, float alpha, float angle) {
    if (slot < 0 || slot >= kUiImages || !ui_image_tex_[slot]) return;
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, ui_image_tex_[slot]);
    // (at its own size or a whole number of times larger, its pixels stay sharp; else smooth)
    const float times = where.w / std::max(1.0f, (u1 - u0) * float(ui_image_w_[slot]));
    const GLint filter = times > 0.99f && std::abs(times - std::round(times)) < 0.01f ? GL_NEAREST : GL_LINEAR;
    if (!ui_image_smooth_[slot]) {  // (a smooth one keeps its own: set_ui_image())
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    }
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(u_mode_, ui_image_look_[slot] == UiImageLook::kPixels ? 10 : ui_image_look_[slot] == UiImageLook::kDrawing ? 11 : 4);
    set_color(u_color_, (uint32_t(std::clamp(alpha, 0.0f, 1.0f) * 255.0f) << 24) | 0xFFFFFF);
    quad(where, u0, v0, u1, v1, angle);
}

void GlPresenter::set_thumbnail(int slot, const uint32_t* pixels) {
    if (slot < 0 || slot * 2 + 1 >= kThumbLayers || !pixels) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, thumb_tex_);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, slot * 2, 256, 192, 2, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, pixels);
}

void GlPresenter::thumbnail(int slot, int layer, const Rect& where) {
    if (slot < 0 || slot * 2 + 1 >= kThumbLayers) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, thumb_tex_);
    glUniform1i(u_mode_, 0);
    glUniform1f(u_layer_, float(slot * 2 + layer));
    glUniform1i(u_swap_, kEs ? 1 : 0);
    quad(where, 0, 0, 1, 1);
    glUniform1i(u_swap_, 0);
}

bool GlPresenter::read_window(std::vector<uint32_t>& out, int& width, int& height) {
    const int w = width_, h = height_;
    if (w <= 0 || h <= 0) return false;
    out.resize(size_t(w) * size_t(h));
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, out.data());
    for (int y = 0; y < h / 2; y++)
        for (int x = 0; x < w; x++) std::swap(out[size_t(y) * size_t(w) + size_t(x)], out[size_t(h - 1 - y) * size_t(w) + size_t(x)]);
    for (uint32_t& p : out) {
        if (kEs) p = (p & 0xFF00FF00u) | (p & 0xFFu) << 16 | (p >> 16 & 0xFFu);
        p |= 0xFF000000u;
    }
    width = w, height = h;
    return true;
}

void GlPresenter::set_vsync(bool on) {
    if (on == vsync_asked_) return;
    vsync_asked_ = on;
    const bool ok = SDL_GL_SetSwapInterval(on ? 1 : 0);
    vsync_ = on && ok;
    if (ok) std::fprintf(stderr, "video: vsync %s\n", on ? "on" : "off");
    else std::fprintf(stderr, "video: vsync %s failed: %s\n", on ? "on" : "off", SDL_GetError());
}

void GlPresenter::flush() { glFlush(); }

void GlPresenter::end() {
    if (!context_) return;  // (recover() has not managed yet)
#if defined(NTR_GL_DIAGNOSTICS)
    // OpenGL error polling can force driver work on some phones; enable only for diagnosis.
    for (GLenum e; errors_logged_ < 40 && (e = glGetError()) != GL_NO_ERROR;)
        std::fprintf(stderr, "video: OpenGL error 0x%04x (%d logged)\n", unsigned(e), ++errors_logged_);
#endif
    glBindVertexArray(0);
    glUseProgram(0);
    const uint64_t swap_start = SDL_GetTicksNS();
    const bool swapped = SDL_GL_SwapWindow(window_);
    swap_ms_ = double(SDL_GetTicksNS() - swap_start) / 1e6;
    if (!swapped) {
        if (errors_logged_ < 40) {
            std::fprintf(stderr, "video: SDL_GL_SwapWindow failed: %s\n", SDL_GetError());
            ++errors_logged_;
        }
    }
    // (now and then on a phone also when the swap says nothing: a driver may take pictures for a context it has lost)
    if (!swapped || (kEs && ++swaps_ >= 60)) swaps_ = 0, check_lost();
}

bool GlPresenter::read_screens(const ntr::Frame& frame, std::vector<uint32_t>& out, int& width, int& height) {
    if (frame.top && frame.bottom) {
        width = 256;
        height = 384;
        out.resize(size_t(width) * height);
        std::memcpy(out.data(), frame.top, sizeof(uint32_t) * 256 * 192);
        std::memcpy(out.data() + 256 * 192, frame.bottom, sizeof(uint32_t) * 256 * 192);
        return true;
    }
    if (!frame.gl_texture) return false;
    int w = 0, h = 0;
    glBindTexture(GL_TEXTURE_2D_ARRAY, frame.gl_texture);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_HEIGHT, &h);
    if (w <= 0 || h <= 0) return false;
    width = w;
    height = h * 2;
    out.resize(size_t(w) * h * 2);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    for (int layer = 0; layer < 2; layer++) {
        glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, frame.gl_texture, 0, layer);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(0, 0, w, h, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, out.data() + size_t(layer) * w * h);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    if (kEs)  // (RGBA bytes: to 0xAARRGGBB)
        for (uint32_t& p : out) p = (p & 0xFF00FF00u) | (p & 0xFFu) << 16 | (p >> 16 & 0xFFu);
    return true;
}

bool GlPresenter::read_continue_screen(const ntr::Frame& frame, int layer, std::vector<uint32_t>& out, int& width,
                                       int& height) {
    if (!program_ || layer < 0 || layer > 1 || !(frame.gl_texture || (frame.top && frame.bottom))) return false;
    int source = 1;  // the software renderer pointers are DS size
    if (frame.gl_texture) {
        int w = 0, h = 0;
        glBindTexture(GL_TEXTURE_2D_ARRAY, frame.gl_texture);
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 0, GL_TEXTURE_HEIGHT, &h);
        if (w <= 0 || h < 192 || h % 192) return false;
        source = h / 192;
    }
    const bool wide = frame.gl_texture && frame.wide_extra > 0 && layer == frame.wide_layer;
    const int scale = continue_capture::canvas_scale(source);
    const int w = (256 + (wide ? 2 * frame.wide_extra : 0)) * scale, h = 192 * scale;
    int most = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &most);
    if (most > 0 && (w > most || h > most)) return false;

    // One texture and framebuffer, made and let go here: a capture at quit keeps no state of its own.
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glGenFramebuffers(1, &fbo);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    const bool whole = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (!whole) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);
        return false;
    }
    const int was_w = width_, was_h = height_;
    begin_to(fbo, w, h);
    // Nearest: at the renderer's own scale this is its pixels exactly, below 4x their exact blocks (no detail
    // invented, none blurred away). No menu, FPS counter, touch zones or layout boards: the screen and its words.
    screen(frame, layer, {0, 0, float(w), float(h)}, false, wide);
    HudMove hud[32]{};
    const int hud_count = wide ? std::clamp(frame.hud_moves, 0, 32) : 0;
    for (int i = 0; i < hud_count; i++) {
        const auto& m = frame.hud_move[i];
        hud[i] = {m.x0, m.y0, m.x1, m.y1, m.dx};
    }
    draw_hd_text(layer, {0, 0, float(w), float(h)}, wide ? frame.wide_extra : 0, hud_count ? hud : nullptr, hud_count);
    out.resize(size_t(w) * h);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(0, 0, w, h, kEs ? GL_RGBA : GL_BGRA, GL_UNSIGNED_BYTE, out.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    width_ = was_w, height_ = was_h;  // (the next begin() sets the rest, as it always does)
    // A framebuffer reads back bottom row first; the picture is rows top to bottom.
    for (int y = 0; y < h / 2; y++)
        for (int x = 0; x < w; x++) std::swap(out[size_t(y) * w + x], out[size_t(h - 1 - y) * w + x]);
    if (kEs)  // (RGBA bytes: to 0xAARRGGBB)
        for (uint32_t& p : out) p = (p & 0xFF00FF00u) | (p & 0xFFu) << 16 | (p >> 16 & 0xFFu);
    width = w, height = h;
    return true;
}

void set_gl_attributes() {
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
#ifdef __ANDROID__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
}

void GlPresenter::release() { SDL_GL_MakeCurrent(window_, nullptr); }

bool GlPresenter::acquire() {
    lost_ = !SDL_GL_MakeCurrent(window_, context_) || SDL_GL_GetCurrentContext() != context_ || !program_ ||
            !glIsProgram(program_) || !vao_ || !glIsVertexArray(vao_);
    return !lost_;
}

// A lost context has no objects: the display's own program is none of its any more. (Asked only of the current context:
// without one the answer is no as well.)
void GlPresenter::check_lost() const {
    if (!lost_ && context_ && SDL_GL_GetCurrentContext() == context_ && !glIsProgram(program_)) lost_ = true;
}

void GlPresenter::lose_for_test(bool hang) {
#ifdef __ANDROID__
    std::fprintf(stderr, "video: test: the graphics context is lost now (%s)\n", hang ? "a GPU hang" : "let go");
    if (!hang) {
        eglMakeCurrent(eglGetCurrentDisplay(), EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        return;
    }
    const char* src = "#version 310 es\n"
                      "layout(local_size_x = 64) in;\n"
                      "layout(std430, binding = 0) coherent buffer B { uint v[]; };\n"
                      "void main() { uint i = 1u; while (v[64] == 0u) { v[gl_LocalInvocationIndex] += i; i++; } }\n";
    const unsigned s = glCreateShader(GL_COMPUTE_SHADER), p = glCreateProgram();
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    glAttachShader(p, s);
    glLinkProgram(p);
    int ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok || !glDispatchCompute) {
        std::fprintf(stderr, "video: test: no compute shader for the hang here\n");
        return;
    }
    const std::vector<uint32_t> zero(65, 0);
    unsigned b = 0;
    glGenBuffers(1, &b);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, b);
    glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(zero.size() * 4), zero.data(), GL_DYNAMIC_COPY);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, b);
    glUseProgram(p);
    glDispatchCompute(1024, 1, 1);
    glFlush();
#else
    (void)hang;
    std::fprintf(stderr, "video: test: losing the graphics context is for the phone only\n");
#endif
}

bool GlPresenter::recover(std::string& error) {
    // A context lost by Android invalidates all GL names. Abandon those names instead of
    // deleting them in the replacement context, then create a fresh presenter context.
    lost_ = true;  // (until all of it is made again)
    SDL_GL_MakeCurrent(window_, nullptr);
    if (context_) SDL_GL_DestroyContext(context_);  // (the lost one keeps its memory until then)
    context_ = nullptr;
    program_ = vao_ = vbo_ = soft_tex_ = font_tex_ = hd_font_tex_ = read_fbo_ = thumb_tex_ = 0;
    ui_font_tex_ = 0;
    ui_glyphs_.clear();
    for (unsigned& t : ui_image_tex_) t = 0;
    for (int& w : ui_image_w_) w = 0;
    drop_ahead(false);
    upscaler_.abandon();
    held_tex_[0] = held_tex_[1] = held_fbo_ = 0, held_w_ = held_h_ = 0;
    wait_tex_ = 0, waiting_ = false;
    sprite_tex_ = 0, sprite_w_ = sprite_h_ = 0;
    rom_font_tex_ = 0, rom_font_ = RomFont{};
    for (FilterProgram& fp : filter_programs_) fp = FilterProgram{};
    next_tex_[0] = next_tex_[1] = 0, changing_ = false;
    for (unsigned& t : blur_tex_) t = 0;
    kept_tex_ = 0, kept_w_ = kept_h_ = 0;
    label_tex_ = 0;
    for (int i = 0; i < kImageSlots; i++) image_tex_[i] = 0, image_w_[i] = image_h_[i] = 0;
    label_glyphs_.clear();
    label_pen_x_ = label_pen_y_ = 1, label_row_h_ = 0;
    hd_atlas_px_ = 0.0f;
    hd_glyphs_.clear();
    checked_frame_texture_ = 0;
    checked_frame_texture_valid_ = true;
    u_view_ = u_mode_ = u_layer_ = u_color_ = u_tex_ = u_font_ = u_swap_ = -1;
    u_rect_ = u_radius_ = u_border_ = u_image_ = -1;
    gpu_ok_ = false;
    errors_logged_ = 0;
    version_.clear();
    swaps_ = 0;
    lost_ = !init(window_, error);
    return !lost_;
}

bool GlPresenter::can_display(const ntr::Frame& frame) const {
    if (lost_ || SDL_GL_GetCurrentContext() != context_ || !program_ || !vao_)
        return false;
    // Frame texture names are stable during normal rendering. Checking GL object validity every frame
    // can serialize the CPU with the driver, so only validate when the runtime changes the texture.
    if (frame.gl_texture != checked_frame_texture_) {
        checked_frame_texture_ = frame.gl_texture;
        checked_frame_texture_valid_ = !frame.gl_texture || glIsTexture(frame.gl_texture);
        if (!checked_frame_texture_valid_) check_lost();
    }
    return checked_frame_texture_valid_;
}

}  // namespace ntr
