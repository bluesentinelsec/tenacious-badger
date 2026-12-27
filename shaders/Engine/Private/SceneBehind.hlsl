// The lit scene and its depth, copied for what lets light through, which is
// drawn over the one and tested against the other while it reads both.
struct BehindIndices { uint Scene; uint Depth; };
ConstantBuffer<BehindIndices> Inputs : register(b0);
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
struct PixelOut
{
    float4 Color : SV_Target0;
    float Depth : SV_Target1;
};
PixelOut MainPS(VertexOut input)
{
    Texture2D<float4> scene = ResourceDescriptorHeap[Inputs.Scene];
    Texture2D<float> depth = ResourceDescriptorHeap[Inputs.Depth];
    const int3 texel = int3(input.Position.xy, 0);
    PixelOut output;
    output.Color = float4(scene.Load(texel).rgb, 1);
    output.Depth = depth.Load(texel);
    return output;
}
