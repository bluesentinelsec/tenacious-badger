// What bloom's two passes share: a triangle over a target, and their constants.
struct BloomConstants
{
    uint Input;
    uint Sampler;    // bilinear and clamped
    float2 Texel;    // one over the input's size
    float2 Inverse;  // one over the target's
    float Exposure;  // of the first pass down, which reads the scene: what its light is shown by; else 0
    float Share;     // of a pass up: how much of a level is the wider one's
};
ConstantBuffer<BloomConstants> Bloom : register(b0);
#include "FullScreen.hlsli"
