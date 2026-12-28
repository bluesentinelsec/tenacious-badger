// The output transform: exposure, then Narkowicz's fit of the ACES filmic
// curve to each channel, with the 0.6 he scales its input by to match
// ACES's reference (a middle gray of 0.18 shows as about 0.41 in sRGB),
// then sRGB's encoding, since the swap chain is UNORM and the display reads
// it as sRGB. It is drawn into the viewport's rectangle of the swap chain,
// whose top left is Origin.
//
// Sharpen, above 0, takes back the softness a temporal pass leaves: each pixel
// goes away from the average of the four beside it, as light over one plus its
// greatest channel, where bright and dark count alike. It stays within the
// darkest and the brightest of the five, so an edge grows steeper and gains no
// outline.
//
// In high dynamic range, Peak is how many times brighter than the interface's
// white the display can be: the curve is the same up to half of white, and goes on
// from there in a shoulder that ends at the peak in white's place. The encoding
// goes on past 1, for HdrOutput.hlsl to read.
struct ToneConstants
{
    uint Scene; float Exposure; uint Sampler; float Peak; float2 Inverse; float2 Origin;
    float Sharpen;
    uint Metered; // 1 where the exposure has stops of its own, found from the scene
    uint Stops;   // the texture of one texel that holds them
    uint Bloom;   // the scene's light, spread by the lens (BloomUp.hlsl)
    float Spread; // the share of the scene's that it is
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
float3 Even(float3 light, float exposure)
{
    const float3 c = max(light, 0.0) * exposure;
    return c / (1.0 + max(c.r, max(c.g, c.b)));
}
float3 Sharpened(Texture2D<float4> scene, SamplerState filter, float2 uv, float exposure)
{
    const float2 across = float2(Tone.Inverse.x, 0.0);
    const float2 down = float2(0.0, Tone.Inverse.y);
    const float3 middle = Even(scene.SampleLevel(filter, uv, 0).rgb, exposure);
    const float3 left = Even(scene.SampleLevel(filter, uv - across, 0).rgb, exposure);
    const float3 right = Even(scene.SampleLevel(filter, uv + across, 0).rgb, exposure);
    const float3 above = Even(scene.SampleLevel(filter, uv - down, 0).rgb, exposure);
    const float3 below = Even(scene.SampleLevel(filter, uv + down, 0).rgb, exposure);
    const float3 low = min(middle, min(min(left, right), min(above, below)));
    const float3 high = max(middle, max(max(left, right), max(above, below)));
    const float3 beside = (left + right + above + below) * 0.25;
    const float3 even = clamp(middle + (middle - beside) * Tone.Sharpen, low, high);
    return even / (1.0 - max(even.r, max(even.g, even.b)));
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> scene = ResourceDescriptorHeap[Tone.Scene];
    SamplerState filter = SamplerDescriptorHeap[Tone.Sampler];
    const float2 uv = (input.Position.xy - Tone.Origin) * Tone.Inverse;
    float exposure = Tone.Exposure;
    if (Tone.Metered != 0)
    {
        Texture2D<float4> stops = ResourceDescriptorHeap[Tone.Stops];
        exposure *= exp2(stops.Load(int3(0, 0, 0)).r);
    }
    float3 light = float3(0, 0, 0);
    if (Tone.Sharpen > 0.0)
    {
        light = Sharpened(scene, filter, uv, exposure);
    }
    else
    {
        light = max(scene.SampleLevel(filter, uv, 0).rgb, 0.0) * exposure;
    }
    if (Tone.Spread > 0.0)
    {
        Texture2D<float4> bloom = ResourceDescriptorHeap[Tone.Bloom];
        light = lerp(light, bloom.SampleLevel(filter, uv, 0).rgb * exposure, Tone.Spread);
    }
    if (Tone.Peak > 1.0)
    {
        return float4(ToSRGB(FilmicToPeak(light, Tone.Peak)), 1);
    }
    return float4(ToSRGB(FilmicACES(light)), 1);
}
