// The fog of a scene: as thick at a height as an exponential makes it, so that how much of
// it lies along a ray has an exact answer (Wenzel, "Real-time Atmospheric Effects in
// Games", 2006). It loses light to it, and what it scatters toward the eye takes that
// light's place: the sky's, the sun's and the lamps', and what it gives of its own.
// src/render/fog.c lays its numbers out in the frame's uploads.
#ifndef TB_FOG_HLSLI
#define TB_FOG_HLSLI
#include "Lighting.hlsli"
// How far the fog before the sky is taken to go, in meters.
#define FOG_FARTHEST 1e5
// The largest exponent of its thickness: beyond, it is as thick as can be, or not there.
#define FOG_STEEPEST 60.0
struct FogAt
{
    float3 Color; float Density;
    float3 Glow; float Falloff;
    float Height; float Start; float SkyLight; float Forward;
    float3 ToSun; float OverSky;
    float3 Sun; float Reach;
    // The cells the view is cut in, across, down and away from the eye, none where the
    // lamps are left out; and how many slices of them are side by side.
    uint4 Grid;
};
bool Foggy()
{
    return Lighting.Grid.w != 0;
}
FogAt ReadFog(ByteAddressBuffer uploads)
{
    const uint at = Lighting.Grid.w - 1;
    const float4 color = uploads.Load<float4>(at);
    const float4 glow = uploads.Load<float4>(at + 16);
    const float4 shape = uploads.Load<float4>(at + 32);
    const float4 to_sun = uploads.Load<float4>(at + 48);
    const float4 sun = uploads.Load<float4>(at + 64);
    FogAt fog;
    fog.Color = color.rgb;
    fog.Density = color.a;
    fog.Glow = glow.rgb;
    fog.Falloff = glow.a;
    fog.Height = shape.x;
    fog.Start = shape.y;
    fog.SkyLight = shape.z;
    fog.Forward = shape.w;
    fog.ToSun = to_sun.xyz;
    fog.OverSky = to_sun.w;
    fog.Sun = sun.rgb;
    fog.Reach = sun.a;
    fog.Grid = uploads.Load<uint4>(at + 80);
    return fog;
}
// A pixel's ray: where it begins, the way it goes, and the meters to what shows there.
struct FogRay
{
    float3 From;
    float3 Way;
    float Length;
    bool Sky;
};
FogRay FogRayAt(float2 pixel, float depth)
{
    const float2 ndc = float2(pixel.x * Lighting.Size.z * 2.0 - 1.0,
                              1.0 - pixel.y * Lighting.Size.w * 2.0);
    const float4 place = mul(Lighting.ClipToWorld, float4(ndc, depth, 1));
    FogRay ray;
    ray.Sky = depth <= 0.0;
    if (Lighting.Eye.w != 0.0)
    {
        // Without a division, for what is endlessly far.
        const float3 toward = place.xyz - Lighting.Eye.xyz * place.w;
        ray.From = Lighting.Eye.xyz;
        ray.Way = normalize(toward);
        ray.Length = ray.Sky ? FOG_FARTHEST : length(toward) / place.w;
    }
    else
    {
        const float3 world = place.xyz / place.w;
        ray.Way = Lighting.Forward.xyz;
        ray.Length = dot(world - Lighting.Eye.xyz, ray.Way);
        ray.From = world - ray.Way * ray.Length;
    }
    return ray;
}
// The ray to a place in the scene.
FogRay FogRayTo(float3 world)
{
    FogRay ray;
    ray.Sky = false;
    if (Lighting.Eye.w != 0.0)
    {
        ray.From = Lighting.Eye.xyz;
        ray.Length = length(world - ray.From);
        ray.Way = (world - ray.From) / max(ray.Length, 1e-4);
    }
    else
    {
        ray.Way = Lighting.Forward.xyz;
        ray.Length = dot(world - Lighting.Eye.xyz, ray.Way);
        ray.From = world - ray.Way * ray.Length;
    }
    return ray;
}
// How much fog lies between two distances along a ray: light is less by exp(-this).
float FogBetween(FogAt fog, float3 from, float3 way, float nearer, float farther)
{
    const float across = max(farther - nearer, 0.0);
    const float above = from.y + way.y * nearer - fog.Height;
    const float thins = fog.Falloff * way.y;
    const float here = exp(clamp(-fog.Falloff * above, -FOG_STEEPEST, FOG_STEEPEST));
    const float through =
        abs(thins) * across > 1e-4
            ? (1.0 - exp(clamp(-thins * across, -FOG_STEEPEST, FOG_STEEPEST))) / thins
            : across;
    return min(fog.Density * here * through, FOG_STEEPEST);
}
// The share of light, for each way out of a whole sphere, that goes on by an angle's
// cosine from the way it came (Henyey and Greenstein, 1941).
float FogPhase(float cosine, float forward)
{
    const float g2 = forward * forward;
    const float below = max(1.0 + g2 - 2.0 * forward * cosine, 1e-3);
    return (1.0 - g2) / (4.0 * PI * below * sqrt(below));
}
// The light a ray's fog has everywhere: its own, and what the sky gives it.
float3 FogAmbient(FogAt fog, float3 way)
{
    return fog.Glow + fog.Color * fog.SkyLight * SkyAmbient(way);
}
// The light that fog the sun reaches sends along a ray, with the light it has everywhere.
float3 FogSunlit(FogAt fog, float3 way)
{
    return FogAmbient(fog, way) +
           fog.Color * fog.Sun * FogPhase(dot(way, fog.ToSun), fog.Forward);
}
// How far along a ray the near side of a slice of cells is, counted from 0, and the
// slice at a distance: thinner near the eye, where they are seen largest.
float FogAway(FogAt fog, float slice)
{
    const float share = slice / (float)fog.Grid.z;
    return fog.Start + (fog.Reach - fog.Start) * share * share;
}
float FogSliceAt(FogAt fog, float away)
{
    return (float)fog.Grid.z * sqrt(saturate((away - fog.Start) / (fog.Reach - fog.Start)));
}
// What a texture of cells has at a place, from 0 to 1 right and down the view and in
// slices from the middle of the first, between the cells around it. FOG_CELLS is that
// texture, named by the shader: Shader Model 5 reads the index straight from constants.
float4 FogCells(FogAt fog, float2 place, float slice)
{
    Texture2D<float4> map = ResourceDescriptorHeap[FOG_CELLS];
    SamplerState filter = SamplerDescriptorHeap[SKY_SAMPLER];
    const float2 size = float2(fog.Grid.xy);
    const float2 whole = size * float2((float)fog.Grid.w,
                                       (float)((fog.Grid.z + fog.Grid.w - 1) / fog.Grid.w));
    // Not into the slice beside.
    const float2 at = clamp(place * size, float2(0.5, 0.5), size - 0.5);
    const float inside = clamp(slice, 0.0, (float)(fog.Grid.z - 1));
    const uint near = (uint)inside;
    const uint far = min(near + 1, fog.Grid.z - 1);
    const float2 near_tile = float2((float)(near % fog.Grid.w), (float)(near / fog.Grid.w));
    const float2 far_tile = float2((float)(far % fog.Grid.w), (float)(far / fog.Grid.w));
    return lerp(map.SampleLevel(filter, (near_tile * size + at) / whole, 0),
                map.SampleLevel(filter, (far_tile * size + at) / whole, 0), frac(inside));
}
// The fog along a ray of a pixel, as light, and in alpha the share that is left of what is
// behind. With FOG_CELLS as FogGather.hlsl gathered them, theirs is the light as far as they
// reach; without, and beyond, the sun lights it all.
float4 FogBefore(FogAt fog, FogRay ray, float2 pixel)
{
    float3 light = float3(0, 0, 0);
    float left = 1.0;
    float before = fog.Start;
    if (fog.Grid.z != 0)
    {
        const float ends = min(ray.Length, fog.Reach);
        const float slice = FogSliceAt(fog, ends);
        // A cell has what is before its far side; before the first there is nothing.
        const float4 found =
            FogCells(fog, pixel * Lighting.Size.zw, slice - 1.0) * saturate(slice);
        left = exp(-FogBetween(fog, ray.From, ray.Way, before, ends));
        // As much of it as this pixel's own ray has.
        if (found.a > 0.0)
        {
            light = found.rgb * ((1.0 - left) / found.a);
        }
        before = max(ends, before);
    }
    const float beyond = exp(-FogBetween(fog, ray.From, ray.Way, before, ray.Length));
    light += FogSunlit(fog, ray.Way) * (left * (1.0 - beyond));
    left *= beyond;
    const float share = ray.Sky ? fog.OverSky : 1.0;
    return float4(light * share, lerp(1.0, left, share));
}
#endif
