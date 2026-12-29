// What a light sees, as depth alone. MainVS places a mesh; what is solid is
// drawn with no pixel shader. MainPS cuts out what a material's alpha does.
#include "Instance.hlsli"
struct ShadowConstants
{
    float4x4 Clip; // from the world
    float4 UV; uint Texture; uint Sampler; float Cutoff; float Alpha;
    uint Uploads; uint List;
};
ConstantBuffer<ShadowConstants> Shadow : register(b0);
struct VertexIn { float3 Position : POSITION; float2 UV : TEXCOORD0; };
struct VertexOut { float4 Position : SV_Position; float2 UV : TEXCOORD0; };
VertexOut MainVS(VertexIn input, uint instance : SV_InstanceID)
{
    ByteAddressBuffer uploads = ResourceDescriptorHeap[Shadow.Uploads];
    const InstanceAt at = ReadInstance(uploads, Shadow.List, instance);
    VertexOut output;
    output.Position =
        mul(Shadow.Clip, float4(InstancePlace(at.Now0, at.Now1, at.Now2, input.Position), 1));
    output.UV = input.UV * Shadow.UV.xy + Shadow.UV.zw;
    return output;
}
void MainPS(VertexOut input)
{
    Texture2D<float4> base_map = ResourceDescriptorHeap[Shadow.Texture];
    SamplerState filter = SamplerDescriptorHeap[Shadow.Sampler];
    if (base_map.Sample(filter, input.UV).a * Shadow.Alpha < Shadow.Cutoff)
    {
        discard;
    }
}
