// What the denoisers know of each cell's surface, kept for the next frame:
// its normal, encoded as the G-buffer's; how far in front of the eye it is;
// and how many frames in a row it has been seen, 0 where nothing is.
#include "RayCommon.hlsli"
#define MOST_FRAMES 64.0
[numthreads(8, 8, 1)]
void MainCS(uint3 thread : SV_DispatchThreadID)
{
    if (Outside(thread.xy))
    {
        return;
    }
    const int2 cell = int2(thread.xy);
    const int2 pixel = PixelOf(cell);
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    Texture2D<float> depth_map = ResourceDescriptorHeap[Ray.Depth];
    const float depth = depth_map.Load(int3(pixel, 0));
    if (depth <= 0.0)
    {
        output[thread.xy] = float4(0, 0, 0, 0);
        return;
    }
    Texture2D<float2> normal_map = ResourceDescriptorHeap[Ray.Normal];
    Texture2D<float4> before_map = ResourceDescriptorHeap[Ray.GeometryBefore];
    const float2 encoded = normal_map.Load(int3(pixel, 0));
    const float3 world = WorldAt(pixel, depth);
    const float was = mul(Tracing.ToPrevious, float4(world, 1)).w;
    const Before before = FindBefore(cell, DecodeNormal(encoded), was);
    float frames = 0.0;
    if (before.Total > 0.0)
    {
        for (uint index = 0; index < 4; index++)
        {
            if (before.Weights[index] > 0.0)
            {
                const int3 at = int3(before.First + BeforeOffset(index), 0);
                frames += before.Weights[index] * before_map.Load(at).w;
            }
        }
        frames /= before.Total;
    }
    float away = 1.0;
    if (Lighting.Eye.w != 0.0)
    {
        away = dot(world - Lighting.Eye.xyz, Lighting.Forward.xyz);
    }
    output[thread.xy] = float4(encoded, away, min(frames + 1.0, MOST_FRAMES));
}
