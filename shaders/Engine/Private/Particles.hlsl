// Particles: squares that face the camera, drawn over the lit scene among what is seen
// through. Everything but the picture is found at their corners, which are few to their
// pixels: the light that reaches them, and the fog before them.
//
// A lit particle is a puff and no surface: its corners are lit as if it bulged toward the
// camera, and light wraps around it.
//
// It fades where it nears what is solid behind it (Lorach, "Soft Particles", 2007), found
// in the copy of the scene's depth that the pass is given.
struct ParticleIndices
{
    uint At; // the group's numbers in the frame's uploads, its particles after them
    // Bindless indices; the last two are read only where the group or the frame has them.
    uint Texture; uint Sampler; uint Shadows; uint DepthBehind; uint FogGathered;
};
ConstantBuffer<ParticleIndices> Indices : register(b0);
#define SKY_SAMPLER Indices.Sampler
#define SUN_SHADOW_MAP Indices.Shadows
#define FOG_CELLS Indices.FogGathered
#include "Fog.hlsli"
#include "SunShadow.hlsli"
#include "LightShadow.hlsli"
#define GROUP_BYTES 192
#define PARTICLE_BYTES 64
// How much a lit particle's corners are turned out from the way to the camera.
#define PUFF 0.8
// Over how much of a meter before the camera a particle fades in, and from where.
#define NEAR_FADE 0.5
#define NEAR_GONE 0.1
struct VertexOut
{
    float4 Position : SV_Position;
    float4 Color : COLOR;      // lit; alpha before the picture's
    float4 Fog : TEXCOORD0;    // its light, and the share left of the particle's
    float4 UV : TEXCOORD1;     // of a frame of the picture, and of the next
    float4 Look : TEXCOORD2;   // the next frame's share, how much it adds, 1 over the softness, and 1 for a dot
    float4 Place : TEXCOORD3;  // from -1 to 1 across it, and meters ahead of the camera
    float3 Now : TEXCOORD4;
    float3 Before : TEXCOORD5;
};
float4 Through(ByteAddressBuffer uploads, uint at, float3 world)
{
    const float4 place = float4(world, 1);
    return float4(dot(uploads.Load<float4>(at), place), dot(uploads.Load<float4>(at + 16), place),
                  dot(uploads.Load<float4>(at + 32), place), dot(uploads.Load<float4>(at + 48), place));
}
// The light that a white puff sends on, which reaches so far from its middle. A lamp that
// is in it is spread over it, where one near a surface would be as bright as it is near.
float3 LightOn(float3 world, float3 normal, float reach, float2 pixel, ByteAddressBuffer uploads)
{
    float3 light = SkyAmbient(normal);
    const uint3 masks = LightMasksAt(pixel, world);
    for (uint word = 0; word < Lighting.Grid.y; word++)
    {
        for (uint left = LightsHere(uploads, masks, word); left != 0; left &= left - 1)
        {
            const LightAt one = ReadLight(uploads, word * 32 + firstbitlow(left), world);
            if (!any(one.Radiance > 0.0))
            {
                continue;
            }
            float visible = 1.0;
            if (one.Mapped && Lighting.Shadows.x != 0)
            {
                visible = SunVisibleInAir(world, uploads);
            }
            else if (one.Tiled)
            {
                visible = LightVisibleInAir(one.Map, one.Size, one.ToLight, world, uploads);
            }
            const float apart = one.Distance * one.Distance;
            visible *= apart / (apart + reach * reach);
            light += one.Radiance * (visible * (dot(normal, one.ToLight) * 0.5 + 0.5) / PI);
        }
    }
    return light;
}
VertexOut MainVS(uint vertex : SV_VertexID, uint instance : SV_InstanceID)
{
    ByteAddressBuffer uploads = ResourceDescriptorHeap[Lighting.Lights.x];
    const float4 right = uploads.Load<float4>(Indices.At + 128);
    const float4 up = uploads.Load<float4>(Indices.At + 144);
    const float4 look = uploads.Load<float4>(Indices.At + 160);
    const float4 frame = uploads.Load<float4>(Indices.At + 176);
    const uint at = Indices.At + GROUP_BYTES + instance * PARTICLE_BYTES;
    const float4 middle = uploads.Load<float4>(at);
    const float4 color = uploads.Load<float4>(at + 16);
    const float4 velocity = uploads.Load<float4>(at + 32);
    const float2 corner = float2((float)((0x1Au >> vertex) & 1), (float)((0x34u >> vertex) & 1));
    const float2 place = corner * float2(2, -2) + float2(-1, 1);
    // Across and along the square, in the plane that faces the camera.
    float2 along = float2(-sin(velocity.w), cos(velocity.w));
    float reach = middle.w * 0.5;
    if (look.w > 0.0)
    {
        const float2 flies = float2(dot(velocity.xyz, right.xyz), dot(velocity.xyz, up.xyz));
        const float speed = length(flies);
        along = speed > 1e-4 ? flies / speed : float2(0, 1);
        reach += 0.5 * speed * look.w;
    }
    const float2 off = float2(along.y, -along.x) * (place.x * middle.w * 0.5) + along * (place.y * reach);
    const float3 away = right.xyz * off.x + up.xyz * off.y;
    const float3 world = middle.xyz + away;
    VertexOut output;
    output.Position = Through(uploads, Indices.At, world);
    const float4 before = Through(uploads, Indices.At + 64, world - velocity.xyz * frame.z);
    output.Now = float3(output.Position.xy - frame.xy * output.Position.w, output.Position.w);
    output.Before = float3(before.xy, before.w);
    // Where on the view its middle is, for the lights and the fog that are kept by it.
    const float4 seen = Through(uploads, Indices.At, middle.xyz);
    const float2 ndc = clamp(seen.xy / max(seen.w, 1e-3), -1.0, 1.0);
    const float2 pixel = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5) * Lighting.Size.xy;
    const float ahead = dot(middle.xyz - Lighting.Eye.xyz, Lighting.Forward.xyz);
    output.Color = color;
    if (Lighting.Eye.w != 0.0)
    {
        output.Color.a *= saturate((ahead - NEAR_GONE) / NEAR_FADE);
    }
    if (look.y > 0.0)
    {
        const float3 normal =
            normalize(-Lighting.Forward.xyz + away * (PUFF / max(middle.w * 0.5, 1e-5)));
        output.Color.rgb *= lerp(float3(1, 1, 1), LightOn(world, normal, middle.w * 0.5, pixel, uploads), look.y);
    }
    output.Fog = float4(0, 0, 0, 1);
    if (Foggy())
    {
        output.Fog = FogBefore(ReadFog(uploads), FogRayTo(middle.xyz), pixel);
    }
    // The picture's frames: right.w across and up.w down, or none of either for a dot.
    const float2 sheet = float2(max(right.w, 1.0), max(up.w, 1.0));
    const float last = sheet.x * sheet.y - 1.0;
    const float shown = clamp(uploads.Load<float4>(at + 48).x, 0.0, last);
    const float first = floor(shown);
    const float next = min(first + 1.0, last);
    const float2 cell = float2(first - floor(first / sheet.x) * sheet.x, floor(first / sheet.x));
    const float2 other = float2(next - floor(next / sheet.x) * sheet.x, floor(next / sheet.x));
    output.UV = float4((cell + corner) / sheet, (other + corner) / sheet);
    output.Look = float4(shown - first, look.x, look.z > 0.0 ? 1.0 / look.z : 0.0,
                         right.w > 0.0 ? 0.0 : 1.0);
    output.Place = float4(place, dot(world - Lighting.Eye.xyz, Lighting.Forward.xyz), 0);
    return output;
}
struct Blended
{
    float4 Color : SV_Target0; // light, and how much is hidden of what is behind
    float4 Motion : SV_Target1;
    float4 Surface : SV_Target2;
};
Blended MainPS(VertexOut input)
{
    Texture2D<float4> picture = ResourceDescriptorHeap[Indices.Texture];
    SamplerState filter = SamplerDescriptorHeap[Indices.Sampler];
    float4 color = input.Color * lerp(picture.Sample(filter, input.UV.xy),
                                      picture.Sample(filter, input.UV.zw), input.Look.x);
    if (input.Look.w > 0.5)
    {
        const float inside = saturate(1.0 - dot(input.Place.xy, input.Place.xy));
        color.a *= inside * inside;
    }
    if (input.Look.z > 0.0)
    {
        Texture2D<float> depths = ResourceDescriptorHeap[Indices.DepthBehind];
        const float depth = depths.Load(int3(input.Position.xy, 0));
        const float2 ndc = float2(input.Position.x * Lighting.Size.z * 2.0 - 1.0,
                                  1.0 - input.Position.y * Lighting.Size.w * 2.0);
        const float4 behind = mul(Lighting.ClipToWorld, float4(ndc, max(depth, 1e-7), 1));
        const float apart = dot(behind.xyz / behind.w - Lighting.Eye.xyz, Lighting.Forward.xyz) -
                            input.Place.z;
        color.a *= depth > 0.0 ? saturate(apart * input.Look.z) : 1.0;
    }
    const float hides = color.a * (1.0 - input.Look.y);
    Blended output;
    output.Color = float4(color.rgb * (color.a * input.Fog.a) + input.Fog.rgb * hides, hides);
    float2 moved = float2(2, 2);
    if (input.Before.z > 0.0)
    {
        moved = clamp((input.Before.xy / input.Before.z - input.Now.xy / input.Now.z) *
                          float2(0.5, -0.5), -2.0, 2.0);
    }
    // What is most of the pixel is what temporal passes follow.
    output.Motion = float4(moved, 0, color.a >= 0.5 ? 1.0 : 0.0);
    output.Surface = float4(0, 0, 0, 0);
    return output;
}
