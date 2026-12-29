// The maths of the real-time lighting (remaster/realtime_light.hpp): from the picture back to the world, the shadow map
// that holds still while the camera moves, and the lights found in the scene.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "realtime_light.hpp"

using namespace ntr::remaster;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

static bool near_to(float a, float b, float e = 0.002f) { return std::fabs(a - b) <= e * std::max(1.0f, std::fabs(b)); }
static bool near_to(LightVec3 a, LightVec3 b, float e = 0.002f) {
    return near_to(a.x, b.x, e) && near_to(a.y, b.y, e) && near_to(a.z, b.z, e);
}

// A point of the world through a camera and a projection as the DS does it: (X, Y, w).
static LightVec3 project(LightVec3 p, const float cam[16], const float proj[16], float x_scale) {
    const float v[4] = {p.x, p.y, p.z, 1};
    float e[4] = {}, c[4] = {};
    for (int k = 0; k < 4; k++)
        for (int j = 0; j < 4; j++) e[k] += v[j] * cam[j * 4 + k];
    for (int k = 0; k < 4; k++)
        for (int j = 0; j < 4; j++) c[k] += e[j] * proj[j * 4 + k];
    return {c[0] * x_scale, c[1], c[3]};
}

// A camera at `eye`, turned by `yaw` and tilted down by `pitch`.
static void camera(LightVec3 eye, float yaw, float pitch, float m[16]) {
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const LightVec3 right{cy, 0, -sy}, back{sy * cp, sp, cy * cp}, up{-sy * sp, cp, -cy * sp};
    const float r[16] = {right.x, up.x, back.x, 0, right.y, up.y, back.y, 0, right.z, up.z, back.z, 0,
                         -dot(eye, right), -dot(eye, up), -dot(eye, back), 1};
    std::copy(r, r + 16, m);
}
static const float kProjection[16] = {2.4f, 0, 0, 0, 0, 3.2f, 0, 0, 0, 0, -1.02f, -1, 0, 0, -0.5f, 0};

static void test_unproject() {
    float cam[16];
    const LightVec3 eye{12, 9, 30};
    camera(eye, 0.4f, 0.8f, cam);
    for (const float x_scale : {1.0f, 0.75f}) {
        Unproject u;
        CHECK(make_unproject(cam, kProjection, x_scale, u));
        for (const LightVec3 p : {LightVec3{0, 0, 0}, LightVec3{5, 1, 20}, LightVec3{-8, 3, -14}, LightVec3{12, 0, 10}}) {
            const LightVec3 c = project(p, cam, kProjection, x_scale);
            CHECK(near_to(u(c.x, c.y, c.z), p));
            CHECK(near_to(u.back(p), c));
        }
        CHECK(near_to(u.eye(), eye));
        CHECK(u.forward().y < -0.5f);  // (it looks down)
    }
    const float none[16] = {};
    Unproject u;
    CHECK(!make_unproject(none, kProjection, 1, u));
    CHECK(!make_unproject(cam, none, 1, u));
}

// A one-sided floor and ceiling: the light goes down through the ceiling and stops at the floor, whatever the camera's
// handedness; a two-sided one always stops it.
static void test_sides() {
    float cam[16];
    camera({0, 9, 9}, 0, 0.8f, cam);
    const LightVec3 a{-1, 0, -1}, b{-1, 0, 1}, c{1, 0, 1}, down{-0.3f, -1, -0.3f};
    for (const float x_scale : {1.0f, -1.0f}) {  // (-1: mirrored)
        Unproject u;
        CHECK(make_unproject(cam, kProjection, x_scale, u));
        const auto shown = [&](LightVec3 p, LightVec3 q, LightVec3 r) {  // the DS's own test, in (X, Y, w)
            const LightVec3 i = project(p, cam, kProjection, x_scale), j = project(q, cam, kProjection, x_scale),
                            k = project(r, cam, kProjection, x_scale);
            return dot(j, cross(i - j, k - j)) < 0;
        };
        // What the camera, looking down, sees the front of, the light coming down meets too, and the other way round.
        CHECK(shown(a, b, c) != shown(c, b, a));
        CHECK(drawn_along(a, b, c, down, true, false, u.mirrored()) == shown(a, b, c));
        CHECK(drawn_along(c, b, a, down, true, false, u.mirrored()) == shown(c, b, a));
        CHECK(drawn_along(a, b, c, down, true, true, u.mirrored()) && drawn_along(c, b, a, down, true, true, u.mirrored()));
    }
}

