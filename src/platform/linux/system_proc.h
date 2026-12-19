/* Private to the Linux adapter: what the kernel's files under /proc, and
 * /etc/os-release, say, read from their text apart from the calls that fetch
 * it, so that it can be tested with text that no machine on a desk writes,
 * on every platform. Nothing here touches the system.
 *
 * Every text is given with its length and need not be NUL-terminated. A file
 * may have been cut where its buffer ended: what is asked for is looked for
 * in the lines that are whole. */
#ifndef TB_LINUX_SYSTEM_PROC_H
#define TB_LINUX_SYSTEM_PROC_H

#include "badger/system.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Reads the lines of /proc/stat about processors, which are its first: the
 * line "cpu" for all of them together, then one line "cpuN" for each that is
 * online, in the kernel's order. The kernel counts in ticks, of which there
 * are `ticks_per_second`, not zero; the times are given in nanoseconds, as
 * badger/system.h sorts the kernel's kinds of work:
 *
 * - user: "user" and "nice";
 * - system: "system", "irq" and "softirq";
 * - idle: "idle" and "iowait", whose sum never goes backwards, though
 *   "iowait" alone may.
 *
 * `total` receives the first line, when it is not NULL. `each` receives the
 * others, at most `capacity` of them, and may be NULL when `capacity` is 0.
 * `count` receives how many "cpuN" lines there are, which may be more than
 * `capacity`.
 *
 * Returns false, with nothing to rely on in the outputs, when the text does
 * not begin with a "cpu" line, or one of those lines was cut or has fewer
 * than the four numbers that every kernel writes. `text` and `count` are
 * required non-null. */
bool tb_linux_proc_parse_cpu_times(const char *text, size_t length, uint64_t ticks_per_second,
                                   tb_system_processor_times *total,
                                   tb_system_processor_times *each, size_t capacity, size_t *count);

/* Finds the line of /proc/meminfo or /proc/<id>/status that begins with
 * `key` and a colon, as "MemTotal:       16314508 kB", and gives its number
 * in bytes: the kernel's "kB" is 1024 bytes. A size too large for 64 bits is
 * UINT64_MAX. Returns false, with `bytes` unchanged, when no whole line
 * begins so or the line has no number. `key` is NUL-terminated; all pointers
 * are required non-null. */
bool tb_linux_proc_find_kilobytes(const char *text, size_t length, const char *key,
                                  uint64_t *bytes);

/* Reads /proc/meminfo: the physical memory, and what of it is available.
 * Kernels before 3.14 do not write "MemAvailable", and there the sum of
 * "MemFree", "Buffers" and "Cached" stands for it. The available memory is
 * never given as more than the total. Returns false, with the outputs
 * unchanged, when the text has no "MemTotal", or neither "MemAvailable" nor
 * "MemFree". All pointers are required non-null. */
bool tb_linux_proc_parse_memory(const char *text, size_t length, uint64_t *total_bytes,
                                uint64_t *available_bytes);

/* What /proc/<id>/stat says about a process. */
typedef struct tb_linux_process_stat
{
    uint64_t id;
    uint64_t parent_id;
    uint64_t user_ticks;     /* Field 14, "utime". */
    uint64_t system_ticks;   /* Field 15, "stime". */
    uint64_t start_ticks;    /* Field 22, "starttime": ticks after the system started. */
    uint64_t resident_pages; /* Field 24, "rss". */
    /* The kernel's name for the process, field 2 without its parentheses:
     * bytes inside `text`, not terminated, and not necessarily text. */
    const char *name;
    size_t name_length;
} tb_linux_process_stat;

/* Reads /proc/<id>/stat. The name is between the first '(' and the last
 * ')': a process may name itself anything, spaces, parentheses and newlines
 * included, so the fields after it are counted from the last ')'. Returns
 * false, with nothing to rely on in `stat`, when the text is not such a
 * line as far as field 24. Both pointers are required non-null. */
bool tb_linux_proc_parse_process_stat(const char *text, size_t length, tb_linux_process_stat *stat);

/* Finds the assignment of `key` in the text of /etc/os-release, as
 * `PRETTY_NAME="Ubuntu 24.04.1 LTS"`, and copies its value into `value`, of
 * `capacity` bytes, as tb_native_system_copy_text() copies text. A value
 * may be bare, in single quotes, or in double quotes, where a backslash
 * keeps the character after it. Returns false, with `value` empty, when no
 * line assigns `key` or its value is empty. `key` is NUL-terminated; all
 * pointers are required non-null, and `capacity` is at least one. */
bool tb_linux_proc_find_os_release(const char *text, size_t length, const char *key, char *value,
                                   size_t capacity);

/* Whether `name`, which is NUL-terminated, is a process's directory under
 * /proc: decimal digits and nothing else, of a number that fits 64 bits,
 * which `id` receives. Both pointers are required non-null. */
bool tb_linux_proc_parse_id(const char *name, uint64_t *id);

#endif
