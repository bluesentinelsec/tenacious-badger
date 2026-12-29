// A material seen through, drawn over the lit scene after it, back to front:
// lit as the lighting pass lights a solid one, by every light, the sun's
// shadow map and the sky, then blended by its alpha. Depth is tested and not
// written.
//
// Its motion is written where it covers half of what is behind it or more,
// and what is behind keeps its own elsewhere: temporal passes follow one
// motion a pixel, and the greater part of the color should be the one
// followed. The second target blends by its own alpha, 0 or 1. The third says
// what surface that is, where it lets light through too, to an upscaler that
// denoises: its normal, its roughness, and 1, where the last target was 0.
//
// A material that lets light through shows the scene behind it, from a copy made
// before this pass, so that nothing else seen through shows in it. Light bends
// where it enters, by Snell's law, and goes straight on until it leaves: after
// the material's thickness, or at what is behind if that comes first, which is
// how water is as deep as its bed is far. The scene is read where the light
// left, by the taps of a disc that is wider the rougher the surface and the
// farther what is behind it; a tap that falls on something in front of the
// surface is left out. What the light has gone through takes its color, by
// Beer's law. The model is glTF's: KHR_materials_transmission, _ior, _volume.
//
// A smooth one reflects what else is on the screen, as solid surfaces do, found in the
// same copy; ScreenMarch.hlsli says how. Nothing filters what it finds, so it fades to
// the sky's reflection where a solid surface's is still blurred.
//
// Fog before it is added, and not to what shows through, which has its own.
//
// The passes of ray tracing trace from the solid surfaces of the G-buffer alone,
// so none of what they found is for this one. TransparentTraced.hlsl is this
// shader where rays can be: each pixel follows its own, to what it reflects and
// to the lights that cast shadows. No denoiser smooths them, so shadows are
// hard, and a reflection scatters only as much as its roughness.
#define LIGHTING_REGISTER b2
#define SKY_SAMPLER Draw.Textures.w
#include "Material.hlsli"
struct TransparentConstants
{
    float4x4 WorldToClip; uint Shadows; uint LightBehind; uint DepthBehind; uint Frame;
    // RayConstants', where rays are traced; but Scene.w is how many places a ray looks
    // for what is on the screen, 0 for none.
    uint4 Scene; float4 Cone;
    // What FogGather.hlsl found, where there are lamps in the fog.
    uint FogGathered; uint Unused0; uint Unused1; uint Unused2;
};
ConstantBuffer<TransparentConstants> Inputs : register(b0);
#define SUN_SHADOW_MAP Inputs.Shadows
#include "SunShadow.hlsli"
#include "LightShadow.hlsli"
#define FOG_CELLS Inputs.FogGathered
#include "Fog.hlsli"
#ifdef TRANSPARENT_TRACED
#define TRACING_SCENE Inputs.Scene
#define TRACING_CONE Inputs.Cone
#include "RayScene.hlsli"
#endif
// Meters straight ahead of the camera, less what is the same for every depth.
float MetersAhead(float depth)
{
    const float4 place = mul(Lighting.ClipToWorld, float4(0, 0, depth, 1));
    return dot(place.xyz / place.w, Lighting.Forward.xyz);
}
#define SCREEN_DISTANCE(depth) MetersAhead(depth)
#include "ScreenMarch.hlsli"
struct Blended
{
    float4 Color : SV_Target0;
    float4 Motion : SV_Target1;
    float4 Surface : SV_Target2;
};
// The taps of the disc that blurs what is behind a rough surface.
#define BLUR_TAPS 16
// The most a disc reaches, as a part of the view's height.
#define BLUR_WIDEST 0.1
// How far it is, in meters, to a scene that has nothing there.
#define FARTHEST 1e6
// Reflections of the screen are followed up to a roughness, and fade before it.
#define SEEN_FADES_FROM 0.2
#define SEEN_ROUGHEST 0.35
// Meters a reflection is followed: past any view's end.
#define SEEN_REACH 1000.0
float2 PlaceOf(float3 world)
{
    const float4 clip = mul(Inputs.WorldToClip, float4(world, 1));
    const float2 ndc = clip.xy / max(clip.w, 1e-6);
    return float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
}
// Meters from a point to what the scene shows at a place of the view.
float ReachOf(float2 place, float depth, float3 world)
{
    if (depth <= 0.0)
    {
        return FARTHEST;
    }
    const float2 ndc = float2(place.x * 2.0 - 1.0, 1.0 - place.y * 2.0);
    const float4 behind = mul(Lighting.ClipToWorld, float4(ndc, depth, 1));
    return length(behind.xyz / behind.w - world);
}
// A place past the view's edge is as far within it, where a copy of the edge
// would streak.
float2 Within(float2 place)
{
    return saturate(1.0 - abs(1.0 - abs(place)));
}
float DepthBehind(float2 place)
{
    Texture2D<float> depths = ResourceDescriptorHeap[Inputs.DepthBehind];
    return depths.Load(int3(min(Within(place), 0.99999) * Lighting.Size.xy, 0));
}
float3 LightBehind(float2 place)
{
    Texture2D<float4> scene = ResourceDescriptorHeap[Inputs.LightBehind];
    SamplerState filter = SamplerDescriptorHeap[Draw.Textures.w];
    // The materials' sampler repeats: half a texel in, nothing wraps.
    const float2 inside = clamp(Within(place), 0.5 * Lighting.Size.zw, 1.0 - 0.5 * Lighting.Size.zw);
    return scene.SampleLevel(filter, inside, 0).rgb;
}
// Interleaved gradient noise, from 0 to 1: each pixel's own, and each frame's where a
// temporal pass will find their middle.
float NoiseAt(float4 position)
{
    const float along = dot(position.xy + 5.588238 * (float)Inputs.Frame,
                            float2(0.06711056, 0.00583715));
    const float noise = 52.9829189 * (along - floor(along));
    return noise - floor(noise);
}
float3 Transmitted(SurfaceAt at, float4 position, float3 world, float3 view)
{
    const float2 straight = position.xy * Lighting.Size.zw;
    const float thickness = Draw.Through.z;
    const float behind = ReachOf(straight, DepthBehind(straight), world);
    const float3 facing = dot(at.Normal, view) < 0.0 ? -at.Normal : at.Normal;
    // Snell's law, into what is never less dense than air.
    const float slower = 1.0 / max(Draw.Through.y, 1.0);
    const float across = saturate(dot(facing, view));
    const float3 bent = (slower * across - sqrt(1.0 - slower * slower * (1.0 - across * across))) *
                            facing - slower * view;
    float2 place = straight;
    if (thickness > 0.0)
    {
        place = PlaceOf(world + bent * min(thickness, behind));
        if (DepthBehind(place) > position.z)
        {
            place = straight;
        }
    }
    const float reach = ReachOf(place, DepthBehind(place), world);
    // As wide as the lobe of the roughness is after a meter of what is behind,
    // or less where that is nearer.
    const float a = at.Roughness * at.Roughness;
    const float3 side = normalize(cross(view, abs(view.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0)));
    const float aspect = Lighting.Size.x * Lighting.Size.w;
    const float2 spread = (PlaceOf(world + side * (a * min(reach, 1.0))) - straight) *
                          float2(aspect, 1);
    const float radius = min(length(spread), BLUR_WIDEST);
    float3 light = LightBehind(place);
    if (radius > Lighting.Size.w)
    {
        // Each pixel turns the disc by its own angle: 16 taps leave noise and no
        // rings, and none is of the center, which would show through as a sharp
        // picture.
        const float turn = 6.2831853 * NoiseAt(position);
        float3 blurred = float3(0, 0, 0);
        float weight = 0.0;
        for (int tap = 0; tap < BLUR_TAPS; tap++)
        {
            const float angle = turn + 2.3999632 * (float)tap;
            const float2 offset = sqrt(((float)tap + 0.5) / (float)BLUR_TAPS) * radius *
                                  float2(cos(angle) / aspect, sin(angle));
            if (DepthBehind(place + offset) <= position.z)
            {
                blurred += LightBehind(place + offset);
                weight += 1.0;
            }
        }
        light = weight > 0.0 ? blurred / weight : light;
    }
    if (Draw.Through.w > 0.0)
    {
        const float through = min(thickness, reach) / Draw.Through.w;
        light *= pow(max(Draw.Attenuation.rgb, 1e-4), through);
    }
    return light;
}
// The least a light adds to a surface, as a part of the rest of its light, for a
// ray to be traced to it: a shadow in less is not seen, and most lights give most
// of a pane of glass, which has only highlights, less.
#define LEAST_SHADOWED (1.0 / 256.0)
// How much of a light reaches a surface.
float Reaches(LightAt light, float3 world, float3 normal, ByteAddressBuffer lights)
{
    if (dot(normal, light.ToLight) <= 0.0)
    {
        return 1.0;
    }
#ifdef TRANSPARENT_TRACED
    if ((Lighting.Lights.w & LIGHTING_RAY_SHADOWS) != 0)
    {
        return light.Channel != 0 &&
               Blocked(Above(world, normal), light.ToLight, ReachOfLight(light)) ? 0.0 : 1.0;
    }
#endif
    if (light.Mapped && Lighting.Shadows.x != 0)
    {
        return SunVisible(world, normal, lights);
    }
    if (light.Tiled)
    {
        return LightVisible(light.Map, light.Size, light.ToLight, world, normal, lights);
    }
    return 1.0;
}
// What of the screen shows in a surface: light, and how much it is to be trusted.
float4 SeenIn(float4 position, float3 world, float3 way, float roughness)
{
    const float4 begin = mul(Inputs.WorldToClip, float4(world, 1));
    const float4 along = mul(Inputs.WorldToClip, float4(way, 0));
    // As far as the reach, and before the plane of the camera.
    const float reach = along.w < 0.0 ? min(SEEN_REACH, 0.9 * begin.w / -along.w) : SEEN_REACH;
    const float4 end = begin + along * reach;
    const float3 from = begin.xyz / begin.w;
    const float3 path = MarchPath(from, end.xyz / end.w - from);
    Texture2D<float> depths = ResourceDescriptorHeap[Inputs.DepthBehind];
    const float met = March(depths, Lighting.Size.xy, from, path, Inputs.Scene.w,
                            NoiseAt(position) * 0.9 + 0.1);
    if (met < 0.0)
    {
        return float4(0, 0, 0, 0);
    }
    const float2 ndc = from.xy + path.xy * met;
    return float4(min(LightBehind(float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5)), MARCH_BRIGHTEST),
                  MarchTrust(ndc) * (1.0 - smoothstep(SEEN_FADES_FROM, SEEN_ROUGHEST, roughness)));
}
// The light from where a surface reflects, less how much it reflects.
float3 Mirrored(SurfaceAt at, float4 position, float3 world, float3 view, float3 ambient)
{
    const float roughness = max(at.Roughness, 0.02);
    float3 sky = ambient;
    if ((Lighting.Lights.w & LIGHTING_REFLECTS_SKY) != 0)
    {
        sky = SkyLight(reflect(-view, at.Normal), roughness);
    }
#ifdef TRANSPARENT_TRACED
    const float traced = 1.0 - smoothstep(RAY_FADES_FROM, RAY_ROUGHEST, roughness);
    if ((Lighting.Lights.w & LIGHTING_RAY_REFLECTIONS) != 0 && traced > 0.0)
    {
        const float3 normal = dot(at.Normal, view) < 0.0 ? -at.Normal : at.Normal;
        const float3 direction =
            Reflected(view, normal, roughness, Random((uint2)position.xy, 23));
        const Hit hit = Trace(Above(world, normal), direction,
                              Inputs.Cone.x + 0.5 * roughness * roughness);
        if (hit.Any)
        {
            return lerp(sky, Bounded(LightLeaving(hit, direction)), traced);
        }
    }
#endif
    if (Inputs.Scene.w != 0 && roughness < SEEN_ROUGHEST)
    {
        const float3 facing = dot(at.Normal, view) < 0.0 ? -at.Normal : at.Normal;
        const float4 seen = SeenIn(position, world, reflect(-view, facing), roughness);
        sky = lerp(sky, seen.rgb, seen.a);
    }
    return sky;
}
// The light of a surface: what it gives and reflects, and the scene's, let through.
struct Leaving
{
    float3 Own;
    float3 Through;
};
Leaving LightSurface(SurfaceAt at, float4 position, float3 world)
{
    Leaving leaving;
    leaving.Through = float3(0, 0, 0);
    float3 view = -Lighting.Forward.xyz;
    if (Lighting.Eye.w != 0.0)
    {
        view = normalize(Lighting.Eye.xyz - world);
    }
    const float n_dot_v = saturate(abs(dot(at.Normal, view)) + 1e-5);
    const float roughness = max(at.Roughness, 0.02);
    const float a = roughness * roughness;
    const float transmission = Draw.Through.x;
    // How much a surface reflects seen straight on, by Fresnel: 0.04 at 1.5.
    const float bend = (Draw.Through.y - 1.0) / (Draw.Through.y + 1.0);
    const float dielectric = bend * bend;
    const float3 body = at.Base * (1.0 - at.Metallic);
    const float3 diffuse = body * (1.0 - transmission);
    const float3 specular = lerp(float3(dielectric, dielectric, dielectric), at.Base, at.Metallic);
    ByteAddressBuffer lights = ResourceDescriptorHeap[Lighting.Lights.x];
    const float3 ambient = SkyAmbient(at.Normal);
    const float3 reflection = Mirrored(at, position, world, view, ambient);
    const float3 reflected = EnvironmentBRDF(specular, roughness, n_dot_v);
    float3 color = (ambient * diffuse + reflection * reflected) * at.Occlusion + at.Emissive;
    if (transmission > 0.0)
    {
        leaving.Through =
            Transmitted(at, position, world, view) * body * transmission * (1.0 - reflected);
    }
    const float3 least = (color + leaving.Through) * LEAST_SHADOWED;
    const uint3 masks = LightMasksAt(position.xy, world);
    for (uint word = 0; word < Lighting.Grid.y; word++)
    {
        for (uint left = LightsHere(lights, masks, word); left != 0; left &= left - 1)
        {
            const LightAt light = ReadLight(lights, word * 32 + firstbitlow(left), world);
            const float3 given =
                Shade(diffuse, specular, a * a, at.Normal, view, light.ToLight, n_dot_v) *
                light.Radiance;
            const float visible =
                any(given > least) ? Reaches(light, world, at.Normal, lights) : 1.0;
            color += given * visible;
        }
    }
    leaving.Own = color;
    return leaving;
}
Blended MainPS(VertexOut input, bool front : SV_IsFrontFace)
{
    const float4 base = BaseColor(input);
    if (base.a < Draw.Emissive.w)
    {
        discard;
    }
    SurfaceAt at = ReadSurface(input, front, base);
    at.Alpha = (Draw.More.z & FLAG_BLENDED) != 0 ? at.Alpha : 1.0;
    Blended output;
    output.Color = float4(at.Base, at.Alpha);
    float3 through = float3(0, 0, 0);
    if (at.Lit)
    {
        const Leaving leaving = LightSurface(at, input.Position, input.World);
        output.Color.rgb = leaving.Own;
        through = leaving.Through;
    }
    if (Foggy())
    {
        // What is behind has its own fog already.
        ByteAddressBuffer uploads = ResourceDescriptorHeap[Lighting.Lights.x];
        const float4 fog = FogBefore(ReadFog(uploads), FogRayTo(input.World), input.Position.xy);
        output.Color.rgb = output.Color.rgb * fog.a + fog.rgb * (1.0 - Draw.Through.x);
    }
    output.Color.rgb += through;
    output.Motion = float4(MotionOf(input.Now, input.Before), 0,
                           at.Alpha * (1.0 - Draw.Through.x) >= 0.5 ? 1.0 : 0.0);
    output.Surface = float4(EncodeNormal(at.Normal), at.Roughness, at.Alpha >= 0.5 ? 1.0 : 0.0);
    return output;
}
