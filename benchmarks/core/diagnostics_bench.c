/* What the engine's diagnostics cost a program that has them on: a record
 * sent to a logger, and an allocation made through the checking memory
 * functions. And what address space costs: reserving it, committing it, and
 * allocating from an arena that does both. */
#include "tb_bench.h"

#include "badger/arena.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/memory_debug.h"
#include "badger/virtual_memory.h"

#include <stddef.h>
#include <stdint.h>

/* --- logging -------------------------------------------------------------------- */

#define LOG_RECORDS ((size_t)500000)
#define LOG_FIELD_RECORDS ((size_t)200000)

typedef struct log_state
{
    tb_log *log;
    uint64_t bytes; /* Bytes of the records that reached the sink. */
    size_t records; /* Records sent in a run. */
} log_state;

/* A sink that looks at a record and keeps nothing: what is measured is the
 * logger, not a file or a terminal. */
static bool count_the_record(void *context, const tb_log_record *record, const char *text,
                             size_t text_length)
{
    (void)text;
    (void)text_length;
    log_state *const state = (log_state *)context;

    state->bytes += record->length;
    return true;
}

static void run_log_write(void *context)
{
    log_state *const state = (log_state *)context;
    static const char message[] = "level loaded: 1,204 entities, 88 MiB of assets";

    for (size_t index = 0; index < state->records; index++)
    {
        (void)tb_log_write(state->log, TB_LOG_INFO, NULL, 0, message, sizeof(message) - 1, NULL, 0);
    }
    tb_bench_keep(state->bytes);
}

static void run_log_printf(void *context)
{
    log_state *const state = (log_state *)context;

    for (size_t index = 0; index < state->records; index++)
    {
        (void)tb_log_info(state->log, "level %s loaded: %zu entities, %d MiB of assets", "level_01",
                          index, 88);
    }
    tb_bench_keep(state->bytes);
}

/* A record with four fields of its own: what a service says of one piece of
 * work. The sink keeps the line's length, so the formatter's work is used. */
static bool count_the_line(void *context, const tb_log_record *record, const char *text,
                           size_t text_length)
{
    (void)record;
    (void)text;
    log_state *const state = (log_state *)context;

    state->bytes += text_length;
    return true;
}

static void run_log_fields(void *context)
{
    log_state *const state = (log_state *)context;

    for (size_t index = 0; index < state->records; index++)
    {
        const tb_log_field fields[] = {
            tb_log_field_text("asset", "levels/level_01.scene"),
            tb_log_field_unsigned("entities", index),
            tb_log_field_number("seconds", 0.0125),
            tb_log_field_boolean("cached", true),
        };

        (void)tb_log_info_fields(state->log, fields, 4, "level %s loaded: %d MiB of assets",
                                 "level_01", 88);
    }
    tb_bench_keep(state->bytes);
}

/* Two of the four fields are the logger's, set once, and two are the call's. */
static void run_log_carried_fields(void *context)
{
    log_state *const state = (log_state *)context;

    for (size_t index = 0; index < state->records; index++)
    {
        const tb_log_field fields[] = {
            tb_log_field_unsigned("entities", index),
            tb_log_field_number("seconds", 0.0125),
        };

        (void)tb_log_info_fields(state->log, fields, 2, "level %s loaded: %d MiB of assets",
                                 "level_01", 88);
    }
    tb_bench_keep(state->bytes);
}

/* A logger of the benchmark's own that sends each record's line to the sink,
 * written by a formatter. */
static void log_with_formatter(log_state *state, const char *name, tb_log_formatter formatter,
                               const char *format, size_t records)
{
    tb_log_handler *const handler = tb_log_handler_create(count_the_line, NULL, state);

    state->log = tb_log_get(name);
    state->records = records;
    (void)tb_log_handler_set_formatter(handler, formatter);
    (void)tb_log_handler_set_format(handler, format);
    (void)tb_log_set_level(state->log, TB_LOG_INFO);
    (void)tb_log_set_propagate(state->log, false);
    (void)tb_log_add_handler(state->log, handler);
    tb_log_handler_release(handler);
}

static void run_log_filtered(void *context)
{
    log_state *const state = (log_state *)context;

    /* Below the least severity that the logger accepts: the common case of a
     * trace line in a build that is not tracing. */
    for (size_t index = 0; index < state->records; index++)
    {
        (void)tb_log_log(state->log, TB_LOG_TRACE,
                         "level %s loaded: %zu entities, %d MiB of assets", "level_01", index, 88);
    }
    tb_bench_keep(state->bytes);
}

