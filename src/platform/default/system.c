#include "badger/system.h"

#include "not_implemented.h"

/* Standard C cannot count processors, and a guess of one would make every
 * machine look like the slowest. Nor can it ask a system about its memory,
 * its processes, or itself. */

void tb_system_get_processors(tb_system_processors *processors)
{
    (void)processors;
    tb_default_not_implemented("platform.system", "tb_system_get_processors");
}

tb_system_result tb_system_list_processors(tb_system_processor *processors, size_t capacity,
                                           size_t *count)
{
    (void)processors;
    (void)capacity;
    (void)count;
    tb_default_not_implemented("platform.system", "tb_system_list_processors");
}

tb_system_result tb_system_get_processor_times(tb_system_processor_times *times)
{
    (void)times;
    tb_default_not_implemented("platform.system", "tb_system_get_processor_times");
}

tb_system_result tb_system_list_processor_times(tb_system_processor_times *times, size_t capacity,
                                                size_t *count)
{
    (void)times;
    (void)capacity;
    (void)count;
    tb_default_not_implemented("platform.system", "tb_system_list_processor_times");
}

tb_system_result tb_system_get_memory(tb_system_memory *memory)
{
    (void)memory;
    tb_default_not_implemented("platform.system", "tb_system_get_memory");
}

tb_system_result tb_system_get_process_usage(tb_system_process_usage *usage)
{
    (void)usage;
    tb_default_not_implemented("platform.system", "tb_system_get_process_usage");
}

tb_system_result tb_system_list_processes(tb_system_process *processes, size_t capacity,
                                          size_t *count)
{
    (void)processes;
    (void)capacity;
    (void)count;
    tb_default_not_implemented("platform.system", "tb_system_list_processes");
}

tb_system_result tb_system_get_os(tb_system_os *os)
{
    (void)os;
    tb_default_not_implemented("platform.system", "tb_system_get_os");
}

tb_system_result tb_system_get_uptime(uint64_t *nanoseconds)
{
    (void)nanoseconds;
    tb_default_not_implemented("platform.system", "tb_system_get_uptime");
}
