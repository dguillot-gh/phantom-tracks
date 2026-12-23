// ffcc patch: a texture pack's picture, spliced in before FinalColor() in 3DRenderFS.glsl (fPolygonAttr.z 4, set by
// 3DRenderVS). These are often drawn much smaller than they are, so they have smaller levels, picked by how many texels a
// pixel covers. Integer textures again (see SmoothTexel): the texels around the point, in the two nearest levels, are
// fetched one by one and blended here (trilinear), weighted by their alpha; a cut-out stays cut along the 0.5 contour.
vec4 PackTexel(vec3 tc, vec2 dx, vec2 dy)
{
    ivec2 full = textureSize(CurTexture, 0).xy;
    vec2 tx = dx * vec2(full), ty = dy * vec2(full);
    float last = floor(log2(float(max(full.x, full.y))) + 0.001);  // (its levels: halved, rounded down, to 1)
    float lod = clamp(0.5 * log2(max(max(dot(tx, tx), dot(ty, ty)), 1.0)), 0.0, last);
    int low = int(lod);
    float between = lod - float(low);

    vec4 sum = vec4(0.0);
    vec3 plain = vec3(0.0);
    bool solid = true;  // every texel read is clear or solid
    for (int k = 0; k < 2; k++)
    {
        float part = k == 0 ? 1.0 - between : between;
        if (part <= 0.0) continue;
        float level = float(low + k);
        vec2 size = vec2(textureSize(CurTexture, low + k).xy);
        vec2 p = tc.xy * size - 0.5;
        vec2 base = floor(p);
        vec2 f = p - base;
        for (int i = 0; i < 4; i++)
        {
            vec2 at = vec2(float(i & 1), float(i >> 1));
            vec4 t = vec4(textureLod(CurTexture, vec3((base + at + 0.5) / size, tc.z), level)) / vec4(63.0, 63.0, 63.0, 31.0);
            vec2 w = mix(1.0 - f, f, at);
            float share = part * w.x * w.y;
            sum += vec4(t.rgb * t.a, t.a) * share;
            plain += t.rgb * share;
            solid = solid && (t.a == 0.0 || t.a == 1.0);
        }
    }
    vec3 rgb = sum.a < 1.0/1024.0 ? plain : sum.rgb / sum.a;
    return vec4(rgb, solid ? (sum.a >= 0.5 ? 1.0 : 0.0) : sum.a);
}
