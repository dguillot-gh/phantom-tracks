// ffcc patch: texture smoothing, spliced in before FinalColor() in 3DRenderFS.glsl. Used for polygons whose texture is
// drawn smoothed (fPolygonAttr.z 3, set by 3DRenderVS): every texture with the Smooth texture filter, and with an
// enlarging filter (xBR, HQx: done on the CPU in the texture cache) the textures it left at their size.
//
// The texture's sampler is a linear one for these polygons, so where the four texels around the point are all solid (most
// of any picture) one read is the whole answer, blended by the GPU. Only where one of them is not, at the edge of a cut-out
// or in a see-through texture, are the four read one by one, each at its own centre (which a linear sampler gives as it is;
// each read keeps the DS's repeat, flip and clamp), and blended here.
// Texels with alpha 0 keep the palette's colour 0 (often black or pink): the colours are weighted by their alpha so they
// do not bleed into the edge of a cut-out. When every texel is either clear or solid (all but the A3I5 and A5I3 formats) the
// result is clear or solid too: the cut-out is cut along the blend's 0.5 contour, and the opaque and translucent passes get
// the same kind of pixels as before.
// fPolygonAttr.z + 4, + 8: the polygon shows one copy of a texture whose edges do not meet across, down. The texel past the
// edge is then the far side's: the edge's own is kept instead.
const vec4 kTexScale = vec4(255.0 / 252.0, 255.0 / 252.0, 255.0 / 252.0, 255.0 / 248.0);  // (kept as colour * 4, alpha * 8)

vec4 SmoothTexel(vec3 tc)
{
    if (fPolygonAttr.z > 3)
    {
        vec2 half_texel = 0.5 / vec2(textureSize(CurTexture, 0).xy);
        if ((fPolygonAttr.z & 4) != 0) tc.x = clamp(tc.x, half_texel.x, 1.0 - half_texel.x);
        if ((fPolygonAttr.z & 8) != 0) tc.y = clamp(tc.y, half_texel.y, 1.0 - half_texel.y);
    }
    vec4 all4 = texture(CurTexture, tc) * kTexScale;
    if (all4.a > 0.999) return vec4(all4.rgb, 1.0);
    if (all4.a < 0.001) return vec4(all4.rgb, 0.0);

    vec2 size = vec2(textureSize(CurTexture, 0).xy);
    vec2 p = tc.xy * size - 0.5;
    vec2 base = floor(p);
    vec2 f = p - base;

    vec2 o = (base + 0.5) / size;
    vec2 d = 1.0 / size;
    vec4 t00 = texture(CurTexture, vec3(o, tc.z)) * kTexScale;
    vec4 t10 = texture(CurTexture, vec3(o + vec2(d.x, 0.0), tc.z)) * kTexScale;
    vec4 t01 = texture(CurTexture, vec3(o + vec2(0.0, d.y), tc.z)) * kTexScale;
    vec4 t11 = texture(CurTexture, vec3(o + d, tc.z)) * kTexScale;

    vec4 a4 = vec4(t00.a, t10.a, t01.a, t11.a);
    vec4 w4 = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
    float cover = dot(w4, a4);
    vec4 wa = w4 * a4;
    vec3 rgb = (wa.x * t00.rgb + wa.y * t10.rgb + wa.z * t01.rgb + wa.w * t11.rgb) / max(dot(wa, vec4(1.0)), 1.0/1024.0);
    if (cover < 1.0/1024.0) rgb = t00.rgb;

    bool solid = all(lessThan(a4 * (1.0 - a4), vec4(0.01)));  // every texel is 0 or 31 (a4 is 0 or 1; 1/31 gives 0.03)
    float a = solid ? (cover >= 0.5 ? 1.0 : 0.0) : cover;
    return vec4(rgb, a);
}

