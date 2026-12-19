/* file_transform: its commands, and the one way each of them runs.
 *
 * Every command is the same job: open an input and an output, copy the one
 * to the other through a stream that transforms what passes, and close
 * them. The job is where the program's policies live, once:
 *
 * - Memory is bounded. A job owns one block the copy goes through, and a
 *   transformation holds a fixed amount beside it, whatever the input.
 * - A named output is written beside itself, as "NAME.part", and takes its
 *   name only when it is whole: a failure or an interrupt leaves no partial
 *   file, and leaves a file that was there as it was.
 * - Failure has one shape: what could not be done, to what, and why, on
 *   the error stream, and a status that says which kind it was.
 * - A request to stop is asked for between two blocks, and ends the job as
 *   any failure does. */
#include "transform.h"

#include "badger/base64.h"
#include "badger/checksum.h"
#include "badger/cli.h"
#include "badger/deflate.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/sha256.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Bytes a job copies at a time. */
#define FT_BLOCK_SIZE ((size_t)64 * 1024)

/* Bytes a transformation gathers before it writes them on. */
#define FT_ROOM_SIZE ((size_t)16 * 1024)

/* What is added to an output's name while it is being written. */
#define FT_PARTIAL_SUFFIX ".part"

/* Bytes of input that one line of Base64 holds, and the characters it is. */
#define FT_BASE64_LINE_BYTES 57u
#define FT_BASE64_LINE_CHARACTERS 76u

/* What the whole program shares: what it was given, and how much it says. */
typedef struct ft_program
{
    const ft_application *application;
    tb_log *log;
    size_t verbose;
    bool quiet;
} ft_program;

/* ---------------------------------------------------------------------------
 * Room: what a transformation writes is gathered, and passed on in pieces
 * of a useful size, so that a stream that writes at once is not written a
 * line at a time.
 * ------------------------------------------------------------------------- */

typedef struct ft_room
{
    tb_stream *sink; /* Borrowed: where the bytes go on to. */
    size_t used;
    unsigned char bytes[FT_ROOM_SIZE];
} ft_room;

static tb_stream_result ft_room_flush(ft_room *room)
{
    const size_t used = room->used;
    room->used = 0;
    if (used == 0)
    {
        return TB_STREAM_OK;
    }
    return tb_stream_write_all(room->sink, room->bytes, used);
}

static tb_stream_result ft_room_put(ft_room *room, const void *bytes, size_t length)
{
    const unsigned char *next = bytes;
    while (length > 0)
    {
        if (room->used == sizeof(room->bytes))
        {
            const tb_stream_result flushed = ft_room_flush(room);
            if (flushed != TB_STREAM_OK)
            {
                return flushed;
            }
        }
        const size_t space = sizeof(room->bytes) - room->used;
        const size_t piece = length < space ? length : space;
        memcpy(room->bytes + room->used, next, piece);
        room->used += piece;
        next += piece;
        length -= piece;
    }
    return TB_STREAM_OK;
}

/* ---------------------------------------------------------------------------
 * Line endings: a stream that rewrites every line ending that passes as
 * the one asked for. "\r\n" and "\n" end a line; a "\r" alone is data.
 * ------------------------------------------------------------------------- */

typedef struct ft_lines
{
    ft_room room;
    const char *ending; /* "\n" or "\r\n". */
    size_t ending_length;
    /* A "\r" was the last byte seen: it is a line ending's first half if
     * "\n" follows, and data if anything else does. */
    bool held_return;
} ft_lines;

static tb_stream_result ft_lines_write(void *state, const void *bytes, size_t length,
                                       size_t *transferred)
{
    ft_lines *lines = state;
    const char *text = bytes;
    size_t index = 0;
    tb_stream_result result = TB_STREAM_OK;

    *transferred = 0;
    while (index < length && result == TB_STREAM_OK)
    {
        if (lines->held_return)
        {
            lines->held_return = false;
            if (text[index] == '\n')
            {
                index += 1;
                result = ft_room_put(&lines->room, lines->ending, lines->ending_length);
                continue;
            }
            result = ft_room_put(&lines->room, "\r", 1);
            continue;
        }
        /* The next byte that may be part of a line ending. */
        const char *const feed = memchr(text + index, '\n', length - index);
        const size_t until_feed = feed != NULL ? (size_t)(feed - (text + index)) : length - index;
        const char *const carriage = memchr(text + index, '\r', until_feed);
        const size_t plain = carriage != NULL ? (size_t)(carriage - (text + index)) : until_feed;
        result = ft_room_put(&lines->room, text + index, plain);
        index += plain;
        if (result != TB_STREAM_OK || index == length)
        {
            continue;
        }
        if (text[index] == '\r')
        {
            lines->held_return = true;
        }
        else
        {
            result = ft_room_put(&lines->room, lines->ending, lines->ending_length);
        }
        index += 1;
    }
    if (result == TB_STREAM_OK)
    {
        *transferred = length;
    }
    return result;
}

