/* `badger repl` in process, handed keys with no terminal: each entry and
 * what it gives printed, errors on the error stream, `exit`'s status the
 * command's, the directory's scripts required by their paths, colors as
 * badger's --color says, and a usage error for a bad option. */
#include "host/host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/environment.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/process.h"
#include "badger/str.h"

#include "badger/test.h"

#include <stdbool.h>
#include <string.h>

#define REPL_PATH_CAPACITY 4096
#define REPL_CAPTURE_CAPACITY 8192

typedef struct repl_capture
{
    char text[REPL_CAPTURE_CAPACITY];
    size_t length;
} repl_capture;

static void repl_capture_write(void *context, const char *bytes, size_t length)
{
    repl_capture *const into = (repl_capture *)context;
    const size_t room = REPL_CAPTURE_CAPACITY - 1 - into->length;
    const size_t taken = length < room ? length : room;
    memcpy(into->text + into->length, bytes, taken);
    into->length += taken;
    into->text[into->length] = '\0';
}

typedef struct repl_run
{
    int status;
    repl_capture output;
    repl_capture error;
    const char *input; /* What reading lines gives; NULL for none read. */
    size_t input_offset;
} repl_run;

/* A line of the run's input, as a pipe gives it. */
static bool repl_read_line(void *context, char *buffer, size_t capacity, size_t *length)
{
    repl_run *run = (repl_run *)context;
    const size_t total = tb_str_length(run->input);
    if (run->input_offset >= total)
    {
        return false;
    }
    size_t end = tb_str_find_char(run->input, run->input_offset, TB_STR_END, '\n');
    if (end == TB_STR_NOT_FOUND)
    {
        end = total;
    }
    *length = 0;
    while (run->input_offset < end && *length + 1 < capacity)
    {
        buffer[*length] = run->input[run->input_offset];
        (*length)++;
        run->input_offset++;
    }
    buffer[*length] = '\0';
    run->input_offset = end + 1;
    return true;
}

/* Runs `badger repl` with its arguments in a directory. */
static void repl_in(const char *directory, const char *const *arguments, size_t count,
                    tb_color_when color, repl_run *run)
{
    char previous[REPL_PATH_CAPACITY] = {0};
    const char *line[8] = {"badger", "repl"};
    tb_command_registry *const commands = tb_command_registry_create();
    const tb_command repl = {.name = "repl", .run = tb_host_command_repl, .version = 1};
    const tb_command_style style = {.color = color};
    const tb_command_program program = {.name = "badger", .style = &style};
    tb_command_io io = TB_COMMAND_IO_INIT;

    const char *input = run->input;
    memset(run, 0, sizeof(*run));
    run->input = input;
    if (input != NULL)
    {
        io.read_line = repl_read_line;
        io.input_context = run;
    }
    io.output = repl_capture_write;
    io.output_context = &run->output;
    io.error = repl_capture_write;
    io.error_context = &run->error;
    TB_TEST_REQUIRE_UINT(count + 2u, <=, 8u);
    for (size_t index = 0; index < count; index++)
    {
        line[index + 2u] = arguments[index];
    }
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(previous, sizeof(previous)), >, 0);
    TB_TEST_REQUIRE(tb_process_set_current_directory(directory));
    (void)tb_command_register(commands, &repl);
    run->status = tb_command_main(commands, &program, count + 2u, line, &io);
    TB_TEST_EXPECT(tb_process_set_current_directory(previous));
    tb_command_registry_destroy(commands);
}

/* A directory with lib/greeter.rb, for an entry to require. */
typedef struct repl_workspace
{
    char root[REPL_PATH_CAPACITY];
    char lib[REPL_PATH_CAPACITY + 8];
    char file[REPL_PATH_CAPACITY + 32];
} repl_workspace;

static void repl_workspace_make(repl_workspace *workspace)
{
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, workspace->root,
                                              sizeof(workspace->root)),
                         ==, TB_FS_OK);
    (void)tb_fmt_buffer(workspace->lib, sizeof(workspace->lib), "%s/lib", workspace->root);
    (void)tb_fmt_buffer(workspace->file, sizeof(workspace->file), "%s/lib/greeter.rb",
                        workspace->root);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directories(TB_LITERAL(tb_path_view){
                             workspace->lib, tb_str_length(workspace->lib)}),
                         ==, TB_FS_OK);
    const char source[] = "class Greeter\n  def greet(name)\n    return \"hello, #{name}\"\n"
                          "  end\nend\n";
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file(TB_LITERAL(tb_path_view){workspace->file, tb_str_length(workspace->file)},
                         source, sizeof(source) - 1),
        ==, TB_FS_OK);
}

