#include "studio_shader_validator.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace remaster {

namespace {

constexpr std::array<std::string_view, 30> kBannedIdentifiers = {
    "layout", "uniform", "attribute", "varying", "in", "out", "inout",
    "discard", "main", "while", "do", "struct", "sampler", "texture",
    "texelFetch", "textureLod", "textureGrad", "textureOffset",
    "texelFetchOffset", "textureProj", "textureSize", "textureQueryLod",
    "dFdx", "dFdy", "fwidth", "EmitVertex", "EndPrimitive",
    "barrier", "memoryBarrier", "buffer"
};

constexpr std::array<std::string_view, 8> kBannedPrefixes = {
    "gl_", "image", "atomic", "sampler", "subpass", "_pt_", "u_pt_", "v_pt_"
};

bool is_ident_start(unsigned char c) noexcept {
    return std::isalpha(c) || c == '_';
}

bool is_ident_char(unsigned char c) noexcept {
    return std::isalnum(c) || c == '_';
}

bool is_allowed_char(unsigned char c) noexcept {
    if (c == '\n' || c == '\r' || c == '\t') return true;
    if (c < 0x20 || c >= 0x7F) return false;
    // Preprocessor '#' is strictly banned.
    if (c == '#' || c == '\\' || c == '"' || c == '\'' || c == '`' || c == '$' || c == '@') {
        return false;
    }
    return true;
}

bool is_banned_identifier(std::string_view id) noexcept {
    for (auto b : kBannedIdentifiers) {
        if (id == b) return true;
    }
    for (auto pref : kBannedPrefixes) {
        if (id.size() >= pref.size() && id.substr(0, pref.size()) == pref) {
            return true;
        }
    }
    return false;
}

std::string make_err(std::string_view filename, int line, std::string_view msg) {
    return std::string(filename) + ":" + std::to_string(line) + ": " + std::string(msg);
}

void skip_ws(std::string_view src, std::size_t& i, int& line) noexcept {
    while (i < src.size()) {
        char c = src[i];
        if (c == '\n') {
            ++line;
            ++i;
        } else if (c == ' ' || c == '\t' || c == '\r') {
            ++i;
        } else {
            break;
        }
    }
}

bool read_ident(std::string_view src, std::size_t& i, std::string_view& out) noexcept {
    if (i >= src.size() || !is_ident_start(static_cast<unsigned char>(src[i]))) return false;
    std::size_t start = i;
    while (i < src.size() && is_ident_char(static_cast<unsigned char>(src[i]))) ++i;
    out = src.substr(start, i - start);
    return true;
}

bool read_int_literal(std::string_view src, std::size_t& i, int& out) noexcept {
    if (i >= src.size() || !std::isdigit(static_cast<unsigned char>(src[i]))) return false;
    std::size_t start = i;
    while (i < src.size() && std::isdigit(static_cast<unsigned char>(src[i]))) ++i;
    if (i - start > 4) return false;
    std::string tmp(src.substr(start, i - start));
    out = std::atoi(tmp.c_str());
    return true;
}

bool consume_char(std::string_view src, std::size_t& i, char expected) noexcept {
    if (i < src.size() && src[i] == expected) {
        ++i;
        return true;
    }
    return false;
}

bool validate_single_file(std::string_view src,
                          std::string_view filename,
                          int& shared_loop_count,
                          bool& saw_pt_shade,
                          std::string& rewritten_out,
                          std::string& error_out) {
    if (src.size() > kMaxStudioFileBytes) {
        error_out = make_err(filename, 1, "file exceeds 16 KiB size limit");
        return false;
    }

    rewritten_out.clear();
    rewritten_out.reserve(src.size() + 64);

    int line = 1;
    int brace_depth = 0;
    int paren_depth = 0;

    std::size_t i = 0;
    while (i < src.size()) {
        const unsigned char c = static_cast<unsigned char>(src[i]);

        // Handle line comments `// ...`
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            rewritten_out.push_back('/');
            rewritten_out.push_back('/');
            i += 2;
            while (i < src.size() && src[i] != '\n') {
                unsigned char cc = static_cast<unsigned char>(src[i]);
                if (cc == 0 || cc == '#') {
                    error_out = make_err(filename, line, "disallowed character in comment");
                    return false;
                }
                rewritten_out.push_back(src[i++]);
            }
            continue;
        }

        // Handle block comments `/* ... */`
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '*') {
            rewritten_out.push_back('/');
            rewritten_out.push_back('*');
            i += 2;
            bool closed = false;
            while (i < src.size()) {
                if (src[i] == '*' && i + 1 < src.size() && src[i + 1] == '/') {
                    rewritten_out.push_back('*');
                    rewritten_out.push_back('/');
                    i += 2;
                    closed = true;
                    break;
                }
                if (src[i] == '\n') ++line;
                if (src[i] == '\0' || src[i] == '#') {
                    error_out = make_err(filename, line, "disallowed character in comment");
                    return false;
                }
                rewritten_out.push_back(src[i++]);
            }
            if (!closed) {
                error_out = make_err(filename, line, "unterminated block comment");
                return false;
            }
            continue;
        }

