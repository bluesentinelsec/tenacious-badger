#include "tb_bench.h"

#include "native.h"
#include "tb_bench_memory.h"

#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/platform.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/system.h"
#include "badger/thread.h"

#include <inttypes.h>
#include <stdlib.h>

/* Times each case is run at least, when the command line does not say: a
 * case of the ordinary groups, and one of scale, whose runs take seconds. */
#define TB_BENCH_DEFAULT_REPEATS ((size_t)9)
#define TB_BENCH_SCALE_REPEATS ((size_t)3)

/* When the command line does not say how often, a group goes on past its
 * least runs until its cases have each this many samples, which is where a
 * 99th percentile stops being the slowest sample, or until the group has
 * run for this long. Fast cases get their percentiles; slow ones are not
 * made slower. */
#define TB_BENCH_SAMPLES_WANTED ((size_t)100)
#define TB_BENCH_GROUP_NANOSECONDS UINT64_C(100000000)

/* Most samples of a case that are kept, and so the most --repeats may ask. */
#define TB_BENCH_SAMPLES_MAX ((size_t)1000)

/* The size cases work at in quick mode: enough to run every line of a
 * benchmark, small enough that all of them finish at once in a Debug build. */
#define TB_BENCH_QUICK_SIZE ((size_t)200)
#define TB_BENCH_QUICK_BYTES UINT64_C(65536)

/* Most cases that tb_bench_measure() takes in one call. */
#define TB_BENCH_GROUP_CAPACITY ((size_t)8)

/* A case's share of the processors is reported once it has run this long in
 * all: the system counts processor time in ticks of about 16 ms. */
#define TB_BENCH_PROCESSOR_NANOSECONDS UINT64_C(200000000)

/* Rounds a comparison needs before the distance between them is a noise. */
#define TB_BENCH_NOISE_SAMPLES ((size_t)3)

#define TB_BENCH_NANOSECONDS_PER_SECOND 1e9
#define TB_BENCH_BYTES_PER_MEBIBYTE 1048576.0
#define TB_BENCH_PERCENT 100.0

/* The version of the records --json prints: raised when a field changes its
 * meaning, so that a saved baseline is not misread. */
#define TB_BENCH_RECORD_VERSION 1

/* tb_fmt_print() or tb_fmt_print_error(): where some output is to go. */
typedef size_t tb_bench_print(const char *format, ...);

typedef struct tb_bench_module
{
    const char *name;
    void (*function)(tb_bench *bench);
    bool is_scale; /* Left out of a run that names no module. */
} tb_bench_module;

static const tb_bench_module tb_bench_modules[] = {
    {"array", tb_bench_array, false},
    {"atom", tb_bench_atom, false},
    {"atomic", tb_bench_atomic, false},
    {"bit", tb_bench_bit, false},
    {"cli", tb_bench_cli, false},
    {"fmt", tb_bench_fmt, false},
    {"frame_memory", tb_bench_frame_memory, false},
    {"fs", tb_bench_fs, false},
    {"hash", tb_bench_hash, false},
    {"jobs", tb_bench_jobs, false},
    {"json", tb_bench_json, false},
    {"log", tb_bench_log, false},
    {"math", tb_bench_math, false},
    {"memory", tb_bench_memory, false},
    {"memory_debug", tb_bench_memory_debug, false},
    {"dsp", tb_bench_dsp, false},
    {"effect", tb_bench_effect, false},
    {"sequence", tb_bench_sequence, false},
    {"midi", tb_bench_midi, false},
    {"mixer", tb_bench_mixer, false},
    {"band", tb_bench_band, false},
    {"sound_graph", tb_bench_sound_graph, false},
    {"instrument", tb_bench_instrument, false},
    {"musicxml", tb_bench_musicxml, false},
    {"path", tb_bench_path, false},
    {"pool", tb_bench_pool, false},
    {"ring", tb_bench_ring, false},
    {"rng", tb_bench_rng, false},
    {"sort", tb_bench_sort, false},
    {"strings", tb_bench_strings, false},
    {"regex", tb_bench_regex, false},
    {"edit", tb_bench_edit, false},
    {"repl", tb_bench_repl, false},
    {"table", tb_bench_table, false},
    {"text", tb_bench_text, false},
    {"thread", tb_bench_thread, false},
    {"time", tb_bench_time, false},
    {"utf8", tb_bench_utf8, false},
    {"vm", tb_bench_vm, false},
    {"xml", tb_bench_xml, false},
    {"xp", tb_bench_xp, false},
    {"ap", tb_bench_ap, false},
    {"decimal", tb_bench_decimal, false},
    {"stream", tb_bench_stream, false},
    {"chacha20", tb_bench_chacha20, false},
    {"checksum", tb_bench_checksum, false},
    {"base64", tb_bench_base64, false},
    {"block_compression", tb_bench_block_compression, false},
    {"inflate", tb_bench_inflate, false},
    {"deflate", tb_bench_deflate, false},
    {"sha256", tb_bench_sha256, false},
    {"tar", tb_bench_tar, false},
    {"zip", tb_bench_zip, false},
    {"package", tb_bench_package, false},
    {"vfs", tb_bench_vfs, false},
    {"png", tb_bench_png, false},
    {"gui", tb_bench_gui, false},
    {"native", tb_bench_native, false},
    {"layers", tb_bench_layers, false},
    {"scale_sprites", tb_bench_scale_sprites, true},
    {"mesh_levels", tb_bench_mesh_levels, false},
    {"scale_draws", tb_bench_scale_draws, true},
    {"scale_registry", tb_bench_scale_registry, true},
    {"scale_json", tb_bench_scale_json, true},
    {"scale_stream", tb_bench_scale_stream, true},
    {"scale_vfs", tb_bench_scale_vfs, true},
    {"scale_jobs", tb_bench_scale_jobs, true},
    {"scale_sound", tb_bench_scale_sound, true},
};

