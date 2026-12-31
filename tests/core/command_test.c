/* A program of commands: the registry, the dispatch from a command line to
 * a command, the built-in help and version, the program's own options, and
 * the exit codes. Users read these messages, so the tests compare them. */
#include "badger/command.h"
#include "badger/str.h"

#include "badger/test.h"

#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * Streams that keep what is written, and a command that records its call.
 * ------------------------------------------------------------------------- */

#define CAPTURE_CAPACITY 4096

typedef struct capture
{
    char text[CAPTURE_CAPACITY];
    size_t length;
} capture;

static void capture_write(void *context, const char *bytes, size_t length)
{
    capture *const into = (capture *)context;
    const size_t room = CAPTURE_CAPACITY - 1 - into->length;
    const size_t taken = length < room ? length : room;
    memcpy(into->text + into->length, bytes, taken);
    into->length += taken;
    into->text[into->length] = '\0';
}

typedef struct streams
{
    capture output;
    capture error;
    tb_command_io io;
} streams;

static void streams_start(streams *into)
{
    memset(into, 0, sizeof(*into));
    into->io.output = capture_write;
    into->io.output_context = &into->output;
    into->io.error = capture_write;
    into->io.error_context = &into->error;
}

/* What the last call of the recording command saw. */
typedef struct recorded
{
    size_t calls;
    char name[64];
    size_t count;
    char arguments[8][32];
    int status;
} recorded;

static int record(const tb_command_call *call)
{
    recorded *const into = (recorded *)call->context;
    into->calls++;
    (void)tb_fmt_buffer(into->name, sizeof(into->name), "%s", call->name);
    into->count = call->count;
    for (size_t index = 0; index < call->count && index < 8; index++)
    {
        (void)tb_fmt_buffer(into->arguments[index], sizeof(into->arguments[index]), "%s",
                            call->arguments[index]);
    }
    (void)tb_command_print_error(call, "%s ran\n", call->name);
    return into->status;
}

/* A command with its own command line, for the help: `greet [WHO]`. */
static int greet(const tb_command_call *call)
{
    const char *who = "world";
    const tb_cli_option options[] = {{.name = "WHO", .help = "Whom to greet.", .text = &who}};
    const tb_cli_command command = {
        .name = call->name, .options = options, .option_count = TB_CLI_COUNT_OF(options)};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    (void)tb_command_print(call, "hello, %s\n", who);
    return EXIT_SUCCESS;
}

static tb_command_registry *make_registry(recorded *into)
{
    tb_command_registry *const registry = tb_command_registry_create();
    const tb_command build = {
        .name = "build", .summary = "Build it.", .run = record, .context = into, .version = 1};
    const tb_command hello = {.name = "greet", .summary = "Greet someone.", .run = greet};
    TB_TEST_REQUIRE_UINT(tb_command_register(registry, &build), ==, TB_COMMAND_OK);
    TB_TEST_REQUIRE_UINT(tb_command_register(registry, &hello), ==, TB_COMMAND_OK);
    return registry;
}

static int run_line(const tb_command_registry *registry, const tb_command_program *program,
                    size_t count, const char *const *line, streams *into)
{
    streams_start(into);
    return tb_command_main(registry, program, count, line, &into->io);
}

static const tb_command_program tool = {.name = "tool", .version = "1.2.3"};

/* -------------------------------------------------------------------------
 * The registry.
 * ------------------------------------------------------------------------- */

TB_TEST(core_command, a_new_registry_holds_help_and_version)
{
    tb_command_registry *const registry = tb_command_registry_create();
    TB_TEST_REQUIRE_UINT(tb_command_count(registry), ==, 2);
    TB_TEST_EXPECT_STRING(tb_command_at(registry, 0)->name, ==, "help");
    TB_TEST_EXPECT_STRING(tb_command_at(registry, 1)->name, ==, "version");
    TB_TEST_EXPECT(tb_command_find(registry, "help") != NULL);
    TB_TEST_EXPECT(tb_command_find(registry, "nope") == NULL);
    tb_command_registry_destroy(registry);
    tb_command_registry_destroy(NULL);
}

