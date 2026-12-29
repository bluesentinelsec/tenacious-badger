// What bloom's two passes share: a triangle over a target, and their constants.
struct BloomConstants
{
    uint Input;
    uint Sampler;    // bilinear and clamped
    float2 Texel;    // one over the input's size
    float2 Inverse;  // one over the target's
    float Exposure;  // of the first pass down, which reads the scene: what its light is shown by; else 0
    float Share;     // of a pass up: how much of a level is the wider one's
};
ConstantBuffer<BloomConstants> Bloom : register(b0);
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
