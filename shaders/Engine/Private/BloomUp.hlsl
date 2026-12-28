// A level of bloom blended into the finer one above it, by a tent over nine places, which
// leaves no blocks: from the widest up, each level comes to hold every wider one.
#include "Bloom.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Bloom.Input];
    SamplerState filter = SamplerDescriptorHeap[Bloom.Sampler];
    const float2 uv = input.Position.xy * Bloom.Inverse;
    float3 sum = float3(0, 0, 0);
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            const float weight = (float)((2 - abs(x)) * (2 - abs(y)));
            sum += image.SampleLevel(filter, uv + float2(x, y) * Bloom.Texel, 0).rgb * weight;
        }
    }
    return float4(sum / 16.0, Bloom.Share);
}
