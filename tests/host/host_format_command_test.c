/* `badger format` in process: the Ruby of a project in the current
 * directory formatted in place, listed, checked and diffed; a diagnostic in
 * the one shape; a directory with no project; and an unknown option a usage
 * error. tests/tools/badger_format_test.py runs the program itself. */
#include "host/host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/str.h"

#include "badger/test.h"

#include <stdbool.h>
#include <string.h>

#define FORMAT_PATH_CAPACITY 4096
#define FORMAT_CAPTURE_CAPACITY 8192

static const char format_unformatted[] = "def area width, height\nreturn width * height\nend\n";
static const char format_formatted[] = "def area(width, height)\n  return width * height\nend\n";

typedef struct format_capture
{
    char text[FORMAT_CAPTURE_CAPACITY];
    size_t length;
} format_capture;

static void format_capture_write(void *context, const char *bytes, size_t length)
{
    format_capture *const into = (format_capture *)context;
    const size_t room = FORMAT_CAPTURE_CAPACITY - 1 - into->length;
    const size_t taken = length < room ? length : room;
    memcpy(into->text + into->length, bytes, taken);
    into->length += taken;
    into->text[into->length] = '\0';
}

/* A run of `badger format`: its status and what it wrote. */
typedef struct format_run
{
    int status;
    format_capture output;
    format_capture error;
} format_run;

static void format_path(char *path, const char *root, const char *name)
{
    (void)tb_fmt_buffer(path, FORMAT_PATH_CAPACITY, "%s/%s", root, name);
}

static void format_write(const char *root, const char *name, const char *text)
{
    char path[FORMAT_PATH_CAPACITY] = {0};
    format_path(path, root, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, text,
                                          tb_str_length(text)),
                         ==, TB_FS_OK);
}

static bool format_file_is(const char *root, const char *name, const char *text)
{
    char path[FORMAT_PATH_CAPACITY] = {0};
    format_path(path, root, name);
    tb_fs_buffer buffer = {0};
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, NULL,
                                         1 << 16, &buffer),
                         ==, TB_FS_OK);
    bool same = tb_str_equal((const char *)buffer.data, text);
    tb_fs_buffer_free(&buffer);
    return same;
}

static void format_remove(const char *root, const char *name)
{
    char path[FORMAT_PATH_CAPACITY] = {0};
    format_path(path, root, name);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
}

/* Runs `badger format` with its arguments in a directory, colored as
 * badger's --color says. */
static void format_in_colored(const char *directory, const char *const *arguments, size_t count,
                              format_run *run, tb_color_when color)
{
    char previous[FORMAT_PATH_CAPACITY] = {0};
    const char *line[8] = {"badger", "format"};
    tb_command_registry *const commands = tb_command_registry_create();
    const tb_command format = {.name = "format", .run = tb_host_command_format, .version = 1};
    const tb_command_style style = {.color = color};
    const tb_command_program program = {.name = "badger", .style = &style};
    tb_command_io io = TB_COMMAND_IO_INIT;

    memset(run, 0, sizeof(*run));
    io.output = format_capture_write;
    io.output_context = &run->output;
    io.error = format_capture_write;
    io.error_context = &run->error;
    TB_TEST_REQUIRE_UINT(count + 2u, <=, 8u);
    for (size_t index = 0; index < count; index++)
    {
        line[index + 2u] = arguments[index];
    }
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(previous, sizeof(previous)), >, 0);
    TB_TEST_REQUIRE(tb_process_set_current_directory(directory));
    (void)tb_command_register(commands, &format);
    run->status = tb_command_main(commands, &program, count + 2u, line, &io);
    TB_TEST_EXPECT(tb_process_set_current_directory(previous));
    tb_command_registry_destroy(commands);
}

/* Runs `badger format` with its arguments in a directory. */
static void format_in(const char *directory, const char *const *arguments, size_t count,
                      format_run *run)
{
    format_in_colored(directory, arguments, count, run, TB_COLOR_AUTO);
}

