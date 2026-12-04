/* Badger::Cli (badger/cli.h): a Ruby program declares its command line and
 * the parser in C reads it. Help, the version and a wrong command line end
 * the program; a right one returns the values. */
#include "tb_test.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/naming.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef struct cli_capture
{
    char out[2048];
    char err[2048];
    size_t out_length;
    size_t err_length;
} cli_capture;

static bool cli_write(void *context, tb_script_stream stream, const char *bytes, size_t length)
{
    cli_capture *capture = context;
    char *buffer = stream == TB_SCRIPT_ERROR ? capture->err : capture->out;
    size_t *used = stream == TB_SCRIPT_ERROR ? &capture->err_length : &capture->out_length;
    if (length >= sizeof(capture->out) - *used)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        buffer[*used + index] = bytes[index];
    }
    *used += length;
    buffer[*used] = '\0';
    return true;
}

static bool cli_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    (void)bytes;
    (void)capacity;
    *length = 0;
    return true;
}

static bool cli_flush(void *context)
{
    (void)context;
    return true;
}

typedef struct cli_state
{
    tb_vfs *vfs;
    tb_script *script;
    tb_script_console console;
    cli_capture capture;
} cli_state;

static void cli_start(cli_state *state)
{
    static const char *const features[] = {"console"};
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    memset(state, 0, sizeof(*state));
    state->vfs = tb_vfs_create(NULL);
    state->console.write_stream = cli_write;
    state->console.read_input = cli_read;
    state->console.flush = cli_flush;
    state->console.context = &state->capture;
    config.vfs = state->vfs;
    config.features = features;
    config.feature_count = 1;
    config.console = &state->console;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &state->script), ==, TB_SCRIPT_OK);
}

static void cli_stop(cli_state *state)
{
    tb_script_destroy(state->script);
    tb_vfs_destroy(state->vfs);
}

TB_TEST(script_cli, a_declaration_reads_its_arguments)
{
    cli_state state = {0};
    cli_start(&state);
    tb_script *script = state.script;
    const char *source =
        "program = Badger::Cli.program(\"tool\", version: \"0.1.0\", description: \"Greets.\")\n"
        "program.argument(:name, doc: \"Who to greet.\")\n"
        "program.option(:loud, :flag, short: \"l\", doc: \"Shout.\")\n"
        "program.option(:times, :integer, default: 2, doc: \"How many.\")\n"
        "values = program.parse([\"--loud\", \"Ada\"])\n"
        "raise \"name\" unless values[:name] == \"Ada\"\n"
        "raise \"loud\" unless values[:loud] == true\n"
        "raise \"times\" unless values[:times] == 2\n";
    const tb_script_result result = tb_script_eval(script, "cli.rb", source, tb_str_length(source));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
    cli_stop(&state);
}

TB_TEST(script_cli, help_and_a_wrong_line_end_the_program)
{
    cli_state state = {0};
    cli_start(&state);
    tb_script *script = state.script;
    const char *help =
        "program = Badger::Cli.program(\"tool\", version: \"0.1.0\", description: \"Greets.\")\n"
        "program.argument(:name, doc: \"Who to greet.\")\n"
        "program.parse([\"--help\"])\n";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "cli.rb", help, tb_str_length(help)), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "SystemExit");
    TB_TEST_EXPECT(tb_str_find(state.capture.out, 0, TB_STR_END, "usage: tool") !=
                   TB_STR_NOT_FOUND);
    cli_stop(&state);

    cli_start(&state);
    script = state.script;
    const char *bad = "program = Badger::Cli.program(\"tool\", version: \"0.1.0\")\n"
                      "program.option(:loud, :flag, doc: \"Shout.\")\n"
                      "program.parse([\"--louder\"])\n";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "cli.rb", bad, tb_str_length(bad)), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT(tb_str_find(state.capture.err, 0, TB_STR_END, "unknown option") !=
                   TB_STR_NOT_FOUND);
    cli_stop(&state);
}

/* badger new turns "My Tool" into the binary My-Tool. That name is what the
 * scaffold passes to Badger::Cli.program, so a fresh project can run. */
TB_TEST(script_cli, a_program_name_keeps_the_capitals_of_a_binary)
{
    cli_state state = {0};
    cli_start(&state);
    tb_script *script = state.script;
    const char *source = "program = Badger::Cli.program(\"My-Tool\", version: \"0.1.0\",\n"
                         "  description: \"A command-line tool made with badger.\")\n"
                         "program.argument(:name, doc: \"Who to greet.\")\n"
                         "values = program.parse([\"test\"])\n"
                         "raise \"name\" unless values[:name] == \"test\"\n";
    const tb_script_result result = tb_script_eval(script, "cli.rb", source, tb_str_length(source));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
    cli_stop(&state);

    cli_start(&state);
    script = state.script;
    const char *spaced = "Badger::Cli.program(\"My Tool\")\n";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "cli.rb", spaced, tb_str_length(spaced)), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "Badger::Cli::Error");
    TB_TEST_EXPECT(tb_str_find(tb_script_last_error(script)->message, 0, TB_STR_END,
                               "A-Z, a-z, 0-9, _ and -") != TB_STR_NOT_FOUND);
    cli_stop(&state);
}

/* A binary may be TB_NAME_BINARY_LIMIT bytes. One more is not a program name. */
TB_TEST(script_cli, a_program_name_may_be_as_long_as_a_binary)
{
    char name[TB_NAME_BINARY_LIMIT + 2] = {0};
    char source[128] = {0};
    cli_state state = {0};
    name[0] = 'M';
    for (size_t index = 1; index < TB_NAME_BINARY_LIMIT; index++)
    {
        name[index] = 'a';
    }
    (void)tb_fmt_buffer(source, sizeof(source), "Badger::Cli.program(\"%s\")\n", name);
    cli_start(&state);
    TB_TEST_EXPECT_UINT(tb_script_eval(state.script, "cli.rb", source, tb_str_length(source)), ==,
                        TB_SCRIPT_OK);
    cli_stop(&state);

    name[TB_NAME_BINARY_LIMIT] = 'a';
    (void)tb_fmt_buffer(source, sizeof(source), "Badger::Cli.program(\"%s\")\n", name);
    cli_start(&state);
    TB_TEST_EXPECT_UINT(tb_script_eval(state.script, "cli.rb", source, tb_str_length(source)), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(state.script)->class_name, ==, "Badger::Cli::Error");
    cli_stop(&state);
}

TB_TEST(script_cli, a_bad_declaration_raises)
{
    cli_state state = {0};
    cli_start(&state);
    tb_script *script = state.script;
    const char *source = "program = Badger::Cli.program(\"tool\")\n"
                         "program.option(:loud, :nope)\n";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "cli.rb", source, tb_str_length(source)), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "Badger::Cli::Error");
    cli_stop(&state);
}
