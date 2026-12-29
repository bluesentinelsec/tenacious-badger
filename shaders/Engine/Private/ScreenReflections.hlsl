// Reflections of what is on the screen. From each surface that is not too rough, a
// ray goes the way the surface reflects the view, and is followed across the depth
// buffer until it passes behind something thin enough to have been met. There it
// takes the lit scene's light.
//
// ScreenMarch.hlsli says how it is followed.
//
// A rough surface's rays spread as it reflects, by a noise that repeats over 4 by 4
// pixels, which ScreenReflectionsApply.hlsl averages, and turns from frame to
// frame, which temporal anti-aliasing does.
#include "ScreenSpace.hlsli"
#include "ScreenReflections.hlsli"
#define SCREEN_DISTANCE(depth) DistanceOf(depth)
#include "ScreenMarch.hlsli"
#define PI 3.14159265
// The way a surface reflects the view, of those its roughness spreads it to: a facet
// by GGX's distribution, short of its rarest, which would only be noise.
float3 Reflected(float3 view, float3 normal, float roughness, float2 random)
{
    const float a = roughness * roughness;
    const float3 straight = reflect(-view, normal);
    if (a < 0.003)
    {
        return straight;
    }
    const float u = random.x * 0.8;
    const float cos2 = (1.0 - u) / (1.0 + (a * a - 1.0) * u);
    const float out_by = sqrt(saturate(1.0 - cos2));
    const float turn = 2.0 * PI * random.y;
    const float3 side = abs(normal.z) < 0.9 ? float3(0, 0, 1) : float3(1, 0, 0);
    const float3 across = normalize(cross(side, normal));
    const float3 along = cross(normal, across);
    const float3 facet =
        (across * cos(turn) + along * sin(turn)) * out_by + normal * sqrt(cos2);
    const float3 way = reflect(-view, facet);
    return dot(way, normal) > 0.0 ? way : straight;
}
// Light, multiplied by how much it is to be trusted, and that.
float4 MainPS(VertexOut input) : SV_Target
{
    const int3 texel = int3(input.Position.xy, 0);
    const float4 none = float4(0, 0, 0, 0);
    Texture2D<float> depth_map = ResourceDescriptorHeap[Screen.Depth];
    Texture2D<float4> surface_map = ResourceDescriptorHeap[Screen.Surface];
    const float depth = depth_map.Load(texel);
    const float4 surface = surface_map.Load(texel);
    if (depth <= 0.0 || surface.a < 0.5 || surface.g >= SCREEN_ROUGHEST)
    {
        return none;
    }
    Texture2D<float2> normal_map = ResourceDescriptorHeap[Screen.Normal];
    const float3 normal = NormalOf(normal_map.Load(texel));
    const float away = DistanceOf(depth);
    const bool perspective = Screen.Distance.z != 0.0;
    const float3 place = PlaceOf(input.Position.xy, away);
    const float3 view = perspective ? normalize(-place) : float3(0, 0, 1);
    const uint2 pixel = uint2(input.Position.xy);
    const uint order = (((pixel.x + pixel.y) & 3) << 2) + (pixel.x & 3);
    const float turned = (float)Screen.Turn / 12.0;
    const float first = ((float)order + 0.5) / 16.0 + turned;
    const float second = (float)((pixel.y - pixel.x) & 3) * 0.25 + turned * 0.25 + 0.125;
    const float2 random = float2(first - floor(first), second - floor(second));
    const float3 way = Reflected(view, normal, surface.g, random);

    // A little off the surface, against meeting it, by what a pixel spans there.
    const float spans = Screen.Back.w / (perspective ? away : 1.0);
    const float3 begin = place + normal * (2.0 / spans);
    // As far as the reach, and before the plane of the camera.
    float reach = Screen.Distance.w;
    if (perspective && way.z > 0.0)
    {
        reach = min(reach, 0.9 * -begin.z / way.z);
    }
    const float3 from = NdcOf(begin);
    const float3 whole = NdcOf(begin + way * reach) - from;
    const float3 path = MarchPath(from, whole);
    const float2 size = 1.0 / float2(Screen.Right.w, Screen.Up.w);
    const float met =
        March(depth_map, size, from, path, Screen.Steps, random.x * 0.9 + 0.1);
    if (met < 0.0)
    {
        return none;
    }
    const float2 ndc = from.xy + path.xy * met;
    const int3 hit = MarchTexel(ndc, size);
    if (dot(NormalOf(normal_map.Load(hit)), way) > 0.0)
    {
        return none; // its back, which does not show
    }
    const float trust =
        MarchTrust(ndc) * (1.0 - smoothstep(SCREEN_FADES_FROM, SCREEN_ROUGHEST, surface.g));
    Texture2D<float4> scene = ResourceDescriptorHeap[Screen.Input];
    return float4(min(scene.Load(hit).rgb, MARCH_BRIGHTEST), 1) * trust;
}
