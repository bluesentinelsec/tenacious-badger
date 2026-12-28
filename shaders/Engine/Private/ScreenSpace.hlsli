// What the passes that look around the screen share, ambient occlusion's and
// reflections': their constants, and where a pixel is and which way its surface
// faces, from the camera. src/render/screen_space.h lays the constants out.
#ifndef TB_SCREEN_SPACE_HLSLI
#define TB_SCREEN_SPACE_HLSLI
struct ScreenConstants
{
    // What a pass reads besides, where it does; and how many times the noise has turned.
    uint Depth; uint Normal; uint Input; uint Turn;
    // From the frame's coordinates, -1 to 1, to meters a meter away: the scale
    // of each, then what is added before it.
    float4 Unproject;
    // The camera's axes in the world. Beside them, a pixel's share of the width
    // and of the height, and the pixels a meter spans a meter away.
    float4 Right; float4 Up; float4 Back;
    // From depth to meters away: X / (depth + Y) in perspective, where Z is 1,
    // and X * depth + Y without. W is how far a pass looks, in meters.
    float4 Distance;
    uint Slices; uint Steps; uint Surface; uint Unused;
};
ConstantBuffer<ScreenConstants> Screen : register(b0);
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
    return Screen.Distance.z != 0.0
               ? Screen.Distance.x / (depth + Screen.Distance.y)
               : Screen.Distance.x * depth + Screen.Distance.y;
}
// Where a pixel is from the camera, in meters: right, up and back.
float3 PlaceOf(float2 pixel, float away)
{
    const float2 share = pixel * float2(Screen.Right.w, Screen.Up.w);
    const float2 ndc = float2(share.x * 2.0 - 1.0, 1.0 - share.y * 2.0);
    const float spread = Screen.Distance.z != 0.0 ? away : 1.0;
    return float3((ndc + Screen.Unproject.zw) * Screen.Unproject.xy * spread, -away);
}
// The other way: where a place shows, by the frame's coordinates, and its depth.
float3 NdcOf(float3 place)
{
    const bool perspective = Screen.Distance.z != 0.0;
    const float away = -place.z;
    const float2 spread = Screen.Unproject.xy * (perspective ? away : 1.0);
    const float depth = perspective ? Screen.Distance.x / away - Screen.Distance.y
                                    : (away - Screen.Distance.y) / Screen.Distance.x;
    return float3(place.xy / spread - Screen.Unproject.zw, depth);
}
float3 NormalOf(float2 encoded)
{
    float3 normal = float3(encoded.x, encoded.y, 1.0 - abs(encoded.x) - abs(encoded.y));
    const float fold = saturate(-normal.z);
    normal.x += normal.x >= 0.0 ? -fold : fold;
    normal.y += normal.y >= 0.0 ? -fold : fold;
    normal = normalize(normal);
    return float3(dot(normal, Screen.Right.xyz), dot(normal, Screen.Up.xyz),
                  dot(normal, Screen.Back.xyz));
}
#endif