static tb_stream_result ft_lines_release(void *state)
{
    ft_lines *lines = state;
    tb_stream_result result = TB_STREAM_OK;
    if (lines->held_return)
    {
        result = ft_room_put(&lines->room, "\r", 1);
    }
    if (result == TB_STREAM_OK)
    {
        result = ft_room_flush(&lines->room);
    }
    tb_free(lines);
    return result;
}

static const tb_stream_functions ft_lines_functions = {.write_bytes = ft_lines_write,
                                                       .release = ft_lines_release};

static void ft_lines_open(tb_stream *sink, bool to_crlf, tb_stream *stream)
{
    ft_lines *lines = tb_calloc(1, sizeof(*lines));
    lines->room.sink = sink;
    lines->ending = to_crlf ? "\r\n" : "\n";
    lines->ending_length = to_crlf ? 2 : 1;
    stream->functions = &ft_lines_functions;
    stream->state = lines;
}

/* ---------------------------------------------------------------------------
 * Base64, written: a stream that encodes what passes, in lines of 76
 * characters, as MIME and the `base64` program write it.
 * ------------------------------------------------------------------------- */

typedef struct ft_encode
{
    ft_room room;
    unsigned char held[FT_BASE64_LINE_BYTES]; /* Less than a line's worth, waiting. */
    size_t held_count;
} ft_encode;

static tb_stream_result ft_encode_line(ft_encode *encode, const unsigned char *bytes, size_t count)
{
    char text[FT_BASE64_LINE_CHARACTERS + 1] = {0};
    size_t written = 0;
    if (tb_base64_encode(bytes, count, 0, text, FT_BASE64_LINE_CHARACTERS, &written) !=
        TB_BASE64_OK)
    {
        return TB_STREAM_INVALID;
    }
    text[written] = '\n';
    return ft_room_put(&encode->room, text, written + 1);
}

static tb_stream_result ft_encode_write(void *state, const void *bytes, size_t length,
                                        size_t *transferred)
{
    ft_encode *encode = state;
    const unsigned char *next = bytes;
    size_t left = length;
    tb_stream_result result = TB_STREAM_OK;

    *transferred = 0;
    if (encode->held_count > 0)
    {
        const size_t wanted = FT_BASE64_LINE_BYTES - encode->held_count;
        const size_t taken = left < wanted ? left : wanted;
        memcpy(encode->held + encode->held_count, next, taken);
        encode->held_count += taken;
        next += taken;
        left -= taken;
        if (encode->held_count == FT_BASE64_LINE_BYTES)
        {
            encode->held_count = 0;
            result = ft_encode_line(encode, encode->held, FT_BASE64_LINE_BYTES);
        }
    }
    while (left >= FT_BASE64_LINE_BYTES && result == TB_STREAM_OK)
    {
        result = ft_encode_line(encode, next, FT_BASE64_LINE_BYTES);
        next += FT_BASE64_LINE_BYTES;
        left -= FT_BASE64_LINE_BYTES;
    }
    if (result != TB_STREAM_OK)
    {
        return result;
    }
    memcpy(encode->held + encode->held_count, next, left);
    encode->held_count += left;
    *transferred = length;
    return TB_STREAM_OK;
}

static tb_stream_result ft_encode_release(void *state)
{
    ft_encode *encode = state;
    tb_stream_result result = TB_STREAM_OK;
    if (encode->held_count > 0)
    {
        result = ft_encode_line(encode, encode->held, encode->held_count);
    }
    if (result == TB_STREAM_OK)
    {
        result = ft_room_flush(&encode->room);
    }
    tb_free(encode);
    return result;
}

static const tb_stream_functions ft_encode_functions = {.write_bytes = ft_encode_write,
                                                        .release = ft_encode_release};

static void ft_encode_open(tb_stream *sink, tb_stream *stream)
{
    ft_encode *encode = tb_calloc(1, sizeof(*encode));
    encode->room.sink = sink;
    stream->functions = &ft_encode_functions;
    stream->state = encode;
}

/* ---------------------------------------------------------------------------
 * Base64, read: a stream that decodes what passes, four characters at a
 * time, skipping the white space that lines of it have. Text that is not
 * Base64, or that ends part of the way through four, is malformed.
 * ------------------------------------------------------------------------- */

