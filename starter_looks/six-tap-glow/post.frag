// Six-tap hex glow + gentle warm highlights / cool shadows
vec3 ptShade(vec3 rgb, vec2 uv) {
    vec3 glow = vec3(0.0);
    float radius = 2.5;
    for (int i = 0; i < 6; ++i) {
        float ang = float(i) * 1.04719755;
        vec2 off = vec2(cos(ang), sin(ang)) * pixel * radius;
        vec3 s = ptSample(uv + off);
        float bright = smoothstep(0.62, 1.0, ptLuma(s));
        glow += s * bright;
    }
    glow /= 6.0;
    vec3 graded = warmCoolSplit(rgb);
    return graded + glow * 0.22;
}
