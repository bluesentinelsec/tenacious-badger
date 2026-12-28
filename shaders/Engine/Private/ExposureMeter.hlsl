// Automatic exposure's first pass: the scene's light over a small grid, each cell the
// average of the logarithm at 64 places in it, so that a lamp in a cell counts for
// what it covers and not for how bright it is.
#include "Exposure.hlsli"
#define PLACES 8
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> scene = ResourceDescriptorHeap[Exposure.Input];
    SamplerState filter = SamplerDescriptorHeap[Exposure.Sampler];
    const float2 corner = floor(input.Position.xy);
    float sum = 0.0;
    for (uint place = 0; place < PLACES * PLACES; place++)
    {
        const float2 at = float2((float)(place % PLACES), (float)(place / PLACES));
        const float2 uv = (corner + (at + 0.5) / (float)PLACES) / (float)METER_SIDE;
        const float3 light = max(scene.SampleLevel(filter, uv, 0).rgb, 0.0);
        const float luminance = dot(light, float3(0.2126, 0.7152, 0.0722));
        sum += log2(max(luminance, exp2(DARKEST)));
    }
    return float4(sum / (float)(PLACES * PLACES), 0, 0, 1);
}