typedef struct ft_decode
{
    ft_room room;
    char held[4];
    size_t held_count;
    bool ended; /* Padding was read: nothing but white space may follow. */
} ft_decode;

static bool ft_is_space(char character)
{
    return character == ' ' || character == '\t' || character == '\r' || character == '\n';
}

static tb_stream_result ft_decode_write(void *state, const void *bytes, size_t length,
                                        size_t *transferred)
{
    ft_decode *decode = state;
    const char *text = bytes;

    *transferred = 0;
    for (size_t index = 0; index < length; index++)
    {
        unsigned char decoded[3] = {0};
        size_t written = 0;
        if (ft_is_space(text[index]))
        {
            continue;
        }
        if (decode->ended)
        {
            return TB_STREAM_MALFORMED;
        }
        decode->held[decode->held_count] = text[index];
        decode->held_count += 1;
        if (decode->held_count < sizeof(decode->held))
        {
            continue;
        }
        decode->held_count = 0;
        decode->ended = decode->held[3] == '=';
        if (tb_base64_decode(decode->held, sizeof(decode->held), 0, decoded, sizeof(decoded),
                             &written, NULL) != TB_BASE64_OK)
        {
            return TB_STREAM_MALFORMED;
        }
        const tb_stream_result put = ft_room_put(&decode->room, decoded, written);
        if (put != TB_STREAM_OK)
        {
            return put;
        }
    }
    *transferred = length;
    return TB_STREAM_OK;
}

static tb_stream_result ft_decode_release(void *state)
{
    ft_decode *decode = state;
    tb_stream_result result = ft_room_flush(&decode->room);
    if (result == TB_STREAM_OK && decode->held_count != 0)
    {
        result = TB_STREAM_MALFORMED;
    }
    tb_free(decode);
    return result;
}

static const tb_stream_functions ft_decode_functions = {.write_bytes = ft_decode_write,
                                                        .release = ft_decode_release};

static void ft_decode_open(tb_stream *sink, tb_stream *stream)
{
    ft_decode *decode = tb_calloc(1, sizeof(*decode));
    decode->room.sink = sink;
    stream->functions = &ft_decode_functions;
    stream->state = decode;
}

/* ---------------------------------------------------------------------------
 * A checksum: a stream that keeps nothing of what passes but its digest.
 * ------------------------------------------------------------------------- */

typedef enum ft_algorithm
{
    FT_CRC32,
    FT_ADLER32,
    FT_SHA256
} ft_algorithm;

static const char *const ft_algorithm_names[] = {"crc32", "adler32", "sha256"};

/* Characters of the longest digest, as hexadecimal, and its terminator. */
#define FT_DIGEST_TEXT_CAPACITY (2 * TB_SHA256_SIZE + 1)

typedef struct ft_digest
{
    ft_algorithm algorithm;
    uint32_t sum;
    tb_sha256_state sha256;
} ft_digest;

static tb_stream_result ft_digest_write(void *state, const void *bytes, size_t length,
                                        size_t *transferred)
{
    ft_digest *digest = state;
    if (digest->algorithm == FT_CRC32)
    {
        digest->sum = tb_crc32_update(digest->sum, bytes, length);
    }
    else if (digest->algorithm == FT_ADLER32)
    {
        digest->sum = tb_adler32_update(digest->sum, bytes, length);
    }
    else
    {
        tb_sha256_update(&digest->sha256, bytes, length);
    }
    *transferred = length;
    return TB_STREAM_OK;
}

/* The digest is the caller's, and outlives the stream: nothing to release. */
static tb_stream_result ft_digest_release(void *state)
{
    (void)state;
    return TB_STREAM_OK;
}

static const tb_stream_functions ft_digest_functions = {.write_bytes = ft_digest_write,
                                                        .release = ft_digest_release};

static void ft_digest_open(ft_digest *digest, ft_algorithm algorithm, tb_stream *stream)
{
    digest->algorithm = algorithm;
    digest->sum = algorithm == FT_ADLER32 ? TB_ADLER32_INITIAL : TB_CRC32_INITIAL;
    tb_sha256_init(&digest->sha256);
    stream->functions = &ft_digest_functions;
    stream->state = digest;
}

/* The digest of everything that passed, as hexadecimal. */
static void ft_digest_text(ft_digest *digest, char text[FT_DIGEST_TEXT_CAPACITY])
{
    uint8_t bytes[TB_SHA256_SIZE] = {0};
    if (digest->algorithm != FT_SHA256)
    {
        (void)tb_fmt_buffer(text, FT_DIGEST_TEXT_CAPACITY, "%08x", (unsigned)digest->sum);
        return;
    }
    tb_sha256_final(&digest->sha256, bytes);
    for (size_t index = 0; index < TB_SHA256_SIZE; index++)
    {
        (void)tb_fmt_buffer(text + 2 * index, 3, "%02x", (unsigned)bytes[index]);
    }
}