TB_TEST(core_command, commands_are_kept_in_the_order_of_their_names)
{
    /* The help lists them in this order, whatever order they came in. */
    recorded seen = {0};
    tb_command_registry *const registry = tb_command_registry_create();
    const char *const names[] = {"zeta",  "alpha", "mu",    "beta-2", "a1",
                                 "omega", "kappa", "delta", "gamma",  "epsilon"};
    for (size_t index = 0; index < TB_CLI_COUNT_OF(names); index++)
    {
        const tb_command command = {.name = names[index], .run = record, .context = &seen};
        TB_TEST_REQUIRE_UINT(tb_command_register(registry, &command), ==, TB_COMMAND_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_command_count(registry), ==, TB_CLI_COUNT_OF(names) + 2);
    for (size_t index = 1; index < tb_command_count(registry); index++)
    {
        TB_TEST_EXPECT_INT(tb_str_compare(tb_command_at(registry, index - 1)->name,
                                          tb_command_at(registry, index)->name),
                           <, 0);
    }
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, a_second_command_of_a_name_is_refused_until_the_first_is_removed)
{
    /* Replacing a command is removing it and registering another. */
    recorded first = {0};
    recorded second = {0};
    tb_command_registry *const registry = tb_command_registry_create();
    const tb_command one = {.name = "build", .run = record, .context = &first, .version = 1};
    const tb_command two = {.name = "build", .run = record, .context = &second, .version = 2};
    TB_TEST_REQUIRE_UINT(tb_command_register(registry, &one), ==, TB_COMMAND_OK);
    TB_TEST_EXPECT_UINT(tb_command_register(registry, &two), ==, TB_COMMAND_DUPLICATE);
    TB_TEST_EXPECT_UINT(tb_command_find(registry, "build")->version, ==, 1);
    TB_TEST_EXPECT_UINT(tb_command_unregister(registry, "build"), ==, TB_COMMAND_OK);
    TB_TEST_EXPECT_UINT(tb_command_unregister(registry, "build"), ==, TB_COMMAND_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_command_register(registry, &two), ==, TB_COMMAND_OK);
    TB_TEST_EXPECT_UINT(tb_command_find(registry, "build")->version, ==, 2);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, results_have_names)
{
    TB_TEST_EXPECT_STRING(tb_command_result_name(TB_COMMAND_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_command_result_name(TB_COMMAND_DUPLICATE), ==,
                          "a command of that name is registered already");
    TB_TEST_EXPECT_STRING(tb_command_result_name(TB_COMMAND_NOT_FOUND), ==,
                          "no command of that name is registered");
    TB_TEST_EXPECT_STRING(tb_command_result_name((tb_command_result)99), ==, "unknown result");
}

/* -------------------------------------------------------------------------
 * Dispatch.
 * ------------------------------------------------------------------------- */

TB_TEST(core_command, a_command_gets_its_own_arguments_under_its_full_name)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "build", "--release", "--", "x"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 5, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_REQUIRE_UINT(seen.calls, ==, 1);
    TB_TEST_EXPECT_STRING(seen.name, ==, "tool build");
    TB_TEST_REQUIRE_UINT(seen.count, ==, 4);
    TB_TEST_EXPECT_STRING(seen.arguments[0], ==, "tool build");
    TB_TEST_EXPECT_STRING(seen.arguments[1], ==, "--release");
    TB_TEST_EXPECT_STRING(seen.arguments[2], ==, "--");
    TB_TEST_EXPECT_STRING(seen.arguments[3], ==, "x");
    TB_TEST_EXPECT_STRING(out.error.text, ==, "tool build ran\n");
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, a_command_s_status_is_the_program_s)
{
    /* A command that runs a program exits with that program's code. */
    recorded seen = {.status = 7};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "build"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, line, &out), ==, 7);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, an_unknown_command_names_the_nearest)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "biuld"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, line, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT(tb_str_find(out.error.text, 0, TB_STR_END,
                               "tool: error: unknown command 'biuld'; did you mean 'build'?") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_UINT(out.output.length, ==, 0);
    TB_TEST_EXPECT_UINT(seen.calls, ==, 0);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, no_command_runs_the_default_one)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const tb_command_program program = {.name = "tool", .default_command = "build"};
    const char *const line[] = {"tool"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 1, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_REQUIRE_UINT(seen.calls, ==, 1);
    TB_TEST_EXPECT_STRING(seen.name, ==, "tool");
    TB_TEST_EXPECT_UINT(seen.count, ==, 1);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, options_first_are_the_default_command_s)
{
    /* So badger's studio keeps `badger --demo NAME`, under badger's name. */
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const tb_command_program program = {.name = "tool", .default_command = "build"};
    const char *const line[] = {"tool", "--demo", "x", "build"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 4, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_REQUIRE_UINT(seen.calls, ==, 1);
    TB_TEST_REQUIRE_UINT(seen.count, ==, 4);
    TB_TEST_EXPECT_STRING(seen.arguments[0], ==, "tool");
    TB_TEST_EXPECT_STRING(seen.arguments[1], ==, "--demo");
    TB_TEST_EXPECT_STRING(seen.arguments[3], ==, "build");
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, no_command_and_no_default_is_the_help_as_an_error)
{
    /* As `go` alone does: the help to standard error, and status 2. */
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 1, line, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT(tb_str_starts_with(out.error.text, "usage: tool [options] [<command> ...]"));
    TB_TEST_EXPECT_UINT(out.output.length, ==, 0);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, an_unknown_option_without_a_default_is_an_error)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "--frobnicate", "build"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 3, line, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT(tb_str_find(out.error.text, 0, TB_STR_END,
                               "tool: error: unknown option '--frobnicate'") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_UINT(seen.calls, ==, 0);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, a_double_dash_ends_the_program_s_options)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "--", "build", "now"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 4, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_REQUIRE_UINT(seen.calls, ==, 1);
    TB_TEST_REQUIRE_UINT(seen.count, ==, 2);
    TB_TEST_EXPECT_STRING(seen.arguments[1], ==, "now");
    tb_command_registry_destroy(registry);
}

