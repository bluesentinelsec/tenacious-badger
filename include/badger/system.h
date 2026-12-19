/** @file system.h
 * @brief What the machine offers the process, and what runs on it: its
 * processors and how busy they are, its memory, its processes, the operating
 * system, and what the process itself uses. Implementations are
 * build-selected.
 *
 * **Every function here is a primitive** (the primitive layer): it asks the
 * system one thing, reports what the system said, and keeps nothing. None
 * decides what a number means: a load, a share of memory, a process that
 * uses too much and what to do about it are the caller's to make of its
 * readings. This header has no productivity layer. A system monitor, and
 * the bound a service puts on its own use, are built from these functions by
 * the program that wants them.
 *
 * | To learn | Call |
 * | --- | --- |
 * | The processors the process may use | tb_system_get_processors() |
 * | Which processors those are | tb_system_list_processors() |
 * | How busy the machine's processors are | tb_system_get_processor_times() |
 * | How busy each of them is | tb_system_list_processor_times() |
 * | The machine's memory | tb_system_get_memory() |
 * | What this process uses | tb_system_get_process_usage() |
 * | The processes that run | tb_system_list_processes() |
 * | The operating system | tb_system_get_os() |
 * | How long the system has run | tb_system_get_uptime() |
 *
 * A function that fills a caller's array takes the array's capacity and says
 * how many entries there are. An array that is too small is
 * #TB_SYSTEM_BUFFER_TOO_SMALL, and nothing is written to it.
 *
 * @par Threading
 * Every function of this header is thread-safe.
 */
#ifndef TB_SYSTEM_H
#define TB_SYSTEM_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What a call of this interface came to. */
typedef enum tb_system_result
{
    TB_SYSTEM_OK, /**< Success. */
    /** The caller's array cannot hold the answer. Nothing was written to
     * it, and the count says how many entries there are. */
    TB_SYSTEM_BUFFER_TOO_SMALL,
    /** This system does not say: a file of the kernel's that is not there,
     * a function that this version of the system lacks. The caller goes
     * without; asking again gets the same answer. */
    TB_SYSTEM_UNAVAILABLE,
    /** The system refused this process the whole answer, as a sandbox may.
     * One process whose details are refused is not this: it is listed, and
     * tb_system_process::known says what is missing. */
    TB_SYSTEM_ACCESS,
    /** The system ran out of memory, or of another resource such as file
     * handles, while answering. */
    TB_SYSTEM_NO_MEMORY,
    /** The system reported a failure that no other result names. */
    TB_SYSTEM_OS_ERROR
} tb_system_result;

/** @brief Name a result, for a log or a message: "buffer too small".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_system_result_name(tb_system_result result);

/**
 * @brief The processors that the process may run on.
 *
 * The counts describe what the process may use, not what the machine has: a
 * process that the system restricts to some processors counts only those.
 *
 * A *logical processor* is what the system schedules a thread on. A *core*
 * is the hardware that runs it, and may present two or more logical
 * processors that share it. Some machines have cores of several kinds, fast
 * ones and slower, more efficient ones; the *performance cores* are those of
 * the fastest kind.
 *
 * @code
 * tb_system_processors processors = {0};
 *
 * tb_system_get_processors(&processors);
 * // Windows laptop, 8 fast cores of two threads and 16 efficient cores:
 * //   logical_count 32, core_count 24, performance_core_count 8
 * // Steam Deck, 4 cores of two threads:
 * //   logical_count 8, core_count 4, performance_core_count 4
 * @endcode
 */
typedef struct tb_system_processors
{
    /** Logical processors the process may run on; at least 1. */
    size_t logical_count;
    /** Cores that have at least one of those logical processors; from 1 to
     * `logical_count`. Equal to `logical_count` where the system does not say
     * which logical processors share a core. */
    size_t core_count;
    /** Cores of the fastest kind among them; from 1 to `core_count`. Equal to
     * `core_count` where every core is of one kind, and where the system does
     * not say. `core_count` less this is the number of slower cores. */
    size_t performance_core_count;
} tb_system_processors;