/* ---------------------------------------------------------------------------
 * A job: one input, one output, and what is done between them.
 * ------------------------------------------------------------------------- */

typedef struct ft_job
{
    const ft_program *program;
    const tb_command_call *call;
    const char *input_name;  /* A file; NULL for the application's input. */
    const char *output_name; /* A file; NULL for the application's output. */
    /* What the input holds when it is not what the command reads, for the
     * error: "gzip data". NULL for a command that reads anything. */
    const char *format;
    const char *label;   /* What the job does, for its progress: "compressing". */
    bool measure_output; /* Progress counts what is written, of no known total. */

    tb_stream input_file;  /* Open when the input is a file. */
    tb_stream output_file; /* Open when the output is a file: the partial one. */
    tb_stream *input;
    tb_stream *output;
    char *partial_name;   /* Owned: the output's name while it is written. */
    unsigned char *block; /* Owned: what the copy goes through. */
    tb_progress progress;
    uint64_t copied;
} ft_job;

/* Report a failure in the program's one shape, and return its status: what
 * could not be done, to which file, or to which standard stream when
 * `file` is NULL, and why. */
static ft_status ft_fail(const ft_job *job, ft_status status, const char *action, const char *file,
                         const char *stream, const char *reason)
{
    if (file != NULL)
    {
        tb_command_error(job->call, "%s '%s': %s", action, file, reason);
    }
    else
    {
        tb_command_error(job->call, "%s %s: %s", action, stream, reason);
    }
    return status;
}

static const char *ft_input_subject(const ft_job *job)
{
    return job->input_name != NULL ? job->input_name : "standard input";
}

static const char *ft_output_subject(const ft_job *job)
{
    return job->output_name != NULL ? job->output_name : "standard output";
}

/* A name on the command line, or none: "-" is the standard stream. */
static const char *ft_file_name(const char *name)
{
    if (name == NULL || tb_str_equal(name, "-"))
    {
        return NULL;
    }
    return name;
}

static void ft_job_begin_progress(ft_job *job)
{
    const ft_application *application = job->program->application;
    tb_progress_options options = TB_PROGRESS_OPTIONS_INIT;
    uint64_t size = 0;

    options.label = job->label;
    options.bytes = true;
    options.clock = application->clock;
    options.clock_context = application->clock_context;
    if (!job->measure_output && tb_stream_size(job->input, &size) == TB_STREAM_OK)
    {
        options.total = size;
    }
    if (application->progress_sink != NULL)
    {
        options.sink = application->progress_sink;
        options.sink_context = application->progress_context;
        options.mode = application->progress_mode;
        tb_progress_begin(&job->progress, &options);
    }
    else if (job->program->quiet)
    {
        tb_progress_begin(&job->progress, &options);
    }
    else
    {
        (void)tb_progress_begin_standard(&job->progress, &options, TB_PROCESS_ERROR,
                                         TB_PROGRESS_SILENT);
    }
}

/* Open the job's input and output. On a failure it is reported, and what
 * was opened is left for ft_job_end() to close. */
static ft_status ft_job_begin(ft_job *job)
{
    const ft_application *application = job->program->application;

    job->input = application->input;
    job->output = application->output;
    if (job->input_name != NULL)
    {
        const tb_fs_result opened = tb_stream_open_file(tb_path_from_string(job->input_name),
                                                        TB_FILE_READ, NULL, &job->input_file);
        if (opened != TB_FS_OK)
        {
            return ft_fail(job, FT_INPUT, "cannot open", job->input_name, NULL,
                           tb_fs_result_name(opened));
        }
        job->input = &job->input_file;
    }
    if (job->output_name != NULL)
    {
        job->partial_name = tb_str_cat(NULL, job->output_name, FT_PARTIAL_SUFFIX);
        const tb_fs_result made = tb_stream_open_file(
            tb_path_from_string(job->partial_name),
            TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL, &job->output_file);
        if (made != TB_FS_OK)
        {
            return ft_fail(job, FT_OUTPUT, "cannot create", job->partial_name, NULL,
                           tb_fs_result_name(made));
        }
        job->output = &job->output_file;
    }
    job->block = tb_malloc(FT_BLOCK_SIZE);
    ft_job_begin_progress(job);
    (void)tb_log_info(job->program->log, "%s: %s to %s", job->label, ft_input_subject(job),
                      ft_output_subject(job));
    return FT_OK;
}

