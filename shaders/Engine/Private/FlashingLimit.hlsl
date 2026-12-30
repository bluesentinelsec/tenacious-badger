// The last pass that limits flashing: what is shown, as far from the last frame toward the
// one drawn as its cell allows. What stands still beside a flash is the same in both, and so
// stays as it is, where dimming the cell would make it flash.
#include "Flashing.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> drawn = ResourceDescriptorHeap[Flashing.Input];
    Texture2D<float4> last = ResourceDescriptorHeap[Flashing.Last];
    Texture2D<float4> shares = ResourceDescriptorHeap[Flashing.Cells];
    SamplerState filter = SamplerDescriptorHeap[Flashing.Sampler];
    const int2 pixel = int2(input.Position.xy);
    const float3 next = Asked(drawn, pixel);
    const float2 grid = float2((float)CELLS_ACROSS, (float)CELLS_DOWN);
    const float2 size = float2((float)Flashing.Width, (float)Flashing.Height);
    const float2 uv = clamp(input.Position.xy / size, 0.5 / grid, 1.0 - 0.5 / grid);
    const float share = shares.SampleLevel(filter, uv, 0).r;
    if (Flashing.Follows == 0 || share >= 0.999)
    {
        return float4(next, 1);
    }
    const float3 shown = FromSRGB(max(last.Load(int3(pixel, 0)).rgb, 0.0));
    return float4(ToSRGB(lerp(shown, FromSRGB(next), share)), 1);
}