/**
 * @brief Count the processors that the process may run on.
 *
 * A primitive. The system is asked on every call, because the answer can
 * change while the process runs: a processor can be taken offline, and the
 * process can be restricted to fewer. A call costs system calls, and on
 * Linux reads of several small files, so read it once where it is needed and
 * keep the answer.
 *
 * A limit on processor time, such as the quota a container may be given, is
 * not a limit on processors and is not counted.
 *
 * @param[out] processors Required non-null; receives the counts.
 * @par Errors A system that cannot be asked ends the process with a
 * diagnostic.
 * @par Ownership No allocations are left behind and nothing is kept.
 * @par Threading Thread-safe.
 */
TB_API void tb_system_get_processors(tb_system_processors *processors);

/**
 * @brief One logical processor that the process may run on.
 *
 * A processor has no number of the system's here. It is known by its place in
 * the list that tb_system_list_processors() gives, and that place is what a
 * thread is confined by (tb_thread_options::processors). The engine's numbers
 * hide what each system numbers differently: Windows names a processor by a
 * group and a place in it, and a process may span groups.
 */
typedef struct tb_system_processor
{
    /** The core it is part of, counted from zero over the cores that the
     * process may use, in the order the list first reaches them. Two
     * processors that share a core have the same number. Every processor is
     * a core by itself where the system does not say which share one. */
    size_t core;
    /** Whether its core is of the fastest kind. Every processor is, where
     * the cores are all alike and where the system does not say. */
    bool is_performance;
} tb_system_processor;

/**
 * @brief List the logical processors that the process may run on.
 *
 * A primitive. The list agrees with tb_system_get_processors(), asked at the
 * same moment: as many entries as `logical_count`, as many distinct cores as
 * `core_count`, and as many distinct cores of the fastest kind as
 * `performance_core_count`, except where the system does not say which
 * processor is of which kind. That is so on macOS, whose processors cannot
 * be confined either (see tb_thread_can_be_confined()).
 *
 * Like the counts, the list can change while the process runs.
 *
 * @code
 * tb_system_processor list[256] = {{0}};
 * size_t count = 0;
 *
 * if (tb_system_list_processors(list, 256, &count) != TB_SYSTEM_OK)
 * {
 *     return; // More than 256 of them: count says how many.
 * }
 * // The first logical processor of each fast core:
 * size_t next_core = 0;
 * for (size_t index = 0; index < count; index++)
 * {
 *     if (list[index].core == next_core)
 *     {
 *         next_core++;
 *         if (list[index].is_performance) { use(index); }
 *     }
 * }
 * @endcode
 *
 * @param[out] processors Receives the entries; required non-null unless
 * `capacity` is 0. Unchanged on failure.
 * @param capacity Entries that `processors` has room for; 0 to only count.
 * @param[out] count Required non-null. Receives how many processors there
 * are, on success and when the array is too small.
 * @return #TB_SYSTEM_OK, or #TB_SYSTEM_BUFFER_TOO_SMALL when there are more
 * processors than `capacity`, which is what a call that only counts returns.
 * @par Errors A system that cannot be asked ends the process with a
 * diagnostic, as in tb_system_get_processors().
 * @par Ownership No allocations are left behind and nothing is kept.
 * @par Threading Thread-safe.
 */
TB_API tb_system_result tb_system_list_processors(tb_system_processor *processors, size_t capacity,
                                                  size_t *count);

