// The encoding of sRGB (IEC 61966-2-1), to linear light and back. Both go on past 1,
// as high dynamic range does.
float3 FromSRGB(float3 c)
{
    return select(c <= 0.04045, c / 12.92, pow((max(c, 0.04045) + 0.055) / 1.055, 2.4));
}
float3 ToSRGB(float3 c)
{
    return select(c <= 0.0031308, c * 12.92, 1.055 * pow(max(c, 0.0031308), 1.0 / 2.4) - 0.055);
}
