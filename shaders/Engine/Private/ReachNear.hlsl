// The farthest reach of a tile and the eight about it: no pixel of any other tile is
// spread as far as into this one.
struct ReachNear { uint Tiles; uint Unused; uint2 Last; };
ConstantBuffer<ReachNear> Reach : register(b0);
#include "FullScreen.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> tiles = ResourceDescriptorHeap[Reach.Tiles];
    float2 farthest = float2(0, 0);
    float most = 0.0;
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            const int2 at = clamp(int2(input.Position.xy) + int2(x, y), int2(0, 0), int2(Reach.Last));
            const float2 reach = tiles.Load(int3(at, 0)).xy;
            const float squared = dot(reach, reach);
            if (squared > most)
            {
                most = squared;
                farthest = reach;
            }
        }
    }
    return float4(farthest, 0, 0);
}