static LightVec3 through(const ShadowView& v, LightVec3 p) {
    return {v.m[0] * p.x + v.m[4] * p.y + v.m[8] * p.z + v.m[12], v.m[1] * p.x + v.m[5] * p.y + v.m[9] * p.z + v.m[13],
            v.m[2] * p.x + v.m[6] * p.y + v.m[10] * p.z + v.m[14]};
}

static void test_shadow_view() {
    const LightVec3 sun{0.38f, 0.82f, 0.43f}, p{3, 0, 2};
    const int size = 1024;
    const ShadowView a = snapped_shadow_view({0, 0, 0}, sun, 16, 32, size);
    CHECK(near_to(a.texel, 32.0f / size));
    // What is nearer the sun is nearer in the map: a point above another along the light hides it.
    const LightVec3 up = normalized(sun);
    CHECK(through(a, p + up * 2).z < through(a, p).z);
    CHECK(near_to(through(a, p + up * 2).x, through(a, p).x) && near_to(through(a, p + up * 2).y, through(a, p).y));
    // As the camera moves, a point of the world keeps its place inside a pixel of the map.
    const auto part = [&](const ShadowView& v) {
        const LightVec3 t = through(v, p) * (size / 2.0f);
        return LightVec3{t.x - std::floor(t.x), t.y - std::floor(t.y), 0};
    };
    const LightVec3 was = part(a);
    for (int i = 1; i < 40; i++) {
        const LightVec3 now = part(snapped_shadow_view({i * 0.0371f, i * 0.011f, i * -0.0533f}, sun, 16, 32, size));
        const auto gap = [](float d) { d = std::fabs(d); return std::min(d, 1 - d); };
        CHECK(gap(now.x - was.x) < 0.02f && gap(now.y - was.y) < 0.02f);
    }
}

static void test_glow() {
    CHECK(glow_of({1.0f, 0.6f, 0.2f, 0.6f}) > 0.9f);     // a flame
    CHECK(glow_of({0.3f, 0.5f, 1.0f, 0.6f}) > 0.9f);     // a blue magic light
    CHECK(glow_of({0.9f, 0.9f, 0.9f, 0.6f}) == 0);       // smoke, foam
    CHECK(glow_of({0.95f, 1.0f, 0.60f, 0.6f}) == 0);     // foam on a sunny beach
    CHECK(glow_of({1.0f, 1.0f, 0.72f, 0.6f}) == 0);      // the edge of a rail
    CHECK(glow_of({0.38f, 0.91f, 0.97f, 1.0f}) == 0);    // cyan-tinted sea spray / wake
    CHECK(glow_of({0.66f, 0.91f, 0.97f, 1.0f}) == 0);    // paler sea spray / wake
    CHECK(glow_of({0.37f, 0.80f, 0.97f, 1.0f}) > 0.9f);  // Spirit Tracks blue warp light
    CHECK(glow_of({0.0f, 1.0f, 1.0f, 0.6f}) > 0.9f);     // pure bright cyan magic
    CHECK(glow_of({1.0f, 0.99f, 0.05f, 0.6f}) > 0.9f);   // a bright yellow spark
    CHECK(glow_of({0.3f, 0.1f, 0.05f, 0.6f}) == 0);      // dark
    CHECK(glow_of({1.0f, 0.6f, 0.2f, 0.0f}) == 0);       // solid: a painted wall
    CHECK(glow_of({}) == 0);
}

