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
// Before the curve, the picture as its game wants it (badger/picture.h). The fringes of
// a lens: red is read a little nearer the middle and blue a little farther out, by the
// cube of the way to it. Bloom. A vignette, as a wide lens darkens its corners, by the
// fourth power of a cosine. Then the grade, on light and not on what is shown, so that
// what is brighter than white keeps its color: the balance of the three colors, contrast
// as a power about a middle gray, saturation about the luminance, and a tint of the dark
// and of the bright. Film grain comes last, on the encoded color, strongest in the
// middle tones and new each frame.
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
    // The picture, as src/render/picture.c works it out.
    float Vignette; float Grain; float Fringe;
    float4 Balance;    // w: the contrast
    float4 Shadows;    // w: the saturation
    float4 Highlights; // w: nothing
    uint Frame;
    uint GrainSide; // pixels a side of a grain
    uint Graded;    // 1 where the balance to the highlights change anything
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
#define MIDDLE_GRAY 0.18
// How far the most aberration moves red and blue at a corner, as a share of the picture.
#define FRINGE_MOST 0.02
// The most grain, of the encoded color.
#define GRAIN_MOST 0.12
float Luminance(float3 color)
{
    return dot(color, float3(0.2126, 0.7152, 0.0722));
}
float3 Graded(float3 light)
{
    light = max(light * Tone.Balance.rgb, 0.0);
    light = MIDDLE_GRAY * pow(light / MIDDLE_GRAY, Tone.Balance.w);
    light = max(lerp(Luminance(light).xxx, light, Tone.Shadows.w), 0.0);
    const float luminance = Luminance(light);
    const float bright = luminance / (luminance + MIDDLE_GRAY);
    return light * (1.0 + lerp(Tone.Shadows.rgb, Tone.Highlights.rgb, bright));
}
// Two numbers from 0 to 1 for a pixel of a frame: Jarzynski and Olano's pcg3d ("Hash
// Functions for GPU Rendering", 2020).
float2 Noise(uint3 v)
{
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v = v ^ (v >> 16u);
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    return float2(v.xy >> 8u) * (1.0 / 16777215.0);
}
float3 Grained(float3 encoded, float2 pixel)
{
    const float2 noise = Noise(uint3((uint2)pixel / Tone.GrainSide, Tone.Frame));
    const float shown = saturate(Luminance(encoded));
    const float felt = 0.25 + 3.0 * shown * (1.0 - shown);
    return max(encoded + (noise.x - noise.y) * felt * Tone.Grain * GRAIN_MOST, 0.0);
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
    const float2 out_from = uv - 0.5;
    const float beyond = dot(out_from, out_from) * 2.0; // 1 at a corner
    if (Tone.Fringe > 0.0)
    {
        const float2 apart = out_from * (beyond * Tone.Fringe * FRINGE_MOST);
        const float3 here = scene.SampleLevel(filter, uv, 0).rgb;
        const float red = scene.SampleLevel(filter, uv - apart, 0).r;
        const float blue = scene.SampleLevel(filter, uv + apart, 0).b;
        light += float3(red - here.r, 0.0, blue - here.b) * exposure;
        light = max(light, 0.0);
    }
    if (Tone.Spread > 0.0)
    {
        Texture2D<float4> bloom = ResourceDescriptorHeap[Tone.Bloom];
        light = lerp(light, bloom.SampleLevel(filter, uv, 0).rgb * exposure, Tone.Spread);
    }
    const float narrowed = 1.0 + Tone.Vignette * Tone.Vignette * beyond;
    light /= narrowed * narrowed;
    if (Tone.Graded != 0)
    {
        light = Graded(light);
    }
    float3 shown = float3(0, 0, 0);
    if (Tone.Peak > 1.0)
    {
        shown = ToSRGB(FilmicToPeak(light, Tone.Peak));
    }
    else
    {
        shown = ToSRGB(FilmicACES(light));
    }
    if (Tone.Grain > 0.0)
    {
        shown = Grained(shown, input.Position.xy);
    }
    return float4(shown, 1);
}
