/* What the adapters of badger/system.h do with text and numbers, apart from
 * the systems that the text and numbers come from: fitting a process's
 * name, which is bytes and need not be text, into UTF-8; turning each
 * system's units of time into nanoseconds; reading a version; and reading
 * what a Linux kernel writes under /proc, and a distribution in
 * /etc/os-release. All of it is standard C, so these cases describe
 * machines and processes nobody has on a desk, on every platform. */
#include "platform/linux/system_proc.h"
#include "platform/shared/system_text.h"

#include "badger/str.h"

#include "badger/test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * Names.
 * ------------------------------------------------------------------------- */

/* A byte that a correct copy never writes. */
#define UNTOUCHED ((char)0x7E)

#define NAME_BUFFER_SIZE 32

typedef struct name_case
{
    const char *bytes;
    size_t length;
    size_t capacity;
    const char *kept;
} name_case;

/* "é" is two bytes, "€" three, and the badger four. */
static const name_case name_cases[] = {
    {"badger", 6, 32, "badger"},
    {"badger", 6, 7, "badger"},
    {"badger", 6, 4, "bad"},
    {"badger", 6, 1, ""},
    {"badger", 3, 32, "bad"},
    {"", 0, 32, ""},
    /* The system's name ends at its first NUL, whatever length it has room for. */
    {"ab\0cd", 5, 32, "ab"},
    /* Text is kept as it is, and cut between characters. */
    {"caf\xC3\xA9", 5, 32, "caf\xC3\xA9"},
    {"caf\xC3\xA9", 5, 6, "caf\xC3\xA9"},
    {"caf\xC3\xA9", 5, 5, "caf"},
    {"a\xE2\x82\xACz", 5, 32, "a\xE2\x82\xACz"},
    {"a\xE2\x82\xACz", 5, 4, "a"},
    {"\xF0\x9F\xA6\xA1", 4, 5, "\xF0\x9F\xA6\xA1"},
    {"\xF0\x9F\xA6\xA1", 4, 4, ""},
    /* A byte that begins no character, and one that continues none. */
    {"a\xFFz", 3, 32, "a?z"},
    {"\x80", 1, 32, "?"},
    {"a\xBF\xBFz", 4, 32, "a??z"},
    /* A character that stops short, at the end and in the middle. */
    {"ab\xE2\x82", 4, 32, "ab??"},
    {"\xC3", 1, 32, "?"},
    {"\xE2\x82z", 3, 32, "??z"},
    /* Forms that UTF-8 forbids: longer than needed, a surrogate, and past
     * the last code point. */
    {"\xC0\xAF", 2, 32, "??"},
    {"\xE0\x80\xAF", 3, 32, "???"},
    {"\xED\xA0\x80", 3, 32, "???"},
    {"\xF4\x90\x80\x80", 4, 32, "????"},
    {"\xF5\x80\x80\x80", 4, 32, "????"},
    /* The first and the last of each length are text. */
    {"\xC2\x80", 2, 32, "\xC2\x80"},
    {"\xE0\xA0\x80", 3, 32, "\xE0\xA0\x80"},
    {"\xED\x9F\xBF", 3, 32, "\xED\x9F\xBF"},
    {"\xEF\xBF\xBF", 3, 32, "\xEF\xBF\xBF"},
    {"\xF0\x90\x80\x80", 4, 32, "\xF0\x90\x80\x80"},
    {"\xF4\x8F\xBF\xBF", 4, 32, "\xF4\x8F\xBF\xBF"},
    /* A name is one line of text: a process may put anything in its own. */
    {"a\nb\tc\x7F"
     "d\x1B",
     8, 32, "a?b?c?d?"},
    /* A replacement that does not fit is left out, as a character is. */
    {"ab\xFF", 3, 3, "ab"},
};

TB_TEST(platform_system_text, a_name_is_fitted_as_text_and_cut_between_characters)
{
    for (size_t row = 0; row < TB_TEST_COUNT_OF(name_cases); row++)
    {
        const name_case *const item = &name_cases[row];
        const size_t kept_length = tb_str_length(item->kept);
        char buffer[NAME_BUFFER_SIZE] = {0};
        size_t written = 0;

        for (size_t index = 0; index < NAME_BUFFER_SIZE; index++)
        {
            buffer[index] = UNTOUCHED;
        }
        TB_TEST_CONTEXT("row %zu, capacity %zu", row, item->capacity);
        written = tb_native_system_copy_text(buffer, item->capacity, item->bytes, item->length);
        TB_TEST_EXPECT_UINT(written, ==, kept_length);
        TB_TEST_REQUIRE_UINT(written, <, item->capacity);
        TB_TEST_EXPECT_UINT((unsigned char)buffer[written], ==, 0);
        TB_TEST_EXPECT_BYTES(buffer, item->kept, kept_length);
        /* Nothing is written beyond the room that was given. */
        for (size_t index = item->capacity; index < NAME_BUFFER_SIZE; index++)
        {
            TB_TEST_EXPECT_UINT((unsigned char)buffer[index], ==, (unsigned char)UNTOUCHED);
        }
    }
}

