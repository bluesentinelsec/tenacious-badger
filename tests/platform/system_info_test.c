/* What a machine is doing differs from one machine to the next and from one
 * moment to the next, so these cases check what holds on any machine at any
 * time: memory that is some and not more than there is, counters of work
 * that do not go backwards and move when there is work, a list of processes
 * that has the asking process in it, a system with a name. How each system's
 * text and units are read is checked with text of the tests' own, in
 * system_text_test.c. */
#include "badger/assert.h"
#include "badger/platform.h"
#include "badger/system.h"
#include "badger/thread.h"

#include "badger/test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * Memory, and this process.
 * ------------------------------------------------------------------------- */

TB_TEST(platform_system, the_machine_has_memory_and_no_more_available_than_it_has)
{
    tb_system_memory memory = {0};

    TB_TEST_REQUIRE_UINT(tb_system_get_memory(&memory), ==, TB_SYSTEM_OK);
    TB_TEST_CONTEXT("total %llu, available %llu", (unsigned long long)memory.total_bytes,
                    (unsigned long long)memory.available_bytes);
    TB_TEST_EXPECT_UINT(memory.total_bytes, >, 0);
    /* A machine that runs these cases has some memory to give them. */
    TB_TEST_EXPECT_UINT(memory.available_bytes, >, 0);
    TB_TEST_EXPECT_UINT(memory.available_bytes, <=, memory.total_bytes);
}

TB_TEST(platform_system, this_process_holds_memory_and_its_peak_is_no_less)
{
    tb_system_process_usage usage = {0};
    tb_system_memory memory = {0};

    TB_TEST_REQUIRE_UINT(tb_system_get_process_usage(&usage), ==, TB_SYSTEM_OK);
    TB_TEST_REQUIRE_UINT(tb_system_get_memory(&memory), ==, TB_SYSTEM_OK);
    TB_TEST_CONTEXT("resident %llu, peak %llu", (unsigned long long)usage.resident_bytes,
                    (unsigned long long)usage.peak_resident_bytes);
    TB_TEST_EXPECT_UINT(usage.id, !=, 0);
    TB_TEST_EXPECT_UINT(usage.resident_bytes, >, 0);
    TB_TEST_EXPECT_UINT(usage.peak_resident_bytes, >=, usage.resident_bytes);
    /* What it holds is some of what the machine has. */
    TB_TEST_EXPECT_UINT(usage.resident_bytes, <, memory.total_bytes);
    /* It started before it asked. */
    TB_TEST_EXPECT_UINT(usage.running_nanoseconds, >, 0);
}

/* Every field is written: a reading does not depend on what was there. */
TB_TEST(platform_system, a_reading_replaces_whatever_the_structure_held)
{
    tb_system_memory memory = {.total_bytes = 0, .available_bytes = UINT64_MAX};
    tb_system_process_usage usage = {.id = 0, .resident_bytes = 0, .peak_resident_bytes = 0};
    tb_system_process_usage again = {.id = UINT64_MAX,
                                     .resident_bytes = UINT64_MAX,
                                     .peak_resident_bytes = UINT64_MAX,
                                     .user_nanoseconds = UINT64_MAX,
                                     .system_nanoseconds = UINT64_MAX,
                                     .running_nanoseconds = UINT64_MAX};

    TB_TEST_REQUIRE_UINT(tb_system_get_memory(&memory), ==, TB_SYSTEM_OK);
    TB_TEST_EXPECT_UINT(memory.available_bytes, <=, memory.total_bytes);
    TB_TEST_REQUIRE_UINT(tb_system_get_process_usage(&usage), ==, TB_SYSTEM_OK);
    TB_TEST_REQUIRE_UINT(tb_system_get_process_usage(&again), ==, TB_SYSTEM_OK);
    TB_TEST_EXPECT_UINT(again.id, ==, usage.id);
    TB_TEST_EXPECT_UINT(again.resident_bytes, !=, UINT64_MAX);
    TB_TEST_EXPECT_UINT(again.peak_resident_bytes, !=, UINT64_MAX);
    TB_TEST_EXPECT_UINT(again.user_nanoseconds, !=, UINT64_MAX);
    TB_TEST_EXPECT_UINT(again.system_nanoseconds, !=, UINT64_MAX);
    TB_TEST_EXPECT_UINT(again.running_nanoseconds, !=, UINT64_MAX);
}

/* ---------------------------------------------------------------------------
 * Processor time.
 * ------------------------------------------------------------------------- */

