#include "realtime_light.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ntr::remaster {

LightVec3 normalized(LightVec3 v) {
    const float n = std::sqrt(dot(v, v));
    return n < 1e-9f ? LightVec3{0, 1, 0} : v * (1.0f / n);
}

bool make_unproject(const float cam[16], const float proj[16], float x_scale, Unproject& out) {
    // world (row vector, 1) times this 4x3 is (X, Y, w): the X, Y and w columns of camera * projection.
    double c[4][3];
    const int column[3] = {0, 1, 3};
    for (int r = 0; r < 4; r++)
        for (int k = 0; k < 3; k++) {
            double s = 0;
            for (int j = 0; j < 4; j++) s += double(cam[r * 4 + j]) * proj[j * 4 + column[k]];
            c[r][k] = k == 0 ? s * x_scale : s;
        }
    const double det = c[0][0] * (c[1][1] * c[2][2] - c[1][2] * c[2][1]) - c[0][1] * (c[1][0] * c[2][2] - c[1][2] * c[2][0]) +
                       c[0][2] * (c[1][0] * c[2][1] - c[1][1] * c[2][0]);
    if (!(std::fabs(det) > 1e-12)) return false;
    double i[3][3];  // the inverse of its 3x3 part
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) {
            const int r1 = (k + 1) % 3, r2 = (k + 2) % 3, k1 = (r + 1) % 3, k2 = (r + 2) % 3;
            i[r][k] = (c[r1][k1] * c[r2][k2] - c[r1][k2] * c[r2][k1]) / det;
        }
    const auto row = [&](int r) { return LightVec3{float(i[r][0]), float(i[r][1]), float(i[r][2])}; };
    out.x = row(0), out.y = row(1), out.depth = row(2);
    double o[3];
    for (int k = 0; k < 3; k++) o[k] = -(c[3][0] * i[0][k] + c[3][1] * i[1][k] + c[3][2] * i[2][k]);
    out.origin = {float(o[0]), float(o[1]), float(o[2])};
    return true;
}

LightVec3 Unproject::back(LightVec3 p) const {
    const LightVec3 v = p - origin;
    const float det = dot(x, cross(y, depth));
    if (det == 0) return {};
    return LightVec3{dot(v, cross(y, depth)), dot(x, cross(v, depth)), dot(x, cross(y, v))} * (1 / det);
}

bool Unproject::in_picture(LightVec3 p) const {
    const LightVec3 c = back(p);
    return c.z > 0 && std::fabs(c.x) < c.z * 0.95f && std::fabs(c.y) < c.z * 0.95f;
}

bool drawn_along(LightVec3 a, LightVec3 b, LightVec3 c, LightVec3 travel, bool front, bool back, bool mirrored) {
    // (GPU3D's culling: b . ((a - b) x (c - b)) in (X, Y, w), below 0 for the front)
    float side = dot(travel, cross(a - b, c - b));
    if (mirrored) side = -side;
    return side < 0 ? front : side > 0 && back;
}

bool is_flat_sheet(const LightVec3* v, int n, float floor_y) {
    if (n < 3) return false;
    float lo_y = v[0].y, hi_y = v[0].y, span2 = 0;
    for (int i = 0; i < n; i++) {
        lo_y = std::min(lo_y, v[i].y);
        hi_y = std::max(hi_y, v[i].y);
        const LightVec3 e = v[(i + 1) % n] - v[i];
        span2 = std::max(span2, dot(e, e));
    }
    return (hi_y - lo_y) < 0.05f && span2 > 12.0f * 12.0f && hi_y <= floor_y + 1.0f;
}

