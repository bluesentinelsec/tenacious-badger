// What the passes that limit flashing share (src/render/flashing.c). The picture is cut in
// a grid of cells, each about a quarter of what WCAG 2.2 (success criterion 2.3.1) lets
// flash as it likes.
#define CELLS_ACROSS 16
#define CELLS_DOWN 9
struct FlashingConstants
{
    uint Input;     // what is drawn for the first pass and the last, the cells for the second
    uint Last;      // what was shown the frame before
    uint Cells;     // the cells of the frame before for the first pass, their shares for the last
    uint Sampler;
    uint Width;     // of the picture, in pixels
    uint Height;
    uint Follows;   // 1 where there was a frame before
    float Seconds;  // since it
    float4 Red;     // the player's correction of colors and brightness, as Brightness.hlsli has them
    float4 Green;
    float4 Blue;
    float Power;
    float Unused0;
    float Unused1;
    float Unused2;
};
ConstantBuffer<FlashingConstants> Flashing : register(b0);
#include "FullScreen.hlsli"
#include "Srgb.hlsli"
#include "Brightness.hlsli"
// What is to be shown of a pixel drawn, encoded as sRGB is.
float3 Asked(Texture2D<float4> drawn, int2 pixel)
{
    const float3 encoded = max(drawn.Load(int3(pixel, 0)).rgb, 0.0);
    return AsAsked(encoded, Flashing.Red, Flashing.Green, Flashing.Blue, Flashing.Power);
}
