// A normal map's texel as the direction it holds. Its third part follows from the other two,
// which are all that a compressed one has.
#ifndef TB_UNPACK_NORMAL_HLSLI
#define TB_UNPACK_NORMAL_HLSLI
float3 UnpackNormal(float2 texel)
{
    const float2 lean = texel * 2.0 - 1.0;
    return float3(lean, sqrt(saturate(1.0 - dot(lean, lean))));
}
#endif
