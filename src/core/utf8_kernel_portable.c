/* UTF-8 validation on a processor with no SIMD form of its own: the scalar
 * walk in utf8.c checks the whole text, with its fast path for ASCII. */
#include "utf8_kernels.h"

const char tb_utf8_kernel_name[] = "portable";

size_t tb_utf8_kernel_valid_prefix(const char *bytes, size_t length)
{
    (void)bytes;
    (void)length;
    return 0;
}
