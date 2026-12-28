#version 320 es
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
