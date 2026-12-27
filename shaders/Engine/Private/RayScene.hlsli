// The scene as rays meet it: its instances' records in the frame's uploads,
// the surface at a hit, and the light that leaves it.
#ifndef TB_RAY_SCENE_HLSLI
#define TB_RAY_SCENE_HLSLI
// A shader that has the scene's constants elsewhere than in RayConstants says
// where, as TRACING_SCENE and TRACING_CONE, before it includes this.
#ifdef TRACING_SCENE
#include "Lighting.hlsli"
#else
#include "RayCommon.hlsli"
#define TRACING_SCENE Tracing.Scene
#define TRACING_CONE Tracing.Cone
#endif
// The most light a ray brings, so that one ray in many that finds a lamp
// does not leave a spot.
#define MOST_LIGHT 8.0
// Bytes of an instance's record, and of a vertex.
#define INSTANCE_BYTES 96
#define VERTEX_BYTES 32
#define INSTANCE_LIT 1u
struct Instance
{
    uint Vertices; uint VertexOffset; uint Indices; uint Flags;
    uint BaseMap; uint SurfaceMap; uint EmissiveMap; uint Filter;
    float4 Color;
    float4 Surface; // roughness, metallic, and the base map's longer side in texels
    float4 UV;
    float4 Emissive; // and the alpha cutoff
};
Instance ReadInstance(uint id)
{
    ByteAddressBuffer uploads = ResourceDescriptorHeap[Lighting.Lights.x];
    const uint at = TRACING_SCENE.y + id * INSTANCE_BYTES;
    const uint4 where = uploads.Load4(at);
    const uint4 maps = uploads.Load4(at + 16);
    Instance instance;
    instance.Vertices = where.x;
    instance.VertexOffset = where.y;
    instance.Indices = where.z;
    instance.Flags = where.w;
    instance.BaseMap = maps.x;
    instance.SurfaceMap = maps.y;
    instance.EmissiveMap = maps.z;
    instance.Filter = maps.w;
    instance.Color = uploads.Load<float4>(at + 32);
    instance.Surface = uploads.Load<float4>(at + 48);
    instance.UV = uploads.Load<float4>(at + 64);
    instance.Emissive = uploads.Load<float4>(at + 80);
    return instance;
}
uint3 TriangleOf(Instance instance, uint primitive)
{
    ByteAddressBuffer indices = ResourceDescriptorHeap[NonUniformResourceIndex(instance.Indices)];
    return indices.Load3(primitive * 12);
}
float2 TextureAt(Instance instance, uint corner)
{
    ByteAddressBuffer vertices = ResourceDescriptorHeap[NonUniformResourceIndex(instance.Vertices)];
    const float2 uv = vertices.Load<float2>(instance.VertexOffset + corner * VERTEX_BYTES + 24);
    return uv * instance.UV.xy + instance.UV.zw;
}
// Whether a surface that a texture cuts out is there at a point of it.
bool IsThere(uint id, uint primitive, float2 across)
{
    const Instance instance = ReadInstance(id);
    const uint3 corners = TriangleOf(instance, primitive);
    const float2 uv = TextureAt(instance, corners.x) * (1.0 - across.x - across.y) +
                      TextureAt(instance, corners.y) * across.x +
                      TextureAt(instance, corners.z) * across.y;
    Texture2D<float4> map = ResourceDescriptorHeap[NonUniformResourceIndex(instance.BaseMap)];
    SamplerState filter = SamplerDescriptorHeap[NonUniformResourceIndex(instance.Filter)];
    return map.SampleLevel(filter, uv, 0.0).a * instance.Color.a >= instance.Emissive.w;
}
RayDesc MakeRay(float3 origin, float3 direction, float farthest)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.0;
    ray.TMax = farthest;
    return ray;
}
// Where a ray leaves a surface so that it does not meet it again.
float3 Above(float3 world, float3 normal)
{
    const float away = length(world - Lighting.Eye.xyz);
    return world + normal * (0.002 + 0.0006 * away);
}
bool Blocked(float3 origin, float3 direction, float farthest)
{
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[TRACING_SCENE.x];
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
    query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, MakeRay(origin, direction, farthest));
    while (query.Proceed())
    {
        if (IsThere(query.CandidateInstanceID(), query.CandidatePrimitiveIndex(),
                    query.CandidateTriangleBarycentrics()))
        {
            query.CommitNonOpaqueTriangleHit();
        }
    }
    return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}
