// Unreal's default lit shading model: a Lambert diffuse, and a specular of
// GGX's distribution, Smith's joint visibility (approximated), and
// Schlick's Fresnel, with Unreal's remapping of roughness (a = roughness
// squared). Each pixel's place in the world comes back from its depth
// through the inverse of the frame's clip transform. Ambient light comes
// from the sky: a cube map, filtered, or the colors of a procedural
// sky (or of the ambient light without one), blended toward the average of
// the half they face as a surface roughens; reflections are scaled by
// Karis's analytical fit of the environment BRDF; without reflections, the
// specular takes the ambient light the surface faces, so that metals do not
// go black. The sky's part of both is kept to what the scene around the pixel lets
// in, where that was found (AmbientOcclusion.hlsl). Point and spot lights
// fall off by the inverse square of their distance, windowed to nothing at
// their range; a spot's cone fades between its angles, squared, as
// Unreal's do. The sun's light is shadowed by the first cascade of its map
// that holds the pixel, filtered over three texels each way, and fades to
// lit at the end of the last; a point or a spot light's by a map of its own, where it
// has one. What a surface gives of its own light is added at the end.
//
// Where rays are traced, their passes' textures stand in: the shadows of the
// lights that have a channel for the map's, the part that arrives of what the
// other lights that cast shadows give together, reflections for the sky's up to
// a roughness, or at any where paths are followed, and the light that
// bounces for the ambient light.
struct GBufferIndices
{
    uint BaseColor; uint Normal; uint Surface; uint Depth; uint Emissive; uint Shadows;
    uint TracedShadows; uint TracedReflections; uint TracedBounce;
    uint TracedLights; uint Occlusion;
};
ConstantBuffer<GBufferIndices> GBuffer : register(b0);
#include "Lighting.hlsli"
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
#ifdef LIGHTING_UNSHADOWED
float SunVisible(float3 world, float3 normal, ByteAddressBuffer uploads)
{
    return 1.0;
}
#else
#define SUN_SHADOW_MAP GBuffer.Shadows
#include "SunShadow.hlsli"
#include "LightShadow.hlsli"
#endif
// What of the sky's light arrives where a part of it is open: more on a bright
// surface, whose surroundings, taken to be like it, send light on (Jimenez et al.,
// 2016).
float3 OpenToLight(float open, float3 albedo)
{
    const float3 a = 2.0404 * albedo - 0.3324;
    const float3 b = -4.7951 * albedo + 0.6417;
    const float3 c = 2.7552 * albedo + 0.6903;
    return max(open, ((open * a + b) * open + c) * open);
}
float4 MainPS(VertexOut input) : SV_Target
{
    const int3 texel = int3(input.Position.xy, 0);
    Texture2D<float> depth_map = ResourceDescriptorHeap[GBuffer.Depth];
    const float depth = depth_map.Load(texel);
    if (depth <= 0.0)
    {
        return float4(Lighting.Clear.rgb, 1);
    }
    Texture2D<float4> base_map = ResourceDescriptorHeap[GBuffer.BaseColor];
    Texture2D<float2> normal_map = ResourceDescriptorHeap[GBuffer.Normal];
    Texture2D<float4> surface_map = ResourceDescriptorHeap[GBuffer.Surface];
    const float3 base = base_map.Load(texel).rgb;
    const float4 surface = surface_map.Load(texel);
    if (surface.a < 0.5)
    {
        return float4(base, 1);
    }
    const float3 normal = DecodeNormal(normal_map.Load(texel));
    const float2 ndc = float2(input.Position.x * Lighting.Size.z * 2.0 - 1.0,
                              1.0 - input.Position.y * Lighting.Size.w * 2.0);
    const float4 place = mul(Lighting.ClipToWorld, float4(ndc, depth, 1));
    const float3 world = place.xyz / place.w;
    float3 view = -Lighting.Forward.xyz;
    if (Lighting.Eye.w != 0.0)
    {
        view = normalize(Lighting.Eye.xyz - world);
    }
    const float n_dot_v = saturate(abs(dot(normal, view)) + 1e-5);
    const float metallic = surface.r;
    const float roughness = max(surface.g, 0.02);
    const float a = roughness * roughness;
    const float a2 = a * a;
    const float3 diffuse = base * (1.0 - metallic);
    const float3 specular = lerp(float3(0.04, 0.04, 0.04), base, metallic);
    float3 color = float3(0, 0, 0);
    ByteAddressBuffer lights = ResourceDescriptorHeap[Lighting.Lights.x];
    float4 traced = float4(1, 1, 1, 1);
    if ((Lighting.Lights.w & LIGHTING_RAY_SHADOWS) != 0)
    {
        Texture2D<float4> traced_map = ResourceDescriptorHeap[GBuffer.TracedShadows];
        traced = traced_map.Load(texel);
    }
    float3 together = float3(0, 0, 0); // of the lights with no channel of their own
    const uint3 masks = LightMasksAt(input.Position.xy, world);
    for (uint word = 0; word < Lighting.Grid.y; word++)
    {
        for (uint left = LightsHere(lights, masks, word); left != 0; left &= left - 1)
        {
            const LightAt light = ReadLight(lights, word * 32 + firstbitlow(left), world);
            const float3 given =
                Shade(diffuse, specular, a2, normal, view, light.ToLight, n_dot_v) * light.Radiance;
            if (light.Channel > SHADOW_CHANNELS)
            {
                together += given;
                continue;
            }
            float visible = 1.0;
            if (light.Channel != 0 && (Lighting.Lights.w & LIGHTING_RAY_SHADOWS) != 0)
            {
                visible = traced[light.Channel - 1];
            }
            else if (light.Mapped && Lighting.Shadows.x != 0 && dot(normal, light.ToLight) > 0.0)
            {
                visible = SunVisible(world, normal, lights);
            }
#ifndef LIGHTING_UNSHADOWED
            else if (light.Tiled && any(given > 0.0))
            {
                visible = LightVisible(light.Map, light.Size, light.ToLight, world, normal,
                                       lights);
            }
#endif
            color += given * visible;
        }
    }
    if ((Lighting.Lights.w & LIGHTING_RAY_LIGHTS) != 0)
    {
        Texture2D<float4> lights_map = ResourceDescriptorHeap[GBuffer.TracedLights];
        together *= lights_map.Load(texel).rgb;
    }
    color += together;
    Texture2D<float4> emissive_map = ResourceDescriptorHeap[GBuffer.Emissive];
    const float occlusion = surface.b;
    float3 ambient = SkyAmbient(normal);
    if ((Lighting.Lights.w & LIGHTING_RAY_BOUNCE) != 0)
    {
        Texture2D<float4> bounce_map = ResourceDescriptorHeap[GBuffer.TracedBounce];
        ambient = bounce_map.Load(texel).rgb;
    }
    float open = 1.0; // how much of the sky the scene around lets in
    if ((Lighting.Lights.w & LIGHTING_OCCLUDED) != 0)
    {
        Texture2D<float> occlusion_map = ResourceDescriptorHeap[GBuffer.Occlusion];
        open = occlusion_map.Load(texel);
        ambient *= OpenToLight(open, diffuse);
    }
    float3 reflection = ambient;
    const uint traces_both = LIGHTING_RAY_BOUNCE | LIGHTING_RAY_REFLECTIONS;
    if ((Lighting.Lights.w & LIGHTING_REFLECTS_SKY) != 0 &&
        (Lighting.Lights.w & traces_both) != traces_both)
    {
        reflection = SkyReflection(view, normal, roughness, n_dot_v, open);
    }
    if ((Lighting.Lights.w & LIGHTING_RAY_REFLECTIONS) != 0)
    {
        Texture2D<float4> reflection_map = ResourceDescriptorHeap[GBuffer.TracedReflections];
        const float untraced = (Lighting.Lights.w & LIGHTING_PATHS) != 0
                                   ? 0.0
                                   : smoothstep(RAY_FADES_FROM, RAY_ROUGHEST, roughness);
        reflection = lerp(reflection_map.Load(texel).rgb, reflection, untraced);
    }
    color += (ambient * diffuse + reflection * EnvironmentBRDF(specular, roughness, n_dot_v)) * occlusion;
    color += emissive_map.Load(texel).rgb;
    return float4(color, 1);
}
