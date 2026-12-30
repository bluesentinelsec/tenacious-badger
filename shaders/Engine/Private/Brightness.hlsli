// The player's brightness: a power of what is shown, encoded as sRGB is, so that
// black and the interface's white stay and what is between grows brighter or darker.
// What is past white, in high dynamic range, is the display's to show as it is.
float3 Brightened(float3 encoded, float power)
{
    return select(encoded < 1.0, pow(max(encoded, 0.0), power), encoded);
}
// The correction of colors for the player's vision, by the rows of a matrix in linear
// light, then the brightness. The first row's w is 0 where there is no correction.
float3 AsAsked(float3 encoded, float4 red, float4 green, float4 blue, float power)
{
    if (red.w == 0.0)
    {
        return Brightened(encoded, power);
    }
    const float3 light = FromSRGB(max(encoded, 0.0));
    const float3 corrected = float3(dot(red.rgb, light), dot(green.rgb, light), dot(blue.rgb, light));
    return Brightened(ToSRGB(max(corrected, 0.0)), power);
}
