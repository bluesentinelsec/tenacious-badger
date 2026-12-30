// The player's brightness: a power of what is shown, encoded as sRGB is, so that
// black and the interface's white stay and what is between grows brighter or darker.
// What is past white, in high dynamic range, is the display's to show as it is.
float3 Brightened(float3 encoded, float power)
{
    return select(encoded < 1.0, pow(max(encoded, 0.0), power), encoded);
}