static void repl_workspace_remove(const repl_workspace *workspace)
{
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){workspace->file, tb_str_length(workspace->file)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){workspace->lib, tb_str_length(workspace->lib)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){workspace->root, tb_str_length(workspace->root)});
}

/* Keys typed: each entry echoed after its prompt with its value, Tab
 * completing, a script of the directory required, and the command's status
 * that of `exit`. */
TB_TEST(host_command_repl, keys_are_typed_and_each_entry_printed)
{
    repl_workspace workspace = TB_ZERO;
    repl_workspace_make(&workspace);
    static const char keys[] = "require(\"lib/greeter\") Enter g=Greeter.new; Space nil Enter "
                               "g.gre Tab (\"badger\") Enter exit(4) Enter 1 Enter";
    const char *const arguments[] = {"--no-history", "--keys", keys};
    repl_run run = {0};
    repl_in(workspace.root, arguments, 3, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 4);
    TB_TEST_EXPECT_STRING(run.output.text, ==,
                          ">> require(\"lib/greeter\")\n=> true\n>> g=Greeter.new; nil\n"
                          "=> nil\n>> g.greet(\"badger\")\n=> \"hello, badger\"\n"
                          ">> exit(4)\n");
    TB_TEST_EXPECT_STRING(run.error.text, ==, "");
    repl_workspace_remove(&workspace);
}

/* An error goes to the error stream, and the REPL goes on to the next. */
TB_TEST(host_command_repl, errors_go_to_the_error_stream)
{
    repl_workspace workspace = TB_ZERO;
    repl_workspace_make(&workspace);
    const char *const arguments[] = {"--no-history", "-k", "nope Enter 2 Enter"};
    repl_run run = {0};
    repl_in(workspace.root, arguments, 3, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 0);
    TB_TEST_EXPECT_STRING(run.output.text, ==, ">> nope\n>> 2\n=> 2\n");
    TB_TEST_EXPECT(tb_str_starts_with(run.error.text, "(repl):1"));
    TB_TEST_EXPECT(tb_str_find(run.error.text, 0, TB_STR_END, "undefined method 'nope'") !=
                   TB_STR_NOT_FOUND);
    repl_workspace_remove(&workspace);
}