ShadowView snapped_shadow_view(LightVec3 focus, LightVec3 to_sun, float extent, float depth, int resolution) {
    const LightVec3 forward = normalized(to_sun) * -1.0f;
    const LightVec3 up0 = std::fabs(forward.y) > 0.95f ? LightVec3{0, 0, 1} : LightVec3{0, 1, 0};
    const LightVec3 right = normalized(cross(up0, forward)), up = normalized(cross(forward, right));
    ShadowView v;
    v.texel = 2 * extent / float(resolution);
    const float x = std::floor(dot(focus, right) / v.texel) * v.texel, y = std::floor(dot(focus, up) / v.texel) * v.texel;
    const float z = dot(focus, forward), e = 1 / extent, d = 1 / depth;
    const float m[16] = {right.x * e, up.x * e, forward.x * d, 0, right.y * e, up.y * e, forward.y * d, 0,
                         right.z * e, up.z * e, forward.z * d, 0, -x * e,      -y * e,   -z * d,        1};
    std::copy(m, m + 16, v.m);
    return v;
}

SunStyle sun_style(float indoors) {
    const float t = std::clamp(indoors, 0.0f, 1.0f);
    const LightVec3 out_sun{0.38f, 0.82f, 0.43f};
    const LightVec3 in_sun{0.08f, 0.99f, 0.10f};
    return {normalized(out_sun * (1.0f - t) + in_sun * t), 1.0f - 0.45f * t, 1.25f + 1.0f * t};
}

bool is_indoors_ph(const char* course, int map) {
    if (!course || !course[0]) return false;
    if (std::strncmp(course, "dngn_", 5) == 0) return true;
    if (std::strncmp(course, "boss_", 5) == 0)
        return std::strcmp(course, "boss_last2") != 0 && std::strcmp(course, "boss_last3") != 0;
    if (std::strncmp(course, "ship_", 5) == 0) return true;
    if (std::strcmp(course, "ship") == 0) return map > 0;
    if (std::strcmp(course, "player_dngn") == 0 || std::strcmp(course, "roomtest") == 0) return true;
    if (std::strncmp(course, "isle_", 5) == 0) return map >= 10;
    return false;
}

bool is_indoors_st(const char* scene, int room) {
    if (!scene || !scene[0]) return false;
    if (std::strncmp(scene, "d_", 2) == 0) return true;
    if (std::strncmp(scene, "b_", 2) == 0) return std::strncmp(scene, "b_last", 6) != 0;
    if (std::strcmp(scene, "e3_dungeon") == 0 || std::strcmp(scene, "e3_boss") == 0 || std::strcmp(scene, "e3_bossm") == 0)
        return true;
    if (std::strncmp(scene, "f_", 2) == 0) {
        if (std::strcmp(scene, "f_passenger") == 0 || std::strcmp(scene, "f_pirate") == 0 ||
            std::strcmp(scene, "f_trnnpc") == 0 || std::strcmp(scene, "f_kakushi4") == 0)
            return true;
        // 0xFF (255) in EntranceInfo.room means "the scene's default room" (e.g. arriving at a town/station by train),
        // which is the outdoor room for all remaining f_* scenes (room 2 in f_flame, room 0 in the rest; f_kakushi4 is
        // an indoor hall with no room 0 and is handled above).
        if (room == 255 || room < 0) return false;
        if (std::strcmp(scene, "f_flame") == 0) return room != 2 && room != 3;
        return room != 0;
    }
    return false;
}

float glow_of(const TextureLook& t) {
    const float hi = std::max({t.r, t.g, t.b}), lo = std::min({t.r, t.g, t.b});
    if (hi <= 0) return 0;
    const auto ramp = [](float v, float a, float b) { return std::clamp((v - a) / (b - a), 0.0f, 1.0f); };
    // (pale yellow is sunlit foam, sand or a rail; pale cyan is sea spray or wake: both must be stronger to count)
    const float yellow = t.b < std::min(t.r, t.g) ? ramp(std::min(t.r, t.g) / hi, 0.91f, 0.95f) : 0;
    const float cyan = t.r < std::min(t.g, t.b) ? ramp(std::min(t.g, t.b) / hi, 0.88f, 0.92f) : 0;
    const float from = 0.25f + 0.3f * yellow + 0.45f * cyan;
    return ramp(hi, 0.55f, 0.8f) * ramp((hi - lo) / hi, from, from + 0.25f) * ramp(t.soft, 0.1f, 0.3f);
}