#define TB_BENCH_MODULE_COUNT (sizeof(tb_bench_modules) / sizeof(tb_bench_modules[0]))

struct tb_bench
{
    bool is_wanted[TB_BENCH_MODULE_COUNT]; /* The modules named on the command line. */
    bool names_a_module;                   /* One was named. */
    bool runs_scale;                       /* --scale: those of scale, and no others. */
    bool is_quick;                         /* Every case once, at a small size. */
    bool prints_json;                      /* Records for a program, not a table. */
    bool tracks_memory;                    /* --memory: the heap's bytes are counted. */
    bool has_repeats;                      /* --repeats said how often. */
    size_t repeats;                        /* What it said. */
    size_t case_count;                     /* Cases measured so far. */
    bool has_printed_heading;              /* The table's heading is out. */
};

/* Sum of everything given to tb_bench_keep(). Printing it at the end is what
 * makes the results of the timed work needed. The threads of a case add to
 * it at the same time. */
static tb_platform_atomic_size tb_bench_kept = {0};

/* Which of a case's threads the calling thread is. */
static TB_THREAD_LOCAL size_t tb_bench_thread_index = 0;

/* The nanoseconds each run of each case of the group being measured took,
 * in the order they ran; one case's, sorted; and one case's beside the
 * reference's. One group is measured at a time, on the thread that runs
 * the benchmarks. */
static uint64_t tb_bench_samples[TB_BENCH_GROUP_CAPACITY][TB_BENCH_SAMPLES_MAX] = TB_ZERO;
static uint64_t tb_bench_sorted[TB_BENCH_SAMPLES_MAX] = {0};
static double tb_bench_ratios[TB_BENCH_SAMPLES_MAX] = {0};

/* ---------------------------------------------------------------------------
 * Measuring.
 * ------------------------------------------------------------------------- */

/* What the process had used at one moment: read before a run and after it,
 * outside the time that is measured. */
typedef struct tb_bench_reading
{
    uint64_t processor;            /* Processor time of every thread, in nanoseconds. */
    uint64_t allocations;          /* Blocks the engine has allocated. */
    tb_bench_memory_counts memory; /* Their bytes, in a run that counts them. */
} tb_bench_reading;

/* What one run of a case cost. */
typedef struct tb_bench_run
{
    uint64_t nanoseconds; /* From its start to its end, on the clock. */
    uint64_t processor;   /* Processor time of every thread meanwhile. */
    uint64_t allocations; /* Blocks allocated meanwhile. */
    uint64_t bytes;       /* Bytes asked of the heap meanwhile. */
    uint64_t heap_peak;   /* The most bytes live at one time, above those live before. */
    int64_t heap_kept;    /* Bytes live after, less those live before. */
} tb_bench_run;

/* What the runs of a case cost together. */
typedef struct tb_bench_tally
{
    uint64_t nanoseconds; /* Of every run. */
    uint64_t processor;   /* Of every run. */
    tb_bench_run last;    /* The last run, which is the warmest. */
    uint64_t heap_peak;   /* The greatest of the runs'. */
} tb_bench_tally;

static void tb_bench_read(tb_bench_reading *reading)
{
    reading->processor = tb_bench_native_processor_nanoseconds();
    tb_bench_memory_read(&reading->memory);
    reading->allocations = tb_memory_allocations_made();
}

/* What a run cost, from the readings around it. */
static void tb_bench_account(tb_bench_run *run, const tb_bench_reading *before,
                             const tb_bench_reading *after)
{
    run->processor = after->processor - before->processor;
    run->allocations = after->allocations - before->allocations;
    run->bytes = after->memory.allocated_bytes - before->memory.allocated_bytes;
    run->heap_peak = after->memory.peak_bytes - before->memory.live_bytes;
    run->heap_kept = (int64_t)after->memory.live_bytes - (int64_t)before->memory.live_bytes;
}

/* The threads of a case that runs on several. They gather at a gate, so
 * that starting them is not timed and none runs before the others can. */
typedef struct tb_bench_team
{
    const tb_bench_case *measured;
    tb_mutex lock;         /* Guards the fields below. */
    tb_condition changed;  /* Woken when one of them changes. */
    size_t ready_count;    /* Threads waiting at the gate. */
    size_t finished_count; /* Threads whose run has ended. */
    bool is_open;          /* The threads may run. */
} tb_bench_team;

typedef struct tb_bench_member
{
    tb_bench_team *team;
    size_t number; /* 0 for the first thread of the team. */
    tb_thread thread;
} tb_bench_member;

static void tb_bench_run_member(void *argument)
{
    const tb_bench_member *const member = (const tb_bench_member *)argument;
    tb_bench_team *const team = member->team;

    tb_bench_thread_index = member->number;
    tb_mutex_lock(&team->lock);
    team->ready_count++;
    tb_condition_wake_all(&team->changed);
    while (!team->is_open)
    {
        tb_condition_wait(&team->changed, &team->lock);
    }
    tb_mutex_unlock(&team->lock);

    team->measured->run(team->measured->context);

    tb_mutex_lock(&team->lock);
    team->finished_count++;
    tb_condition_wake_all(&team->changed);
    tb_mutex_unlock(&team->lock);
}

/* Run a case on its threads: from the moment they are let go until the last
 * of them has finished. */
