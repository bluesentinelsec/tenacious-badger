/* sysctlbyname, the Mach calls and libproc are Apple's; request them from
 * the strict C17 headers. */
#define _DARWIN_C_SOURCE

#include "badger/system.h"

#include "badger/assert.h"

#include "../shared/system_text.h"

#include <errno.h>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/proc_info.h>
#include <sys/resource.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

/* What the machine and its processes are doing comes from three places:
 * sysctl for what the kernel keeps by name, the Mach host and task for
 * memory and processor ticks, and libproc, which is part of libSystem, for
 * the processes. */

#define TB_MACOS_NANOSECONDS_PER_SECOND UINT64_C(1000000000)
#define TB_MACOS_NANOSECONDS_PER_MICROSECOND UINT64_C(1000)

/* The kernel's ticks in a second, where it will not say. */
#define TB_MACOS_TICKS_PER_SECOND_DEFAULT UINT64_C(100)

/* Ids that the list of processes has room for beyond those the system
 * counted, for the processes that start between the count and the list. */
#define TB_MACOS_ID_SLACK ((size_t)64)

/* How many times the list of ids is asked for with more room, when
 * processes start faster than the room grows. */
#define TB_MACOS_ID_ATTEMPTS 8

/* ---------------------------------------------------------------------------
 * Units.
 * ------------------------------------------------------------------------- */

static uint64_t tb_macos_ticks_per_second(void)
{
    const long ticks = sysconf(_SC_CLK_TCK);

    /* coverage-off: every macOS says */
    if (ticks < 1)
    {
        return TB_MACOS_TICKS_PER_SECOND_DEFAULT;
    }
    /* coverage-on */
    return (uint64_t)ticks;
}

static uint64_t tb_macos_timeval_nanoseconds(const struct timeval *value)
{
    uint64_t nanoseconds = 0;

    if (value->tv_sec > 0)
    {
        nanoseconds = (uint64_t)value->tv_sec * TB_MACOS_NANOSECONDS_PER_SECOND;
    }
    if (value->tv_usec > 0)
    {
        nanoseconds += (uint64_t)value->tv_usec * TB_MACOS_NANOSECONDS_PER_MICROSECOND;
    }
    return nanoseconds;
}

/* The time of day now, less `earlier`, or nothing when the clock was set
 * back past it. */
static uint64_t tb_macos_nanoseconds_since(uint64_t earlier)
{
    struct timeval now = {0};
    uint64_t now_nanoseconds = 0;

    (void)gettimeofday(&now, NULL);
    now_nanoseconds = tb_macos_timeval_nanoseconds(&now);
    if (now_nanoseconds < earlier)
    {
        return 0;
    }
    return now_nanoseconds - earlier;
}

/* Why a call of the BSD side failed. */
/* coverage-off: needs a call that the system refuses a process about itself or its machine */
static tb_system_result tb_macos_system_result_of(int error)
{
    switch (error)
    {
    case ENOENT:
    case ENOTSUP:
        return TB_SYSTEM_UNAVAILABLE;
    case EACCES:
    case EPERM:
        return TB_SYSTEM_ACCESS;
    case ENOMEM:
    case EMFILE:
    case ENFILE:
        return TB_SYSTEM_NO_MEMORY;
    default:
        return TB_SYSTEM_OS_ERROR;
    }
}

/* Why a call of the Mach side failed. */
static tb_system_result tb_macos_mach_result_of(kern_return_t status)
{
    if (status == KERN_RESOURCE_SHORTAGE || status == KERN_NO_SPACE)
    {
        return TB_SYSTEM_NO_MEMORY;
    }
    if (status == KERN_NO_ACCESS || status == KERN_PROTECTION_FAILURE)
    {
        return TB_SYSTEM_ACCESS;
    }
    return TB_SYSTEM_OS_ERROR;
}
/* coverage-on */

/* ---------------------------------------------------------------------------
 * Processors.
 * ------------------------------------------------------------------------- */

/* The ticks that each processor has spent in each state, as the host keeps
 * them: CPU_STATE_MAX numbers for each processor, in memory that the kernel
 * maps into the process and tb_macos_free_processor_ticks() unmaps. */
typedef struct tb_macos_processor_ticks
{
    processor_info_array_t ticks;
    mach_msg_type_number_t tick_count;
    size_t processor_count;
} tb_macos_processor_ticks;

