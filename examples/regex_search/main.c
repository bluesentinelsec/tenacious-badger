/* A console program over the regular expressions: it finds a pattern in a
 * UTF-8 file and says where, as `grep -on` does, with the column counted in
 * characters and the groups that took part named:
 *
 *     regex_search '(?<user>\w+)@(?<host>[\w.]+)' notes.txt
 *     4:10: brock@sett.example user=brock host=sett.example
 *     4:30: mel@sett.example user=mel host=sett.example
 *     2 matches in 5 lines
 *
 * or writes the file with every match replaced:
 *
 *     regex_search --replace '${d}/${m}/${y}' '(?<y>\d{4})-(?<m>\d\d)-(?<d>\d\d)' notes.txt
 *
 * A pattern the library refuses is shown with a mark under where it is
 * wrong, and the reason. It is the reference application of library
 * benchmark S (a competent regex library) for the console profile, and an
 * independent consumer of it: it compiles a pattern once, matches every line
 * with one matcher, uses the views it is given with the string library, and
 * builds what it prints with a text builder. It needs no window, no GPU and
 * no Ruby.
 *
 * Exit status: 0 when the file was searched, whether or not the pattern was
 * in it; 1 when it could not be read or is not UTF-8; and 2 for a wrong
 * command line or a refused pattern. */
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/regex.h"
#include "badger/text.h"
#include "badger/text_builder.h"
#include "badger/utf8.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

/* The largest file searched: the whole file is read into memory. */
#define LARGEST_FILE ((size_t)256 * 1024 * 1024)
/* The groups whose spans a match reports; a pattern may have more. */
#define GROUPS_SHOWN 16
#define EXIT_USAGE 2

static const char *pattern_text = NULL;
static const char *file_name = NULL;
static const char *replacement = NULL;
static bool ignore_case = false;
static bool unicode_classes = false;
static const tb_cli_option options[] = {
    {.short_name = 'i',
     .long_name = "ignore-case",
     .flag = &ignore_case,
     .help = "Match letters whatever their case, by Unicode's simple case folding."},
    {.short_name = 'u',
     .long_name = "unicode",
     .flag = &unicode_classes,
     .help = "Make \\w, \\d, \\s and \\b Unicode's, not only ASCII's."},
    {.short_name = 'r',
     .long_name = "replace",
     .text = &replacement,
     .name = "TEMPLATE",
     .help = "Write the file with each match replaced: $1 or ${name} is a group, $$ is '$'."},
    {.name = "PATTERN", .text = &pattern_text, .required = true, .help = "What to find."},
    {.name = "FILE", .text = &file_name, .required = true, .help = "The UTF-8 file to search."},
};
static const tb_cli_command program = {
    .name = "regex_search",
    .version = "0.1.0",
    .description = "Find a regular expression in a UTF-8 file, or replace what it matches.\n\n",
    .options = options,
    .option_count = TB_CLI_COUNT_OF(options)};

/* Says why a pattern or a template was refused, with a mark under the
 * characters it was refused at. */
static void report_refusal(const char *what, tb_text text, const tb_regex_error *error)
{
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    size_t column = 0;
    size_t width = 0;

    /* The offset and the length are in bytes; the mark is under characters. */
    (void)tb_utf8_count(text.bytes, error->offset, &column);
    (void)tb_utf8_count(text.bytes + error->offset, error->length, &width);
    tb_text_builder_append_format(&output, "regex_search: the %s is refused (%s): %s\n  %.*s\n  ",
                                  what, tb_regex_result_name(error->result), error->message,
                                  (int)text.length, text.bytes);
    for (size_t index = 0; index < column; index++)
    {
        tb_text_builder_append_byte(&output, ' ');
    }
    tb_text_builder_append_byte(&output, '^');
    for (size_t index = 1; index < width; index++)
    {
        tb_text_builder_append_byte(&output, '~');
    }
    tb_text_builder_append_byte(&output, '\n');
    (void)tb_fmt_print_error("%s", tb_text_builder_cstr(&output));
    tb_text_builder_release(&output);
}

