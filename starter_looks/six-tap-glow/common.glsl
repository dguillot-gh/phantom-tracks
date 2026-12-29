// Shared helpers for Six-Tap Glow (also serves as the NX hardware proof shader)
float ptLuma(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 warmCoolSplit(vec3 c) {
    float l = ptLuma(c);
    vec3 shadowTint = vec3(0.92, 0.96, 1.06);
    vec3 highTint   = vec3(1.06, 1.02, 0.94);
    return c * mix(shadowTint, highTint, smoothstep(0.15, 0.85, l));
}