bool fire_coloured(float r, float g, float b) { return r > 0.75f && g < r && b < 0.45f * r; }

bool magic_coloured(float r, float g, float b) { return b > 0.75f && r > 0.60f && b > g + 0.12f; }

bool burns(const TextureLook& t, bool lit, bool moves) {
    if (lit) return false;
    return t.vivid > (moves ? 0.35f : 0.7f) || t.magic > 0.25f;
}

bool is_bright_window(float r, float g, float b, bool lit, bool indoors) {
    return indoors && !lit && std::min({r, g, b}) >= 0.85f;
}

bool is_flat_ground_decal(const LightVec3* v, int n, int format, int alpha) {
    if (n < 3) return false;
    if (format == 1 || format == 6) return false;
    if (alpha < 28 || alpha >= 31) return false;
    const LightVec3 norm = cross(v[1] - v[0], v[2] - v[0]);
    const float len = std::sqrt(dot(norm, norm));
    return len > 1e-6f && std::fabs(norm.y) / len > 0.90f;
}

bool is_blob_shadow(const LightVec3* v, int n, const TextureLook& seen) {
    if (n < 3) return false;
    if (seen.soft < 0.35f) return false;
    if (std::max({seen.r, seen.g, seen.b}) > 0.12f) return false;
    const LightVec3 norm = cross(v[1] - v[0], v[2] - v[0]);
    const float len = std::sqrt(dot(norm, norm));
    if (len < 1e-6f || std::fabs(norm.y) / len < 0.85f) return false;
    float side2 = 0;
    for (int i = 0; i < n; i++) {
        const LightVec3 e = v[(i + 1) % n] - v[i];
        side2 = std::max(side2, dot(e, e));
    }
    return side2 >= 0.2f * 0.2f && side2 <= 5.0f * 5.0f;
}

LightVec3 lift_shadow_with_fog(LightVec3 color, float alpha, float remove_blob, float fog, LightVec3 fog_color) {
    if (!(alpha > 0.0f && remove_blob > 0.0f)) return color;
    const float denom = std::max(1.0f - alpha * remove_blob, 0.25f);
    const auto lift = [&](float c, float fc) {
        const float f = fc * fog;
        return std::min(f + std::max(c - f, 0.0f) / denom, 1.0f);
    };
    return {lift(color.x, fog_color.x), lift(color.y, fog_color.y), lift(color.z, fog_color.z)};
}

float ds_fog_density(float w, uint32_t fog_offset, uint32_t fog_shift, const uint8_t table[34]) {
    const auto entry = [&](int i) { return table[i] >= 127 ? 1.0f : float(table[i]) / 128.0f; };
    const float z = w * 4096.0f;
    if (z <= float(fog_offset)) return entry(0);
    const float pos = std::clamp((z - float(fog_offset)) * std::ldexp(1.0f, int(fog_shift) - 19), 0.0f, 32.0f);
    const int idx = int(pos);
    const float frac = pos - float(idx);
    return std::clamp(entry(idx) * (1.0f - frac) + entry(std::min(idx + 1, 33)) * frac, 0.0f, 1.0f);
}

