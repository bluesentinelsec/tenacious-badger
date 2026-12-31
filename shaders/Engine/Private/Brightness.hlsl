// The last pass of a frame whose player chose a brightness or a correction of colors: all
// of what was drawn, the interface with the scene, changed.
#include "Srgb.hlsli"
#include "Brightness.hlsli"
struct BrightnessConstants
{
    uint Source; float Power; uint Unused0; uint Unused1;
    float4 Red; float4 Green; float4 Blue;
};
ConstantBuffer<BrightnessConstants> Output : register(b0);
#include "FullScreen.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[Output.Source];
    const float3 drawn = source.Load(int3(int2(input.Position.xy), 0)).rgb;
    return float4(AsAsked(drawn, Output.Red, Output.Green, Output.Blue, Output.Power), 1);
}
