// The farthest reach of a row of pixels, or of a column: drawn along one and then the
// other, a square tile of them. A reach is how far a blur spreads a pixel each way: motion
// blur's is a way, and a lens's has its size alone, across.
struct ReachTiles { uint Input; uint Count; uint2 Along; uint2 Last; };
ConstantBuffer<ReachTiles> Reach : register(b0);
#include "FullScreen.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Reach.Input];
    const int2 along = int2(Reach.Along);
    const int2 first = int2(input.Position.xy) * (int2(1, 1) + along * (int)(Reach.Count - 1));
    float2 farthest = float2(0, 0);
    float most = 0.0;
    for (uint index = 0; index < Reach.Count; index++)
    {
        const float2 reach = image.Load(int3(min(first + along * (int)index, int2(Reach.Last)), 0)).xy;
        const float squared = dot(reach, reach);
        if (squared > most)
        {
            most = squared;
            farthest = reach;
        }
    }
    return float4(farthest, 0, 0);
}
