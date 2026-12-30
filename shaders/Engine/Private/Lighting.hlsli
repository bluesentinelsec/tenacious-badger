// What the passes that light a surface share: the lighting's constants and
// lights, Unreal's default lit shading model, and the sky's light.
#ifndef TB_LIGHTING_HLSLI
#define TB_LIGHTING_HLSLI
#define PI 3.14159265
// The flags of Lights.w.
#define LIGHTING_REFLECTS_SKY 1u
#define LIGHTING_RAY_SHADOWS 2u
#define LIGHTING_RAY_REFLECTIONS 4u
#define LIGHTING_RAY_BOUNCE 8u
#define LIGHTING_RAY_LIGHTS 16u
#define LIGHTING_PATHS 32u
#define LIGHTING_OCCLUDED 64u
// The lights that have a channel of the traced shadows each; those whose Channel
// is above it share the signal of LightsCS.
#define SHADOW_CHANNELS 4u
// Reflections are traced up to a roughness, and fade to the ambient light's
// before it; paths are followed from any.
#define RAY_FADES_FROM 0.5
#define RAY_ROUGHEST 0.65
// Bytes of a light in the frame's uploads.
#define LIGHT_BYTES 64
// The grid that says which lights may reach a pixel, as light_grid.h has it.
#define LIGHT_COLUMNS 32
#define LIGHT_ROWS 18
#define LIGHT_SLICES 32
struct LightingConstants
{
    float4x4 ClipToWorld; float4 Eye; float4 Forward; float4 Clear;
    float4 Zenith; float4 Horizon; float4 Ground; float4 Size; uint4 Lights; uint4 Sky;
    // The sun's cascades (SunShadow.hlsli); w: the texture of LightShadow.hlsli.
    uint4 Shadows;
    // The offset of the lights' masks, a mask's words, the offset of the tiles of
    // LightShadow.hlsli, and one more than that of the fog of Fog.hlsli, or 0 for none;
    // and how a depth is a slice: light_grid.h's tb_light_slicing.
    uint4 Grid; float4 Slices;
};
// A shader whose first constant buffer is another says where this one is.
#ifndef LIGHTING_REGISTER
#define LIGHTING_REGISTER b1
#endif
// The sky is read through the materials' sampler. A shader that reads materials
// too names it as it does for them, since GLSL 4.10 has one sampler a stage.
#ifndef SKY_SAMPLER
#define SKY_SAMPLER Lighting.Sky.z
#endif
ConstantBuffer<LightingConstants> Lighting : register(LIGHTING_REGISTER);
float3 DecodeNormal(float2 encoded)
{
    float3 normal = float3(encoded.x, encoded.y, 1.0 - abs(encoded.x) - abs(encoded.y));
    const float fold = saturate(-normal.z);
    normal.x += normal.x >= 0.0 ? -fold : fold;
    normal.y += normal.y >= 0.0 ? -fold : fold;
    return normalize(normal);
}
float Pow5(float x)
{
    const float x2 = x * x;
    return x2 * x2 * x;
}
float DistributionGGX(float a2, float n_dot_h)
{
    const float d = (n_dot_h * a2 - n_dot_h) * n_dot_h + 1.0;
    return a2 / (PI * d * d);
}
float VisibilitySmithJoint(float a2, float n_dot_v, float n_dot_l)
{
    const float a = sqrt(a2);
    const float smith_v = n_dot_l * (n_dot_v * (1.0 - a) + a);
    const float smith_l = n_dot_v * (n_dot_l * (1.0 - a) + a);
    return 0.5 / (smith_v + smith_l);
}
float3 FresnelSchlick(float3 specular, float v_dot_h)
{
    const float fc = Pow5(1.0 - v_dot_h);
    return saturate(50.0 * specular.g) * fc + (1.0 - fc) * specular;
}
float3 EnvironmentBRDF(float3 specular, float roughness, float n_dot_v)
{
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    const float4 r = roughness * c0 + c1;
    const float a004 = min(r.x * r.x, exp2(-9.28 * n_dot_v)) * r.x + r.y;
    const float2 ab = float2(-1.04, 1.04) * a004 + r.zw;
    return specular * ab.x + saturate(50.0 * specular.g) * ab.y;
}
// The levels of the sky's filtered cube map (SkyFilter.hlsl): what surfaces of a
// roughness of SKY_FIRST reflect, then rougher by equal ratios to 1 at SKY_LAST, and
// the light that arrives at SKY_AMBIENT. src/render/sky_light.c makes them.
#define SKY_FIRST 0.25
#define SKY_LAST 3.0
#define SKY_AMBIENT 4.0
// What arrives from the sky about a direction, as a surface of a roughness that
// reflects that way gathers it.
float3 SkyLight(float3 direction, float roughness)
{
    if (Lighting.Sky.x != 0)
    {
        const float level = log2(max(roughness, SKY_FIRST) / SKY_FIRST) * (SKY_LAST * 0.5);
        TextureCube<float4> levels = ResourceDescriptorHeap[Lighting.Sky.w];
        SamplerState filter = SamplerDescriptorHeap[SKY_SAMPLER];
        const float3 filtered = levels.SampleLevel(filter, direction, level).rgb;
        const float sharp = 1.0 - saturate(roughness / SKY_FIRST);
        if (sharp <= 0.0)
        {
            return filtered;
        }
        TextureCube<float4> cube = ResourceDescriptorHeap[Lighting.Sky.y];
        return lerp(filtered, cube.SampleLevel(filter, direction, 0.0).rgb, sharp * (2.0 - sharp));
    }
    const float up = direction.y;
    float3 sharp = lerp(Lighting.Horizon.rgb, Lighting.Ground.rgb, saturate(-up * 12.0));
    if (up >= 0.0)
    {
        sharp = lerp(Lighting.Horizon.rgb, Lighting.Zenith.rgb, sqrt(up));
    }
    const float3 above = 0.5 * (Lighting.Horizon.rgb + Lighting.Zenith.rgb);
    const float3 soft = lerp(Lighting.Ground.rgb, above, saturate(0.5 + 0.5 * up));
    return lerp(sharp, soft, roughness);
}
// The light that arrives from the sky at a surface facing a direction, over pi.
float3 SkyAmbient(float3 normal)
{
    if (Lighting.Sky.x != 0)
    {
        TextureCube<float4> levels = ResourceDescriptorHeap[Lighting.Sky.w];
        SamplerState filter = SamplerDescriptorHeap[SKY_SAMPLER];
        return levels.SampleLevel(filter, normal, SKY_AMBIENT).rgb;
    }
    return SkyLight(normal, 1.0);
}
// What of the sky's light a surface reflects arrives where a part of the sky is open:
// it comes from fewer ways the smoother it
// is (Lagarde and de Rousiers, "Moving Frostbite to Physically Based Rendering",
// 2014).
float OpenToReflection(float open, float n_dot_v, float a)
{
    return saturate(pow(max(n_dot_v + open, 0.0), exp2(-16.0 * a - 1.0)) - 1.0 + open);
}
// The sky, or the ambient light, as a surface reflects it.
float3 SkyReflection(float3 view, float3 normal, float roughness, float n_dot_v, float open)
{
    return SkyLight(reflect(-view, normal), roughness) *
           OpenToReflection(open, n_dot_v, roughness * roughness);
}
float3 Shade(float3 diffuse, float3 specular, float a2, float3 normal, float3 view,
             float3 to_light, float n_dot_v)
{
    const float n_dot_l = saturate(dot(normal, to_light));
    if (n_dot_l <= 0.0)
    {
        return float3(0, 0, 0);
    }
    const float3 halfway = normalize(view + to_light);
    const float n_dot_h = saturate(dot(normal, halfway));
    const float v_dot_h = saturate(dot(view, halfway));
    const float3 lobe = DistributionGGX(a2, n_dot_h) *
                        VisibilitySmithJoint(a2, n_dot_v, n_dot_l) *
                        FresnelSchlick(specular, v_dot_h);
    return (diffuse / PI + lobe) * n_dot_l;
}
// A light as it reaches a point: the way to it, what it gives there facing
// it, how far away it is, how large it is, and its marks.
struct LightAt
{
    float3 ToLight;
    float3 Radiance;
    float Distance;
    float Size;
    bool Mapped;  // the light of the sun's shadow map
    bool Tiled;   // it has a shadow map of its own, which is Map (LightShadow.hlsli)
    uint Map;
    uint Channel; // one more than its channel of the traced shadows, or 0 if it casts none
};
LightAt ReadLight(ByteAddressBuffer lights, uint index, float3 world)
{
    const uint at = Lighting.Lights.y + index * LIGHT_BYTES;
    const float4 position = lights.Load<float4>(at);
    const float4 direction = lights.Load<float4>(at + 16);
    const float4 radiance = lights.Load<float4>(at + 32);
    const float4 cone = lights.Load<float4>(at + 48);
    LightAt light;
    light.ToLight = -direction.xyz;
    light.Distance = 1e6;
    light.Size = radiance.w;
    light.Mapped = cone.z > 0.5 && cone.z < 1.5;
    light.Tiled = cone.z > 1.5;
    light.Map = (uint)max(cone.z - 2.0, 0.0);
    light.Channel = (uint)cone.w;
    float attenuation = 1.0;
    if (direction.w > 0.5)
    {
        const float3 offset = position.xyz - world;
        const float distance2 = max(dot(offset, offset), 1e-4);
        const float reach = distance2 * position.w;
        const float window = saturate(1.0 - reach * reach);
        light.ToLight = offset * rsqrt(distance2);
        light.Distance = sqrt(distance2);
        attenuation = window * window / distance2;
        if (direction.w > 1.5)
        {
            const float spot = saturate((dot(-light.ToLight, direction.xyz) - cone.x) * cone.y);
            attenuation *= spot * spot;
        }
    }
    light.Radiance = radiance.rgb * attenuation;
    return light;
}
// Where the masks of a pixel's column, row and slice are. Each word of the three,
// taken together, has a bit for each light of 32 that may reach it:
//   for (uint word = 0; word < Lighting.Grid.y; word++)
//       for (uint left = LightsHere(...); left != 0; left &= left - 1)
//           word * 32 + firstbitlow(left) is a light's index
uint3 LightMasksAt(float2 pixel, float3 world)
{
    const float depth = dot(world - Lighting.Eye.xyz, Lighting.Forward.xyz);
    const float slice = log2(max(depth + Lighting.Slices.x, Lighting.Slices.y)) *
                            Lighting.Slices.z + Lighting.Slices.w;
    const float3 cells = float3(LIGHT_COLUMNS, LIGHT_ROWS, LIGHT_SLICES);
    const float3 cell = clamp(float3(pixel * Lighting.Size.zw * cells.xy, slice),
                              float3(0, 0, 0), cells - 1.0);
    const uint3 masks = (uint3)cell + uint3(0, LIGHT_COLUMNS, LIGHT_COLUMNS + LIGHT_ROWS);
    return Lighting.Grid.x + masks * (Lighting.Grid.y * 4);
}
uint LightsHere(ByteAddressBuffer lights, uint3 masks, uint word)
{
    const uint3 at = masks + word * 4;
    return lights.Load(at.x) & lights.Load(at.y) & lights.Load(at.z);
}
#endif