static void test_burns() {
    CHECK(fire_coloured(1.0f, 0.4f, 0.1f));    // lava
    CHECK(fire_coloured(1.0f, 0.9f, 0.3f));    // the heart of a flame
    CHECK(!fire_coloured(0.9f, 0.9f, 0.9f));   // white
    CHECK(!fire_coloured(0.5f, 0.2f, 0.1f));   // brown
    CHECK(!fire_coloured(0.3f, 0.9f, 0.1f));   // leaves
    TextureLook lava{0.95f, 0.4f, 0.1f, 0, 0.9f}, crust{0.6f, 0.2f, 0.1f, 0, 0.5f}, stone{0.5f, 0.5f, 0.5f, 0, 0};
    CHECK(burns(lava, false, false));
    CHECK(!burns(lava, true, false));   // the game's own light shades it: a red pot, a robe
    CHECK(burns(crust, false, true));   // half dark, but it flows
    CHECK(!burns(crust, false, false));
    CHECK(!burns(stone, false, true));  // a conveyor belt
    CHECK(burns({0.8f, 0.7f, 0.9f, 0, 0.0f, 0.35f}, false, false));   // TotOK purple safe-zone tile (unlit)
    CHECK(!burns({0.8f, 0.7f, 0.9f, 0, 0.0f, 0.35f}, true, false));   // lit purple surface still takes shadows
    CHECK(magic_coloured(0.80f, 0.60f, 0.95f));
    CHECK(!magic_coloured(0.50f, 0.50f, 0.50f));
    CHECK(is_bright_window(0.95f, 0.95f, 0.95f, false, true));   // Zauz's white window indoors
    CHECK(!is_bright_window(0.95f, 0.95f, 0.95f, true, true));   // lit white wall still takes shadows
    CHECK(!is_bright_window(0.95f, 0.95f, 0.95f, false, false)); // outdoor snow still takes shadows
    CHECK(!is_bright_window(0.60f, 0.60f, 0.60f, false, true));  // grey wall indoors still takes shadows
    // Flat nearly-opaque ground decals (Spirit Tracks rails drawn at format 5, alpha 30): never lights, take shadows.
    const LightVec3 rail[4] = {{0, 0.01f, 0}, {1.5f, 0.01f, 0}, {1.5f, 0.015f, 0.4f}, {0, 0.015f, 0.4f}};
    CHECK(is_flat_ground_decal(rail, 4, 5, 30));
    CHECK(is_flat_ground_decal(rail, 4, 3, 29));
    // Rails going uphill are the same decal: one end of a piece is higher than the other.
    const LightVec3 uphill[4] = {{0, 1.1f, 0}, {0.4f, 1.1f, 0}, {0.4f, 1.25f, 1.5f}, {0, 1.25f, 1.5f}};
    CHECK(is_flat_ground_decal(uphill, 4, 5, 30));
    // Soft-alpha horizontal effects (format 1/6) or clearly translucent overlays (alpha < 28) are NOT ground decals.
    CHECK(!is_flat_ground_decal(rail, 4, 1, 30));
    CHECK(!is_flat_ground_decal(rail, 4, 6, 30));
    CHECK(!is_flat_ground_decal(rail, 4, 5, 20));
    // Vertical flame billboards are NOT ground decals.
    const LightVec3 flame_quad[4] = {{0, 0, 0}, {0.5f, 0, 0}, {0.5f, 0.8f, 0}, {0, 0.8f, 0}};
    CHECK(!is_flat_ground_decal(flame_quad, 4, 5, 30));
}