static tb_system_result tb_macos_read_processor_ticks(tb_macos_processor_ticks *host_ticks)
{
    const mach_port_t host = mach_host_self();
    natural_t processor_count = 0;
    kern_return_t status = KERN_SUCCESS;

    host_ticks->ticks = NULL;
    host_ticks->tick_count = 0;
    host_ticks->processor_count = 0;
    status = host_processor_info(host, PROCESSOR_CPU_LOAD_INFO, &processor_count,
                                 &host_ticks->ticks, &host_ticks->tick_count);
    /* The name of the host is a right that each call above adds a
     * reference to. */
    (void)mach_port_deallocate(mach_task_self(), host);
    /* coverage-off: the host does not refuse a process its own processors' ticks */
    if (status != KERN_SUCCESS)
    {
        host_ticks->ticks = NULL;
        host_ticks->tick_count = 0;
        return tb_macos_mach_result_of(status);
    }
    /* coverage-on */
    host_ticks->processor_count = (size_t)processor_count;
    /* What was mapped is all that may be read. */
    if (host_ticks->processor_count > (size_t)host_ticks->tick_count / CPU_STATE_MAX)
    {
        host_ticks->processor_count = (size_t)host_ticks->tick_count / CPU_STATE_MAX;
    }
    return TB_SYSTEM_OK;
}

static void tb_macos_free_processor_ticks(tb_macos_processor_ticks *host_ticks)
{
    if (host_ticks->ticks != NULL)
    {
        (void)vm_deallocate(mach_task_self(), (vm_address_t)host_ticks->ticks,
                            (vm_size_t)host_ticks->tick_count * sizeof(*host_ticks->ticks));
    }
    host_ticks->ticks = NULL;
}

/* The ticks of processor `index` in `state`. The host keeps each as 32
 * bits without a sign, in an array of signed integers. */
static uint64_t tb_macos_processor_state_ticks(const tb_macos_processor_ticks *host_ticks,
                                               size_t index, size_t state)
{
    return (uint64_t)(uint32_t)host_ticks->ticks[index * CPU_STATE_MAX + state];
}

/* The times of processor `index`: programs' own code at any priority, the
 * kernel's, and none. */
static void tb_macos_processor_times(const tb_macos_processor_ticks *host_ticks, size_t index,
                                     uint64_t ticks_per_second, tb_system_processor_times *times)
{
    const uint64_t user = tb_macos_processor_state_ticks(host_ticks, index, CPU_STATE_USER) +
                          tb_macos_processor_state_ticks(host_ticks, index, CPU_STATE_NICE);
    const uint64_t kernel = tb_macos_processor_state_ticks(host_ticks, index, CPU_STATE_SYSTEM);
    const uint64_t idle = tb_macos_processor_state_ticks(host_ticks, index, CPU_STATE_IDLE);

    times->user_nanoseconds =
        tb_native_system_scale(user, TB_MACOS_NANOSECONDS_PER_SECOND, ticks_per_second);
    times->system_nanoseconds =
        tb_native_system_scale(kernel, TB_MACOS_NANOSECONDS_PER_SECOND, ticks_per_second);
    times->idle_nanoseconds =
        tb_native_system_scale(idle, TB_MACOS_NANOSECONDS_PER_SECOND, ticks_per_second);
}

tb_system_result tb_system_get_processor_times(tb_system_processor_times *times)
{
    const uint64_t ticks_per_second = tb_macos_ticks_per_second();
    tb_macos_processor_ticks host_ticks = {0};
    tb_system_processor_times total = {0};
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(times != NULL);
    /* The host also keeps the total, but in 32 bits, which the processors
     * of a machine fill together in weeks. Each processor's own count
     * lasts longer, and their sum is 64 bits. */
    result = tb_macos_read_processor_ticks(&host_ticks);
    /* coverage-off: as tb_macos_read_processor_ticks() */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    /* coverage-on */
    for (size_t index = 0; index < host_ticks.processor_count; index++)
    {
        tb_system_processor_times one = {0};

        tb_macos_processor_times(&host_ticks, index, ticks_per_second, &one);
        total.user_nanoseconds += one.user_nanoseconds;
        total.system_nanoseconds += one.system_nanoseconds;
        total.idle_nanoseconds += one.idle_nanoseconds;
    }
    tb_macos_free_processor_ticks(&host_ticks);
    *times = total;
    return TB_SYSTEM_OK;
}

