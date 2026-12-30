// The last pass of a frame shown in high dynamic range: what was drawn, the
// interface over the scene, written as HDR10. What it reads is encoded as sRGB is
// and goes on past 1: 1 is the white of the interface and of standard range, and
// what is brighter is the scene's highlights. Blending in that encoding is what
// makes the interface look as it does in standard range.
#include "Srgb.hlsli"
#include "Brightness.hlsli"
struct HdrConstants
{
    uint Source; float White; float Peak; float Power; // White and Peak in nits
    float4 Red; float4 Green; float4 Blue;
};
ConstantBuffer<HdrConstants> Output : register(b0);
#include "FullScreen.hlsli"
// SMPTE ST 2084: 1 is 10,000 nits.
float3 ToPQ(float3 part)
{
    const float3 power = pow(max(part, 0.0), 0.1593017578125);
    return pow((0.8359375 + 18.8515625 * power) / (1.0 + 18.6875 * power), 78.84375);
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[Output.Source];
    const float3 encoded = max(source.Load(int3(int2(input.Position.xy), 0)).rgb, 0.0);
    const float3 asked = AsAsked(encoded, Output.Red, Output.Green, Output.Blue, Output.Power);
    const float3 nits = min(FromSRGB(asked) * Output.White, Output.Peak);
    // BT.709's primaries in BT.2020's (ITU-R BT.2087).
    const float3 wide = float3(dot(nits, float3(0.6274039, 0.3292830, 0.0433131)),
                               dot(nits, float3(0.0690973, 0.9195404, 0.0113623)),
                               dot(nits, float3(0.0163914, 0.0880133, 0.8955953)));
    return float4(ToPQ(wide / 10000.0), 1);
}