TB_TEST(platform_system_text, no_bytes_make_an_empty_name)
{
    char buffer[4] = {UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED};

    TB_TEST_EXPECT_UINT(tb_native_system_copy_text(buffer, sizeof(buffer), NULL, 0), ==, 0);
    TB_TEST_EXPECT_STRING(buffer, ==, "");
}

/* ---------------------------------------------------------------------------
 * Units.
 * ------------------------------------------------------------------------- */

#define NANOSECONDS_PER_SECOND UINT64_C(1000000000)

TB_TEST(platform_system_text, a_count_is_scaled_without_overflow_on_the_way)
{
    /* Linux's ticks, a hundred to the second. */
    TB_TEST_EXPECT_UINT(tb_native_system_scale(0, NANOSECONDS_PER_SECOND, 100), ==, 0);
    TB_TEST_EXPECT_UINT(tb_native_system_scale(1, NANOSECONDS_PER_SECOND, 100), ==, 10000000);
    TB_TEST_EXPECT_UINT(tb_native_system_scale(250, NANOSECONDS_PER_SECOND, 100), ==,
                        UINT64_C(2500000000));
    /* A count whose product with a second's nanoseconds is past 64 bits,
     * and whose answer is not: 3170 years of processor time. */
    TB_TEST_EXPECT_UINT(
        tb_native_system_scale(UINT64_C(1000000000000), NANOSECONDS_PER_SECOND, 100), ==,
        UINT64_C(10000000000000000000));
    /* Apple silicon's clock: 125 nanoseconds to three units, rounded down. */
    TB_TEST_EXPECT_UINT(tb_native_system_scale(1, 125, 3), ==, 41);
    TB_TEST_EXPECT_UINT(tb_native_system_scale(3, 125, 3), ==, 125);
    TB_TEST_EXPECT_UINT(tb_native_system_scale(UINT64_C(3000000000001), 125, 3), ==,
                        UINT64_C(125000000000041));
    /* Windows' units of 100 nanoseconds, and kilobytes. */
    TB_TEST_EXPECT_UINT(tb_native_system_scale(7, 100, 1), ==, 700);
    TB_TEST_EXPECT_UINT(tb_native_system_scale(16314508, 1024, 1), ==, UINT64_C(16706056192));
    TB_TEST_EXPECT_UINT(tb_native_system_scale(UINT64_MAX, 1, 1), ==, UINT64_MAX);
    TB_TEST_EXPECT_UINT(tb_native_system_scale(UINT64_MAX, 0, 7), ==, 0);
}

/* An answer that does not fit is the largest there is, not a small number
 * that looks like a reading. */
TB_TEST(platform_system_text, a_scaled_count_that_is_too_large_is_the_largest)
{
    TB_TEST_EXPECT_UINT(tb_native_system_scale(UINT64_MAX, 2, 1), ==, UINT64_MAX);
    TB_TEST_EXPECT_UINT(tb_native_system_scale(UINT64_MAX, 1024, 1), ==, UINT64_MAX);
    TB_TEST_EXPECT_UINT(
        tb_native_system_scale(UINT64_C(5000000000000000000), NANOSECONDS_PER_SECOND, 100), ==,
        UINT64_MAX);
    /* The largest that fits, and one more. */
    TB_TEST_EXPECT_UINT(tb_native_system_scale(UINT64_MAX / 2, 2, 1), ==, UINT64_MAX - 1);
    TB_TEST_EXPECT_UINT(tb_native_system_scale(UINT64_MAX / 2 + 1, 2, 1), ==, UINT64_MAX);
}

/* ---------------------------------------------------------------------------
 * Versions.
 * ------------------------------------------------------------------------- */

typedef struct version_case
{
    const char *text;
    uint32_t numbers[3];
} version_case;

static const version_case version_cases[] = {
    {"6.8.0-45-generic", {6, 8, 0}},
    {"6.11.11-valve27-1-neptune-611", {6, 11, 11}},
    {"14.5", {14, 5, 0}},
    {"15.1.1", {15, 1, 1}},
    {"10.0.26100", {10, 0, 26100}},
    {"5", {5, 0, 0}},
    {"1.2.3.4", {1, 2, 3}},
    {"", {0, 0, 0}},
    {"v1.2", {0, 0, 0}},
    {"7.x", {7, 0, 0}},
    {"3..4", {3, 0, 0}},
    {"2.", {2, 0, 0}},
    /* A number past 32 bits is the largest, and the next is still read. */
    {"4294967295.1", {UINT32_MAX, 1, 0}},
    {"4294967296.1", {UINT32_MAX, 1, 0}},
    {"99999999999999999999999999.2.3", {UINT32_MAX, 2, 3}},
};