tb_system_result tb_system_list_processor_times(tb_system_processor_times *times, size_t capacity,
                                                size_t *count)
{
    const uint64_t ticks_per_second = tb_macos_ticks_per_second();
    tb_macos_processor_ticks host_ticks = {0};
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(times != NULL || capacity == 0);
    TB_ASSERT(count != NULL);
    result = tb_macos_read_processor_ticks(&host_ticks);
    /* coverage-off: as tb_macos_read_processor_ticks() */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    /* coverage-on */
    *count = host_ticks.processor_count;
    if (host_ticks.processor_count > capacity)
    {
        tb_macos_free_processor_ticks(&host_ticks);
        return TB_SYSTEM_BUFFER_TOO_SMALL;
    }
    for (size_t index = 0; index < host_ticks.processor_count; index++)
    {
        tb_macos_processor_times(&host_ticks, index, ticks_per_second, &times[index]);
    }
    tb_macos_free_processor_ticks(&host_ticks);
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * Memory.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_memory(tb_system_memory *memory)
{
    mach_port_t host = MACH_PORT_NULL;
    vm_statistics64_data_t statistics = {0};
    mach_msg_type_number_t statistics_count = HOST_VM_INFO64_COUNT;
    vm_size_t page_bytes = 0;
    uint64_t total_bytes = 0;
    size_t total_size = sizeof(total_bytes);
    uint64_t available_bytes = 0;
    kern_return_t status = KERN_SUCCESS;

    TB_ASSERT(memory != NULL);
    host = mach_host_self();
    status = host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&statistics, &statistics_count);
    if (status == KERN_SUCCESS)
    {
        status = host_page_size(host, &page_bytes);
    }
    (void)mach_port_deallocate(mach_task_self(), host);
    /* coverage-off: the host does not refuse a process these, and every macOS has the value */
    if (status != KERN_SUCCESS)
    {
        return tb_macos_mach_result_of(status);
    }
    if (sysctlbyname("hw.memsize", &total_bytes, &total_size, NULL, 0) != 0)
    {
        return tb_macos_system_result_of(errno);
    }
    if (total_size != sizeof(total_bytes))
    {
        return TB_SYSTEM_OS_ERROR;
    }
    /* coverage-on */
    /* Pages that nothing uses, and pages that hold what can be dropped or
     * read again: what the system gives out before it writes memory to
     * disk. */
    available_bytes = ((uint64_t)statistics.free_count + (uint64_t)statistics.inactive_count) *
                      (uint64_t)page_bytes;
    if (available_bytes > total_bytes)
    {
        available_bytes = total_bytes;
    }
    memory->total_bytes = total_bytes;
    memory->available_bytes = available_bytes;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * This process.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_process_usage(tb_system_process_usage *usage)
{
    const pid_t id = getpid();
    mach_task_basic_info_data_t task = {0};
    mach_msg_type_number_t task_count = MACH_TASK_BASIC_INFO_COUNT;
    struct rusage self = TB_ZERO;
    struct proc_bsdinfo bsd = {0};
    uint64_t started = 0;
    kern_return_t status = KERN_SUCCESS;

    TB_ASSERT(usage != NULL);
    /* coverage-off: none of the three has a way to fail for the calling process */
    status = task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&task, &task_count);
    if (status != KERN_SUCCESS)
    {
        return tb_macos_mach_result_of(status);
    }
    /* The task's own times leave out its threads that still run; these
     * count every thread. */
    if (getrusage(RUSAGE_SELF, &self) != 0)
    {
        return tb_macos_system_result_of(errno);
    }
    if (proc_pidinfo(id, PROC_PIDTBSDINFO, 0, &bsd, (int)sizeof(bsd)) != (int)sizeof(bsd))
    {
        return tb_macos_system_result_of(errno);
    }
    /* coverage-on */
    started = (uint64_t)bsd.pbi_start_tvsec * TB_MACOS_NANOSECONDS_PER_SECOND +
              (uint64_t)bsd.pbi_start_tvusec * TB_MACOS_NANOSECONDS_PER_MICROSECOND;

    usage->id = (uint64_t)id;
    usage->resident_bytes = (uint64_t)task.resident_size;
    usage->peak_resident_bytes = (uint64_t)task.resident_size_max;
    if (usage->peak_resident_bytes < usage->resident_bytes)
    {
        usage->peak_resident_bytes = usage->resident_bytes;
    }
    usage->user_nanoseconds = tb_macos_timeval_nanoseconds(&self.ru_utime);
    usage->system_nanoseconds = tb_macos_timeval_nanoseconds(&self.ru_stime);
    usage->running_nanoseconds = tb_macos_nanoseconds_since(started);
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * The processes.
 * ------------------------------------------------------------------------- */

/* The ids of the processes there are, at one moment, in memory of the C
 * library's that the caller frees. */
static tb_system_result tb_macos_read_process_ids(pid_t **ids, size_t *count)
{
    *ids = NULL;
    *count = 0;
    for (int attempt = 0; attempt < TB_MACOS_ID_ATTEMPTS; attempt++)
    {
        /* With nowhere to write, the system says how many there are. */
        const int counted = proc_listallpids(NULL, 0);
        size_t capacity = 0;
        pid_t *list = NULL;
        int listed = 0;

        /* coverage-off: the system does not refuse the list, and a few kilobytes are there */
        if (counted <= 0)
        {
            return tb_macos_system_result_of(errno);
        }
        capacity = (size_t)counted + TB_MACOS_ID_SLACK;
        if (capacity > (size_t)INT32_MAX / sizeof(*list))
        {
            return TB_SYSTEM_NO_MEMORY;
        }
        list = (pid_t *)malloc(capacity * sizeof(*list));
        if (list == NULL)
        {
            return TB_SYSTEM_NO_MEMORY;
        }
        listed = proc_listallpids(list, (int)(capacity * sizeof(*list)));
        if (listed <= 0)
        {
            const int error = errno;

            free(list);
            return tb_macos_system_result_of(error);
        }
        /* coverage-on */
        if ((size_t)listed < capacity)
        {
            *ids = list;
            *count = (size_t)listed;
            return TB_SYSTEM_OK;
        }
        /* coverage-off: needs more than the slack to start between the count and the list */
        /* The room was filled: there may be more than fit it. */
        free(list);
    }
    return TB_SYSTEM_OS_ERROR;
    /* coverage-on */
}

/* How the times of another process, which the kernel keeps in the units of
 * its own clock, become nanoseconds: on Apple silicon the units are not
 * nanoseconds. */
typedef struct tb_macos_timebase
{
    uint64_t numerator;
    uint64_t denominator;
} tb_macos_timebase;

static tb_macos_timebase tb_macos_read_timebase(void)
{
    mach_timebase_info_data_t native = {0};
    tb_macos_timebase timebase = {.numerator = 1, .denominator = 1};

    if (mach_timebase_info(&native) == KERN_SUCCESS && native.numer != 0 && native.denom != 0)
    {
        timebase.numerator = (uint64_t)native.numer;
        timebase.denominator = (uint64_t)native.denom;
    }
    return timebase;
}

/* The length of a name in an array of `capacity` bytes that need not be
 * terminated. */
static size_t tb_macos_name_length(const char *name, size_t capacity)
{
    size_t length = 0;

    while (length < capacity && name[length] != '\0')
    {
        length++;
    }
    return length;
}

/* Reads the name and the parent of process `id` into `process`. Returns
 * false when the process has ended, and is to be left out. Two calls give
 * the two facts; a process that both refuse keeps its id alone. */
static bool tb_macos_read_process_identity(pid_t id, tb_system_process *process)
{
    struct proc_bsdinfo bsd = {0};
    struct kinfo_proc kernel = TB_ZERO;
    size_t kernel_size = sizeof(kernel);
    int names[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)id};
    const char *name = NULL;
    size_t name_length = 0;
    int bsd_error = 0;

    if (proc_pidinfo(id, PROC_PIDTBSDINFO, 0, &bsd, (int)sizeof(bsd)) == (int)sizeof(bsd))
    {
        /* The longer name where the system keeps one, else the short. */
        name = bsd.pbi_name;
        name_length = tb_macos_name_length(bsd.pbi_name, sizeof(bsd.pbi_name));
        if (name_length == 0)
        {
            name = bsd.pbi_comm;
            name_length = tb_macos_name_length(bsd.pbi_comm, sizeof(bsd.pbi_comm));
        }
        process->parent_id = (uint64_t)bsd.pbi_ppid;
    }
    else
    {
        bsd_error = errno;
        /* The kernel's table of processes says less, to anyone. A process
         * that is not in it gives no bytes. */
        if (sysctl(names, 4, &kernel, &kernel_size, NULL, 0) != 0 || kernel_size != sizeof(kernel))
        {
            /* Refused by both, unless it ended: listed by its id alone. */
            return bsd_error != ESRCH;
        }
        name = kernel.kp_proc.p_comm;
        name_length = tb_macos_name_length(kernel.kp_proc.p_comm, sizeof(kernel.kp_proc.p_comm));
        process->parent_id = (uint64_t)kernel.kp_eproc.e_ppid;
    }
    process->known |= (uint32_t)TB_SYSTEM_PROCESS_PARENT;
    if (tb_native_system_copy_text(process->name, sizeof(process->name), name, name_length) > 0)
    {
        process->known |= (uint32_t)TB_SYSTEM_PROCESS_NAME;
    }
    return true;
}

