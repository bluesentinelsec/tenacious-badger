/* tb_dsp_dot() four lanes at a time, with the sums of the portable one: a multiply and an add, each
 * rounded, and not one fused step. */
#include "badger/assert.h"
#include "badger/dsp.h"

#include <arm_neon.h>

float tb_dsp_dot(const float *left, const float *right, size_t count)
{
    float32x4_t sum = vdupq_n_f32(0.0f);
    float sums[4] = {0};
    size_t index = 0;
    TB_ASSERT((left != NULL && right != NULL) || count == 0);
    for (; index + 4 <= count; index += 4)
    {
        sum = vaddq_f32(sum, vmulq_f32(vld1q_f32(left + index), vld1q_f32(right + index)));
    }
    vst1q_f32(sums, sum);
    for (; index < count; index++)
    {
        sums[index % 4] += left[index] * right[index];
    }
    return (sums[0] + sums[2]) + (sums[1] + sums[3]);
}
