// The denoiser of the traced effects, after Schied et al., "Spatiotemporal
// Variance-Guided Filtering" (2017), in two parts.
//
// AccumulateCS blends each frame's rays with the frames before, found by the
// pixel's motion where it held the same surface: evenly at first, then by a
// weight that lets the light change. Shadows and reflections before are kept
// to what the frame's neighbourhood allows, so that they follow what moves.
//
// The lit scene is accumulated so too, where an upscaler denoises it after glass
// is drawn over it: glass enlarges and moves what is behind it, whose noise is
// then nothing a denoiser knows.
//
// FilterCS then averages each pixel with eight about it, which each pass
// spreads twice as far as the last, among those of the same surface whose
// light is near its own by the noise there, and no farther than the signal
// is blurred itself: by a reflection's roughness, and by how near what a ray
// met was.
#include "RayCommon.hlsli"
float LuminanceOf(float3 color)
{
    return dot(color, float3(0.2126, 0.7152, 0.0722));
}
float RoughnessAt(int2 pixel)
{
    Texture2D<float4> surface_map = ResourceDescriptorHeap[Ray.Surface];
    return surface_map.Load(int3(pixel, 0)).g;
}
// Whether the signal is how much of some lights arrives, which has no color of
// what a ray met and no distance to it.
bool OfLights()
{
    return Ray.Signal == SIGNAL_SHADOWS || Ray.Signal == SIGNAL_LIGHTS;
}
float MostFrames(int2 pixel)
{
    if (Ray.Signal == SIGNAL_LIGHTS)
    {
        return 24.0; // which light is chosen is chance too
    }
    if (Ray.Signal == SIGNAL_SHADOWS)
    {
        return 16.0;
    }
    if (Ray.Signal == SIGNAL_BOUNCE || Ray.Signal == SIGNAL_BEHIND)
    {
        return 40.0;
    }
    // What a mirror shows is one ray's and exact, unless chance goes on from
    // there along a path.
    const float fewest = (Lighting.Lights.w & LIGHTING_PATHS) != 0 ? 8.0 : 1.0;
    return lerp(fewest, 32.0, saturate((RoughnessAt(pixel) - 0.04) * 5.0));
}
int2 Inside(int2 cell)
{
    return clamp(cell, int2(0, 0), GridSize() - 1);
}
[numthreads(8, 8, 1)]
void AccumulateCS(uint3 thread : SV_DispatchThreadID)
{
    if (Outside(thread.xy))
    {
        return;
    }
    const int2 cell = int2(thread.xy);
    const int2 pixel = PixelOf(cell);
    Texture2D<float4> input = ResourceDescriptorHeap[Ray.Input];
    Texture2D<float4> geometry_map = ResourceDescriptorHeap[Ray.Geometry];
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    const float4 now = input.Load(int3(cell, 0));
    const float4 geometry = geometry_map.Load(int3(cell, 0));
    if (geometry.w <= 1.0)
    {
        output[thread.xy] = now;
        return;
    }
    Texture2D<float4> history = ResourceDescriptorHeap[Ray.History];
    Texture2D<float> depth_map = ResourceDescriptorHeap[Ray.Depth];
    const float3 world = WorldAt(pixel, depth_map.Load(int3(pixel, 0)));
    const float was = mul(Tracing.ToPrevious, float4(world, 1)).w;
    const Before before = FindBefore(cell, DecodeNormal(geometry.xy), was);
    if (before.Total <= 0.0)
    {
        output[thread.xy] = now;
        return;
    }
    float4 kept = float4(0, 0, 0, 0);
    for (uint index = 0; index < 4; index++)
    {
        if (before.Weights[index] > 0.0)
        {
            kept += history.Load(int3(before.First + BeforeOffset(index), 0)) *
                    (before.Weights[index] / before.Total);
        }
    }
    if (Ray.Signal != SIGNAL_BOUNCE && Ray.Signal != SIGNAL_BEHIND)
    {
        float4 sum = float4(0, 0, 0, 0);
        float4 squares = float4(0, 0, 0, 0);
        for (int y = -2; y <= 2; y++)
        {
            for (int x = -2; x <= 2; x++)
            {
                const float4 beside = input.Load(int3(Inside(cell + int2(x, y)), 0));
                sum += beside;
                squares += beside * beside;
            }
        }
        const float4 mean = sum / 25.0;
        const float4 spread = sqrt(max(squares / 25.0 - mean * mean, 0.0)) * 1.25 + 0.002;
        kept = clamp(kept, mean - spread, mean + spread);
    }
    output[thread.xy] = lerp(kept, now, 1.0 / min(geometry.w, MostFrames(pixel)));
}
// How many pixels away the filter may reach.
float ReachOf(int2 pixel, float4 center, float away)
{
    if (OfLights())
    {
        return 16.0;
    }
    const float span = max(away * Tracing.Cone.x, 1e-6); // meters a pixel spans
    if (Ray.Signal == SIGNAL_BOUNCE)
    {
        return max(0.5 * center.a / span, 3.0);
    }
    const float roughness = RoughnessAt(pixel);
    const float lobe = roughness * roughness;
    if (lobe < 0.003)
    {
        return 0.0;
    }
    return lobe * center.a / (1.0 + center.a / max(away, 1e-3)) / span;
}
[numthreads(8, 8, 1)]
void FilterCS(uint3 thread : SV_DispatchThreadID)
{
    if (Outside(thread.xy))
    {
        return;
    }
    const int2 cell = int2(thread.xy);
    const int2 pixel = PixelOf(cell);
    Texture2D<float4> input = ResourceDescriptorHeap[Ray.Input];
    Texture2D<float4> geometry_map = ResourceDescriptorHeap[Ray.Geometry];
    Texture2D<float> depth_map = ResourceDescriptorHeap[Ray.Depth];
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    const float4 center = input.Load(int3(cell, 0));
    const float4 geometry = geometry_map.Load(int3(cell, 0));
    const float apart = (float)(Ray.Step * Ray.Spacing); // pixels between its taps
    float reach = 0.0;
    if (geometry.w > 0.0)
    {
        reach = ReachOf(pixel, center, geometry.z);
    }
    if (reach < 0.5 * apart)
    {
        output[thread.xy] = center;
        return;
    }
    const float3 normal = DecodeNormal(geometry.xy);
    const float3 world = WorldAt(pixel, depth_map.Load(int3(pixel, 0)));
    const float sharpness = Ray.Signal == SIGNAL_BOUNCE ? 32.0 : 96.0;
    const float thickness = 0.0015 * geometry.z + 0.001; // meters off the surface's plane
    float4 values[9];
    float weights[9];
    float4 sum = float4(0, 0, 0, 0);
    float4 squares = float4(0, 0, 0, 0);
    float total = 0.0;
    for (uint index = 0; index < 9; index++)
    {
        const int2 offset = int2((int)(index % 3) - 1, (int)(index / 3) - 1);
        const int2 at = Inside(cell + offset * (int)Ray.Step);
        const float4 there = geometry_map.Load(int3(at, 0));
        float weight = (offset.x == 0 ? 2.0 : 1.0) * (offset.y == 0 ? 2.0 : 1.0);
        if (index != 4)
        {
            const float3 place = WorldAt(PixelOf(at), max(depth_map.Load(int3(PixelOf(at), 0)), 1e-7));
            const float farther = length(float2(offset)) * apart / reach;
            const float off = abs(dot(place - world, normal)) / thickness;
            weight *= there.w > 0.0 ? 1.0 : 0.0;
            weight *= pow(saturate(dot(DecodeNormal(there.xy), normal)), sharpness);
            weight *= exp(-off - 0.5 * farther * farther);
        }
        const float4 value = input.Load(int3(at, 0));
        values[index] = value;
        weights[index] = weight;
        sum += value * weight;
        squares += value * value * weight;
        total += weight;
    }
    const float4 mean = sum / total;
    const float4 noise = sqrt(max(squares / total - mean * mean, 0.0));
    // While few frames are gathered, what differs is taken for noise.
    const float trust = 1.5 + 6.0 / max(geometry.w, 1.0);
    float4 light = float4(0, 0, 0, 0);
    float4 light_total = float4(0, 0, 0, 0);
    for (uint tap = 0; tap < 9; tap++)
    {
        float4 alike = float4(1, 1, 1, 1);
        if (OfLights())
        {
            alike = exp(-abs(values[tap] - center) / (trust * noise + 0.01));
        }
        else
        {
            const float differs = abs(LuminanceOf(values[tap].rgb) - LuminanceOf(center.rgb));
            const float allowed = trust * LuminanceOf(noise.rgb) + 0.002;
            alike.rgb *= exp(-differs / allowed);
        }
        light += values[tap] * alike * weights[tap];
        light_total += alike * weights[tap];
    }
    output[thread.xy] = light / light_total;
}
// UpsampleCS gives each pixel what the cells about it hold, of a signal that has
// a cell for several pixels: more of the nearer, among those of its own surface;
// where none is, of the one least unlike it.
[numthreads(8, 8, 1)]
void UpsampleCS(uint3 thread : SV_DispatchThreadID)
{
    if (thread.x >= (uint)Lighting.Size.x || thread.y >= (uint)Lighting.Size.y)
    {
        return;
    }
    const int2 pixel = int2(thread.xy);
    Texture2D<float4> input = ResourceDescriptorHeap[Ray.Input];
    Texture2D<float4> geometry_map = ResourceDescriptorHeap[Ray.Geometry];
    Texture2D<float> depth_map = ResourceDescriptorHeap[Ray.Depth];
    Texture2D<float2> normal_map = ResourceDescriptorHeap[Ray.Normal];
    RWTexture2D<float4> output = ResourceDescriptorHeap[Ray.Output];
    const float depth = depth_map.Load(int3(pixel, 0));
    const int2 first = pixel / (int)Ray.Spacing;
    if (depth <= 0.0)
    {
        output[thread.xy] = input.Load(int3(first, 0));
        return;
    }
    const float2 part = float2(pixel - PixelOf(first)) / (float)Ray.Spacing;
    const float3 normal = DecodeNormal(normal_map.Load(int3(pixel, 0)));
    const float3 world = WorldAt(pixel, depth);
    const float thickness = 0.003 * length(world - Lighting.Eye.xyz) + 0.002; // meters
    float4 sum = float4(0, 0, 0, 0);
    float total = 0.0;
    for (uint index = 0; index < 4; index++)
    {
        const int2 offset = BeforeOffset(index);
        const int2 at = Inside(first + offset);
        const float4 there = geometry_map.Load(int3(at, 0));
        if (there.w <= 0.0)
        {
            continue;
        }
        const float3 place = WorldAt(PixelOf(at), max(depth_map.Load(int3(PixelOf(at), 0)), 1e-7));
        const float off = abs(dot(place - world, normal)) / thickness;
        const float turned = saturate(dot(DecodeNormal(there.xy), normal));
        const float across = offset.x == 0 ? 1.0 - part.x : part.x;
        const float down = offset.y == 0 ? 1.0 - part.y : part.y;
        const float alike = pow(turned, 16.0) * exp(-off) + 1e-4 / (1.0 + off);
        const float weight = across * down * alike;
        sum += input.Load(int3(at, 0)) * weight;
        total += weight;
    }
    output[thread.xy] = total > 0.0 ? sum / total : input.Load(int3(first, 0));
}
