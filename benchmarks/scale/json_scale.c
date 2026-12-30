/* Serialization at scale: 100 MB of structured data written as JSON and
 * read back, as a stream and as a tree; and the largest document the data
 * model takes, loaded and saved.
 *
 * The dataset is records such as a tool exports: an id, a name, a position,
 * numbers, a flag and a list of tags, their values from a fixed seed. An
 * operation is a megabyte of JSON text, so the numbers are nanoseconds for
 * a megabyte, and the operations a second are megabytes a second.
 *
 * **What holds the memory.** The writer streams: it is given a sink that
 * counts what it is handed and keeps nothing, so writing holds only the
 * writer's buffer however much is written. The reader takes its text whole,
 * in memory, and that text is the benchmark's; beyond it the reader holds
 * its nesting. tb_json_parse() builds a tree of every value in an arena,
 * and tb_data_load() a document of typed nodes: run with `--memory` to see
 * what they hold, which is many times the text. */
#include "tb_bench.h"

#include "badger/arena.h"
#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/stream.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define JSON_SCALE_BYTES UINT64_C(100000000)
/* The data model reads a document of at most 64 MiB: half the scale. */
#define JSON_SCALE_DOCUMENT_BYTES UINT64_C(50000000)
#define JSON_SCALE_BYTES_PER_MEGABYTE 1000000.0
#define JSON_SCALE_SEED UINT64_C(100)

/* Records written to learn how long one is, before the dataset's count is
 * chosen. */
#define JSON_SCALE_SAMPLE_RECORDS ((size_t)1000)

#define JSON_SCALE_FORMAT "bench-dataset"

/* A sink that keeps the bytes it is given in a block of a known size, or
 * only counts them when it has none. */
typedef struct json_sink
{
    unsigned char *bytes; /* Where to keep them, or NULL to keep none. */
    size_t capacity;
    uint64_t length; /* Bytes given so far. */
} json_sink;

static tb_stream_result sink_write(void *state, const void *bytes, size_t length,
                                   size_t *transferred)
{
    json_sink *const sink = (json_sink *)state;

    if (sink->bytes != NULL)
    {
        if (length > sink->capacity - (size_t)sink->length)
        {
            *transferred = 0;
            return TB_STREAM_NO_MEMORY;
        }
        memcpy(sink->bytes + sink->length, bytes, length);
    }
    sink->length += length;
    *transferred = length;
    return TB_STREAM_OK;
}

static tb_stream_result sink_release(void *state)
{
    (void)state;
    return TB_STREAM_OK;
}

static const tb_stream_functions json_sink_functions = {.write_bytes = sink_write,
                                                        .release = sink_release};

typedef struct json_scale
{
    size_t records;   /* Records of the dataset. */
    char *text;       /* The dataset as JSON. */
    size_t length;    /* Bytes of it. */
    tb_arena *arena;  /* Where the tree is built. */
    tb_arena *parsed; /* Where the tree that is written is kept. */
    const tb_json_value *tree;
    tb_data_registry *registry;
    tb_data_document *document;
} json_scale;

/* ---------------------------------------------------------------------------
 * The dataset.
 * ------------------------------------------------------------------------- */

static void write_key(tb_json_writer *writer, const char *key)
{
    (void)tb_json_write_key(writer, key, tb_str_length(key));
}

static void write_record(tb_json_writer *writer, size_t index, uint64_t *random)
{
    static const char *const tags[] = {"red", "green", "blue", "fast", "slow", "heavy"};
    const uint64_t value = tb_bench_random(random);
    char name[32] = {0};
    const size_t name_length = tb_fmt_buffer(name, sizeof(name), "item-%07zu", index);

    (void)tb_json_write_begin_object(writer);
    write_key(writer, "id");
    (void)tb_json_write_uint64(writer, index);
    write_key(writer, "name");
    (void)tb_json_write_string(writer, name, name_length);
    write_key(writer, "position");
    (void)tb_json_write_begin_array(writer);
    (void)tb_json_write_double(writer, (double)(value & 0xFFFFu) / 16.0);
    (void)tb_json_write_double(writer, (double)((value >> 16) & 0xFFFFu) / -8.0);
    (void)tb_json_write_double(writer, (double)((value >> 32) & 0xFFFFu) / 4.0);
    (void)tb_json_write_end_array(writer);
    write_key(writer, "health");
    (void)tb_json_write_int64(writer, (int64_t)(value % 101));
    write_key(writer, "speed");
    (void)tb_json_write_double(writer, (double)(value % 1000) / 100.0);
    write_key(writer, "enabled");
    (void)tb_json_write_bool(writer, (value & 1u) != 0);
    write_key(writer, "tags");
    (void)tb_json_write_begin_array(writer);
    (void)tb_json_write_string(writer, tags[value % 6], tb_str_length(tags[value % 6]));
    (void)tb_json_write_string(writer, tags[(value >> 8) % 6],
                               tb_str_length(tags[(value >> 8) % 6]));
    (void)tb_json_write_end_array(writer);
    (void)tb_json_write_end_object(writer);
}