/* A project with one file that is not formatted. */
static void format_project(char *workspace)
{
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, workspace, FORMAT_PATH_CAPACITY),
        ==, TB_FS_OK);
    format_write(workspace, "project.json", "{}");
    format_write(workspace, "area.rb", format_unformatted);
}

static void format_project_remove(const char *workspace)
{
    format_remove(workspace, "area.rb");
    format_remove(workspace, "risky.rb");
    format_remove(workspace, "project.json");
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){workspace, tb_str_length(workspace)}),
                        ==, TB_FS_OK);
}

TB_TEST(host_command_format, a_check_lists_what_is_not_formatted_and_changes_nothing)
{
    char workspace[FORMAT_PATH_CAPACITY] = {0};
    static const char *const check[] = {"--check"};
    static const char *const diff[] = {"--diff"};
    format_run run = {0};
    format_project(workspace);

    format_in(workspace, check, TB_TEST_COUNT_OF(check), &run);
    TB_TEST_EXPECT_INT(run.status, ==, 1);
    TB_TEST_EXPECT_STRING(run.output.text, ==, "area.rb\n");
    TB_TEST_EXPECT(format_file_is(workspace, "area.rb", format_unformatted));

    format_in(workspace, diff, TB_TEST_COUNT_OF(diff), &run);
    TB_TEST_EXPECT_INT(run.status, ==, 1);
    TB_TEST_EXPECT(tb_str_starts_with(run.output.text, "--- a/area.rb\n+++ b/area.rb\n@@ "));
    TB_TEST_EXPECT(tb_str_find(run.output.text, 0, TB_STR_END, "+def area(width, height)\n") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(format_file_is(workspace, "area.rb", format_unformatted));
    format_project_remove(workspace);
}

TB_TEST(host_command_format, c_and_d_abbreviate_check_and_diff)
{
    char workspace[FORMAT_PATH_CAPACITY] = {0};
    static const char *const check[] = {"-c"};
    static const char *const diff[] = {"-d"};
    static const char *const both[] = {"-cd"};
    format_run run = {0};
    format_project(workspace);

    format_in(workspace, check, TB_TEST_COUNT_OF(check), &run);
    TB_TEST_EXPECT_INT(run.status, ==, 1);
    TB_TEST_EXPECT_STRING(run.output.text, ==, "area.rb\n");

    format_in(workspace, diff, TB_TEST_COUNT_OF(diff), &run);
    TB_TEST_EXPECT_INT(run.status, ==, 1);
    TB_TEST_EXPECT(tb_str_starts_with(run.output.text, "--- a/area.rb\n"));

    /* Grouped, as one-letter flags are: the name, then the diff. */
    format_in(workspace, both, TB_TEST_COUNT_OF(both), &run);
    TB_TEST_EXPECT_INT(run.status, ==, 1);
    TB_TEST_EXPECT(tb_str_starts_with(run.output.text, "area.rb\n--- a/area.rb\n"));
    TB_TEST_EXPECT(format_file_is(workspace, "area.rb", format_unformatted));
    format_project_remove(workspace);
}

TB_TEST(host_command_format, by_default_it_formats_in_place_and_lists_what_it_changed)
{
    char workspace[FORMAT_PATH_CAPACITY] = {0};
    static const char *const check[] = {"--check"};
    format_run run = {0};
    format_project(workspace);

    format_in(workspace, NULL, 0, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 0);
    TB_TEST_EXPECT_STRING(run.output.text, ==, "area.rb\n");
    TB_TEST_EXPECT_STRING(run.error.text, ==, "");
    TB_TEST_EXPECT(format_file_is(workspace, "area.rb", format_formatted));

    format_in(workspace, check, TB_TEST_COUNT_OF(check), &run);
    TB_TEST_EXPECT_INT(run.status, ==, 0);
    TB_TEST_EXPECT_STRING(run.output.text, ==, "");
    format_project_remove(workspace);
}

TB_TEST(host_command_format, what_it_cannot_fix_is_reported_and_fails)
{
    char workspace[FORMAT_PATH_CAPACITY] = {0};
    format_run run = {0};
    format_project(workspace);
    format_write(workspace, "risky.rb", "value = risky rescue nil\n");

    format_in(workspace, NULL, 0, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 1);
    TB_TEST_EXPECT(tb_str_find(run.error.text, 0, TB_STR_END,
                               "risky.rb:1:15: error: no rescue modifier: write begin, rescue "
                               "SpecificError => error and end [modifier]\n") != TB_STR_NOT_FOUND);
    /* The file it can format is formatted all the same. */
    TB_TEST_EXPECT(format_file_is(workspace, "area.rb", format_formatted));
    format_project_remove(workspace);
}

TB_TEST(host_command_format, a_directory_with_no_project_and_an_unknown_option_fail)
{
    char workspace[FORMAT_PATH_CAPACITY] = {0};
    static const char *const wrong[] = {"--frobnicate"};
    format_run run = {0};
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, workspace, sizeof(workspace)), ==,
        TB_FS_OK);

    format_in(workspace, NULL, 0, &run);
    TB_TEST_EXPECT_INT(run.status, ==, 1);
    TB_TEST_EXPECT(tb_str_find(run.error.text, 0, TB_STR_END, "no project here") !=
                   TB_STR_NOT_FOUND);

    format_in(workspace, wrong, TB_TEST_COUNT_OF(wrong), &run);
    TB_TEST_EXPECT_INT(run.status, ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){workspace, tb_str_length(workspace)}),
                        ==, TB_FS_OK);
}