/**
 * @brief How long processors have spent on each kind of work since the
 * system started, in nanoseconds.
 *
 * These are counters. One reading says little; the difference of two says
 * what the processors did between them:
 *
 * @code
 * tb_system_processor_times before = {0};
 * tb_system_processor_times after = {0};
 *
 * tb_system_get_processor_times(&before);
 * // ... a second later ...
 * tb_system_get_processor_times(&after);
 * const uint64_t busy = (after.user_nanoseconds - before.user_nanoseconds) +
 *                       (after.system_nanoseconds - before.system_nanoseconds);
 * uint64_t idle = 0;
 * if (after.idle_nanoseconds > before.idle_nanoseconds)
 * {
 *     idle = after.idle_nanoseconds - before.idle_nanoseconds;
 * }
 * // The load is busy / (busy + idle), when busy + idle is not zero.
 * @endcode
 *
 * The systems count in steps of their own: Windows in 100 nanoseconds,
 * updated about every 16 milliseconds; Linux and macOS in ticks of 10
 * milliseconds. Two readings taken closer together than a step may be equal.
 *
 * A counter does not go backwards, with two exceptions, so a caller takes a
 * difference only of a later reading that is not less:
 *
 * - Windows estimates the idle time and corrects its estimate. A reading
 *   of `idle_nanoseconds` may be behind one taken a moment earlier, by a
 *   quarter of a second on a busy machine of 32 processors.
 * - macOS keeps each counter as a 32-bit count of ticks, which starts again
 *   from zero after 497 days of one kind of work on one processor.
 */
typedef struct tb_system_processor_times
{
    /** Running programs' own code, at any priority. */
    uint64_t user_nanoseconds;
    /** Running the system's code: what programs asked of the kernel, and
     * the handling of interrupts. */
    uint64_t system_nanoseconds;
    /** Doing nothing, the time spent waiting for a disk included. */
    uint64_t idle_nanoseconds;
} tb_system_processor_times;

/**
 * @brief Read how long all the machine's processors together have spent on
 * each kind of work.
 *
 * A primitive: it gives counters, and the load is the caller's arithmetic
 * (see tb_system_processor_times). The times are of the whole machine, not
 * only of the processors this process may use, and are the sums over its
 * processors: a second on a machine of eight processors adds eight seconds
 * across the three counters. Time that a hypervisor gave to another guest
 * is in none of them.
 *
 * @param[out] times Required non-null; receives the counters. Unchanged on
 * failure.
 * @return #TB_SYSTEM_OK; #TB_SYSTEM_UNAVAILABLE where the system does not
 * say, as on Linux without `/proc`; #TB_SYSTEM_ACCESS where it refuses;
 * #TB_SYSTEM_NO_MEMORY; or #TB_SYSTEM_OS_ERROR.
 * @par Ownership No allocations are left behind and nothing is kept.
 * @par Threading Thread-safe.
 */
TB_API tb_system_result tb_system_get_processor_times(tb_system_processor_times *times);

/**
 * @brief Read how long each of the machine's logical processors has spent
 * on each kind of work.
 *
 * A primitive, as tb_system_get_processor_times() is. The entries are the
 * logical processors of the machine that are online, in the system's order
 * of them. They are not the list of tb_system_list_processors(), which holds
 * only the processors this process may use, in the engine's order: there
 * are at least as many entries here, and exactly as many where nothing
 * confines the process. A processor keeps its place from one call to the
 * next for as long as no processor goes online or offline.
 *
 * @param[out] times Receives one entry for each processor; required
 * non-null unless `capacity` is 0. Unchanged on failure.
 * @param capacity Entries that `times` has room for; 0 to only count.
 * @param[out] count Required non-null. Receives how many processors there
 * are, on success and when the array is too small; unchanged on any other
 * failure.
 * @return #TB_SYSTEM_OK; #TB_SYSTEM_BUFFER_TOO_SMALL when there are more
 * processors than `capacity`, which is what a call that only counts returns;
 * #TB_SYSTEM_UNAVAILABLE where the system does not say for each processor,
 * as on Windows when `ntdll.dll` lacks the function, while
 * tb_system_get_processor_times() still gives the total;
 * #TB_SYSTEM_ACCESS; #TB_SYSTEM_NO_MEMORY; or #TB_SYSTEM_OS_ERROR.
 * @par Ownership No allocations are left behind and nothing is kept.
 * @par Threading Thread-safe.
 */
TB_API tb_system_result tb_system_list_processor_times(tb_system_processor_times *times,
                                                       size_t capacity, size_t *count);