/* The longest a case works before it gives up on a counter moving. The
 * systems count processor time in steps of 10 to 16 milliseconds, so a
 * case is done in about that long. */
#define WORK_LIMIT_NANOSECONDS UINT64_C(20000000000)

#define WORK_STEPS ((size_t)100000)

/* Something for a processor to do, which the compiler cannot leave out
 * because the answer is used. */
static uint64_t work_a_little(uint64_t seed)
{
    uint64_t value = seed;

    for (size_t step = 0; step < WORK_STEPS; step++)
    {
        value = value * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
    }
    return value;
}

/* The process's own processor time is a counter: it never goes backwards,
 * and it moves when the process works. The case works until it has seen the
 * counter move, however long the system's step is. */
TB_TEST(platform_system, the_processor_time_of_this_process_grows_while_it_works)
{
    const uint64_t deadline = tb_platform_clock_nanoseconds() + WORK_LIMIT_NANOSECONDS;
    tb_system_process_usage before = {0};
    tb_system_process_usage after = {0};
    uint64_t seed = 1;
    bool has_grown = false;

    TB_TEST_REQUIRE_UINT(tb_system_get_process_usage(&before), ==, TB_SYSTEM_OK);
    while (!has_grown && tb_platform_clock_nanoseconds() < deadline)
    {
        seed = work_a_little(seed);
        TB_TEST_REQUIRE_UINT(tb_system_get_process_usage(&after), ==, TB_SYSTEM_OK);
        TB_TEST_REQUIRE_UINT(after.user_nanoseconds, >=, before.user_nanoseconds);
        TB_TEST_REQUIRE_UINT(after.system_nanoseconds, >=, before.system_nanoseconds);
        has_grown = after.user_nanoseconds + after.system_nanoseconds >
                    before.user_nanoseconds + before.system_nanoseconds;
    }
    TB_TEST_CONTEXT("seed %llu", (unsigned long long)seed);
    TB_TEST_EXPECT(has_grown);
    TB_TEST_EXPECT_UINT(after.id, ==, before.id);
}

/* The time spent on work does not go backwards. The idle time is not
 * compared: Windows estimates it and corrects the estimate, so a reading of
 * it may be behind the one before, as badger/system.h says. */
static void expect_busy_times_not_before(const tb_system_processor_times *later,
                                         const tb_system_processor_times *earlier)
{
    TB_TEST_EXPECT_UINT(later->user_nanoseconds, >=, earlier->user_nanoseconds);
    TB_TEST_EXPECT_UINT(later->system_nanoseconds, >=, earlier->system_nanoseconds);
}

/* The processors' times are counters too. A machine that has started has
 * spent some time, and its busy time moves while this case works. */
TB_TEST(platform_system, the_processor_times_of_the_machine_count_up)
{
    const uint64_t deadline = tb_platform_clock_nanoseconds() + WORK_LIMIT_NANOSECONDS;
    tb_system_processor_times before = {0};
    tb_system_processor_times after = {0};
    uint64_t seed = 1;
    bool has_grown = false;

    TB_TEST_REQUIRE_UINT(tb_system_get_processor_times(&before), ==, TB_SYSTEM_OK);
    TB_TEST_EXPECT_UINT(
        before.user_nanoseconds + before.system_nanoseconds + before.idle_nanoseconds, >, 0);
    while (!has_grown && tb_platform_clock_nanoseconds() < deadline)
    {
        seed = work_a_little(seed);
        TB_TEST_REQUIRE_UINT(tb_system_get_processor_times(&after), ==, TB_SYSTEM_OK);
        expect_busy_times_not_before(&after, &before);
        has_grown = after.user_nanoseconds + after.system_nanoseconds >
                    before.user_nanoseconds + before.system_nanoseconds;
    }
    TB_TEST_CONTEXT("seed %llu", (unsigned long long)seed);
    TB_TEST_EXPECT(has_grown);
}

/* More processors than any machine that runs the tests has. */
#define TIMES_CAPACITY ((size_t)4096)

/* There is an entry for each processor of the machine: at least as many as
 * the process may use, and the same number at each asking. No processor's
 * time spent on work is behind what an earlier reading said of it. */
