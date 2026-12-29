// What the C a shader is written as does, a feature to an entry point, for
// tests/rhi/software/soft_shader_test.c, which knows what each gives.
struct PixelIn { float4 Position : SV_Position; float4 A : TEXCOORD0; nointerpolation uint4 B : TEXCOORD1; };
struct PushConstants { uint Image; uint Sampler; uint Buffer; uint Cube; float4 Scale; uint4 Counts; };
struct BlockConstants { float4x4 Matrix; row_major float4x4 Rows; float4 Table[4]; };
ConstantBuffer<PushConstants> Push : register(b0);
ConstantBuffer<BlockConstants> Block : register(b1);
static const float Weights[3] = {0.5, 0.25, 0.125};

// Lanes that part at every kind of branch, and leave loops at different turns.
float4 ControlPS(PixelIn input) : SV_Target
{
    float4 result = 0.0;
    if (input.B.x == 0)
    {
        return float4(100.0, 200.0, 300.0, 400.0);
    }
    if (input.A.x > 2.0)
    {
        result.x = 1.0;
        if (input.A.x > 3.0)
        {
            result.x += 10.0;
        }
        else
        {
            result.y = 5.0;
        }
    }
    else
    {
        result.x = -1.0;
    }
    for (uint turn = 0; turn < 8; turn++)
    {
        if (turn == input.B.x)
        {
            break;
        }
        if ((turn & 1) != 0)
        {
            continue;
        }
        result.z += 1.0;
    }
    uint count = input.B.y;
    while (count != 0)
    {
        count >>= 1;
        result.w += 1.0;
    }
    return result;
}

struct Pair { float First; float2 Second; };
Pair MakePair(float x) { Pair made; made.First = x; made.Second = float2(x * 2.0, x * 3.0); return made; }
void Split(float value, out float whole, inout float total)
{
    if (value < 0.0)
    {
        whole = -1.0;
        return;
    }
    whole = floor(value);
    total += value - whole;
}
float Early(float x)
{
    if (x > 2.0) { return x * 10.0; }
    x += 1.0;
    return x;
}

// Functions, structures, arrays with an index of each lane's own, and matrices.
float4 ValuesPS(PixelIn input) : SV_Target
{
    float kept[4] = {0.0, 0.0, 0.0, 0.0};
    kept[input.B.x & 3] = input.A.x;
    const Pair pair = MakePair(input.A.x);
    float whole = 0.0;
    float total = 1.0;
    Split(input.A.y, whole, total);
    float4 result;
    result.x = kept[1] + Weights[min(input.B.x, 2)];
    result.y = pair.First + pair.Second.x + pair.Second.y;
    result.z = whole + total;
    result.w = Early(input.A.x);
    return result;
}
float4 MatricesPS(PixelIn input) : SV_Target
{
    const float4 columns = mul(Block.Matrix, input.A);
    const float4 rows = mul(input.A, Block.Rows);
    const float3x3 part = (float3x3)Block.Matrix;
    return columns + rows * 100.0 + float4(mul(part, float3(1.0, 0.0, 0.0)), 0.0) * 10000.0;
}

float4 IntegersPS(PixelIn input) : SV_Target
{
    const int left = asint(input.B.x);
    const int right = asint(input.B.y);
    const uint high = input.B.x >> 28;
    const uint bits = countbits(input.B.x) + firstbitlow(input.B.y) * 100;
    return float4(left / right, left % right, (left >> 1) + high * 1000.0, bits);
}

float4 IntrinsicsPS(PixelIn input) : SV_Target
{
    const float3 v = input.A.xyz;
    const float3 up = float3(0.0, 1.0, 0.0);
    const float3 crossed = cross(v, up);
    const float3 bent = reflect(v, up);
    return float4(dot(v, bent), crossed.x + crossed.z * 10.0, smoothstep(0.0, 4.0, v.x) + step(2.0, v.x),
                  lerp(1.0, 3.0, saturate(v.x * 0.25)) + sign(v.y - 2.0) + frac(v.z));
}

float4 ConstantsPS(PixelIn input) : SV_Target
{
    return Block.Table[input.B.x & 3] * Push.Scale + Push.Counts.y;
}
float4 DiscardPS(PixelIn input) : SV_Target
{
    if (input.A.x < 2.0)
    {
        discard;
    }
    clip(3.5 - input.A.x);
    return input.A;
}

float4 SamplePS(PixelIn input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Push.Image];
    SamplerState filter = SamplerDescriptorHeap[Push.Sampler];
    return image.Sample(filter, input.A.xy);
}
float4 SampleLevelPS(PixelIn input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Push.Image];
    SamplerState filter = SamplerDescriptorHeap[Push.Sampler];
    return image.SampleLevel(filter, input.A.xy, input.A.z);
}
float4 SampleGradPS(PixelIn input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Push.Image];
    SamplerState filter = SamplerDescriptorHeap[Push.Sampler];
    return image.SampleGrad(filter, input.A.xy, float2(input.A.z, 0), float2(0, input.A.w));
}
float4 LoadPS(PixelIn input) : SV_Target
{
    Texture2D<float4> image = ResourceDescriptorHeap[Push.Image];
    ByteAddressBuffer words = ResourceDescriptorHeap[Push.Buffer];
    return image.Load(int3(input.B.xy, input.B.z)) + words.Load<float4>(input.B.w);
}
float4 CubePS(PixelIn input) : SV_Target
{
    TextureCube<float4> cube = ResourceDescriptorHeap[Push.Cube];
    SamplerState filter = SamplerDescriptorHeap[Push.Sampler];
    return cube.SampleLevel(filter, input.A.xyz, input.A.w);
}
float4 StepsPS(PixelIn input) : SV_Target
{
    return float4(ddx(input.A.x), ddy(input.A.x), fwidth(input.A.y), 0.0);
}
struct VertexOut { float4 Position : SV_Position; float2 UV : TEXCOORD0; nointerpolation uint Id : TEXCOORD1; };
VertexOut CornersVS(uint vertex : SV_VertexID, float3 position : POSITION)
{
    VertexOut output;
    output.UV = float2((vertex << 1) & 2, vertex & 2);
    output.Position = float4(position + float3(output.UV, 0.0), 1.0);
    output.Id = vertex * 7;
    return output;
}