/* Adds the memory and the times of process `id`, which the kernel gives of
 * this user's processes, and of every process to a privileged one. A
 * process that it refuses stays without them. */
static void tb_macos_read_process_details(pid_t id, const tb_macos_timebase *timebase,
                                          tb_system_process *process)
{
    struct proc_taskinfo task = {0};

    if (proc_pidinfo(id, PROC_PIDTASKINFO, 0, &task, (int)sizeof(task)) != (int)sizeof(task))
    {
        return;
    }
    process->resident_bytes = (uint64_t)task.pti_resident_size;
    process->user_nanoseconds = tb_native_system_scale((uint64_t)task.pti_total_user,
                                                       timebase->numerator, timebase->denominator);
    process->system_nanoseconds = tb_native_system_scale(
        (uint64_t)task.pti_total_system, timebase->numerator, timebase->denominator);
    process->known |= (uint32_t)TB_SYSTEM_PROCESS_MEMORY | (uint32_t)TB_SYSTEM_PROCESS_TIMES;
}

tb_system_result tb_system_list_processes(tb_system_process *processes, size_t capacity,
                                          size_t *count)
{
    const tb_macos_timebase timebase = tb_macos_read_timebase();
    pid_t *ids = NULL;
    size_t id_count = 0;
    size_t listed = 0;
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(processes != NULL || capacity == 0);
    TB_ASSERT(count != NULL);
    result = tb_macos_read_process_ids(&ids, &id_count);
    /* coverage-off: as tb_macos_read_process_ids() */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    /* coverage-on */
    if (id_count > capacity)
    {
        free(ids);
        *count = id_count;
        return TB_SYSTEM_BUFFER_TOO_SMALL;
    }
    for (size_t index = 0; index < id_count; index++)
    {
        const tb_system_process none = {0};
        tb_system_process *const process = &processes[listed];

        *process = none;
        process->id = (uint64_t)ids[index];
        if (!tb_macos_read_process_identity(ids[index], process))
        {
            continue;
        }
        tb_macos_read_process_details(ids[index], &timebase, process);
        listed++;
    }
    free(ids);
    *count = listed;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * The operating system.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_os(tb_system_os *os)
{
    static const char name[] = "macOS";
    tb_system_os found = TB_ZERO;
    char version[TB_SYSTEM_OS_TEXT_CAPACITY] = {0};
    size_t version_size = sizeof(version) - 1;
    uint32_t numbers[TB_NATIVE_SYSTEM_VERSION_NUMBERS] = {0};

    TB_ASSERT(os != NULL);
    (void)tb_native_system_copy_text(found.name, sizeof(found.name), name, sizeof(name) - 1);
    /* The product's version, as "14.5": what a person knows the system by.
     * A system that does not keep it, as those before macOS 10.13.4, gives
     * no version. */
    if (sysctlbyname("kern.osproductversion", version, &version_size, NULL, 0) == 0)
    {
        (void)tb_native_system_copy_text(found.version, sizeof(found.version), version,
                                         sizeof(version) - 1);
        tb_native_system_parse_version(found.version, numbers);
    }
    found.major = numbers[0];
    found.minor = numbers[1];
    found.patch = numbers[2];
    *os = found;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * Uptime.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_uptime(uint64_t *nanoseconds)
{
    struct timeval started = {0};
    size_t started_size = sizeof(started);

    TB_ASSERT(nanoseconds != NULL);
    /* The time of day at which the system started. */
    /* coverage-off: every macOS has the value */
    if (sysctlbyname("kern.boottime", &started, &started_size, NULL, 0) != 0)
    {
        return tb_macos_system_result_of(errno);
    }
    if (started_size != sizeof(started))
    {
        return TB_SYSTEM_OS_ERROR;
    }
    /* coverage-on */
    *nanoseconds = tb_macos_nanoseconds_since(tb_macos_timeval_nanoseconds(&started));
    return TB_SYSTEM_OK;
}