TB_TEST(platform_system, each_processor_of_the_machine_has_times_that_count_up)
{
    static tb_system_processor_times before[TIMES_CAPACITY];
    static tb_system_processor_times after[TIMES_CAPACITY];
    tb_system_processors processors = {0};
    size_t counted = 0;
    size_t before_count = 0;
    size_t after_count = 0;
    uint64_t seed = 1;

    tb_system_get_processors(&processors);
    TB_TEST_REQUIRE_UINT(tb_system_list_processor_times(NULL, 0, &counted), ==,
                         TB_SYSTEM_BUFFER_TOO_SMALL);
    TB_TEST_REQUIRE_UINT(counted, >=, processors.logical_count);
    TB_TEST_REQUIRE_UINT(counted, <=, TIMES_CAPACITY);
    TB_TEST_REQUIRE_UINT(tb_system_list_processor_times(before, TIMES_CAPACITY, &before_count), ==,
                         TB_SYSTEM_OK);
    TB_TEST_REQUIRE_UINT(before_count, ==, counted);
    seed = work_a_little(seed);
    TB_TEST_REQUIRE_UINT(tb_system_list_processor_times(after, TIMES_CAPACITY, &after_count), ==,
                         TB_SYSTEM_OK);
    TB_TEST_REQUIRE_UINT(after_count, ==, counted);
    for (size_t index = 0; index < counted; index++)
    {
        TB_TEST_CONTEXT("processor %zu, seed %llu", index, (unsigned long long)seed);
        expect_busy_times_not_before(&after[index], &before[index]);
        /* A processor that is online has spent time on something. */
        TB_TEST_EXPECT_UINT(after[index].user_nanoseconds + after[index].system_nanoseconds +
                                after[index].idle_nanoseconds,
                            >, 0);
    }
}

/* An array with exactly enough room is enough. */
TB_TEST(platform_system, processor_times_fit_an_array_of_as_many_as_there_are)
{
    static tb_system_processor_times times[TIMES_CAPACITY];
    size_t counted = 0;
    size_t count = 0;

    TB_TEST_REQUIRE_UINT(tb_system_list_processor_times(NULL, 0, &counted), ==,
                         TB_SYSTEM_BUFFER_TOO_SMALL);
    TB_TEST_REQUIRE_UINT(counted, <=, TIMES_CAPACITY);
    TB_TEST_EXPECT_UINT(tb_system_list_processor_times(times, counted, &count), ==, TB_SYSTEM_OK);
    TB_TEST_EXPECT_UINT(count, ==, counted);
}

TB_TEST(platform_system, processor_times_that_do_not_fit_are_not_written)
{
    tb_system_processor_times one[1] = {
        {.user_nanoseconds = UINT64_MAX, .system_nanoseconds = 7, .idle_nanoseconds = 9}};
    size_t counted = 0;
    size_t count = 0;

    TB_TEST_REQUIRE_UINT(tb_system_list_processor_times(NULL, 0, &counted), ==,
                         TB_SYSTEM_BUFFER_TOO_SMALL);
    TB_TEST_REQUIRE_UINT(counted, >=, 1);
    if (counted < 2)
    {
        /* One processor fits an array of one. */
        TB_TEST_EXPECT_UINT(tb_system_list_processor_times(one, 1, &count), ==, TB_SYSTEM_OK);
        TB_TEST_EXPECT_UINT(count, ==, 1);
        return;
    }
    TB_TEST_EXPECT_UINT(tb_system_list_processor_times(one, 1, &count), ==,
                        TB_SYSTEM_BUFFER_TOO_SMALL);
    TB_TEST_EXPECT_UINT(count, ==, counted);
    TB_TEST_EXPECT_UINT(one[0].user_nanoseconds, ==, UINT64_MAX);
    TB_TEST_EXPECT_UINT(one[0].system_nanoseconds, ==, 7);
    TB_TEST_EXPECT_UINT(one[0].idle_nanoseconds, ==, 9);
}

/* ---------------------------------------------------------------------------
 * The processes.
 * ------------------------------------------------------------------------- */

/* More processes than any machine that runs the tests has. */
#define PROCESS_CAPACITY ((size_t)16384)

/* Room beyond a count of processes, for those that start before the list is
 * asked for. */
#define PROCESS_SLACK ((size_t)256)

static tb_system_process process_list[PROCESS_CAPACITY];

/* Lists the processes into `process_list`, and returns how many. The list
 * is asked for again while processes start faster than the room for them
 * grows; a machine with more than there is room for skips the case. */