/* -------------------------------------------------------------------------
 * The program's own options.
 * ------------------------------------------------------------------------- */

typedef struct started
{
    size_t calls;
    int status;
} started;

static int start(const tb_command_program *program, void *context)
{
    started *const into = (started *)context;
    (void)program;
    into->calls++;
    return into->status;
}

TB_TEST(core_command, the_program_s_options_come_before_the_command)
{
    /* As `git -C DIR status`: read, then the start, then the command. */
    recorded seen = {0};
    started began = {0};
    streams out;
    const char *log = NULL;
    bool quiet = false;
    const tb_cli_option options[] = {
        {.long_name = "log-file", .name = "FILE", .help = "Log there.", .text = &log},
        {.short_name = 'q', .help = "Say less.", .flag = &quiet},
    };
    const tb_command_program program = {.name = "tool",
                                        .options = options,
                                        .option_count = TB_CLI_COUNT_OF(options),
                                        .start = start,
                                        .context = &began};
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "--log-file", "a.log", "-q", "build", "--log-file"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 6, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(log, ==, "a.log");
    TB_TEST_EXPECT(quiet);
    TB_TEST_EXPECT_UINT(began.calls, ==, 1);
    TB_TEST_REQUIRE_UINT(seen.count, ==, 2);
    TB_TEST_EXPECT_STRING(seen.arguments[1], ==, "--log-file");

    const char *const joined[] = {"tool", "--log-file=b.log", "build"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 3, joined, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(log, ==, "b.log");
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, a_start_that_fails_ends_the_program)
{
    recorded seen = {0};
    started began = {.status = EXIT_FAILURE};
    streams out;
    const tb_command_program program = {.name = "tool", .start = start, .context = &began};
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "build"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 2, line, &out), ==, EXIT_FAILURE);
    TB_TEST_EXPECT_UINT(seen.calls, ==, 0);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, a_program_option_without_its_value_is_an_error)
{
    recorded seen = {0};
    streams out;
    const char *log = NULL;
    const tb_cli_option options[] = {
        {.long_name = "log-file", .name = "FILE", .help = "Log there.", .text = &log},
    };
    const tb_command_program program = {
        .name = "tool", .options = options, .option_count = TB_CLI_COUNT_OF(options)};
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "--log-file"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 2, line, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT(tb_str_find(out.error.text, 0, TB_STR_END, "--log-file") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_UINT(seen.calls, ==, 0);
    tb_command_registry_destroy(registry);
}

/* -------------------------------------------------------------------------
 * Help and the version.
 * ------------------------------------------------------------------------- */

TB_TEST(core_command, help_lists_every_command_and_says_how_to_learn_more)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const asked[] = {"tool", "--help"};
    const char *const command[] = {"tool", "help"};
    const char *const expected = "usage: tool [options] [<command> ...]\n"
                                 "\n"
                                 "options:\n"
                                 "  -h, --help     Show this help and exit.\n"
                                 "      --version  Show the version and exit.\n"
                                 "\n"
                                 "commands:\n"
                                 "  build          Build it.\n"
                                 "  greet          Greet someone.\n"
                                 "  help           Explain the program, or one of its commands.\n"
                                 "  version        Write the program's version.\n"
                                 "\n"
                                 "Run 'tool help COMMAND' to learn more about a command.\n"
                                 "\n";
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, asked, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(out.output.text, ==, expected);
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, command, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(out.output.text, ==, expected);
    TB_TEST_EXPECT_UINT(out.error.length, ==, 0);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, a_program_s_own_epilog_replaces_how_to_learn_more)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const tb_command_program program = {.name = "tool", .epilog = "See the manual.\n\n"};
    const char *const line[] = {"tool", "-h"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 2, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(tb_str_ends_with(out.output.text, "version.\n\nSee the manual.\n\n"));
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, help_for_a_command_is_its_own)
{
    /* `tool help greet` is `tool greet --help`, as Cargo's help is. */
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "help", "greet"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 3, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(tb_str_starts_with(out.output.text, "usage: tool greet [options] [WHO]\n"));

    const char *const recorded_line[] = {"tool", "help", "build"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 3, recorded_line, &out), ==, EXIT_SUCCESS);
    TB_TEST_REQUIRE_UINT(seen.count, ==, 2);
    TB_TEST_EXPECT_STRING(seen.arguments[0], ==, "tool build");
    TB_TEST_EXPECT_STRING(seen.arguments[1], ==, "--help");
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, help_for_an_unknown_command_names_the_nearest)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "help", "gret"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 3, line, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT(tb_str_find(out.error.text, 0, TB_STR_END,
                               "unknown command 'gret'; did you mean 'greet'?") !=
                   TB_STR_NOT_FOUND);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, help_takes_one_command)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "help", "greet", "build"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 4, line, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT(tb_str_find(out.error.text, 0, TB_STR_END, "tool help: error:") !=
                   TB_STR_NOT_FOUND);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, the_version_command_writes_what_the_option_writes)
{
    /* As Cargo's `cargo version` and `cargo --version` do. */
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const option[] = {"tool", "--version"};
    const char *const command[] = {"tool", "version"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, option, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(out.output.text, ==, "tool 1.2.3\n");
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, command, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(out.output.text, ==, "tool 1.2.3\n");

    const char *const extra[] = {"tool", "version", "--short"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 3, extra, &out), ==, TB_CLI_EXIT_USAGE);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, a_program_without_a_version_says_so)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const tb_command_program program = {.name = "tool"};
    const char *const line[] = {"tool", "version"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 2, line, &out), ==, EXIT_FAILURE);
    TB_TEST_EXPECT_STRING(out.error.text, ==, "tool version: error: tool has no version\n");
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, a_command_s_bad_arguments_are_its_usage_error)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "greet", "--loud"};
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 3, line, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_STRING(out.error.text, ==,
                          "usage: tool greet [options] [WHO]\n"
                          "tool greet: error: unknown option '--loud'\n"
                          "Run 'tool greet --help' for more.\n");
    TB_TEST_EXPECT_STRING(out.output.text, ==, "");
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 3,
                                TB_TEMPORARY_ARRAY(const char *, "tool", "greet", "badger"), &out),
                       ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(out.output.text, ==, "hello, badger\n");
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, write_help_needs_no_command_line)
{
    recorded seen = {0};
    capture text = TB_ZERO;
    tb_command_registry *const registry = make_registry(&seen);
    tb_command_write_help(registry, &tool, capture_write, &text);
    TB_TEST_EXPECT(tb_str_starts_with(text.text, "usage: tool [options] [<command> ...]\n"));
    tb_command_registry_destroy(registry);
}

