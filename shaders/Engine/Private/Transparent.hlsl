// A material seen through, drawn over the lit scene after it, back to front:
// lit as the lighting pass lights a solid one, by every light, the sun's
// shadow map and the sky, then blended by its alpha. Depth is tested and not
// written.
//
// Its motion is written where it covers half of what is behind it or more,
// and what is behind keeps its own elsewhere: temporal passes follow one
// motion a pixel, and the greater part of the color should be the one
// followed. The second target blends by its own alpha, 0 or 1.
//
// Rays are traced from the solid surfaces of the G-buffer alone, so none of
// what they found is for this one.
#define LIGHTING_REGISTER b2
#define SKY_SAMPLER Draw.Textures.w
#include "Material.hlsli"
struct TransparentIndices { uint Shadows; };
ConstantBuffer<TransparentIndices> Inputs : register(b0);
#define SUN_SHADOW_MAP Inputs.Shadows
#include "SunShadow.hlsli"
struct Blended
{
    float4 Color : SV_Target0;
    float4 Motion : SV_Target1;
};
float3 LightSurface(SurfaceAt at, float3 world)
{
    float3 view = -Lighting.Forward.xyz;
    if (Lighting.Eye.w != 0.0)
    {
        view = normalize(Lighting.Eye.xyz - world);
    }
    const float n_dot_v = saturate(abs(dot(at.Normal, view)) + 1e-5);
    const float roughness = max(at.Roughness, 0.02);
    const float a = roughness * roughness;
    const float3 diffuse = at.Base * (1.0 - at.Metallic);
    const float3 specular = lerp(float3(0.04, 0.04, 0.04), at.Base, at.Metallic);
    ByteAddressBuffer lights = ResourceDescriptorHeap[Lighting.Lights.x];
    float3 color = float3(0, 0, 0);
    for (uint index = 0; index < Lighting.Lights.z; index++)
    {
        const LightAt light = ReadLight(lights, index, world);
        float visible = 1.0;
        if (light.Mapped && Lighting.Shadows.x != 0 && dot(at.Normal, light.ToLight) > 0.0)
        {
            visible = SunVisible(world, at.Normal, lights);
        }
        color += Shade(diffuse, specular, a * a, at.Normal, view, light.ToLight, n_dot_v) *
                 light.Radiance * visible;
    }
    const float3 ambient = SkyLight(at.Normal, 1.0);
    float3 reflection = ambient;
    if ((Lighting.Lights.w & LIGHTING_REFLECTS_SKY) != 0)
    {
        reflection = SkyLight(reflect(-view, at.Normal), roughness);
    }
    color += (ambient * diffuse + reflection * EnvironmentBRDF(specular, roughness, n_dot_v)) *
             at.Occlusion;
    return color + at.Emissive;
}
Blended MainPS(VertexOut input, bool front : SV_IsFrontFace)
{
    const float4 base = BaseColor(input);
    if (base.a < Draw.Emissive.w)
    {
        discard;
    }
    const SurfaceAt at = ReadSurface(input, front, base);
    Blended output;
    output.Color = float4(at.Base, at.Alpha);
    if (at.Lit)
    {
        output.Color.rgb = LightSurface(at, input.World);
    }
    output.Motion = float4(MotionOf(input.Now, input.Before), 0, at.Alpha >= 0.5 ? 1.0 : 0.0);
    return output;
}