static void ft_job_progress(uint64_t copied, void *context)
{
    ft_job *job = context;
    tb_progress_update(&job->progress, copied);
}

/* What a failed copy means to the program's user. */
static ft_status ft_copy_failure(const ft_job *job, tb_stream_result result,
                                 tb_stream_copy_side side)
{
    if (result == TB_STREAM_CANCELLED)
    {
        return ft_fail(job, FT_CANCELLED, "stopped while writing", job->output_name,
                       "standard output", "the program was asked to stop");
    }
    if (job->format != NULL && (result == TB_STREAM_MALFORMED ||
                                (result == TB_STREAM_END && side == TB_STREAM_COPY_SOURCE)))
    {
        return ft_fail(job, FT_DATA, "cannot read", job->input_name, "standard input", job->format);
    }
    if (side == TB_STREAM_COPY_SOURCE)
    {
        return ft_fail(job, FT_INPUT, "cannot read", job->input_name, "standard input",
                       tb_stream_result_name(result));
    }
    return ft_fail(job, FT_OUTPUT, "cannot write", job->output_name, "standard output",
                   tb_stream_result_name(result));
}

/* Copy a stream to another, a block at a time, asking between blocks
 * whether to stop, and showing how far it is. */
static ft_status ft_job_copy(ft_job *job, tb_stream *source, tb_stream *sink)
{
    tb_stream_copy_options options = TB_STREAM_COPY_OPTIONS_INIT;
    tb_stream_copy_outcome outcome = {0};

    options.buffer = job->block;
    options.capacity = FT_BLOCK_SIZE;
    options.cancel = job->program->application->cancel;
    options.progress = ft_job_progress;
    options.progress_context = job;
    const tb_stream_result result = tb_stream_copy_with(source, sink, &options, &outcome);
    job->copied = outcome.copied;
    if (result != TB_STREAM_OK)
    {
        return ft_copy_failure(job, result, outcome.failed);
    }
    return FT_OK;
}

/* Copy the job's input into a stream that transforms it on the way to the
 * output, and close that stream, which finishes what it writes. */
static ft_status ft_job_through(ft_job *job, tb_stream *transforming)
{
    ft_status status = ft_job_copy(job, job->input, transforming);
    const tb_stream_result closed = tb_stream_close(transforming);
    if (status == FT_OK && closed != TB_STREAM_OK)
    {
        status = ft_copy_failure(job, closed, TB_STREAM_COPY_DESTINATION);
    }
    return status;
}

/* Give a whole output its name, or take a partial one away. */
static ft_status ft_job_keep_output(ft_job *job, ft_status status)
{
    const tb_path_view partial = tb_path_from_string(job->partial_name);
    tb_stream_result closed = TB_STREAM_OK;

    if (status == FT_OK)
    {
        closed = tb_stream_flush(&job->output_file);
    }
    const tb_stream_result released = tb_stream_close(&job->output_file);
    if (closed == TB_STREAM_OK)
    {
        closed = released;
    }
    if (status == FT_OK && closed != TB_STREAM_OK)
    {
        status = ft_fail(job, FT_OUTPUT, "cannot write", job->partial_name, NULL,
                         tb_stream_result_name(closed));
    }
    if (status == FT_OK)
    {
        const tb_fs_result renamed = tb_fs_rename(partial, tb_path_from_string(job->output_name));
        if (renamed != TB_FS_OK)
        {
            status = ft_fail(job, FT_OUTPUT, "cannot replace", job->output_name, NULL,
                             tb_fs_result_name(renamed));
        }
    }
    if (status != FT_OK)
    {
        (void)tb_fs_remove(partial);
    }
    return status;
}

/* End the job: close what it opened, keep or discard its output, and
 * release what it owns. Returns the job's status. */
static ft_status ft_job_end(ft_job *job, ft_status status)
{
    if (status == FT_OK)
    {
        tb_progress_finish(&job->progress);
    }
    else
    {
        tb_progress_cancel(&job->progress);
    }
    if (job->input_file.functions != NULL)
    {
        (void)tb_stream_close(&job->input_file);
    }
    if (job->output_file.functions != NULL)
    {
        status = ft_job_keep_output(job, status);
    }
    else if (status == FT_OK && tb_stream_flush(job->output) != TB_STREAM_OK)
    {
        /* The application's output, which is not this job's to close. */
        status = ft_fail(job, FT_OUTPUT, "cannot write", NULL, "standard output",
                         "the stream could not be flushed");
    }
    if (status == FT_OK)
    {
        (void)tb_log_info(job->program->log, "%s: done, %llu bytes", job->label,
                          (unsigned long long)job->copied);
    }
    tb_str_free(NULL, job->partial_name);
    tb_free(job->block);
    job->partial_name = NULL;
    job->block = NULL;
    return status;
}

