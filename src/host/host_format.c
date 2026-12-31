/* `badger format` and `badger fmt`: the Ruby of the project in the current
 * directory written in its one layout and spelling, as gofmt does for Go;
 * the front end of badger/ruby_format.h's tb_ruby_format_tree(). By default
 * it formats the project in place and lists the files it changed; --check
 * lists the files that are not formatted, and --diff shows how, both
 * without changing them. docs/badger-format.md specifies it. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/color.h"
#include "badger/command.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/process.h"
#include "badger/ruby_format.h"
#include "badger/str.h"
#include "badger/tool.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes enough for the current directory's path, and a file's below it. */
#define TB_FORMAT_PATH_CAPACITY 4096

/* The file that makes a directory a project (decision 0010). */
#define TB_FORMAT_MANIFEST "project.json"

/* Writes a diagnostic in the one shape decision 0010 gives them:
 * file:line:column: severity: message [rule]. Every diagnostic of the
 * formatter is an error: it fails the command. */
static void tb_format_print_diagnostic(const tb_command_call *call,
                                       const tb_ruby_format_diagnostic *diagnostic)
{
    if (diagnostic->line == 0)
    {
        tb_command_diagnostic(call, "%s: error: %s [%s]\n", diagnostic->file, diagnostic->message,
                              diagnostic->rule);
    }
    else if (diagnostic->column == 0)
    {
        tb_command_diagnostic(call, "%s:%u: error: %s [%s]\n", diagnostic->file,
                              (unsigned)diagnostic->line, diagnostic->message, diagnostic->rule);
    }
    else
    {
        tb_command_diagnostic(call, "%s:%u:%u: error: %s [%s]\n", diagnostic->file,
                              (unsigned)diagnostic->line, (unsigned)diagnostic->column,
                              diagnostic->message, diagnostic->rule);
    }
}

/* Whether the directory holds a project's manifest. */
static bool tb_format_is_project(const char *directory)
{
    char manifest[TB_FORMAT_PATH_CAPACITY] = {0};
    size_t length =
        tb_fmt_buffer(manifest, sizeof(manifest), "%s/%s", directory, TB_FORMAT_MANIFEST);
    tb_fs_info info = TB_ZERO;
    return length < sizeof(manifest) &&
           tb_fs_query(TB_LITERAL(tb_path_view){manifest, length}, &info) == TB_FS_OK &&
           info.kind == TB_FS_REGULAR;
}

int tb_host_command_format(const tb_command_call *call)
{
    bool check = false;
    bool diff = false;
    const tb_cli_option options[] = {
        {.short_name = 'c',
         .long_name = "check",
         .help = "List the files that are not formatted, and change none, as gofmt -l does. It "
                 "exits 1 when there is one.",
         .flag = &check},
        {.short_name = 'd',
         .long_name = "diff",
         .help = "Show how each file that is not formatted would change, as a unified diff, and "
                 "change none, as gofmt -d does. It exits 1 when there is one.",
         .flag = &diff},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Format the Ruby of the project in the current directory, as gofmt does Go's: every "
            ".rb file in it, tests included, written in one layout with one spelling of each "
            "thing. Nothing hidden, such as .badger, and nothing in out/ is touched. By default "
            "each file is formatted in place, and the files it changed are listed. What the "
            "formatter cannot fix is reported as file:line:column: error: message [rule], and "
            "any report makes it exit 1.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger format\n"
                  "  badger fmt -c                     # for CI\n"
                  "  badger -C tools/weather format --diff\n\n"
                  "See docs/badger-format.md.\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_FORMAT_PATH_CAPACITY] = {0};

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    const size_t length = tb_process_current_directory(directory, sizeof(directory));
    if (length == 0 || length >= sizeof(directory))
    {
        tb_command_error(call, "the current directory could not be read");
        return TB_TOOL_EXIT_FAILURE;
    }
    if (!tb_format_is_project(directory))
    {
        tb_command_error(call,
                         "no project here: run it in a project's directory, the one that holds "
                         "project.json, or name one with badger -C DIR format");
        return TB_TOOL_EXIT_FAILURE;
    }

    tb_ruby_format_tree_options tree = {0};
    tree.write = !check && !diff;
    tb_ruby_format_report *report = NULL;
    const tb_fs_result walked = tb_ruby_format_tree(directory, &tree, &report);
    bool failed = false;
    for (size_t index = 0; index < tb_ruby_format_report_count(report); index++)
    {
        const tb_ruby_format_file *file = tb_ruby_format_report_file(report, index);
        if (file->io != TB_FS_OK)
        {
            tb_command_error(call, "%s: %s", file->path, tb_fs_result_name(file->io));
            failed = true;
        }
        if (file->output != NULL)
        {
            for (size_t at = 0; at < tb_ruby_format_diagnostic_count(file->output); at++)
            {
                tb_format_print_diagnostic(call, tb_ruby_format_diagnostic_at(file->output, at));
                failed = true;
            }
        }
        if (!file->changed)
        {
            continue;
        }
        if (file->written || check)
        {
            (void)tb_command_print(call, "%s\n", file->path);
        }
        if (diff)
        {
            tb_color_write_diff(call->io->output, call->io->output_context,
                                tb_command_colors(call, TB_PROCESS_OUTPUT), file->diff,
                                file->diff_length);
        }
        failed = failed || check || diff;
    }
    tb_ruby_format_report_destroy(report);
    if (walked != TB_FS_OK)
    {
        tb_command_error(call, "the project could not be read: %s", tb_fs_result_name(walked));
        failed = true;
    }
    return failed ? TB_TOOL_EXIT_FAILURE : TB_TOOL_EXIT_SUCCESS;
}
