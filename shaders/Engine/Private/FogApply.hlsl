// The fog over the lit scene: light is added, and what is behind keeps the share that the
// alpha says, by the pipeline's blending.
#include "FogIndices.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float> depth_map = ResourceDescriptorHeap[Indices.Depth];
    ByteAddressBuffer uploads = ResourceDescriptorHeap[Lighting.Lights.x];
    const FogAt fog = ReadFog(uploads);
    const FogRay ray = FogRayAt(input.Position.xy, depth_map.Load(int3(input.Position.xy, 0)));
    return FogBefore(fog, ray, input.Position.xy);
}