/* Write the dataset of so many records to a sink, a value at a time, as a
 * file of the data model's is: its format, its version, and its records. */
static void write_dataset(json_sink *sink, size_t records)
{
    tb_stream stream = {.functions = &json_sink_functions, .state = sink};
    tb_json_writer *const writer = tb_json_writer_create(&stream, TB_JSON_COMPACT, NULL);
    uint64_t random = JSON_SCALE_SEED;

    (void)tb_json_write_begin_object(writer);
    write_key(writer, "format");
    (void)tb_json_write_string(writer, JSON_SCALE_FORMAT, tb_str_length(JSON_SCALE_FORMAT));
    write_key(writer, "version");
    (void)tb_json_write_int64(writer, 1);
    write_key(writer, "items");
    (void)tb_json_write_begin_array(writer);
    for (size_t index = 0; index < records; index++)
    {
        write_record(writer, index, &random);
    }
    (void)tb_json_write_end_array(writer);
    (void)tb_json_write_end_object(writer);
    (void)tb_json_writer_finish(writer);
    tb_json_writer_destroy(writer);
}

/* Make the dataset whose text is about `bytes` long, and keep the text. */
static void make_dataset(json_scale *scale, uint64_t bytes)
{
    json_sink counter = {0};
    json_sink keeper = {0};

    write_dataset(&counter, JSON_SCALE_SAMPLE_RECORDS);
    scale->records = (size_t)(bytes * JSON_SCALE_SAMPLE_RECORDS / counter.length);
    if (scale->records == 0)
    {
        scale->records = 1;
    }
    counter.length = 0;
    write_dataset(&counter, scale->records);
    keeper.capacity = (size_t)counter.length;
    keeper.bytes = (unsigned char *)tb_malloc(keeper.capacity);
    write_dataset(&keeper, scale->records);
    scale->text = (char *)keeper.bytes;
    scale->length = keeper.capacity;
}

static void free_dataset(json_scale *scale)
{
    tb_free(scale->text);
    scale->text = NULL;
    scale->length = 0;
}

/* ---------------------------------------------------------------------------
 * JSON.
 * ------------------------------------------------------------------------- */

static void run_write_stream(void *context)
{
    const json_scale *const scale = (const json_scale *)context;
    json_sink counter = {0};

    write_dataset(&counter, scale->records);
    tb_bench_keep(counter.length);
}

static void run_read_stream(void *context)
{
    const json_scale *const scale = (const json_scale *)context;
    tb_json_reader *const reader = tb_json_reader_create(scale->text, scale->length, NULL, NULL);
    uint64_t events = 0;

    for (;;)
    {
        tb_json_token token = TB_ZERO;

        if (tb_json_reader_next(reader, &token) != TB_JSON_OK || token.event == TB_JSON_EVENT_END)
        {
            break;
        }
        events++;
    }
    tb_json_reader_destroy(reader);
    tb_bench_keep(events);
}

static void run_read_tree(void *context)
{
    const json_scale *const scale = (const json_scale *)context;
    const tb_json_value *root = NULL;

    tb_arena_reset(scale->arena);
    (void)tb_json_parse(scale->text, scale->length, NULL, scale->arena, &root, NULL);
    tb_bench_keep(root == NULL ? 0 : tb_json_count(root));
}

static void run_write_tree(void *context)
{
    const json_scale *const scale = (const json_scale *)context;
    json_sink counter = {0};
    tb_stream stream = {.functions = &json_sink_functions, .state = &counter};
    tb_json_writer *const writer = tb_json_writer_create(&stream, TB_JSON_COMPACT, NULL);

    (void)tb_json_write_value(writer, scale->tree);
    (void)tb_json_writer_finish(writer);
    tb_json_writer_destroy(writer);
    tb_bench_keep(counter.length);
}

static void measure_json(tb_bench *bench, json_scale *scale)
{
    tb_bench_case cases[4] = {
        {.name = "100 MB of JSON, a megabyte: written a value at a time, to a sink that keeps "
                 "nothing",
         .variant = "tb_json_write_*",
         .run = run_write_stream},
        {.name = "100 MB of JSON, a megabyte: read an event at a time, from text in memory",
         .variant = "tb_json_reader_next",
         .run = run_read_stream},
        {.name = "100 MB of JSON, a megabyte: read into a tree",
         .variant = "tb_json_parse",
         .run = run_read_tree},
        {.name = "100 MB of JSON, a megabyte: a tree written, to a sink that keeps nothing",
         .variant = "tb_json_write_value",
         .run = run_write_tree},
    };

    make_dataset(scale, tb_bench_bytes(bench, JSON_SCALE_BYTES));
    for (size_t index = 0; index < 4; index++)
    {
        cases[index].operations = (double)scale->length / JSON_SCALE_BYTES_PER_MEGABYTE;
        cases[index].context = scale;
    }
    scale->arena = tb_arena_create(0);
    /* One at a time: each case's memory is then its own. */
    tb_bench_measure(bench, "scale_json", &cases[0], 1);
    tb_bench_measure(bench, "scale_json", &cases[1], 1);
    tb_bench_measure(bench, "scale_json", &cases[2], 1);
    tb_arena_destroy(scale->arena);
    scale->parsed = tb_arena_create(0);
    (void)tb_json_parse(scale->text, scale->length, NULL, scale->parsed, &scale->tree, NULL);
    if (scale->tree != NULL)
    {
        tb_bench_measure(bench, "scale_json", &cases[3], 1);
    }
    tb_arena_destroy(scale->parsed);
    free_dataset(scale);
}

