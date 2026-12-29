// How a ray is followed across the depth buffer, for solid surfaces' reflections of the
// screen and for those of what is seen through. A straight line stays straight on the
// screen, and its depth, reversed, changes evenly along it, so a ray is a line in the
// frame's own coordinates, followed by steps that widen away from the surface; the step
// that passed behind something is then halved until the place is found.
//
// SCREEN_DISTANCE(depth) is to be defined before this is included: meters straight ahead
// of the camera.
#ifndef TB_SCREEN_MARCH_HLSLI
#define TB_SCREEN_MARCH_HLSLI
#define MARCH_HALVINGS 5
// How deep, in meters, a surface is taken to be behind what shows of it.
#define MARCH_DEPTH 0.25
// The share of the frame's half at whose edge a reflection fades, as what is past it
// is not known.
#define MARCH_EDGE_FADE 0.15
// The brightest light taken: one very bright pixel, met now and then, flickers.
#define MARCH_BRIGHTEST 64.0
int3 MarchTexel(float2 ndc, float2 size)
{
    const float2 share = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    return int3(clamp(int2(share * size), int2(0, 0), int2(size + 0.5) - 1), 0);
}
// As much of a ray's way as is on the screen.
float3 MarchPath(float3 from, float3 whole)
{
    const float2 lengths = max(abs(whole.xy), float2(1e-6, 1e-6));
    const float2 left = float2(whole.x > 0.0 ? 1.0 - from.x : 1.0 + from.x,
                               whole.y > 0.0 ? 1.0 - from.y : 1.0 + from.y) / lengths;
    return whole * saturate(min(left.x, left.y));
}
// The share of a path at which it meets something, or less than 0. `first` is how far
// into each step it looks, from 0 to 1.
float March(Texture2D<float> depths, float2 size, float3 from, float3 path, uint steps,
            float first)
{
    float before = 0.0;
    for (uint index = 0; index < steps; index++)
    {
        const float share = ((float)index + first) / (float)steps;
        const float at = share * share;
        const float3 here = from + path * at;
        if (depths.Load(MarchTexel(here.xy, size)) > here.z)
        {
            float front = before;
            float behind = at;
            for (uint halving = 0; halving < MARCH_HALVINGS; halving++)
            {
                const float middle = 0.5 * (front + behind);
                const float3 between = from + path * middle;
                if (depths.Load(MarchTexel(between.xy, size)) > between.z)
                {
                    behind = middle;
                }
                else
                {
                    front = middle;
                }
            }
            const float3 there = from + path * behind;
            const float ray_away = SCREEN_DISTANCE(there.z);
            const float step_away = abs(ray_away - SCREEN_DISTANCE((from + path * front).z));
            if (ray_away - SCREEN_DISTANCE(depths.Load(MarchTexel(there.xy, size))) <
                MARCH_DEPTH + step_away)
            {
                return behind;
            }
        }
        before = at;
    }
    return -1.0;
}
// How much a place on the screen is to be trusted: less toward the edge.
float MarchTrust(float2 ndc)
{
    const float2 inside = saturate((1.0 - abs(ndc)) / MARCH_EDGE_FADE);
    return inside.x * inside.y;
}
#endif
