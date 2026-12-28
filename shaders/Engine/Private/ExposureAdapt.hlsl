// Automatic exposure's second pass, of one pixel: the stops that bring the scene's
// light to a middle gray, gone toward from the last frame's as an eye adapts.
//
// The light is the average of the grid's, then again with each cell counting for less
// the more stops it is from the first, so that a window in a dark room, or a dark door
// in a bright wall, does not decide for the rest.
#include "Exposure.hlsli"
#define MIDDLE_GRAY 0.18
// Stops from the average at which a cell counts for half.
#define HALF_AT 2.0
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> meter = ResourceDescriptorHeap[Exposure.Input];
    float first = 0.0;
    for (uint cell = 0; cell < METER_SIDE * METER_SIDE; cell++)
    {
        first += meter.Load(int3(cell % METER_SIDE, cell / METER_SIDE, 0)).r;
    }
    first /= (float)(METER_SIDE * METER_SIDE);
    float sum = 0.0;
    float total = 0.0;
    for (uint again = 0; again < METER_SIDE * METER_SIDE; again++)
    {
        const float light = meter.Load(int3(again % METER_SIDE, again / METER_SIDE, 0)).r;
        const float away = (light - first) / HALF_AT;
        const float weight = 1.0 / (1.0 + away * away);
        sum += light * weight;
        total += weight;
    }
    const float wanted = clamp(log2(MIDDLE_GRAY) - sum / total, Exposure.Least, Exposure.Most);
    if (Exposure.Follows == 0)
    {
        return float4(wanted, 0, 0, 1);
    }
    Texture2D<float4> before = ResourceDescriptorHeap[Exposure.Last];
    const float last = before.Load(int3(0, 0, 0)).r;
    const float share = wanted < last ? Exposure.ToBright : Exposure.ToDark;
    return float4(lerp(last, wanted, share), 0, 0, 1);
}
