// The three effects of the hybrid lighting mode, a ray or a few for each
// pixel, which the denoisers then smooth over time and space:
//
// - ShadowsCS: how much of each light with a channel reaches the pixel, by
//   one ray to a point of the light, so that shadows soften with distance.
// - ReflectionsCS: the light from where a surface reflects, about a normal
//   chosen of its microfacets that are seen (Heitz, "Sampling the GGX
//   Distribution of Visible Normals", 2018).
// - BounceCS: the light from every way about the pixel, one way a frame: the
//   sky's where nothing is met, and otherwise what a surface sends on of
//   one light and of the sky it sees.
//
// The last two write how far their ray went in alpha.
#include "RayScene.hlsli"
// The most light a ray brings, so that one ray in many that finds a lamp
// does not leave a spot.
#define MOST_LIGHT 8.0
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
        if (light.Channel == 0)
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
    float3 direction = reflect(-view, pixel.Normal);
    if (a > 0.003)
    {
        const float3 across = AroundAxis(float3(1, 0, 0), pixel.Normal);
        const float3 along = AroundAxis(float3(0, 1, 0), pixel.Normal);
        const float3 seen_from =
            float3(dot(view, across), dot(view, along), max(dot(view, pixel.Normal), 1e-4));
        const float3 facet = SeenNormal(seen_from, a, Random(thread.xy, 11));
        const float3 turned =
            normalize(across * facet.x + along * facet.y + pixel.Normal * facet.z);
        const float3 chosen = reflect(-view, turned);
        if (dot(chosen, pixel.Normal) > 0.0)
        {
            direction = chosen;
        }
    }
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