TB_TEST(platform_system_text, a_version_begins_with_up_to_three_numbers)
{
    for (size_t row = 0; row < TB_TEST_COUNT_OF(version_cases); row++)
    {
        uint32_t numbers[3] = {77, 77, 77};

        TB_TEST_CONTEXT("\"%s\"", version_cases[row].text);
        tb_native_system_parse_version(version_cases[row].text, numbers);
        TB_TEST_EXPECT_UINT(numbers[0], ==, version_cases[row].numbers[0]);
        TB_TEST_EXPECT_UINT(numbers[1], ==, version_cases[row].numbers[1]);
        TB_TEST_EXPECT_UINT(numbers[2], ==, version_cases[row].numbers[2]);
    }
}

TB_TEST(platform_system_text, numbers_are_written_with_dots_between_them)
{
    const uint64_t windows[3] = {10, 0, 26100};
    const uint64_t largest[2] = {UINT64_MAX, 0};
    char text[48] = {0};

    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, sizeof(text), windows, 3), ==, 10);
    TB_TEST_EXPECT_STRING(text, ==, "10.0.26100");
    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, sizeof(text), windows, 1), ==, 2);
    TB_TEST_EXPECT_STRING(text, ==, "10");
    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, sizeof(text), windows, 0), ==, 0);
    TB_TEST_EXPECT_STRING(text, ==, "");
    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, sizeof(text), NULL, 0), ==, 0);
    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, sizeof(text), largest, 2), ==, 22);
    TB_TEST_EXPECT_STRING(text, ==, "18446744073709551615.0");
}

/* A number that does not fit is left out whole, with its dot: part of a
 * number is another number. */
TB_TEST(platform_system_text, numbers_that_do_not_fit_are_left_out_whole)
{
    const uint64_t windows[3] = {10, 0, 26100};
    char text[16] = {0};

    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, 11, windows, 3), ==, 10);
    TB_TEST_EXPECT_STRING(text, ==, "10.0.26100");
    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, 10, windows, 3), ==, 4);
    TB_TEST_EXPECT_STRING(text, ==, "10.0");
    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, 5, windows, 3), ==, 4);
    TB_TEST_EXPECT_STRING(text, ==, "10.0");
    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, 4, windows, 3), ==, 2);
    TB_TEST_EXPECT_STRING(text, ==, "10");
    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, 2, windows, 3), ==, 0);
    TB_TEST_EXPECT_STRING(text, ==, "");
    TB_TEST_EXPECT_UINT(tb_native_system_format_numbers(text, 1, windows, 3), ==, 0);
    TB_TEST_EXPECT_STRING(text, ==, "");
}

/* ---------------------------------------------------------------------------
 * /proc/stat.
 * ------------------------------------------------------------------------- */

/* The kernel's ticks in a second on the machines the engine runs on. */
#define TICKS_PER_SECOND UINT64_C(100)

/* A tick of that length, in nanoseconds. */
#define TICK UINT64_C(10000000)

static bool parse_cpu_times(const char *text, tb_system_processor_times *total,
                            tb_system_processor_times *each, size_t capacity, size_t *count)
{
    return tb_linux_proc_parse_cpu_times(text, tb_str_length(text), TICKS_PER_SECOND, total, each,
                                         capacity, count);
}

/* A machine of two processors, as a kernel of today writes it: user, nice,
 * system, idle, iowait, irq, softirq, steal, guest and guest_nice, then
 * lines about other things. */
static const char two_processors[] = "cpu  100 20 30 400 50 6 7 8 9 10\n"
                                     "cpu0 60 10 20 300 40 3 4 5 6 7\n"
                                     "cpu1 40 10 10 100 10 3 3 3 3 3\n"
                                     "intr 12345 0 0 17 cpu9 1 2 3 4\n"
                                     "ctxt 999\n"
                                     "btime 1700000000\n";

TB_TEST(platform_system_text, the_kernels_kinds_of_work_are_sorted_into_three)
{
    tb_system_processor_times total = {0};
    tb_system_processor_times each[4] = {{0}};
    size_t count = 0;

    TB_TEST_REQUIRE(parse_cpu_times(two_processors, &total, each, 4, &count));
    /* user and nice; system, irq and softirq; idle and iowait. What a
     * hypervisor took, and what guests ran, is in none: the kernel has
     * counted the guests' time as the user's already. */
    TB_TEST_EXPECT_UINT(total.user_nanoseconds, ==, 120 * TICK);
    TB_TEST_EXPECT_UINT(total.system_nanoseconds, ==, 43 * TICK);
    TB_TEST_EXPECT_UINT(total.idle_nanoseconds, ==, 450 * TICK);
    TB_TEST_REQUIRE_UINT(count, ==, 2);
    TB_TEST_EXPECT_UINT(each[0].user_nanoseconds, ==, 70 * TICK);
    TB_TEST_EXPECT_UINT(each[0].system_nanoseconds, ==, 27 * TICK);
    TB_TEST_EXPECT_UINT(each[0].idle_nanoseconds, ==, 340 * TICK);
    TB_TEST_EXPECT_UINT(each[1].user_nanoseconds, ==, 50 * TICK);
    TB_TEST_EXPECT_UINT(each[1].system_nanoseconds, ==, 16 * TICK);
    TB_TEST_EXPECT_UINT(each[1].idle_nanoseconds, ==, 110 * TICK);
    /* The lines after the processors' are not theirs, whatever they hold. */
    TB_TEST_EXPECT_UINT(each[2].user_nanoseconds, ==, 0);
}

