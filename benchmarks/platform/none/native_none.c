/* A platform with no adapter of its own: nothing is known of what the
 * process costs, and there is no native rival to measure. Standard C, so it
 * compiles anywhere. */
#include "native.h"

uint64_t tb_bench_native_peak_memory(void)
{
    return 0;
}

uint64_t tb_bench_native_processor_nanoseconds(void)
{
    return 0;
}

uint64_t tb_bench_native_disk_free(const char *directory)
{
    (void)directory;
    return UINT64_MAX;
}

const tb_bench_native_table *tb_bench_native_get(void)
{
    static const tb_bench_native_table native = {.platform = "none"};

    return &native;
}
