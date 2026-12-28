// A compute shader that asks a ray query everything every backend answers, of one ray
// straight down -Z from z = 10 through a triangle that says it is not opaque. The
// first thread writes what the query says of the hit it keeps, and how far what it said
// of the same hit as a candidate was from that.
struct TraceConstants
{
    uint Scene;
    uint Buffer;
};
ConstantBuffer<TraceConstants> Trace : register(b0);

struct Answers
{
    float3x4 ObjectToWorld;
    float3x4 WorldToObject;
    float3 Origin;
    float3 Direction;
    float2 Barycentrics;
    float Distance;
    uint4 Indices; // the instance's place, its id, the geometry and the triangle
    bool Front;
};

float Apart(float4 left, float4 right)
{
    const float4 apart = abs(left - right);
    return apart.x + apart.y + apart.z + apart.w;
}

[numthreads(8, 1, 1)]
void MainCS(uint3 thread : SV_DispatchThreadID)
{
    if (thread.x > 0)
    {
        return;
    }
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[Trace.Scene];
    RWByteAddressBuffer output = ResourceDescriptorHeap[Trace.Buffer];
    RayQuery<RAY_FLAG_NONE> query;
    RayDesc ray;
    ray.Origin = float3(1.2, 0.1, 10.0);
    ray.Direction = float3(0.0, 0.0, -1.0);
    ray.TMin = 0.5;
    ray.TMax = 100.0;
    query.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, ray);
    Answers said;
    said.Front = false;
    said.Distance = 0.0;
    float transposed = 1.0;
    while (query.Proceed())
    {
        if (query.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
        {
            query.Abort();
            continue;
        }
        said.ObjectToWorld = query.CandidateObjectToWorld3x4();
        said.WorldToObject = query.CandidateWorldToObject3x4();
        said.Origin = query.CandidateObjectRayOrigin();
        said.Direction = query.CandidateObjectRayDirection();
        said.Barycentrics = query.CandidateTriangleBarycentrics();
        said.Distance = query.CandidateTriangleRayT();
        said.Indices = uint4(query.CandidateInstanceIndex(), query.CandidateInstanceID(),
                             query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex());
        said.Front = query.CandidateTriangleFrontFace();
        const float4x3 world = query.CandidateObjectToWorld4x3();
        const float4x3 object = query.CandidateWorldToObject4x3();
        transposed = Apart(float4(world[3], object[3].y),
                           float4(said.ObjectToWorld[0].w, said.ObjectToWorld[1].w,
                                  said.ObjectToWorld[2].w, said.WorldToObject[1].w));
        query.CommitNonOpaqueTriangleHit();
    }
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
    {
        output.Store4(0, uint4(0, 0, 0, 0));
        return;
    }
    const float3x4 to_world = query.CommittedObjectToWorld3x4();
    const float3x4 to_object = query.CommittedWorldToObject3x4();
    const float3 origin = query.CommittedObjectRayOrigin();
    const float3 direction = query.CommittedObjectRayDirection();
    const float2 across = query.CommittedTriangleBarycentrics();
    const uint4 indices =
        uint4(query.CommittedInstanceIndex(), query.CommittedInstanceID(),
              query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex());
    float apart = transposed + Apart(to_world[0], said.ObjectToWorld[0]) +
                  Apart(to_object[1], said.WorldToObject[1]) +
                  Apart(float4(origin, across.x), float4(said.Origin, said.Barycentrics.x)) +
                  Apart(float4(direction, across.y), float4(said.Direction, said.Barycentrics.y)) +
                  Apart(float4(indices), float4(said.Indices)) +
                  abs(query.CommittedRayT() - said.Distance);
    apart += Apart(float4(query.WorldRayOrigin(), query.RayTMin()), float4(ray.Origin, ray.TMin));
    apart += Apart(float4(query.WorldRayDirection(), 0.0), float4(ray.Direction, 0.0));
    apart += query.CommittedTriangleFrontFace() == said.Front ? 0.0 : 1.0;
    output.Store2(0, asuint(across));
    output.Store2(8, uint2(asuint(query.CommittedRayT()), said.Front ? 1 : 0));
    output.Store3(16, asuint(to_world[0].yzw));
    output.Store(28, asuint(to_world[1].x));
    output.Store4(32, asuint(to_object[1]));
    output.Store2(48, asuint(origin.xy));
    output.Store2(56, uint2(indices.y, asuint(apart)));
}