static void tb_bench_time_team(const tb_bench_case *measured, tb_bench_run *run)
{
    const tb_thread_options options = {.name = "tb_bench",
                                       .stack_size = TB_THREAD_STACK_SIZE_DEFAULT};
    tb_bench_team team = {.measured = measured};
    tb_bench_member members[TB_BENCH_THREADS_MAX] = TB_ZERO;
    tb_bench_reading before = {0};
    tb_bench_reading after = {0};
    uint64_t start = {0};
    uint64_t end = {0};

    for (size_t index = 0; index < measured->threads; index++)
    {
        members[index].team = &team;
        members[index].number = index;
        tb_thread_create_with_options(&members[index].thread, &options, tb_bench_run_member,
                                      &members[index]);
    }
    tb_mutex_lock(&team.lock);
    while (team.ready_count < measured->threads)
    {
        tb_condition_wait(&team.changed, &team.lock);
    }
    tb_bench_memory_mark();
    tb_bench_read(&before);
    start = tb_platform_clock_nanoseconds();
    team.is_open = true;
    tb_condition_wake_all(&team.changed);
    while (team.finished_count < measured->threads)
    {
        tb_condition_wait(&team.changed, &team.lock);
    }
    end = tb_platform_clock_nanoseconds();
    tb_bench_read(&after);
    tb_mutex_unlock(&team.lock);
    for (size_t index = 0; index < measured->threads; index++)
    {
        tb_thread_join(&members[index].thread);
    }
    run->nanoseconds = end - start;
    tb_bench_account(run, &before, &after);
}

/* Run a case once, with its setup before and its teardown after. */
static void tb_bench_time_once(const tb_bench_case *measured, tb_bench_run *run)
{
    if (measured->setup != NULL)
    {
        measured->setup(measured->context);
    }
    if (measured->threads > 1)
    {
        tb_bench_time_team(measured, run);
    }
    else
    {
        tb_bench_reading before = {0};
        tb_bench_reading after = {0};
        uint64_t start = {0};
        uint64_t end = {0};

        tb_bench_memory_mark();
        tb_bench_read(&before);
        start = tb_platform_clock_nanoseconds();
        measured->run(measured->context);
        end = tb_platform_clock_nanoseconds();
        tb_bench_read(&after);
        run->nanoseconds = end - start;
        tb_bench_account(run, &before, &after);
    }
    if (measured->teardown != NULL)
    {
        measured->teardown(measured->context);
    }
}

size_t tb_bench_thread_number(void)
{
    return tb_bench_thread_index;
}

/* Index of a module in tb_bench_modules, or TB_BENCH_MODULE_COUNT. */
static size_t tb_bench_module_index(const char *name)
{
    for (size_t index = 0; index < TB_BENCH_MODULE_COUNT; index++)
    {
        if (tb_str_equal(tb_bench_modules[index].name, name))
        {
            return index;
        }
    }
    return TB_BENCH_MODULE_COUNT;
}

bool tb_bench_wants(const tb_bench *bench, const char *module)
{
    size_t index = {0};

    TB_ASSERT(bench != NULL);
    TB_ASSERT(module != NULL);
    index = tb_bench_module_index(module);
    if (index == TB_BENCH_MODULE_COUNT)
    {
        return false;
    }
    if (bench->names_a_module)
    {
        return bench->is_wanted[index];
    }
    return tb_bench_modules[index].is_scale == bench->runs_scale;
}

size_t tb_bench_size(const tb_bench *bench, size_t full_size)
{
    TB_ASSERT(bench != NULL);
    if (bench->is_quick && full_size > TB_BENCH_QUICK_SIZE)
    {
        return TB_BENCH_QUICK_SIZE;
    }
    return full_size;
}

uint64_t tb_bench_bytes(const tb_bench *bench, uint64_t full_bytes)
{
    TB_ASSERT(bench != NULL);
    if (bench->is_quick && full_bytes > TB_BENCH_QUICK_BYTES)
    {
        return TB_BENCH_QUICK_BYTES;
    }
    return full_bytes;
}

bool tb_bench_prints_json(const tb_bench *bench)
{
    TB_ASSERT(bench != NULL);
    return bench->prints_json;
}

void tb_bench_skip(const tb_bench *bench, const char *module, const char *reason)
{
    TB_ASSERT(bench != NULL);
    TB_ASSERT(module != NULL);
    TB_ASSERT(reason != NULL);
    (void)tb_fmt_print_error("tb_bench: %s: left out: %s\n", module, reason);
}

/* ---------------------------------------------------------------------------
 * Statistics.
 * ------------------------------------------------------------------------- */

/* What a case's samples say, each a time for one operation in nanoseconds. */
typedef struct tb_bench_summary
{
    size_t samples;
    double minimum;
    double median;
    double p95;
    double p99;
    double maximum;
} tb_bench_summary;

/* What is printed of one case. */
typedef struct tb_bench_result
{
    const char *module;
    const char *name;
    const char *variant;
    size_t threads;    /* Threads that ran it together; 1 for one. */
    double operations; /* What one sample performed. */
    tb_bench_summary times;
    double allocations;    /* Blocks allocated for one operation. */
    bool has_processor;    /* `processor` was measured over long enough to mean something. */
    double processor;      /* Processors busy while it ran: 1 for one thread at work. */
    uint64_t peak_memory;  /* The process's peak so far, in bytes; 0 for unknown. */
    bool has_heap;         /* The three below were counted: a run with --memory. */
    double bytes;          /* Bytes asked of the heap for one operation. */
    uint64_t heap_peak;    /* The most bytes a run held above what was live before it. */
    int64_t heap_kept;     /* Bytes the last run left live. */
    const char *reference; /* The variant it is compared with, or NULL. */
    double overhead;       /* How much more an operation cost than the reference's: 0.05 is 5%. */
    double noise;          /* How far half the rounds were from that. */
} tb_bench_result;

