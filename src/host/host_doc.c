/* `badger doc`: the documentation of the project in the current directory,
 * as `go doc` shows Go's; the front end of badger/doc.h. Without --symbol,
 * the project's summary; with it, what it names, in go doc's forms.
 * --unexported shows what is not exported, --all every member's whole doc,
 * --src the source, and --json the whole index for a program. -C, badger's
 * own option, shows a project elsewhere. Every argument is a named flag
 * (decision 0014). docs/badger-doc.md specifies it. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/doc.h"
#include "badger/memory.h"
#include "badger/process.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* Bytes enough for the current directory's path. */
#define TB_DOC_PATH_CAPACITY 4096
/* The candidates of an ambiguous symbol that are listed by name. */
#define TB_DOC_CANDIDATES 16
/* The exit status when the documentation cannot be shown. */
#define TB_DOC_EXIT_FAILURE 1
/* The width the text is wrapped to: go doc's, whatever the terminal. */
#define TB_DOC_WIDTH 80

/* What the command line asked for. */
typedef struct tb_doc_request
{
    const char *symbol;
    bool unexported;
    bool all;
    bool source;
    bool json;
} tb_doc_request;

/* Writes the files the index could not read, as diagnostics. */
static void tb_doc_report_problems(const tb_command_call *call, const tb_doc_index *index)
{
    for (size_t position = 0; position < tb_doc_index_problem_count(index); position++)
    {
        const tb_doc_problem *problem = tb_doc_index_problem_at(index, position);
        if (problem->line > 0)
        {
            tb_command_print_error(call, "%s:%u:1: error: %s\n", problem->file,
                                   (unsigned)problem->line, problem->message);
        }
        else
        {
            tb_command_print_error(call, "%s: error: %s\n", problem->file, problem->message);
        }
    }
}

/* Writes a rendering, which the caller no longer owns. */
static int tb_doc_write(const tb_command_call *call, char *text)
{
    if (text == NULL)
    {
        tb_command_error(call, "the documentation could not be written");
        return TB_DOC_EXIT_FAILURE;
    }
    tb_command_print(call, "%s", text);
    tb_free(text);
    return EXIT_SUCCESS;
}

/* Says what an unfound symbol found instead, and returns the status. */
static int tb_doc_not_shown(const tb_command_call *call, const char *symbol,
                            tb_doc_lookup_result result, const tb_doc_entry *const *candidates,
                            size_t count)
{
    if (result == TB_DOC_LOOKUP_INVALID)
    {
        tb_command_error(call,
                         "%s is not a symbol: write Name, Outer::Name, Name.method or "
                         "Name#method",
                         symbol);
        return TB_CLI_EXIT_USAGE;
    }
    if (result == TB_DOC_LOOKUP_NOT_FOUND)
    {
        tb_command_error(call, "no symbol %s in the project", symbol);
        return TB_DOC_EXIT_FAILURE;
    }
    if (result == TB_DOC_LOOKUP_UNEXPORTED)
    {
        tb_command_error(call,
                         "%s is private or internal: badger doc --unexported --symbol %s "
                         "shows it",
                         symbol, symbol);
    }
    else
    {
        tb_command_error(call, "%s is ambiguous: it names", symbol);
    }
    size_t listed = count < TB_DOC_CANDIDATES ? count : TB_DOC_CANDIDATES;
    for (size_t position = 0; position < listed; position++)
    {
        const tb_doc_entry *entry = candidates[position];
        tb_command_print_error(call, "\t%s (%s, %s:%u)\n", entry->path,
                               tb_doc_kind_name(entry->kind), entry->file, (unsigned)entry->line);
    }
    if (count > listed)
    {
        tb_command_print_error(call, "\tand %zu more\n", count - listed);
    }
    return TB_DOC_EXIT_FAILURE;
}

/* Shows what the request asks of a loaded index. */
static int tb_doc_show(const tb_command_call *call, const tb_doc_index *index,
                       const tb_doc_request *request)
{
    tb_doc_render_options options = {0};
    options.width = TB_DOC_WIDTH;
    options.include_unexported = request->unexported;
    options.all = request->all;
    size_t length = 0;
    if (request->json)
    {
        return tb_doc_write(call, tb_doc_render_json(index, request->unexported, &length));
    }
    if (request->symbol == NULL)
    {
        return tb_doc_write(call, tb_doc_render_project(index, &options, &length));
    }
    const tb_doc_entry *candidates[TB_DOC_CANDIDATES] = {0};
    size_t count = 0;
    tb_doc_lookup_result result = tb_doc_lookup(index, request->symbol, request->unexported,
                                                candidates, TB_DOC_CANDIDATES, &count);
    if (result != TB_DOC_LOOKUP_FOUND)
    {
        return tb_doc_not_shown(call, request->symbol, result, candidates, count);
    }
    if (request->source)
    {
        return tb_doc_write(call, tb_doc_render_source(index, candidates[0], &length));
    }
    return tb_doc_write(call, tb_doc_render_entry(index, candidates[0], &options, &length));
}

int tb_host_command_doc(const tb_command_call *call)
{
    tb_doc_request request = {0};
    const tb_cli_option options[] = {
        {.short_name = 's',
         .long_name = "symbol",
         .name = "SYMBOL",
         .text = &request.symbol,
         .help = "What to show: a module, class or constant by its name or path (Greeting, "
                 "Cli::App), or a member of one (Greeting.greet, App#run). Without it, the "
                 "project."},
        {.short_name = 'u',
         .long_name = "unexported",
         .flag = &request.unexported,
         .help = "Show what is not exported too: private methods, and internal/."},
        {.short_name = 'a',
         .long_name = "all",
         .flag = &request.all,
         .help = "Show each member's whole doc, not only its summary."},
        {.long_name = "src",
         .flag = &request.source,
         .help = "Show the symbol's source, from its doc comment to its end."},
        {.long_name = "json",
         .flag = &request.json,
         .help = "Write the whole index as one JSON document, for a program to read."},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Show the documentation of the project in the current directory, as go doc does: "
            "without --symbol, its namespace, description, and each module and class with "
            "its summary; with it, the symbol's declaration and doc, then its members'. Names "
            "match as written first, then without case. Only what another project may use is "
            "shown, unless --unexported is given.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger doc\n"
                  "  badger doc --symbol Greeting\n"
                  "  badger doc -s Greeting.greet\n"
                  "  badger doc --src --symbol App#run\n"
                  "  badger -C tools/weather doc --json\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_DOC_PATH_CAPACITY] = {0};

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (request.json && (request.symbol != NULL || request.source))
    {
        return tb_command_usage_error(
            call, "--json writes the whole index: give it no --symbol and no --src");
    }
    if (request.source && request.symbol == NULL)
    {
        return tb_command_usage_error(call, "--src shows a symbol's source: name one, as badger "
                                            "doc --src --symbol Greeting");
    }
    const size_t length = tb_process_current_directory(directory, sizeof(directory));
    if (length == 0 || length >= sizeof(directory))
    {
        tb_command_error(call, "the current directory could not be read");
        return TB_DOC_EXIT_FAILURE;
    }
    tb_doc_index *index = tb_doc_index_create();
    int status = TB_DOC_EXIT_FAILURE;
    const tb_doc_result loaded = tb_doc_index_load_project(index, directory);
    if (loaded != TB_DOC_OK)
    {
        tb_command_error(call, "the project could not be read: %s", tb_doc_result_name(loaded));
        goto cleanup;
    }
    tb_doc_report_problems(call, index);
    status = tb_doc_show(call, index, &request);

cleanup:
    tb_doc_index_destroy(index);
    return status;
}