TB_TEST(platform_system_text, processors_are_counted_past_the_room_for_them)
{
    tb_system_processor_times each[2] = {{0}, {.user_nanoseconds = 5}};
    size_t count = 0;

    TB_TEST_REQUIRE(parse_cpu_times(two_processors, NULL, each, 1, &count));
    TB_TEST_EXPECT_UINT(count, ==, 2);
    TB_TEST_EXPECT_UINT(each[0].user_nanoseconds, ==, 70 * TICK);
    TB_TEST_EXPECT_UINT(each[1].user_nanoseconds, ==, 5);
    count = 0;
    TB_TEST_REQUIRE(parse_cpu_times(two_processors, NULL, NULL, 0, &count));
    TB_TEST_EXPECT_UINT(count, ==, 2);
}

/* A processor that is offline has no line: the list is of those that are
 * online, in the kernel's order, whatever their numbers. */
TB_TEST(platform_system_text, a_processor_that_is_offline_is_not_listed)
{
    tb_system_processor_times each[4] = {{0}};
    size_t count = 0;

    TB_TEST_REQUIRE(parse_cpu_times("cpu  9 0 9 9 0 0 0 0 0 0\n"
                                    "cpu0 1 0 1 1 0 0 0 0 0 0\n"
                                    "cpu2 3 0 3 3 0 0 0 0 0 0\n"
                                    "cpu117 5 0 5 5 0 0 0 0 0 0\n",
                                    NULL, each, 4, &count));
    TB_TEST_REQUIRE_UINT(count, ==, 3);
    TB_TEST_EXPECT_UINT(each[0].user_nanoseconds, ==, 1 * TICK);
    TB_TEST_EXPECT_UINT(each[1].user_nanoseconds, ==, 3 * TICK);
    TB_TEST_EXPECT_UINT(each[2].user_nanoseconds, ==, 5 * TICK);
}

/* The first kernels wrote four numbers, and each later one added some. */
TB_TEST(platform_system_text, a_kernel_that_writes_fewer_kinds_of_work_is_read)
{
    tb_system_processor_times total = {0};
    tb_system_processor_times each[1] = {{0}};
    size_t count = 0;

    TB_TEST_REQUIRE(parse_cpu_times("cpu  1 2 3 4\ncpu0 1 2 3 4\n", &total, each, 1, &count));
    TB_TEST_EXPECT_UINT(count, ==, 1);
    TB_TEST_EXPECT_UINT(total.user_nanoseconds, ==, 3 * TICK);
    TB_TEST_EXPECT_UINT(total.system_nanoseconds, ==, 3 * TICK);
    TB_TEST_EXPECT_UINT(total.idle_nanoseconds, ==, 4 * TICK);
    TB_TEST_REQUIRE(parse_cpu_times("cpu  1 2 3 4 5\n", &total, NULL, 0, &count));
    TB_TEST_EXPECT_UINT(count, ==, 0);
    TB_TEST_EXPECT_UINT(total.idle_nanoseconds, ==, 9 * TICK);
}

TB_TEST(platform_system_text, ticks_are_as_long_as_the_kernel_says)
{
    tb_system_processor_times total = {0};
    size_t count = 0;

    TB_TEST_REQUIRE(
        tb_linux_proc_parse_cpu_times("cpu  7 0 0 0\n", 13, 1000, &total, NULL, 0, &count));
    TB_TEST_EXPECT_UINT(total.user_nanoseconds, ==, 7000000);
    /* A count past 64 bits, and a sum past it, are the largest there is. */
    TB_TEST_REQUIRE(parse_cpu_times("cpu  99999999999999999999 0 0 0\n", &total, NULL, 0, &count));
    TB_TEST_EXPECT_UINT(total.user_nanoseconds, ==, UINT64_MAX);
    TB_TEST_REQUIRE(parse_cpu_times("cpu  18446744073709551615 1 0 0\n", &total, NULL, 0, &count));
    TB_TEST_EXPECT_UINT(total.user_nanoseconds, ==, UINT64_MAX);
}

TB_TEST(platform_system_text, text_that_is_not_the_processors_lines_is_refused)
{
    static const char *const refused[] = {
        "",
        "\n",
        "intr 1 2 3 4\n",
        /* No line for all of them together. */
        "cpu0 1 2 3 4\n",
        /* Too few numbers, in the first line and in a later one. */
        "cpu  1 2 3\n",
        "cpu  1 2 3 4\ncpu0 1 2\n",
        "cpu  a b c d\n",
        /* A line that the end of a buffer cut. */
        "cpu  1 2 3 4",
        "cpu  1 2 3 4\ncpu0 1 2 3 4",
        /* A processor with no number. */
        "cpu  1 2 3 4\ncpux 1 2 3 4\n",
    };

    for (size_t row = 0; row < TB_TEST_COUNT_OF(refused); row++)
    {
        tb_system_processor_times total = {0};
        size_t count = 0;

        TB_TEST_CONTEXT("row %zu", row);
        TB_TEST_EXPECT(!parse_cpu_times(refused[row], &total, NULL, 0, &count));
    }
}

