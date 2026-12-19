/* The tests of file_transform. Each runs the whole program, by its entry
 * ft_main(), in this process: with arguments as `main` would receive them,
 * streams in memory for its input and its output, sinks that keep what it
 * says, a token the case cancels, and a virtual terminal for its progress.
 * No process is started and no terminal is needed.
 *
 *     file_transform_tests NAME WORK    one case, in the directory WORK
 *     file_transform_tests all WORK     every case
 *
 * A case passes when every check in it holds and it leaves no memory
 * allocated. The process exits with 0 when every case it ran passed. */
#include "transform.h"

#include "badger/environment.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/memory_debug.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/terminal.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Checks.
 * ------------------------------------------------------------------------- */

static size_t failed_checks;
static const char *work_directory;

static void check(bool held, const char *condition, const char *file, int line)
{
    if (!held)
    {
        failed_checks += 1;
        (void)tb_fmt_print_error("%s(%d): check failed: %s\n", file, line, condition);
    }
}

#define CHECK(condition) check((condition), #condition, __FILE__, __LINE__)

/* Whether `length` bytes hold `text` somewhere. */
static bool contains(const void *bytes, size_t length, const char *text)
{
    const char *haystack = bytes;
    const size_t wanted = tb_str_length(text);
    for (size_t start = 0; start + wanted <= length; start++)
    {
        if (memcmp(haystack + start, text, wanted) == 0)
        {
            return true;
        }
    }
    return false;
}

/* A path in the work directory; the caller releases it with tb_str_free(). */
static char *work_path(const char *name)
{
    return tb_fmt_string(NULL, "%s/%s", work_directory, name);
}

static bool file_exists(const char *path)
{
    tb_fs_info info = {0};
    return tb_fs_query(tb_path_from_string(path), &info) == TB_FS_OK;
}

/* ---------------------------------------------------------------------------
 * One run of the program.
 * ------------------------------------------------------------------------- */

typedef struct run
{
    tb_stream input;    /* What the program reads as its standard input. */
    tb_stream output;   /* What it wrote to its standard output. */
    tb_stream messages; /* What it said to its user: help, a version. */
    tb_stream errors;   /* Its errors, its usage and its log. */
    ft_application application;
    tb_command_io io;
    int status;
} run;

static void keep(void *context, const char *bytes, size_t length)
{
    (void)tb_stream_write_all(context, bytes, length);
}

/* Prepare a run whose standard input holds `length` bytes. */
static void run_begin(run *running, const void *input, size_t length)
{
    *running = (run){0};
    tb_stream_open_memory(input, length, NULL, &running->input);
    tb_stream_open_buffer(NULL, &running->output);
    tb_stream_open_buffer(NULL, &running->messages);
    tb_stream_open_buffer(NULL, &running->errors);
    running->application.input = &running->input;
    running->application.output = &running->output;
    /* A sink of the test's, and silent: no progress unless a case asks. */
    running->application.progress_sink = keep;
    running->application.progress_context = &running->errors;
    running->application.progress_mode = TB_PROGRESS_SILENT;
    running->io.output = keep;
    running->io.output_context = &running->messages;
    running->io.error = keep;
    running->io.error_context = &running->errors;
}

static int run_program(run *running, size_t count, const char *const *arguments)
{
    running->status = ft_main(&running->application, count, arguments, &running->io);
    return running->status;
}

static void run_end(run *running)
{
    (void)tb_stream_close(&running->input);
    (void)tb_stream_close(&running->output);
    (void)tb_stream_close(&running->messages);
    (void)tb_stream_close(&running->errors);
}

static bool wrote(const tb_stream *stream, const void *bytes, size_t length)
{
    size_t written = 0;
    const unsigned char *held = tb_stream_buffer_bytes(stream, &written);
    return written == length && (length == 0 || memcmp(held, bytes, length) == 0);
}

static bool wrote_text(const tb_stream *stream, const char *text)
{
    return wrote(stream, text, tb_str_length(text));
}

static bool said(const tb_stream *stream, const char *text)
{
    size_t written = 0;
    const unsigned char *held = tb_stream_buffer_bytes(stream, &written);
    return contains(held, written, text);
}

static size_t length_of(const tb_stream *stream)
{
    size_t written = 0;
    (void)tb_stream_buffer_bytes(stream, &written);
    return written;
}

/* Run the program on text, and check its status and all it wrote. */
static void expect_output(size_t count, const char *const *arguments, const char *input, int status,
                          const char *output)
{
    run running = {0};
    run_begin(&running, input, tb_str_length(input));
    CHECK(run_program(&running, count, arguments) == status);
    CHECK(wrote_text(&running.output, output));
    if (status == FT_OK)
    {
        CHECK(length_of(&running.errors) == 0);
    }
    run_end(&running);
}

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* ---------------------------------------------------------------------------
 * Line endings.
 * ------------------------------------------------------------------------- */

/* Every line ending becomes the one asked for, whichever it was; a carriage
 * return that no line feed follows is data, in the middle and at the end. */