static size_t list_processes(void)
{
    size_t count = 0;
    tb_system_result result = tb_system_list_processes(NULL, 0, &count);

    while (result == TB_SYSTEM_BUFFER_TOO_SMALL)
    {
        if (count + PROCESS_SLACK > PROCESS_CAPACITY)
        {
            TB_TEST_SKIP("the machine runs %zu processes, more than the case has room for", count);
        }
        result = tb_system_list_processes(process_list, count + PROCESS_SLACK, &count);
    }
    TB_TEST_REQUIRE_UINT(result, ==, TB_SYSTEM_OK);
    return count;
}

static bool name_is_terminated(const tb_system_process *process)
{
    for (size_t index = 0; index < TB_SYSTEM_PROCESS_NAME_CAPACITY; index++)
    {
        if (process->name[index] == '\0')
        {
            return true;
        }
    }
    return false;
}

static const tb_system_process *find_process(size_t count, uint64_t id)
{
    for (size_t index = 0; index < count; index++)
    {
        if (process_list[index].id == id)
        {
            return &process_list[index];
        }
    }
    return NULL;
}

/* The process that asks is one of those that run: listed under the id that
 * its own usage reports, with a name, a parent that is another process, and
 * the memory and times that a system tells any process about itself. */
TB_TEST(platform_system, the_list_of_processes_has_this_process_in_it)
{
    tb_system_process_usage usage = {0};
    const tb_system_process *self = NULL;
    size_t count = 0;

    TB_TEST_REQUIRE_UINT(tb_system_get_process_usage(&usage), ==, TB_SYSTEM_OK);
    count = list_processes();
    /* This one, and whatever started it. */
    TB_TEST_REQUIRE_UINT(count, >=, 2);
    self = find_process(count, usage.id);
    TB_TEST_REQUIRE_POINTER(self, !=, NULL);
    TB_TEST_REQUIRE(name_is_terminated(self));
    TB_TEST_CONTEXT("known %x, name \"%s\"", (unsigned)self->known, self->name);
    TB_TEST_EXPECT_HEX(self->known, ==,
                       (uint32_t)TB_SYSTEM_PROCESS_NAME | (uint32_t)TB_SYSTEM_PROCESS_PARENT |
                           (uint32_t)TB_SYSTEM_PROCESS_MEMORY | (uint32_t)TB_SYSTEM_PROCESS_TIMES);
    /* Every program of the tests is named "tb_" and what it tests. */
    TB_TEST_EXPECT(self->name[0] == 't' && self->name[1] == 'b' && self->name[2] == '_');
    TB_TEST_EXPECT_UINT(self->parent_id, !=, self->id);
    TB_TEST_EXPECT_UINT(self->resident_bytes, >, 0);
}

/* Whatever a system withholds about a process, the entry says so and holds
 * nothing in its place: no name that is not terminated, no number that is
 * not a reading. And no process is listed twice. */
TB_TEST(platform_system, every_listed_process_says_what_is_known_of_it)
{
    const uint32_t every_fact =
        (uint32_t)TB_SYSTEM_PROCESS_NAME | (uint32_t)TB_SYSTEM_PROCESS_PARENT |
        (uint32_t)TB_SYSTEM_PROCESS_MEMORY | (uint32_t)TB_SYSTEM_PROCESS_TIMES;
    const size_t count = list_processes();
    size_t named = 0;

    for (size_t index = 0; index < count; index++)
    {
        const tb_system_process *const process = &process_list[index];

        TB_TEST_CONTEXT("entry %zu, process %llu", index, (unsigned long long)process->id);
        TB_TEST_REQUIRE(name_is_terminated(process));
        TB_TEST_EXPECT_HEX(process->known & ~every_fact, ==, 0);
        if ((process->known & (uint32_t)TB_SYSTEM_PROCESS_NAME) == 0)
        {
            TB_TEST_EXPECT_STRING(process->name, ==, "");
        }
        else
        {
            TB_TEST_EXPECT_STRING(process->name, !=, "");
            named++;
        }
        if ((process->known & (uint32_t)TB_SYSTEM_PROCESS_PARENT) == 0)
        {
            TB_TEST_EXPECT_UINT(process->parent_id, ==, 0);
        }
        if ((process->known & (uint32_t)TB_SYSTEM_PROCESS_MEMORY) == 0)
        {
            TB_TEST_EXPECT_UINT(process->resident_bytes, ==, 0);
        }
        if ((process->known & (uint32_t)TB_SYSTEM_PROCESS_TIMES) == 0)
        {
            TB_TEST_EXPECT_UINT(process->user_nanoseconds, ==, 0);
            TB_TEST_EXPECT_UINT(process->system_nanoseconds, ==, 0);
        }
        /* The first entry with this id is this one. */
        TB_TEST_EXPECT_POINTER(find_process(count, process->id), ==, process);
    }
    /* Systems name the processes they list, whatever else they refuse. */
    TB_TEST_EXPECT_UINT(named, >=, 2);
}