void tb_bench_log(tb_bench *bench)
{
    log_state state = {0};
    log_state plain = {0};
    log_state text = {0};
    log_state json = {0};
    log_state logfmt = {0};
    log_state carried = {0};
    tb_log_handler *handler = NULL;
    size_t records = {0};
    tb_bench_case cases[] = {
        {.name = "send a record of 46 bytes", .variant = "tb_log_write", .run = run_log_write},
        {.name = "format and send a record", .variant = "tb_log_info", .run = run_log_printf},
        {.name = "a record that is filtered out", .variant = "tb_log_log", .run = run_log_filtered},
    };
    /* The same record through each formatter. The default format writes no
     * fields: its case is what carrying them costs. */
    tb_bench_case with_fields[] = {
        {.name = "format and send a record with 4 fields",
         .variant = "text, the default format",
         .run = run_log_fields,
         .context = &plain},
        {.name = "format and send a record with 4 fields",
         .variant = "text, with {fields}",
         .run = run_log_fields,
         .context = &text},
        {.name = "format and send a record with 4 fields",
         .variant = "JSON",
         .run = run_log_fields,
         .context = &json},
        {.name = "format and send a record with 4 fields",
         .variant = "logfmt",
         .run = run_log_fields,
         .context = &logfmt},
        {.name = "format and send a record with 4 fields",
         .variant = "JSON, 2 of them the logger's",
         .run = run_log_carried_fields,
         .context = &carried},
    };

    if (!tb_bench_wants(bench, "log"))
    {
        return;
    }
    state.log = tb_log_get("bench.assets");
    handler = tb_log_handler_create(count_the_record, NULL, &state);
    (void)tb_log_set_level(state.log, TB_LOG_INFO);
    (void)tb_log_set_propagate(state.log, false);
    (void)tb_log_add_handler(state.log, handler);
    tb_log_handler_release(handler);
    state.records = tb_bench_size(bench, LOG_RECORDS);
    for (size_t index = 0; index < 3; index++)
    {
        cases[index].context = &state;
        cases[index].operations = (double)state.records;
        tb_bench_measure(bench, "log", &cases[index], 1);
    }

    records = tb_bench_size(bench, LOG_FIELD_RECORDS);
    log_with_formatter(&plain, "bench.plain", TB_LOG_FORMATTER_TEXT, TB_LOG_DEFAULT_FORMAT,
                       records);
    log_with_formatter(&text, "bench.text", TB_LOG_FORMATTER_TEXT, TB_LOG_FIELDS_FORMAT, records);
    log_with_formatter(&json, "bench.json", TB_LOG_FORMATTER_JSON, TB_LOG_DEFAULT_FORMAT, records);
    log_with_formatter(&logfmt, "bench.logfmt", TB_LOG_FORMATTER_LOGFMT, TB_LOG_DEFAULT_FORMAT,
                       records);
    log_with_formatter(&carried, "bench.carried", TB_LOG_FORMATTER_JSON, TB_LOG_DEFAULT_FORMAT,
                       records);
    (void)tb_log_set_fields(carried.log,
                            TB_LOG_FIELDS(tb_log_field_text("asset", "levels/level_01.scene"),
                                          tb_log_field_boolean("cached", true)));
    for (size_t index = 0; index < (sizeof(with_fields) / sizeof(with_fields[0])); index++)
    {
        with_fields[index].operations = (double)records;
    }
    tb_bench_measure(bench, "log", with_fields, (sizeof(with_fields) / sizeof(with_fields[0])));
    (void)tb_log_shutdown();
}

/* --- virtual memory and arenas --------------------------------------------------- */

#define VM_REGION_SIZE ((size_t)64 << 20)
#define VM_ROUNDS ((size_t)2000)
#define ARENA_BLOCKS ((size_t)200000)
#define ARENA_BLOCK_SIZE ((size_t)64)

typedef struct vm_state
{
    tb_vm_region region; /* Reserved for the cases that commit. */
    size_t page_size;
    size_t rounds;
    tb_arena *arena;
    size_t blocks; /* Blocks allocated in a run. */
} vm_state;

static void run_reserve_and_release(void *context)
{
    const vm_state *const state = (const vm_state *)context;
    uint64_t total = 0;

    for (size_t round = 0; round < state->rounds; round++)
    {
        tb_vm_region region = {0};

        if (tb_vm_reserve(VM_REGION_SIZE, &region) == TB_VM_OK)
        {
            total += region.size;
            (void)tb_vm_release(&region);
        }
    }
    tb_bench_keep(total);
}

/* Commits a page, writes to it so that the system must really supply it, and
 * gives it back. */
static void run_commit_and_decommit(void *context)
{
    vm_state *const state = (vm_state *)context;
    unsigned char *const bytes = (unsigned char *)state->region.address;
    uint64_t total = 0;

    for (size_t round = 0; round < state->rounds; round++)
    {
        const size_t offset = (round % 1024) * state->page_size;

        if (tb_vm_commit(&state->region, offset, state->page_size) == TB_VM_OK)
        {
            bytes[offset] = (unsigned char)round;
            total += bytes[offset];
            (void)tb_vm_decommit(&state->region, offset, state->page_size);
        }
    }
    tb_bench_keep(total);
}

static void reset_the_arena(void *context)
{
    vm_state *const state = (vm_state *)context;

    tb_arena_reset(state->arena);
}