static void test_line_endings_are_rewritten(void)
{
    static const char *const to_crlf[] = {FT_PROGRAM_NAME, "lines", "--to", "crlf"};
    static const char *const to_lf[] = {FT_PROGRAM_NAME, "lines", "--to", "lf"};
    static const char *const by_default[] = {FT_PROGRAM_NAME, "lines"};

    expect_output(COUNT_OF(to_crlf), to_crlf, "a\nb\r\nc\rd\n", FT_OK, "a\r\nb\r\nc\rd\r\n");
    expect_output(COUNT_OF(to_lf), to_lf, "a\nb\r\nc\rd\n", FT_OK, "a\nb\nc\rd\n");
    expect_output(COUNT_OF(by_default), by_default, "a\r\nb", FT_OK, "a\nb");
    expect_output(COUNT_OF(to_lf), to_lf, "ends with a return\r", FT_OK, "ends with a return\r");
    expect_output(COUNT_OF(to_crlf), to_crlf, "", FT_OK, "");
    expect_output(COUNT_OF(to_crlf), to_crlf, "\n\n", FT_OK, "\r\n\r\n");
}

/* A line ending whose two bytes fall in different blocks of the copy is
 * still one line ending. */
static void test_a_line_ending_split_between_blocks_is_one(void)
{
    static const char *const to_lf[] = {FT_PROGRAM_NAME, "lines", "--to", "lf"};
    enum
    {
        BLOCK = 64 * 1024,
        LENGTH = BLOCK + 10
    };
    char *input = tb_malloc(LENGTH);
    char *expected = tb_malloc(LENGTH - 1);
    run running = {0};

    memset(input, 'x', LENGTH);
    input[BLOCK - 1] = '\r';
    input[BLOCK] = '\n';
    memset(expected, 'x', LENGTH - 1);
    expected[BLOCK - 1] = '\n';

    run_begin(&running, input, LENGTH);
    CHECK(run_program(&running, COUNT_OF(to_lf), to_lf) == FT_OK);
    CHECK(wrote(&running.output, expected, LENGTH - 1));
    run_end(&running);
    tb_free(expected);
    tb_free(input);
}

/* ---------------------------------------------------------------------------
 * Base64.
 * ------------------------------------------------------------------------- */

/* Bytes are written as Base64 in lines of 76 characters, and read back as
 * the same bytes, whatever their number is to three. */
static void test_base64_is_written_and_read_back(void)
{
    static const char *const encode[] = {FT_PROGRAM_NAME, "base64"};
    static const char *const decode[] = {FT_PROGRAM_NAME, "base64", "--decode"};
    unsigned char bytes[1000] = {0};

    expect_output(COUNT_OF(encode), encode, "hello", FT_OK, "aGVsbG8=\n");
    expect_output(COUNT_OF(encode), encode, "", FT_OK, "");
    expect_output(COUNT_OF(decode), decode, "aGVsbG8=\n", FT_OK, "hello");
    expect_output(COUNT_OF(decode), decode, " aGVs\r\n bG8= \n", FT_OK, "hello");
    /* Sixty bytes: one full line of 57, and a line of three. */
    expect_output(COUNT_OF(encode), encode,
                  "000000000000000000000000000000000000000000000000000000000000", FT_OK,
                  "MDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAwMDAw\n"
                  "MDAw\n");

    for (size_t index = 0; index < sizeof(bytes); index++)
    {
        bytes[index] = (unsigned char)(index * 7u + 3u);
    }
    for (size_t length = 0; length < sizeof(bytes); length += 111)
    {
        run encoding = {0};
        run decoding = {0};
        size_t encoded_length = 0;

        run_begin(&encoding, bytes, length);
        CHECK(run_program(&encoding, COUNT_OF(encode), encode) == FT_OK);
        const unsigned char *encoded = tb_stream_buffer_bytes(&encoding.output, &encoded_length);
        run_begin(&decoding, encoded, encoded_length);
        CHECK(run_program(&decoding, COUNT_OF(decode), decode) == FT_OK);
        CHECK(wrote(&decoding.output, bytes, length));
        run_end(&decoding);
        run_end(&encoding);
    }
}

/* Text that is not Base64 is an error of the data: its own status, and a
 * message that says what is wrong with the input, not that a write failed. */
static void test_text_that_is_not_base64_is_refused(void)
{
    static const char *const decode[] = {FT_PROGRAM_NAME, "base64", "--decode"};
    static const char *const wrong[] = {"aGVsbG8", "aGVs!G8=", "aGVsbG8=aGVs", "=aGV"};

    for (size_t index = 0; index < COUNT_OF(wrong); index++)
    {
        run running = {0};
        run_begin(&running, wrong[index], tb_str_length(wrong[index]));
        CHECK(run_program(&running, COUNT_OF(decode), decode) == FT_DATA);
        CHECK(said(&running.errors, "file_transform base64: error: cannot read standard input: "
                                    "it is not Base64"));
        run_end(&running);
    }
}

/* ---------------------------------------------------------------------------
 * Compression.
 * ------------------------------------------------------------------------- */

