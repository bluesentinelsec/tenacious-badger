// What the passes of ray tracing share: their constants, what they read by
// index, and where a pixel is in this frame and was in the last.
#ifndef TB_RAY_COMMON_HLSLI
#define TB_RAY_COMMON_HLSLI
#include "Lighting.hlsli"
struct RayIndices
{
    uint BaseColor; uint Normal; uint Surface; uint Depth;
    uint Motion; uint Geometry; uint GeometryBefore; uint Input;
    uint History; uint Output; uint Signal; uint Step;
};
ConstantBuffer<RayIndices> Ray : register(b0);
struct RayConstants
{
    float4x4 ToPrevious; // from the world to the last frame's clip, unjittered
    uint4 Scene;         // the structure's index, the instances' offset, the frame, 1 for a history
    float4 Cone;         // the radians a pixel spans, the farthest a ray goes, and how far
                         // the jitter moved since the last frame, in pixels
};
ConstantBuffer<RayConstants> Tracing : register(b2);
// Which signal a pass filters: Ray.Signal.
#define SIGNAL_SHADOWS 0u
#define SIGNAL_REFLECTIONS 1u
#define SIGNAL_BOUNCE 2u
#define SIGNAL_LIGHTS 3u
#define SIGNAL_BEHIND 7u // the lit scene, for glass to show
// Above what the G-buffer's motion is where a mesh was drawn.
#define NO_MOTION 3.5
bool Outside(uint2 pixel)
{
    return pixel.x >= (uint)Lighting.Size.x || pixel.y >= (uint)Lighting.Size.y;
}
float3 WorldAt(int2 pixel, float depth)
{
    const float2 at = (float2(pixel) + 0.5) * Lighting.Size.zw;
    const float4 place =
        mul(Lighting.ClipToWorld, float4(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, depth, 1));
    return place.xyz / place.w;
}
float3 ViewFrom(float3 world)
{
    return Lighting.Eye.w != 0.0 ? normalize(Lighting.Eye.xyz - world) : -Lighting.Forward.xyz;
}
// The four texels of the last frame a pixel was between, and how much each
// counts: none where it held another surface.
struct Before
{
    int2 First;
    float4 Weights; // of (0,0), (1,0), (0,1) and (1,1) from the first
    float Total;
};
int2 BeforeOffset(uint index)
{
    return int2((int)(index & 1), (int)(index >> 1));
}
// `depth` is how far in front of the last frame's eye the pixel's place was.
Before FindBefore(int2 pixel, float3 normal, float depth)
{
    Texture2D<float2> motion_map = ResourceDescriptorHeap[Ray.Motion];
    Texture2D<float4> before_map = ResourceDescriptorHeap[Ray.GeometryBefore];
    Before before;
    before.First = int2(0, 0);
    before.Weights = float4(0, 0, 0, 0);
    before.Total = 0.0;
    const float2 motion = motion_map.Load(int3(pixel, 0));
    if (Tracing.Scene.w == 0 || motion.x > NO_MOTION)
    {
        return before;
    }
    const float2 place = float2(pixel) + motion * Lighting.Size.xy + Tracing.Cone.zw;
    const float2 corner = floor(place);
    const float2 part = place - corner;
    before.First = int2(corner);
    for (uint index = 0; index < 4; index++)
    {
        const int2 offset = BeforeOffset(index);
        const int2 at = before.First + offset;
        if (at.x < 0 || at.y < 0 || at.x >= (int)Lighting.Size.x || at.y >= (int)Lighting.Size.y)
        {
            continue;
        }
        const float4 there = before_map.Load(int3(at, 0));
        const bool same = there.w > 0.0 && abs(there.z - depth) < 0.05 * depth &&
                          dot(DecodeNormal(there.xy), normal) > 0.9;
        const float across = offset.x == 0 ? 1.0 - part.x : part.x;
        const float down = offset.y == 0 ? 1.0 - part.y : part.y;
        const float weight = same ? across * down : 0.0;
        before.Weights[index] = weight;
        before.Total += weight;
    }
    if (before.Total < 0.05)
    {
        before.Total = 0.0;
    }
    return before;
}
#endif
