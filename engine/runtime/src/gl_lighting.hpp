// Real-time lighting on the finished 3D picture, before engine A composites it with its 2D (so the HUD, text and menus
// are never lit): shadows from one sun, and light from what glows in the scene (flames, magic). OpenGL renderer only.
// The shadow map is drawn from the scene's own polygons (ntr/light_capture.h); each pixel's place in the world comes
// from the depth buffer. The maths is in engine/remaster/realtime_light.hpp.
#pragma once

#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "../../remaster/day_cycle.hpp"
#include "../../remaster/realtime_light.hpp"

namespace melonDS {
class GPU;
struct FfccLightScene;
struct FfccLightPoly;
}

namespace ntr {

class GlLighting {
public:
    GlLighting() = default;
    GlLighting(const GlLighting&) = delete;
    GlLighting& operator=(const GlLighting&) = delete;
    ~GlLighting();  // needs the GL context current

    // Off by default. While off nothing is captured or drawn. True when it changed (the 3D must be drawn again).
    bool set(bool on);
    bool on() const { return on_; }
    bool set_ao(int mode);    // 0 = Off, 1 = Soft, 2 = Strong
    int ao() const { return ao_mode_; }
    bool set_glow(int mode);  // 0 = Off, 1 = Soft, 2 = Strong
    int glow() const { return glow_mode_; }
    bool any_on() const { return on_ || ao_mode_ > 0 || glow_mode_ > 0; }
    void set_indoors(bool indoors) { indoors_.store(indoors, std::memory_order_relaxed); }
    void set_cutscene(bool cutscene) { cutscene_.store(cutscene, std::memory_order_relaxed); }
    void set_day_time_hours(float hours) {
        day_time_active_.store(hours >= 0.0f, std::memory_order_relaxed);
        day_time_hours_.store(hours, std::memory_order_relaxed);
    }
    void frame();  // once per emulated frame

    // The hook: the 3D picture in `color`, its depth in `depth` (0: none, nothing is done), `w` x `h` pixels.
    void post(melonDS::GPU& gpu, unsigned color, unsigned depth, int w, int h);
    // The GL context was made again (another renderer): its objects are gone.
    void forget();

private:
    struct Batch {
        uint64_t texture;  // (0: solid)
        uint32_t texparam;
        int first, count;
    };
    struct Look {
        remaster::TextureLook look;
        int age = 0;
        remaster::LightVec3 at;  // one polygon with it, and what of the picture was on its corner:
        int16_t on[2] = {};      // to see whether the picture slides over it
        unsigned sample = 0;     // (the picture it was last looked at in)
        int moves = 0;           // (pictures drawn for which that still counts)
    };
    struct Glow {  // polygons that give light themselves (kind 0/1) or round blob shadows to lift (kind 2)
        uint64_t texture;
        uint32_t texparam;
        float color[4];
        int first, count;
        int kind;
    };
    void release();
    bool ensure(int w, int h);
    void put_glow(const melonDS::FfccLightPoly& p, int kind);
    void draw_glows(unsigned depth, const float viewport[4], int w, int h);
    void draw_ao(unsigned depth, const remaster::Unproject& u, const float viewport[4], float near_w, int w, int h);
    void draw_bloom(unsigned color, unsigned depth, int w, int h);
    void build(melonDS::GPU& gpu, const melonDS::FfccLightScene& s, const remaster::Unproject& u, float floor_y,
               remaster::LightVec3 to_sun, bool indoors, bool need_shadows);
    Look& look_of(melonDS::GPU& gpu, uint32_t texparam, uint32_t texpal);

    bool on_ = false, failed_ = false;
    int ao_mode_ = 0, glow_mode_ = 0;
    std::atomic<bool> indoors_{false};
    std::atomic<bool> cutscene_{false};
    std::atomic<bool> day_time_active_{false};
    std::atomic<float> day_time_hours_{12.0f};
    ::remaster::DayShadowStabilizer shadow_stabilizer_{};
    ::remaster::DaySceneBlender scene_blender_{};
    unsigned shadow_program_ = 0, light_program_ = 0, vao_ = 0, empty_vao_ = 0, vbo_ = 0;
    unsigned shadow_tex_ = 0, shadow_fb_ = 0, copy_tex_ = 0, copy_fb_ = 0, fb_ = 0;
    unsigned glow_program_ = 0, glow_tex_ = 0, glow_fb_ = 0;
    unsigned ao_program_ = 0, ao_blur_program_ = 0, ao_tex_[2] = {}, ao_fb_ = 0;
    unsigned bloom_extract_program_ = 0, bloom_down_program_ = 0, bloom_up_program_ = 0, bloom_add_program_ = 0;
    unsigned bloom_tex_[3] = {}, bloom_fb_ = 0;
    int w_ = 0, h_ = 0;
    std::vector<float> vertices_;
    std::vector<Batch> batches_;
    std::vector<float> glow_vertices_;  // (clip space, unlike vertices_)
    std::vector<Glow> glows_;
    std::vector<remaster::GlowSpot> spots_;
    std::unordered_map<uint64_t, Look> looks_;
    remaster::SceneLights scenes_;
    unsigned pictures_ = 0;
    int logged_ = 0;
};

}  // namespace ntr