/* --color always colors what it prints; never, nothing. */
TB_TEST(host_command_repl, colors_follow_badgers_color_option)
{
    repl_workspace workspace = TB_ZERO;
    repl_workspace_make(&workspace);
    const char *const arguments[] = {"--no-history", "-k", ":sym Enter"};
    repl_run run = {0};
    repl_in(workspace.root, arguments, 3, TB_COLOR_ALWAYS, &run);
    TB_TEST_EXPECT(tb_str_find(run.output.text, 0, TB_STR_END, "\x1b[") != TB_STR_NOT_FOUND);
    repl_in(workspace.root, arguments, 3, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT(tb_str_find(run.output.text, 0, TB_STR_END, "\x1b[") == TB_STR_NOT_FOUND);
    repl_workspace_remove(&workspace);
}

/* An option it does not know is a usage error, and runs nothing. */
TB_TEST(host_command_repl, an_unknown_option_is_a_usage_error)
{
    repl_workspace workspace = TB_ZERO;
    repl_workspace_make(&workspace);
    const char *const arguments[] = {"--nope"};
    repl_run run = {0};
    repl_in(workspace.root, arguments, 1, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 2);
    TB_TEST_EXPECT_STRING(run.output.text, ==, "");
    TB_TEST_EXPECT(tb_str_find(run.error.text, 0, TB_STR_END, "--nope") != TB_STR_NOT_FOUND);
    repl_workspace_remove(&workspace);
}

/* With no person at the streams, entries are read a line at a time from
 * the command's input, joined until each is whole, and only what they print
 * and give is written; `gets` reads the line after its entry. */
TB_TEST(host_command_repl, a_pipe_is_read_an_entry_at_a_time)
{
    repl_workspace workspace = TB_ZERO;
    repl_workspace_make(&workspace);
    const char *const arguments[] = {"--no-history"};
    repl_run run = {0};
    run.input = "require(\"lib/greeter\")\ndef twice(n)\n  n * 2\nend\ntwice(21)\n"
                "name = gets\nbadger\nGreeter.new.greet(name.chomp)\nexit(6)\n";
    repl_in(workspace.root, arguments, 1, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 6);
    TB_TEST_EXPECT_STRING(run.output.text, ==,
                          "=> true\n=> :twice\n=> 42\n=> \"badger\\n\"\n=> \"hello, badger\"\n");
    TB_TEST_EXPECT_STRING(run.error.text, ==, "");
    repl_workspace_remove(&workspace);
}

/* Keys that are not UTF-8 are a usage error. */
TB_TEST(host_command_repl, keys_that_are_not_utf8_are_a_usage_error)
{
    repl_workspace workspace = TB_ZERO;
    repl_workspace_make(&workspace);
    const char *const arguments[] = {"--no-history", "--keys", "x\xff Enter"};
    repl_run run = {0};
    repl_in(workspace.root, arguments, 3, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 2);
    TB_TEST_EXPECT(tb_str_find(run.error.text, 0, TB_STR_END, "UTF-8") != TB_STR_NOT_FOUND);
    repl_workspace_remove(&workspace);
}

/* The history is kept in repl_history under BADGER_HOME, and the next run
 * begins with it: Up recalls the last entry of the run before. */
TB_TEST(host_command_repl, the_history_is_kept_under_badger_home)
{
    repl_workspace workspace = TB_ZERO;
    repl_workspace_make(&workspace);
    char previous[REPL_PATH_CAPACITY] = {0};
    size_t previous_length = 0;
    const bool had_home = tb_environment_get("BADGER_HOME", previous, sizeof(previous),
                                             &previous_length) == TB_ENVIRONMENT_OK;
    char home[REPL_PATH_CAPACITY + 16] = {0};
    char file[REPL_PATH_CAPACITY + 32] = {0};
    (void)tb_fmt_buffer(home, sizeof(home), "%s/home", workspace.root);
    (void)tb_fmt_buffer(file, sizeof(file), "%s/repl_history", home);
    TB_TEST_REQUIRE_UINT(tb_environment_set("BADGER_HOME", home), ==, TB_ENVIRONMENT_OK);

    const char *const first[] = {"--keys", "6*7 Enter"};
    repl_run run = {0};
    repl_in(workspace.root, first, 2, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT_STRING(run.output.text, ==, ">> 6*7\n=> 42\n");
    const char *const second[] = {"--keys", "Up Enter"};
    repl_in(workspace.root, second, 2, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT_STRING(run.output.text, ==, ">> 6*7\n=> 42\n");

    if (had_home)
    {
        (void)tb_environment_set("BADGER_HOME", previous);
    }
    else
    {
        (void)tb_environment_unset("BADGER_HOME");
    }
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){file, tb_str_length(file)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){home, tb_str_length(home)});
    repl_workspace_remove(&workspace);
}

/* --gui opens the plugin of the host that registered the command: a
 * command with no host behind it says so, and --gui refuses the options of
 * the terminal's REPL, which it would ignore. */
TB_TEST(host_command_repl, gui_needs_a_host_and_takes_no_terminal_options)
{
    repl_workspace workspace = TB_ZERO;
    repl_workspace_make(&workspace);

    const char *const alone[] = {"--gui"};
    repl_run run = {0};
    repl_in(workspace.root, alone, 1, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 1);
    TB_TEST_EXPECT(tb_str_find(run.error.text, 0, TB_STR_END, "this program opens no plugins") !=
                   TB_STR_NOT_FOUND);

    const char *const with_keys[] = {"--gui", "--keys", "x"};
    repl_in(workspace.root, with_keys, 3, TB_COLOR_NEVER, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 2);
    TB_TEST_EXPECT(tb_str_find(run.error.text, 0, TB_STR_END,
                               "--gui takes neither --keys nor --no-history") != TB_STR_NOT_FOUND);
    repl_workspace_remove(&workspace);
}
