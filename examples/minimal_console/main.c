/* The smallest meaningful console program: it takes arguments, processes a
 * file, reports what went wrong, and exits with a status that says how it
 * went. It counts the lines, the words and the bytes of a file, as `wc`
 * does:
 *
 *     minimal_console notes.txt
 *     12 87 512 notes.txt
 *
 * It is the console profile's entry of library benchmark D ("the minimal
 * useful application"), so what it takes to write is counted here, and
 * kept true by whoever changes it.
 *
 * Lines: 115 in all; 80 without blank lines and comments, of which 61 are
 * statements, declarations and directives, and the rest lone braces.
 *
 * API concepts, 6:
 *   1. the process's arguments, as UTF-8      tb_process_get_arguments
 *   2. a command line declared as data        tb_cli_command, tb_cli_parse, tb_cli_finish
 *   3. a path from a C string                 tb_path_from_string
 *   4. a stream over a file                   tb_stream_open_file, tb_stream_read
 *   5. a result with a name                   tb_fs_result_name, tb_stream_result_name
 *   6. formatted output                       tb_fmt_print, tb_fmt_print_error, tb_fmt_flush
 *
 * Manual resource-management operations, 2:
 *   1. tb_stream_close, for the file
 *   2. tb_process_release_arguments, for the arguments
 *
 * Exit status: 0 when the file was counted, 1 when it could not be read,
 * and 2 for a wrong command line, as the library's own commands give them. */
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

static const char *file_name = NULL;
static const tb_cli_option options[] = {
    {.name = "FILE", .text = &file_name, .required = true, .help = "The file to count."},
};
static const tb_cli_command program = {
    .name = "minimal_console",
    .version = "0.1.0",
    .description = "Count the lines, the words and the bytes of a file.\n\n",
    .options = options,
    .option_count = TB_CLI_COUNT_OF(options)};

static int count_file(const char *name)
{
    tb_stream file = {0};
    unsigned char bytes[4096] = {0};
    size_t length = 0;
    uint64_t lines = 0;
    uint64_t words = 0;
    uint64_t total = 0;
    bool in_word = false;

    const tb_fs_result opened =
        tb_stream_open_file(tb_path_from_string(name), TB_FILE_READ, NULL, &file);
    if (opened != TB_FS_OK)
    {
        (void)tb_fmt_print_error("minimal_console: cannot open '%s': %s\n", name,
                                 tb_fs_result_name(opened));
        return EXIT_FAILURE;
    }
    tb_stream_result read = tb_stream_read(&file, bytes, sizeof(bytes), &length);
    while (read == TB_STREAM_OK && length > 0)
    {
        for (size_t index = 0; index < length; index++)
        {
            const bool space =
                bytes[index] == ' ' || (bytes[index] >= '\t' && bytes[index] <= '\r');
            lines += bytes[index] == '\n' ? 1u : 0u;
            words += !space && !in_word ? 1u : 0u;
            in_word = !space;
        }
        total += length;
        read = tb_stream_read(&file, bytes, sizeof(bytes), &length);
    }
    (void)tb_stream_close(&file);
    if (read != TB_STREAM_OK)
    {
        (void)tb_fmt_print_error("minimal_console: cannot read '%s': %s\n", name,
                                 tb_stream_result_name(read));
        return EXIT_FAILURE;
    }
    (void)tb_fmt_print("%llu %llu %llu %s\n", (unsigned long long)lines, (unsigned long long)words,
                       (unsigned long long)total, name);
    return tb_fmt_flush() ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    int status = EXIT_FAILURE;

    if (!tb_process_get_arguments(count, values, &arguments))
    {
        return EXIT_FAILURE;
    }
    if (tb_cli_parse(&program, arguments.count, arguments.values, &outcome) != TB_CLI_OK)
    {
        status = tb_cli_finish(&outcome);
    }
    else
    {
        status = count_file(file_name);
    }
    tb_process_release_arguments(&arguments);
    return status;
}
