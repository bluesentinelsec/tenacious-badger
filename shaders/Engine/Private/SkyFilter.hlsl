// Filters a sky's cube map into the levels of a small one, a face of a level a draw,
// that surfaces are lit by. Each of the first levels holds what a surface of a
// roughness reflects each way, and the last the light that arrives at a surface
// facing each way, over pi. Lighting.hlsli's SkyLight and SkyAmbient read them.
//
// Each texel is the average of many ways into the sky, more of them where they count
// for more: by GGX's distribution, for a surface looked at straight on, as Unreal
// has it (Karis, "Real Shading in Unreal Engine 4", 2013), or by the cosine. Each is
// read from the sky's level whose texels are as wide as the part of the sky it
// stands for, so that small lights are not missed.
#define PI 3.14159265
struct FilterConstants
{
    uint Cube; uint Sampler; uint Face;
    float Roughness;   // or 0 for the light that arrives
    float SourceSide;  // texels a side of the sky's faces
    float SourceMips;
    uint Ways;         // how many ways each texel looks
    float Unused;
};
ConstantBuffer<FilterConstants> Filter : register(b0);
struct VertexOut { float4 Position : SV_Position; float2 View : TEXCOORD0; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.View = corner * 2.0 - 1.0;
    output.Position = float4(output.View.x, -output.View.y, 0, 1);
    return output;
}
// The way from the middle of the cube to a place of a face, as Direct3D lays it.
float3 WayOf(uint face, float2 at)
{
    if (face == 0) { return float3(1, -at.y, -at.x); }
    if (face == 1) { return float3(-1, -at.y, at.x); }
    if (face == 2) { return float3(at.x, 1, at.y); }
    if (face == 3) { return float3(at.x, -1, -at.y); }
    if (face == 4) { return float3(at.x, -at.y, 1); }
    return float3(-at.x, -at.y, -1);
}
float4 MainPS(VertexOut input) : SV_Target
{
    TextureCube<float4> cube = ResourceDescriptorHeap[Filter.Cube];
    SamplerState filter = SamplerDescriptorHeap[Filter.Sampler];
    const float3 normal = normalize(WayOf(Filter.Face, input.View));
    const float3 side = abs(normal.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0);
    const float3 across = normalize(cross(side, normal));
    const float3 along = cross(normal, across);
    const float a = Filter.Roughness * Filter.Roughness;
    const float a2 = a * a;
    // The part of the whole sphere that a texel of the sky's first level is.
    const float texel = 4.0 * PI / (6.0 * Filter.SourceSide * Filter.SourceSide);
    float3 sum = float3(0, 0, 0);
    float total = 0.0;
    for (uint index = 0; index < Filter.Ways; index++)
    {
        const float u = ((float)index + 0.5) / (float)Filter.Ways;
        const float turn = 2.0 * PI * 0.61803399 * (float)index;
        const float2 around = float2(cos(turn), sin(turn));
        float3 way;
        float weight;
        float density;
        if (Filter.Roughness > 0.0)
        {
            const float cos2 = (1.0 - u) / (1.0 + (a2 - 1.0) * u);
            const float cos_h = sqrt(cos2);
            const float sin_h = sqrt(saturate(1.0 - cos2));
            const float3 facet =
                (across * around.x + along * around.y) * sin_h + normal * cos_h;
            way = 2.0 * cos_h * facet - normal;
            weight = saturate(dot(normal, way));
            const float d = cos2 * (a2 - 1.0) + 1.0;
            density = a2 / (PI * d * d) * 0.25;
        }
        else
        {
            const float cos_w = sqrt(1.0 - u);
            way = (across * around.x + along * around.y) * sqrt(u) + normal * cos_w;
            weight = 1.0;
            density = cos_w / PI;
        }
        if (weight > 0.0)
        {
            const float part = 1.0 / ((float)Filter.Ways * max(density, 1e-6));
            const float level = clamp(0.5 * log2(part / texel) + 1.0, 0.0, Filter.SourceMips - 1.0);
            sum += cube.SampleLevel(filter, way, level).rgb * weight;
            total += weight;
        }
    }
    return float4(sum / max(total, 1e-6), 1);
}
