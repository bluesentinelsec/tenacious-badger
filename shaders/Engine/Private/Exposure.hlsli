// Automatic exposure's constants, which its two passes share, and its scale: light in
// stops, the logarithm to base 2, from DARKEST.
#define DARKEST -14.0
#define METER_SIDE 16
struct ExposureConstants
{
    uint Input;     // the scene for the first pass, the meter for the second
    uint Sampler;
    uint Last;      // the exposure of the frame before, where there is one
    uint Follows;   // 1 where there is
    float Least;    // stops, the least and the most it goes to
    float Most;
    float ToBright; // the share of the way it goes this frame, to a brighter scene
    float ToDark;   // and to a darker one
};
ConstantBuffer<ExposureConstants> Exposure : register(b0);
#include "FullScreen.hlsli"
