// A compute shader that traces a ray for each thread through an acceleration
// structure it reaches by its bindless index: straight down -Z from z = 10,
// a unit apart along X. It writes, for each, one more than the instance hit,
// or 0, then the distance as bits.
struct TraceConstants
{
    uint Scene;
    uint Buffer;
};
ConstantBuffer<TraceConstants> Trace : register(b0);

[numthreads(8, 1, 1)]
void MainCS(uint3 thread : SV_DispatchThreadID)
{
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[Trace.Scene];
    RWByteAddressBuffer output = ResourceDescriptorHeap[Trace.Buffer];
    RayQuery<RAY_FLAG_NONE> query;
    RayDesc ray;
    ray.Origin = float3((float)thread.x, 0.0, 10.0);
    ray.Direction = float3(0.0, 0.0, -1.0);
    ray.TMin = 0.0;
    ray.TMax = 100.0;
    query.TraceRayInline(scene, RAY_FLAG_FORCE_OPAQUE, 0x01, ray);
    query.Proceed();
    const bool hit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    output.Store(thread.x * 8, hit ? query.CommittedInstanceID() + 1 : 0);
    output.Store(thread.x * 8 + 4, hit ? asuint(query.CommittedRayT()) : 0);
}
