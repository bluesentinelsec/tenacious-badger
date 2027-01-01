/* tb_dsp_dot() for a processor without a kernel of its own, and the meaning of the others: four
 * sums side by side, added last. */
#include "badger/assert.h"
#include "badger/dsp.h"

float tb_dsp_dot(const float *left, const float *right, size_t count)
{
    float sums[4] = {0};
    TB_ASSERT((left != NULL && right != NULL) || count == 0);
    for (size_t index = 0; index < count; index++)
    {
        sums[index % 4] += left[index] * right[index];
    }
    return (sums[0] + sums[2]) + (sums[1] + sums[3]);
}