        if (!is_allowed_char(c)) {
            if (c == '#') {
                error_out = make_err(filename, line, "preprocessor directives ('#') are not allowed");
            } else {
                error_out = make_err(filename, line, "character not allowed in studio shader");
            }
            return false;
        }

        if (c == '\n') {
            ++line;
            rewritten_out.push_back('\n');
            ++i;
            continue;
        }

        if (c == '{') {
            ++brace_depth;
            if (brace_depth > kMaxStudioBraces) {
                error_out = make_err(filename, line, "brace nesting exceeds limit (16)");
                return false;
            }
            rewritten_out.push_back('{');
            ++i;
            continue;
        }
        if (c == '}') {
            --brace_depth;
            if (brace_depth < 0) {
                error_out = make_err(filename, line, "unmatched '}'");
                return false;
            }
            rewritten_out.push_back('}');
            ++i;
            continue;
        }
        if (c == '(') {
            ++paren_depth;
            if (paren_depth > kMaxStudioParens) {
                error_out = make_err(filename, line, "parenthesis nesting exceeds limit (64)");
                return false;
            }
            rewritten_out.push_back('(');
            ++i;
            continue;
        }
        if (c == ')') {
            --paren_depth;
            if (paren_depth < 0) {
                error_out = make_err(filename, line, "unmatched ')'");
                return false;
            }
            rewritten_out.push_back(')');
            ++i;
            continue;
        }