/** @brief The machine's physical memory, in bytes. */
typedef struct tb_system_memory
{
    /** The physical memory that the system manages. Less than what is
     * installed, by what the firmware and the hardware keep. */
    uint64_t total_bytes;
    /** What programs can still be given without the system writing other
     * programs' memory to disk: memory that is free, and memory that holds
     * what the system can drop or read again, such as its cache of files.
     * Never more than `total_bytes`. */
    uint64_t available_bytes;
} tb_system_memory;

/**
 * @brief Read how much physical memory the machine has, and how much of it
 * is available.
 *
 * A primitive. The numbers are of the machine. A limit that a container
 * puts on the memory of its processes is not counted, as a limit on
 * processor time is not by tb_system_get_processors().
 *
 * @param[out] memory Required non-null; receives the sizes. Unchanged on
 * failure.
 * @return #TB_SYSTEM_OK; #TB_SYSTEM_UNAVAILABLE where the system does not
 * say, as on Linux without `/proc`; #TB_SYSTEM_ACCESS;
 * #TB_SYSTEM_NO_MEMORY; or #TB_SYSTEM_OS_ERROR.
 * @par Ownership No allocations are left behind and nothing is kept.
 * @par Threading Thread-safe.
 */
TB_API tb_system_result tb_system_get_memory(tb_system_memory *memory);

/** @brief What this process uses of the machine, and for how long it has. */
typedef struct tb_system_process_usage
{
    /** The system's number for this process: its tb_system_process::id in
     * the list of tb_system_list_processes(). */
    uint64_t id;
    /** The physical memory the process holds now, in bytes: its working
     * set on Windows, its resident set on Linux and macOS. Memory that it
     * shares with other processes is counted in each of them. */
    uint64_t resident_bytes;
    /** The most `resident_bytes` has been since the process started. Never
     * less than `resident_bytes` read by the same call. */
    uint64_t peak_resident_bytes;
    /** Processor time that the process's threads have spent in its own
     * code, in nanoseconds, summed over them, ended threads included. */
    uint64_t user_nanoseconds;
    /** Processor time that the system has spent on the process's behalf,
     * in nanoseconds. */
    uint64_t system_nanoseconds;
    /** How long ago the process started, in nanoseconds. On Windows and
     * macOS it is the difference of two times of day, so it jumps when the
     * clock is set; on Linux it is counted in ticks of 10 milliseconds. To
     * time something, use tb_platform_clock_nanoseconds(). */
    uint64_t running_nanoseconds;
} tb_system_process_usage;

/**
 * @brief Read what this process uses: its memory, its processor time, and
 * how long it has run.
 *
 * A primitive. It is what a service that bounds its own use reads: the
 * bound, and what to do when it is passed, are the service's. Processor
 * time is a counter, as tb_system_processor_times is: the difference of
 * two readings, over the time between them, is how many processors the
 * process kept busy.
 *
 * @param[out] usage Required non-null; receives the readings. Unchanged on
 * failure.
 * @return #TB_SYSTEM_OK; #TB_SYSTEM_UNAVAILABLE where the system does not
 * say, as on Linux without `/proc`; #TB_SYSTEM_ACCESS;
 * #TB_SYSTEM_NO_MEMORY; or #TB_SYSTEM_OS_ERROR.
 * @par Ownership No allocations are left behind and nothing is kept.
 * @par Threading Thread-safe.
 */
TB_API tb_system_result tb_system_get_process_usage(tb_system_process_usage *usage);

/** @brief Bytes of a tb_system_process's name, its NUL included. */
#define TB_SYSTEM_PROCESS_NAME_CAPACITY 128

/** @brief The facts of a tb_system_process that the system may withhold;
 * tb_system_process::known has a bit for each one it gave. */