static int tb_bench_compare_times(const void *left, const void *right, void *context)
{
    const uint64_t first = *(const uint64_t *)left;
    const uint64_t second = *(const uint64_t *)right;

    (void)context;
    if (first < second)
    {
        return -1;
    }
    return first > second ? 1 : 0;
}

static int tb_bench_compare_ratios(const void *left, const void *right, void *context)
{
    const double first = *(const double *)left;
    const double second = *(const double *)right;

    (void)context;
    if (first < second)
    {
        return -1;
    }
    return first > second ? 1 : 0;
}

/* The sample at a percentile of sorted samples, by nearest rank: the
 * smallest sample that at least `percent` in a hundred are no greater than. */
static uint64_t tb_bench_percentile(const uint64_t *sorted, size_t count, size_t percent)
{
    const size_t rank = (count * percent + 99) / 100;

    return sorted[rank == 0 ? 0 : rank - 1];
}

/* The middle of sorted samples: of an even number, half way between the two
 * in the middle. */
static double tb_bench_middle(const uint64_t *sorted, size_t count)
{
    if (count % 2 == 1)
    {
        return (double)sorted[count / 2];
    }
    return ((double)sorted[count / 2 - 1] + (double)sorted[count / 2]) / 2.0;
}

static double tb_bench_middle_ratio(const double *sorted, size_t count)
{
    if (count % 2 == 1)
    {
        return sorted[count / 2];
    }
    return (sorted[count / 2 - 1] + sorted[count / 2]) / 2.0;
}

/* Sort samples and say what they say, for `operations` in each. */
static void tb_bench_summarize(uint64_t *samples, size_t count, double operations,
                               tb_bench_summary *summary)
{
    tb_sort(samples, count, sizeof(samples[0]), tb_bench_compare_times, NULL);
    summary->samples = count;
    summary->minimum = (double)samples[0] / operations;
    summary->median = tb_bench_middle(samples, count) / operations;
    summary->p95 = (double)tb_bench_percentile(samples, count, 95) / operations;
    summary->p99 = (double)tb_bench_percentile(samples, count, 99) / operations;
    summary->maximum = (double)samples[count - 1] / operations;
}

/* How much more a case cost than the reference, round by round: the middle
 * of the ratios of their times in the same round, and the middle of the
 * ratios' distances from it. */
static void tb_bench_overhead(const uint64_t *samples, double operations, const uint64_t *reference,
                              double reference_operations, size_t count, double *overhead,
                              double *noise)
{
    double middle = {0};

    for (size_t round = 0; round < count; round++)
    {
        const double own = (double)samples[round] / operations;
        const double other = (double)reference[round] / reference_operations;

        tb_bench_ratios[round] = other > 0.0 ? own / other : 1.0;
    }
    tb_sort(tb_bench_ratios, count, sizeof(tb_bench_ratios[0]), tb_bench_compare_ratios, NULL);
    middle = tb_bench_middle_ratio(tb_bench_ratios, count);
    for (size_t round = 0; round < count; round++)
    {
        const double distance = tb_bench_ratios[round] - middle;

        tb_bench_ratios[round] = distance < 0.0 ? -distance : distance;
    }
    tb_sort(tb_bench_ratios, count, sizeof(tb_bench_ratios[0]), tb_bench_compare_ratios, NULL);
    *overhead = middle - 1.0;
    *noise = tb_bench_middle_ratio(tb_bench_ratios, count);
}

/* ---------------------------------------------------------------------------
 * Printing.
 * ------------------------------------------------------------------------- */

/* Operations a second, by every thread together, at the middle time. */
static double tb_bench_rate(const tb_bench_result *result)
{
    if (result->times.median <= 0.0)
    {
        return 0.0;
    }
    return (double)result->threads * TB_BENCH_NANOSECONDS_PER_SECOND / result->times.median;
}

/* Text inside the quotes of a JSON string. A case's name is plain text, but
 * nothing here depends on it. */
static void tb_bench_print_json_text(const char *text)
{
    for (const char *at = text; *at != '\0'; at++)
    {
        const unsigned char byte = (unsigned char)*at;

        if (byte == '"' || byte == '\\')
        {
            (void)tb_fmt_print("\\%c", byte);
        }
        else if (byte < 0x20)
        {
            (void)tb_fmt_print("\\u%04x", (unsigned)byte);
        }
        else
        {
            (void)tb_fmt_print("%c", byte);
        }
    }
}

static void tb_bench_print_json(const tb_bench_result *result)
{
    (void)tb_fmt_print("{\"module\":\"");
    tb_bench_print_json_text(result->module);
    (void)tb_fmt_print("\",\"case\":\"");
    tb_bench_print_json_text(result->name);
    (void)tb_fmt_print("\",\"variant\":\"");
    tb_bench_print_json_text(result->variant);
    (void)tb_fmt_print("\",\"threads\":%zu,\"operations\":%.0f,\"samples\":%zu", result->threads,
                       result->operations, result->times.samples);
    (void)tb_fmt_print(",\"min\":%.3f,\"median\":%.3f,\"p95\":%.3f,\"p99\":%.3f,\"max\":%.3f",
                       result->times.minimum, result->times.median, result->times.p95,
                       result->times.p99, result->times.maximum);
    (void)tb_fmt_print(",\"ops_per_second\":%.1f,\"allocations\":%.4f", tb_bench_rate(result),
                       result->allocations);
    if (result->has_processor)
    {
        (void)tb_fmt_print(",\"cpu\":%.2f", result->processor);
    }
    if (result->peak_memory != 0)
    {
        (void)tb_fmt_print(",\"peak_memory\":%" PRIu64, result->peak_memory);
    }
    if (result->has_heap)
    {
        (void)tb_fmt_print(",\"bytes\":%.1f,\"heap_peak\":%" PRIu64 ",\"heap_kept\":%" PRId64,
                           result->bytes, result->heap_peak, result->heap_kept);
    }
    if (result->reference != NULL)
    {
        (void)tb_fmt_print(",\"against\":\"");
        tb_bench_print_json_text(result->reference);
        (void)tb_fmt_print("\",\"overhead\":%.5f,\"noise\":%.5f", result->overhead, result->noise);
    }
    (void)tb_fmt_print("}\n");
}

