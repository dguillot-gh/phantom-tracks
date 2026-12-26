#include "puppet_renderer.hpp"

#include <cmath>

namespace ntr::netplay {

namespace {
const char* kVsDesktop = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec3 vNormal;
void main() {
    vNormal = mat3(uModel) * aNormal;
    gl_Position = uViewProj * uModel * vec4(aPos, 1.0);
}
)";

const char* kFsDesktop = R"(#version 330 core
in vec3 vNormal;
uniform vec3 uTunicColor;
uniform float uAlpha;
out vec4 FragColor;
void main() {
    vec3 n = normalize(vNormal);
    float light = clamp(dot(n, normalize(vec3(0.35, 0.85, 0.40))), 0.28, 1.0);
    FragColor = vec4(uTunicColor * light, uAlpha);
}
)";

const char* kVsGles = R"(#version 320 es
precision mediump float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec3 vNormal;
void main() {
    vNormal = mat3(uModel) * aNormal;
    gl_Position = uViewProj * uModel * vec4(aPos, 1.0);
}
)";

const char* kFsGles = R"(#version 320 es
precision mediump float;
in vec3 vNormal;
uniform vec3 uTunicColor;
uniform float uAlpha;
out vec4 FragColor;
void main() {
    vec3 n = normalize(vNormal);
    float light = clamp(dot(n, normalize(vec3(0.35, 0.85, 0.40))), 0.28, 1.0);
    FragColor = vec4(uTunicColor * light, uAlpha);
}
)";
}  // namespace

PuppetRenderer::PuppetRenderer() = default;

const char* PuppetRenderer::vertex_shader_source(bool gles) { return gles ? kVsGles : kVsDesktop; }
const char* PuppetRenderer::fragment_shader_source(bool gles) { return gles ? kFsGles : kFsDesktop; }

void PuppetRenderer::build_frame(const std::vector<InterpolatedPuppet>& puppets, const float view_proj[16],
                                 int viewport_w, int viewport_h) {
    instances_.clear();
    nametags_.clear();

    for (const auto& p : puppets) {
        if (!p.visible_in_scene) continue;

        DrawInstance inst;
        inst.player_id = p.player_id;
        inst.pos[0] = p.x;
        inst.pos[1] = p.y;
        inst.pos[2] = p.z;
        inst.yaw = p.yaw;
        inst.scale = 1.0f;
        inst.tunic = tunic_rgb(p.tunic_color);
        inst.anim_state = p.anim_state;
        inst.held_item = p.held_item;
        instances_.push_back(inst);

        if (view_proj && viewport_w > 0 && viewport_h > 0) {
            const float wx = p.x;
            const float wy = p.y + 1.85f;  // Head height for floating nametag
            const float wz = p.z;
            const float cx = view_proj[0] * wx + view_proj[4] * wy + view_proj[8] * wz + view_proj[12];
            const float cy = view_proj[1] * wx + view_proj[5] * wy + view_proj[9] * wz + view_proj[13];
            const float cw = view_proj[3] * wx + view_proj[7] * wy + view_proj[11] * wz + view_proj[15];
            if (cw > 0.001f) {
                const float ndc_x = cx / cw;
                const float ndc_y = cy / cw;
                if (ndc_x >= -1.2f && ndc_x <= 1.2f && ndc_y >= -1.2f && ndc_y <= 1.2f) {
                    PuppetNametagAnchor tag;
                    tag.player_id = p.player_id;
                    tag.nickname = p.nickname;
                    tag.screen_x = (ndc_x * 0.5f + 0.5f) * static_cast<float>(viewport_w);
                    tag.screen_y = (1.0f - (ndc_y * 0.5f + 0.5f)) * static_cast<float>(viewport_h);
                    tag.color = inst.tunic;
                    nametags_.push_back(std::move(tag));
                }
            }
        }
    }
}

}  // namespace ntr::netplay
