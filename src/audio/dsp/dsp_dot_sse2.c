/* tb_dsp_dot() four lanes at a time, with the sums of the portable one. */
#include "badger/assert.h"
#include "badger/dsp.h"

#include <emmintrin.h>

float tb_dsp_dot(const float *left, const float *right, size_t count)
{
    __m128 sum = _mm_setzero_ps();
    float sums[4] = {0};
    size_t index = 0;
    TB_ASSERT((left != NULL && right != NULL) || count == 0);
    for (; index + 4 <= count; index += 4)
    {
        sum = _mm_add_ps(sum, _mm_mul_ps(_mm_loadu_ps(left + index), _mm_loadu_ps(right + index)));
    }
    _mm_storeu_ps(sums, sum);
    for (; index < count; index++)
    {
        sums[index % 4] += left[index] * right[index];
    }
    return (sums[0] + sums[2]) + (sums[1] + sums[3]);
}
