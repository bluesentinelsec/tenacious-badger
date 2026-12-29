// The fog from the eye to the far side of each cell: the light of the cells before it,
// each less what the fog nearer takes, and in alpha the share of light that all of it
// takes. Within a cell the light is even, which has an exact answer (Hillaire,
// "Physically Based and Unified Volumetric Rendering in Frostbite", 2015).
#include "FogIndices.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    ByteAddressBuffer uploads = ResourceDescriptorHeap[Lighting.Lights.x];
    Texture2D<float4> cells = ResourceDescriptorHeap[Indices.Input];
    const FogAt fog = ReadFog(uploads);
    const uint3 cell = FogCellOf(fog, input.Position);
    if (cell.z >= fog.Grid.z)
    {
        return float4(0, 0, 0, 0);
    }
    float4 found = float4(0, 0, 0, 0);
    for (uint slice = 0; slice <= cell.z; slice++)
    {
        const uint2 tile = uint2(slice % fog.Grid.w, slice / fog.Grid.w);
        const float4 one = cells.Load(int3(int2(cell.xy + tile * fog.Grid.xy), 0));
        found += float4(one.rgb, 1.0) * (one.a * (1.0 - found.a));
    }
    return found;
}
