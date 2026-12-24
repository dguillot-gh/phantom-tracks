// Implementation of cross-platform GL 3.3 / GLES 3.2 shader & audit utilities.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "gl_remaster_common.hpp"

namespace ntr::remaster {

std::string build_shader_source(ShaderApi api, const char* body) {
    std::string src = (api == ShaderApi::OpenGLES32) ? kOpenGLES32Header : kDesktopGL33Header;
    if (body) {
        src += body;
    }
    return src;
}

ShaderAuditResult audit_glsl_source(const std::string& glsl) {
    ShaderAuditResult res{};
    if (glsl.empty()) {
        res.ok = false;
        res.reason = "empty shader source";
        return res;
    }
    if (glsl.find("<<") != std::string::npos || glsl.find(">>") != std::string::npos) {
        res.ok = false;
        res.reason = "integer bit-shift found (forbidden for Adreno/Mali GLES 3.2 safety)";
        return res;
    }
    if (glsl.find("#extension") != std::string::npos) {
        res.ok = false;
        res.reason = "#extension directive found (forbidden desktop-only extension)";
        return res;
    }

    int brace_depth = 0;
    for (char c : glsl) {
        if (c == '{') ++brace_depth;
        else if (c == '}') --brace_depth;
        if (brace_depth < 0) {
            res.ok = false;
            res.reason = "unbalanced closing brace";
            return res;
        }
    }
    if (brace_depth != 0) {
        res.ok = false;
        res.reason = "unbalanced braces";
        return res;
    }
    return res;
}

}  // namespace ntr::remaster
