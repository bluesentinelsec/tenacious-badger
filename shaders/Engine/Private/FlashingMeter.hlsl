// The first pass that limits flashing, a pixel for each cell of the grid: how much of the
// way from the last frame shown to the one drawn the cell may go.
//
// A flash is a rise and a fall, each of a tenth of white's luminance or more, or a change to
// a saturated red and back (WCAG 2.2). A cell has one flash to spend and gets another in a
// second, so that at most two begin in any second, where the guideline allows three. A rise
// that would begin one more is held under a tenth until the cell has a flash again. A fall is
// never held: without a rise after it, it is no flash.
//
// A cell is x, the least it has shown since it fell, or the most since it rose; y, the
// flashes it has to spend, and 2 more once it rose; z, the same of red; w, the share.
#include "Flashing.hlsli"
#define PLACES 16
#define FLASHES_A_SECOND 1.0
#define FLASH 0.1
#define HELD 0.09
// The share of red in a color at which it is saturated, what one is held under, and what it
// has fallen to when its hue is no longer near enough to flash with it.
#define SATURATED 0.8
#define HELD_RED 0.79
#define NOT_RED 0.7
// Less red than this, on average, is too dark for its hue to flash.
#define DARK 0.05
#define RISEN 2.0
bool IsRed(float3 light, float share)
{
    return light.r > DARK && light.r >= share * (light.r + light.g + light.b);
}
float4 MainPS(VertexOut input) : SV_Target
{
    Texture2D<float4> drawn = ResourceDescriptorHeap[Flashing.Input];
    Texture2D<float4> last = ResourceDescriptorHeap[Flashing.Last];
    Texture2D<float4> cells = ResourceDescriptorHeap[Flashing.Cells];
    const float2 corner = floor(input.Position.xy);
    const float2 size = float2((float)Flashing.Width, (float)Flashing.Height);
    const float2 grid = float2((float)CELLS_ACROSS, (float)CELLS_DOWN);
    float3 next = 0.0;
    float3 shown = 0.0;
    for (uint place = 0; place < PLACES * PLACES; place++)
    {
        const float2 at = float2((float)(place % PLACES), (float)(place / PLACES));
        const int2 pixel = int2((corner + (at + 0.5) / (float)PLACES) / grid * size);
        next += FromSRGB(Asked(drawn, pixel));
        if (Flashing.Follows != 0)
        {
            shown += FromSRGB(max(last.Load(int3(pixel, 0)).rgb, 0.0));
        }
    }
    next /= (float)(PLACES * PLACES);
    shown /= (float)(PLACES * PLACES);
    const float3 weights = float3(0.2126, 0.7152, 0.0722);
    const float wanted = dot(next, weights);
    if (Flashing.Follows == 0)
    {
        return float4(wanted, 1.0, IsRed(next, SATURATED) ? 1.0 + RISEN : 1.0, 1.0);
    }
    const float now = dot(shown, weights);
    const float4 cell = cells.Load(int3(int2(corner), 0));
    const float more = Flashing.Seconds * FLASHES_A_SECOND;
    float share = 1.0;

    bool risen = cell.y >= RISEN;
    float flashes = min((risen ? cell.y - RISEN : cell.y) + more, 1.0);
    float extreme = risen ? max(cell.x, now) : min(cell.x, now);
    if (risen && now <= extreme - FLASH)
    {
        risen = false;
        extreme = now;
    }
    if (!risen && wanted >= extreme + FLASH)
    {
        if (flashes >= 1.0)
        {
            risen = true;
            flashes -= 1.0;
        }
        else
        {
            share = saturate((extreme + HELD - now) / max(wanted - now, 0.0001));
        }
    }

    bool red = cell.z >= RISEN;
    float reds = min((red ? cell.z - RISEN : cell.z) + more, 1.0);
    if (red && !IsRed(shown, NOT_RED))
    {
        red = false;
    }
    if (!red && IsRed(next, SATURATED))
    {
        if (reds >= 1.0)
        {
            red = true;
            reds -= 1.0;
        }
        else
        {
            const float under = HELD_RED * (shown.r + shown.g + shown.b) - shown.r;
            const float over = next.r - HELD_RED * (next.r + next.g + next.b);
            share = min(share, saturate(under / max(under + over, 0.0001)));
        }
    }
    return float4(extreme, risen ? flashes + RISEN : flashes, red ? reds + RISEN : reds, share);
}
