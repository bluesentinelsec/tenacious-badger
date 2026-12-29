// What the passes of the fog are given, and the triangle that each draws. The cells of
// Fog.hlsli are slices side by side in one texture, so a pixel of it is a cell.
#ifndef TB_FOG_INDICES_HLSLI
#define TB_FOG_INDICES_HLSLI
struct FogIndices
{
    // The last frame's view, where Share is less than 1.
    float4x4 WorldToLast;
    float4 LastEye; // and the share of a cell that is this frame's, the rest kept
    float4 Within;  // where in its cell this frame looks, from 0 to 1 each way
    uint Shadows;   // the sun's shadow map
    uint Input;     // the texture the pass reads: cells, or for the last, them gathered
    uint Depth;
    uint Sampler; // linear
};
ConstantBuffer<FogIndices> Indices : register(b0);
#define SKY_SAMPLER Indices.Sampler
#define FOG_CELLS Indices.Input
#include "Fog.hlsli"
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
// The cell of a pixel: how many right and down, and how many away from the eye, which is
// the grid's count or more for a pixel of none.
uint3 FogCellOf(FogAt fog, float4 position)
{
    const uint2 pixel = uint2(position.xy);
    const uint2 tile = pixel / fog.Grid.xy;
    return uint3(pixel - tile * fog.Grid.xy, tile.y * fog.Grid.w + tile.x);
}
// The ray through a place of the grid, in cells right and down.
FogRay FogRayOfCell(FogAt fog, float2 place)
{
    return FogRayAt(place / float2(fog.Grid.xy) * Lighting.Size.xy, 0.0);
}
#endif
