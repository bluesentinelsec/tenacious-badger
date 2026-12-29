// The farthest motion of a row of pixels, or of a column: drawn along one and then the
// other, a square tile of them.
struct BlurTiles { uint Input; uint Count; uint2 Along; uint2 Last; };
ConstantBuffer<BlurTiles> Blur : register(b0);
#include "FullScreen.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Blur.Input];
    const int2 along = int2(Blur.Along);
    const int2 first = int2(input.Position.xy) * (int2(1, 1) + along * (int)(Blur.Count - 1));
    float2 farthest = float2(0, 0);
    float most = 0.0;
    for (uint index = 0; index < Blur.Count; index++)
    {
        const float2 reach = image.Load(int3(min(first + along * (int)index, int2(Blur.Last)), 0)).xy;
        const float squared = dot(reach, reach);
        if (squared > most)
        {
            most = squared;
            farthest = reach;
        }
    }
    return float4(farthest, 0, 0);
}
