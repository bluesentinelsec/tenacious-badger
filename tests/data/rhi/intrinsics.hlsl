// A pixel, a vertex and a compute shader that between them use most of
// HLSL's intrinsics, operators, conversions and control flow, for the
// shader compilers that write each backend's language: what they write is
// checked, and on Vulkan compiled by the driver. What they compute is not.
struct Constants
{
    float4x4 Transform;
    float4 Scale;
    uint4 Indices;
    float Values[2];
};
ConstantBuffer<Constants> Draw : register(b0);

struct Shared
{
    float3x3 Basis;
    float4 Tint;
};
ConstantBuffer<Shared> Frame : register(b1);

struct VertexIn
{
    float3 Position : POSITION;
    float2 UV : TEXCOORD0;
    uint Id : TEXCOORD1;
};

struct VertexOut
{
    float4 Position : SV_Position;
    float2 UV : TEXCOORD0;
    nointerpolation uint Id : TEXCOORD1;
    noperspective float3 Flat : TEXCOORD2;
    centroid float Weight : TEXCOORD3;
    int Signed : TEXCOORD4;
};

static float Accumulated = 1.0;

float Combine(float a, float b, out float c)
{
    c = a - b;
    return a * b;
}

void Swap(inout float2 v)
{
    v = v.yx;
}

VertexOut MainVS(VertexIn input, uint instance : SV_InstanceID)
{
    VertexOut output;
    const float4 place = mul(Draw.Transform, float4(input.Position, 1));
    output.Position = mul(place, Draw.Transform) + float4(mul(Frame.Basis, input.Position), 0);
    float2 uv = input.UV;
    Swap(uv);
    output.UV = uv * Draw.Scale.xy;
    output.Id = input.Id + instance;
    output.Flat = mul(input.Position, Frame.Basis);
    float rest = 0;
    output.Weight = Combine(Draw.Values[input.Id & 1], Draw.Values[1], rest) + rest;
    output.Signed = (int)input.Id - (int)Draw.Indices.w;
    return output;
}

struct Targets
{
    float4 Color : SV_Target0;
    uint2 Bits : SV_Target1;
    float Depth : SV_Depth;
};

float3 Shaped(float3 v)
{
    float3 r = abs(v) + floor(v) + ceil(v) + round(v) + trunc(v) + frac(v);
    r += sqrt(abs(v)) + rsqrt(abs(v) + 1) + exp(v) + exp2(v) + log(abs(v) + 1);
    r += log2(abs(v) + 1) + log10(abs(v) + 1) + pow(abs(v), 2.0) + sin(v) + cos(v) + tan(v);
    r += asin(saturate(v)) + acos(saturate(v)) + atan(v) + atan2(v, v + 1);
    r += radians(v) + degrees(v) + fmod(v, 3.0) + step(0.5, v) + smoothstep(0, 1, v);
    r += lerp(v, r, 0.5) + clamp(v, -1, 1) + min(v, r) + max(v, r) + mad(v, r, v);
    r += sign(v) + rcp(v + 2) + cross(v, r) + reflect(v, normalize(r + 1));
    r += distance(v, r) + length(v) + dot(v, r);
    return r;
}

int4 Integers(int4 a, uint4 b)
{
    int4 r = abs(a) + min(a, 3) + max(a, -3) + clamp(a, -2, 2) + sign(a) + mad(a, a, a);
    uint4 u = min(b, 7u) + max(b, 1u) + clamp(b, 1u, 9u) + countbits(b) + reversebits(b);
    u += firstbitlow(b) + firstbithigh(b) + (b << 3) + (b >> 1) + (b & 5) + (b | 2) + (b ^ 7);
    u += b / 3 + b % 3 + ~b;
    r += a / 2 + a % 2 + (a >> 1) + (a << 2) - (-a);
    r += dot(a, a) + (int4)u + asint(asfloat(b)) + (int4)asuint(a);
    return r;
}

