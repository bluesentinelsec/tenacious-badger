// A level of bloom at half the size of the one before, or of the scene: 13 places,
// as five overlapping boxes of four, which keeps small bright things from flickering
// as they move (Jimenez, "Next Generation Post Processing in Call of Duty: Advanced
// Warfare", SIGGRAPH 2014). In the first, a box counts for less the brighter it is, so
// that one very bright pixel does not light a whole box, and its neighbors with it.
#include "Bloom.hlsli"
// Past what any screen shows, and within what the levels hold.
#define BRIGHTEST 16000.0
float3 At(Texture2D<float4> image, SamplerState filter, float2 uv, float x, float y)
{
    const float3 light = image.SampleLevel(filter, uv + float2(x, y) * Bloom.Texel, 0).rgb;
    return clamp(light, 0.0, BRIGHTEST);
}
float4 Weighed(float3 box, float share)
{
    const float shown = dot(box, float3(0.2126, 0.7152, 0.0722)) * Bloom.Exposure;
    const float weight = share / (1.0 + shown);
    return float4(box * weight, weight);
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Bloom.Input];
    SamplerState filter = SamplerDescriptorHeap[Bloom.Sampler];
    const float2 uv = input.Position.xy * Bloom.Inverse;
    const float3 a = At(image, filter, uv, -2, -2);
    const float3 b = At(image, filter, uv, 0, -2);
    const float3 c = At(image, filter, uv, 2, -2);
    const float3 d = At(image, filter, uv, -2, 0);
    const float3 e = At(image, filter, uv, 0, 0);
    const float3 f = At(image, filter, uv, 2, 0);
    const float3 g = At(image, filter, uv, -2, 2);
    const float3 h = At(image, filter, uv, 0, 2);
    const float3 i = At(image, filter, uv, 2, 2);
    const float3 inner = At(image, filter, uv, -1, -1) + At(image, filter, uv, 1, -1) +
                         At(image, filter, uv, -1, 1) + At(image, filter, uv, 1, 1);
    const float4 sum = Weighed(inner * 0.25, 0.5) + Weighed((a + b + d + e) * 0.25, 0.125) +
                       Weighed((b + c + e + f) * 0.25, 0.125) +
                       Weighed((d + e + g + h) * 0.25, 0.125) +
                       Weighed((e + f + h + i) * 0.25, 0.125);
    return float4(sum.rgb / sum.a, 1);
}