/* -------------------------------------------------------------------------
 * A program's arguments: --args, and nothing before it.
 * ------------------------------------------------------------------------- */

typedef struct program_arguments
{
    size_t calls;
    bool verbose;
    const char *const *rest;
    size_t count;
    /* The words, kept: the command line they point into is the call's. */
    const char *words[8];
    int status;
    const char *with;
} program_arguments;

/* A command that runs a program: `--verbose`, `--with`, then `--args`. */
static int runner(const tb_command_call *call)
{
    program_arguments *const into = (program_arguments *)call->context;
    tb_cli_option options[3] = {
        {.long_name = "verbose", .help = "Say more.", .flag = &into->verbose},
        {.short_name = 'w', .long_name = "with", .help = "Use this.", .text = &into->with},
        {0},
    };
    options[2] = tb_command_args_option(&into->rest, &into->count);
    const tb_cli_command command = {
        .name = call->name, .options = options, .option_count = TB_CLI_COUNT_OF(options)};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    into->calls++;
    if (!tb_command_check_args(call, &command))
    {
        return TB_CLI_EXIT_USAGE;
    }
    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    for (size_t index = 0; index < into->count && index < TB_CLI_COUNT_OF(into->words); index++)
    {
        into->words[index] = into->rest[index];
    }
    return into->status;
}