void LightTracker::update(const std::vector<GlowSpot>& spots, int steps, LightVec3 focus, const Unproject* view) {
    if (const LightVec3 d = focus - focus_; dot(d, d) > kJump * kJump) lights_.clear();
    focus_ = focus;
    struct Cluster {
        LightVec3 sum, color;
        float weight = 0, size = 0;
        LightVec3 at() const { return sum * (1 / weight); }
    };
    std::vector<Cluster> clusters;
    for (const GlowSpot& s : spots) {
        const float w = s.glow * s.size * s.size;
        if (!(w > 0)) continue;
        Cluster* c = nullptr;
        for (Cluster& k : clusters) {
            const LightVec3 d = k.at() - s.at;
            if (dot(d, d) < kMerge * kMerge) {
                c = &k;
                break;
            }
        }
        if (!c) c = &clusters.emplace_back();
        c->sum = c->sum + s.at * w, c->color = c->color + s.color * w, c->weight += w, c->size = std::max(c->size, s.size);
    }
    for (Track& t : lights_) t.seen = false;
    for (const Cluster& c : clusters) {
        const LightVec3 at = c.at();
        LightVec3 color = c.color * (1 / c.weight);
        color = color * (1 / std::max({color.x, color.y, color.z, 1e-3f}));
        float radius = std::clamp(c.size * 4.0f, 3.0f, 9.0f);
        // Pale blue/violet lights (e.g. warp pads) should only tint the floor close by instead of flooding a whole room;
        // vivid blue flames (low red/green) and warm flames/lava stay at full reach and brightness.
        if (color.z > color.x && color.z > color.y) {
            const float pale = std::clamp((std::min(color.x, color.y) - 0.25f) / 0.25f, 0.0f, 1.0f);
            if (pale > 0.0f) {
                radius = radius * (1.0f - pale) + std::min(radius, 3.2f) * pale;
                color = color * (1.0f - 0.45f * pale);
            }
        }
        Track* best = nullptr;
        float best_d = kMerge * kMerge;
        for (Track& t : lights_) {
            const LightVec3 d = t.l.at - at;
            if (!t.seen && dot(d, d) < best_d) best = &t, best_d = dot(d, d);
        }
        if (!best) {
            best = &lights_.emplace_back();
            best->l = {at, color, 0, radius};
        }
        best->seen = true, best->held = 0;
        if (steps > 0) {
            // (a flame's polygons bob about: follow slowly when near, at once when it really moves)
            const float k = best_d < 0.04f ? 0.15f : 0.6f;
            best->l.at = best->l.at + (at - best->l.at) * k;
            best->l.color = best->l.color + (color - best->l.color) * 0.1f;
            best->l.radius += (radius - best->l.radius) * 0.1f;
        }
    }
    if (steps <= 0) return;
    const float step = float(std::min(steps, 8)) / 16.0f;
    for (Track& t : lights_) {
        if (!t.seen) t.held += steps;
        const bool outside = view && t.held < kHold && !view->in_picture(t.l.at);
        if (t.seen || !outside) t.l.strength = std::clamp(t.l.strength + (t.seen ? step : -step), 0.0f, 1.0f);
    }
    std::erase_if(lights_, [](const Track& t) { return !t.seen && t.l.strength <= 0; });
    std::stable_sort(lights_.begin(), lights_.end(), [&](const Track& a, const Track& b) {
        const LightVec3 da = a.l.at - focus, db = b.l.at - focus;
        return dot(da, da) < dot(db, db);
    });
}

std::vector<PointLight> LightTracker::lights() const {
    std::vector<PointLight> out;
    for (const Track& t : lights_)
        if (t.l.strength > 0 && int(out.size()) < kMax) out.push_back(t.l);
    return out;
}

void SceneLights::reset() {
    for (Slot& s : slots_) {
        s.tracker.reset();
        s.mean = 0;
        s.steps = 0;
        s.last_use = 0;
        s.active = false;
    }
    clock_ = 0;
    last_alloc_clock_ = 0;
}

void SceneLights::frame() {
    clock_++;
    for (Slot& s : slots_) {
        if (!s.active) continue;
        s.steps++;
        if (clock_ - s.last_use > uint64_t(LightTracker::kHold)) {
            s.active = false;
            s.tracker.reset();
            s.mean = 0;
            s.steps = 0;
        }
    }
}

