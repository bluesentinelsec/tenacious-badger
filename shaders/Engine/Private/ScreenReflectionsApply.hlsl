// Puts what the screen's reflections found into the lit scene, in place of the sky
// that the lighting pass had each surface reflect: this adds the difference.
struct ApplyIndices
{
    uint BaseColor; uint Normal; uint Surface; uint Depth;
    uint Occlusion; uint Reflections; uint2 Unused;
};
ConstantBuffer<ApplyIndices> Apply : register(b0);
#include "Lighting.hlsli"
#include "ScreenReflections.hlsli"
// The least roughness whose rays spread enough to be averaged.
static const float Spreads = 0.06;
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
float4 MainPS(VertexOut input) : SV_Target
{
    const int3 texel = int3(input.Position.xy, 0);
    const float4 none = float4(0, 0, 0, 0);
    Texture2D<float4> surface_map = ResourceDescriptorHeap[Apply.Surface];
    Texture2D<float> depth_map = ResourceDescriptorHeap[Apply.Depth];
    const float4 surface = surface_map.Load(texel);
    const float depth = depth_map.Load(texel);
    if (depth <= 0.0 || surface.a < 0.5 || surface.g >= SCREEN_ROUGHEST)
    {
        return none;
    }
    Texture2D<float4> found_map = ResourceDescriptorHeap[Apply.Reflections];
    Texture2D<float2> normal_map = ResourceDescriptorHeap[Apply.Normal];
    const float2 encoded = normal_map.Load(texel);
    float4 found = found_map.Load(texel);
    if (surface.g > Spreads)
    {
        // The 4 by 4 pixels the noise repeats over, those of a like surface. A bright
        // one counts for less, so that it does not outweigh the rest.
        const int2 last = int2(Lighting.Size.xy) - 1;
        float4 sum = float4(0, 0, 0, 0);
        float total = 0.0;
        for (int y = -2; y < 2; y++)
        {
            for (int x = -2; x < 2; x++)
            {
                const int3 at = int3(clamp(texel.xy + int2(x, y), int2(0, 0), last), 0);
                const float2 turned = normal_map.Load(at) - encoded;
                const float apart = abs(depth_map.Load(at) - depth) / depth;
                const float like = saturate(1.0 - dot(turned, turned) * 50.0) *
                                       saturate(1.0 - apart * 10.0) + 1e-4;
                const float4 one = found_map.Load(at);
                const float weight =
                    like / (1.0 + max(one.r, max(one.g, one.b)));
                sum += one * weight;
                total += weight;
            }
        }
        found = sum / total;
    }
    if (found.a <= 0.0)
    {
        return none;
    }
    const float3 normal = DecodeNormal(encoded);
    const float2 ndc = float2(input.Position.x * Lighting.Size.z * 2.0 - 1.0,
                              1.0 - input.Position.y * Lighting.Size.w * 2.0);
    float3 view = -Lighting.Forward.xyz;
    if (Lighting.Eye.w != 0.0)
    {
        const float4 place = mul(Lighting.ClipToWorld, float4(ndc, depth, 1));
        view = normalize(Lighting.Eye.xyz - place.xyz / place.w);
    }
    float open = 1.0;
    if ((Lighting.Lights.w & LIGHTING_OCCLUDED) != 0)
    {
        Texture2D<float> occlusion_map = ResourceDescriptorHeap[Apply.Occlusion];
        open = occlusion_map.Load(texel);
    }
    Texture2D<float4> base_map = ResourceDescriptorHeap[Apply.BaseColor];
    const float n_dot_v = saturate(abs(dot(normal, view)) + 1e-5);
    const float roughness = max(surface.g, 0.02);
    const float3 specular = lerp(float3(0.04, 0.04, 0.04), base_map.Load(texel).rgb, surface.r);
    const float3 sky = SkyReflection(view, normal, roughness, n_dot_v, open);
    const float3 given = EnvironmentBRDF(specular, roughness, n_dot_v) * surface.b;
    return float4((found.rgb - sky * found.a) * given, 0);
}