/* ---------------------------------------------------------------------------
 * The data model.
 * ------------------------------------------------------------------------- */

/* The dataset's format: a list of records, each field of the kind the
 * dataset writes. */
static tb_data_registry *make_registry(void)
{
    static const tb_data_field_info record_fields[] = {
        {.name = "id", .kind = TB_DATA_KIND_INT},
        {.name = "name", .kind = TB_DATA_KIND_STRING},
        {.name = "position", .kind = TB_DATA_KIND_VEC3},
        {.name = "health", .kind = TB_DATA_KIND_INT},
        {.name = "speed", .kind = TB_DATA_KIND_FLOAT},
        {.name = "enabled", .kind = TB_DATA_KIND_BOOL},
        {.name = "tags", .kind = TB_DATA_KIND_LIST, .element_kind = TB_DATA_KIND_STRING},
    };
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_type *record = NULL;
    tb_data_type *root = NULL;

    (void)tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "bench.record"),
                              &record);
    for (size_t index = 0; index < sizeof(record_fields) / sizeof(record_fields[0]); index++)
    {
        (void)tb_data_add_field(record, &record_fields[index]);
    }
    (void)tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "bench.dataset"),
                              &root);
    (void)tb_data_add_field(
        root, TB_TEMPORARY(tb_data_field_info, .name = "items", .kind = TB_DATA_KIND_LIST,
                           .element_kind = TB_DATA_KIND_STRUCT, .type = "bench.record"));
    (void)tb_data_define_format(registry,
                                TB_TEMPORARY(tb_data_format_info, .name = JSON_SCALE_FORMAT,
                                             .version = 1, .root_type = "bench.dataset"));
    return registry;
}

static void run_load_document(void *context)
{
    json_scale *const scale = (json_scale *)context;

    (void)tb_data_load(scale->registry, scale->text, scale->length, NULL, &scale->document, NULL);
    tb_bench_keep(scale->document != NULL ? 1 : 0);
}

static void destroy_document(void *context)
{
    json_scale *const scale = (json_scale *)context;

    if (scale->document != NULL)
    {
        tb_data_document_destroy(scale->document);
    }
    scale->document = NULL;
}

static void run_save_document(void *context)
{
    const json_scale *const scale = (const json_scale *)context;
    json_sink counter = {0};
    tb_stream stream = {.functions = &json_sink_functions, .state = &counter};

    (void)tb_data_save(scale->document, &stream);
    tb_bench_keep(counter.length);
}

static void measure_documents(tb_bench *bench, json_scale *scale)
{
    tb_bench_case load = {.name = "a data-model document of 50 MB, a megabyte: loaded, checked "
                                  "and filled in",
                          .variant = "tb_data_load",
                          .run = run_load_document,
                          .teardown = destroy_document};
    tb_bench_case save = {.name = "a data-model document of 50 MB, a megabyte: saved, to a sink "
                                  "that keeps nothing",
                          .variant = "tb_data_save",
                          .run = run_save_document};

    make_dataset(scale, tb_bench_bytes(bench, JSON_SCALE_DOCUMENT_BYTES));
    scale->registry = make_registry();
    load.operations = (double)scale->length / JSON_SCALE_BYTES_PER_MEGABYTE;
    load.context = scale;
    save.operations = load.operations;
    save.context = scale;
    tb_bench_measure(bench, "scale_json", &load, 1);
    (void)tb_data_load(scale->registry, scale->text, scale->length, NULL, &scale->document, NULL);
    if (scale->document != NULL)
    {
        tb_bench_measure(bench, "scale_json", &save, 1);
    }
    else
    {
        tb_bench_skip(bench, "scale_json", "saving a document: the data model did not load it");
    }
    destroy_document(scale);
    tb_data_registry_destroy(scale->registry);
    free_dataset(scale);
}

void tb_bench_scale_json(tb_bench *bench)
{
    json_scale scale = {0};

    if (!tb_bench_wants(bench, "scale_json"))
    {
        return;
    }
    measure_json(bench, &scale);
    measure_documents(bench, &scale);
}
