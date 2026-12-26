// Unreal's default lit shading model: a Lambert diffuse, and a specular of
// GGX's distribution, Smith's joint visibility (approximated), and
// Schlick's Fresnel, with Unreal's remapping of roughness (a = roughness
// squared). Each pixel's place in the world comes back from its depth
// through the inverse of the frame's clip transform. Ambient light comes
// from the sky: a cube map's lower levels, or the colors of a procedural
// sky (or of the ambient light without one), blended toward the average of
// the half they face as a surface roughens; reflections are scaled by
// Karis's analytical fit of the environment BRDF; without reflections, the
// specular takes the ambient light the surface faces, so that metals do not
// go black. Point and spot lights
// fall off by the inverse square of their distance, windowed to nothing at
// their range; a spot's cone fades between its angles, squared, as
// Unreal's do. The sun's light is shadowed by the first cascade of its map
// that holds the pixel, filtered over three texels each way, and fades to
// lit at the end of the last. What a surface gives of its own light is added at the end.
//
// Where rays are traced, their passes' textures stand in: the shadows of the
// lights that have a channel for the map's, reflections for the sky's up to
// a roughness, or at any where paths are followed, and the light that
// bounces for the ambient light.
struct GBufferIndices
{
    uint BaseColor; uint Normal; uint Surface; uint Depth; uint Emissive; uint Shadows;
    uint TracedShadows; uint TracedReflections; uint TracedBounce;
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
// How much of the sun reaches a point: each of the 3x3 texels around it
// compared and weighed by how much of it a square of three texels covers,
// which is a tent's filter with no steps between texels.
float SunVisible(float3 world, float3 normal, ByteAddressBuffer uploads)
{
    Texture2D<float> map = ResourceDescriptorHeap[GBuffer.Shadows];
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
#endif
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
    for (uint index = 0; index < Lighting.Lights.z; index++)
    {
        const LightAt light = ReadLight(lights, index, world);
        float visible = 1.0;
        if (light.Channel != 0 && (Lighting.Lights.w & LIGHTING_RAY_SHADOWS) != 0)
        {
            visible = traced[light.Channel - 1];
        }
        else if (light.Mapped && Lighting.Shadows.x != 0 && dot(normal, light.ToLight) > 0.0)
        {
            visible = SunVisible(world, normal, lights);
        }
        color += Shade(diffuse, specular, a2, normal, view, light.ToLight, n_dot_v) *
                 light.Radiance * visible;
    }
    Texture2D<float4> emissive_map = ResourceDescriptorHeap[GBuffer.Emissive];
    const float occlusion = surface.b;
    float3 ambient = SkyLight(normal, 1.0);
    if ((Lighting.Lights.w & LIGHTING_RAY_BOUNCE) != 0)
    {
        Texture2D<float4> bounce_map = ResourceDescriptorHeap[GBuffer.TracedBounce];
        ambient = bounce_map.Load(texel).rgb;
    }
    float3 reflection = ambient;
    const uint traces_both = LIGHTING_RAY_BOUNCE | LIGHTING_RAY_REFLECTIONS;
    if ((Lighting.Lights.w & LIGHTING_REFLECTS_SKY) != 0 &&
        (Lighting.Lights.w & traces_both) != traces_both)
    {
        reflection = SkyLight(reflect(-view, normal), roughness);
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
