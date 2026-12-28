// The engine's temporal upscaler, and its anti-aliasing where the scene is
// drawn at the output's size. Each output pixel gathers the samples that
// jittered frames put near its middle, over as many frames as what it shows
// stays the same.
//
// The frame. The 3x3 samples around the pixel's middle are weighed by their
// distance from it: in the output's pixels for detail, and in the render's
// for a pixel that has no past to hold it together. Colors are weighed in
// YCoCg over one plus luma, so that one bright sample does not outweigh the
// rest (Karis, "High Quality Temporal Supersampling", 2014).
//
// The past. A pixel's place in the last frame comes from the motion of the
// nearest depth of the samples around it (depth is reversed, so the
// greatest), which is the camera's and the object's; or, where no mesh was
// drawn, from this frame's unjittered clip to the last's, the camera's alone.
// The history is read there by a cubic, since a bilinear sample taken every
// frame blurs what moves, and held to the samples beside it, since the cubic
// overshoots at edges and each frame would add to it.
//
// What the history keeps, beside its color: in alpha, how much it has
// gathered, as a number of samples at a pixel's middle, which this frame's
// share is reckoned from; and in a second texture, the depth it was seen at,
// how it moved, and its doubt.
//
// When the past is let go:
// - What was uncovered has none: the depth there was nearer than this
//   surface was, and what was there moved otherwise. Depth alone does not
//   say so, since a pole thinner than a sample is in one frame and not in
//   the next.
// - Light that changed is told by the average around the pixel, which the
//   samples of any one frame agree on when nothing has changed. While they
//   agree, detail that this frame's samples missed is kept; where they do
//   not, the history is clamped to the neighborhood's colors.
// - Doubt is that disagreement with its sign, kept from frame to frame:
//   the jitter's cancels itself, and a change's adds up, and then shortens
//   the past.

// The most a history gathers, standing still and moving. What moves is
// resampled every frame, and a long history of it blurs.
static const float LongestStill = 32.0;
static const float LongestMoving = 4.0;
// How the weight of a sample falls with its distance squared, in pixels.
static const float DetailFalloff = 4.0;
static const float WideFalloff = 2.29;
static const float AroundFalloff = 0.8;
// The least a frame counts for in a pixel that moves, however far its nearest
// sample: without it, the grid of the samples shows.
static const float LeastMoving = 0.4;
// How far from the pixel the history's average is taken, in the render's.
static const float AroundReach = 0.75;
// How much of the neighborhood's range of luma stands for its deviation.
static const float DeviationOfRange = 0.42;
// How much nearer the last frame's depth is than expected where it covered
// what is seen now, and the least pixels it moved apart from it, squared.
static const float NearerThanExpected = 1.003;
static const float PartedSquared = 0.0625;