typedef enum tb_system_process_facts
{
    TB_SYSTEM_PROCESS_NAME = 1,   /**< `name`, which is then not empty. */
    TB_SYSTEM_PROCESS_PARENT = 2, /**< `parent_id`. */
    TB_SYSTEM_PROCESS_MEMORY = 4, /**< `resident_bytes`. */
    TB_SYSTEM_PROCESS_TIMES = 8   /**< `user_nanoseconds` and `system_nanoseconds`. */
} tb_system_process_facts;

/**
 * @brief One process that runs on the machine.
 *
 * A system does not tell every process everything about every other. What
 * it withheld is zero, or an empty name, and its bit of `known` is clear: a
 * zero whose bit is set is a zero the system reported.
 */
typedef struct tb_system_process
{
    /** The system's number for the process. It names the process only
     * while the process lives: the system gives the number to another
     * afterwards. */
    uint64_t id;
    /** The `id` of the process that started it; 0 for a process that has
     * none. On Windows the parent may have ended, and its number may be
     * another process's by now. */
    uint64_t parent_id;
    /** The physical memory it holds, in bytes, as
     * tb_system_process_usage::resident_bytes. */
    uint64_t resident_bytes;
    /** Processor time spent in its own code, in nanoseconds. */
    uint64_t user_nanoseconds;
    /** Processor time the system spent on its behalf, in nanoseconds. */
    uint64_t system_nanoseconds;
    /** Which of the fields above and below the system gave: a combination
     * of #tb_system_process_facts. `id` is always known. */
    uint32_t known;
    /** The name of its program, without a directory: UTF-8, NUL-terminated.
     * A name that is too long is cut between characters, and a byte that is
     * not text is given as `?`. Linux keeps 15 bytes of a name, and macOS
     * 32, or 16 of a process whose details it refuses. Empty when the
     * system gave no name, or the process has given itself none. */
    char name[TB_SYSTEM_PROCESS_NAME_CAPACITY];
} tb_system_process;

/**
 * @brief List the processes that run on the machine.
 *
 * A primitive: every process the system shows this one, in the system's
 * order, unsorted and unfiltered. The list is of one moment. A process that
 * ends while its details are read is left out, and one that starts after
 * the moment is not in it.
 *
 * **A process whose details are refused is still listed.** Systems guard
 * the processes of other users and of the system itself: Windows refuses
 * the memory and the times of protected processes, and macOS those of
 * every process of another user, unless this process has the privilege.
 * Such an entry has its `id`, and whatever else was given; `known` says
 * which. That is never a failure of the call.
 *
 * What a system hides altogether is not listed, and cannot be: a Linux
 * whose `/proc` is mounted to hide other users' processes shows this
 * process only its user's.
 *
 * @code
 * tb_system_process list[1024] = {{0}};
 * size_t count = 0;
 *
 * if (tb_system_list_processes(list, 1024, &count) == TB_SYSTEM_OK)
 * {
 *     for (size_t index = 0; index < count; index++)
 *     {
 *         if ((list[index].known & TB_SYSTEM_PROCESS_MEMORY) != 0) { show(&list[index]); }
 *     }
 * }
 * @endcode
 *
 * Processes come and go, so a count is of a moment that has passed. A
 * caller that counts first gives the next call more room than the count,
 * and asks again while the result is #TB_SYSTEM_BUFFER_TOO_SMALL.
 *
 * A call asks the system about each process in turn: several system calls
 * for each, and on Linux the reading of a file. Call it as often as a
 * person reads a screen, not in a loop that waits for something.
 *
 * @param[out] processes Receives one entry for each process; required
 * non-null unless `capacity` is 0. Unchanged on failure.
 * @param capacity Entries that `processes` has room for; 0 to only count.
 * @param[out] count Required non-null. Receives how many entries were
 * written, on success; how many processes there were, when the array is too
 * small; unchanged on any other failure.
 * @return #TB_SYSTEM_OK; #TB_SYSTEM_BUFFER_TOO_SMALL when there are more
 * processes than `capacity`, which is what a call that only counts returns;
 * #TB_SYSTEM_UNAVAILABLE where the system does not say, as on Linux without
 * `/proc`; #TB_SYSTEM_ACCESS where it refuses the list itself;
 * #TB_SYSTEM_NO_MEMORY; or #TB_SYSTEM_OS_ERROR.
 * @par Ownership No allocations are left behind and nothing is kept.
 * @par Threading Thread-safe.
 */