static void test_tracker() {
    LightTracker t;
    const GlowSpot flame{{0, 1, 0}, 1, 1, {1, 0.5f, 0.1f}}, beside{{0.4f, 1.2f, 0}, 1, 1, {1, 0.5f, 0.1f}};
    const GlowSpot far{{10, 1, 0}, 1, 1, {0.2f, 0.4f, 0.8f}};
    t.update({flame, beside, far}, 1, {});
    CHECK(t.lights().size() == 2);  // the flame's two polygons are one light
    CHECK(t.lights()[0].strength > 0 && t.lights()[0].strength < 0.2f);  // it fades in
    CHECK(near_to(t.lights()[1].color.z, 1));  // (as bright as its brightest channel)
    for (int i = 0; i < 20; i++) t.update({flame, beside, far}, 1, {});
    CHECK(near_to(t.lights()[0].strength, 1));
    // A frame without the flame's polygon does not put it out, the same moment drawn again changes nothing.
    t.update({far}, 1, {});
    CHECK(t.lights().size() == 2 && t.lights()[0].strength > 0.9f);
    const float before = t.lights()[0].strength;
    for (int i = 0; i < 50; i++) t.update({far}, 0, {});
    CHECK(t.lights().size() == 2 && t.lights()[0].strength == before);
    for (int i = 0; i < 20; i++) t.update({far}, 1, {});
    CHECK(t.lights().size() == 1 && t.lights()[0].at.x > 5);
    // A light the picture has moved away from stays, one that went out inside the picture does not, and nothing follows
    // into another place.
    float cam[16];
    Unproject u;
    camera({0, 9, 9}, 0, 0.8f, cam);
    CHECK(make_unproject(cam, kProjection, 1, u));
    const GlowSpot inside{{0, 0, 0}, 1, 1, {1, 0.5f, 0}}, outside{{30, 0, 0}, 1, 1, {1, 0.5f, 0}};
    CHECK(u.in_picture(inside.at) && !u.in_picture(outside.at));
    t.reset();
    for (int i = 0; i < 20; i++) t.update({inside, outside}, 1, {}, &u);
    CHECK(t.lights().size() == 2);
    for (int i = 0; i < 100; i++) t.update({}, 1, {}, &u);
    CHECK(t.lights().size() == 1 && t.lights()[0].at.x > 20);
    for (int i = 0; i < LightTracker::kHold; i++) t.update({}, 1, {}, &u);
    CHECK(t.lights().empty());
    for (int i = 0; i < 20; i++) t.update({outside}, 1, {}, &u);
    t.update({}, 1, {0, 0, LightTracker::kJump + 1}, &u);
    CHECK(t.lights().empty());
    // No more than kMax, the nearest to what the camera looks at.
    std::vector<GlowSpot> many;
    for (int i = 0; i < 20; i++) many.push_back({{float(i) * 3, 0, 0}, 1, 1, {1, 0.5f, 0}});
    t.reset();
    CHECK(t.lights().empty());
    t.update(many, 4, {57, 0, 0});
    CHECK(int(t.lights().size()) == LightTracker::kMax);
    for (const PointLight& l : t.lights()) CHECK(l.at.x > 57 - 3 * LightTracker::kMax);
    // Pale blue/violet warp light has tight reach and subdued tint; vivid blue flame and warm flame keep full reach.
    t.reset();
    const GlowSpot warp{{0, 0, 0}, 2.2f, 1.0f, {0.41f, 0.62f, 1.0f}};
    const GlowSpot blue_flame{{5, 0, 0}, 1.5f, 1.0f, {0.10f, 0.45f, 1.0f}};
    const GlowSpot fire{{10, 0, 0}, 1.5f, 1.0f, {1.0f, 0.55f, 0.10f}};
    for (int i = 0; i < 20; i++) t.update({warp, blue_flame, fire}, 1, {});
    CHECK(t.lights().size() == 3);
    CHECK(t.lights()[0].radius < 5.5f && t.lights()[0].color.z < 0.85f);  // pale warp: local and subdued
    CHECK(near_to(t.lights()[1].radius, 6.0f) && near_to(t.lights()[1].color.z, 1.0f));  // vivid blue flame: unchanged
    CHECK(near_to(t.lights()[2].radius, 6.0f) && near_to(t.lights()[2].color.x, 1.0f));  // warm flame: unchanged
}

