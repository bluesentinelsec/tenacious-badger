// What decals are told of the surfaces they are drawn over, copied from the G-buffer that
// they write to: the normal as it is encoded, and whether the surface takes decals.
struct GuideIndices { uint BaseColor; uint Normal; };
ConstantBuffer<GuideIndices> Inputs : register(b0);
#include "FullScreen.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> base = ResourceDescriptorHeap[Inputs.BaseColor];
    Texture2D<float2> normal = ResourceDescriptorHeap[Inputs.Normal];
    const int3 texel = int3(input.Position.xy, 0);
    return float4(normal.Load(texel), base.Load(texel).a, 0);
}
