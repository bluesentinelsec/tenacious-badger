// The shadow maps of point and spot lights, read by the passes that light a surface:
// tiles of one texture, each what its light sees through a square, as the depth
// of the nearest it sees over how far it is along the way the tile looks. The nearest is
// past the light's own surface, so that a lamp does not shade what it lights.
// src/render/light_shadows.c draws them.
#ifndef TB_LIGHT_SHADOW_HLSLI
#define TB_LIGHT_SHADOW_HLSLI
#include "Lighting.hlsli"
#define LIGHT_SHADOW_NEAREST 0.02
#define LIGHT_SHADOW_PAST 1.05
// Texels a surface is moved off itself along its normal, against shadows of its own: past
// what the filter reaches, corner to corner, where light grazes it, and none where it
// falls straight.
#define LIGHT_SHADOW_OFF 2.5
// The face of a cube a way goes through: +x, -x, +y, -y, +z, -z.
uint CubeFace(float3 way)
{
    const float3 along = abs(way);
    if (along.x >= along.y && along.x >= along.z)
    {
        return way.x > 0.0 ? 0 : 1;
    }
    if (along.y >= along.z)
    {
        return way.y > 0.0 ? 2 : 3;
    }
    return way.z > 0.0 ? 4 : 5;
}
// How much of a light with a map of its own reaches a point: a square of two texels
// about it, each texel compared and weighed by how much of it the square covers.
float LightVisible(uint map, float size, float3 to_light, float3 world, float3 normal,
                   ByteAddressBuffer uploads)
{
    const uint tile = (map >> 1) + ((map & 1) != 0 ? CubeFace(-to_light) : 0);
    const uint at = Lighting.Grid.z + tile * 64;
    const float4 deep = uploads.Load<float4>(at + 32);
    const float4 place = uploads.Load<float4>(at + 48);
    const float texel = place.w * max(dot(deep, float4(world, 1)), 0.0);
    const float facing = saturate(dot(normal, to_light));
    const float off = texel * LIGHT_SHADOW_OFF * sqrt(1.0 - facing * facing);
    const float4 moved = float4(world + normal * off, 1);
    const float away = dot(deep, moved);
    const float nearest = max(size * LIGHT_SHADOW_PAST, LIGHT_SHADOW_NEAREST);
    if (away <= nearest)
    {
        return 1.0;
    }
    const float2 ndc = float2(dot(uploads.Load<float4>(at), moved),
                              dot(uploads.Load<float4>(at + 16), moved)) / away;
    const float depth = nearest / max(away - 0.5 * texel, nearest);
    const float2 middle = clamp((ndc * float2(0.5, -0.5) + 0.5) * place.z - 1.0, 0.0,
                                place.z - 3.001);
    const float2 corner = floor(middle);
    const float2 part = middle - corner;
    const int2 first = int2(corner + place.xy);
    Texture2D<float> atlas = ResourceDescriptorHeap[Lighting.Shadows.w];
    float lit = 0.0;
    for (int y = 0; y < 3; y++)
    {
        const float down = y == 0 ? 1.0 - part.y : (y == 2 ? part.y : 1.0);
        for (int x = 0; x < 3; x++)
        {
            const float across = x == 0 ? 1.0 - part.x : (x == 2 ? part.x : 1.0);
            const float blocker = atlas.Load(int3(first + int2(x, y), 0));
            lit += blocker > depth ? 0.0 : across * down;
        }
    }
    return lit * 0.25;
}
// The same of a place in the air, by one texel: 0 or 1.
float LightVisibleInAir(uint map, float size, float3 to_light, float3 world,
                        ByteAddressBuffer uploads)
{
    const uint tile = (map >> 1) + ((map & 1) != 0 ? CubeFace(-to_light) : 0);
    const uint at = Lighting.Grid.z + tile * 64;
    const float4 from = float4(world, 1);
    const float away = dot(uploads.Load<float4>(at + 32), from);
    const float nearest = max(size * LIGHT_SHADOW_PAST, LIGHT_SHADOW_NEAREST);
    if (away <= nearest)
    {
        return 1.0;
    }
    const float4 place = uploads.Load<float4>(at + 48);
    const float2 ndc = float2(dot(uploads.Load<float4>(at), from),
                              dot(uploads.Load<float4>(at + 16), from)) / away;
    const float2 texel = clamp((ndc * float2(0.5, -0.5) + 0.5) * place.z, 0.0, place.z - 1.0);
    Texture2D<float> atlas = ResourceDescriptorHeap[Lighting.Shadows.w];
    return atlas.Load(int3(int2(texel + place.xy), 0)) > nearest / away ? 0.0 : 1.0;
}
#endif
