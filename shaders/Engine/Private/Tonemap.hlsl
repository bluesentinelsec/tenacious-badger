// The output transform: exposure, then Narkowicz's fit of the ACES filmic
// curve to each channel, with the 0.6 he scales its input by to match
// ACES's reference (a middle gray of 0.18 shows as about 0.41 in sRGB),
// then sRGB's encoding, since the swap chain is UNORM and the display reads
// it as sRGB. It is drawn into the viewport's rectangle of the swap chain,
// whose top left is Origin.
//
// In high dynamic range, Peak is how many times brighter than the interface's
// white the display can be: the curve is the same up to half of white, and goes on
// from there in a shoulder that ends at the peak in white's place. The encoding
// goes on past 1, for HdrOutput.hlsl to read.
struct ToneConstants
{
    uint Scene; float Exposure; uint Sampler; float Peak; float2 Inverse; float2 Origin;
};
ConstantBuffer<ToneConstants> Tone : register(b0);
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
float3 FilmicACES(float3 color)
{
    const float3 x = color * 0.6;
    return saturate(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14));
}
// Where Narkowicz's fit is half of white, and how steep it is there.
#define SHOULDER_FROM 0.59388
#define SHOULDER_SLOPE 0.59918
float3 FilmicToPeak(float3 color, float peak)
{
    const float room = peak - 0.5;
    const float3 past = max(color - SHOULDER_FROM, 0.0);
    const float3 shoulder = 0.5 + room * (1.0 - exp(-past * SHOULDER_SLOPE / room));
    return select(color <= SHOULDER_FROM, FilmicACES(color), shoulder);
}
float3 ToSRGB(float3 c)
{
    return select(c <= 0.0031308, c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055);
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> scene = ResourceDescriptorHeap[Tone.Scene];
    SamplerState filter = SamplerDescriptorHeap[Tone.Sampler];
    const float2 uv = (input.Position.xy - Tone.Origin) * Tone.Inverse;
    const float3 color = max(scene.SampleLevel(filter, uv, 0).rgb, 0.0);
    const float3 light = color * Tone.Exposure;
    if (Tone.Peak > 1.0)
    {
        return float4(ToSRGB(FilmicToPeak(light, Tone.Peak)), 1);
    }
    return float4(ToSRGB(FilmicACES(light)), 1);
}