/* Appends each match of a line: where it is, what it is, and its groups. */
static size_t list_matches(const tb_regex *regex, tb_regex_matcher *matcher, tb_text line,
                           size_t line_number, tb_text_builder *output)
{
    tb_regex_span groups[GROUPS_SHOWN] = {{0, 0}};
    const size_t group_count =
        tb_regex_group_count(regex) < GROUPS_SHOWN ? tb_regex_group_count(regex) : GROUPS_SHOWN;
    tb_regex_iterator iterator = tb_regex_iterate(matcher, line);
    size_t matches = 0;

    while (tb_regex_next(&iterator, groups, group_count))
    {
        size_t column = 0;
        /* A match begins at a character, so the bytes before it count. */
        (void)tb_utf8_count(line.bytes, groups[0].begin, &column);
        const tb_text whole = tb_regex_span_text(line, groups[0]);
        tb_text_builder_append_format(output, "%zu:%zu: %.*s", line_number, column + 1,
                                      (int)whole.length, whole.bytes);
        for (size_t group = 1; group < group_count; group++)
        {
            const tb_text name = tb_regex_group_name(regex, group);
            const tb_text value = tb_regex_span_text(line, groups[group]);

            if (!tb_regex_span_found(groups[group]))
            {
                continue;
            }
            if (name.length > 0)
            {
                tb_text_builder_append_format(output, " %.*s=", (int)name.length, name.bytes);
            }
            else
            {
                tb_text_builder_append_format(output, " %zu=", group);
            }
            tb_text_builder_append(output, value);
        }
        tb_text_builder_append_byte(output, '\n');
        matches++;
    }
    return matches;
}

/* Searches or replaces line by line, so that ^ and $ are a line's ends. */
static int search_text(const tb_regex *regex, tb_text contents, tb_text_builder *output)
{
    tb_regex_matcher *const matcher = tb_regex_matcher_create(NULL, regex);
    tb_text_splitter lines = tb_text_split(contents, TB_TEXT("\n"));
    tb_text line = {0};
    tb_regex_error error = TB_REGEX_ERROR_INIT;
    size_t line_count = 0;
    size_t total = 0;
    int status = EXIT_SUCCESS;

    while (tb_text_split_next(&lines, &line))
    {
        const bool last = (size_t)(line.bytes - contents.bytes) + line.length == contents.length;

        /* The empty part after a last newline is no line. */
        if (last && line.length == 0)
        {
            break;
        }
        line_count++;
        if (replacement == NULL)
        {
            total += list_matches(regex, matcher, line, line_count, output);
            continue;
        }
        size_t replaced = 0;
        const tb_text template_text = tb_text_from_cstr(replacement);
        if (tb_regex_replace(output, matcher, line, template_text, SIZE_MAX, &replaced, &error) !=
            TB_REGEX_OK)
        {
            report_refusal("replacement", template_text, &error);
            status = EXIT_USAGE;
            break;
        }
        tb_text_builder_append_byte(output, '\n');
        total += replaced;
    }
    if (status == EXIT_SUCCESS && replacement == NULL)
    {
        tb_text_builder_append_format(output, "%zu %s in %zu lines\n", total,
                                      total == 1 ? "match" : "matches", line_count);
    }
    else if (status == EXIT_SUCCESS)
    {
        tb_text_builder_append_format(output, "%zu %s\n", total,
                                      total == 1 ? "replacement" : "replacements");
    }
    tb_regex_matcher_destroy(matcher);
    return status;
}

static int search_file(const tb_regex *regex, const char *name)
{
    tb_fs_buffer file = {0};
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    size_t error = 0;

    const tb_fs_result read = tb_fs_read_file(tb_path_from_string(name), NULL, LARGEST_FILE, &file);
    if (read != TB_FS_OK)
    {
        (void)tb_fmt_print_error("regex_search: cannot read '%s': %s\n", name,
                                 tb_fs_result_name(read));
        return EXIT_FAILURE;
    }
    const tb_text contents = tb_text_make((const char *)file.data, file.length);
    int status = EXIT_FAILURE;
    if (!tb_utf8_validate(contents.bytes, contents.length, &error))
    {
        (void)tb_fmt_print_error("regex_search: '%s' is not UTF-8: byte %zu is wrong\n", name,
                                 error);
    }
    else
    {
        status = search_text(regex, contents, &output);
    }
    if (status == EXIT_SUCCESS)
    {
        (void)tb_fmt_print("%s", tb_text_builder_cstr(&output));
        status = tb_fmt_flush() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    tb_text_builder_release(&output);
    tb_fs_buffer_free(&file);
    return status;
}

static int run(void)
{
    const tb_text pattern = tb_text_from_cstr(pattern_text);
    tb_regex_options compile_options = {0};
    tb_regex_error error = TB_REGEX_ERROR_INIT;
    tb_regex *regex = NULL;

    if (ignore_case)
    {
        compile_options.flags |= TB_REGEX_IGNORE_CASE;
    }
    if (unicode_classes)
    {
        compile_options.flags |= TB_REGEX_UNICODE_CLASSES;
    }
    if (tb_regex_compile(NULL, pattern, &compile_options, &regex, &error) != TB_REGEX_OK)
    {
        report_refusal("pattern", pattern, &error);
        return EXIT_USAGE;
    }
    const int status = search_file(regex, file_name);
    tb_regex_destroy(regex);
    return status;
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
        status = run();
    }
    tb_process_release_arguments(&arguments);
    return status;
}
