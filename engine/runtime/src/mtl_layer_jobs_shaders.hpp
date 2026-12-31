#pragma once

namespace ntr::mtl_shaders {

inline constexpr const char* kDownscaleMSL = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct Out {
    float4 pos [[position]];
    float2 uv;
};

vertex Out down_vs(uint vid [[vertex_id]]) {
    constexpr float2 pts[6] = {
        float2(0.0, 1.0), float2(1.0, 0.0), float2(1.0, 1.0),
        float2(0.0, 1.0), float2(0.0, 0.0), float2(1.0, 0.0)
    };
    float2 uv = pts[vid];
    return Out{float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0), uv};
}

fragment float4 down_fs(Out in [[stage_in]], texture2d_array<float> src [[texture(0)]]) {
    constexpr sampler s(coord::normalized, address::clamp_to_edge, filter::nearest);
    return src.sample(s, in.uv, 0);
}
)MSL";

}  // namespace ntr::mtl_shaders
