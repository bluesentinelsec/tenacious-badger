// The second pass that limits flashing: each cell's share, the least of its own and those
// around it. Between the middles of cells that is no more than any of them allows, so that
// the last pass can go smoothly from one to the next.
#include "Flashing.hlsli"
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> cells = ResourceDescriptorHeap[Flashing.Input];
    const int2 cell = int2(input.Position.xy);
    float least = 1.0;
    for (uint near = 0; near < 9; near++)
    {
        const int2 at = cell + int2((int)(near % 3) - 1, (int)(near / 3) - 1);
        const int2 inside = clamp(at, int2(0, 0), int2(CELLS_ACROSS - 1, CELLS_DOWN - 1));
        least = min(least, cells.Load(int3(inside, 0)).w);
    }
    return float4(least, 0, 0, 1);
}
