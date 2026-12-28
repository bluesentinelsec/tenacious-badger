// What the two passes of ambient occlusion share: their constants, and where a
// pixel is and which way its surface faces, from the camera.
#ifndef TB_OCCLUSION_COMMON_HLSLI
#define TB_OCCLUSION_COMMON_HLSLI
struct OcclusionConstants
{
    uint Depth; uint Normal; uint Traced; uint Turn;
    // From the frame's coordinates, -1 to 1, to meters a meter away: the scale
    // of each, then what is added before it.
    float4 Unproject;
    // The camera's axes in the world. Beside them, a pixel's share of the width
    // and of the height, and the pixels a meter spans a meter away.
    float4 Right; float4 Up; float4 Back;
    // From depth to meters away: X / (depth + Y) in perspective, where Z is 1,
    // and X * depth + Y without. W is the radius, in meters.
    float4 Distance;
    uint Slices; uint Steps; uint2 Unused;
};
ConstantBuffer<OcclusionConstants> Occlusion : register(b0);
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
float DistanceOf(float depth)
{
    return Occlusion.Distance.z != 0.0
               ? Occlusion.Distance.x / (depth + Occlusion.Distance.y)
               : Occlusion.Distance.x * depth + Occlusion.Distance.y;
}
// Where a pixel is from the camera, in meters: right, up and back.
float3 PlaceOf(float2 pixel, float away)
{
    const float2 share = pixel * float2(Occlusion.Right.w, Occlusion.Up.w);
    const float2 ndc = float2(share.x * 2.0 - 1.0, 1.0 - share.y * 2.0);
    const float spread = Occlusion.Distance.z != 0.0 ? away : 1.0;
    return float3((ndc + Occlusion.Unproject.zw) * Occlusion.Unproject.xy * spread, -away);
}
float3 NormalOf(float2 encoded)
{
    float3 normal = float3(encoded.x, encoded.y, 1.0 - abs(encoded.x) - abs(encoded.y));
    const float fold = saturate(-normal.z);
    normal.x += normal.x >= 0.0 ? -fold : fold;
    normal.y += normal.y >= 0.0 ? -fold : fold;
    normal = normalize(normal);
    return float3(dot(normal, Occlusion.Right.xyz), dot(normal, Occlusion.Up.xyz),
                  dot(normal, Occlusion.Back.xyz));
}
#endif
