// What an upscaler that denoises is told of each pixel besides its color:
// how much light of every way about it a surface sends on, how much of what
// it reflects, its normal and roughness, and how far away what it reflects
// is. The two albedos are what the lighting pass multiplies the traced light
// by, so that dividing by them leaves the light alone.
struct GuideIndices
{
    uint BaseColor; uint Normal; uint Surface; uint Depth;
    uint Reflections; // the traced ones
    uint Traced;      // 1 where there are any
    uint SeenThrough; // what the transparent pass says of the surfaces it drew
    uint Transparent; // 1 where it drew any
};
ConstantBuffer<GuideIndices> Guides : register(b0);
#include "Lighting.hlsli"
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
struct PixelOut
{
    float4 Diffuse : SV_Target0;
    float4 Specular : SV_Target1;
    float4 NormalRoughness : SV_Target2;
    float Distance : SV_Target3;
};
PixelOut MainPS(VertexOut input)
{
    const int3 texel = int3(input.Position.xy, 0);
    Texture2D<float4> base_map = ResourceDescriptorHeap[Guides.BaseColor];
    Texture2D<float2> normal_map = ResourceDescriptorHeap[Guides.Normal];
    Texture2D<float4> surface_map = ResourceDescriptorHeap[Guides.Surface];
    Texture2D<float> depth_map = ResourceDescriptorHeap[Guides.Depth];
    const float depth = depth_map.Load(texel);
    const float4 surface = surface_map.Load(texel);
    PixelOut output;
    // The sky, and what is its color alone: nothing of it is noise.
    output.Diffuse = float4(1, 1, 1, 1);
    output.Specular = float4(0, 0, 0, 1);
    output.NormalRoughness = float4(-Lighting.Forward.xyz, 1);
    output.Distance = 0.0;
    if (Guides.Transparent != 0)
    {
        Texture2D<float4> seen_through = ResourceDescriptorHeap[Guides.SeenThrough];
        const float4 nearest = seen_through.Load(texel);
        if (nearest.a >= 0.5)
        {
            // Its color is not one surface's, whose albedo could be taken out
            // of it: only its shape is told, not that of what is behind.
            output.NormalRoughness = float4(DecodeNormal(nearest.xy), max(nearest.z, 0.02));
            return output;
        }
    }
    if (depth <= 0.0 || surface.a < 0.5)
    {
        return output;
    }
    const float3 base = base_map.Load(texel).rgb;
    const float3 normal = DecodeNormal(normal_map.Load(texel));
    const float2 ndc = float2(input.Position.x * Lighting.Size.z * 2.0 - 1.0,
                              1.0 - input.Position.y * Lighting.Size.w * 2.0);
    const float4 place = mul(Lighting.ClipToWorld, float4(ndc, depth, 1));
    float3 view = -Lighting.Forward.xyz;
    if (Lighting.Eye.w != 0.0)
    {
        view = normalize(Lighting.Eye.xyz - place.xyz / place.w);
    }
    const float n_dot_v = saturate(abs(dot(normal, view)) + 1e-5);
    const float roughness = max(surface.g, 0.02);
    const float3 specular = lerp(float3(0.04, 0.04, 0.04), base, surface.r);
    output.Diffuse = float4(base * (1.0 - surface.r), 1);
    output.Specular = float4(EnvironmentBRDF(specular, roughness, n_dot_v), 1);
    output.NormalRoughness = float4(normal, roughness);
    if (Guides.Traced != 0)
    {
        Texture2D<float4> reflections = ResourceDescriptorHeap[Guides.Reflections];
        output.Distance = reflections.Load(texel).a;
    }
    return output;
}
