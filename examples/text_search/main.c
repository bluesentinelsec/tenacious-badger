/* A console program over the string library: it finds a word in a UTF-8
 * file and says where, as `grep -n` does, with the column counted in
 * characters rather than bytes:
 *
 *     text_search --ignore-case badger notes.txt
 *     2:11: The honey Badger does not wait.
 *     4:5: Ünë badger, two badgers.
 *     4:17: Ünë badger, two badgers.
 *     3 matches in 5 lines, 118 characters, 128 bytes
 *
 * A file that is not UTF-8 is refused, with the offset of the first byte
 * that is wrong. It is the reference application of library benchmark R (a
 * competent string library) for the console profile: it reads a file, checks
 * it, counts its characters, splits it into lines without copying them,
 * searches them, ignores ASCII case through a lowered copy, and builds what
 * it prints with the productivity layer's text builder. It needs no window,
 * no GPU and no Ruby.
 *
 * Exit status: 0 when the file was searched, whether or not the word was in
 * it; 1 when it could not be read or is not UTF-8; and 2 for a wrong command
 * line, as the library's own commands give them. */
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/text.h"
#include "badger/text_builder.h"
#include "badger/utf8.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

/* The largest file searched: the whole file is read into memory. */
#define LARGEST_FILE ((size_t)256 * 1024 * 1024)

static const char *word = NULL;
static const char *file_name = NULL;
static bool ignore_case = false;
static const tb_cli_option options[] = {
    {.short_name = 'i',
     .long_name = "ignore-case",
     .flag = &ignore_case,
     .help = "Match the letters A to Z whatever their case."},
    {.name = "WORD", .text = &word, .required = true, .help = "The text to find."},
    {.name = "FILE", .text = &file_name, .required = true, .help = "The UTF-8 file to search."},
};
static const tb_cli_command program = {
    .name = "text_search",
    .version = "0.1.0",
    .description = "Find a word in a UTF-8 file, and say on which line and in which column.\n\n",
    .options = options,
    .option_count = TB_CLI_COUNT_OF(options)};

/* What a search found, for the line that ends what it prints. */
typedef struct search_totals
{
    size_t matches;
    size_t lines;
    size_t characters;
} search_totals;

/* Appends a line to `output` for each occurrence of `pattern` in `contents`,
 * looked for in `haystack`: the contents themselves, or a copy of the same
 * length with its case changed. */
static void search_lines(tb_text contents, tb_text haystack, tb_text pattern,
                         tb_text_builder *output, search_totals *totals)
{
    tb_text_splitter lines = tb_text_split(contents, TB_TEXT("\n"));
    tb_text line = {0};

    while (tb_text_split_next(&lines, &line))
    {
        /* A line is a view into the contents, so its offset is where the
         * same line lies in the haystack. */
        const size_t line_start = (size_t)(line.bytes - contents.bytes);
        const size_t line_end = line_start + line.length;
        size_t found = tb_text_find(haystack, line_start, line_end, pattern);

        /* The empty part after a last newline is no line. */
        if (line_end == contents.length && line.length == 0)
        {
            break;
        }
        totals->lines++;
        while (found != TB_TEXT_NOT_FOUND)
        {
            size_t column = 0;

            /* The bytes before a match are whole characters, since the
             * pattern is valid UTF-8 and so is the line. */
            (void)tb_utf8_count(line.bytes, found - line_start, &column);
            tb_text_builder_append_format(output, "%zu:%zu: %.*s\n", totals->lines, column + 1,
                                          (int)line.length, line.bytes);
            totals->matches++;
            found = tb_text_find(haystack, found + pattern.length, line_end, pattern);
        }
    }
}

static int search_file(const char *name, tb_text pattern)
{
    tb_fs_buffer file = {0};
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    tb_text haystack = {0};
    tb_text needle = {0};
    search_totals totals = {0};
    size_t error = 0;
    int status = EXIT_FAILURE;

    const tb_fs_result read = tb_fs_read_file(tb_path_from_string(name), NULL, LARGEST_FILE, &file);
    if (read != TB_FS_OK)
    {
        (void)tb_fmt_print_error("text_search: cannot read '%s': %s\n", name,
                                 tb_fs_result_name(read));
        return EXIT_FAILURE;
    }
    const tb_text contents = tb_text_make((const char *)file.data, file.length);
    if (!tb_utf8_count(contents.bytes, contents.length, &totals.characters))
    {
        (void)tb_utf8_validate(contents.bytes, contents.length, &error);
        (void)tb_fmt_print_error("text_search: '%s' is not UTF-8: byte %zu is wrong\n", name,
                                 error);
        goto cleanup;
    }
    if (ignore_case)
    {
        haystack = tb_text_lower(NULL, contents);
        needle = tb_text_lower(NULL, pattern);
        search_lines(contents, haystack, needle, &output, &totals);
    }
    else
    {
        search_lines(contents, contents, pattern, &output, &totals);
    }
    tb_text_builder_append_format(&output, "%zu %s in %zu lines, %zu characters, %zu bytes\n",
                                  totals.matches, totals.matches == 1 ? "match" : "matches",
                                  totals.lines, totals.characters, contents.length);
    (void)tb_fmt_print("%s", tb_text_builder_cstr(&output));
    status = tb_fmt_flush() ? EXIT_SUCCESS : EXIT_FAILURE;

cleanup:
    tb_text_free(NULL, needle);
    tb_text_free(NULL, haystack);
    tb_text_builder_release(&output);
    tb_fs_buffer_free(&file);
    return status;
}

/* Whether a word from the command line can be searched for: not empty, and
 * UTF-8, so that each match begins at a character. */
static bool is_a_word(const char *candidate)
{
    const tb_text text = tb_text_from_cstr(candidate);
    size_t error = 0;

    return text.length > 0 && tb_utf8_validate(text.bytes, text.length, &error);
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
    else if (!is_a_word(word))
    {
        (void)tb_fmt_print_error("text_search: the word must be UTF-8 and not empty\n");
        status = 2;
    }
    else
    {
        status = search_file(file_name, tb_text_from_cstr(word));
    }
    tb_process_release_arguments(&arguments);
    return status;
}