static void run_arena_blocks(void *context)
{
    vm_state *const state = (vm_state *)context;
    uint64_t total = 0;

    for (size_t index = 0; index < state->blocks; index++)
    {
        unsigned char *const block =
            (unsigned char *)tb_arena_alloc(state->arena, ARENA_BLOCK_SIZE, 16);

        block[0] = (unsigned char)index;
        total += block[0];
    }
    tb_bench_keep(total);
}

void tb_bench_vm(tb_bench *bench)
{
    vm_state state = TB_ZERO;
    vm_state reserved = TB_ZERO;
    vm_state retaining = TB_ZERO;
    vm_state chunked = TB_ZERO;
    tb_bench_case system[] = {
        {.name = "reserve 64 MiB of address space and release it",
         .variant = "tb_vm_reserve",
         .run = run_reserve_and_release},
        {.name = "commit a page, write to it, and give it back",
         .variant = "tb_vm_commit",
         .run = run_commit_and_decommit},
    };
    tb_bench_case arenas[] = {
        {.name = "allocate 64 bytes from an arena, 200,000 times after a reset",
         .variant = "an arena that reserves",
         .setup = reset_the_arena,
         .run = run_arena_blocks},
        {.name = "allocate 64 bytes from an arena, 200,000 times after a reset",
         .variant = "an arena that reserves, retaining what it uses",
         .setup = reset_the_arena,
         .run = run_arena_blocks},
        {.name = "allocate 64 bytes from an arena, 200,000 times after a reset",
         .variant = "an arena of chunks",
         .setup = reset_the_arena,
         .run = run_arena_blocks},
    };

    if (!tb_bench_wants(bench, "vm"))
    {
        return;
    }
    state.page_size = tb_vm_get_info().page_size;
    state.rounds = tb_bench_size(bench, VM_ROUNDS);
    if (tb_vm_reserve(VM_REGION_SIZE, &state.region) == TB_VM_OK)
    {
        for (size_t index = 0; index < 2; index++)
        {
            system[index].context = &state;
            system[index].operations = (double)state.rounds;
            tb_bench_measure(bench, "vm", &system[index], 1);
        }
        (void)tb_vm_release(&state.region);
    }

    /* The default retention gives back most of what the first arena uses at
     * each reset, which the system must zero again; the second keeps it. */
    reserved.arena = tb_arena_create_reserved(VM_REGION_SIZE);
    retaining.arena = tb_arena_create_reserved(VM_REGION_SIZE);
    tb_arena_set_commit_retention(retaining.arena, VM_REGION_SIZE);
    chunked.arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    reserved.blocks = tb_bench_size(bench, ARENA_BLOCKS);
    retaining.blocks = reserved.blocks;
    chunked.blocks = reserved.blocks;
    arenas[0].context = &reserved;
    arenas[1].context = &retaining;
    arenas[2].context = &chunked;
    for (size_t index = 0; index < (sizeof(arenas) / sizeof(arenas[0])); index++)
    {
        arenas[index].operations = (double)reserved.blocks;
    }
    tb_bench_measure(bench, "vm", arenas, (sizeof(arenas) / sizeof(arenas[0])));
    tb_arena_destroy(reserved.arena);
    tb_arena_destroy(retaining.arena);
    tb_arena_destroy(chunked.arena);
}

/* --- the checking memory functions ------------------------------------------------ */

#define CHECKED_BLOCKS ((size_t)200000)

typedef struct checked_state
{
    tb_memory_functions functions;
    size_t blocks;
} checked_state;

/* Allocates and frees a block of 64 bytes, as the engine's allocation
 * functions would ask it to. */
static void run_blocks(void *context)
{
    const checked_state *const state = (const checked_state *)context;
    uint64_t total = 0;

    for (size_t index = 0; index < state->blocks; index++)
    {
        unsigned char *const block = (unsigned char *)state->functions.malloc_function(64);

        block[0] = (unsigned char)index;
        total += block[0];
        state->functions.free_function(block);
    }
    tb_bench_keep(total);
}

void tb_bench_memory_debug(tb_bench *bench)
{
    checked_state plain = TB_ZERO;
    checked_state checked = TB_ZERO;
    tb_bench_case cases[] = {
        {.name = "allocate 64 bytes and free them",
         .variant = "the engine's memory functions",
         .run = run_blocks},
        {.name = "allocate 64 bytes and free them",
         .variant = "the checking memory functions",
         .run = run_blocks},
    };

    if (!tb_bench_wants(bench, "memory_debug"))
    {
        return;
    }
    tb_memory_get_original_functions(&plain.functions);
    tb_memory_debug_get_functions(&checked.functions);
    plain.blocks = tb_bench_size(bench, CHECKED_BLOCKS);
    checked.blocks = plain.blocks;
    cases[0].context = &plain;
    cases[1].context = &checked;
    cases[0].operations = (double)plain.blocks;
    cases[1].operations = (double)checked.blocks;
    tb_bench_measure(bench, "memory_debug", cases, 2);
    (void)tb_memory_debug_reset();
}