TB_TEST(platform_system, a_list_of_processes_that_does_not_fit_is_not_written)
{
    tb_system_process one[1] = {
        {.id = UINT64_MAX, .parent_id = 7, .known = UINT32_MAX, .name = "untouched"}};
    size_t counted = 0;
    size_t count = 0;

    /* With no room, the call counts. */
    TB_TEST_EXPECT_UINT(tb_system_list_processes(NULL, 0, &counted), ==,
                        TB_SYSTEM_BUFFER_TOO_SMALL);
    TB_TEST_EXPECT_UINT(counted, >=, 2);
    /* With room for one of several, it says how many there are and leaves
     * the room alone. */
    TB_TEST_EXPECT_UINT(tb_system_list_processes(one, 1, &count), ==, TB_SYSTEM_BUFFER_TOO_SMALL);
    TB_TEST_EXPECT_UINT(count, >=, 2);
    TB_TEST_EXPECT_UINT(one[0].id, ==, UINT64_MAX);
    TB_TEST_EXPECT_UINT(one[0].parent_id, ==, 7);
    TB_TEST_EXPECT_HEX(one[0].known, ==, UINT32_MAX);
    TB_TEST_EXPECT_STRING(one[0].name, ==, "untouched");
}

/* ---------------------------------------------------------------------------
 * The operating system.
 * ------------------------------------------------------------------------- */

static bool text_is_terminated(const char *text)
{
    for (size_t index = 0; index < TB_SYSTEM_OS_TEXT_CAPACITY; index++)
    {
        if (text[index] == '\0')
        {
            return true;
        }
    }
    return false;
}

/* The three systems the engine runs on each have a name and say their
 * version, whose first number is not zero: Windows 10, macOS 11 and Linux 3
 * are older than any that runs this. Whatever the structure held is
 * replaced. */
TB_TEST(platform_system, the_operating_system_has_a_name_and_a_version)
{
    tb_system_os os = {.name = "junk", .version = "junk", .distribution = "junk", .major = 99};

    TB_TEST_REQUIRE_UINT(tb_system_get_os(&os), ==, TB_SYSTEM_OK);
    TB_TEST_REQUIRE(text_is_terminated(os.name));
    TB_TEST_REQUIRE(text_is_terminated(os.version));
    TB_TEST_REQUIRE(text_is_terminated(os.distribution));
    TB_TEST_CONTEXT("\"%s\" \"%s\" (%u.%u.%u) \"%s\"", os.name, os.version, (unsigned)os.major,
                    (unsigned)os.minor, (unsigned)os.patch, os.distribution);
    TB_TEST_EXPECT_STRING(os.name, !=, "");
    TB_TEST_EXPECT_STRING(os.name, !=, "junk");
    TB_TEST_EXPECT_STRING(os.version, !=, "");
    TB_TEST_EXPECT_STRING(os.version, !=, "junk");
    TB_TEST_EXPECT_STRING(os.distribution, !=, "junk");
    TB_TEST_EXPECT_UINT(os.major, >=, 3);
    TB_TEST_EXPECT_UINT(os.major, !=, 99);
    /* The text begins with the first number. */
    TB_TEST_EXPECT(os.version[0] >= '0' && os.version[0] <= '9');
}

TB_TEST(platform_system, the_system_started_before_now)
{
    uint64_t uptime = 0;

    TB_TEST_REQUIRE_UINT(tb_system_get_uptime(&uptime), ==, TB_SYSTEM_OK);
    TB_TEST_EXPECT_UINT(uptime, >, 0);
}

/* ---------------------------------------------------------------------------
 * Contracts.
 * ------------------------------------------------------------------------- */

#define READER_COUNT 8

typedef struct readings
{
    tb_system_result memory;
    tb_system_result usage;
    tb_system_result times;
    tb_system_result each_times;
    tb_system_result processes;
    tb_system_result os;
    tb_system_result uptime;
    size_t processor_count;
    size_t process_count;
} readings;