/* With --color always, the diff's header bold, its hunk dim, and its lines
 * red and green; the names it lists plain; and what it cannot fix in a
 * diagnostic's colors. */
TB_TEST(host_command_format, color_always_colors_the_diff_and_the_diagnostics)
{
    char workspace[FORMAT_PATH_CAPACITY] = {0};
    static const char *const diff[] = {"--diff"};
    static const char *const check[] = {"--check"};
    format_run run = {0};
    format_project(workspace);

    format_in_colored(workspace, diff, TB_TEST_COUNT_OF(diff), &run, TB_COLOR_ALWAYS);
    TB_TEST_EXPECT_INT(run.status, ==, 1);
    TB_TEST_EXPECT(tb_str_starts_with(run.output.text, "\x1b[1m--- a/area.rb\x1b[0m\n"
                                                       "\x1b[1m+++ b/area.rb\x1b[0m\n"
                                                       "\x1b[2m@@ "));
    TB_TEST_EXPECT(tb_str_find(run.output.text, 0, TB_STR_END,
                               "\x1b[31m-def area width, height\x1b[0m\n") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(run.output.text, 0, TB_STR_END,
                               "\x1b[32m+def area(width, height)\x1b[0m\n") != TB_STR_NOT_FOUND);

    format_in_colored(workspace, check, TB_TEST_COUNT_OF(check), &run, TB_COLOR_ALWAYS);
    TB_TEST_EXPECT_STRING(run.output.text, ==, "area.rb\n");

    format_write(workspace, "risky.rb", "value = risky rescue nil\n");
    format_in_colored(workspace, check, TB_TEST_COUNT_OF(check), &run, TB_COLOR_ALWAYS);
    TB_TEST_EXPECT(tb_str_find(run.error.text, 0, TB_STR_END,
                               "\x1b[1mrisky.rb:1:15:\x1b[0m \x1b[1;31merror:\x1b[0m no rescue "
                               "modifier: write begin, rescue SpecificError => error and end "
                               "\x1b[2m[modifier]\x1b[0m\n") != TB_STR_NOT_FOUND);

    /* never, and auto into a buffer, which is no terminal: no escapes. */
    format_in_colored(workspace, diff, TB_TEST_COUNT_OF(diff), &run, TB_COLOR_NEVER);
    TB_TEST_EXPECT(tb_str_find_char(run.output.text, 0, TB_STR_END, '\x1b') == TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find_char(run.error.text, 0, TB_STR_END, '\x1b') == TB_STR_NOT_FOUND);
    format_in(workspace, diff, TB_TEST_COUNT_OF(diff), &run);
    TB_TEST_EXPECT(tb_str_find_char(run.output.text, 0, TB_STR_END, '\x1b') == TB_STR_NOT_FOUND);
    format_project_remove(workspace);
}
