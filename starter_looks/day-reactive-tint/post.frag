// Gently keys a subtle horizon tint to dayTime (0..1 across the DS clock day)
vec3 ptShade(vec3 rgb, vec2 uv) {
    float daylight = sin(dayTime * 3.14159265);
    vec3 nightTint = vec3(0.86, 0.92, 1.08);
    vec3 duskTint  = vec3(1.08, 0.96, 0.88);
    vec3 noonTint  = vec3(1.00, 1.00, 1.00);
    float dusk = smoothstep(0.15, 0.45, daylight) * (1.0 - smoothstep(0.55, 0.85, daylight));
    vec3 tint = mix(nightTint, noonTint, smoothstep(0.20, 0.75, daylight));
    tint = mix(tint, duskTint, dusk * 0.65);
    return rgb * tint;
}
