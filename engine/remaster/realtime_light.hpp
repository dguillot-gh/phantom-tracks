// Real-time lighting: the maths, with no graphics calls and nothing of the emulator in it, so it is unit tested on its
// own (tests/test_realtime_light.cpp). runtime/src/gl_lighting.cpp draws with it.
// (The snapped shadow matrix comes from the remaster building blocks, enhanced_shadows.cpp.)
// HARD RULE: no melonDS headers in engine/remaster/.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ntr::remaster {

struct LightVec3 {
    float x = 0, y = 0, z = 0;
};
inline LightVec3 operator+(LightVec3 a, LightVec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline LightVec3 operator-(LightVec3 a, LightVec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline LightVec3 operator*(LightVec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(LightVec3 a, LightVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline LightVec3 cross(LightVec3 a, LightVec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
LightVec3 normalized(LightVec3 v);  // (0, 1, 0) for no direction

// ---- from the picture back to the world ----------------------------------------------------------------------------
// The DS draws a point p of the world at clip = p camera projection (row vectors). Everything the lighting reads is in
// (X, Y, w): X and Y the clip coordinates, w the depth the DS keeps in its w-buffer. Unproject takes those to the world:
// world = X x + Y y + w depth + origin. Works for any affine camera and perspective projection.
struct Unproject {
    LightVec3 x, y, depth, origin;
    LightVec3 operator()(float cx, float cy, float w) const { return x * cx + y * cy + depth * w + origin; }
    LightVec3 eye() const { return origin; }  // (the world's point with X = Y = w = 0, when the projection has no offset)
    LightVec3 forward() const { return normalized(depth); }
    bool mirrored() const { return dot(x, cross(y, depth)) < 0; }
    LightVec3 back(LightVec3 p) const;  // the way round: a point of the world as (X, Y, w)
    bool in_picture(LightVec3 p) const;  // (a little inside its edges)
};
// `camera` and `projection`: row-major 4x4 as the DS loads them (as numbers, not 20.12); `x_scale`: what X was multiplied
// by after the projection (widescreen). False when they cannot be inverted.
bool make_unproject(const float camera[16], const float projection[16], float x_scale, Unproject& out);

// Whether the DS would draw this side of a polygon to someone looking along `travel` (the light's way): `front`, `back`:
// the sides it draws (attribute bits 7 and 6). The games' rooms have ceilings that are only drawn from below; the player
// looks through them from above, and so must the light.
bool drawn_along(LightVec3 a, LightVec3 b, LightVec3 c, LightVec3 travel, bool front, bool back, bool mirrored);
// A huge flat horizontal sheet at the bottom of the scene (an ocean horizon plane, a room's base floor) casts no real
// shadow, but where it overlaps an animated wave or terrain mesh it shadows the dips below it. Roofs and bridges sit
// above `floor_y` and still cast shadows.
bool is_flat_sheet(const LightVec3* v, int n, float floor_y);

// ---- the sun's shadow map ------------------------------------------------------------------------------------------
struct ShadowView {
    float m[16] = {};  // column-major, world to the shadow map's clip space (-1 to 1)
    float texel = 0;   // the world size of one of its pixels
};
// The light from `to_sun`, over a square of `extent` world units to each side of `focus` and `depth` along the light.
// The square moves in whole pixels of the map, so shadows hold still while the camera moves.
ShadowView snapped_shadow_view(LightVec3 focus, LightVec3 to_sun, float extent, float depth, int resolution);

// Sun direction, shadow strength, and PCF softness for outdoors (0) through indoors/dungeons (1).
struct SunStyle {
    LightVec3 to_sun;
    float strength = 1.0f;
    float softness = 1.25f;
};
SunStyle sun_style(float indoors);
// Reliable per-game indoor/dungeon classification from the game's internal course/scene name and map/room index.
bool is_indoors_ph(const char* course, int map);
bool is_indoors_st(const char* scene, int room);

// ---- lights found in the scene -------------------------------------------------------------------------------------
// What a texture looks like: its mean colour (weighted by how solid each point is), 0 to 1, and how much of it is
// see-through by degrees (0: all solid or cut out).
struct TextureLook {
    float r = 0, g = 0, b = 0;
    float soft = 0;
    float vivid = 0;  // how much of it is bright and strongly coloured in a fire's colours (red to yellow)
    float magic = 0;  // how much of it is bright purple/violet (e.g. TotOK safe-zone sanctuary tiles)
};
bool fire_coloured(float r, float g, float b);
bool magic_coloured(float r, float g, float b);
// How much a small see-through picture looks like something that glows, 0 to 1: bright and strongly coloured
// (a flame, a magic light), not white, pale yellow or pale cyan (smoke, sparkles, foam, sea spray) nor dark.
float glow_of(const TextureLook& t);
// Whether a solid surface gives light itself (lava, a solid flame, a glowing sanctuary tile), so that no shadow can be
// seen on it. `lit`: the game lets its own lights shade it; `moves`: its picture slides over it.
bool burns(const TextureLook& t, bool lit, bool moves);
// Whether an unlit solid surface indoors is a bright white light source or window (e.g. Zauz's window), so it stays
// as bright as with lighting off instead of turning grey under shadow.
bool is_bright_window(float r, float g, float b, bool lit, bool indoors);
// Whether a see-through polygon is a flat nearly-opaque ground decal, level or on a gentle slope (e.g. Spirit Tracks rails drawn at
// alpha 30 to layer over terrain without z-fighting). These never count as lights and take shadows like the ground.
bool is_flat_ground_decal(const LightVec3* v, int n, int format, int alpha);
// Whether a see-through polygon is a game's round blob shadow under a character or enemy: dark, soft-alpha (radial
// gradient), roughly horizontal, and character-sized (not vertical smoke, not a huge floor sheet, not a bright effect).
bool is_blob_shadow(const LightVec3* v, int n, const TextureLook& seen);

// Fog-aware inverse of a darkened shadow pixel: undoes `(1 - alpha)` only on the un-fogged colour component so
// fogged surfaces (e.g. snow in a blizzard) never brighten past the fog colour.
LightVec3 lift_shadow_with_fog(LightVec3 color, float alpha, float remove_blob, float fog, LightVec3 fog_color);
// Caps a lifted shadow pixel to the unshadowed ground right beside it when fog/haze is active so translucent haze drawn
// over a shadow volume (e.g. Spirit Tracks' blizzard) never causes the inverse blend to overshoot into white patches.
// In clear air (`fog <= 0`), returns `lifted` unchanged so nearby shadowed ground under trees or characters cannot clip it.
LightVec3 clamp_lifted_to_ground(LightVec3 orig, LightVec3 lifted, LightVec3 ground, float fog);

// Combines real-time sun shadow (0..1) and contact shadow occlusion (ao in 0..1, 1 = unoccluded) without double-darkening
// where the sun shadow already falls. Fades out with fog and vanishes on self-lit surfaces (`own`).
float combine_shadow_and_ao(float sun_shade, float sun_strength, float ao, float ao_strength, float own, float fog);

// Bloom extraction weight (0..1) for a 3D pixel with colour `rgb`, opacity `alpha` (0..1), world depth `w` (4096 = empty),
// and self-lit mask `own` (0..1). Only marked self-lit surfaces glow; empty depth is excluded; output is weighed by `alpha`.
float bloom_extract_weight(LightVec3 rgb, float own, float alpha = 1.0f, float w = 10.0f);

// Bloom halo attenuation (0..1) so the glow spreads around bright/self-lit areas instead of washing out their interior.
float bloom_halo_weight(float own);

// Normalized weights for the 3-level bloom upsample pyramid (half, quarter, eighth) that sum to 1.0.
struct BloomWeights {
    float half = 0.33f;
    float quarter = 0.335f;
    float eighth = 0.335f;
};
BloomWeights bloom_pyramid_weights();

// DS hardware fog density (0..1) at world depth `w` (in 0..4096), matching GPU3D's fog table lookup.
float ds_fog_density(float w, uint32_t fog_offset, uint32_t fog_shift, const uint8_t table[34]);

struct GlowSpot {  // one glowing polygon
    LightVec3 at;
    float size = 0;  // its longest side
    float glow = 0;
    LightVec3 color;
};
struct PointLight {
    LightVec3 at;
    LightVec3 color;     // (its brightest channel is 1)
    float strength = 0;  // 0 to 1: how far faded in
    float radius = 0;
};

// The lights of a scene from frame to frame: glowing polygons near each other are one light; a light fades in and out
// (a flame's picture blinks, or its polygon is not drawn for a frame), keeps its place in the list, and follows what
// glows without jumping about with the flame's flicker. The games do not draw what is outside the picture: a light that
// is gone from there stays lit for a while, as what it shines on can still be seen.
class LightTracker {
public:
    static constexpr int kMax = 8;
    static constexpr float kMerge = 1.25f;  // world units
    static constexpr int kHold = 600;       // emulated frames an unseen light outside the picture stays
    static constexpr float kJump = 6.0f;    // `focus` going further than this at once: another place, all lights go
    void reset() { lights_.clear(); }
    // `steps`: the emulated frames since the last call (0: the same moment drawn again, places only). `focus`: what the
    // camera looks at (the nearest lights to it are kept when there are too many).
    // `view`: the picture's, to know what is outside it (nullptr: nothing is).
    void update(const std::vector<GlowSpot>& spots, int steps, LightVec3 focus, const Unproject* view = nullptr);
    std::vector<PointLight> lights() const;  // at most kMax, all with strength > 0

private:
    struct Track {
        PointLight l;
        bool seen = false;
        int held = 0;  // emulated frames since it was last seen
    };
    std::vector<Track> lights_;
    LightVec3 focus_;
};

// Per-scene eased mean depth and light tracker: when both screens show 3D in turn, each scene keeps its own mean depth,
// elapsed-frame count and point lights instead of resetting the other on every camera jump.
class SceneLights {
public:
    static constexpr int kMaxScenes = 4;
    void reset();
    void frame();  // once per emulated frame
    float update(float raw_mean, const Unproject& u, const std::vector<GlowSpot>& spots,
                 std::vector<PointLight>& out_lights, bool target_indoors = false, float* out_indoors = nullptr);

private:
    struct Slot {
        LightTracker tracker;
        LightVec3 focus;
        float mean = 0;
        float indoors = 0;
        int steps = 0;
        uint64_t last_use = 0;
        bool active = false;
    };
    Slot slots_[kMaxScenes];
    uint64_t clock_ = 0;
    uint64_t last_alloc_clock_ = 0;
};

}  // namespace ntr::remaster