/* The first record of a run for a program: what ran, and where. A file of
 * several runs, one after another, is split at these. */
static void tb_bench_print_json_heading(const tb_bench *bench)
{
    tb_system_processors processors = {0};
    bool has_assertions = true;

#ifdef NDEBUG
    has_assertions = false;
#endif
    tb_system_get_processors(&processors);
    (void)tb_fmt_print("{\"tb_bench\":%d,\"platform\":\"%s\",\"processors\":%zu,\"cores\":%zu"
                       ",\"assertions\":%s,\"quick\":%s,\"memory\":%s,\"time\":%" PRId64 "}\n",
                       TB_BENCH_RECORD_VERSION, tb_bench_native_get()->platform,
                       processors.logical_count, processors.core_count,
                       has_assertions ? "true" : "false", bench->is_quick ? "true" : "false",
                       bench->tracks_memory ? "true" : "false",
                       tb_platform_utc_nanoseconds() / INT64_C(1000000000));
}

static void tb_bench_print_heading(const tb_bench *bench)
{
    if (bench->tracks_memory)
    {
        (void)tb_fmt_print("%14s %10s %14s %12s %12s %9s  %s\n", "min ns/op", "allocs/op",
                           "bytes/op", "heap peak", "heap kept", "peak MiB", "case");
        return;
    }
    (void)tb_fmt_print("%14s %14s %14s %14s %14s %10s %5s %9s  %s\n", "min ns/op", "median", "p95",
                       "p99", "ops/s", "allocs/op", "cpu", "peak MiB", "case");
}

/* The process's peak memory in mebibytes, or a dash where it is not known. */
static void tb_bench_print_peak(const tb_bench_result *result)
{
    if (result->peak_memory == 0)
    {
        (void)tb_fmt_print(" %9s", "-");
        return;
    }
    (void)tb_fmt_print(" %9.1f", (double)result->peak_memory / TB_BENCH_BYTES_PER_MEBIBYTE);
}

/* The case's name, and beside it what it costs more than its reference. */
static void tb_bench_print_name(const tb_bench_result *result)
{
    (void)tb_fmt_print("  %s: %s [%s]", result->module, result->name, result->variant);
    if (result->reference != NULL && result->times.samples >= TB_BENCH_NOISE_SAMPLES)
    {
        (void)tb_fmt_print("  %+.1f%% +/-%.1f%% over %s", result->overhead * TB_BENCH_PERCENT,
                           result->noise * TB_BENCH_PERCENT, result->reference);
    }
    else if (result->reference != NULL)
    {
        /* Too few rounds to say how far apart they were. */
        (void)tb_fmt_print("  %+.1f%% over %s", result->overhead * TB_BENCH_PERCENT,
                           result->reference);
    }
    (void)tb_fmt_print("\n");
}

static void tb_bench_print_row(const tb_bench *bench, const tb_bench_result *result)
{
    if (bench->tracks_memory)
    {
        (void)tb_fmt_print("%14.2f %10.2f %14.1f %12" PRIu64 " %12" PRId64, result->times.minimum,
                           result->allocations, result->bytes, result->heap_peak,
                           result->heap_kept);
        tb_bench_print_peak(result);
        tb_bench_print_name(result);
        return;
    }
    (void)tb_fmt_print("%14.2f %14.2f %14.2f %14.2f %14.1f %10.2f", result->times.minimum,
                       result->times.median, result->times.p95, result->times.p99,
                       tb_bench_rate(result), result->allocations);
    if (result->has_processor)
    {
        (void)tb_fmt_print(" %5.2f", result->processor);
    }
    else
    {
        (void)tb_fmt_print(" %5s", "-");
    }
    tb_bench_print_peak(result);
    tb_bench_print_name(result);
}

static void tb_bench_print_result(tb_bench *bench, const tb_bench_result *result)
{
    if (bench->prints_json)
    {
        tb_bench_print_json(result);
        return;
    }
    if (!bench->has_printed_heading)
    {
        tb_bench_print_heading(bench);
        bench->has_printed_heading = true;
    }
    tb_bench_print_row(bench, result);
}

/* ---------------------------------------------------------------------------
 * Groups.
 * ------------------------------------------------------------------------- */

/* Whether a module is one of scale. */
static bool tb_bench_is_scale(const char *module)
{
    const size_t index = tb_bench_module_index(module);

    return index < TB_BENCH_MODULE_COUNT && tb_bench_modules[index].is_scale;
}

/* Whether a group that has run `rounds` rounds in `elapsed` nanoseconds
 * runs another. */
static bool tb_bench_wants_round(const tb_bench *bench, const char *module, size_t rounds,
                                 uint64_t elapsed)
{
    size_t least = tb_bench_is_scale(module) ? TB_BENCH_SCALE_REPEATS : TB_BENCH_DEFAULT_REPEATS;

    if (bench->has_repeats)
    {
        return rounds < bench->repeats;
    }
    if (bench->is_quick)
    {
        return rounds < 1;
    }
    if (bench->tracks_memory)
    {
        /* Twice: the second run is of code that is warm, and is the one whose
         * bytes are reported. */
        return rounds < 2;
    }
    if (rounds < least)
    {
        return true;
    }
    return rounds < TB_BENCH_SAMPLES_WANTED && elapsed < TB_BENCH_GROUP_NANOSECONDS;
}