// Two 3D screens drawn in turn (dual-screen 3D): each keeps its own lights and eased mean depth instead of resetting
// the other on every frame.
static void test_dual_screen_scenes() {
    float cam_a[16], cam_b[16];
    Unproject ua, ub;
    camera({0, 9, 9}, 0, 0.8f, cam_a);
    camera({40, 12, 9}, 0, 0.8f, cam_b);
    CHECK(make_unproject(cam_a, kProjection, 1, ua));
    CHECK(make_unproject(cam_b, kProjection, 1, ub));
    const GlowSpot lamp_a{{0, 1, 0}, 1, 1, {1, 0.5f, 0.1f}};
    const GlowSpot lamp_b{{40, 1, 0}, 1, 1, {0.2f, 0.5f, 1.0f}};
    SceneLights scenes;
    std::vector<PointLight> la, lb;
    float ma = 0, mb = 0;
    for (int i = 0; i < 60; i++) {
        scenes.frame();
        if (i % 2 == 0) ma = scenes.update(10.0f, ua, {lamp_a}, la);
        else mb = scenes.update(24.0f, ub, {lamp_b}, lb);
    }
    CHECK(la.size() == 1 && near_to(la[0].strength, 1.0f));
    CHECK(lb.size() == 1 && near_to(lb[0].strength, 1.0f));
    CHECK(near_to(ma, 10.0f) && near_to(mb, 24.0f));
    // Each screen's light stays on its own side.
    CHECK(std::fabs(la[0].at.x) < 1.0f && std::fabs(lb[0].at.x - 40.0f) < 1.0f);
}

static void test_flat_sheet() {
    // Far-sea horizon sheet at the bottom of the scene (floor_y = -0.08): must not cast shadows on wave troughs.
    const LightVec3 sea[3] = {{-4.18f, 0.0f, 5.94f}, {13.34f, 0.0f, -32.45f}, {-15.17f, 0.0f, 5.94f}};
    CHECK(is_flat_sheet(sea, 3, -0.08f));
    // Large flat roof (14x14 at height 10) and large flat bridge (13x2 at height 3) above floor_y = 0 MUST cast shadows.
    const LightVec3 roof[4] = {{0, 10, 0}, {14, 10, 0}, {14, 10, 14}, {0, 10, 14}};
    CHECK(!is_flat_sheet(roof, 4, 0.0f));
    const LightVec3 bridge[4] = {{0, 3, 0}, {13, 3, 0}, {13, 3, 2}, {0, 3, 2}};
    CHECK(!is_flat_sheet(bridge, 4, 0.0f));
    // Near sea wave tile: small (1x1) and tilted.
    const LightVec3 wave[3] = {{-6.17f, -0.08f, 5.93f}, {-6.17f, 0.0f, 4.93f}, {-7.17f, -0.08f, 5.93f}};
    CHECK(!is_flat_sheet(wave, 3, -0.08f));
    // A large sloped wall or ramp still casts shadows.
    const LightVec3 wall[3] = {{0, 0, 0}, {20, 0, 0}, {20, 5, 0}};
    CHECK(!is_flat_sheet(wall, 3, 0.0f));
}

