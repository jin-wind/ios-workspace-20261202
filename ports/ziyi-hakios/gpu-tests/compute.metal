#include <metal_stdlib>
using namespace metal;

// Input and salt are supplied at run time; only this kernel writes the result.
// 257 elements and padded threadgroups exercise the bounds check. Eight uints
// on either side of the result are canaries, initialized by a Metal blit.
kernel void ziyi_compute(device const uint *input [[buffer(0)]],
                         device uint *output [[buffer(1)]],
                         constant uint2 &params [[buffer(2)]],
                         uint i [[thread_position_in_grid]])
{
    if (i < params.x)
        output[i + 8] = ((input[i] ^ params.y) * 1664525u + 1013904223u)
                        ^ (i * 2654435769u);
}