/* Fill in what is printed of a case from its samples and its tally. */
static void tb_bench_conclude(const tb_bench *bench, const char *module,
                              const tb_bench_case *measured, const uint64_t *samples, size_t rounds,
                              const tb_bench_tally *tally, tb_bench_result *result)
{
    const double threads = measured->threads > 1 ? (double)measured->threads : 1.0;

    for (size_t round = 0; round < rounds; round++)
    {
        tb_bench_sorted[round] = samples[round];
    }
    result->module = module;
    result->name = measured->name;
    result->variant = measured->variant;
    result->threads = measured->threads > 1 ? measured->threads : 1;
    result->operations = measured->operations;
    tb_bench_summarize(tb_bench_sorted, rounds, measured->operations, &result->times);
    /* `operations` is what one thread performs, and the counters are of all. */
    result->allocations = (double)tally->last.allocations / (measured->operations * threads);
    result->has_processor =
        tally->processor > 0 && tally->nanoseconds >= TB_BENCH_PROCESSOR_NANOSECONDS;
    if (result->has_processor)
    {
        result->processor = (double)tally->processor / (double)tally->nanoseconds;
    }
    result->peak_memory = tb_bench_native_peak_memory();
    result->has_heap = bench->tracks_memory;
    result->bytes = (double)tally->last.bytes / (measured->operations * threads);
    result->heap_peak = tally->heap_peak;
    result->heap_kept = tally->last.heap_kept;
}

/* Time a group, and compare its cases with the one at `reference`, or with
 * none when `reference` is not below `count`. */
static void tb_bench_measure_group(tb_bench *bench, const char *module, const tb_bench_case *cases,
                                   size_t count, size_t reference)
{
    tb_bench_tally tallies[TB_BENCH_GROUP_CAPACITY] = TB_ZERO;
    size_t rounds = 0;
    uint64_t elapsed = 0;

    TB_ASSERT(bench != NULL);
    TB_ASSERT(module != NULL);
    TB_ASSERT(cases != NULL);
    TB_ASSERT_MSG(count >= 1 && count <= TB_BENCH_GROUP_CAPACITY,
                  "a group holds between one and TB_BENCH_GROUP_CAPACITY cases");
    if (!tb_bench_wants(bench, module))
    {
        return;
    }
    for (size_t index = 0; index < count; index++)
    {
        TB_ASSERT(cases[index].name != NULL);
        TB_ASSERT(cases[index].variant != NULL);
        TB_ASSERT(cases[index].run != NULL);
        TB_ASSERT_MSG(cases[index].operations > 0, "a case performs at least one operation");
        TB_ASSERT_MSG(cases[index].threads <= TB_BENCH_THREADS_MAX,
                      "a case runs on at most TB_BENCH_THREADS_MAX threads");
    }
    /* Round after round, each case once: a slow spell of the machine then
     * costs every case one round, and none of them its fastest. */
    while (tb_bench_wants_round(bench, module, rounds, elapsed))
    {
        for (size_t index = 0; index < count; index++)
        {
            tb_bench_run run = {0};

            tb_bench_time_once(&cases[index], &run);
            tb_bench_samples[index][rounds] = run.nanoseconds;
            tallies[index].nanoseconds += run.nanoseconds;
            tallies[index].processor += run.processor;
            tallies[index].last = run;
            if (run.heap_peak > tallies[index].heap_peak)
            {
                tallies[index].heap_peak = run.heap_peak;
            }
            elapsed += run.nanoseconds;
        }
        rounds++;
    }
    for (size_t index = 0; index < count; index++)
    {
        tb_bench_result result = {0};

        tb_bench_conclude(bench, module, &cases[index], tb_bench_samples[index], rounds,
                          &tallies[index], &result);
        if (reference < count && index != reference)
        {
            result.reference = cases[reference].variant;
            tb_bench_overhead(tb_bench_samples[index], cases[index].operations,
                              tb_bench_samples[reference], cases[reference].operations, rounds,
                              &result.overhead, &result.noise);
        }
        tb_bench_print_result(bench, &result);
    }
    (void)tb_fmt_flush();
    bench->case_count += count;
}

void tb_bench_measure(tb_bench *bench, const char *module, const tb_bench_case *cases, size_t count)
{
    tb_bench_measure_group(bench, module, cases, count, count);
}

void tb_bench_compare(tb_bench *bench, const char *module, const tb_bench_case *cases, size_t count,
                      size_t reference)
{
    TB_ASSERT_MSG(reference < count, "the reference is one of the cases");
    tb_bench_measure_group(bench, module, cases, count, reference);
}

void tb_bench_report(tb_bench *bench, const char *module, const char *name, const char *variant,
                     uint64_t *nanoseconds, size_t count, uint64_t allocations)
{
    tb_bench_result result = {0};

    TB_ASSERT(bench != NULL);
    TB_ASSERT(module != NULL);
    TB_ASSERT(name != NULL);
    TB_ASSERT(variant != NULL);
    TB_ASSERT(nanoseconds != NULL);
    TB_ASSERT(count >= 1);
    if (!tb_bench_wants(bench, module))
    {
        return;
    }
    result.module = module;
    result.name = name;
    result.variant = variant;
    result.threads = 1;
    result.operations = 1.0;
    tb_bench_summarize(nanoseconds, count, 1.0, &result.times);
    result.allocations = (double)allocations / (double)count;
    result.peak_memory = tb_bench_native_peak_memory();
    tb_bench_print_result(bench, &result);
    (void)tb_fmt_flush();
    bench->case_count++;
}