// A pair of numbers from 0 to 1 for each pixel, frame and use: a hash of the
// pixel, moved each frame by a sequence that fills the square evenly
// (Roberts, "The Unreasonable Effectiveness of Quasirandom Sequences").
uint Hash(uint value)
{
    const uint state = value * 747796405u + 2891336453u;
    const uint word = ((state >> ((state >> 28) + 4)) ^ state) * 277803737u;
    return (word >> 22) ^ word;
}
float2 Random(uint2 pixel, uint use)
{
    const uint first = Hash(pixel.x + Hash(pixel.y + Hash(use)));
    const uint second = Hash(first);
    const float2 start = float2((float)(first >> 8), (float)(second >> 8)) / 16777216.0;
    return frac(start + (float)(TRACING_SCENE.z & 1023) * float2(0.7548776662, 0.5698402910));
}
// A direction given about +Z, turned to be about an axis (Duff et al.,
// "Building an Orthonormal Basis, Revisited", 2017).
float3 AroundAxis(float3 direction, float3 axis)
{
    const float handed = axis.z >= 0.0 ? 1.0 : -1.0;
    const float a = -1.0 / (handed + axis.z);
    const float b = axis.x * axis.y * a;
    const float3 across = float3(1.0 + handed * axis.x * axis.x * a, handed * b, -handed * axis.x);
    const float3 along = float3(b, handed + axis.y * axis.y * a, -axis.y);
    return normalize(across * direction.x + along * direction.y + axis * direction.z);
}
float2 OnDisk(float2 random)
{
    const float angle = random.x * 2.0 * PI;
    return float2(cos(angle), sin(angle)) * sqrt(random.y);
}
// A way about a normal, chosen as often as a matte surface sends light it.
float3 AboutNormal(float2 random, float3 normal)
{
    const float2 disk = OnDisk(random);
    return AroundAxis(float3(disk, sqrt(max(1.0 - random.y, 0.0))), normal);
}
struct Hit
{
    bool Any;
    float Distance;
    float3 World;
    float3 Normal; // toward the ray
    float3 BaseColor;
    float3 Emissive;
    float Roughness;
    float Metallic;
    bool Lit;
};
// Follow a ray to the first surface it meets. `spread` is the radians the
// ray widens by, which choose the levels of the textures it reads.
Hit Trace(float3 origin, float3 direction, float spread)
{
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[TRACING_SCENE.x];
    RayQuery<RAY_FLAG_NONE> query;
    query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, MakeRay(origin, direction, TRACING_CONE.y));
    while (query.Proceed())
    {
        if (IsThere(query.CandidateInstanceID(), query.CandidatePrimitiveIndex(),
                    query.CandidateTriangleBarycentrics()))
        {
            query.CommitNonOpaqueTriangleHit();
        }
    }
    Hit hit;
    hit.Any = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    hit.Distance = TRACING_CONE.y;
    hit.World = origin + direction * TRACING_CONE.y;
    hit.Normal = -direction;
    hit.BaseColor = float3(0, 0, 0);
    hit.Emissive = float3(0, 0, 0);
    hit.Roughness = 1.0;
    hit.Metallic = 0.0;
    hit.Lit = false;
    if (!hit.Any)
    {
        return hit;
    }
    const Instance instance = ReadInstance(query.CommittedInstanceID());
    const uint3 corners = TriangleOf(instance, query.CommittedPrimitiveIndex());
    const float2 across = query.CommittedTriangleBarycentrics();
    const float3 weights = float3(1.0 - across.x - across.y, across.x, across.y);
    const float3x4 placed = query.CommittedObjectToWorld3x4();
    const float3 row0 = placed[0].xyz;
    const float3 row1 = placed[1].xyz;
    const float3 row2 = placed[2].xyz;
    ByteAddressBuffer vertices = ResourceDescriptorHeap[NonUniformResourceIndex(instance.Vertices)];
    const uint at0 = instance.VertexOffset + corners.x * VERTEX_BYTES;
    const uint at1 = instance.VertexOffset + corners.y * VERTEX_BYTES;
    const uint at2 = instance.VertexOffset + corners.z * VERTEX_BYTES;
    const float3 bent = vertices.Load<float3>(at0 + 12) * weights.x +
                        vertices.Load<float3>(at1 + 12) * weights.y +
                        vertices.Load<float3>(at2 + 12) * weights.z;
    const float3 normal = float3(dot(cross(row1, row2), bent), dot(cross(row2, row0), bent),
                                 dot(cross(row0, row1), bent));
    const float2 uv0 = TextureAt(instance, corners.x);
    const float2 uv_edge1 = TextureAt(instance, corners.y) - uv0;
    const float2 uv_edge2 = TextureAt(instance, corners.z) - uv0;
    const float2 uv = uv0 + uv_edge1 * weights.y + uv_edge2 * weights.z;
    const float3 place0 = vertices.Load<float3>(at0);
    const float3 side1 = vertices.Load<float3>(at1) - place0;
    const float3 side2 = vertices.Load<float3>(at2) - place0;
    const float3 edge1 = float3(dot(row0, side1), dot(row1, side1), dot(row2, side1));
    const float3 edge2 = float3(dot(row0, side2), dot(row1, side2), dot(row2, side2));
    // The texture coordinates a meter of the surface spans.
    const float density = sqrt(abs(uv_edge1.x * uv_edge2.y - uv_edge1.y * uv_edge2.x) /
                               max(length(cross(edge1, edge2)), 1e-9));
    hit.Distance = query.CommittedRayT();
    hit.World = origin + direction * hit.Distance;
    hit.Normal = normalize(normal);
    if (dot(hit.Normal, direction) > 0.0)
    {
        hit.Normal = -hit.Normal;
    }
    Texture2D<float4> base_map = ResourceDescriptorHeap[NonUniformResourceIndex(instance.BaseMap)];
    Texture2D<float4> surface_map =
        ResourceDescriptorHeap[NonUniformResourceIndex(instance.SurfaceMap)];
    Texture2D<float4> emissive_map =
        ResourceDescriptorHeap[NonUniformResourceIndex(instance.EmissiveMap)];
    SamplerState filter = SamplerDescriptorHeap[NonUniformResourceIndex(instance.Filter)];
    const float footprint = density * spread * (hit.Distance + length(origin - Lighting.Eye.xyz));
    const float level = log2(max(footprint * instance.Surface.z, 1.0));
    const float4 surface = surface_map.SampleLevel(filter, uv, level);
    hit.BaseColor = saturate(base_map.SampleLevel(filter, uv, level).rgb * instance.Color.rgb);
    hit.Emissive = emissive_map.SampleLevel(filter, uv, level).rgb * instance.Emissive.rgb;
    hit.Roughness = max(saturate(surface.g * instance.Surface.x), 0.05);
    hit.Metallic = saturate(surface.b * instance.Surface.y);
    hit.Lit = (instance.Flags & INSTANCE_LIT) != 0;
    return hit;
}
// How far a ray to a light goes before it is at the light.
float ReachOfLight(LightAt light)
{
    return light.Distance < 1e5 ? max(light.Distance - light.Size, 0.0) : TRACING_CONE.y;
}
// What every light gives of a hit, each that has a channel followed to its
// middle.
float3 LightsOn(Hit hit, float3 view)
{
    ByteAddressBuffer lights = ResourceDescriptorHeap[Lighting.Lights.x];
    const float3 origin = Above(hit.World, hit.Normal);
    const float3 diffuse = hit.BaseColor * (1.0 - hit.Metallic);
    const float3 specular = lerp(float3(0.04, 0.04, 0.04), hit.BaseColor, hit.Metallic);
    const float a = hit.Roughness * hit.Roughness;
    const float n_dot_v = saturate(abs(dot(hit.Normal, view)) + 1e-5);
    float3 sum = float3(0, 0, 0);
    for (uint index = 0; index < Lighting.Lights.z; index++)
    {
        const LightAt light = ReadLight(lights, index, hit.World);
        const float3 given = Shade(diffuse, specular, a * a, hit.Normal, view, light.ToLight,
                                   n_dot_v) * light.Radiance;
        if (max(given.r, max(given.g, given.b)) < 0.001)
        {
            continue;
        }
        if (light.Channel == 0 || !Blocked(origin, light.ToLight, ReachOfLight(light)))
        {
            sum += given;
        }
    }
    return sum;
}
// One light of those that reach a hit, chosen by how much each would give
// were nothing in its way, and how many times it counts to stand for them all.
struct ChosenLight
{
    float3 ToLight;
    float3 Radiance;
    float Reach;
    float Times; // 0 for no light
    bool Casts;
};
ChosenLight ChooseLight(Hit hit, float random)
{
    ByteAddressBuffer lights = ResourceDescriptorHeap[Lighting.Lights.x];
    float total = 0.0;
    float left = random;
    float weight_chosen = 0.0;
    ChosenLight chosen;
    chosen.ToLight = float3(0, 1, 0);
    chosen.Radiance = float3(0, 0, 0);
    chosen.Reach = 0.0;
    chosen.Times = 0.0;
    chosen.Casts = false;
    for (uint index = 0; index < Lighting.Lights.z; index++)
    {
        const LightAt light = ReadLight(lights, index, hit.World);
        const float weight = dot(light.Radiance, float3(0.2126, 0.7152, 0.0722)) *
                             saturate(dot(hit.Normal, light.ToLight));
        if (weight <= 0.0)
        {
            continue;
        }
        total += weight;
        const float chance = weight / total;
        if (left < chance)
        {
            left /= chance;
            weight_chosen = weight;
            chosen.ToLight = light.ToLight;
            chosen.Radiance = light.Radiance;
            chosen.Reach = ReachOfLight(light);
            chosen.Casts = light.Channel != 0;
        }
        else
        {
            left = (left - chance) / max(1.0 - chance, 1e-6);
        }
    }
    if (weight_chosen > 0.0)
    {
        chosen.Times = total / weight_chosen;
        if (chosen.Casts && Blocked(Above(hit.World, hit.Normal), chosen.ToLight, chosen.Reach))
        {
            chosen.Times = 0.0;
        }
    }
    return chosen;
}
// What a matte surface sends on of the light of one light at a hit, less its
// color.
float3 OneLightOn(Hit hit, float random)
{
    const ChosenLight light = ChooseLight(hit, random);
    return light.Radiance * (saturate(dot(hit.Normal, light.ToLight)) * light.Times / PI);
}
// The light that leaves a hit against the ray that found it: every light's, and
// of the sky's what a surface with nothing about it would get.
float3 LightLeaving(Hit hit, float3 direction)
{
    if (!hit.Lit)
    {
        return hit.BaseColor;
    }
    const float3 specular = lerp(float3(0.04, 0.04, 0.04), hit.BaseColor, hit.Metallic);
    const float n_dot_v = saturate(abs(dot(hit.Normal, direction)) + 1e-5);
    float3 light = LightsOn(hit, -direction) + hit.Emissive;
    light += SkyLight(hit.Normal, 1.0) * hit.BaseColor * (1.0 - hit.Metallic);
    light += SkyLight(reflect(direction, hit.Normal), hit.Roughness) *
             EnvironmentBRDF(specular, hit.Roughness, n_dot_v);
    return light;
}
float3 Bounded(float3 light)
{
    const float most = max(light.r, max(light.g, light.b));
    return most > MOST_LIGHT ? light * (MOST_LIGHT / most) : light;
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
#endif
