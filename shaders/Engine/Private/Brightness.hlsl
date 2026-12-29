// The last pass of a frame whose player chose a brightness: all of what was drawn,
// the interface with the scene, brightened.
#include "Brightness.hlsli"
struct BrightnessConstants
{
    uint Source; float Power; uint Unused0; uint Unused1;
};
ConstantBuffer<BrightnessConstants> Output : register(b0);
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[Output.Source];
    return float4(Brightened(source.Load(int3(int2(input.Position.xy), 0)).rgb, Output.Power), 1);
}
