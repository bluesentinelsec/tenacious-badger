// The last pass of a frame whose player chose a brightness: all of what was drawn,
// the interface with the scene, brightened.
#include "Brightness.hlsli"
struct BrightnessConstants
{
    uint Source; float Power; uint Unused0; uint Unused1;
};
ConstantBuffer<BrightnessConstants> Output : register(b0);
#include "FullScreen.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[Output.Source];
    return float4(Brightened(source.Load(int3(int2(input.Position.xy), 0)).rgb, Output.Power), 1);
}