static void test_blob_shadow() {
    const TextureLook black_soft{0, 0, 0, 0.76f, 0};
    const LightVec3 flat[4] = {{-0.5f, 0.02f, -0.5f}, {0.5f, 0.02f, -0.5f}, {0.5f, 0.02f, 0.5f}, {-0.5f, 0.02f, 0.5f}};
    CHECK(is_blob_shadow(flat, 4, black_soft));
    // Slightly sloped ground shadow still matches.
    const LightVec3 sloped[4] = {{-0.5f, 0.0f, -0.5f}, {0.5f, 0.2f, -0.5f}, {0.5f, 0.2f, 0.5f}, {-0.5f, 0.0f, 0.5f}};
    CHECK(is_blob_shadow(sloped, 4, black_soft));
    // Vertical black smoke billboard must not match.
    const LightVec3 smoke[4] = {{-0.5f, 0.0f, 0.0f}, {0.5f, 0.0f, 0.0f}, {0.5f, 1.0f, 0.0f}, {-0.5f, 1.0f, 0.0f}};
    CHECK(!is_blob_shadow(smoke, 4, black_soft));
    // Bright horizontal effect (e.g. warp pad) must not match.
    CHECK(!is_blob_shadow(flat, 4, {0.4f, 0.7f, 1.0f, 0.76f, 0}));
    // Hard-edged dark tile (not soft alpha) must not match.
    CHECK(!is_blob_shadow(flat, 4, {0, 0, 0, 0.0f, 0}));
    // Huge dark sheet (10x10) must not match.
    const LightVec3 huge[4] = {{0, 0, 0}, {10, 0, 0}, {10, 0, 10}, {0, 0, 10}};
    CHECK(!is_blob_shadow(huge, 4, black_soft));
    // Tiny dark speck must not match.
    const LightVec3 tiny[4] = {{0, 0, 0}, {0.05f, 0, 0}, {0.05f, 0, 0.05f}, {0, 0, 0.05f}};
    CHECK(!is_blob_shadow(tiny, 4, black_soft));
    // Fog-aware shadow lifting: no fog divides directly; full fog stays at fog colour; partial fog recovers exact ground+fog.
    const LightVec3 ground{0.50f, 0.55f, 0.60f}, fog_col{0.85f, 0.88f, 0.92f};
    const float alpha = 11.0f / 31.0f;
    CHECK(near_to(lift_shadow_with_fog(ground * (1.0f - alpha), alpha, 1.0f, 0.0f, fog_col), ground));
    CHECK(near_to(lift_shadow_with_fog(fog_col, alpha, 1.0f, 1.0f, fog_col), fog_col));
    const LightVec3 fogged_shadow = ground * (1.0f - alpha) * 0.3f + fog_col * 0.7f;
    const LightVec3 fogged_ground = ground * 0.3f + fog_col * 0.7f;
    CHECK(near_to(lift_shadow_with_fog(fogged_shadow, alpha, 1.0f, 0.7f, fog_col), fogged_ground));
}

static void test_indoors_and_sun_style() {
    const SunStyle out = sun_style(0.0f), in = sun_style(1.0f), mid = sun_style(0.5f);
    CHECK(in.to_sun.y > 0.98f);         // nearly straight above indoors
    CHECK(in.strength < out.strength);  // fainter shadows indoors
    CHECK(in.softness > out.softness);  // softer shadows indoors
    CHECK(mid.strength > in.strength && mid.strength < out.strength);
    CHECK(is_indoors_ph("dngn_flame", 0) && is_indoors_ph("dngn_main", 3));
    CHECK(is_indoors_ph("boss_flame", 0) && !is_indoors_ph("boss_last3", 0));
    CHECK(is_indoors_ph("isle_wizard", 10) && !is_indoors_ph("isle_wizard", 0));
    CHECK(is_indoors_ph("ship", 1) && !is_indoors_ph("ship", 0) && !is_indoors_ph("sea", 0));
    CHECK(is_indoors_st("d_flame", 0) && is_indoors_st("b_flame", 0) && !is_indoors_st("b_last2", 0));
    CHECK(is_indoors_st("f_htown", 1) && !is_indoors_st("f_htown", 0));
    CHECK(!is_indoors_st("f_htown", 255) && !is_indoors_st("f_snow", 255) && !is_indoors_st("f_flame", 255));
    CHECK(is_indoors_st("f_passenger", 255) && is_indoors_st("f_kakushi4", 255) && is_indoors_st("d_flame", 255));
    CHECK(!is_indoors_st(nullptr, -1) && !is_indoors_st("f_htown", -1) && !is_indoors_ph(nullptr, -1));
    CHECK(is_indoors_st("f_passenger", 0) && !is_indoors_st("t_area0", 0));
    CHECK(!is_indoors_st("f_flame", 2) && is_indoors_st("f_flame", 1));
    // Smooth indoor transition within the same scene (no sudden jump).
    float cam[16];
    Unproject u;
    camera({0, 9, 9}, 0, 0.8f, cam);
    CHECK(make_unproject(cam, kProjection, 1, u));
    SceneLights scenes;
    std::vector<PointLight> l;
    float ind = 0;
    scenes.update(10.0f, u, {}, l, false, &ind);
    CHECK(near_to(ind, 0.0f));
    scenes.frame();
    scenes.update(10.0f, u, {}, l, true, &ind);
    CHECK(ind > 0.0f && ind < 0.1f);  // gradual, not a jump
    for (int i = 0; i < 40; i++) {
        scenes.frame();
        scenes.update(10.0f, u, {}, l, true, &ind);
    }
    CHECK(near_to(ind, 1.0f));
}

