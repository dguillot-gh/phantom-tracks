#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "coop_puppet.hpp"

namespace ntr::netplay {

// Screen-space projected nametag anchor produced by PuppetRenderer for HUD overlay text.
struct PuppetNametagAnchor {
    uint8_t player_id = 0;
    std::string nickname;
    float screen_x = 0.0f;
    float screen_y = 0.0f;
    ColorRgb color{};
};

// Decoupled GL 3.3 / GLES 3.2 tinted Link puppet render descriptor.
// Generates lightweight stylized Link puppet draw commands (tunic body, hat, shield/marker)
// and projects floating nametag anchors without modifying native DS actor pools or including melonDS.
class PuppetRenderer {
public:
    PuppetRenderer();

    // Portable GLSL 330 core (desktop) and GLSL ES 320 (Android) shader sources.
    static const char* vertex_shader_source(bool gles);
    static const char* fragment_shader_source(bool gles);

    // Prepare puppet render instances for the current frame.
    // `view_proj_col_major`: 16-float column-major 4x4 matrix from the host camera hook.
    void build_frame(const std::vector<InterpolatedPuppet>& puppets, const float view_proj_col_major[16],
                     int viewport_w, int viewport_h);

    struct DrawInstance {
        uint8_t player_id = 0;
        float pos[3] = {};
        float yaw = 0.0f;
        float scale = 1.0f;
        ColorRgb tunic{};
        uint16_t anim_state = 0;
        uint16_t held_item = 0;
    };

    const std::vector<DrawInstance>& instances() const { return instances_; }
    const std::vector<PuppetNametagAnchor>& nametags() const { return nametags_; }

private:
    std::vector<DrawInstance> instances_;
    std::vector<PuppetNametagAnchor> nametags_;
};

}  // namespace ntr::netplay