/* ---------------------------------------------------------------------------
 * The commands. Each declares its command line, reads it, and runs a job.
 * ------------------------------------------------------------------------- */

/* What every command's command line has, with where a configuration file's
 * text is kept while the command runs. */
typedef struct ft_common
{
    const char *input;
    const char *output;
    const char *config;
    tb_fs_buffer config_storage;
} ft_common;

/* The number of options every command begins with. */
#define FT_COMMON_OPTION_COUNT 3u

/* Fill the options every command begins with. */
static void ft_common_options(tb_cli_option *options, ft_common *common)
{
    options[0] =
        (tb_cli_option){.name = "INPUT",
                        .text = &common->input,
                        .help = "The file to read; standard input when it is left out, or \"-\"."};
    options[1] = (tb_cli_option){
        .short_name = 'o',
        .long_name = "output",
        .name = "FILE",
        .text = &common->output,
        .help = "The file to write, which takes its name only once it is whole; standard "
                "output when it is left out, or \"-\"."};
    options[2] = (tb_cli_option){
        .long_name = "config",
        .name = "FILE",
        .text = &common->config,
        .environment = "FILE_TRANSFORM_CONFIG",
        .help = "A file of KEY=VALUE lines that give options their values, below the "
                "environment and the command line."};
}

/* Read a command's command line. Returns false when the command does not
 * run, with the status to exit with: help was written, or what is wrong. */
static bool ft_parse(const tb_command_call *call, const char *description,
                     const tb_cli_option *options, size_t option_count, ft_common *common,
                     int *status)
{
    const tb_cli_command command = {.name = call->name,
                                    .description = description,
                                    .options = options,
                                    .option_count = option_count,
                                    .config_path = &common->config,
                                    .config_storage = &common->config_storage};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        *status = tb_command_finish(call, &outcome);
        return false;
    }
    return true;
}

static ft_job ft_job_for(const tb_command_call *call, const ft_common *common, const char *label)
{
    ft_job job = {0};
    job.program = call->context;
    job.call = call;
    job.input_name = ft_file_name(common->input);
    job.output_name = ft_file_name(common->output);
    job.label = label;
    return job;
}

static int ft_command_lines(const tb_command_call *call)
{
    static const char *const endings[] = {"lf", "crlf"};
    ft_common common = {0};
    size_t ending = 0;
    tb_cli_option options[FT_COMMON_OPTION_COUNT + 1] = {0};
    int status = FT_OK;

    ft_common_options(options, &common);
    options[FT_COMMON_OPTION_COUNT] =
        (tb_cli_option){.short_name = 't',
                        .long_name = "to",
                        .choice = &ending,
                        .choices = endings,
                        .choice_count = TB_CLI_COUNT_OF(endings),
                        .environment = "FILE_TRANSFORM_LINE_ENDING",
                        .config_key = "line-ending",
                        .help = "The line ending to write: \"lf\" as Linux and macOS use, or "
                                "\"crlf\" as Windows does."};
    if (ft_parse(call,
                 "Rewrite every line ending as the one asked for. A carriage return that "
                 "no line feed follows is left as it is.\n\n",
                 options, TB_CLI_COUNT_OF(options), &common, &status))
    {
        ft_job job = ft_job_for(call, &common, "converting");
        status = ft_job_begin(&job);
        if (status == FT_OK)
        {
            tb_stream converting = {0};
            ft_lines_open(job.output, ending == 1, &converting);
            status = ft_job_through(&job, &converting);
        }
        status = ft_job_end(&job, status);
    }
    tb_fs_buffer_free(&common.config_storage);
    return status;
}

static int ft_command_base64(const tb_command_call *call)
{
    ft_common common = {0};
    bool decode = false;
    tb_cli_option options[FT_COMMON_OPTION_COUNT + 1] = {0};
    int status = FT_OK;

    ft_common_options(options, &common);
    options[FT_COMMON_OPTION_COUNT] =
        (tb_cli_option){.short_name = 'd',
                        .long_name = "decode",
                        .flag = &decode,
                        .help = "Read Base64 and write the bytes it encodes."};
    if (ft_parse(call,
                 "Write the input as Base64, in lines of 76 characters; or, with --decode, "
                 "read Base64 and write the bytes it encodes.\n\n",
                 options, TB_CLI_COUNT_OF(options), &common, &status))
    {
        ft_job job = ft_job_for(call, &common, decode ? "decoding" : "encoding");
        job.format = decode ? "it is not Base64" : NULL;
        status = ft_job_begin(&job);
        if (status == FT_OK)
        {
            tb_stream coding = {0};
            if (decode)
            {
                ft_decode_open(job.output, &coding);
            }
            else
            {
                ft_encode_open(job.output, &coding);
            }
            status = ft_job_through(&job, &coding);
        }
        status = ft_job_end(&job, status);
    }
    tb_fs_buffer_free(&common.config_storage);
    return status;
}

