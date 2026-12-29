// Where a mesh of a batch is: its transform's rows, now and in the last frame. A view has a
// list of the rows of what it sees, in the frame's uploads, and an instance is a place in
// the list (batches.c).
#ifndef TB_INSTANCE_HLSLI
#define TB_INSTANCE_HLSLI
struct InstanceAt
{
    float4 Now0; float4 Now1; float4 Now2;
    float4 Before0; float4 Before1; float4 Before2;
};
float3 InstancePlace(float4 row0, float4 row1, float4 row2, float3 position)
{
    const float4 at = float4(position, 1);
    return float3(dot(row0, at), dot(row1, at), dot(row2, at));
}
InstanceAt ReadInstance(ByteAddressBuffer uploads, uint list, uint instance)
{
    const uint row = uploads.Load<uint>(list + instance * 4);
    InstanceAt output;
    output.Now0 = uploads.Load<float4>(row);
    output.Now1 = uploads.Load<float4>(row + 16);
    output.Now2 = uploads.Load<float4>(row + 32);
    output.Before0 = uploads.Load<float4>(row + 48);
    output.Before1 = uploads.Load<float4>(row + 64);
    output.Before2 = uploads.Load<float4>(row + 80);
    return output;
}
#endif