bool tb_bench_temp_directory(char *directory)
{
    TB_ASSERT(directory != NULL);
    return tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, TB_BENCH_PATH_CAPACITY) ==
           TB_FS_OK;
}

bool tb_bench_temp_path(const char *directory, const char *name, char *path)
{
    size_t required = 0;

    TB_ASSERT(directory != NULL);
    TB_ASSERT(name != NULL);
    TB_ASSERT(path != NULL);
    return tb_path_join(tb_fs_native_style(),
                        TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                        TB_LITERAL(tb_path_view){name, tb_str_length(name)}, path,
                        TB_BENCH_PATH_CAPACITY, &required) == TB_PATH_OK;
}

void tb_bench_keep(uint64_t value)
{
    /* The sum only has to depend on every value; where a size is narrower
     * than the value, the low bits do. */
    (void)tb_platform_atomic_size_add(&tb_bench_kept, (size_t)value);
}

uint64_t tb_bench_random(uint64_t *state)
{
    uint64_t value = {0};

    TB_ASSERT(state != NULL);
    /* SplitMix64: a counter, and a finalizer that scatters it. */
    *state += UINT64_C(0x9E3779B97F4A7C15);
    value = *state;
    value = (value ^ (value >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    value = (value ^ (value >> 27)) * UINT64_C(0x94D049BB133111EB);
    return value ^ (value >> 31);
}

void tb_bench_shuffle(size_t *order, size_t count, uint64_t seed)
{
    uint64_t random = seed;

    TB_ASSERT(order != NULL || count == 0);
    for (size_t index = 0; index < count; index++)
    {
        order[index] = index;
    }
    /* Fisher and Yates: each place takes one of those not yet placed. */
    for (size_t index = count; index > 1; index--)
    {
        const size_t other = (size_t)(tb_bench_random(&random) % index);
        const size_t held = order[index - 1];

        order[index - 1] = order[other];
        order[other] = held;
    }
}

/* ---------------------------------------------------------------------------
 * The harness checked against samples with known answers.
 * ------------------------------------------------------------------------- */

/* Whether two numbers are the same to a millionth. */
static bool tb_bench_is_near(double actual, double wanted)
{
    const double distance = actual - wanted;

    return distance < 1e-6 && distance > -1e-6;
}

/* Returns 1 for an answer that is wrong, having said so, and 0 for a right
 * one, to add up. */
static size_t tb_bench_expect(const char *what, double actual, double wanted)
{
    if (tb_bench_is_near(actual, wanted))
    {
        return 0;
    }
    (void)tb_fmt_print_error("tb_bench: self-test: %s is %.6f, expected %.6f\n", what, actual,
                             wanted);
    return 1;
}

/* The statistics of samples whose answers are known by hand. Returns
 * whether every one was right. */
static bool tb_bench_self_test(void)
{
    uint64_t twenty[20] = {0};
    uint64_t three[3] = {300, 100, 200};
    uint64_t one[1] = {70};
    /* A case that costs a tenth more than its reference in most rounds, and
     * twice as much in one the machine disturbed. */
    const uint64_t slower[5] = {110, 220, 330, 800, 550};
    const uint64_t reference[5] = {100, 200, 300, 400, 500};
    tb_bench_summary summary = {0};
    double overhead = 0.0;
    double noise = 0.0;
    size_t wrong = 0;

    /* 20, 19, ... 1, times ten: the sorting is part of what is checked. */
    for (size_t index = 0; index < 20; index++)
    {
        twenty[index] = (20 - index) * 10;
    }
    tb_bench_summarize(twenty, 20, 10.0, &summary);
    wrong += tb_bench_expect("the minimum of twenty", summary.minimum, 1.0);
    wrong += tb_bench_expect("the median of twenty", summary.median, 10.5);
    wrong += tb_bench_expect("the 95th percentile of twenty", summary.p95, 19.0);
    wrong += tb_bench_expect("the 99th percentile of twenty", summary.p99, 20.0);
    wrong += tb_bench_expect("the maximum of twenty", summary.maximum, 20.0);
    tb_bench_summarize(three, 3, 1.0, &summary);
    wrong += tb_bench_expect("the median of three", summary.median, 200.0);
    wrong += tb_bench_expect("the 95th percentile of three", summary.p95, 300.0);
    tb_bench_summarize(one, 1, 7.0, &summary);
    wrong += tb_bench_expect("the median of one", summary.median, 10.0);
    wrong += tb_bench_expect("the 99th percentile of one", summary.p99, 10.0);
    /* The ratios are 1.1 four times and 2.0 once: the middle is 1.1, and the
     * disturbed round moves neither it nor the noise. */
    tb_bench_overhead(slower, 1.0, reference, 1.0, 5, &overhead, &noise);
    wrong += tb_bench_expect("the overhead", overhead, 0.1);
    wrong += tb_bench_expect("the noise", noise, 0.0);
    /* The same work counted in different operations is the same cost. */
    tb_bench_overhead(reference, 2.0, reference, 1.0, 5, &overhead, &noise);
    wrong += tb_bench_expect("the overhead at half the cost", overhead, -0.5);
    return wrong == 0;
}

/* ---------------------------------------------------------------------------
 * The command line.
 * ------------------------------------------------------------------------- */

static void tb_bench_print_usage(tb_bench_print *print)
{
    (void)print("usage: tb_bench [--quick] [--repeats N] [--json] [--memory] [--scale] "
                "[module ...]\n"
                "\n"
                "Times the operations of the engine's modules. Each line of output is a\n"
                "case: the nanoseconds one operation took in the fastest run, in the\n"
                "middle one, and at the 95th and 99th percentiles; operations a second;\n"
                "the blocks an operation allocated; the processors busy; the process's\n"
                "peak memory; and the case's module, name and variant.\n"
                "\n"
                "  --quick      run every case once at a small size, to check that it runs\n"
                "  --repeats N  run every case exactly N times (default: at least 9, and\n"
                "               more while a group has run for under a tenth of a second)\n"
                "  --json       print a record for each case, one JSON object a line, for\n"
                "               tools/compare_benchmarks.py and for a baseline\n"
                "  --memory     count the bytes of every allocation: bytes an operation,\n"
                "               the heap's peak and what a run kept; the times are then of\n"
                "               the counting too\n"
                "  --scale      run the workloads at scale, which are otherwise left out\n"
                "  --self-test  check the statistics against samples with known answers\n"
                "\n"
                "modules:");
    for (size_t index = 0; index < TB_BENCH_MODULE_COUNT; index++)
    {
        if (!tb_bench_modules[index].is_scale)
        {
            (void)print(" %s", tb_bench_modules[index].name);
        }
    }
    (void)print("\nat scale:");
    for (size_t index = 0; index < TB_BENCH_MODULE_COUNT; index++)
    {
        if (tb_bench_modules[index].is_scale)
        {
            (void)print(" %s", tb_bench_modules[index].name);
        }
    }
    (void)print("\n");
}

/* Reads the count after --repeats. Returns false when it is not a number
 * from one to the most samples that are kept. */
static bool tb_bench_parse_repeats(const char *text, size_t *repeats)
{
    char *end = NULL;
    const unsigned long value = strtoul(text, &end, 10);

    if (end == text || *end != '\0' || value == 0 || value > TB_BENCH_SAMPLES_MAX)
    {
        return false;
    }
    *repeats = (size_t)value;
    return true;
}

/* What the command line asks for besides a run. */
typedef struct tb_bench_request
{
    bool wants_help;
    bool wants_self_test;
} tb_bench_request;

/* Takes one argument that is an option without a value. Returns false when
 * it is not one. */
static bool tb_bench_parse_flag(tb_bench *bench, tb_bench_request *request, const char *argument)
{
    if (tb_str_equal(argument, "--help"))
    {
        request->wants_help = true;
        return true;
    }
    if (tb_str_equal(argument, "--self-test"))
    {
        request->wants_self_test = true;
        return true;
    }
    if (tb_str_equal(argument, "--quick"))
    {
        bench->is_quick = true;
        return true;
    }
    if (tb_str_equal(argument, "--json"))
    {
        bench->prints_json = true;
        return true;
    }
    if (tb_str_equal(argument, "--memory"))
    {
        bench->tracks_memory = true;
        return true;
    }
    if (tb_str_equal(argument, "--scale"))
    {
        bench->runs_scale = true;
        return true;
    }
    return false;
}

/* Fills in a run from the command line. Returns false, having explained why
 * on stderr, when the command line is not understood. */
static bool tb_bench_parse(tb_bench *bench, int argument_count, char **arguments,
                           tb_bench_request *request)
{
    for (int position = 1; position < argument_count; position++)
    {
        const char *const argument = arguments[position];
        size_t module = {0};

        if (tb_bench_parse_flag(bench, request, argument))
        {
            continue;
        }
        if (tb_str_equal(argument, "--repeats"))
        {
            position++;
            if (position >= argument_count ||
                !tb_bench_parse_repeats(arguments[position], &bench->repeats))
            {
                (void)tb_fmt_print_error("tb_bench: --repeats needs a number from 1 to %zu\n",
                                         TB_BENCH_SAMPLES_MAX);
                return false;
            }
            bench->has_repeats = true;
            continue;
        }
        module = tb_bench_module_index(argument);
        if (module == TB_BENCH_MODULE_COUNT)
        {
            (void)tb_fmt_print_error("tb_bench: there is no option or module named %s\n", argument);
            return false;
        }
        bench->is_wanted[module] = true;
        bench->names_a_module = true;
    }
    return true;
}

/* Whether the command line asks for the heap's bytes: known before anything
 * is parsed, because the counting must begin before the first allocation. */
static bool tb_bench_asks_for_memory(int argument_count, char **arguments)
{
    for (int position = 1; position < argument_count; position++)
    {
        if (tb_str_equal(arguments[position], "--memory"))
        {
            return true;
        }
    }
    return false;
}

int tb_bench_main(int argument_count, char **arguments)
{
    tb_bench bench = TB_ZERO;
    tb_bench_request request = {0};

    if (tb_bench_asks_for_memory(argument_count, arguments) && !tb_bench_memory_track())
    {
        (void)tb_fmt_print_error("tb_bench: --memory: the engine had allocated already, so its "
                                 "bytes cannot be counted\n");
        return EXIT_FAILURE;
    }
    if (!tb_bench_parse(&bench, argument_count, arguments, &request))
    {
        tb_bench_print_usage(tb_fmt_print_error);
        return EXIT_FAILURE;
    }
    if (request.wants_help)
    {
        tb_bench_print_usage(tb_fmt_print);
        return EXIT_SUCCESS;
    }
    if (request.wants_self_test)
    {
        if (!tb_bench_self_test())
        {
            return EXIT_FAILURE;
        }
        (void)tb_fmt_print("The benchmark harness gives the known answers.\n");
        return EXIT_SUCCESS;
    }
    if (bench.prints_json)
    {
        tb_bench_print_json_heading(&bench);
    }
    for (size_t index = 0; index < TB_BENCH_MODULE_COUNT; index++)
    {
        tb_bench_modules[index].function(&bench);
    }
    (void)tb_fmt_print_error("tb_bench: %zu cases, checksum %016" PRIx64 "\n", bench.case_count,
                             (uint64_t)tb_platform_atomic_size_load(&tb_bench_kept));
    return EXIT_SUCCESS;
}
