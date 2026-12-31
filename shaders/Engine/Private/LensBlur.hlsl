// What is out of focus: each pixel gathers the light of places in a disc about it, as wide
// as the farthest that anything near is spread. What is behind the pixel, or as far, counts
// within the pixel's own disc, and what is in front of it where its disc covers the pixel,
// by how much of it does. The light of a point so becomes a disc, as a lens makes it, and
// what is sharp takes nothing from what is behind it.
//
// Each of nine neighbors looks at places of its own, between those of the others, and
// LensBlurFill averages the nine: a small and bright light so shows no gaps.
struct LensBlur
{
    float4 Size;     // of the half, and one over it
    uint Half; uint Around; uint Count; float Tile;
    uint2 LastTile;
};
ConstantBuffer<LensBlur> Lens : register(b0);
#include "FullScreen.hlsli"
// The angle that spreads places evenly over a disc, as a sunflower's seeds are.
#define GOLDEN_ANGLE 2.39996323
#define NINTH_OF_A_TURN 0.698131701
// Whether a disc of a radius reaches as far.
float Reaches(float radius, float away)
{
    return saturate(radius - away + 0.5);
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Lens.Half];
    Texture2D<float4> around = ResourceDescriptorHeap[Lens.Around];
    const int2 place = int2(input.Position.xy);
    const float4 middle = image.Load(int3(place, 0));
    const int2 tile = min(int2(input.Position.xy / Lens.Tile), int2(Lens.LastTile));
    const float widest = abs(around.Load(int3(tile, 0)).x);
    if (widest < 0.5)
    {
        return float4(middle.rgb, 0);
    }
    const float own = abs(middle.a);
    const uint2 of_nine = uint2(place) % 3;
    const float turn = (float)(of_nine.x + of_nine.y * 3);
    float4 behind = float4(middle.rgb, 1);
    float4 before = float4(0, 0, 0, 0);
    for (uint index = 0; index < Lens.Count; index++)
    {
        const float away = widest * sqrt(((float)index + (turn + 0.5) / 9.0) / (float)Lens.Count);
        const float angle = (float)index * GOLDEN_ANGLE + turn * NINTH_OF_A_TURN;
        const int2 at = int2(input.Position.xy + float2(cos(angle), sin(angle)) * away);
        const float4 other = image.Load(int3(clamp(at, int2(0, 0), int2(Lens.Size.xy) - 1), 0));
        const float reach = max(abs(other.a), 1.0);
        const float front = saturate(0.5 + 0.5 * (middle.a - other.a));
        // A disc spreads its light over all of it: the smaller it is, the more of it is here.
        const float cover = front * Reaches(abs(other.a), away) * (widest * widest) / (reach * reach);
        behind += float4(other.rgb, 1) * ((1.0 - front) * Reaches(own, away));
        before += float4(other.rgb, 1) * cover;
    }
    const float covered = saturate(before.a / (float)Lens.Count);
    const float3 rest = behind.rgb / behind.a;
    return float4(lerp(rest, before.rgb / max(before.a, 1e-5), covered), covered);
}
