// The scene with what is out of focus put in the place of what was sharp: where the pixel
// itself is spread by more than itself, and where something in front is spread over it.
struct LensApply
{
    float2 Inverse;  // one over the scene's size
    float2 DepthSize;
    float4 Distance; // as LensBlurHalf has it
    float Spread;    // in pixels of the scene
    float Sharp;
    uint Scene; uint Blurred; uint Depth; uint Sampler;
};
ConstantBuffer<LensApply> Lens : register(b0);
#include "FullScreen.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> scene = ResourceDescriptorHeap[Lens.Scene];
    Texture2D<float4> image = ResourceDescriptorHeap[Lens.Blurred];
    Texture2D<float> depths = ResourceDescriptorHeap[Lens.Depth];
    SamplerState filter = SamplerDescriptorHeap[Lens.Sampler];
    const float2 uv = input.Position.xy * Lens.Inverse;
    const float4 sharp = scene.Load(int3(input.Position.xy, 0));
    const float4 blurred = image.SampleLevel(filter, uv, 0);
    const float depth = depths.Load(int3(uv * Lens.DepthSize, 0));
    const float nearness = (depth + Lens.Distance.y) / Lens.Distance.x;
    const float reach = abs(Lens.Spread * (Lens.Sharp - nearness));
    const float share = max(smoothstep(0.5, 2.0, reach), saturate(blurred.a * 3.0));
    return float4(lerp(sharp.rgb, blurred.rgb, share), sharp.a);
}
