// What the shaders that draw a mesh's material share: its constants, its
// vertices, and what its textures say of a pixel.
//
// The tangent frame of each pixel comes from the screen-space derivatives
// of its position and texture coordinates (Schueler, "Normal Mapping Without
// Precomputed Tangents", 2013), so a mesh needs no tangents: any caller's
// vertices work, mirrored coordinates included, for a few instructions a
// pixel. Its sign follows the screen's handedness, since D3D's y runs down
// where the paper's runs up. A normal map's +Y is up in the image, toward
// smaller v, as glTF's is.
//
// A normal goes to the world by the model matrix's cofactors, which keep it
// square to a surface that is scaled more one way than another. A mesh that
// is mirrored has its triangles turned over, so what the rasterizer calls
// their front is their back.
//
// Where a temporal pass draws the output from a smaller frame, textures are
// read at the levels the output wants. The shader adds that to the level
// itself, since not every backend's samplers can.
#ifndef TB_MATERIAL_HLSLI
#define TB_MATERIAL_HLSLI
#include "Instance.hlsli"
#include "UnpackNormal.hlsli"
struct MaterialConstants
{
    // From the world to the view, now and in the last frame.
    float4x4 Clip; float4x4 Previous; float4 Color; float4 Surface; float4 UV; uint4 Textures;
    float4 Emissive; float4 Extra; uint4 More; float4 Through; float4 Attenuation; float4 DetailUV;
    uint4 Instances; // the frame's uploads, and the batch's part of the view's list in them
};
#define FLAG_TWO_SIDED 1u
#define FLAG_MIRRORED 2u
#define FLAG_DETAILED 4u
#define FLAG_BLENDED 8u
#define FLAG_NO_DECALS 16u
ConstantBuffer<MaterialConstants> Draw : register(b1);
struct VertexIn
{
    float3 Position : POSITION; float3 Normal : NORMAL; float2 UV : TEXCOORD0;
    float3 Previous : PREVIOUS;
};
struct VertexOut
{
    float4 Position : SV_Position;
    float3 World : TEXCOORD1;
    float3 Normal : NORMAL;
    float2 UV : TEXCOORD0;
    float3 Now : TEXCOORD2;
    float3 Before : TEXCOORD3;
    float2 DetailUV : TEXCOORD4;
};
// What a material is at a pixel.
struct SurfaceAt
{
    float3 Base;
    float Alpha;
    float3 Normal; // in the world, bent by the normal map
    float Metallic;
    float Roughness;
    float Occlusion;
    float3 Emissive;
    bool Lit;
};
VertexOut MainVS(VertexIn input, uint instance : SV_InstanceID)
{
    ByteAddressBuffer uploads = ResourceDescriptorHeap[Draw.Instances.x];
    const InstanceAt at = ReadInstance(uploads, Draw.Instances.y, instance);
    VertexOut output;
    output.World = InstancePlace(at.Now0, at.Now1, at.Now2, input.Position);
    output.Position = mul(Draw.Clip, float4(output.World, 1));
    const float3 row0 = at.Now0.xyz;
    const float3 row1 = at.Now1.xyz;
    const float3 row2 = at.Now2.xyz;
    const float3 normal =
        float3(dot(cross(row1, row2), input.Normal), dot(cross(row2, row0), input.Normal),
               dot(cross(row0, row1), input.Normal));
    output.Normal = (Draw.More.z & FLAG_MIRRORED) != 0 ? -normal : normal;
    output.UV = input.UV * Draw.UV.xy + Draw.UV.zw;
    output.DetailUV = input.UV * Draw.DetailUV.xy + Draw.DetailUV.zw;
    const float4 now = output.Position;
    const float3 was = InstancePlace(at.Before0, at.Before1, at.Before2, input.Previous);
    const float4 before = mul(Draw.Previous, float4(was, 1));
    output.Now = float3(now.xy - Draw.Extra.yz * now.w, now.w);
    output.Before = float3(before.xy, before.w);
    return output;
}
// How far a pixel moved since the last frame, in the scene's texture
// coordinates, from where it is to where it was, without the jitter of
// either. One that was behind the camera is said to have been off the view.
float2 MotionOf(float3 now, float3 before)
{
    if (before.z <= 0.0)
    {
        return float2(2, 2);
    }
    const float2 moved = before.xy / before.z - now.xy / now.z;
    return clamp(moved * float2(0.5, -0.5), -2.0, 2.0);
}
float3 BendNormal(float3 normal, float3 position, float2 uv, float3 bent)
{
    const float3 dp1 = ddx(position);
    const float3 dp2 = ddy(position);
    const float2 duv1 = ddx(uv);
    const float2 duv2 = ddy(uv);
    const float3 dp2perp = cross(dp2, normal);
    const float3 dp1perp = cross(normal, dp1);
    const float3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
    const float3 bitangent = dp2perp * duv1.y + dp1perp * duv2.y;
    const float largest = max(dot(tangent, tangent), dot(bitangent, bitangent));
    const float handed = dot(cross(dp1, dp2), normal) < 0.0 ? -1.0 : 1.0;
    const float scale = rsqrt(max(largest, 1e-20)) * handed;
    const float3 bent_normal =
        tangent * (bent.x * scale) - bitangent * (bent.y * scale) + normal * bent.z;
    return normalize(bent_normal);
}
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
bool FacesAway(bool front)
{
    const bool mirrored = (Draw.More.z & FLAG_MIRRORED) != 0;
    return front == mirrored;
}
float4 BaseColor(VertexOut input)
{
    Texture2D<float4> base_map = ResourceDescriptorHeap[Draw.Textures.x];
    SamplerState filter = SamplerDescriptorHeap[Draw.Textures.w];
    return base_map.SampleBias(filter, input.UV, Draw.Extra.w) * Draw.Color;
}
SurfaceAt ReadSurface(VertexOut input, bool front, float4 base)
{
    Texture2D<float4> normal_map = ResourceDescriptorHeap[Draw.Textures.y];
    Texture2D<float4> surface_map = ResourceDescriptorHeap[Draw.Textures.z];
    Texture2D<float4> occlusion_map = ResourceDescriptorHeap[Draw.More.x];
    Texture2D<float4> emissive_map = ResourceDescriptorHeap[Draw.More.y];
    SamplerState filter = SamplerDescriptorHeap[Draw.Textures.w];
    float3 bent = UnpackNormal(normal_map.SampleBias(filter, input.UV, Draw.Extra.w).xy);
    bent.xy *= Draw.Surface.z;
    if ((Draw.More.z & FLAG_DETAILED) != 0)
    {
        // Two bent normals together, as Whiteout blending adds them.
        Texture2D<float4> detail_map = ResourceDescriptorHeap[Draw.More.w];
        const float3 detail =
            UnpackNormal(detail_map.SampleBias(filter, input.DetailUV, Draw.Extra.w).xy);
        bent = float3(bent.xy + detail.xy * Draw.Attenuation.w, bent.z * detail.z);
    }
    float3 facing = normalize(input.Normal);
    if ((Draw.More.z & FLAG_TWO_SIDED) != 0 && FacesAway(front))
    {
        facing = -facing;
    }
    const float4 surface = surface_map.SampleBias(filter, input.UV, Draw.Extra.w);
    SurfaceAt at;
    at.Base = saturate(base.rgb);
    at.Alpha = saturate(base.a);
    at.Normal = BendNormal(facing, input.World, input.UV, bent);
    at.Metallic = saturate(surface.b * Draw.Surface.y);
    at.Roughness = saturate(surface.g * Draw.Surface.x);
    at.Occlusion =
        saturate(1.0 + Draw.Extra.x * (occlusion_map.SampleBias(filter, input.UV, Draw.Extra.w).r - 1.0));
    at.Emissive = emissive_map.SampleBias(filter, input.UV, Draw.Extra.w).rgb * Draw.Emissive.rgb;
    at.Lit = Draw.Surface.w > 0.5;
    return at;
}
#endif