static void test_fog_density() {
    uint8_t tbl[34] = {};
    for (int i = 0; i < 34; i++) tbl[i] = uint8_t(std::min(i * 4, 127));
    // Below fog offset: returns table[0] (0.0).
    CHECK(near_to(ds_fog_density(10.0f, 0x20000u, 2, tbl), 0.0f));
    // Far past fog range: saturates at 1.0.
    CHECK(near_to(ds_fog_density(1200.0f, 0x20000u, 2, tbl), 1.0f));
    // Mid-range: strictly between 0 and 1 and monotonically increasing with depth.
    const float mid1 = ds_fog_density(100.0f, 0x20000u, 2, tbl);
    const float mid2 = ds_fog_density(200.0f, 0x20000u, 2, tbl);
    CHECK(mid1 > 0.0f && mid1 < mid2 && mid2 < 1.0f);
}

static void test_blizzard_shadow_lift_cap() {
    // Spirit Tracks blizzard (R/y-bliz, pixel 868,379): haze drawn over the shadow weakens it in the picture, so lifting
    // with the unattenuated mark overshoots (248,252,252) above the snow beside it (220,232,244).
    const LightVec3 orig{200.0f / 255.0f, 212.0f / 255.0f, 220.0f / 255.0f};
    const LightVec3 ground{220.0f / 255.0f, 232.0f / 255.0f, 244.0f / 255.0f};
    const LightVec3 fog_col{0.9f, 0.94f, 0.98f};
    const LightVec3 lifted = lift_shadow_with_fog(orig, 0.25f, 1.0f, 0.05f, fog_col);
    CHECK(lifted.x > ground.x && lifted.y > ground.y);  // demonstrates the overshoot
    const LightVec3 capped = clamp_lifted_to_ground(orig, lifted, ground, 0.05f);
    CHECK(near_to(capped, ground));
    // Never darkens below the original pixel even if a darker neighbour was sampled.
    const LightVec3 dark_ground{0.4f, 0.4f, 0.4f};
    const LightVec3 kept = clamp_lifted_to_ground(orig, lifted, dark_ground, 0.05f);
    CHECK(near_to(kept, orig));
    // In clear air (fog == 0), never clip the lift to a nearby shadowed ground sample (e.g. under trees or Link).
    const LightVec3 clear_lifted = lift_shadow_with_fog(orig, 0.25f, 1.0f, 0.0f, fog_col);
    const LightVec3 shadowed_ground{0.5f, 0.5f, 0.5f};
    const LightVec3 unclamped = clamp_lifted_to_ground(orig, clear_lifted, shadowed_ground, 0.0f);
    CHECK(near_to(unclamped, clear_lifted));
}

static void test_combine_shadow_and_ao() {
    // Sunlit pixel with AO: AO darkens it.
    CHECK(near_to(combine_shadow_and_ao(0.0f, 1.0f, 0.4f, 0.5f, 0.0f, 0.0f), 0.3f));
    // Already in full sun shadow: AO does not double-darken beyond the sun shadow.
    CHECK(near_to(combine_shadow_and_ao(1.0f, 0.8f, 0.4f, 0.5f, 0.0f, 0.0f), 0.8f));
    // Lighting off (sun_shade = 0): AO works on its own.
    CHECK(near_to(combine_shadow_and_ao(0.0f, 0.0f, 0.2f, 0.75f, 0.0f, 0.0f), 0.6f));
    // Self-lit surface (own = 1) or full fog (fog = 1): no darkening.
    CHECK(near_to(combine_shadow_and_ao(0.5f, 1.0f, 0.2f, 0.75f, 1.0f, 0.0f), 0.0f));
    CHECK(near_to(combine_shadow_and_ao(0.5f, 1.0f, 0.2f, 0.75f, 0.0f, 1.0f), 0.0f));
    // Partial fog fades AO proportionally.
    CHECK(near_to(combine_shadow_and_ao(0.0f, 0.0f, 0.0f, 0.8f, 0.0f, 0.5f), 0.4f));
}

