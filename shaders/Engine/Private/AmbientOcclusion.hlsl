// Ambient occlusion: how much of the sky's light the scene around each pixel
// lets in, found in the depth buffer, after Jimenez et al., "Practical Real-Time
// Strategies for Accurate Indirect Occlusion" (2016).
//
// It cuts the half sphere over a pixel into slices that hold the line of
// sight. In each it looks for the horizon to both sides, and what is between
// the two horizons is integrated exactly, weighed by the angle light arrives at.
// A slice's turn and where its steps begin repeat over 4 by 4 pixels, and turn
// again from frame to frame, which temporal anti-aliasing averages.
#include "OcclusionCommon.hlsli"
#define PI 3.14159265
// Within this part of the radius what is met hides the sky wholly; from there it
// fades, so that nothing appears at once as it comes near.
static const float FadesFrom = 0.4;
// The most of the frame's height the radius spans, near the camera, where the
// steps would be too far apart to meet anything.
static const float WidestReach = 0.15;
// The arccosine, to within 0.02 of it (Lagarde, "Inverse trigonometric functions
// GPU optimization", 2014).
float FastAcos(float x)
{
    const float low = (-0.156583 * abs(x) + 0.5 * PI) * sqrt(1.0 - abs(x));
    return x >= 0.0 ? low : PI - low;
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float> depth_map = ResourceDescriptorHeap[Occlusion.Depth];
    const float depth = depth_map.Load(int3(input.Position.xy, 0));
    if (depth <= 0.0)
    {
        return float4(1, 1, 1, 1);
    }
    Texture2D<float2> normal_map = ResourceDescriptorHeap[Occlusion.Normal];
    const float3 normal = NormalOf(normal_map.Load(int3(input.Position.xy, 0)));
    const float away = DistanceOf(depth);
    const float3 place = PlaceOf(input.Position.xy, away);
    const float3 view = Occlusion.Distance.z != 0.0 ? normalize(-place) : float3(0, 0, 1);
    const float height = 1.0 / Occlusion.Up.w;
    const float spans = Occlusion.Back.w / (Occlusion.Distance.z != 0.0 ? away : 1.0);
    const float reach = min(Occlusion.Distance.w * spans, WidestReach * height);
    if (reach < 1.5)
    {
        return float4(1, 1, 1, 1); // the whole of it is within the pixel's neighbors
    }
    const int2 last = int2(1.0 / float2(Occlusion.Right.w, Occlusion.Up.w) + 0.5) - 1;
    const uint2 pixel = uint2(input.Position.xy);
    const float turn = (float)((((pixel.x + pixel.y) & 3) << 2) + (pixel.x & 3)) / 16.0 +
                       (float)Occlusion.Turn / 6.0;
    // Less than 1: at most 0.75, 0.1875 and 0.03125.
    const float begin = (float)((pixel.y - pixel.x) & 3) * 0.25 +
                        (float)(Occlusion.Turn & 3) * 0.0625 + 0.03125;
    float open = 0.0;
    for (uint slice = 0; slice < Occlusion.Slices; slice++)
    {
        const float angle = PI * ((float)slice + turn - floor(turn)) / (float)Occlusion.Slices;
        const float2 along = float2(cos(angle), sin(angle));
        // The normal within the slice's plane, and its angle from the view.
        const float3 across = float3(along, 0);
        const float3 axis = normalize(cross(across, view));
        const float3 flat_normal = normal - axis * dot(normal, axis);
        const float flat_length = max(length(flat_normal), 1e-4);
        const float3 tangent = across - view * dot(across, view);
        const float cos_n = clamp(dot(flat_normal, view) / flat_length, -1.0, 1.0);
        const float n = (dot(tangent, flat_normal) >= 0.0 ? 1.0 : -1.0) * FastAcos(cos_n);
        const float sin_n = sin(n);
        for (int side = -1; side <= 1; side += 2)
        {
            // From the surface's own plane, the horizon rises to what is met.
            const float lowest = -(float)side * sin_n;
            float horizon = lowest;
            for (uint index = 0; index < Occlusion.Steps; index++)
            {
                const float share = ((float)index + begin) / (float)Occlusion.Steps;
                const float pixels = max(share * share * reach, 1.0) + share;
                const float2 to = float2(along.x, -along.y) * ((float)side * pixels);
                const int2 at = clamp(int2(floor(input.Position.xy + to)), int2(0, 0), last);
                const float there = depth_map.Load(int3(at, 0));
                if (there <= 0.0)
                {
                    continue;
                }
                const float3 off = PlaceOf(float2(at) + 0.5, DistanceOf(there)) - place;
                const float apart = length(off);
                const float counts =
                    saturate((1.0 - apart / Occlusion.Distance.w) / (1.0 - FadesFrom));
                const float met = dot(off, view) / max(apart, 1e-5);
                horizon = max(horizon, lerp(lowest, met, counts));
            }
            // The angle of the horizon from the view, no lower than the surface.
            float h = (float)side * FastAcos(clamp(horizon, -1.0, 1.0));
            h = n + clamp(h - n, -0.5 * PI, 0.5 * PI);
            open += flat_length * 0.25 * (cos_n + 2.0 * h * sin_n - cos(2.0 * h - n));
        }
    }
    open = saturate(open / (float)Occlusion.Slices);
    return float4(open, open, open, 1);
}
