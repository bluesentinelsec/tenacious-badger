// The light that each cell of the fog sends toward the eye, were it thick, and in alpha
// the share of light that it takes. Every lamp that reaches a cell lights it, looked up in
// its shadow map, so that a beam through a window or under a lamp shows. A frame looks at
// one place in each cell, and at another the next, and keeps most of what the last found
// where the cell is now (Wronski, "Volumetric Fog: Unified Compute Shader-Based Solution
// to Atmospheric Scattering", 2014).
#include "FogIndices.hlsli"
#define SUN_SHADOW_MAP Indices.Shadows
#include "SunShadow.hlsli"
#include "LightShadow.hlsli"
// The nearest a lamp is taken to be, in meters, or the fog in it would be endlessly
// bright; and the same in cells, or one of them would be, and flicker.
#define LAMP_NEAREST 0.2
#define LAMP_NEAREST_CELLS 0.5
// What half a float holds with room to add.
#define FOG_BRIGHTEST 3e4
float3 LightInAir(FogAt fog, float2 pixel, float3 world, float3 way, float nearest,
                  ByteAddressBuffer uploads)
{
    float3 light = float3(0, 0, 0);
    const uint3 masks = LightMasksAt(pixel, world);
    for (uint word = 0; word < Lighting.Grid.y; word++)
    {
        for (uint left = LightsHere(uploads, masks, word); left != 0; left &= left - 1)
        {
            const LightAt one = ReadLight(uploads, word * 32 + firstbitlow(left), world);
            if (!any(one.Radiance > 0.0))
            {
                continue;
            }
            float visible = 1.0;
            if (one.Mapped && Lighting.Shadows.x != 0)
            {
                visible = SunVisibleInAir(world, uploads);
            }
            else if (one.Tiled)
            {
                visible = LightVisibleInAir(one.Map, one.Size, one.ToLight, world, uploads);
            }
            const float distance2 = one.Distance * one.Distance;
            light += one.Radiance * (visible * FogPhase(dot(way, one.ToLight), fog.Forward) *
                                     distance2 / (distance2 + nearest * nearest));
        }
    }
    return light;
}
float4 MainPS(VertexOut input) : SV_Target
{
    ByteAddressBuffer uploads = ResourceDescriptorHeap[Lighting.Lights.x];
    const FogAt fog = ReadFog(uploads);
    const uint3 cell = FogCellOf(fog, input.Position);
    if (cell.z >= fog.Grid.z)
    {
        return float4(0, 0, 0, 0);
    }
    const float2 place = float2(cell.xy) + Indices.Within.xy;
    const FogRay ray = FogRayOfCell(fog, place);
    const float3 world = ray.From + ray.Way * FogAway(fog, (float)cell.z + Indices.Within.z);
    const float before = FogAway(fog, (float)cell.z);
    const float after = FogAway(fog, (float)cell.z + 1.0);
    const float2 pixel = place / float2(fog.Grid.xy) * Lighting.Size.xy;
    const float3 lamps = LightInAir(fog, pixel, world, ray.Way,
                                    max(LAMP_NEAREST, (after - before) * LAMP_NEAREST_CELLS), uploads);
    float3 light = min(FogAmbient(fog, ray.Way) + fog.Color * lamps, FOG_BRIGHTEST);
    const FogRay middle = FogRayOfCell(fog, float2(cell.xy) + 0.5);
    if (Indices.LastEye.w < 1.0)
    {
        const float3 there = middle.From + middle.Way * FogAway(fog, (float)cell.z + 0.5);
        const float4 then = mul(Indices.WorldToLast, float4(there, 1));
        const float slice = FogSliceAt(fog, length(there - Indices.LastEye.xyz)) - 0.5;
        const float2 ndc = then.xy / max(then.w, 1e-4);
        if (then.w > 0.0 && max(abs(ndc.x), abs(ndc.y)) < 1.0)
        {
            const float2 seen = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
            light = lerp(FogCells(fog, seen, slice).rgb, light, Indices.LastEye.w);
        }
    }
    return float4(light, 1.0 - exp(-FogBetween(fog, middle.From, middle.Way, before, after)));
}