static void test_bloom_extract_weight() {
    // Snow, sand, white cloth, Link's hair: must NOT glow when not self-lit.
    CHECK(near_to(bloom_extract_weight({220.0f / 255.0f, 232.0f / 255.0f, 244.0f / 255.0f}, 0.0f), 0.0f));  // snow
    CHECK(near_to(bloom_extract_weight({235.0f / 255.0f, 215.0f / 255.0f, 170.0f / 255.0f}, 0.0f), 0.0f));  // sand
    CHECK(near_to(bloom_extract_weight({235.0f / 255.0f, 235.0f / 255.0f, 235.0f / 255.0f}, 0.0f), 0.0f));  // white cloth
    CHECK(near_to(bloom_extract_weight({245.0f / 255.0f, 220.0f / 255.0f, 90.0f / 255.0f}, 0.0f), 0.0f));   // Link's hair
    // Self-lit surfaces: lava, purple warp pad, bright window must glow.
    CHECK(bloom_extract_weight({1.0f, 0.45f, 0.05f}, 1.0f) > 0.8f);
    CHECK(bloom_extract_weight({0.65f, 0.35f, 1.0f}, 1.0f) > 0.8f);
    CHECK(bloom_extract_weight({0.98f, 0.98f, 0.95f}, 1.0f) > 0.8f);
    // Plain white non-self-lit surfaces (speech bubbles, steam, rails, clouds) must NOT glow.
    CHECK(near_to(bloom_extract_weight({1.0f, 1.0f, 0.98f}, 0.0f), 0.0f));
    CHECK(near_to(bloom_extract_weight({1.0f, 1.0f, 1.0f}, 0.0f, 1.0f, 10.0f), 0.0f));
    // Nearly transparent self-lit pixel: weighed by alpha.
    CHECK(bloom_extract_weight({1.0f, 1.0f, 1.0f}, 1.0f, 0.05f, 10.0f) < 0.06f);
    // Empty depth (harbour water / background clear plane, w >= 4095.9): excluded from bloom.
    CHECK(near_to(bloom_extract_weight({1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 4096.0f), 0.0f));
    CHECK(near_to(bloom_extract_weight({1.0f, 1.0f, 1.0f}, 0.0f, 1.0f, 4095.95f), 0.0f));
    // Normalized 3-level bloom pyramid weights sum to 1.0 (not 3.0).
    const BloomWeights bw = bloom_pyramid_weights();
    CHECK(near_to(bw.half + bw.quarter + bw.eighth, 1.0f, 0.005f));
    // Large self-lit area (lava, own = 1) keeps its interior colour; dark rock beside it (own = 0) gets full glow.
    CHECK(near_to(bloom_halo_weight(1.0f), 0.0f));
    CHECK(near_to(bloom_halo_weight(0.0f), 1.0f));
    CHECK(bloom_halo_weight(0.45f) > 0.2f && bloom_halo_weight(0.45f) < 0.8f);
}

int main() {
    test_unproject();
    test_sides();
    test_flat_sheet();
    test_fog_density();
    test_blob_shadow();
    test_blizzard_shadow_lift_cap();
    test_combine_shadow_and_ao();
    test_bloom_extract_weight();
    test_indoors_and_sun_style();
    test_shadow_view();
    test_glow();
    test_burns();
    test_tracker();
    test_dual_screen_scenes();
    std::printf(failures ? "%d failed\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
