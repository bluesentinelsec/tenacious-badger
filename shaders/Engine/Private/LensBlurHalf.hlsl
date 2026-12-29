// The scene at half its size, for what a lens has out of focus, with how far each pixel is
// spread, in pixels of the half: under 0 for what is nearer than what is sharp, over 0 for
// what is farther. A very bright pixel counts for less than its neighbors, so that it does
// not flicker as it moves.
struct LensHalf
{
    float2 Inverse;  // one over the target's size
    float2 Texel;    // one over the scene's
    // From depth to meters away: X / (depth + Y) in perspective, where Z is 1.
    float4 Distance;
    float Spread;    // of what is infinitely far, were what is a meter away sharp
    float Sharp;     // one over the meters away that is sharp
    float Most;      // the farthest a pixel is spread
    float Exposure;
    uint Scene; uint Depth; uint Sampler; uint Unused;
    float2 DepthSize; float2 Unused2;
};
ConstantBuffer<LensHalf> Lens : register(b0);
#include "FullScreen.hlsli"
struct PixelOut { float4 Light : SV_Target0; float4 Reach : SV_Target1; };
float4 Weighed(float3 light)
{
    const float shown = dot(light, float3(0.2126, 0.7152, 0.0722)) * Lens.Exposure;
    const float weight = 1.0 / (1.0 + shown);
    return float4(light * weight, weight);
}
PixelOut MainPS(VertexOut input)
{
    Texture2D<float4> scene = ResourceDescriptorHeap[Lens.Scene];
    Texture2D<float> depths = ResourceDescriptorHeap[Lens.Depth];
    SamplerState filter = SamplerDescriptorHeap[Lens.Sampler];
    const float2 uv = input.Position.xy * Lens.Inverse;
    const float2 aside = Lens.Texel * 0.5;
    const float4 sum = Weighed(scene.SampleLevel(filter, uv - aside, 0).rgb) +
                       Weighed(scene.SampleLevel(filter, uv + aside, 0).rgb) +
                       Weighed(scene.SampleLevel(filter, uv + float2(aside.x, -aside.y), 0).rgb) +
                       Weighed(scene.SampleLevel(filter, uv + float2(-aside.x, aside.y), 0).rgb);
    const float depth = depths.Load(int3(uv * Lens.DepthSize, 0));
    const float nearness = (depth + Lens.Distance.y) / Lens.Distance.x;
    const float reach = clamp(Lens.Spread * (Lens.Sharp - nearness), -Lens.Most, Lens.Most);
    PixelOut output;
    output.Light = float4(sum.rgb / sum.a, reach);
    output.Reach = float4(reach, 0, 0, 0);
    return output;
}
