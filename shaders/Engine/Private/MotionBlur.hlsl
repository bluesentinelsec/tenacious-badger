// What moves, drawn along its way: each pixel gathers the light of places along the
// farthest motion near it, and along its own. A place counts where it was over this pixel
// while the shutter was open, being in front; where this pixel moved away from what is
// behind it; or where both move together (McGuire et al., "A Reconstruction Filter for
// Plausible Motion Blur", I3D 2012; the two ways, and the tiles whose edges are hidden, are
// of Guertin et al., "A Fast and Stable Feature-Aware Motion Blur Filter", HPG 2014).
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
// How much farther a place may be than another, as a share, before it is behind it.
#define DEPTH_SOFTNESS 0.02
// A pixel that moves less than this, each way, is still.
#define STILL 0.5
// From 0 to 1 by the pixel, spread evenly among neighbors (Jimenez, 2014).
float NoiseOf(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}
// 1 where depth `a` is no farther than `b`, falling to 0. Depth is reversed: 0 is far away.
float InFront(float a, float b)
{
    return saturate(1.0 - (b / max(a, 1e-6) - 1.0) / DEPTH_SOFTNESS);
}
// Whether a place that moves so far passes one at a distance: less the farther it is.
float Cone(float away, float reach)
{
    return saturate(1.0 - away / reach);
}
// As that, but evenly over the whole way.
float Cylinder(float away, float reach)
{
    return 1.0 - smoothstep(0.95 * reach, 1.05 * reach, away);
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
    const float own_far = max(length(own.xy), STILL);
    const float2 own_way = own_far > STILL ? own.xy : way;
    float weight = (float)Blur.Count / (own_far * 40.0) + 1e-3;
    float3 light = middle.rgb * weight;
    for (uint index = 0; index < Blur.Count; index++)
    {
        const float along = ((float)index + noise + 0.5) / (float)(Blur.Count + 1) * 2.0 - 1.0;
        const float2 offset = (index % 2 == 0 ? way : own_way) * along;
        const float away = length(offset);
        const float2 at = clamp(place + offset, float2(0.5, 0.5), Blur.Size.xy - 0.5);
        const float3 other = pixels.Load(int3(at, 0)).xyz;
        const float other_far = max(length(other.xy), STILL);
        const float share = InFront(other.z, own.z) * Cone(away, other_far) +
                            InFront(own.z, other.z) * Cone(away, own_far) +
                            2.0 * Cylinder(away, other_far) * Cylinder(away, own_far);
        light += scene.SampleLevel(filter, at * Blur.Size.zw, 0).rgb * share;
        weight += share;
    }
    return float4(light / weight, middle.a);
}
