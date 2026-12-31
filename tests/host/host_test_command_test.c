/* `badger test` in process: the tests of a tool project in the current
 * directory run, its exit code 0 when they pass and 1 when one does not;
 * --run selecting them; and an unknown option a usage error. The report
 * goes to the process's streams, which tests/tools/badger_test_test.py
 * reads. */
#include "host/host_commands.h"

#include "badger/command.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/process.h"
#include "badger/str.h"

#include "badger/test.h"

#include <stdlib.h>

#define TEST_PATH_CAPACITY 4096

static const char test_command_manifest[] =
    "{\"format\":\"badger-project\",\"version\":2,\"type\":\"tool\",\"name\":\"Sums\","
    "\"id\":\"io.github.test.sums\"}";

/* One test that passes, and one that passes only when selected away. */
static const char test_command_tests[] = "class SumsTest < Badger::Test\n"
                                         "  def test_adds\n"
                                         "    assert_equal(4, 2 + 2)\n"
                                         "  end\n"
                                         "\n"
                                         "  def test_wrong\n"
                                         "    assert_equal(5, 2 + 2)\n"
                                         "  end\n"
                                         "end\n";

static void write_file(const char *root, const char *name, const char *text)
{
    char path[TEST_PATH_CAPACITY] = {0};
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", root, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, text,
                                          tb_str_length(text)),
                         ==, TB_FS_OK);
}

static void remove_file(const char *root, const char *name)
{
    char path[TEST_PATH_CAPACITY] = {0};
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", root, name);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)}), ==,
                        TB_FS_OK);
}

/* Runs `badger test` with its arguments in a project of SumsTest. */
static int test_sums(const char *const *arguments, size_t count)
{
    char workspace[TEST_PATH_CAPACITY] = {0};
    char previous[TEST_PATH_CAPACITY] = {0};
    const char *line[8] = {"badger", "test"};
    tb_command_registry *const commands = tb_command_registry_create();
    const tb_command test = {.name = "test", .run = tb_host_command_test, .version = 1};
    const tb_command_program program = {.name = "badger"};

    TB_TEST_REQUIRE_UINT(count + 2u, <=, 8u);
    for (size_t index = 0; index < count; index++)
    {
        line[index + 2u] = arguments[index];
    }
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, workspace, sizeof(workspace)), ==,
        TB_FS_OK);
    write_file(workspace, "project.json", test_command_manifest);
    write_file(workspace, "main.rb", "def main(args)\nend\n");
    write_file(workspace, "sums_test.rb", test_command_tests);
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(previous, sizeof(previous)), >, 0);
    TB_TEST_REQUIRE(tb_process_set_current_directory(workspace));
    (void)tb_command_register(commands, &test);
    const int status = tb_command_main(commands, &program, count + 2u, line, NULL);
    TB_TEST_EXPECT(tb_process_set_current_directory(previous));
    tb_command_registry_destroy(commands);
    remove_file(workspace, "sums_test.rb");
    remove_file(workspace, "main.rb");
    remove_file(workspace, "project.json");
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){workspace, tb_str_length(workspace)}),
                        ==, TB_FS_OK);
    return status;
}

TB_TEST(host_command_test, the_exit_code_says_whether_every_test_passed)
{
    static const char *const adds[] = {"--run", "test_adds"};
    static const char *const json[] = {"--json", "--run", "adds"};

    TB_TEST_EXPECT_INT(test_sums(NULL, 0), ==, 1);
    TB_TEST_EXPECT_INT(test_sums(adds, TB_TEST_COUNT_OF(adds)), ==, 0);
    TB_TEST_EXPECT_INT(test_sums(json, TB_TEST_COUNT_OF(json)), ==, 0);
}

TB_TEST(host_command_test, an_option_test_does_not_have_is_a_usage_error)
{
    static const char *const wrong[] = {"--frobnicate"};
    static const char *const word[] = {"sums_test.rb"};

    TB_TEST_EXPECT_INT(test_sums(wrong, TB_TEST_COUNT_OF(wrong)), ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_INT(test_sums(word, TB_TEST_COUNT_OF(word)), ==, TB_CLI_EXIT_USAGE);
}
