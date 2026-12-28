// The noise of ambient occlusion repeats over 4 by 4 pixels: each pixel takes the
// average of as many about it, where they are of its surface.
#include "OcclusionCommon.hlsli"
// How far off a surface's plane a pixel may be and be of it, in pixels.
static const float SamePlane = 1.5;
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float> depth_map = ResourceDescriptorHeap[Occlusion.Depth];
    Texture2D<float> traced = ResourceDescriptorHeap[Occlusion.Traced];
    const float depth = depth_map.Load(int3(input.Position.xy, 0));
    if (depth <= 0.0)
    {
        return float4(1, 1, 1, 1);
    }
    Texture2D<float2> normal_map = ResourceDescriptorHeap[Occlusion.Normal];
    const float3 normal = NormalOf(normal_map.Load(int3(input.Position.xy, 0)));
    const float away = DistanceOf(depth);
    const float3 place = PlaceOf(input.Position.xy, away);
    const float spans = Occlusion.Back.w / (Occlusion.Distance.z != 0.0 ? away : 1.0);
    const int2 last = int2(1.0 / float2(Occlusion.Right.w, Occlusion.Up.w) + 0.5) - 1;
    float sum = 0.0;
    float total = 0.0;
    for (int y = -2; y < 2; y++)
    {
        for (int x = -2; x < 2; x++)
        {
            const int2 at = clamp(int2(input.Position.xy) + int2(x, y), int2(0, 0), last);
            const float there = depth_map.Load(int3(at, 0));
            if (there <= 0.0)
            {
                continue;
            }
            const float3 off = PlaceOf(float2(at) + 0.5, DistanceOf(there)) - place;
            const float weight = saturate(2.0 - abs(dot(off, normal)) * spans / SamePlane) + 1e-3;
            sum += traced.Load(int3(at, 0)) * weight;
            total += weight;
        }
    }
    const float open = sum / max(total, 1e-3);
    return float4(open, open, open, 1);
}