static int ft_command_compress(const tb_command_call *call)
{
    ft_common common = {0};
    int64_t level = TB_DEFLATE_DEFAULT_LEVEL;
    tb_cli_option options[FT_COMMON_OPTION_COUNT + 1] = {0};
    int status = FT_OK;

    ft_common_options(options, &common);
    options[FT_COMMON_OPTION_COUNT] =
        (tb_cli_option){.short_name = 'l',
                        .long_name = "level",
                        .name = "N",
                        .integer = &level,
                        .minimum = 0,
                        .maximum = TB_DEFLATE_BEST_LEVEL,
                        .environment = "FILE_TRANSFORM_LEVEL",
                        .config_key = "level",
                        .help = "How hard to compress, from 0, which stores, to 9, which is "
                                "smallest and slowest."};
    if (ft_parse(call, "Compress the input as gzip does.\n\n", options, TB_CLI_COUNT_OF(options),
                 &common, &status))
    {
        ft_job job = ft_job_for(call, &common, "compressing");
        status = ft_job_begin(&job);
        if (status == FT_OK)
        {
            tb_stream compressing = {0};
            const tb_stream_result opened =
                tb_deflate_open_stream(job.output, TB_DEFLATE_GZIP, (int)level, NULL, &compressing);
            if (opened != TB_STREAM_OK)
            {
                status = ft_fail(&job, FT_FAILED, "cannot compress", job.input_name,
                                 "standard input", tb_stream_result_name(opened));
            }
            else
            {
                (void)tb_log_debug(job.program->log, "compressing at level %d", (int)level);
                status = ft_job_through(&job, &compressing);
            }
        }
        status = ft_job_end(&job, status);
    }
    tb_fs_buffer_free(&common.config_storage);
    return status;
}

static int ft_command_decompress(const tb_command_call *call)
{
    ft_common common = {0};
    tb_cli_option options[FT_COMMON_OPTION_COUNT] = {0};
    int status = FT_OK;

    ft_common_options(options, &common);
    if (ft_parse(call, "Write what a gzip file holds.\n\n", options, TB_CLI_COUNT_OF(options),
                 &common, &status))
    {
        ft_job job = ft_job_for(call, &common, "decompressing");
        job.format = "it is not gzip data, or it is cut short";
        job.measure_output = true;
        status = ft_job_begin(&job);
        if (status == FT_OK)
        {
            tb_stream decompressing = {0};
            const tb_stream_result opened =
                tb_inflate_open_stream(job.input, TB_DEFLATE_GZIP, NULL, &decompressing);
            if (opened != TB_STREAM_OK)
            {
                status = ft_fail(&job, FT_FAILED, "cannot decompress", job.input_name,
                                 "standard input", tb_stream_result_name(opened));
            }
            else
            {
                status = ft_job_copy(&job, &decompressing, job.output);
                (void)tb_stream_close(&decompressing);
            }
        }
        status = ft_job_end(&job, status);
    }
    tb_fs_buffer_free(&common.config_storage);
    return status;
}

static int ft_command_checksum(const tb_command_call *call)
{
    ft_common common = {0};
    size_t algorithm = FT_CRC32;
    tb_cli_option options[FT_COMMON_OPTION_COUNT + 1] = {0};
    int status = FT_OK;

    ft_common_options(options, &common);
    options[FT_COMMON_OPTION_COUNT] =
        (tb_cli_option){.short_name = 'a',
                        .long_name = "algorithm",
                        .choice = &algorithm,
                        .choices = ft_algorithm_names,
                        .choice_count = TB_CLI_COUNT_OF(ft_algorithm_names),
                        .environment = "FILE_TRANSFORM_ALGORITHM",
                        .config_key = "algorithm",
                        .help = "The checksum to compute."};
    if (ft_parse(call, "Write the checksum of the input, as hexadecimal, and the input's name.\n\n",
                 options, TB_CLI_COUNT_OF(options), &common, &status))
    {
        ft_job job = ft_job_for(call, &common, "reading");
        status = ft_job_begin(&job);
        if (status == FT_OK)
        {
            ft_digest digest = {0};
            tb_stream summing = {0};
            ft_digest_open(&digest, (ft_algorithm)algorithm, &summing);
            status = ft_job_through(&job, &summing);
            if (status == FT_OK)
            {
                char text[FT_DIGEST_TEXT_CAPACITY] = {0};
                char line[FT_DIGEST_TEXT_CAPACITY + 2] = {0};
                ft_digest_text(&digest, text);
                const size_t length = tb_fmt_buffer(line, sizeof(line), "%s  ", text);
                tb_stream_result written = tb_stream_write_all(job.output, line, length);
                if (written == TB_STREAM_OK)
                {
                    const char *const name = job.input_name != NULL ? job.input_name : "-";
                    written = tb_stream_write_all(job.output, name, tb_str_length(name));
                }
                if (written == TB_STREAM_OK)
                {
                    written = tb_stream_write_all(job.output, "\n", 1);
                }
                if (written != TB_STREAM_OK)
                {
                    status = ft_copy_failure(&job, written, TB_STREAM_COPY_DESTINATION);
                }
            }
        }
        status = ft_job_end(&job, status);
    }
    tb_fs_buffer_free(&common.config_storage);
    return status;
}