/* ---------------------------------------------------------------------------
 * /proc/meminfo and /proc/<id>/status.
 * ------------------------------------------------------------------------- */

static const char meminfo[] = "MemTotal:       16314508 kB\n"
                              "MemFree:          812340 kB\n"
                              "MemAvailable:    9876544 kB\n"
                              "Buffers:          204800 kB\n"
                              "Cached:          7340032 kB\n"
                              "SwapCached:            12 kB\n"
                              "HugePages_Total:       0\n";

static bool find_kilobytes(const char *text, const char *key, uint64_t *bytes)
{
    return tb_linux_proc_find_kilobytes(text, tb_str_length(text), key, bytes);
}

TB_TEST(platform_system_text, a_size_is_found_by_the_name_that_begins_its_line)
{
    uint64_t bytes = 0;

    TB_TEST_REQUIRE(find_kilobytes(meminfo, "MemTotal", &bytes));
    TB_TEST_EXPECT_UINT(bytes, ==, UINT64_C(16314508) * 1024);
    TB_TEST_REQUIRE(find_kilobytes(meminfo, "MemAvailable", &bytes));
    TB_TEST_EXPECT_UINT(bytes, ==, UINT64_C(9876544) * 1024);
    /* "Cached" is the line that begins with it, not "SwapCached". */
    TB_TEST_REQUIRE(find_kilobytes(meminfo, "Cached", &bytes));
    TB_TEST_EXPECT_UINT(bytes, ==, UINT64_C(7340032) * 1024);
    TB_TEST_REQUIRE(find_kilobytes(meminfo, "SwapCached", &bytes));
    TB_TEST_EXPECT_UINT(bytes, ==, 12 * 1024);
    /* A count with no unit is read as the others are: the caller asks for
     * sizes. */
    TB_TEST_REQUIRE(find_kilobytes(meminfo, "HugePages_Total", &bytes));
    TB_TEST_EXPECT_UINT(bytes, ==, 0);
    /* /proc/<id>/status separates with a tab. */
    TB_TEST_REQUIRE(
        find_kilobytes("Name:\tbadger\nVmHWM:\t   5204 kB\nVmRSS:\t   4100 kB\n", "VmRSS", &bytes));
    TB_TEST_EXPECT_UINT(bytes, ==, 4100 * 1024);
    TB_TEST_REQUIRE(find_kilobytes("VmRSS:\t18446744073709551615 kB\n", "VmRSS", &bytes));
    TB_TEST_EXPECT_UINT(bytes, ==, UINT64_MAX);
}

TB_TEST(platform_system_text, a_size_that_is_not_there_leaves_the_answer_alone)
{
    static const struct
    {
        const char *text;
        const char *key;
    } absent[] = {
        {"", "MemTotal"},
        {meminfo, "MemShared"},
        /* Part of a name is not the name. */
        {meminfo, "Mem"},
        {meminfo, "MemTota"},
        {meminfo, "emTotal"},
        /* A name with no number. */
        {"MemTotal:\n", "MemTotal"},
        {"MemTotal: lots kB\n", "MemTotal"},
        {"Name:\tbadger\n", "Name"},
        /* A line that the end of a buffer cut may have lost digits. */
        {"MemFree: 5 kB\nMemTotal:       163", "MemTotal"},
    };

    for (size_t row = 0; row < TB_TEST_COUNT_OF(absent); row++)
    {
        uint64_t bytes = 77;

        TB_TEST_CONTEXT("row %zu", row);
        TB_TEST_EXPECT(!find_kilobytes(absent[row].text, absent[row].key, &bytes));
        TB_TEST_EXPECT_UINT(bytes, ==, 77);
    }
}

static bool parse_memory(const char *text, uint64_t *total, uint64_t *available)
{
    return tb_linux_proc_parse_memory(text, tb_str_length(text), total, available);
}

TB_TEST(platform_system_text, memory_is_the_total_and_what_the_kernel_calls_available)
{
    uint64_t total = 0;
    uint64_t available = 0;

    TB_TEST_REQUIRE(parse_memory(meminfo, &total, &available));
    TB_TEST_EXPECT_UINT(total, ==, UINT64_C(16314508) * 1024);
    TB_TEST_EXPECT_UINT(available, ==, UINT64_C(9876544) * 1024);
}

/* Kernels before 3.14 do not estimate it. What is free, and what the kernel
 * holds only to save reading it again, stands for it there. */
