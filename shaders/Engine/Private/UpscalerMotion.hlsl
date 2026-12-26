// The motion of every pixel, for an upscaler that wants all of it: how far
// what the pixel shows has moved since the last frame, in texture
// coordinates, from where it is to where it was. The G-buffer knows it where
// a mesh was drawn. Elsewhere only the camera moves, and its motion comes
// from the depth, through this frame's unjittered clip and the last's.
struct MotionIndices { uint Depth; uint Motion; };
ConstantBuffer<MotionIndices> Inputs : register(b0);
struct TemporalConstants
{
    float4x4 ClipToPrevious; float4 Jitter; float4 RenderSize; float4 OutputSize;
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
struct PixelOut { float2 Motion : SV_Target0; };
PixelOut MainPS(VertexOut input)
{
    PixelOut output;
    Texture2D<float> depth = ResourceDescriptorHeap[Inputs.Depth];
    Texture2D<float2> motion = ResourceDescriptorHeap[Inputs.Motion];
    const int3 at = int3(int2(input.Position.xy), 0);
    const float2 moved = motion.Load(at);
    // Motion is at most 2 where a mesh was drawn, and 4 elsewhere.
    if (moved.x < 3.0)
    {
        output.Motion = moved;
        return output;
    }
    const float2 uv = (input.Position.xy - Temporal.Jitter.xy) * Temporal.RenderSize.zw;
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float4 before = mul(Temporal.ClipToPrevious, float4(ndc, depth.Load(at), 1));
    if (before.w <= 0.0)
    {
        output.Motion = float2(0, 0);
        return output;
    }
    const float2 before_ndc = before.xy / before.w;
    output.Motion = float2(before_ndc.x * 0.5 + 0.5, 0.5 - before_ndc.y * 0.5) - uv;
    return output;
}