static int run_runner(program_arguments *into, size_t count, const char *const *line, streams *out)
{
    tb_command_registry *const registry = tb_command_registry_create();
    const tb_command entry = {.name = "run", .run = runner, .context = into};
    TB_TEST_REQUIRE_UINT(tb_command_register(registry, &entry), ==, TB_COMMAND_OK);
    const int status = run_line(registry, &tool, count, line, out);
    tb_command_registry_destroy(registry);
    return status;
}

TB_TEST(core_command, args_gives_the_program_every_word_after_it)
{
    program_arguments given = {0};
    streams out;
    const char *const line[] = {"tool",   "run",       "--verbose", "--args",
                                "in.txt", "two words", "--verbose", "--"};

    TB_TEST_EXPECT_INT(run_runner(&given, TB_CLI_COUNT_OF(line), line, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(given.verbose);
    TB_TEST_REQUIRE_UINT(given.count, ==, 4);
    TB_TEST_EXPECT_STRING(given.words[0], ==, "in.txt");
    TB_TEST_EXPECT_STRING(given.words[1], ==, "two words");
    TB_TEST_EXPECT_STRING(given.words[2], ==, "--verbose");
    TB_TEST_EXPECT_STRING(given.words[3], ==, "--");

    /* --args last: no arguments; and none at all: none either. */
    program_arguments empty = {0};
    const char *const last[] = {"tool", "run", "--args"};
    TB_TEST_EXPECT_INT(run_runner(&empty, 3, last, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_UINT(empty.count, ==, 0);
}

TB_TEST(core_command, an_options_value_before_args_is_its_own)
{
    static const char *const apart[] = {"tool", "run", "--with", "a.txt", "--args", "b.txt"};
    static const char *const joined[] = {"tool",      "run",    "--with=a.txt",
                                         "--verbose", "--args", "b.txt"};
    static const char *const letter[] = {"tool", "run", "-w", "a.txt", "--args", "b.txt"};
    const char *const *const lines[] = {apart, joined, letter};

    for (size_t index = 0; index < TB_CLI_COUNT_OF(lines); index++)
    {
        program_arguments given = {0};
        streams out;
        TB_TEST_CONTEXT("line %zu", index);
        TB_TEST_EXPECT_INT(run_runner(&given, 6, lines[index], &out), ==, EXIT_SUCCESS);
        TB_TEST_REQUIRE(given.with != NULL);
        TB_TEST_EXPECT_STRING(given.with, ==, "a.txt");
        TB_TEST_REQUIRE_UINT(given.count, ==, 1);
        TB_TEST_EXPECT_STRING(given.words[0], ==, "b.txt");
    }
}

TB_TEST(core_command, a_word_or_a_double_dash_before_args_points_to_args)
{
    static const char *const words[] = {"tool", "run", "input.txt"};
    static const char *const dashes[] = {"tool", "run", "--", "input.txt"};
    static const char *const late[] = {"tool", "run", "--verbose", "x", "--args", "y"};
    const char *const *const lines[] = {words, dashes, late};
    const size_t counts[] = {3, 4, 6};

    for (size_t index = 0; index < TB_CLI_COUNT_OF(lines); index++)
    {
        program_arguments given = {0};
        streams out;
        TB_TEST_CONTEXT("line %zu", index);
        TB_TEST_EXPECT_INT(run_runner(&given, counts[index], lines[index], &out), ==,
                           TB_CLI_EXIT_USAGE);
        TB_TEST_EXPECT_STRING(out.error.text, ==,
                              "tool run: error: use --args to pass arguments to the program\n"
                              "Run 'tool run --help' for more.\n");
        TB_TEST_EXPECT_UINT(given.count, ==, 0);
    }
}

/* -------------------------------------------------------------------------
 * Color: a caller's streams, which are no terminal, are colored only under
 * always, and then byte for byte as badger/color.h styles them.
 * ------------------------------------------------------------------------- */

/* The red error: of a command, and the usage error of its command line. */
TB_TEST(core_command, always_colors_a_commands_errors)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const tb_command_style style = {.color = TB_COLOR_ALWAYS};
    const tb_command_program program = {.name = "tool", .style = &style};
    const char *const line[] = {"tool", "version"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 2, line, &out), ==, EXIT_FAILURE);
    TB_TEST_EXPECT_STRING(out.error.text, ==,
                          "\x1b[1mtool version:\x1b[0m \x1b[1;31merror:\x1b[0m tool has no "
                          "version\n");

    const char *const wrong[] = {"tool", "greet", "--loud"};
    TB_TEST_EXPECT_INT(run_line(registry, &program, 3, wrong, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_STRING(out.error.text, ==,
                          "\x1b[1musage:\x1b[0m tool greet [options] [WHO]\n"
                          "\x1b[1mtool greet:\x1b[0m \x1b[1;31merror:\x1b[0m unknown option "
                          "'--loud'\n"
                          "Run 'tool greet --help' for more.\n");
    tb_command_registry_destroy(registry);
}

/* The help's headings bold and its names picked out; the columns are those
 * of the plain help, the escapes taking none. */
TB_TEST(core_command, always_colors_the_helps_headings_and_names)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const tb_command_style style = {.color = TB_COLOR_ALWAYS};
    const tb_command_program program = {.name = "tool", .version = "1.2.3", .style = &style};
    const char *const asked[] = {"tool", "--help"};
    const char *const expected =
        "\x1b[1musage:\x1b[0m tool [options] [<command> ...]\n"
        "\n"
        "\x1b[1moptions:\x1b[0m\n"
        "  \x1b[1;36m-h, --help\x1b[0m     Show this help and exit.\n"
        "      \x1b[1;36m--version\x1b[0m  Show the version and exit.\n"
        "\n"
        "\x1b[1mcommands:\x1b[0m\n"
        "  \x1b[1;36mbuild\x1b[0m          Build it.\n"
        "  \x1b[1;36mgreet\x1b[0m          Greet someone.\n"
        "  \x1b[1;36mhelp\x1b[0m           Explain the program, or one of its commands.\n"
        "  \x1b[1;36mversion\x1b[0m        Write the program's version.\n"
        "\n"
        "Run 'tool help COMMAND' to learn more about a command.\n"
        "\n";
    TB_TEST_EXPECT_INT(run_line(registry, &program, 2, asked, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(out.output.text, ==, expected);
    tb_command_registry_destroy(registry);
}

/* auto and never write no escape byte to a caller's streams. */
TB_TEST(core_command, auto_and_never_write_no_escapes_to_a_callers_streams)
{
    const tb_color_when whens[] = {TB_COLOR_AUTO, TB_COLOR_NEVER};
    for (size_t index = 0; index < TB_CLI_COUNT_OF(whens); index++)
    {
        recorded seen = {0};
        streams out;
        tb_command_registry *const registry = make_registry(&seen);
        const tb_command_style style = {.color = whens[index]};
        const tb_command_program program = {.name = "tool", .style = &style};
        const char *const wrong[] = {"tool", "greet", "--loud"};
        const char *const help[] = {"tool", "help"};
        TB_TEST_CONTEXT("%s", tb_color_when_name(whens[index]));
        (void)run_line(registry, &program, 3, wrong, &out);
        TB_TEST_EXPECT(tb_str_find_char(out.error.text, 0, TB_STR_END, '\x1b') == TB_STR_NOT_FOUND);
        (void)run_line(registry, &program, 2, help, &out);
        TB_TEST_EXPECT(tb_str_find_char(out.output.text, 0, TB_STR_END, '\x1b') ==
                       TB_STR_NOT_FOUND);
        tb_command_registry_destroy(registry);
    }
}

/* What a command asks: its two streams, each on its own. */
static int ask_colors(const tb_command_call *call)
{
    bool *const answers = (bool *)call->context;
    answers[0] = tb_command_colors(call, TB_PROCESS_OUTPUT);
    answers[1] = tb_command_colors(call, TB_PROCESS_ERROR);
    return EXIT_SUCCESS;
}

TB_TEST(core_command, a_command_asks_whether_each_stream_is_colored)
{
    bool answers[2] = {false, false};
    tb_command_registry *const registry = tb_command_registry_create();
    const tb_command ask = {.name = "ask", .run = ask_colors, .context = answers, .version = 1};
    const tb_command_style always = {.color = TB_COLOR_ALWAYS};
    const tb_command_program program = {.name = "tool", .style = &always};
    const char *const line[] = {"tool", "ask"};
    streams out;

    TB_TEST_REQUIRE_UINT(tb_command_register(registry, &ask), ==, TB_COMMAND_OK);
    TB_TEST_EXPECT_INT(run_line(registry, &program, 2, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(answers[0] && answers[1]);
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(!answers[0] && !answers[1]);
    tb_command_registry_destroy(registry);
}

/* A diagnostic of a command, in its one shape, colored where its stream is. */
static int diagnose(const tb_command_call *call)
{
    tb_command_diagnostic(call, "%s:%d:%d: warning: %s [%s]\n", "main.rb", 4, 2, "unused", "style");
    return EXIT_SUCCESS;
}

TB_TEST(core_command, a_diagnostic_is_colored_where_its_stream_is)
{
    tb_command_registry *const registry = tb_command_registry_create();
    const tb_command lint = {.name = "lint", .run = diagnose, .version = 1};
    const tb_command_style always = {.color = TB_COLOR_ALWAYS};
    const tb_command_program colored = {.name = "tool", .style = &always};
    const char *const line[] = {"tool", "lint"};
    streams out;

    TB_TEST_REQUIRE_UINT(tb_command_register(registry, &lint), ==, TB_COMMAND_OK);
    TB_TEST_EXPECT_INT(run_line(registry, &colored, 2, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(out.error.text, ==,
                          "\x1b[1mmain.rb:4:2:\x1b[0m \x1b[1;33mwarning:\x1b[0m unused "
                          "\x1b[2m[style]\x1b[0m\n");
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(out.error.text, ==, "main.rb:4:2: warning: unused [style]\n");
    tb_command_registry_destroy(registry);
}

/* -------------------------------------------------------------------------
 * Help, in every spelling, wherever it is given (issue #549).
 * ------------------------------------------------------------------------- */

/* The spellings of help every command takes: the usual two, and the
 * capitals a caps-lock or a habit gives. */
static const char *const help_spellings[] = {"--help", "-h", "--HELP", "-H"};

TB_TEST(core_command, the_program_s_help_is_spelled_in_any_case)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    capture expected = TB_ZERO;

    tb_command_write_help(registry, &tool, capture_write, &expected);
    for (size_t index = 0; index < TB_CLI_COUNT_OF(help_spellings); index++)
    {
        const char *const line[] = {"tool", help_spellings[index]};
        TB_TEST_CONTEXT("%s", help_spellings[index]);
        TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, line, &out), ==, EXIT_SUCCESS);
        TB_TEST_EXPECT_STRING(out.output.text, ==, expected.text);
        TB_TEST_EXPECT_STRING(out.error.text, ==, "");
    }
    TB_TEST_EXPECT_UINT(seen.calls, ==, 0);
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, help_and_help_command_write_the_same_text)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    char expected[CAPTURE_CAPACITY] = {0};

    const char *const by_command[] = {"tool", "help", "greet"};
    TB_TEST_REQUIRE_INT(run_line(registry, &tool, 3, by_command, &out), ==, EXIT_SUCCESS);
    TB_TEST_REQUIRE(tb_str_starts_with(out.output.text, "usage: tool greet [options] [WHO]\n"));
    (void)tb_fmt_buffer(expected, sizeof(expected), "%s", out.output.text);
    for (size_t index = 0; index < TB_CLI_COUNT_OF(help_spellings); index++)
    {
        const char *const line[] = {"tool", "greet", help_spellings[index]};
        TB_TEST_CONTEXT("%s", help_spellings[index]);
        TB_TEST_EXPECT_INT(run_line(registry, &tool, 3, line, &out), ==, EXIT_SUCCESS);
        TB_TEST_EXPECT_STRING(out.output.text, ==, expected);
        TB_TEST_EXPECT_STRING(out.error.text, ==, "");
    }
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, a_command_s_help_wins_wherever_it_is_given)
{
    /* After a word that only --args may give, after an unknown option, and
     * after a good one: the help, and nothing run. */
    static const char *const after_word[] = {"tool", "run", "input.txt", "--HELP"};
    static const char *const after_unknown[] = {"tool", "run", "--frobnicate", "-H"};
    static const char *const after_good[] = {"tool", "run", "--verbose", "-h"};
    const char *const *const lines[] = {after_word, after_unknown, after_good};

    for (size_t index = 0; index < TB_CLI_COUNT_OF(lines); index++)
    {
        program_arguments given = {0};
        streams out;
        TB_TEST_CONTEXT("line %zu", index);
        TB_TEST_EXPECT_INT(run_runner(&given, 4, lines[index], &out), ==, EXIT_SUCCESS);
        TB_TEST_EXPECT(tb_str_starts_with(out.output.text, "usage: tool run [options]\n"));
        TB_TEST_EXPECT_STRING(out.error.text, ==, "");
        TB_TEST_EXPECT_UINT(given.count, ==, 0);
    }
}

TB_TEST(core_command, help_after_args_is_the_program_s_word)
{
    program_arguments given = {0};
    streams out;
    const char *const line[] = {"tool", "run", "--args", "--help", "-H"};

    TB_TEST_EXPECT_INT(run_runner(&given, 5, line, &out), ==, EXIT_SUCCESS);
    TB_TEST_REQUIRE_UINT(given.count, ==, 2);
    TB_TEST_EXPECT_STRING(given.words[0], ==, "--help");
    TB_TEST_EXPECT_STRING(given.words[1], ==, "-H");
    TB_TEST_EXPECT_STRING(out.output.text, ==, "");
}

/* A command that finds a wrong command line of its own. */
static int refuses(const tb_command_call *call)
{
    return tb_command_usage_error(call, "--%s and --%s cannot both be given", "json", "src");
}

TB_TEST(core_command, a_command_s_own_usage_error_has_the_parser_s_shape)
{
    tb_command_registry *const registry = tb_command_registry_create();
    const tb_command entry = {.name = "doc", .run = refuses};
    const char *const line[] = {"tool", "doc"};
    streams out;

    TB_TEST_REQUIRE_UINT(tb_command_register(registry, &entry), ==, TB_COMMAND_OK);
    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, line, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_STRING(out.error.text, ==,
                          "tool doc: error: --json and --src cannot both be given\n"
                          "Run 'tool doc --help' for more.\n");
    TB_TEST_EXPECT_STRING(out.output.text, ==, "");
    tb_command_registry_destroy(registry);
}

TB_TEST(core_command, an_unknown_command_points_to_the_program_s_help)
{
    recorded seen = {0};
    streams out;
    tb_command_registry *const registry = make_registry(&seen);
    const char *const line[] = {"tool", "gret"};

    TB_TEST_EXPECT_INT(run_line(registry, &tool, 2, line, &out), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_STRING(out.error.text, ==,
                          "usage: tool [options] [<command> ...]\n"
                          "tool: error: unknown command 'gret'; did you mean 'greet'?\n"
                          "Run 'tool --help' for more.\n");
    tb_command_registry_destroy(registry);
}