TB_TEST(platform_system_text, an_old_kernels_available_memory_is_what_it_can_free)
{
    uint64_t total = 0;
    uint64_t available = 0;

    TB_TEST_REQUIRE(parse_memory("MemTotal: 1000 kB\nMemFree: 100 kB\nBuffers: 20 kB\n"
                                 "Cached: 300 kB\nSwapCached: 5 kB\n",
                                 &total, &available));
    TB_TEST_EXPECT_UINT(total, ==, 1000 * 1024);
    TB_TEST_EXPECT_UINT(available, ==, 420 * 1024);
    TB_TEST_REQUIRE(parse_memory("MemTotal: 1000 kB\nMemFree: 100 kB\n", &total, &available));
    TB_TEST_EXPECT_UINT(available, ==, 100 * 1024);
}

TB_TEST(platform_system_text, available_memory_is_never_more_than_the_total)
{
    uint64_t total = 0;
    uint64_t available = 0;

    TB_TEST_REQUIRE(parse_memory("MemTotal: 1000 kB\nMemAvailable: 1200 kB\n", &total, &available));
    TB_TEST_EXPECT_UINT(available, ==, 1000 * 1024);
    TB_TEST_REQUIRE(
        parse_memory("MemTotal: 1000 kB\nMemFree: 900 kB\nCached: 900 kB\n", &total, &available));
    TB_TEST_EXPECT_UINT(available, ==, 1000 * 1024);
}

TB_TEST(platform_system_text, memory_without_a_total_or_anything_free_is_refused)
{
    uint64_t total = 77;
    uint64_t available = 77;

    TB_TEST_EXPECT(!parse_memory("", &total, &available));
    TB_TEST_EXPECT(!parse_memory("MemFree: 100 kB\nMemAvailable: 100 kB\n", &total, &available));
    TB_TEST_EXPECT(!parse_memory("MemTotal: 1000 kB\nCached: 300 kB\n", &total, &available));
    TB_TEST_EXPECT_UINT(total, ==, 77);
    TB_TEST_EXPECT_UINT(available, ==, 77);
}

/* ---------------------------------------------------------------------------
 * /proc/<id>/stat.
 * ------------------------------------------------------------------------- */

/* The fields after a process's name, from the third, its state, on: the
 * parent is 1000, the times are 25 and 7 ticks, it started 987654 ticks
 * after the system, and it holds 321 pages. Others are negative, as the
 * kernel writes a terminal's foreground group and a priority. */
#define AFTER_NAME                                                                                 \
    " S 1000 5 6 7 -1 4194304 10 11 12 13 25 7 16 17 -20 0 1 0 987654 23 321 "                     \
    "18446744073709551615 26 27\n"

static bool parse_stat(const char *text, tb_linux_process_stat *stat)
{
    return tb_linux_proc_parse_process_stat(text, tb_str_length(text), stat);
}

static void expect_name(const tb_linux_process_stat *stat, const char *name)
{
    TB_TEST_REQUIRE_UINT(stat->name_length, ==, tb_str_length(name));
    TB_TEST_EXPECT_BYTES(stat->name, name, stat->name_length);
}

TB_TEST(platform_system_text, a_process_is_read_from_its_line)
{
    tb_linux_process_stat stat = {0};

    TB_TEST_REQUIRE(parse_stat("1234 (bash)" AFTER_NAME, &stat));
    TB_TEST_EXPECT_UINT(stat.id, ==, 1234);
    expect_name(&stat, "bash");
    TB_TEST_EXPECT_UINT(stat.parent_id, ==, 1000);
    TB_TEST_EXPECT_UINT(stat.user_ticks, ==, 25);
    TB_TEST_EXPECT_UINT(stat.system_ticks, ==, 7);
    TB_TEST_EXPECT_UINT(stat.start_ticks, ==, 987654);
    TB_TEST_EXPECT_UINT(stat.resident_pages, ==, 321);
}

/* A process names itself, and may put in its name what the line is made
 * of: spaces, parentheses, a newline, even the look of the fields that
 * follow. The name ends at the last parenthesis of the line, since nothing
 * after the name has one. */
TB_TEST(platform_system_text, a_processs_name_may_hold_spaces_and_parentheses)
{
    static const struct
    {
        const char *text;
        uint64_t id;
        const char *name;
    } rows[] = {
        {"77 (tmux: server)" AFTER_NAME, 77, "tmux: server"},
        {"78 (Web Content (2))" AFTER_NAME, 78, "Web Content (2)"},
        {"79 ((sd-pam))" AFTER_NAME, 79, "(sd-pam)"},
        {"80 (a) S 99 (b)" AFTER_NAME, 80, "a) S 99 (b"},
        {"81 ())))" AFTER_NAME, 81, ")))"},
        {"82 (two\nlines)" AFTER_NAME, 82, "two\nlines"},
        {"83 ()" AFTER_NAME, 83, ""},
        {"84 (caf\xC3\xA9 \xFF)" AFTER_NAME, 84, "caf\xC3\xA9 \xFF"},
        {"85 (kworker/u64:3-events_unbound)" AFTER_NAME, 85, "kworker/u64:3-events_unbound"},
    };

    for (size_t row = 0; row < TB_TEST_COUNT_OF(rows); row++)
    {
        tb_linux_process_stat stat = {0};

        TB_TEST_CONTEXT("row %zu", row);
        TB_TEST_REQUIRE(parse_stat(rows[row].text, &stat));
        TB_TEST_EXPECT_UINT(stat.id, ==, rows[row].id);
        expect_name(&stat, rows[row].name);
        /* The fields are counted from the end of the name, wherever it is. */
        TB_TEST_EXPECT_UINT(stat.parent_id, ==, 1000);
        TB_TEST_EXPECT_UINT(stat.user_ticks, ==, 25);
        TB_TEST_EXPECT_UINT(stat.system_ticks, ==, 7);
        TB_TEST_EXPECT_UINT(stat.start_ticks, ==, 987654);
        TB_TEST_EXPECT_UINT(stat.resident_pages, ==, 321);
    }
}

