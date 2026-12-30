/* Streaming at scale: a gibibyte through a stream, 64 KiB at a time, from
 * and to memory and from and to a real file.
 *
 * An operation is a mebibyte, so the numbers are nanoseconds for a mebibyte
 * and the operations a second are mebibytes a second.
 *
 * **In memory** the gibibyte is a block of 64 MiB gone over sixteen times,
 * so that the benchmark holds 64 MiB and not a gibibyte: read through
 * tb_stream_open_memory(), and written into a tb_stream_open_buffer() that
 * grows from empty each time.
 *
 * **In a file** it is one file of a gibibyte in the system's temporary
 * directory, removed when the case is done, and left out, with a line that
 * says so, where the disk has under 4 GiB free. The writes are not flushed:
 * the bytes are in the system's cache when the stream closes. The file is
 * read just after it was written, so the system reads it from that cache,
 * and the number is the stream and the system's copy, not the disk. */
#include "tb_bench.h"

#include "native.h"

#include "badger/file.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/stream.h"

#include <stddef.h>
#include <stdint.h>

#define STREAM_SCALE_BYTES (UINT64_C(1) << 30)
#define STREAM_SCALE_BLOCK ((size_t)64 << 10)
#define STREAM_SCALE_MEMORY ((size_t)64 << 20)
#define STREAM_SCALE_BYTES_PER_MEBIBYTE 1048576.0
#define STREAM_SCALE_SEED UINT64_C(1073741824)

/* Room the disk must have before a gibibyte is written to it. */
#define STREAM_SCALE_DISK_FREE (UINT64_C(4) << 30)

typedef struct stream_scale
{
    uint64_t bytes;        /* Bytes a run moves in all. */
    size_t memory_bytes;   /* Bytes of the block in memory. */
    size_t passes;         /* Times the block is gone over. */
    unsigned char *memory; /* The block. */
    unsigned char *block;  /* 64 KiB that are written, or read into. */
    char *directory;
    char *path;
} stream_scale;

/* Bytes that do not repeat, so that nothing beneath can fold them. */
static void fill(unsigned char *bytes, size_t length, uint64_t seed)
{
    uint64_t random = seed;

    for (size_t index = 0; index + sizeof(uint64_t) <= length; index += sizeof(uint64_t))
    {
        const uint64_t value = tb_bench_random(&random);

        for (size_t byte = 0; byte < sizeof(uint64_t); byte++)
        {
            bytes[index + byte] = (unsigned char)(value >> (byte * 8));
        }
    }
}

/* Read a stream to its end, a block at a time. Returns the bytes read. */
static uint64_t drain(tb_stream *stream, unsigned char *block)
{
    uint64_t total = 0;

    for (;;)
    {
        size_t count = 0;

        if (tb_stream_read(stream, block, STREAM_SCALE_BLOCK, &count) != TB_STREAM_OK || count == 0)
        {
            break;
        }
        total += count;
    }
    return total;
}

/* Write so many bytes to a stream, a block at a time. Returns the bytes
 * written. */
static uint64_t pour(tb_stream *stream, const unsigned char *block, uint64_t bytes)
{
    uint64_t total = 0;

    while (total < bytes)
    {
        if (tb_stream_write_all(stream, block, STREAM_SCALE_BLOCK) != TB_STREAM_OK)
        {
            break;
        }
        total += STREAM_SCALE_BLOCK;
    }
    return total;
}

static void run_read_memory(void *context)
{
    const stream_scale *const scale = (const stream_scale *)context;
    uint64_t total = 0;

    for (size_t pass = 0; pass < scale->passes; pass++)
    {
        tb_stream stream = {0};

        tb_stream_open_memory(scale->memory, scale->memory_bytes, NULL, &stream);
        total += drain(&stream, scale->block);
        (void)tb_stream_close(&stream);
    }
    tb_bench_keep(total);
}

static void run_write_memory(void *context)
{
    const stream_scale *const scale = (const stream_scale *)context;
    uint64_t total = 0;

    for (size_t pass = 0; pass < scale->passes; pass++)
    {
        tb_stream stream = {0};

        tb_stream_open_buffer(NULL, &stream);
        total += pour(&stream, scale->block, scale->memory_bytes);
        (void)tb_stream_close(&stream);
    }
    tb_bench_keep(total);
}

static tb_path_view path_of(const stream_scale *scale)
{
    return TB_LITERAL(tb_path_view){scale->path, tb_str_length(scale->path)};
}

