// A mesh's surface into the G-buffer, which the lighting pass lights: its
// base color; its normal, octahedrally encoded (Cigolle et al., "A Survey of
// Efficient Representations for Independent Unit Vectors", 2014); its
// metallic, roughness, ambient occlusion, and whether it is lit; the light it
// gives; and its motion.
//
// Two pixel shaders write the same surface. MainPS keeps every pixel, so
// that depth is tested before it runs. MainMaskedPS cuts out what is below
// the alpha cutoff, and the backs of a surface that has one side.
#include "Material.hlsli"
struct GBuffer
{
    float4 BaseColor : SV_Target0;
    float2 Normal : SV_Target1;
    float4 Surface : SV_Target2;
    float4 Emissive : SV_Target3;
    float2 Motion : SV_Target4;
};
float2 EncodeNormal(float3 normal)
{
    const float2 folded = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
    if (normal.z >= 0.0)
    {
        return folded;
    }
    const float2 sign_of = float2(folded.x >= 0.0 ? 1.0 : -1.0, folded.y >= 0.0 ? 1.0 : -1.0);
    return (1.0 - abs(folded.yx)) * sign_of;
}
GBuffer WriteSurface(VertexOut input, bool front, float4 base)
{
    const SurfaceAt at = ReadSurface(input, front, base);
    GBuffer output;
    output.BaseColor = float4(at.Base, 1);
    output.Normal = EncodeNormal(at.Normal);
    output.Surface = float4(at.Metallic, at.Roughness, at.Occlusion, Draw.Surface.w);
    output.Emissive = float4(at.Emissive, 1);
    output.Motion = MotionOf(input.Now, input.Before);
    return output;
}
GBuffer MainPS(VertexOut input, bool front : SV_IsFrontFace)
{
    return WriteSurface(input, front, BaseColor(input));
}
GBuffer MainMaskedPS(VertexOut input, bool front : SV_IsFrontFace)
{
    const float4 base = BaseColor(input);
    if (base.a < Draw.Emissive.w || ((Draw.More.z & FLAG_TWO_SIDED) == 0 && FacesAway(front)))
    {
        discard;
    }
    return WriteSurface(input, front, base);
}