struct TemporalIndices
{
    uint Scene; uint Depth; uint History; uint Sampler; uint Motion; uint HistorySurface;
};
ConstantBuffer<TemporalIndices> Inputs : register(b0);
struct TemporalConstants
{
    float4x4 ClipToPrevious; float4 Jitter; float4 RenderSize; float4 OutputSize;
    // 1 where there is a history, and the output's pixels to one of the render's.
    float4 Blend;
};
ConstantBuffer<TemporalConstants> Temporal : register(b1);
struct VertexOut { float4 Position : SV_Position; };
VertexOut MainVS(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    VertexOut output;
    output.Position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
// Linear light to YCoCg over one plus luma, and back.
float3 Weigh(float3 light)
{
    const float3 c = max(light, 0.0);
    const float green = 0.5 * c.g;
    const float others = 0.25 * (c.r + c.b);
    const float luma = green + others;
    return float3(luma, 0.5 * (c.r - c.b), green - others) * (1.0 / (1.0 + luma));
}
float3 Unweigh(float3 weighed)
{
    const float3 c = weighed / max(1.0 - weighed.x, 1e-4);
    return max(float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z), 0.0);
}
struct PixelOut
{
    float4 Color : SV_Target0;   // linear light, and how much it has gathered
    float4 Surface : SV_Target1; // its depth, its motion, and its doubt
};
PixelOut MainPS(VertexOut input)
{
    Texture2D<float4> scene = ResourceDescriptorHeap[Inputs.Scene];
    Texture2D<float> depth = ResourceDescriptorHeap[Inputs.Depth];
    Texture2D<float2> motion = ResourceDescriptorHeap[Inputs.Motion];
    Texture2D<float4> history = ResourceDescriptorHeap[Inputs.History];
    Texture2D<float4> history_surface = ResourceDescriptorHeap[Inputs.HistorySurface];
    SamplerState filter = SamplerDescriptorHeap[Inputs.Sampler];
    const float2 uv = input.Position.xy * Temporal.OutputSize.zw;
    const float2 place = uv * Temporal.RenderSize.xy + Temporal.Jitter.xy;
    const int2 last = int2(Temporal.RenderSize.xy) - 1;
    const int2 middle = clamp(int2(floor(place)), int2(0, 0), last);
    const float ratio = max(Temporal.Blend.y, 1.0);

    float3 detail = float3(0, 0, 0);
    float3 wide = float3(0, 0, 0);
    float3 around = float3(0, 0, 0);
    float3 low = float3(1e30, 1e30, 1e30);
    float3 high = float3(-1e30, -1e30, -1e30);
    float nearest = 0.0;
    int3 nearest_at = int3(middle, 0);
    // Each Gaussian is the product of one along x and one along y, so a row is
    // summed by the first, and the rows by the second.
    const float3 falloff = float3(DetailFalloff * ratio * ratio, WideFalloff, AroundFalloff);
    const float2 to_middle = float2(middle) + 0.5 - place;
    const float2 to_left = to_middle - 1.0;
    const float2 to_right = to_middle + 1.0;
    const float3 column0 = exp(-falloff * (to_left.x * to_left.x));
    const float3 column1 = exp(-falloff * (to_middle.x * to_middle.x));
    const float3 column2 = exp(-falloff * (to_right.x * to_right.x));
    const float3 row0 = exp(-falloff * (to_left.y * to_left.y));
    const float3 row1 = exp(-falloff * (to_middle.y * to_middle.y));
    const float3 row2 = exp(-falloff * (to_right.y * to_right.y));
    for (int y = -1; y <= 1; y++)
    {
        float3 detail_row = float3(0, 0, 0);
        float3 wide_row = float3(0, 0, 0);
        float3 around_row = float3(0, 0, 0);
        for (int x = -1; x <= 1; x++)
        {
            const int3 at = int3(clamp(middle + int2(x, y), int2(0, 0), last), 0);
            const float3 color = Weigh(scene.Load(at).rgb);
            const float3 share = x < 0 ? column0 : (x == 0 ? column1 : column2);
            detail_row += color * share.x;
            wide_row += color * share.y;
            around_row += color * share.z;
            low = min(low, color);
            high = max(high, color);
            // The middle's depth and the corners' find an edge as all nine do.
            const float away = (x == 0) == (y == 0) ? depth.Load(at) : 0.0;
            if (away > nearest)
            {
                nearest = away;
                nearest_at = at;
            }
        }
        const float3 share = y < 0 ? row0 : (y == 0 ? row1 : row2);
        detail += detail_row * share.x;
        wide += wide_row * share.y;
        around += around_row * share.z;
    }
    const float3 weights = (column0 + column1 + column2) * (row0 + row1 + row2);
    const float detail_weight = weights.x;
    detail /= max(detail_weight, 1e-6);
    wide /= weights.y;
    around /= weights.z;
    const float spread = (high.x - low.x) * DeviationOfRange;

    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float4 before = mul(Temporal.ClipToPrevious, float4(ndc, nearest, 1));
    const float3 before_ndc = before.xyz / max(before.w, 1e-6);
    float2 before_uv = float2(before_ndc.x * 0.5 + 0.5, 0.5 - before_ndc.y * 0.5);
    bool known = before.w > 0.0;
    const float2 moved = motion.Load(nearest_at);
    // Motion is at most 2 where a mesh was drawn, and 4 elsewhere.
    if (moved.x < 3.0)
    {
        before_uv = uv + moved;
        known = true;
    }

    float gathered = 0.0;
    float doubt = 0.0;
    float speed = 0.0;
    float3 past = wide;
    if (Temporal.Blend.x != 0.0 && known && before_uv.x >= 0.0 && before_uv.y >= 0.0 &&
        before_uv.x <= 1.0 && before_uv.y <= 1.0)
    {
        const float2 before_texel = before_uv * Temporal.OutputSize.xy - 0.5;
        const float2 corner = floor(before_texel);

        // The farther of two of the four surfaces that were there.
        const int2 end = int2(Temporal.OutputSize.xy) - 1;
        const int2 near_corner = clamp(int2(corner), int2(0, 0), end);
        const int2 far_corner = clamp(int2(corner) + 1, int2(0, 0), end);
        float4 then = history_surface.Load(int3(near_corner, 0));
        const float4 across = history_surface.Load(int3(far_corner, 0));
        if (across.x < then.x)
        {
            then = across;
        }
        const float2 parted = (then.yz - (before_uv - uv)) * Temporal.OutputSize.xy;
        const bool uncovered = then.x > before_ndc.z * NearerThanExpected + 1e-6 &&
                               dot(parted, parted) > PartedSquared;

        // Catmull and Rom's cubic, in five bilinear samples: the four at the
        // corners weigh little.
        const float2 f = before_texel - corner;
        const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
        const float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
        const float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
        const float2 w3 = f * f * (-0.5 + 0.5 * f);
        const float2 w12 = w1 + w2;
        const float2 at0 = (corner - 0.5) * Temporal.OutputSize.zw;
        const float2 at12 = (corner + 0.5 + w2 / w12) * Temporal.OutputSize.zw;
        const float2 at3 = (corner + 2.5) * Temporal.OutputSize.zw;
        const float4 center = history.SampleLevel(filter, at12, 0);
        const float3 cubic =
            center.rgb * (w12.x * w12.y) +
            history.SampleLevel(filter, float2(at12.x, at0.y), 0).rgb * (w12.x * w0.y) +
            history.SampleLevel(filter, float2(at0.x, at12.y), 0).rgb * (w0.x * w12.y) +
            history.SampleLevel(filter, float2(at3.x, at12.y), 0).rgb * (w3.x * w12.y) +
            history.SampleLevel(filter, float2(at12.x, at3.y), 0).rgb * (w12.x * w3.y);
        const float cubic_weight =
            w12.x * w12.y + w12.x * w0.y + w0.x * w12.y + w3.x * w12.y + w12.x * w3.y;

        const float2 reach = Temporal.RenderSize.zw * AroundReach;
        const float3 beside0 = Weigh(history.SampleLevel(filter, before_uv - reach, 0).rgb);
        const float3 beside1 = Weigh(history.SampleLevel(filter, before_uv + reach, 0).rgb);
        const float3 beside2 = Weigh(
            history.SampleLevel(filter, before_uv + float2(reach.x, -reach.y), 0).rgb);
        const float3 beside3 = Weigh(
            history.SampleLevel(filter, before_uv + float2(-reach.x, reach.y), 0).rgb);
        const float3 within = Weigh(center.rgb);
        past = clamp(Weigh(cubic / cubic_weight),
                     min(min(min(beside0, beside1), min(beside2, beside3)), within),
                     max(max(max(beside0, beside1), max(beside2, beside3)), within));

        const float3 change = around - (beside0 + beside1 + beside2 + beside3 + past) / 5.0;
        const float changed = max(abs(change.x), max(abs(change.y), abs(change.z)));
        const float distrust = saturate(changed / (0.04 + spread) * 2.0 - 1.0);
        past = lerp(past, clamp(past, low, high), distrust);

        speed = saturate(length((before_uv - uv) * Temporal.OutputSize.xy) * 2.0);
        doubt = lerp(then.w, clamp(change.x / (0.02 + 0.3 * spread), -2.0, 2.0), 0.25);
        gathered = uncovered ? 0.0 : center.a;
        gathered = min(gathered, lerp(LongestStill, 1.0, saturate(abs(doubt) * 2.5 - 1.0)));
        gathered = min(gathered, lerp(LongestStill, LongestMoving, speed));
    }

    // A pixel with next to no past takes the frame alone.
    const float fresh = clamp(detail_weight, LeastMoving * speed, 1.0);
    const bool alone = gathered < 0.5;
    const float share = alone ? 1.0 : fresh / (gathered + fresh);
    const float3 now =
        lerp(wide, detail, saturate(gathered * 0.25) * saturate(detail_weight * 4.0));
    PixelOut output;
    output.Color = float4(Unweigh(lerp(past, now, share)),
                          alone ? max(fresh, 0.5) : gathered + fresh);
    output.Surface = float4(nearest, before_uv - uv, doubt);
    return output;
}