Targets MainPS(VertexOut input, bool front : SV_IsFrontFace)
{
    Texture2D<float4> image = ResourceDescriptorHeap[Draw.Indices.x];
    Texture2DArray<float4> layers = ResourceDescriptorHeap[NonUniformResourceIndex(Draw.Indices.y)];
    TextureCube<float4> sky = ResourceDescriptorHeap[Draw.Indices.z];
    Texture2D<uint> counts = ResourceDescriptorHeap[Draw.Indices.w];
    ByteAddressBuffer bytes = ResourceDescriptorHeap[Draw.Indices.x + 1];
    SamplerState filter = SamplerDescriptorHeap[Draw.Indices.x];
    float4 color = image.Sample(filter, input.UV);
    color += image.SampleBias(filter, input.UV, 0.5);
    color += image.SampleGrad(filter, input.UV, ddx(input.UV), ddy(input.UV));
    color += layers.Sample(filter, float3(input.UV, 1));
    color += layers.SampleLevel(filter, float3(input.UV, 2), 1);
    color += layers.Load(int4(1, 2, 0, 0));
    color += sky.SampleLevel(filter, float3(input.UV, 1), 0);
    color += image[uint2(1, 1)] + image.mips[1][uint2(0, 0)];
    const uint count = counts.Load(int3(input.Id, 0, 0)) + bytes.Load(4) + bytes.Load2(8).y;
    const float3 shaped = Shaped(color.rgb) + ddx_coarse(input.Flat) + ddy_fine(input.Flat);
    const float3 more = ddx_fine(input.Flat) + ddy_coarse(input.Flat) + fwidth(input.Flat);
    const int4 integers = Integers(int4(input.Signed, 1, 2, 3), uint4(count, 1, 2, 3));
    const bool4 tests = or(isnan(color), isinf(color));
    float total = 0;
    [unroll] for (int i = 0; i < 4; i++)
    {
        if (tests[i])
        {
            continue;
        }
        total += Draw.Values[i & 1];
        if (total > 10)
        {
            break;
        }
    }
    uint k = 0;
    do
    {
        k++;
    } while (k < input.Id);
    switch (input.Id & 3)
    {
    case 0:
        total += 1;
    case 1:
        total += 2;
        break;
    case 2:
    {
        total *= 2;
        break;
    }
    default:
        total -= 1;
        break;
    }
    const float3x3 basis = transpose(Frame.Basis) * 2 - Frame.Basis;
    const float flip = determinant(basis) + (front ? 1.0 : -1.0);
    clip(color.a - 0.01);
    if (any(color > 100) && all(color != 0) && and(tests, !tests).x || or(tests, tests).y)
    {
        discard;
    }
    Accumulated += total;
    Targets output;
    output.Color = float4(shaped + more + (float3)integers.xyz, flip + Accumulated) * Frame.Tint;
    output.Color.rgb = select(output.Color.rgb > 1, 1.0 - output.Color.rgb, -output.Color.rgb);
    output.Bits = uint2(k, count) + (uint2)(color.xy > 0.5) + uint2(-integers.zw);
    output.Depth = saturate(total * 0.01) + (float)(count > 3);
    return output;
}

groupshared float Partial[64];

[numthreads(8, 8, 1)]
void MainCS(uint3 id : SV_DispatchThreadID, uint3 local : SV_GroupThreadID,
            uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    RWByteAddressBuffer output = ResourceDescriptorHeap[Draw.Indices.x];
    RWTexture2DArray<float4> layers = ResourceDescriptorHeap[Draw.Indices.y];
    RWTexture2D<uint> counts = ResourceDescriptorHeap[Draw.Indices.z];
    Partial[index] = (float)(id.x + local.y + group.z);
    GroupMemoryBarrierWithGroupSync();
    float sum = 0;
    for (uint i = 0; i < 64; i += 8)
    {
        sum += Partial[i];
    }
    AllMemoryBarrierWithGroupSync();
    DeviceMemoryBarrier();
    GroupMemoryBarrier();
    DeviceMemoryBarrierWithGroupSync();
    AllMemoryBarrier();
    output.Store(index * 4, asuint(sum));
    output.Store2(256 + index * 8, uint2(id.xy));
    output.Store3(1024, local);
    output.Store4(2048, uint4(group, index));
    output.Store<float2>(4096, float2(sum, -sum));
    layers[uint3(id.xy, 1)] = float4(sum, 0, 0, 1) + layers.Load(int3(id.xy, 0));
    counts[id.xy] = counts[id.xy + 1] + 1;
}