float SceneLights::update(float raw_mean, const Unproject& u, const std::vector<GlowSpot>& spots,
                          std::vector<PointLight>& out_lights, bool target_indoors, float* out_indoors) {
    const float want_in = target_indoors ? 1.0f : 0.0f;
    const LightVec3 raw_focus = u(0, 0, raw_mean);
    Slot* chosen = nullptr;
    float best_d2 = LightTracker::kJump * LightTracker::kJump;
    for (Slot& s : slots_) {
        if (!s.active) continue;
        const LightVec3 d = raw_focus - s.focus;
        const float d2 = dot(d, d);
        if (d2 <= best_d2) {
            best_d2 = d2;
            chosen = &s;
        }
    }
    if (chosen) {
        chosen->mean = chosen->mean <= 0 || std::fabs(raw_mean - chosen->mean) > chosen->mean * 0.5f
                           ? raw_mean
                           : chosen->mean + (raw_mean - chosen->mean) * 0.1f;
        if (chosen->steps > 0) {
            const float step = float(std::min(chosen->steps, 8)) / 30.0f;
            if (chosen->indoors < want_in) chosen->indoors = std::min(want_in, chosen->indoors + step);
            else if (chosen->indoors > want_in) chosen->indoors = std::max(want_in, chosen->indoors - step);
        }
        const LightVec3 focus = u(0, 0, chosen->mean);
        chosen->focus = focus;
        chosen->tracker.update(spots, chosen->steps, focus, &u);
        chosen->steps = 0;
        chosen->last_use = clock_;
        out_lights = chosen->tracker.lights();
        if (out_indoors) *out_indoors = chosen->indoors;
        return chosen->mean;
    }
    // New scene (second 3D screen or teleport): pick an empty slot or evict the least recently used one.
    Slot* slot = &slots_[0];
    for (Slot& s : slots_) {
        if (!s.active) {
            slot = &s;
            break;
        }
        if (s.last_use < slot->last_use) slot = &s;
    }
    slot->tracker.reset();
    slot->active = true;
    slot->mean = raw_mean;
    slot->indoors = want_in;
    slot->focus = raw_focus;
    slot->steps = 0;
    slot->last_use = clock_;
    const int init_steps = clock_ > last_alloc_clock_ ? int(std::min<uint64_t>(clock_ - last_alloc_clock_, 8)) : 1;
    last_alloc_clock_ = clock_;
    slot->tracker.update(spots, init_steps, raw_focus, &u);
    out_lights = slot->tracker.lights();
    if (out_indoors) *out_indoors = slot->indoors;
    return slot->mean;
}

LightVec3 clamp_lifted_to_ground(LightVec3 orig, LightVec3 lifted, LightVec3 ground, float fog) {
    if (fog <= 0.0f) return lifted;
    const auto cap = [](float o, float l, float g) { return std::min(l, std::max(o, g)); };
    return {cap(orig.x, lifted.x, ground.x), cap(orig.y, lifted.y, ground.y), cap(orig.z, lifted.z, ground.z)};
}

float combine_shadow_and_ao(float sun_shade, float sun_strength, float ao, float ao_strength, float own, float fog) {
    const float mask = std::max(0.0f, 1.0f - own) * std::max(0.0f, 1.0f - fog);
    const float sun_term = std::clamp(sun_shade, 0.0f, 1.0f) * std::max(0.0f, sun_strength) * mask;
    const float ao_term = std::clamp(1.0f - ao, 0.0f, 1.0f) * std::max(0.0f, ao_strength) * mask;
    // Max-blend prevents double-darkening where the real-time sun shadow already falls.
    return std::clamp(std::max(sun_term, ao_term), 0.0f, 1.0f);
}

float bloom_extract_weight(LightVec3 rgb, float own, float alpha, float w) {
    if (alpha < 0.01f || w >= 4095.9f || own <= 0.0f) return 0.0f;
    const float peak = std::max(rgb.x, std::max(rgb.y, rgb.z));
    const auto smoothstep = [](float e0, float e1, float x) {
        const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };
    // Only marked self-lit surfaces (flames, lava, lamps, warp pads, bright windows) glow. A brightness threshold alone
    // cannot distinguish sun sparkles from white speech bubbles, steam, snow, rails or clouds.
    const float self_w = std::clamp(own, 0.0f, 1.0f) * smoothstep(0.30f, 0.70f, peak);
    return std::clamp(alpha, 0.0f, 1.0f) * self_w;
}

float bloom_halo_weight(float own) {
    const float t = std::clamp((own - 0.05f) / (0.85f - 0.05f), 0.0f, 1.0f);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

BloomWeights bloom_pyramid_weights() { return {0.33f, 0.335f, 0.335f}; }

}  // namespace ntr::remaster
