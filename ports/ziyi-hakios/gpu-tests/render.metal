#include <metal_stdlib>
using namespace metal;

struct ZiyiVertex { float4 position [[position]]; };
vertex ZiyiVertex ziyi_vertex(uint i [[vertex_id]])
{
    const float2 p[3] = { float2(-1.0, -1.0), float2(3.0, -1.0), float2(-1.0, 3.0) };
    ZiyiVertex v;
    v.position = float4(p[i], 0.0, 1.0);
    return v;
}
fragment float4 ziyi_fragment(constant float4 &color [[buffer(0)]])
{
    return color;
}
