/* `badger run` in process: a tool project in the current directory run with
 * the arguments after `--args`, its exit code the command's; and anything
 * before `--args` that is not badger's own a usage error. The program writes to the
 * process's streams, which tests/tools/badger_run_test.py reads. */
#include "host/host_commands.h"

#include "badger/command.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/process.h"
#include "badger/str.h"

#include "tb_test.h"

#include <stdlib.h>

#define TEST_PATH_CAPACITY 4096

/* A tool that exits with its arguments' count, plus ten when the first is
 * "ten", so that the code says what it was given. */
static const char run_test_main[] = "def main(args)\n"
                                    "  code = args.length\n"
                                    "  if code > 0\n"
                                    "    if args[0] == \"ten\"\n"
                                    "      code = code + 10\n"
                                    "    end\n"
                                    "  end\n"
                                    "  exit(code)\n"
                                    "end\n";

static const char run_test_manifest[] =
    "{\"format\":\"badger-project\",\"version\":2,\"type\":\"tool\",\"name\":\"Counter\","
    "\"id\":\"io.github.test.counter\",\"features\":[\"console\"]}";

static void write_file(const char *root, const char *name, const char *text)
{
    char path[TEST_PATH_CAPACITY] = {0};
    char parent[TEST_PATH_CAPACITY] = {0};
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", root, name);
    (void)tb_fmt_buffer(parent, sizeof(parent), "%s/src", root);
    (void)tb_fs_make_directories((tb_path_view){parent, tb_str_length(parent)});
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file((tb_path_view){path, tb_str_length(path)}, text, tb_str_length(text)), ==,
        TB_FS_OK);
}

static void remove_tree(const char *path)
{
    tb_directory directory = {0};
    char name[TEST_PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_fs_info info = {0};
    const tb_path_view view = {path, tb_str_length(path)};

    if (tb_fs_query(view, &info) != TB_FS_OK)
    {
        return;
    }
    if (info.kind == TB_FS_DIRECTORY && tb_directory_open(view, &directory) == TB_FS_OK)
    {
        while (tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK)
        {
            char child[TEST_PATH_CAPACITY] = {0};
            (void)tb_fmt_buffer(child, sizeof(child), "%s/%s", path, name);
            remove_tree(child);
        }
        (void)tb_directory_close(&directory);
    }
    (void)tb_fs_remove(view);
}

/* Runs `badger run` with its arguments in a counter tool's directory. */
static int run_counter(const char *const *arguments, size_t count)
{
    char workspace[TEST_PATH_CAPACITY] = {0};
    char previous[TEST_PATH_CAPACITY] = {0};
    const char *line[16] = {"badger", "run"};
    tb_command_registry *const commands = tb_command_registry_create();
    const tb_command run = {.name = "run", .run = tb_host_command_run, .version = 1};
    const tb_command_program program = {.name = "badger"};

    TB_TEST_REQUIRE_UINT(count + 2u, <=, 16u);
    for (size_t index = 0; index < count; index++)
    {
        line[index + 2u] = arguments[index];
    }
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory((tb_path_view){NULL, 0}, workspace, sizeof(workspace)), ==, TB_FS_OK);
    write_file(workspace, "project.json", run_test_manifest);
    write_file(workspace, "src/main.rb", run_test_main);
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(previous, sizeof(previous)), >, 0);
    TB_TEST_REQUIRE(tb_process_set_current_directory(workspace));
    (void)tb_command_register(commands, &run);
    const int status = tb_command_main(commands, &program, count + 2u, line, NULL);
    TB_TEST_EXPECT(tb_process_set_current_directory(previous));
    tb_command_registry_destroy(commands);
    remove_tree(workspace);
    return status;
}

TB_TEST(host_command_run, the_words_after_args_are_the_program_s)
{
    /* Flags, -- and --args itself, after --args, are the program's. */
    static const char *const none[] = {"--args"};
    static const char *const three[] = {"--args", "a", "--b", "--"};
    static const char *const ten[] = {"--args", "ten", "--args"};

    TB_TEST_EXPECT_INT(run_counter(NULL, 0), ==, 0);
    TB_TEST_EXPECT_INT(run_counter(none, TB_TEST_COUNT_OF(none)), ==, 0);
    TB_TEST_EXPECT_INT(run_counter(three, TB_TEST_COUNT_OF(three)), ==, 3);
    TB_TEST_EXPECT_INT(run_counter(ten, TB_TEST_COUNT_OF(ten)), ==, 12);
}

TB_TEST(host_command_run, anything_before_args_that_is_not_badger_s_is_a_usage_error)
{
    /* A word, --, and an option run has not. */
    static const char *const word[] = {"a", "b"};
    static const char *const dashes[] = {"--", "a"};
    static const char *const late[] = {"a", "--args", "b"};
    static const char *const wrong[] = {"--frobnicate", "--args", "a"};

    TB_TEST_EXPECT_INT(run_counter(word, TB_TEST_COUNT_OF(word)), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_INT(run_counter(dashes, TB_TEST_COUNT_OF(dashes)), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_INT(run_counter(late, TB_TEST_COUNT_OF(late)), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_INT(run_counter(wrong, TB_TEST_COUNT_OF(wrong)), ==, TB_CLI_EXIT_USAGE);
}