/* Text that compresses, of a length that is no multiple of anything. */
static void fill_with_text(char *text, size_t length)
{
    static const char words[] = "the quick brown fox jumps over the lazy dog; ";
    for (size_t index = 0; index < length; index++)
    {
        text[index] = words[(index + index / 97) % (sizeof(words) - 1)];
    }
}

/* What is compressed is gzip, is smaller, and decompresses to what it was,
 * across many blocks of the copy. */
static void test_what_is_compressed_decompresses_to_what_it_was(void)
{
    static const char *const compress[] = {FT_PROGRAM_NAME, "compress", "--level", "9"};
    static const char *const decompress[] = {FT_PROGRAM_NAME, "decompress"};
    enum
    {
        LENGTH = 300001
    };
    char *text = tb_malloc(LENGTH);
    run compressing = {0};
    run decompressing = {0};
    size_t compressed_length = 0;

    fill_with_text(text, LENGTH);
    run_begin(&compressing, text, LENGTH);
    CHECK(run_program(&compressing, COUNT_OF(compress), compress) == FT_OK);
    const unsigned char *compressed =
        tb_stream_buffer_bytes(&compressing.output, &compressed_length);
    CHECK(compressed_length > 2 && compressed_length < LENGTH / 4);
    CHECK(compressed_length > 2 && compressed[0] == 0x1F && compressed[1] == 0x8B);

    run_begin(&decompressing, compressed, compressed_length);
    CHECK(run_program(&decompressing, COUNT_OF(decompress), decompress) == FT_OK);
    CHECK(wrote(&decompressing.output, text, LENGTH));
    run_end(&decompressing);
    run_end(&compressing);
    tb_free(text);
}

/* Input that is not gzip, and gzip that is cut short, are errors of the
 * data, told apart from an input that could not be read. */
static void test_input_that_is_not_gzip_is_refused(void)
{
    static const char *const compress[] = {FT_PROGRAM_NAME, "compress"};
    static const char *const decompress[] = {FT_PROGRAM_NAME, "decompress"};
    static const char plain[] = "this was never compressed";
    run compressing = {0};
    run decompressing = {0};
    size_t compressed_length = 0;

    run_begin(&decompressing, plain, sizeof(plain) - 1);
    CHECK(run_program(&decompressing, COUNT_OF(decompress), decompress) == FT_DATA);
    CHECK(said(&decompressing.errors, "file_transform decompress: error: cannot read standard "
                                      "input: it is not gzip data, or it is cut short"));
    run_end(&decompressing);

    run_begin(&compressing, plain, sizeof(plain) - 1);
    CHECK(run_program(&compressing, COUNT_OF(compress), compress) == FT_OK);
    const unsigned char *compressed =
        tb_stream_buffer_bytes(&compressing.output, &compressed_length);
    run_begin(&decompressing, compressed, compressed_length / 2);
    CHECK(run_program(&decompressing, COUNT_OF(decompress), decompress) == FT_DATA);
    run_end(&decompressing);
    run_end(&compressing);
}

/* ---------------------------------------------------------------------------
 * Checksums, and where an option's value comes from.
 * ------------------------------------------------------------------------- */

static void test_checksums_are_the_published_ones(void)
{
    static const char *const crc32[] = {FT_PROGRAM_NAME, "checksum"};
    static const char *const adler32[] = {FT_PROGRAM_NAME, "checksum", "-a", "adler32"};
    static const char *const sha256[] = {FT_PROGRAM_NAME, "checksum", "--algorithm=sha256", "-"};

    expect_output(COUNT_OF(crc32), crc32, "123456789", FT_OK, "cbf43926  -\n");
    expect_output(COUNT_OF(adler32), adler32, "123456789", FT_OK, "091e01de  -\n");
    expect_output(COUNT_OF(sha256), sha256, "123456789", FT_OK,
                  "15e2b0d3c33891ebb0f1ef609ec419420c20e320ce94c65fbc8c3312448eb225  -\n");
    expect_output(COUNT_OF(crc32), crc32, "", FT_OK, "00000000  -\n");
}

/* An option takes its value from the command line, then the environment,
 * then a configuration file, then its default: each is shown by the
 * checksum it chooses. The configuration file is named by an option or by
 * the environment. */
