// A decal: a box over the G-buffer, before it is lit. Each pixel finds the place of the
// surface it shows by its depth, and what of the decal's material falls there.
//
// The far faces of the box are drawn, tested against nothing, so that it is drawn once
// a pixel with the camera in it or not.
//
// The material is sampled by how far apart on the surface a pixel and its neighbors are,
// found where their rays meet the surface's plane. The change of the coordinates between
// the pixels themselves would be wrong where one shows another surface, and draw a line
// around whatever stands before the decal.
struct DecalIndices
{
    uint At; // the decal's numbers in the frame's uploads
    // Bindless indices, read as they are, since GLSL 4.10 takes no others.
    uint BaseColor; uint Normal; uint MetallicRoughness; uint Emissive; uint Sampler;
    uint Depth; uint Guide;
};
ConstantBuffer<DecalIndices> Indices : register(b0);
#define SKY_SAMPLER Indices.Sampler
#include "UnpackNormal.hlsli"
#include "Lighting.hlsli"
struct DecalData
{
    float4 ToBox[3];   // rows: from the world to the box
    float4 Color;
    float4 Surface;    // roughness, metallic, how strongly normals bend, and 1 for a mirrored box
    float4 UV;
    float4 Emissive;   // and the alpha below which there is nothing
    float4 Shown;      // the opacity, the cosines at which it is whole and gone, and the mip bias
};
DecalData ReadDecal(ByteAddressBuffer uploads)
{
    DecalData decal;
    decal.ToBox[0] = uploads.Load<float4>(Indices.At + 64);
    decal.ToBox[1] = uploads.Load<float4>(Indices.At + 80);
    decal.ToBox[2] = uploads.Load<float4>(Indices.At + 96);
    decal.Color = uploads.Load<float4>(Indices.At + 112);
    decal.Surface = uploads.Load<float4>(Indices.At + 128);
    decal.UV = uploads.Load<float4>(Indices.At + 144);
    decal.Emissive = uploads.Load<float4>(Indices.At + 160);
    decal.Shown = uploads.Load<float4>(Indices.At + 176);
    return decal;
}
struct VertexOut { float4 Position : SV_Position; };
// The corners of a box's twelve triangles, counterclockwise as seen from outside: x, y and z
// are a bit each, and a number holds the three corners of a triangle, the first lowest.
uint CornerOf(uint vertex)
{
    const uint triangle_of = vertex / 3;
    const uint3 first = uint3(0x1D9, 0x179, 0x1A0);  // +X, +X, -X
    const uint3 second = uint3(0x0B0, 0x1F2, 0x0FA); // -X, +Y, +Y
    const uint3 third = uint3(0x148, 0x128, 0x1EC);  // -Y, -Y, +Z
    const uint3 fourth = uint3(0x1BC, 0x0D0, 0x058); // +Z, -Z, -Z
    const uint3 four = triangle_of < 6 ? (triangle_of < 3 ? first : second)
                                       : (triangle_of < 9 ? third : fourth);
    const uint left = triangle_of % 3;
    const uint corners = left == 0 ? four.x : (left == 1 ? four.y : four.z);
    return (corners >> (vertex % 3 * 3)) & 7;
}
VertexOut MainVS(uint vertex : SV_VertexID)
{
    ByteAddressBuffer uploads = ResourceDescriptorHeap[Lighting.Lights.x];
    const bool mirrored = uploads.Load<float4>(Indices.At + 128).w > 0.5;
    const uint corner = CornerOf(mirrored ? 35 - vertex : vertex);
    const float4 place = float4((float)(corner & 1) - 0.5, (float)((corner >> 1) & 1) - 0.5,
                                (float)((corner >> 2) & 1) - 0.5, 1);
    VertexOut output;
    output.Position = float4(dot(uploads.Load<float4>(Indices.At), place),
                             dot(uploads.Load<float4>(Indices.At + 16), place),
                             dot(uploads.Load<float4>(Indices.At + 32), place),
                             dot(uploads.Load<float4>(Indices.At + 48), place));
    return output;
}
float3 WorldOf(float2 pixel, float depth)
{
    const float2 ndc = float2(pixel.x * Lighting.Size.z * 2.0 - 1.0,
                              1.0 - pixel.y * Lighting.Size.w * 2.0);
    const float4 place = mul(Lighting.ClipToWorld, float4(ndc, depth, 1));
    return place.xyz / place.w;
}
// How far it is on a surface's plane from a pixel's place to where a neighbor's ray meets it.
float3 StepOnPlane(float3 world, float3 normal, float2 neighbor, float depth)
{
    const float3 at = WorldOf(neighbor, depth);
    const float3 ray = Lighting.Eye.w != 0.0 ? at - Lighting.Eye.xyz : Lighting.Forward.xyz;
    const float toward = dot(normal, ray);
    // A surface seen edge on goes on for ever; it is kept to a slope of twenty to one.
    const float least = 0.05 * length(ray);
    const float met = dot(normal, world - at) / (toward < 0.0 ? min(toward, -least) : max(toward, least));
    return at + ray * met - world;
}
// A normal's code beside another's. The code folds the half of the sphere below into the
// corners of a square, where neighbors are far apart and no blend of them is between them;
// but decoding goes on past the square's edge, so a normal there is written from the corner
// that the surface's own is in.
float2 EncodeBeside(float3 normal, float2 beside)
{
    const float3 folded = normal / (abs(normal.x) + abs(normal.y) + abs(normal.z));
    if (normal.z >= 0.0)
    {
        return folded.xy;
    }
    const float2 corner = float2(beside.x >= 0.0 ? 1.0 : -1.0, beside.y >= 0.0 ? 1.0 : -1.0);
    return corner * (1.0 - corner.yx * folded.yx);
}
struct GBuffer
{
    float4 BaseColor : SV_Target0;
    float4 Normal : SV_Target1;
    float4 Surface : SV_Target2;
    float4 Emissive : SV_Target3;
};
GBuffer MainPS(VertexOut input)
{
    ByteAddressBuffer uploads = ResourceDescriptorHeap[Lighting.Lights.x];
    Texture2D<float> depths = ResourceDescriptorHeap[Indices.Depth];
    Texture2D<float4> guides = ResourceDescriptorHeap[Indices.Guide];
    const DecalData decal = ReadDecal(uploads);
    const int3 texel = int3(input.Position.xy, 0);
    const float depth = depths.Load(texel);
    const float4 guide = guides.Load(texel);
    const float3 world = WorldOf(input.Position.xy, depth);
    const float3 place = float3(dot(decal.ToBox[0], float4(world, 1)),
                                dot(decal.ToBox[1], float4(world, 1)),
                                dot(decal.ToBox[2], float4(world, 1)));
    if (depth <= 0.0 || guide.z < 0.5 || any(abs(place) > 0.5))
    {
        discard;
    }
    const float3 normal = DecodeNormal(guide.xy);
    const float facing = dot(normal, normalize(decal.ToBox[2].xyz));
    const float shown = decal.Shown.x *
                        saturate((facing - decal.Shown.z) / max(decal.Shown.y - decal.Shown.z, 1e-4));
    const float bias = exp2(decal.Shown.w);
    const float3 across = StepOnPlane(world, normal, input.Position.xy + float2(1, 0), depth);
    const float3 down = StepOnPlane(world, normal, input.Position.xy + float2(0, 1), depth);
    const float2 uv = float2(place.x + 0.5, 0.5 - place.y) * decal.UV.xy + decal.UV.zw;
    const float2 du = float2(dot(decal.ToBox[0].xyz, across), -dot(decal.ToBox[1].xyz, across)) *
                      decal.UV.xy * bias;
    const float2 dv = float2(dot(decal.ToBox[0].xyz, down), -dot(decal.ToBox[1].xyz, down)) *
                      decal.UV.xy * bias;
    SamplerState filter = SamplerDescriptorHeap[Indices.Sampler];
    Texture2D<float4> base_map = ResourceDescriptorHeap[Indices.BaseColor];
    Texture2D<float4> normal_map = ResourceDescriptorHeap[Indices.Normal];
    Texture2D<float4> surface_map = ResourceDescriptorHeap[Indices.MetallicRoughness];
    Texture2D<float4> emissive_map = ResourceDescriptorHeap[Indices.Emissive];
    const float4 base = base_map.SampleGrad(filter, uv, du, dv) * decal.Color;
    if (base.a < decal.Emissive.w || shown <= 0.0)
    {
        discard;
    }
    const float alpha = saturate(base.a) * shown;
    const float4 surface = surface_map.SampleGrad(filter, uv, du, dv);
    float3 bent = UnpackNormal(normal_map.SampleGrad(filter, uv, du, dv).xy);
    bent.xy *= decal.Surface.z;
    // The box's own across and up, laid on the surface.
    const float3 box_x = decal.ToBox[0].xyz;
    const float3 tangent = normalize(box_x - normal * dot(normal, box_x) + float3(0, 0, 1e-6));
    const float3 other = cross(normal, tangent);
    const float3 bitangent = dot(other, decal.ToBox[1].xyz) < 0.0 ? -other : other;
    const float3 turned = normalize(tangent * bent.x + bitangent * bent.y + normal * bent.z);
    GBuffer output;
    output.BaseColor = float4(saturate(base.rgb), alpha);
    output.Normal = float4(EncodeBeside(turned, guide.xy), 0, alpha);
    output.Surface = float4(saturate(surface.b * decal.Surface.y),
                            saturate(surface.g * decal.Surface.x), 0, alpha);
    output.Emissive = float4(emissive_map.SampleGrad(filter, uv, du, dv).rgb *
                                 decal.Emissive.rgb * alpha, alpha);
    return output;
}