/* ---------------------------------------------------------------------------
 * The program.
 * ------------------------------------------------------------------------- */

/* A record of the program's logger, written to a caller's error stream. */
static bool ft_log_to_io(void *context, const tb_log_record *record, const char *text,
                         size_t length)
{
    const tb_command_io *io = context;
    (void)record;
    io->error(io->error_context, text, length);
    return true;
}

/* Once the program's own options are read: how much it says. */
static int ft_start(const tb_command_program *command_program, void *context)
{
    ft_program *program = context;
    tb_log_level level = TB_LOG_WARNING;

    (void)command_program;
    if (program->quiet)
    {
        level = TB_LOG_ERROR;
    }
    else if (program->verbose == 1)
    {
        level = TB_LOG_INFO;
    }
    else if (program->verbose > 1)
    {
        level = TB_LOG_DEBUG;
    }
    (void)tb_log_set_level(program->log, level);
    return EXIT_SUCCESS;
}

int ft_main(const ft_application *application, size_t count, const char *const *arguments,
            const tb_command_io *io)
{
    ft_program program = {.application = application};
    const tb_cli_option options[] = {
        {.short_name = 'v',
         .long_name = "verbose",
         .counter = &program.verbose,
         .help = "Say what is being done; twice, say more."},
        {.short_name = 'q',
         .long_name = "quiet",
         .flag = &program.quiet,
         .help = "Say nothing but errors, and show no progress."},
    };
    const tb_command_program command_program = {
        .name = FT_PROGRAM_NAME,
        .version = FT_PROGRAM_VERSION,
        .description = "Transform a file, or standard input, into a file, or standard output, "
                       "in memory that does not grow with the input.\n\n",
        .epilog = "Exit status: 0 done; 1 failed; 2 wrong command line; 3 the input could not "
                  "be read; 4 the output could not be written; 5 the input is not what the "
                  "command reads; 130 asked to stop.\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
        .start = ft_start,
        .context = &program};
    const tb_command commands[] = {
        {.name = "lines", .summary = "Convert line endings.", .run = ft_command_lines},
        {.name = "base64", .summary = "Encode as Base64, or decode it.", .run = ft_command_base64},
        {.name = "compress", .summary = "Compress, as gzip does.", .run = ft_command_compress},
        {.name = "decompress", .summary = "Decompress gzip data.", .run = ft_command_decompress},
        {.name = "checksum", .summary = "Compute a checksum.", .run = ft_command_checksum},
    };
    tb_command_registry *registry = tb_command_registry_create();
    tb_log_handler *handler = NULL;
    int status = FT_FAILED;

    /* The program's log is its own, and goes where its errors go: never to
     * standard output, which may be carrying the data. */
    program.log = tb_log_get(FT_PROGRAM_NAME);
    handler = io != NULL && io->error != NULL
                  ? tb_log_handler_create(ft_log_to_io, NULL, (void *)(uintptr_t)io)
                  : tb_log_handler_create_stderr();
    (void)tb_log_set_propagate(program.log, false);
    (void)tb_log_clear_handlers(program.log);
    (void)tb_log_add_handler(program.log, handler);
    (void)tb_log_set_level(program.log, TB_LOG_WARNING);

    for (size_t index = 0; index < TB_CLI_COUNT_OF(commands); index++)
    {
        tb_command command = commands[index];
        command.context = &program;
        command.version = 1;
        (void)tb_command_register(registry, &command);
    }
    status = tb_command_main(registry, &command_program, count, arguments, io);

    (void)tb_log_remove_handler(program.log, handler);
    (void)tb_log_handler_release(handler);
    tb_command_registry_destroy(registry);
    return status;
}
