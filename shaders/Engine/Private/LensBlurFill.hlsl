// The average of what a pixel and the eight about it gathered in LensBlur, each at places of
// its own, of those that are spread about as much.
struct LensFill
{
    uint Blurred; uint Half;
    uint2 Last;      // the last pixel of the half
};
ConstantBuffer<LensFill> Lens : register(b0);
#include "FullScreen.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Lens.Blurred];
    Texture2D<float4> half_image = ResourceDescriptorHeap[Lens.Half];
    const int2 place = int2(input.Position.xy);
    const float own = half_image.Load(int3(place, 0)).a;
    float4 sum = float4(0, 0, 0, 0);
    float total = 0.0;
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            const int2 at = clamp(place + int2(x, y), int2(0, 0), int2(Lens.Last));
            const float reach = half_image.Load(int3(at, 0)).a;
            // What is sharp keeps to itself: it gathered nothing but its own light.
            const float share = saturate(1.5 - 0.5 * abs(reach - own)) * saturate(abs(reach));
            sum += image.Load(int3(at, 0)) * share;
            total += share;
        }
    }
    return total > 0.0 ? sum / total : image.Load(int3(place, 0));
}