/* The first process has no parent, and a kernel thread holds no pages. */
TB_TEST(platform_system_text, a_process_without_a_parent_or_memory_is_read)
{
    tb_linux_process_stat stat = {0};

    TB_TEST_REQUIRE(
        parse_stat("1 (systemd) S 0 1 1 0 -1 4194560 1 2 3 4 0 0 0 0 20 0 1 0 0 0 0 1 2\n", &stat));
    TB_TEST_EXPECT_UINT(stat.id, ==, 1);
    TB_TEST_EXPECT_UINT(stat.parent_id, ==, 0);
    TB_TEST_EXPECT_UINT(stat.start_ticks, ==, 0);
    TB_TEST_EXPECT_UINT(stat.resident_pages, ==, 0);
    /* The line may end at the last field that is read. */
    TB_TEST_REQUIRE(
        parse_stat("2 (k) S 0 1 1 0 -1 4194560 1 2 3 4 5 6 0 0 20 0 1 0 7 0 8\n", &stat));
    TB_TEST_EXPECT_UINT(stat.resident_pages, ==, 8);
}

TB_TEST(platform_system_text, text_that_is_not_a_processs_line_is_refused)
{
    static const char *const refused[] = {
        "",
        "bash",
        "(bash)" AFTER_NAME,
        "1234 bash" AFTER_NAME,
        "1234 (bash" AFTER_NAME,
        "1234(bash)" AFTER_NAME,
        /* Fields that are missing, and one that is not a number. */
        "1234 (bash)",
        "1234 (bash) S 1000 5 6 7 -1\n",
        "1234 (bash) S parent 5 6 7 -1 4194304 10 11 12 13 25 7 16 17 -20 0 1 0 987654 23 321 2\n",
        "1234 (bash) S 1000 5 6 7 -1 4194304 10 11 12 13 25 7 16 17 -20 0 1 0 987654 23 -1 2\n",
        /* The last field that is read, cut by the end of a buffer. */
        "1234 (bash) S 1000 5 6 7 -1 4194304 10 11 12 13 25 7 16 17 -20 0 1 0 987654 23 32",
        /* Two spaces where one separates. */
        "1234 (bash)  S 1000 5 6 7 -1 4194304 10 11 12 13 25 7 16 17 -20 0 1 0 987654 23 321 2\n",
    };

    for (size_t row = 0; row < TB_TEST_COUNT_OF(refused); row++)
    {
        tb_linux_process_stat stat = {0};

        TB_TEST_CONTEXT("row %zu", row);
        TB_TEST_EXPECT(!parse_stat(refused[row], &stat));
    }
}

TB_TEST(platform_system_text, a_directory_of_proc_is_a_process_when_its_name_is_a_number)
{
    uint64_t id = 77;

    TB_TEST_REQUIRE(tb_linux_proc_parse_id("1", &id));
    TB_TEST_EXPECT_UINT(id, ==, 1);
    TB_TEST_REQUIRE(tb_linux_proc_parse_id("4194304", &id));
    TB_TEST_EXPECT_UINT(id, ==, 4194304);
    TB_TEST_REQUIRE(tb_linux_proc_parse_id("18446744073709551615", &id));
    TB_TEST_EXPECT_UINT(id, ==, UINT64_MAX);
    id = 77;
    TB_TEST_EXPECT(!tb_linux_proc_parse_id("", &id));
    TB_TEST_EXPECT(!tb_linux_proc_parse_id("self", &id));
    TB_TEST_EXPECT(!tb_linux_proc_parse_id("12a", &id));
    TB_TEST_EXPECT(!tb_linux_proc_parse_id("a12", &id));
    TB_TEST_EXPECT(!tb_linux_proc_parse_id("-1", &id));
    TB_TEST_EXPECT(!tb_linux_proc_parse_id("1 ", &id));
    TB_TEST_EXPECT(!tb_linux_proc_parse_id("18446744073709551616", &id));
    TB_TEST_EXPECT_UINT(id, ==, 77);
}

/* ---------------------------------------------------------------------------
 * /etc/os-release.
 * ------------------------------------------------------------------------- */

