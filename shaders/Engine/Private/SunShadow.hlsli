// The sun's shadow map, read by the passes that light a surface. A shader says
// where the map's index is, as SUN_SHADOW_MAP, before it includes this: Shader
// Model 5 takes no index that is passed to a function.
#ifndef TB_SUN_SHADOW_HLSLI
#define TB_SUN_SHADOW_HLSLI
#include "Lighting.hlsli"
// How much of the sun reaches a point: each of the 3x3 texels around it
// compared and weighed by how much of it a square of three texels covers,
// which is a tent's filter with no steps between texels.
float SunVisible(float3 world, float3 normal, ByteAddressBuffer uploads)
{
    Texture2D<float> map = ResourceDescriptorHeap[SUN_SHADOW_MAP];
    const float side = (float)Lighting.Shadows.z;
    for (uint cascade = 0; cascade < Lighting.Shadows.x; cascade++)
    {
        const uint at = Lighting.Shadows.y + cascade * 64;
        const float4 bias = uploads.Load<float4>(at + 48);
        const float4 place = float4(world + normal * bias.x, 1);
        const float2 ndc = float2(dot(uploads.Load<float4>(at), place),
                                  dot(uploads.Load<float4>(at + 16), place));
        const float edge = max(abs(ndc.x), abs(ndc.y));
        // Beyond the deepest its map holds, 0, all would seem to be behind
        // something: a later cascade reaches it.
        const float depth = dot(uploads.Load<float4>(at + 32), place) + bias.y;
        if (edge >= 1.0 - 6.0 / side || depth <= 0.0)
        {
            continue;
        }
        const float2 texel = (ndc * float2(0.5, -0.5) + 0.5) * side - 0.5;
        const float2 corner = floor(texel);
        const float2 part = texel - corner;
        const int2 first = int2(corner) - 1 +
                           int2((int)(cascade & 1), (int)(cascade >> 1)) * (int)Lighting.Shadows.z;
        float lit = 0.0;
        for (int y = 0; y < 4; y++)
        {
            const float down = y == 0 ? 1.0 - part.y : (y == 3 ? part.y : 1.0);
            for (int x = 0; x < 4; x++)
            {
                const float across = x == 0 ? 1.0 - part.x : (x == 3 ? part.x : 1.0);
                const float blocker = map.Load(int3(first + int2(x, y), 0));
                lit += blocker > depth ? 0.0 : across * down;
            }
        }
        lit /= 9.0;
        if (cascade + 1 == Lighting.Shadows.x)
        {
            lit = lerp(lit, 1.0, saturate(edge * 10.0 - 8.5));
        }
        return lit;
    }
    return 1.0;
}
// The same of a place in the air, by one texel: 0 or 1.
float SunVisibleInAir(float3 world, ByteAddressBuffer uploads)
{
    Texture2D<float> map = ResourceDescriptorHeap[SUN_SHADOW_MAP];
    const float side = (float)Lighting.Shadows.z;
    const float4 place = float4(world, 1);
    for (uint cascade = 0; cascade < Lighting.Shadows.x; cascade++)
    {
        const uint at = Lighting.Shadows.y + cascade * 64;
        const float2 ndc = float2(dot(uploads.Load<float4>(at), place),
                                  dot(uploads.Load<float4>(at + 16), place));
        const float depth = dot(uploads.Load<float4>(at + 32), place);
        if (max(abs(ndc.x), abs(ndc.y)) >= 1.0 - 2.0 / side || depth <= 0.0)
        {
            continue;
        }
        const int2 texel = int2((ndc * float2(0.5, -0.5) + 0.5) * side) +
                           int2((int)(cascade & 1), (int)(cascade >> 1)) * (int)Lighting.Shadows.z;
        return map.Load(int3(texel, 0)) > depth ? 0.0 : 1.0;
    }
    return 1.0;
}
#endif