static void test_an_option_comes_from_the_command_line_the_environment_or_a_file(void)
{
    char *config = work_path("checksum.conf");
    static const char settings[] = "# What this machine prefers.\nalgorithm=sha256\n";
    const char *const from_default[] = {FT_PROGRAM_NAME, "checksum"};
    const char *const from_file[] = {FT_PROGRAM_NAME, "checksum", "--config", config};
    const char *const from_line[] = {FT_PROGRAM_NAME, "checksum", "--config",
                                     config,          "-a",       "crc32"};
    static const char crc32[] = "cbf43926  -\n";
    static const char adler32[] = "091e01de  -\n";
    static const char sha256[] =
        "15e2b0d3c33891ebb0f1ef609ec419420c20e320ce94c65fbc8c3312448eb225  -\n";

    CHECK(tb_fs_write_file(tb_path_from_string(config), settings, sizeof(settings) - 1) ==
          TB_FS_OK);
    expect_output(COUNT_OF(from_default), from_default, "123456789", FT_OK, crc32);
    expect_output(COUNT_OF(from_file), from_file, "123456789", FT_OK, sha256);

    CHECK(tb_environment_set("FILE_TRANSFORM_ALGORITHM", "adler32") == TB_ENVIRONMENT_OK);
    expect_output(COUNT_OF(from_file), from_file, "123456789", FT_OK, adler32);
    expect_output(COUNT_OF(from_line), from_line, "123456789", FT_OK, crc32);
    CHECK(tb_environment_unset("FILE_TRANSFORM_ALGORITHM") == TB_ENVIRONMENT_OK);

    CHECK(tb_environment_set("FILE_TRANSFORM_CONFIG", config) == TB_ENVIRONMENT_OK);
    expect_output(COUNT_OF(from_default), from_default, "123456789", FT_OK, sha256);
    CHECK(tb_environment_unset("FILE_TRANSFORM_CONFIG") == TB_ENVIRONMENT_OK);

    CHECK(tb_fs_remove(tb_path_from_string(config)) == TB_FS_OK);
    tb_str_free(NULL, config);
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

/* A named input is read and a named output written, which replaces a file
 * of that name whole; nothing is left beside it. */
static void test_a_file_is_transformed_into_a_file(void)
{
    char *input = work_path("notes.txt");
    char *output = work_path("notes-windows.txt");
    char *partial = work_path("notes-windows.txt.part");
    const char *const arguments[] = {FT_PROGRAM_NAME, "lines", "--to", "crlf", input, "-o", output};
    static const char text[] = "one\ntwo\n";
    static const char expected[] = "one\r\ntwo\r\n";
    tb_fs_buffer written = {0};
    run running = {0};

    CHECK(tb_fs_write_file(tb_path_from_string(input), text, sizeof(text) - 1) == TB_FS_OK);
    CHECK(tb_fs_write_file(tb_path_from_string(output), "what was there", 14) == TB_FS_OK);
    run_begin(&running, "", 0);
    CHECK(run_program(&running, COUNT_OF(arguments), arguments) == FT_OK);
    CHECK(length_of(&running.output) == 0);
    CHECK(length_of(&running.errors) == 0);
    run_end(&running);

    CHECK(tb_fs_read_file(tb_path_from_string(output), NULL, 1024, &written) == TB_FS_OK);
    CHECK(written.length == sizeof(expected) - 1);
    CHECK(written.length == sizeof(expected) - 1 &&
          memcmp(written.data, expected, written.length) == 0);
    CHECK(!file_exists(partial));
    tb_fs_buffer_free(&written);
    (void)tb_fs_remove(tb_path_from_string(input));
    (void)tb_fs_remove(tb_path_from_string(output));
    tb_str_free(NULL, partial);
    tb_str_free(NULL, output);
    tb_str_free(NULL, input);
}

/* An input that is not there, and an output that cannot be made, are
 * errors that name the file and say why, each with a status of its own;
 * neither leaves an output behind. */
static void test_a_file_that_cannot_be_used_is_named_with_the_reason(void)
{
    char *missing = work_path("no-such-file.txt");
    char *output = work_path("never-written.txt");
    char *nowhere = work_path("no-such-directory/out.txt");
    const char *const no_input[] = {FT_PROGRAM_NAME, "compress", missing, "-o", output};
    const char *const no_output[] = {FT_PROGRAM_NAME, "compress", "-o", nowhere};
    run running = {0};

    run_begin(&running, "", 0);
    CHECK(run_program(&running, COUNT_OF(no_input), no_input) == FT_INPUT);
    CHECK(said(&running.errors, "file_transform compress: error: cannot open "));
    CHECK(said(&running.errors, "no-such-file.txt': not found"));
    CHECK(!file_exists(output));
    run_end(&running);

    run_begin(&running, "some input", 10);
    CHECK(run_program(&running, COUNT_OF(no_output), no_output) == FT_OUTPUT);
    CHECK(said(&running.errors, "file_transform compress: error: cannot create "));
    CHECK(said(&running.errors, "out.txt.part': not found"));
    run_end(&running);

    tb_str_free(NULL, nowhere);
    tb_str_free(NULL, output);
    tb_str_free(NULL, missing);
}

/* ---------------------------------------------------------------------------
 * Being asked to stop.
 * ------------------------------------------------------------------------- */

/* An input with no end, which cancels a token when it has been read a
 * number of times: a user who presses Ctrl+C part of the way through. */
typedef struct endless
{
    size_t reads;
    size_t cancel_at;
    tb_cancel *token;
} endless;

static tb_stream_result endless_read(void *state, void *bytes, size_t capacity, size_t *transferred)
{
    endless *source = state;
    memset(bytes, 'x', capacity);
    *transferred = capacity;
    source->reads += 1;
    if (source->reads == source->cancel_at)
    {
        (void)tb_cancel_request(source->token, TB_CANCEL_SHUTDOWN);
    }
    return TB_STREAM_OK;
}

static tb_stream_result release_nothing(void *state)
{
    (void)state;
    return TB_STREAM_OK;
}

static const tb_stream_functions endless_functions = {.read_bytes = endless_read,
                                                      .release = release_nothing};

/* A program asked to stop ends within a block, says so, exits as an
 * interrupted program does, and leaves no partial output: the file that
 * was there is as it was, and nothing is beside it. */
static void test_an_interrupt_leaves_no_partial_output(void)
{
    char *output = work_path("kept.txt");
    char *partial = work_path("kept.txt.part");
    const char *const arguments[] = {FT_PROGRAM_NAME, "compress", "-o", output};
    tb_cancel *token = tb_cancel_create(NULL);
    endless source_state = {.cancel_at = 3, .token = token};
    tb_stream source = {&endless_functions, &source_state};
    tb_fs_buffer kept = {0};
    run running = {0};

    CHECK(tb_fs_write_file(tb_path_from_string(output), "what was there", 14) == TB_FS_OK);
    run_begin(&running, "", 0);
    running.application.input = &source;
    running.application.cancel = token;
    CHECK(run_program(&running, COUNT_OF(arguments), arguments) == FT_CANCELLED);
    CHECK(source_state.reads == 3);
    CHECK(said(&running.errors, "file_transform compress: error: stopped while writing '"));
    CHECK(said(&running.errors, "kept.txt': the program was asked to stop"));
    run_end(&running);

    CHECK(!file_exists(partial));
    CHECK(tb_fs_read_file(tb_path_from_string(output), NULL, 1024, &kept) == TB_FS_OK);
    CHECK(kept.length == 14 && memcmp(kept.data, "what was there", 14) == 0);
    tb_fs_buffer_free(&kept);
    (void)tb_fs_remove(tb_path_from_string(output));
    tb_cancel_destroy(token);
    tb_str_free(NULL, partial);
    tb_str_free(NULL, output);
}

/* A program that was asked to stop before it began reads nothing. */
static void test_a_program_already_asked_to_stop_does_no_work(void)
{
    static const char *const arguments[] = {FT_PROGRAM_NAME, "checksum"};
    tb_cancel *token = tb_cancel_create(NULL);
    endless source_state = {.token = token};
    tb_stream source = {&endless_functions, &source_state};
    run running = {0};

    (void)tb_cancel_request(token, TB_CANCEL_SHUTDOWN);
    run_begin(&running, "", 0);
    running.application.input = &source;
    running.application.cancel = token;
    CHECK(run_program(&running, COUNT_OF(arguments), arguments) == FT_CANCELLED);
    CHECK(source_state.reads == 0);
    CHECK(length_of(&running.output) == 0);
    run_end(&running);
    tb_cancel_destroy(token);
}

/* ---------------------------------------------------------------------------
 * Progress.
 * ------------------------------------------------------------------------- */

typedef struct display
{
    tb_terminal *terminal;
    uint64_t now;
} display;

static void draw(void *context, const char *bytes, size_t length)
{
    display *shown = context;
    (void)tb_terminal_write(shown->terminal, bytes, length, NULL);
}

/* A clock that is a second later each time it is read. */
static uint64_t tick(void *context)
{
    display *shown = context;
    const uint64_t now = shown->now;
    shown->now += UINT64_C(1000000000);
    return now;
}

/* On a terminal the program draws one line, redrawn after each block, with
 * how far it is, how fast it goes and how long is left, and erases it when
 * it is done: byte for byte, on a virtual terminal. 200,000 bytes are three
 * blocks of 64 KiB and a rest, one second apart by the case's clock. */
static void test_progress_is_a_line_that_is_redrawn_and_then_erased(void)
{
    static const char *const arguments[] = {FT_PROGRAM_NAME, "lines"};
    static const char expected[] =
        "\rconverting [########------------------]  32% 64.0 KiB/195.3 KiB 64.0 KiB/s 0:02\x1b[K"
        "\rconverting [################---------]  65% 128.0 KiB/195.3 KiB 64.0 KiB/s 0:01\x1b[K"
        "\rconverting [########################-]  98% 192.0 KiB/195.3 KiB 64.0 KiB/s 0:00\x1b[K"
        "\rconverting [#########################] 100% 195.3 KiB/195.3 KiB 48.8 KiB/s 0:00\x1b[K"
        "\r\x1b[K";
    enum
    {
        LENGTH = 200000
    };
    const tb_terminal_virtual_options terminal_options = {.columns = 80, .rows = 24};
    display shown = {0};
    char *input = tb_malloc(LENGTH);
    size_t drawn_length = 0;
    run running = {0};

    memset(input, 'x', LENGTH);
    tb_terminal_open_virtual(&terminal_options, &shown.terminal);
    run_begin(&running, input, LENGTH);
    running.application.progress_sink = draw;
    running.application.progress_context = &shown;
    running.application.progress_mode = TB_PROGRESS_LINE;
    running.application.clock = tick;
    running.application.clock_context = &shown;
    CHECK(run_program(&running, COUNT_OF(arguments), arguments) == FT_OK);
    CHECK(length_of(&running.output) == LENGTH);

    const char *drawn = tb_terminal_output(shown.terminal, &drawn_length);
    CHECK(drawn_length == sizeof(expected) - 1);
    if (drawn_length != sizeof(expected) - 1 || memcmp(drawn, expected, drawn_length) != 0)
    {
        failed_checks += 1;
        (void)tb_fmt_print_error("the progress drawn is not the progress expected: %.*s\n",
                                 (int)drawn_length, drawn);
    }
    run_end(&running);
    tb_terminal_close(shown.terminal);
    tb_free(input);
}

/* A program that is interrupted takes its line off the terminal too. */
static void test_progress_is_erased_when_the_program_is_interrupted(void)
{
    static const char *const arguments[] = {FT_PROGRAM_NAME, "checksum"};
    const tb_terminal_virtual_options terminal_options = {.columns = 80, .rows = 24};
    static const char erase[] = "\r\x1b[K";
    display shown = {0};
    tb_cancel *token = tb_cancel_create(NULL);
    endless source_state = {.cancel_at = 2, .token = token};
    tb_stream source = {&endless_functions, &source_state};
    size_t drawn_length = 0;
    run running = {0};

    tb_terminal_open_virtual(&terminal_options, &shown.terminal);
    run_begin(&running, "", 0);
    running.application.input = &source;
    running.application.cancel = token;
    running.application.progress_sink = draw;
    running.application.progress_context = &shown;
    running.application.progress_mode = TB_PROGRESS_LINE;
    running.application.clock = tick;
    running.application.clock_context = &shown;
    CHECK(run_program(&running, COUNT_OF(arguments), arguments) == FT_CANCELLED);

    const char *drawn = tb_terminal_output(shown.terminal, &drawn_length);
    CHECK(drawn_length > sizeof(erase) - 1);
    CHECK(drawn_length > sizeof(erase) - 1 &&
          memcmp(drawn + drawn_length - (sizeof(erase) - 1), erase, sizeof(erase) - 1) == 0);
    /* The size of an input that cannot say it is not guessed at. */
    CHECK(contains(drawn, drawn_length, "\rreading 64.0 KiB "));
    run_end(&running);
    tb_terminal_close(shown.terminal);
    tb_cancel_destroy(token);
}

/* ---------------------------------------------------------------------------
 * The command line, and the log.
 * ------------------------------------------------------------------------- */

/* A wrong command line is told, with the nearest right one, and exits with
 * the status of a wrong command line; help is written and is no failure. */
static void test_a_wrong_command_line_is_explained(void)
{
    static const char *const unknown[] = {FT_PROGRAM_NAME, "compres"};
    static const char *const bad_level[] = {FT_PROGRAM_NAME, "compress", "--level", "12"};
    static const char *const bad_ending[] = {FT_PROGRAM_NAME, "lines", "--to", "cr"};
    static const char *const help[] = {FT_PROGRAM_NAME, "--help"};
    static const char *const command_help[] = {FT_PROGRAM_NAME, "compress", "--help"};
    run running = {0};

    run_begin(&running, "", 0);
    CHECK(run_program(&running, COUNT_OF(unknown), unknown) == FT_USAGE);
    CHECK(said(&running.errors, "unknown command 'compres'; did you mean 'compress'?"));
    run_end(&running);

    run_begin(&running, "", 0);
    CHECK(run_program(&running, COUNT_OF(bad_level), bad_level) == FT_USAGE);
    CHECK(said(&running.errors, "file_transform compress: error: "));
    CHECK(length_of(&running.output) == 0);
    run_end(&running);

    run_begin(&running, "", 0);
    CHECK(run_program(&running, COUNT_OF(bad_ending), bad_ending) == FT_USAGE);
    run_end(&running);

    run_begin(&running, "", 0);
    CHECK(run_program(&running, COUNT_OF(help), help) == FT_OK);
    CHECK(said(&running.messages, "usage: file_transform"));
    CHECK(said(&running.messages, "compress"));
    CHECK(said(&running.messages, "Exit status: 0 done"));
    CHECK(length_of(&running.output) == 0);
    run_end(&running);

    run_begin(&running, "", 0);
    CHECK(run_program(&running, COUNT_OF(command_help), command_help) == FT_OK);
    CHECK(said(&running.messages, "--level"));
    run_end(&running);
}

/* The program says nothing unless asked: with --verbose its log says what
 * it is doing, on the error stream, never among the data. */
static void test_the_log_is_written_only_when_asked_for(void)
{
    static const char *const quiet[] = {FT_PROGRAM_NAME, "checksum"};
    static const char *const verbose[] = {FT_PROGRAM_NAME, "--verbose", "checksum"};
    static const char *const more[] = {FT_PROGRAM_NAME, "-vv", "compress"};
    run running = {0};

    run_begin(&running, "123456789", 9);
    CHECK(run_program(&running, COUNT_OF(quiet), quiet) == FT_OK);
    CHECK(length_of(&running.errors) == 0);
    run_end(&running);

    run_begin(&running, "123456789", 9);
    CHECK(run_program(&running, COUNT_OF(verbose), verbose) == FT_OK);
    CHECK(said(&running.errors, "[INFO] [file_transform] reading: standard input to standard "
                                "output\n"));
    CHECK(said(&running.errors, "[INFO] [file_transform] reading: done, 9 bytes\n"));
    CHECK(wrote_text(&running.output, "cbf43926  -\n"));
    run_end(&running);

    run_begin(&running, "123456789", 9);
    CHECK(run_program(&running, COUNT_OF(more), more) == FT_OK);
    CHECK(said(&running.errors, "[DEBUG] [file_transform] compressing at level 6\n"));
    run_end(&running);
}

/* ---------------------------------------------------------------------------
 * Gigabytes, in memory that does not grow.
 * ------------------------------------------------------------------------- */

/* The bytes of the long input: one more than 4 GiB, which no 32-bit count
 * holds. */
#define LONG_LENGTH ((UINT64_C(1) << 32) + 1)

/* Bytes in each of its lines, the line feed included. */
#define LONG_LINE 1024u

/* The most the program may have allocated at one time while it transforms
 * the long input: a quarter of a megabyte, where the input is more than
 * four thousand. It holds a block of 64 KiB and a transformation's 16 KiB. */
#define LONG_MEMORY_BOUND ((size_t)256 * 1024)

/* An input made as it is read: lines of LONG_LINE bytes, to a length. */
typedef struct generated
{
    uint64_t left;
    uint64_t position;
    unsigned char lines[4 * LONG_LINE];
} generated;

static tb_stream_result generated_read(void *state, void *bytes, size_t capacity,
                                       size_t *transferred)
{
    generated *source = state;
    unsigned char *next = bytes;
    size_t given = 0;

    while (given < capacity && source->left > 0)
    {
        const size_t offset = (size_t)(source->position % sizeof(source->lines));
        size_t piece = sizeof(source->lines) - offset;
        if (piece > capacity - given)
        {
            piece = capacity - given;
        }
        if ((uint64_t)piece > source->left)
        {
            piece = (size_t)source->left;
        }
        memcpy(next + given, source->lines + offset, piece);
        given += piece;
        source->position += piece;
        source->left -= piece;
    }
    *transferred = given;
    return TB_STREAM_OK;
}

static const tb_stream_functions generated_functions = {.read_bytes = generated_read,
                                                        .release = release_nothing};

/* An output that keeps nothing but how many bytes and how many carriage
 * returns it was written. */
typedef struct counted
{
    uint64_t bytes;
    uint64_t returns;
} counted;

static tb_stream_result counted_write(void *state, const void *bytes, size_t length,
                                      size_t *transferred)
{
    counted *sink = state;
    const unsigned char *next = bytes;
    size_t left = length;

    while (left > 0)
    {
        const unsigned char *found = memchr(next, '\r', left);
        if (found == NULL)
        {
            break;
        }
        sink->returns += 1;
        left -= (size_t)(found - next) + 1;
        next = found + 1;
    }
    sink->bytes += length;
    *transferred = length;
    return TB_STREAM_OK;
}

static const tb_stream_functions counted_functions = {.write_bytes = counted_write,
                                                      .release = release_nothing};

/* The advanced benchmark: a stream of more than 4 GiB is transformed, every
 * line of it, in memory that stays under a quarter of a megabyte. The input is made as
 * it is read and the output only counted, so no file of that size exists,
 * and the counts are past what 32 bits hold. */
static void test_gigabytes_are_transformed_in_bounded_memory(void)
{
    static const char *const arguments[] = {FT_PROGRAM_NAME, "lines", "--to", "crlf"};
    static generated source_state = {0};
    counted sink_state = {0};
    tb_stream source = {&generated_functions, &source_state};
    tb_stream sink = {&counted_functions, &sink_state};
    tb_memory_debug_statistics before = {0};
    tb_memory_debug_statistics after = {0};
    const uint64_t lines = LONG_LENGTH / LONG_LINE;
    run running = {0};

    memset(source_state.lines, 'x', sizeof(source_state.lines));
    for (size_t line = 1; line <= sizeof(source_state.lines) / LONG_LINE; line++)
    {
        source_state.lines[line * LONG_LINE - 1] = '\n';
    }
    source_state.left = LONG_LENGTH;
    source_state.position = 0;

    run_begin(&running, "", 0);
    running.application.input = &source;
    running.application.output = &sink;
    tb_memory_debug_get_statistics(&before);
    CHECK(run_program(&running, COUNT_OF(arguments), arguments) == FT_OK);
    tb_memory_debug_get_statistics(&after);
    run_end(&running);

    CHECK(source_state.left == 0);
    CHECK(sink_state.returns == lines);
    CHECK(sink_state.bytes == LONG_LENGTH + lines);
    CHECK(sink_state.bytes > UINT32_MAX);
    /* What the program held at its most, beyond what the case held before. */
    CHECK(after.peak_bytes >= before.live_bytes);
    CHECK(after.peak_bytes - before.live_bytes < LONG_MEMORY_BOUND);
    (void)tb_fmt_print("%llu bytes in, %llu bytes out, at most %zu bytes allocated\n",
                       (unsigned long long)LONG_LENGTH, (unsigned long long)sink_state.bytes,
                       after.peak_bytes - before.live_bytes);
    (void)tb_fmt_flush();
}

/* ---------------------------------------------------------------------------
 * The cases, and the program that runs them.
 * ------------------------------------------------------------------------- */

typedef struct test_case
{
    const char *name;
    void (*run)(void);
    bool is_long; /* Left out of "all": it is run by name. */
} test_case;

static const test_case cases[] = {
    {"line_endings_are_rewritten", test_line_endings_are_rewritten, false},
    {"a_line_ending_split_between_blocks_is_one", test_a_line_ending_split_between_blocks_is_one,
     false},
    {"base64_is_written_and_read_back", test_base64_is_written_and_read_back, false},
    {"text_that_is_not_base64_is_refused", test_text_that_is_not_base64_is_refused, false},
    {"what_is_compressed_decompresses_to_what_it_was",
     test_what_is_compressed_decompresses_to_what_it_was, false},
    {"input_that_is_not_gzip_is_refused", test_input_that_is_not_gzip_is_refused, false},
    {"checksums_are_the_published_ones", test_checksums_are_the_published_ones, false},
    {"an_option_comes_from_the_command_line_the_environment_or_a_file",
     test_an_option_comes_from_the_command_line_the_environment_or_a_file, false},
    {"a_file_is_transformed_into_a_file", test_a_file_is_transformed_into_a_file, false},
    {"a_file_that_cannot_be_used_is_named_with_the_reason",
     test_a_file_that_cannot_be_used_is_named_with_the_reason, false},
    {"an_interrupt_leaves_no_partial_output", test_an_interrupt_leaves_no_partial_output, false},
    {"a_program_already_asked_to_stop_does_no_work",
     test_a_program_already_asked_to_stop_does_no_work, false},
    {"progress_is_a_line_that_is_redrawn_and_then_erased",
     test_progress_is_a_line_that_is_redrawn_and_then_erased, false},
    {"progress_is_erased_when_the_program_is_interrupted",
     test_progress_is_erased_when_the_program_is_interrupted, false},
    {"a_wrong_command_line_is_explained", test_a_wrong_command_line_is_explained, false},
    {"the_log_is_written_only_when_asked_for", test_the_log_is_written_only_when_asked_for, false},
    {"gigabytes_are_transformed_in_bounded_memory",
     test_gigabytes_are_transformed_in_bounded_memory, true},
};

/* Run a case; it fails if a check failed or it left memory allocated. */
static bool run_case(const test_case *chosen)
{
    const size_t failed_before = failed_checks;
    const size_t allocated_before = tb_memory_allocation_count();

    chosen->run();
    if (tb_memory_allocation_count() != allocated_before)
    {
        failed_checks += 1;
        (void)tb_fmt_print_error("%s: left %zu blocks allocated\n", chosen->name,
                                 tb_memory_allocation_count() - allocated_before);
    }
    const bool passed = failed_checks == failed_before;
    (void)tb_fmt_print_error("%s %s\n", passed ? "passed" : "FAILED", chosen->name);
    return passed;
}

int main(int count, char **values)
{
    tb_memory_functions checking = {0};
    bool every = false;
    bool found = false;

    if (count != 3)
    {
        (void)tb_fmt_print_error("usage: file_transform_tests NAME|all WORK\n");
        return 2;
    }
    /* Every allocation of the library goes through the checking functions,
     * which count what is allocated at the most: installed before anything
     * is allocated. */
    tb_memory_debug_get_functions(&checking);
    if (!tb_memory_set_functions(&checking))
    {
        (void)tb_fmt_print_error("the checking memory functions could not be installed\n");
        return EXIT_FAILURE;
    }
    /* The program's logger is made once and kept by the library: made here,
     * it is not counted as a block that the first case left allocated. */
    (void)tb_log_get(FT_PROGRAM_NAME);
    work_directory = values[2];
    if (tb_fs_make_directories(tb_path_from_string(work_directory)) != TB_FS_OK)
    {
        (void)tb_fmt_print_error("the work directory '%s' could not be made\n", work_directory);
        return EXIT_FAILURE;
    }
    every = tb_str_equal(values[1], "all");
    for (size_t index = 0; index < COUNT_OF(cases); index++)
    {
        const bool chosen =
            every ? !cases[index].is_long : tb_str_equal(values[1], cases[index].name);
        if (chosen)
        {
            found = true;
            (void)run_case(&cases[index]);
        }
    }
    if (!found)
    {
        (void)tb_fmt_print_error("no case is named '%s'\n", values[1]);
        return 2;
    }
    return failed_checks == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