static void read_everything(void *argument)
{
    readings *const self = (readings *)argument;
    tb_system_memory memory = {0};
    tb_system_process_usage usage = {0};
    tb_system_processor_times times = {0};
    tb_system_os os = TB_ZERO;
    uint64_t uptime = 0;

    self->memory = tb_system_get_memory(&memory);
    self->usage = tb_system_get_process_usage(&usage);
    self->times = tb_system_get_processor_times(&times);
    self->each_times = tb_system_list_processor_times(NULL, 0, &self->processor_count);
    self->processes = tb_system_list_processes(NULL, 0, &self->process_count);
    self->os = tb_system_get_os(&os);
    self->uptime = tb_system_get_uptime(&uptime);
}

/* Nothing is kept between calls, so every function answers several threads
 * at once. */
TB_TEST(platform_system, every_reading_is_given_to_several_threads_at_once)
{
    readings all[READER_COUNT] = TB_ZERO;
    tb_thread threads[READER_COUNT] = TB_ZERO;

    for (size_t index = 0; index < READER_COUNT; index++)
    {
        tb_thread_create(&threads[index], read_everything, &all[index]);
    }
    for (size_t index = 0; index < READER_COUNT; index++)
    {
        tb_thread_join(&threads[index]);
    }
    for (size_t index = 0; index < READER_COUNT; index++)
    {
        TB_TEST_CONTEXT("thread %zu", index);
        TB_TEST_EXPECT_UINT(all[index].memory, ==, TB_SYSTEM_OK);
        TB_TEST_EXPECT_UINT(all[index].usage, ==, TB_SYSTEM_OK);
        TB_TEST_EXPECT_UINT(all[index].times, ==, TB_SYSTEM_OK);
        TB_TEST_EXPECT_UINT(all[index].each_times, ==, TB_SYSTEM_BUFFER_TOO_SMALL);
        TB_TEST_EXPECT_UINT(all[index].processes, ==, TB_SYSTEM_BUFFER_TOO_SMALL);
        TB_TEST_EXPECT_UINT(all[index].os, ==, TB_SYSTEM_OK);
        TB_TEST_EXPECT_UINT(all[index].uptime, ==, TB_SYSTEM_OK);
        TB_TEST_EXPECT_UINT(all[index].processor_count, ==, all[0].processor_count);
        TB_TEST_EXPECT_UINT(all[index].process_count, >=, 2);
    }
}

static void read_memory_into_null(void *context)
{
    (void)context;
    (void)tb_system_get_memory(NULL);
}

static void read_usage_into_null(void *context)
{
    (void)context;
    (void)tb_system_get_process_usage(NULL);
}

static void read_times_into_null(void *context)
{
    (void)context;
    (void)tb_system_get_processor_times(NULL);
}

static void list_times_into_null(void *context)
{
    size_t count = 0;

    (void)context;
    (void)tb_system_list_processor_times(NULL, 1, &count);
}

static void list_times_without_a_count(void *context)
{
    (void)context;
    (void)tb_system_list_processor_times(NULL, 0, NULL);
}

static void list_processes_into_null(void *context)
{
    size_t count = 0;

    (void)context;
    (void)tb_system_list_processes(NULL, 1, &count);
}

static void list_processes_without_a_count(void *context)
{
    (void)context;
    (void)tb_system_list_processes(NULL, 0, NULL);
}

static void read_os_into_null(void *context)
{
    (void)context;
    (void)tb_system_get_os(NULL);
}

static void read_uptime_into_null(void *context)
{
    (void)context;
    (void)tb_system_get_uptime(NULL);
}

TB_TEST(platform_system, a_reading_with_nowhere_to_go_violates_the_contract)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("the platform adapter was built without assertions");
    }
    TB_TEST_EXPECT_TRAP(read_memory_into_null, NULL, "memory != NULL");
    TB_TEST_EXPECT_TRAP(read_usage_into_null, NULL, "usage != NULL");
    TB_TEST_EXPECT_TRAP(read_times_into_null, NULL, "times != NULL");
    TB_TEST_EXPECT_TRAP(list_times_into_null, NULL, "times != NULL");
    TB_TEST_EXPECT_TRAP(list_times_without_a_count, NULL, "count != NULL");
    TB_TEST_EXPECT_TRAP(list_processes_into_null, NULL, "processes != NULL");
    TB_TEST_EXPECT_TRAP(list_processes_without_a_count, NULL, "count != NULL");
    TB_TEST_EXPECT_TRAP(read_os_into_null, NULL, "os != NULL");
    TB_TEST_EXPECT_TRAP(read_uptime_into_null, NULL, "nanoseconds != NULL");
}