static const char ubuntu[] = "PRETTY_NAME=\"Ubuntu 24.04.1 LTS\"\n"
                             "NAME=\"Ubuntu\"\n"
                             "VERSION_ID=\"24.04\"\n"
                             "VERSION=\"24.04.1 LTS (Noble Numbat)\"\n"
                             "ID=ubuntu\n"
                             "# NOTE=\"a comment\"\n"
                             "HOME_URL=\"https://www.ubuntu.com/\"\n";

#define VALUE_SIZE 64

static bool find_os_release(const char *text, const char *key, char *value, size_t capacity)
{
    return tb_linux_proc_find_os_release(text, tb_str_length(text), key, value, capacity);
}

TB_TEST(platform_system_text, a_distribution_names_itself_in_os_release)
{
    char value[VALUE_SIZE] = "junk";

    TB_TEST_REQUIRE(find_os_release(ubuntu, "PRETTY_NAME", value, sizeof(value)));
    TB_TEST_EXPECT_STRING(value, ==, "Ubuntu 24.04.1 LTS");
    /* "NAME" is the line that begins with it, not "PRETTY_NAME"; and
     * "VERSION" is not "VERSION_ID". */
    TB_TEST_REQUIRE(find_os_release(ubuntu, "NAME", value, sizeof(value)));
    TB_TEST_EXPECT_STRING(value, ==, "Ubuntu");
    TB_TEST_REQUIRE(find_os_release(ubuntu, "VERSION", value, sizeof(value)));
    TB_TEST_EXPECT_STRING(value, ==, "24.04.1 LTS (Noble Numbat)");
    TB_TEST_REQUIRE(find_os_release(ubuntu, "ID", value, sizeof(value)));
    TB_TEST_EXPECT_STRING(value, ==, "ubuntu");
}

/* The file is read as a shell would read assignments: a value is bare, in
 * single quotes, or in double quotes with backslashes. */
TB_TEST(platform_system_text, a_value_of_os_release_is_read_without_its_quotes)
{
    static const struct
    {
        const char *text;
        const char *value;
    } rows[] = {
        {"NAME=Fedora\n", "Fedora"},
        {"NAME='Arch Linux'\n", "Arch Linux"},
        {"NAME=\"SteamOS\"\n", "SteamOS"},
        {"NAME=\"A \\\"quoted\\\" \\\\ name \\$HOME\"\n", "A \"quoted\" \\ name $HOME"},
        {"NAME='it is \"so\"'\n", "it is \"so\""},
        /* A file written on Windows, and one with no newline at its end. */
        {"NAME=Fedora\r\n", "Fedora"},
        {"NAME=Fedora  \n", "Fedora"},
        {"NAME=Fedora", "Fedora"},
        {"NAME=\"Fedora", "Fedora"},
        {"ID=x\nNAME=Fedora\nNAME=Second\n", "Fedora"},
        /* What is not text is not given as text. */
        {"NAME=\"caf\xC3\xA9 \xFF\"\n", "caf\xC3\xA9 ?"},
        {"NAME=\"tab\there\"\n", "tab?here"},
    };

    for (size_t row = 0; row < TB_TEST_COUNT_OF(rows); row++)
    {
        char value[VALUE_SIZE] = "junk";

        TB_TEST_CONTEXT("row %zu", row);
        TB_TEST_REQUIRE(find_os_release(rows[row].text, "NAME", value, sizeof(value)));
        TB_TEST_EXPECT_STRING(value, ==, rows[row].value);
    }
}

TB_TEST(platform_system_text, a_value_that_is_too_long_is_cut_between_characters)
{
    char value[VALUE_SIZE] = "junk";

    TB_TEST_REQUIRE(find_os_release("NAME=\"caf\xC3\xA9 au lait\"\n", "NAME", value, 5));
    TB_TEST_EXPECT_STRING(value, ==, "caf");
    TB_TEST_REQUIRE(find_os_release("NAME=\"caf\xC3\xA9 au lait\"\n", "NAME", value, 8));
    TB_TEST_EXPECT_STRING(value, ==, "caf\xC3\xA9 a");
}

TB_TEST(platform_system_text, a_name_that_os_release_does_not_give_is_empty)
{
    static const struct
    {
        const char *text;
        const char *key;
    } absent[] = {
        {"", "NAME"},
        {ubuntu, "BUILD_ID"},
        {ubuntu, "NOTE"},
        {ubuntu, "PRETTY"},
        {ubuntu, "RETTY_NAME"},
        {"NAME=\n", "NAME"},
        {"NAME=\"\"\n", "NAME"},
        {"NAME=''\n", "NAME"},
        {"NAME\n", "NAME"},
        {" NAME=indented\n", "NAME"},
    };

    for (size_t row = 0; row < TB_TEST_COUNT_OF(absent); row++)
    {
        char value[VALUE_SIZE] = "junk";

        TB_TEST_CONTEXT("row %zu", row);
        TB_TEST_EXPECT(!find_os_release(absent[row].text, absent[row].key, value, sizeof(value)));
        TB_TEST_EXPECT_STRING(value, ==, "");
    }
}
