// What moves, drawn along its way: each pixel gathers the light of places along the
// farthest motion near it, and along its own. A place in front counts where its own motion
// takes it over this pixel while the shutter is open, and one behind where this pixel's
// motion uncovers it; for the rest of the time the pixel is what it was. That is what a
// shutter sees (Jimenez, "Next Generation Post Processing in Call of Duty: Advanced
// Warfare", SIGGRAPH 2014; the tiles whose edges are hidden, and the two ways, are of
// Guertin et al., "A Fast and Stable Feature-Aware Motion Blur Filter", HPG 2014).
struct BlurConstants
{
    uint Scene; uint Pixels; uint Around; uint Sampler;
    float4 Size;      // of the scene as it was drawn, in pixels, and one over it
    float2 Inverse;   // one over the size it is shown at
    float Tile;       // the pixels a side of a tile
    uint Count;       // of the places looked at
    uint2 LastTile;
};
ConstantBuffer<BlurConstants> Blur : register(b0);
#include "FullScreen.hlsli"
// How much farther a place is than another once it is wholly behind it: a share of how far
// it is, and some meters.
#define BEHIND_SHARE 0.01
#define BEHIND_LEAST 0.02
// A pixel that moves less than this, each way, is still.
#define STILL 0.5
// From 0 to 1 by the pixel, spread evenly among neighbors (Jimenez, 2014).
float NoiseOf(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}
// How much what is `a` meters away is in front of what is `b`: 1 wholly, 0 behind it, and a
// half where they are as far.
float InFront(float a, float b)
{
    return saturate(0.5 + 0.5 * (b - a) / (min(a, b) * BEHIND_SHARE + BEHIND_LEAST));
}
// Whether a motion of so many pixels each way reaches as far.
float Reaches(float reach, float away)
{
    return saturate(reach - away + 0.5);
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> scene = ResourceDescriptorHeap[Blur.Scene];
    Texture2D<float4> pixels = ResourceDescriptorHeap[Blur.Pixels];
    Texture2D<float4> around = ResourceDescriptorHeap[Blur.Around];
    SamplerState filter = SamplerDescriptorHeap[Blur.Sampler];
    const float2 uv = input.Position.xy * Blur.Inverse;
    const float4 middle = scene.SampleLevel(filter, uv, 0);
    const float noise = NoiseOf(input.Position.xy);
    const float2 place = uv * Blur.Size.xy;
    // Near a tile's edge, some pixels take the next one's motion, so that no edge is seen.
    const float2 aside = (float2(noise, NoiseOf(input.Position.yx + 17.0)) - 0.5) * 0.5;
    const int2 tile = clamp(int2(floor(place / Blur.Tile + aside)), int2(0, 0), int2(Blur.LastTile));
    const float2 way = around.Load(int3(tile, 0)).xy;
    const float farthest = length(way);
    if (farthest <= STILL)
    {
        return middle;
    }
    const float3 own = pixels.Load(int3(place, 0)).xyz;
    const float own_reach = length(own.xy);
    const float2 own_way = own_reach > STILL ? own.xy : way;
    float3 light = float3(0, 0, 0);
    float seen = 0.0;
    for (uint index = 0; index < Blur.Count; index++)
    {
        const float along = ((float)index + noise) / (float)Blur.Count * 2.0 - 1.0;
        const float2 offset = (index % 2 == 0 ? way : own_way) * along;
        const float away = length(offset);
        const float2 at = clamp(place + offset, float2(0.5, 0.5), Blur.Size.xy - 0.5);
        const float3 other = pixels.Load(int3(at, 0)).xyz;
        const float front = InFront(other.z, own.z);
        const float share = front * Reaches(length(other.xy), away) +
                            (1.0 - front) * Reaches(own_reach, away);
        light += scene.SampleLevel(filter, at * Blur.Size.zw, 0).rgb * share;
        seen += share;
    }
    return float4((light + middle.rgb * ((float)Blur.Count - seen)) / (float)Blur.Count, middle.a);
}