static void run_write_file(void *context)
{
    const stream_scale *const scale = (const stream_scale *)context;
    tb_stream stream = {0};

    if (tb_stream_open_file(path_of(scale), TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL,
                            &stream) != TB_FS_OK)
    {
        return;
    }
    tb_bench_keep(pour(&stream, scale->block, scale->bytes));
    (void)tb_stream_close(&stream);
}

static void run_read_file(void *context)
{
    const stream_scale *const scale = (const stream_scale *)context;
    tb_stream stream = {0};

    if (tb_stream_open_file(path_of(scale), TB_FILE_READ, NULL, &stream) != TB_FS_OK)
    {
        return;
    }
    tb_bench_keep(drain(&stream, scale->block));
    (void)tb_stream_close(&stream);
}

static void measure_memory(tb_bench *bench, stream_scale *scale)
{
    tb_bench_case cases[2] = {
        {.name = "1 GiB, a mebibyte: read from a stream over memory, 64 KiB at a time",
         .variant = "tb_stream_open_memory",
         .run = run_read_memory},
        {.name = "1 GiB, a mebibyte: written to a stream that grows in memory, 64 KiB at a time",
         .variant = "tb_stream_open_buffer",
         .run = run_write_memory},
    };

    scale->memory = (unsigned char *)tb_malloc(scale->memory_bytes);
    fill(scale->memory, scale->memory_bytes, STREAM_SCALE_SEED);
    for (size_t index = 0; index < 2; index++)
    {
        cases[index].operations = (double)scale->bytes / STREAM_SCALE_BYTES_PER_MEBIBYTE;
        cases[index].context = scale;
        tb_bench_measure(bench, "scale_stream", &cases[index], 1);
    }
    tb_free(scale->memory);
    scale->memory = NULL;
}

static void measure_file(tb_bench *bench, stream_scale *scale)
{
    tb_bench_case cases[2] = {
        {.name = "1 GiB, a mebibyte: written to a file through a stream, 64 KiB at a time",
         .variant = "tb_stream_open_file",
         .run = run_write_file},
        {.name = "1 GiB, a mebibyte: read from that file through a stream, 64 KiB at a time",
         .variant = "tb_stream_open_file",
         .run = run_read_file},
    };

    scale->directory = (char *)tb_calloc(TB_BENCH_PATH_CAPACITY, 1);
    scale->path = (char *)tb_calloc(TB_BENCH_PATH_CAPACITY, 1);
    if (!tb_bench_temp_directory(scale->directory) ||
        !tb_bench_temp_path(scale->directory, "stream.bin", scale->path))
    {
        tb_bench_skip(bench, "scale_stream",
                      "the file cases: no temporary directory could be made");
    }
    else
    {
        const uint64_t room = tb_bench_native_disk_free(scale->directory);

        if (room == UINT64_MAX || room < STREAM_SCALE_DISK_FREE)
        {
            tb_bench_skip(bench, "scale_stream",
                          "the file cases: the temporary directory's disk has under 4 GiB free, "
                          "or does not say how much");
        }
        else
        {
            for (size_t index = 0; index < 2; index++)
            {
                cases[index].operations = (double)scale->bytes / STREAM_SCALE_BYTES_PER_MEBIBYTE;
                cases[index].context = scale;
                /* The write first: the read is of the file it leaves. */
                tb_bench_measure(bench, "scale_stream", &cases[index], 1);
            }
            (void)tb_fs_remove(path_of(scale));
        }
        (void)tb_fs_remove(
            TB_LITERAL(tb_path_view){scale->directory, tb_str_length(scale->directory)});
    }
    tb_free(scale->path);
    tb_free(scale->directory);
}

void tb_bench_scale_stream(tb_bench *bench)
{
    stream_scale scale = {0};

    if (!tb_bench_wants(bench, "scale_stream"))
    {
        return;
    }
    scale.bytes = tb_bench_bytes(bench, STREAM_SCALE_BYTES);
    scale.memory_bytes = STREAM_SCALE_MEMORY;
    if (scale.bytes < STREAM_SCALE_MEMORY)
    {
        scale.memory_bytes = (size_t)scale.bytes;
    }
    scale.passes = (size_t)(scale.bytes / scale.memory_bytes);
    scale.block = (unsigned char *)tb_malloc(STREAM_SCALE_BLOCK);
    fill(scale.block, STREAM_SCALE_BLOCK, STREAM_SCALE_SEED + 1);
    measure_memory(bench, &scale);
    measure_file(bench, &scale);
    tb_free(scale.block);
}