TB_API tb_system_result tb_system_list_processes(tb_system_process *processes, size_t capacity,
                                                 size_t *count);

/** @brief Bytes of each text of a tb_system_os, its NUL included. */
#define TB_SYSTEM_OS_TEXT_CAPACITY 128

/**
 * @brief The operating system the process runs on.
 *
 * | System | `name` | `version` | `major`.`minor`.`patch` | `distribution` |
 * | --- | --- | --- | --- | --- |
 * | Windows 11 | `Windows` | `10.0.26100` | 10.0.26100 | empty |
 * | macOS | `macOS` | `14.5` | 14.5.0 | empty |
 * | Ubuntu | `Linux` | `6.8.0-45-generic` | 6.8.0 | `Ubuntu 24.04.1 LTS` |
 *
 * Every text is UTF-8 and NUL-terminated, and one that is too long is cut
 * between characters.
 */
typedef struct tb_system_os
{
    /** The system's family, the same for every version of it: `Windows`,
     * `macOS` or `Linux`. Never empty. */
    char name[TB_SYSTEM_OS_TEXT_CAPACITY];
    /** The version as the system writes it. On Windows the kernel's
     * version and build, in which Windows 11 is 10.0 with a build of 22000
     * or more; on macOS the product's version; on Linux the kernel's
     * release. Empty where the system would not say. */
    char version[TB_SYSTEM_OS_TEXT_CAPACITY];
    /** On Linux, the distribution as `/etc/os-release` names it for
     * people (its `PRETTY_NAME`, else its `NAME`). Empty where that file
     * is not there, and on Windows and macOS. */
    char distribution[TB_SYSTEM_OS_TEXT_CAPACITY];
    /** The first number of `version`; 0 where it has none. */
    uint32_t major;
    /** The second number of `version`; 0 where it has none. */
    uint32_t minor;
    /** The third number of `version`: the build on Windows; 0 where it has
     * none. */
    uint32_t patch;
} tb_system_os;

/**
 * @brief Read the operating system's name and version.
 *
 * A primitive. It reports the system that runs the process, not the one the
 * program was built for: a Windows program run by Wine or Proton is told
 * the Windows that they present. On Windows the version is the kernel's
 * own (`RtlGetVersion`), which does not depend on what the program's
 * manifest declares.
 *
 * To choose a code path, ask for the capability and not for the version: a
 * version says what a system was, not what it can do.
 *
 * @param[out] os Required non-null; receives the texts and the numbers.
 * Unchanged on failure.
 * @return #TB_SYSTEM_OK, also when the version or the distribution is
 * empty because the system would not say; or #TB_SYSTEM_OS_ERROR.
 * @par Ownership No allocations are left behind and nothing is kept.
 * @par Threading Thread-safe.
 */
TB_API tb_system_result tb_system_get_os(tb_system_os *os);

/**
 * @brief Read how long ago the system started, in nanoseconds.
 *
 * A primitive. The time a machine spent asleep is counted. On Windows a
 * shutdown with fast startup is not a start: the count goes on from the
 * last restart. On macOS it is the difference of two times of day, so it
 * jumps when the clock is set. To time something, use
 * tb_platform_clock_nanoseconds().
 *
 * @param[out] nanoseconds Required non-null; receives the time. Unchanged
 * on failure.
 * @return #TB_SYSTEM_OK; #TB_SYSTEM_UNAVAILABLE where the system does not
 * say, as a Linux kernel without the clock that counts sleep does not; or
 * #TB_SYSTEM_OS_ERROR.
 * @par Ownership No allocations are left behind and nothing is kept.
 * @par Threading Thread-safe.
 */
TB_API tb_system_result tb_system_get_uptime(uint64_t *nanoseconds);

#endif
