// How far what each pixel shows moves while the shutter is open, for motion blur: half of
// it, to each side of where it is now, in pixels of the scene; and how many meters away it is. The G-buffer knows the
// motion of what was drawn. Elsewhere only the camera moves, and it comes from the depth.
struct BlurPixels
{
    float4x4 ToPrevious; // from this frame's clip to the last's, unjittered
    float4 Size;         // the scene's in pixels, and one over it
    // From depth to meters away: X / (depth + Y) in perspective, where Z is 1, and
    // X * depth + Y without.
    float4 Distance;
    float2 Jitter;       // in pixels
    float Shutter;       // the share of the frame's time it is open for
    float Most;          // the farthest a pixel is spread, each way
    uint Depth; uint Motion;
};
ConstantBuffer<BlurPixels> Blur : register(b0);
#include "FullScreen.hlsli"
// The farthest that the target holds.
#define FARTHEST 60000.0
float DistanceOf(float depth)
{
    return Blur.Distance.z != 0.0
               ? min(Blur.Distance.x / max(depth + Blur.Distance.y, 1e-7), FARTHEST)
               : Blur.Distance.x * depth + Blur.Distance.y;
}
float2 MovedOf(int3 at, float2 pixel, float depth)
{
    Texture2D<float2> motion = ResourceDescriptorHeap[Blur.Motion];
    const float2 moved = motion.Load(at);
    // Motion is at most 2 where a mesh was drawn, and 4 elsewhere.
    if (moved.x < 3.0)
    {
        return moved;
    }
    const float2 uv = (pixel - Blur.Jitter) * Blur.Size.zw;
    const float4 place = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1);
    const float4 moved_from = mul(Blur.ToPrevious, place);
    if (moved_from.w <= 0.0)
    {
        return float2(0, 0);
    }
    const float2 before = moved_from.xy / moved_from.w;
    return float2(before.x * 0.5 + 0.5, 0.5 - before.y * 0.5) - uv;
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float> depths = ResourceDescriptorHeap[Blur.Depth];
    const int3 at = int3(input.Position.xy, 0);
    const float depth = depths.Load(at);
    const float2 reach = MovedOf(at, input.Position.xy, depth) * Blur.Size.xy * (0.5 * Blur.Shutter);
    const float length_of = length(reach);
    return float4(length_of > Blur.Most ? reach * (Blur.Most / length_of) : reach, DistanceOf(depth), 0);
}