        if (is_ident_start(c)) {
            const int ident_line = line;
            std::string_view id;
            read_ident(src, i, id);

            if (id == "for") {
                ++shared_loop_count;
                if (shared_loop_count > kMaxStudioLoops) {
                    error_out = make_err(filename, ident_line,
                                         "only one bounded 'for' loop is allowed across common.glsl and post.frag");
                    return false;
                }

                // Strictly parse: for (int <var> = 0; <var> < <N>; ++<var>) {
                std::size_t p = i;
                int tmp_line = line;
                skip_ws(src, p, tmp_line);
                if (!consume_char(src, p, '(')) {
                    error_out = make_err(filename, ident_line, "invalid 'for' loop syntax (expected '(')");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                std::string_view kw_int;
                if (!read_ident(src, p, kw_int) || kw_int != "int") {
                    error_out = make_err(filename, ident_line, "loop must declare 'int <var> = 0'");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                std::string_view var1;
                if (!read_ident(src, p, var1) || is_banned_identifier(var1)) {
                    error_out = make_err(filename, ident_line, "invalid loop variable name");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                int init_val = -1;
                if (!consume_char(src, p, '=') || (skip_ws(src, p, tmp_line), !read_int_literal(src, p, init_val)) || init_val != 0) {
                    error_out = make_err(filename, ident_line, "loop must start at 0");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                if (!consume_char(src, p, ';')) {
                    error_out = make_err(filename, ident_line, "expected ';' in 'for' header");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                std::string_view var2;
                if (!read_ident(src, p, var2) || var2 != var1) {
                    error_out = make_err(filename, ident_line, "loop condition must test the loop variable");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                if (!consume_char(src, p, '<')) {
                    error_out = make_err(filename, ident_line, "loop condition must use '< N'");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                int bound = 0;
                if (!read_int_literal(src, p, bound) ||
                    bound < kMinStudioLoopBound || bound > kMaxStudioLoopBound) {
                    error_out = make_err(filename, ident_line, "loop bound must be an integer literal from 1 to 8");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                if (!consume_char(src, p, ';')) {
                    error_out = make_err(filename, ident_line, "expected second ';' in 'for' header");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                if (!(consume_char(src, p, '+') && consume_char(src, p, '+'))) {
                    error_out = make_err(filename, ident_line, "loop increment must be '++<var>'");
                    return false;
                }
                std::string_view var3;
                if (!read_ident(src, p, var3) || var3 != var1) {
                    error_out = make_err(filename, ident_line, "loop increment variable mismatch");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                if (!consume_char(src, p, ')')) {
                    error_out = make_err(filename, ident_line, "expected ')' after 'for' header");
                    return false;
                }
                skip_ws(src, p, tmp_line);
                if (!consume_char(src, p, '{')) {
                    error_out = make_err(filename, ident_line, "loop body must begin with '{'");
                    return false;
                }

                // Rewrite onto host-owned counter so user code cannot extend or modify the bound.
                ++brace_depth;
                if (brace_depth > kMaxStudioBraces) {
                    error_out = make_err(filename, tmp_line, "brace nesting exceeds limit (16)");
                    return false;
                }
                rewritten_out += "for (int _pt_loop_i = 0; _pt_loop_i < ";
                rewritten_out += std::to_string(bound);
                rewritten_out += "; ++_pt_loop_i) { int ";
                rewritten_out += std::string(var1);
                rewritten_out += " = _pt_loop_i;";

                // Preserve line numbering if header spanned multiple lines.
                for (int nl = line; nl < tmp_line; ++nl) {
                    rewritten_out.push_back('\n');
                }
                line = tmp_line;
                i = p;
                continue;
            }

            if (is_banned_identifier(id)) {
                error_out = make_err(filename, ident_line,
                                     "banned identifier '" + std::string(id) + "'");
                return false;
            }

            if (id == "ptShade") {
                saw_pt_shade = true;
            }

            rewritten_out.append(id.data(), id.size());
            continue;
        }

        rewritten_out.push_back(static_cast<char>(c));
        ++i;
    }

    if (brace_depth != 0) {
        error_out = make_err(filename, line, "unclosed '{'");
        return false;
    }
    if (paren_depth != 0) {
        error_out = make_err(filename, line, "unclosed '('");
        return false;
    }
    return true;
}

}  // namespace

StudioValidationResult validate_studio_shader_sources(std::string_view common_glsl,
                                                      std::string_view post_frag) {
    StudioValidationResult res{};

    if (post_frag.empty()) {
        res.error = "post.frag:1: post.frag is required and cannot be empty";
        return res;
    }
    if (common_glsl.size() + post_frag.size() > kMaxStudioPackBytes) {
        res.error = "post.frag:1: combined shader sources exceed 64 KiB limit";
        return res;
    }

    int shared_loops = 0;
    bool dummy_shade = false;
    if (!common_glsl.empty()) {
        if (!validate_single_file(common_glsl, "common.glsl", shared_loops,
                                  dummy_shade, res.rewritten_common, res.error)) {
            return res;
        }
    }

    bool saw_pt_shade = false;
    if (!validate_single_file(post_frag, "post.frag", shared_loops,
                              saw_pt_shade, res.rewritten_post, res.error)) {
        return res;
    }

    if (!saw_pt_shade) {
        res.error = "post.frag:1: missing required entry point 'vec3 ptShade(vec3 rgb, vec2 uv)'";
        return res;
    }

    res.total_loops_found = shared_loops;
    res.ok = true;
    return res;
}

const char* studio_vertex_shader_source(StudioDialect dialect) noexcept {
    if (dialect == StudioDialect::Gles300Es) {
        return R"GLSL(#version 300 es
precision highp float;
out vec2 v_pt_uv;
void main() {
    vec2 pos = vec2(
        (gl_VertexID == 1) ? 3.0 : -1.0,
        (gl_VertexID == 2) ? 3.0 : -1.0
    );
    v_pt_uv = pos * 0.5 + 0.5;
    gl_Position = vec4(pos, 0.0, 1.0);
}
)GLSL";
    }
    return R"GLSL(#version 330 core
out vec2 v_pt_uv;
void main() {
    float x = float((gl_VertexID & 1) << 2) - 1.0;
    float y = float((gl_VertexID & 2) << 1) - 1.0;
    v_pt_uv = vec2(x * 0.5 + 0.5, y * 0.5 + 0.5);
    gl_Position = vec4(x, y, 0.0, 1.0);
}
)GLSL";
}

std::string assemble_studio_fragment_shader(const StudioValidationResult& validated,
                                            StudioDialect dialect) {
    std::string out;
    out.reserve(validated.rewritten_common.size() + validated.rewritten_post.size() + 1400);

    if (dialect == StudioDialect::Gles300Es) {
        out += "#version 300 es\nprecision highp float;\n";
    } else {
        out += "#version 330 core\n";
    }

    out += R"GLSL(
in vec2 v_pt_uv;
out vec4 _pt_frag_color;

uniform sampler2D u_pt_scene;
uniform sampler2D u_pt_depth;
uniform int   u_pt_has_depth;
uniform vec2  u_pt_pixel;
uniform float u_pt_time;
uniform float u_pt_day_time;
uniform float u_pt_intensity;

// Author-visible values and helpers
#define pixel   u_pt_pixel
#define time    u_pt_time
#define dayTime u_pt_day_time

vec3 ptSample(vec2 uv) {
    return texture(u_pt_scene, clamp(uv, vec2(0.0), vec2(1.0))).rgb;
}

float ptDepth(vec2 uv) {
    if (u_pt_has_depth == 0) return 1.0;
    return texture(u_pt_depth, clamp(uv, vec2(0.0), vec2(1.0))).r;
}
)GLSL";

    if (!validated.rewritten_common.empty()) {
        out += "\n#line 1 1\n";
        out += validated.rewritten_common;
        out += "\n";
    }

    out += "\n#line 1 2\n";
    out += validated.rewritten_post;
    out += "\n";

    out += R"GLSL(
#line 1 0
void main() {
    vec4 _pt_src = texture(u_pt_scene, v_pt_uv);
    vec3 _pt_res = ptShade(_pt_src.rgb, v_pt_uv);
    // NaN / Inf guard: fall back to original pixel on bad arithmetic
    if (any(isnan(_pt_res)) || any(isinf(_pt_res))) {
        _pt_res = _pt_src.rgb;
    }
    _pt_res = clamp(_pt_res, vec3(0.0), vec3(1.0));
    vec3 _pt_final = mix(_pt_src.rgb, _pt_res, clamp(u_pt_intensity, 0.0, 1.0));
    _pt_frag_color = vec4(_pt_final, _pt_src.a);
}
)GLSL";

    return out;
}

std::string format_studio_driver_log(std::string_view raw_log) {
    std::string result;
    std::size_t pos = 0;
    while (pos < raw_log.size()) {
        std::size_t nl = raw_log.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos)
                                    ? raw_log.substr(pos)
                                    : raw_log.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? raw_log.size() : nl + 1;
        if (line.empty()) continue;

        // Remap common GLSL driver prefixes: "ERROR: 1:12: ..." or "1(12) : ..." or "2:5: ..."
        std::string s(line);
        auto replace_file_id = [&](const char* pattern_colon, const char* pattern_paren, const char* name) {
            std::size_t idx = s.find(pattern_colon);
            if (idx != std::string::npos) {
                s.replace(idx, std::char_traits<char>::length(pattern_colon), std::string(name) + ":");
                return true;
            }
            idx = s.find(pattern_paren);
            if (idx != std::string::npos) {
                s.replace(idx, std::char_traits<char>::length(pattern_paren), std::string(name) + "(");
                return true;
            }
            return false;
        };

        if (!replace_file_id("1:", "1(", "common.glsl")) {
            replace_file_id("2:", "2(", "post.frag");
        }

        if (!result.empty()) result.push_back('\n');
        result += s;
    }
    return result;
}

}  // namespace remaster
