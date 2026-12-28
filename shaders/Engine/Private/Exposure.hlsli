// Automatic exposure's constants, which its two passes share, and its scale: light in
// stops, the logarithm to base 2, from DARKEST.
#define DARKEST -14.0
#define METER_SIDE 32
struct ExposureConstants
{
    uint Input;     // the scene for the first pass, the meter for the second
    uint Sampler;
    uint Last;      // the exposure of the frame before, where there is one
    uint Follows;   // 1 where there is
    float Least;    // stops, the least and the most it goes to
    float Most;
    float ToBright; // the share of the way it goes this frame, to a brighter scene
    float ToDark;   // and to a darker one
};
ConstantBuffer<ExposureConstants> Exposure : register(b0);
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
