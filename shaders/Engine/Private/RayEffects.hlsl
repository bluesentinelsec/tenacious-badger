// The effects of the ray-traced lighting modes, a ray or a few for each
// pixel, which the denoisers then smooth over time and space:
//
// - ShadowsCS: how much of each light with a channel reaches the pixel, by
//   one ray to a point of the light, so that shadows soften with distance.
// - LightsCS: how much of what every other light that casts a shadow gives
//   reaches the pixel, by a ray to one of them, chosen as often as it gives.
// - ReflectionsCS: the light from where a surface reflects, about a normal
//   chosen of its microfacets that are seen (Heitz, "Sampling the GGX
//   Distribution of Visible Normals", 2018).
// - BounceCS: the light from every way about the pixel, one way a frame: the
//   sky's where nothing is met, and otherwise what a surface sends on of
//   one light and of the sky it sees.
//
// - PathReflectionsCS and PathBounceCS: the last two for the path tracing
//   mode, whose rays go on from surface to surface.
//
// All but the first two write how far their ray went in alpha.
#include "RayScene.hlsli"
// The most light a ray brings, so that one ray in many that finds a lamp
// does not leave a spot.
#define MOST_LIGHT 8.0
// The most surfaces a path goes to beyond the pixel's own.
#define PATH_SURFACES 4u
struct Pixel
{
    bool Any;
    float3 World;
    float3 Normal;
    float Roughness;
};
Pixel ReadPixel(int2 at)
{
    Texture2D<float> depth_map = ResourceDescriptorHeap[Ray.Depth];
    Texture2D<float2> normal_map = ResourceDescriptorHeap[Ray.Normal];
    Texture2D<float4> surface_map = ResourceDescriptorHeap[Ray.Surface];
    const float depth = depth_map.Load(int3(at, 0));
    const float4 surface = surface_map.Load(int3(at, 0));
    Pixel pixel;
    pixel.Any = depth > 0.0 && surface.a >= 0.5;
    pixel.World = WorldAt(at, max(depth, 1e-7));
    pixel.Normal = DecodeNormal(normal_map.Load(int3(at, 0)));
    pixel.Roughness = surface.g;
    return pixel;
}
float3 Bounded(float3 light)
{
    const float most = max(light.r, max(light.g, light.b));
    return most > MOST_LIGHT ? light * (MOST_LIGHT / most) : light;
}
[numthreads(8, 8, 1)]
void ShadowsCS(uint3 thread : SV_DispatchThreadID)
{
    if (Outside(thread.xy))
    {
        return;
    }
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    ByteAddressBuffer lights = ResourceDescriptorHeap[Lighting.Lights.x];
    const Pixel pixel = ReadPixel(int2(thread.xy));
    float4 visible = float4(1, 1, 1, 1);
    if (!pixel.Any)
    {
        output[thread.xy] = visible;
        return;
    }
    const float3 origin = Above(pixel.World, pixel.Normal);
    for (uint index = 0; index < Lighting.Lights.z; index++)
    {
        const LightAt light = ReadLight(lights, index, pixel.World);
        if (light.Channel == 0 || light.Channel > SHADOW_CHANNELS)
        {
            continue;
        }
        const float2 disk = OnDisk(Random(thread.xy, light.Channel)) * light.Size;
        const float along = light.Distance < 1e5 ? light.Distance : 1.0;
        const float3 to_light = AroundAxis(float3(disk, along), light.ToLight);
        const float gives = max(light.Radiance.r, max(light.Radiance.g, light.Radiance.b));
        bool blocked = dot(pixel.Normal, to_light) <= 0.0;
        if (!blocked && gives > 0.0)
        {
            blocked = Blocked(origin, to_light, ReachOfLight(light));
        }
        if (blocked)
        {
            visible[light.Channel - 1] = 0.0;
        }
    }
    output[thread.xy] = visible;
}
// The part of the shared lights' light that arrives, for each color: what one
// gives, as many times as it stands for them all, by what they would give
// together. The lighting pass has that sum without noise, and multiplies it by
// this (Heitz et al., "Combining Analytic Direct Illumination and Stochastic
// Shadows", 2018), so that only where there is a shadow is there any.
[numthreads(8, 8, 1)]
void LightsCS(uint3 thread : SV_DispatchThreadID)
{
    if (Outside(thread.xy))
    {
        return;
    }
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    ByteAddressBuffer lights = ResourceDescriptorHeap[Lighting.Lights.x];
    const Pixel pixel = ReadPixel(int2(thread.xy));
    output[thread.xy] = float4(1, 1, 1, 1);
    if (!pixel.Any)
    {
        return;
    }
    Texture2D<float4> base_map = ResourceDescriptorHeap[Ray.BaseColor];
    Texture2D<float4> surface_map = ResourceDescriptorHeap[Ray.Surface];
    const float3 base = base_map.Load(int3(thread.xy, 0)).rgb;
    const float metallic = surface_map.Load(int3(thread.xy, 0)).r;
    const float3 diffuse = base * (1.0 - metallic);
    const float3 specular = lerp(float3(0.04, 0.04, 0.04), base, metallic);
    const float3 view = ViewFrom(pixel.World);
    const float n_dot_v = saturate(abs(dot(pixel.Normal, view)) + 1e-5);
    const float a = max(pixel.Roughness, 0.02) * max(pixel.Roughness, 0.02);
    float3 sum = float3(0, 0, 0);
    float3 chosen = float3(0, 0, 0);
    float total = 0.0;
    float weight_chosen = 0.0;
    float left = Random(thread.xy, 5).x;
    float3 to_chosen = float3(0, 1, 0);
    float size = 0.0;
    float distance = 0.0;
    float reach = 0.0;
    for (uint index = 0; index < Lighting.Lights.z; index++)
    {
        const LightAt light = ReadLight(lights, index, pixel.World);
        if (light.Channel <= SHADOW_CHANNELS)
        {
            continue;
        }
        const float3 given = Shade(diffuse, specular, a * a, pixel.Normal, view, light.ToLight,
                                   n_dot_v) * light.Radiance;
        const float weight = dot(given, float3(0.2126, 0.7152, 0.0722));
        if (weight <= 0.0)
        {
            continue;
        }
        sum += given;
        total += weight;
        const float chance = weight / total;
        if (left < chance)
        {
            left /= chance;
            weight_chosen = weight;
            chosen = given;
            to_chosen = light.ToLight;
            size = light.Size;
            distance = light.Distance < 1e5 ? light.Distance : 1.0;
            reach = ReachOfLight(light);
        }
        else
        {
            left = (left - chance) / max(1.0 - chance, 1e-6);
        }
    }
    if (weight_chosen <= 0.0)
    {
        return;
    }
    const float2 disk = OnDisk(Random(thread.xy, 6)) * size;
    const float3 to_light = AroundAxis(float3(disk, distance), to_chosen);
    if (dot(pixel.Normal, to_light) <= 0.0 ||
        Blocked(Above(pixel.World, pixel.Normal), to_light, reach))
    {
        output[thread.xy] = float4(0, 0, 0, 1);
        return;
    }
    output[thread.xy] = float4(chosen * (total / weight_chosen) / max(sum, 1e-6), 1);
}
// The normal of a microfacet that is seen, in the frame of the surface's.
float3 SeenNormal(float3 view, float a, float2 random)
{
    const float3 stretched = normalize(float3(a * view.x, a * view.y, view.z));
    const float size2 = dot(stretched.xy, stretched.xy);
    float3 across = float3(1, 0, 0);
    if (size2 > 1e-9)
    {
        across = float3(-stretched.y, stretched.x, 0) * rsqrt(size2);
    }
    const float3 along = cross(stretched, across);
    const float2 disk = OnDisk(random);
    const float part = 0.5 * (1.0 + stretched.z);
    const float down = (1.0 - part) * sqrt(saturate(1.0 - disk.x * disk.x)) + part * disk.y;
    const float3 normal = across * disk.x + along * down +
                          stretched * sqrt(saturate(1.0 - disk.x * disk.x - down * down));
    return normalize(float3(a * normal.x, a * normal.y, max(normal.z, 1e-6)));
}
// The way a surface reflects a view, of those its roughness spreads it to.
float3 Reflected(float3 view, float3 normal, float roughness, float2 random)
{
    const float a = roughness * roughness;
    const float3 direction = reflect(-view, normal);
    if (a <= 0.003)
    {
        return direction;
    }
    const float3 across = AroundAxis(float3(1, 0, 0), normal);
    const float3 along = AroundAxis(float3(0, 1, 0), normal);
    const float3 seen_from =
        float3(dot(view, across), dot(view, along), max(dot(view, normal), 1e-4));
    const float3 facet = SeenNormal(seen_from, a, random);
    const float3 turned = normalize(across * facet.x + along * facet.y + normal * facet.z);
    const float3 chosen = reflect(-view, turned);
    return dot(chosen, normal) > 0.0 ? chosen : direction;
}
[numthreads(8, 8, 1)]
void ReflectionsCS(uint3 thread : SV_DispatchThreadID)
{
    if (Outside(thread.xy))
    {
        return;
    }
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    const Pixel pixel = ReadPixel(int2(thread.xy));
    if (!pixel.Any || pixel.Roughness >= RAY_ROUGHEST)
    {
        output[thread.xy] = float4(0, 0, 0, 0);
        return;
    }
    const float3 view = ViewFrom(pixel.World);
    const float a = pixel.Roughness * pixel.Roughness;
    const float3 direction =
        Reflected(view, pixel.Normal, pixel.Roughness, Random(thread.xy, 11));
    const float spread = Tracing.Cone.x + 0.5 * a;
    const Hit hit = Trace(Above(pixel.World, pixel.Normal), direction, spread);
    if (!hit.Any)
    {
        output[thread.xy] = float4(Bounded(SkyLight(direction, 0.0)), Tracing.Cone.y);
        return;
    }
    if (!hit.Lit)
    {
        output[thread.xy] = float4(Bounded(hit.BaseColor), hit.Distance);
        return;
    }
    const float3 specular = lerp(float3(0.04, 0.04, 0.04), hit.BaseColor, hit.Metallic);
    const float n_dot_v = saturate(abs(dot(hit.Normal, direction)) + 1e-5);
    float3 light = LightsOn(hit, -direction) + hit.Emissive;
    light += SkyLight(hit.Normal, 1.0) * hit.BaseColor * (1.0 - hit.Metallic);
    light += SkyLight(reflect(direction, hit.Normal), hit.Roughness) *
             EnvironmentBRDF(specular, hit.Roughness, n_dot_v);
    output[thread.xy] = float4(Bounded(light), hit.Distance);
}
[numthreads(8, 8, 1)]
void BounceCS(uint3 thread : SV_DispatchThreadID)
{
    if (Outside(thread.xy))
    {
        return;
    }
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    const Pixel pixel = ReadPixel(int2(thread.xy));
    if (!pixel.Any)
    {
        output[thread.xy] = float4(0, 0, 0, 0);
        return;
    }
    const float3 direction = AboutNormal(Random(thread.xy, 21), pixel.Normal);
    const Hit hit = Trace(Above(pixel.World, pixel.Normal), direction, 0.1);
    if (!hit.Any)
    {
        output[thread.xy] = float4(Bounded(SkyLight(direction, 0.5)), Tracing.Cone.y);
        return;
    }
    // A metal sends light on as a matte surface of its color does, on the
    // whole: where it goes is lost in the light of every way about a pixel.
    float3 light = hit.BaseColor;
    if (hit.Lit)
    {
        const float3 on = AboutNormal(Random(thread.xy, 22), hit.Normal);
        float3 arrives = OneLightOn(hit, Random(thread.xy, 23).x);
        if (!Blocked(Above(hit.World, hit.Normal), on, Tracing.Cone.y))
        {
            arrives += SkyLight(on, 0.5);
        }
        light = hit.BaseColor * arrives + hit.Emissive;
    }
    output[thread.xy] = float4(Bounded(light), hit.Distance);
}
// The light a path brings, and how far its first surface is, in alpha: what
// each surface gives of itself and of the lights, all of them at the first
// and one chosen at each other, less what the surfaces before took; then on
// by the surface's gloss or by its matte color, whichever chance picks, as
// often as each gives; to the sky, or to the last surface a path goes to.
// `uses` is the first of the numbers its chances are drawn by.
float4 FollowPath(uint2 at, uint uses, Pixel pixel, float3 first, float spread, float blur)
{
    float3 origin = Above(pixel.World, pixel.Normal);
    float3 direction = first;
    float3 carried = float3(1, 1, 1);
    float3 light = float3(0, 0, 0);
    float went = Tracing.Cone.y;
    float widening = spread;
    float sky_blur = blur;
    for (uint surface = 0; surface < PATH_SURFACES; surface++)
    {
        const uint use = uses + surface * 4;
        const Hit hit = Trace(origin, direction, widening);
        if (surface == 0)
        {
            went = hit.Distance;
        }
        if (!hit.Any)
        {
            light += carried * SkyLight(direction, sky_blur);
            break;
        }
        if (!hit.Lit)
        {
            light += carried * hit.BaseColor;
            break;
        }
        const float3 view = -direction;
        const float3 diffuse = hit.BaseColor * (1.0 - hit.Metallic);
        const float3 specular = lerp(float3(0.04, 0.04, 0.04), hit.BaseColor, hit.Metallic);
        const float n_dot_v = saturate(abs(dot(hit.Normal, view)) + 1e-5);
        const float2 chance = Random(at, use);
        float3 lit = float3(0, 0, 0);
        if (surface == 0)
        {
            lit = LightsOn(hit, view);
        }
        else
        {
            const ChosenLight one = ChooseLight(hit, chance.x);
            const float a = hit.Roughness * hit.Roughness;
            lit = Shade(diffuse, specular, a * a, hit.Normal, view, one.ToLight, n_dot_v) *
                  one.Radiance * one.Times;
        }
        light += carried * (lit + hit.Emissive);
        // Where it goes on: its gloss counts whole, by the fit the lighting
        // pass has for it.
        const float3 gloss = EnvironmentBRDF(specular, hit.Roughness, n_dot_v);
        const float gloss_gives = max(gloss.r, max(gloss.g, gloss.b));
        const float matte_gives = max(diffuse.r, max(diffuse.g, diffuse.b));
        const float glossy = gloss_gives / max(gloss_gives + matte_gives, 1e-6);
        if (chance.y < glossy)
        {
            direction = Reflected(view, hit.Normal, hit.Roughness, Random(at, use + 1));
            carried *= gloss / glossy;
            widening += 0.5 * hit.Roughness * hit.Roughness;
            sky_blur = max(sky_blur, hit.Roughness);
        }
        else
        {
            direction = AboutNormal(Random(at, use + 1), hit.Normal);
            carried *= diffuse / (1.0 - glossy);
            widening += 0.1;
            sky_blur = max(sky_blur, 0.5);
        }
        // A path that brings little is ended by chance, and the others
        // count for it.
        const float goes_on = min(max(carried.r, max(carried.g, carried.b)), 1.0);
        if (Random(at, use + 2).x >= goes_on)
        {
            break;
        }
        carried /= goes_on;
        origin = Above(hit.World, hit.Normal);
    }
    return float4(Bounded(light), went);
}
[numthreads(8, 8, 1)]
void PathReflectionsCS(uint3 thread : SV_DispatchThreadID)
{
    if (Outside(thread.xy))
    {
        return;
    }
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    const Pixel pixel = ReadPixel(int2(thread.xy));
    if (!pixel.Any)
    {
        output[thread.xy] = float4(0, 0, 0, 0);
        return;
    }
    const float3 direction = Reflected(ViewFrom(pixel.World), pixel.Normal, pixel.Roughness,
                                       Random(thread.xy, 11));
    const float spread = Tracing.Cone.x + 0.5 * pixel.Roughness * pixel.Roughness;
    output[thread.xy] = FollowPath(thread.xy, 31, pixel, direction, spread, 0.0);
}
[numthreads(8, 8, 1)]
void PathBounceCS(uint3 thread : SV_DispatchThreadID)
{
    if (Outside(thread.xy))
    {
        return;
    }
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    const Pixel pixel = ReadPixel(int2(thread.xy));
    if (!pixel.Any)
    {
        output[thread.xy] = float4(0, 0, 0, 0);
        return;
    }
    const float3 direction = AboutNormal(Random(thread.xy, 21), pixel.Normal);
    output[thread.xy] = FollowPath(thread.xy, 61, pixel, direction, 0.1, 0.5);
}
