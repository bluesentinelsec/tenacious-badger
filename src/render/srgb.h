/* The encoding of sRGB (IEC 61966-2-1) of one channel, to linear light and back, as
 * Srgb.hlsli has it for the shaders. */
#ifndef TB_RENDER_SRGB_H
#define TB_RENDER_SRGB_H

#include <math.h>

/* The linear light of an encoded value from 0 to 1. */
static inline float tb_srgb_decode(float encoded)
{
    return encoded <= 0.04045f ? encoded / 12.92f : powf((encoded + 0.055f) / 1.055f, 2.4f);
}

/* The encoding of linear light from 0 to 1. */
static inline float tb_srgb_encode(float light)
{
    return light <= 0.0031308f ? light * 12.92f : 1.055f * powf(light, 1.0f / 2.4f) - 0.055f;
}

#endif /* TB_RENDER_SRGB_H */
