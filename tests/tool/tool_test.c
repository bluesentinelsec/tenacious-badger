/* badger/tool.h: tool projects made in a temporary directory, each run as
 * `badger run` runs one, and tested as `badger test` tests one, over a
 * console the test records: what main writes, the exit code, the
 * diagnostics of a project that cannot run, and the report of its tests. */
#include "badger/test.h"

#include "badger/arena.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/tool.h"

#include <stdbool.h>
#include <stddef.h>

/* Files at most a test's project holds, its directories counted. */
#define TOOL_MOST 16

/* A project's directory, made for a test and removed after it. */
typedef struct tool_tree
{
    char root[4096];
    char *made[TOOL_MOST];
    size_t count;
} tool_tree;

static char *tool_path(const tool_tree *tree, const char *name)
{
    tb_path_result result = TB_PATH_OK;
    char *path = tb_path_join_new(NULL, tb_fs_native_style(),
                                  TB_LITERAL(tb_path_view){tree->root, tb_str_length(tree->root)},
                                  TB_LITERAL(tb_path_view){name, tb_str_length(name)}, &result);
    TB_TEST_REQUIRE_POINTER(path, !=, NULL);
    return path;
}

static void tool_keep(tool_tree *tree, char *path)
{
    TB_TEST_REQUIRE_UINT(tree->count, <, TOOL_MOST);
    tree->made[tree->count] = path;
    tree->count += 1;
}

static void tool_directory(tool_tree *tree, const char *name)
{
    char *path = tool_path(tree, name);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(TB_LITERAL(tb_path_view){path, tb_str_length(path)}),
                         ==, TB_FS_OK);
    tool_keep(tree, path);
}

static void tool_file(tool_tree *tree, const char *name, const char *text)
{
    char *path = tool_path(tree, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, text,
                                          tb_str_length(text)),
                         ==, TB_FS_OK);
    tool_keep(tree, path);
}

static void tool_close(tool_tree *tree)
{
    for (size_t index = tree->count; index > 0; index--)
    {
        char *path = tree->made[index - 1];
        TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)}), ==,
                            TB_FS_OK);
        tb_str_free(NULL, path);
    }
    TB_TEST_EXPECT_UINT(
        tb_fs_remove(TB_LITERAL(tb_path_view){tree->root, tb_str_length(tree->root)}), ==,
        TB_FS_OK);
}

/* A tool's manifest granting `features`, a JSON list's insides. */
static char *tool_manifest(const char *features)
{
    return tb_fmt_string(NULL,
                         "{\"format\":\"badger-project\",\"version\":2,\"type\":\"tool\","
                         "\"id\":\"io.github.someone.greet\",\"name\":\"Greet\","
                         "\"features\":[%s]}",
                         features);
}

/* A project: its manifest, and its main.rb unless `main` is NULL. */
static void tool_open(tool_tree *tree, const char *features, const char *main)
{
    *tree = TB_LITERAL(tool_tree) TB_ZERO;
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, tree->root, sizeof(tree->root)), ==,
        TB_FS_OK);
    char *manifest = tool_manifest(features);
    tool_file(tree, "project.json", manifest);
    tb_str_free(NULL, manifest);
    if (main != NULL)
    {
        tool_file(tree, "main.rb", main);
    }
}

/* ---------------------------------------------------------------------------
 * A console the test reads.
 * ------------------------------------------------------------------------- */

typedef struct tool_console
{
    char *output;
    char *error;
} tool_console;

static bool tool_write(void *context, tb_script_stream stream, const char *bytes, size_t length)
{
    tool_console *console = (tool_console *)context;
    char **text = stream == TB_SCRIPT_ERROR ? &console->error : &console->output;
    char *longer = tb_fmt_string(NULL, "%s%.*s", *text, (int)length, bytes);
    tb_str_free(NULL, *text);
    *text = longer;
    return true;
}

static bool tool_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    (void)bytes;
    (void)capacity;
    *length = 0;
    return true;
}

static bool tool_flush(void *context)
{
    (void)context;
    return true;
}

/* Runs the project with arguments, colored as `color` says; its exit code. */
static int tool_run_colored(const tool_tree *tree, tool_console *console,
                            const char *const *arguments, size_t count, tb_color_when color)
{
    console->output = tb_str_dup(NULL, "");
    console->error = tb_str_dup(NULL, "");
    tb_script_console functions = {tool_write, tool_read, tool_flush, console};
    tb_tool_options options = TB_TOOL_OPTIONS_INIT;
    options.directory = tree->root;
    options.arguments = arguments;
    options.argument_count = count;
    options.console = &functions;
    options.color = color;
    return tb_tool_run(&options);
}

/* Runs the project with arguments; its exit code. */
static int tool_run(const tool_tree *tree, tool_console *console, const char *const *arguments,
                    size_t count)
{
    return tool_run_colored(tree, console, arguments, count, TB_COLOR_AUTO);
}

/* Runs the project's tests, selecting those `run` names, as JSON when
 * `json` is, colored as `color` says; the exit code. */
static int tool_test_colored(const tool_tree *tree, tool_console *console, const char *run,
                             bool json, tb_color_when color)
{
    console->output = tb_str_dup(NULL, "");
    console->error = tb_str_dup(NULL, "");
    tb_script_console functions = {tool_write, tool_read, tool_flush, console};
    tb_tool_test_options options = TB_TOOL_TEST_OPTIONS_INIT;
    options.directory = tree->root;
    options.run = run;
    options.json = json;
    options.console = &functions;
    options.color = color;
    return tb_tool_test(&options);
}

/* Runs the project's tests, selecting those `run` names, as JSON when
 * `json` is; the exit code. */
static int tool_test(const tool_tree *tree, tool_console *console, const char *run, bool json)
{
    return tool_test_colored(tree, console, run, json, TB_COLOR_AUTO);
}

static void tool_expect_output(const tool_console *console, const char *text)
{
    TB_TEST_CONTEXT("standard output: %s", console->output);
    TB_TEST_EXPECT(tb_str_find(console->output, 0, TB_STR_END, text) != TB_STR_NOT_FOUND);
}

static void tool_expect_no_output(const tool_console *console, const char *text)
{
    TB_TEST_CONTEXT("standard output: %s", console->output);
    TB_TEST_EXPECT(tb_str_find(console->output, 0, TB_STR_END, text) == TB_STR_NOT_FOUND);
}

static void tool_console_release(tool_console *console)
{
    tb_str_free(NULL, console->output);
    tb_str_free(NULL, console->error);
}

static void tool_expect_error(const tool_console *console, const char *text)
{
    TB_TEST_CONTEXT("standard error: %s", console->error);
    TB_TEST_EXPECT(tb_str_find(console->error, 0, TB_STR_END, text) != TB_STR_NOT_FOUND);
}

#define TOOL_REQUIRE_CONSOLE()                                                                     \
    if (!tb_script_feature_find("console")->compiled)                                              \
    {                                                                                              \
        TB_TEST_SKIP("this build does not carry the console feature");                             \
        return;                                                                                    \
    }

/* ---------------------------------------------------------------------------
 * Tests.
 * ------------------------------------------------------------------------- */

TB_TEST(tool, main_is_called_with_the_arguments_and_returns_zero)
{
    TOOL_REQUIRE_CONSOLE();
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "\"console\"",
              "require(\"lib/greeting\")\n"
              "\n"
              "def main(args)\n"
              "  puts(Greeting.for(args))\n"
              "  warn(\"argv #{ARGV.size}\")\n"
              "end\n");
    tool_directory(&tree, "lib");
    tool_file(&tree, "lib/greeting.rb",
              "module Greeting\n  def self.for(names)\n    \"hello #{names.join(' ')}\"\n  "
              "end\nend\n");
    static const char *const arguments[] = {"wren", "finch"};
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, arguments, 2), ==, TB_TOOL_EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(console.output, ==, "hello wren finch\n");
    TB_TEST_EXPECT_STRING(console.error, ==, "argv 2\n");
    tool_console_release(&console);
    tool_close(&tree);
}

/* badger run reads the project's data/ through the VFS, by the names a
 * program badger build made reads it by in its package. */
TB_TEST(tool, data_files_are_read_from_the_project_s_data_directory)
{
    TOOL_REQUIRE_CONSOLE();
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "\"console\"",
              "def main(args)\n"
              "  puts(Badger::Data.read(\"words/hello.txt\"))\n"
              "  puts(Badger::Data.exist?(\"words/none.txt\"))\n"
              "end\n");
    tool_directory(&tree, "data");
    tool_directory(&tree, "data/words");
    tool_file(&tree, "data/words/hello.txt", "Hello");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(console.output, ==, "Hello\nfalse\n");
    TB_TEST_EXPECT_STRING(console.error, ==, "");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, exit_sets_the_code_wherever_it_is_called)
{
    TOOL_REQUIRE_CONSOLE();
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "\"console\"", "def main(args)\n  exit(Integer(args[0]))\nend\n");
    tool_console console = {0};
    static const char *const seven[] = {"7"};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, seven, 1), ==, 7);
    TB_TEST_EXPECT_STRING(console.error, ==, "");
    tool_console_release(&console);
    tool_close(&tree);

    /* While main.rb loads, before main is called. */
    tool_open(&tree, "\"console\"", "exit(9)\n\ndef main(args)\nend\n");
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, 9);
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, an_exception_main_does_not_rescue_is_written_and_exits_one)
{
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def jam\n  raise(\"jammed\")\nend\n\ndef main(args)\n  jam\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_error(&console, "main.rb:2:in jam: jammed (RuntimeError)\n");
    tool_expect_error(&console, "\tfrom main.rb:6:in main\n");
    TB_TEST_EXPECT_STRING(console.output, ==, "");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_feature_the_manifest_does_not_declare_is_missing)
{
    /* As the shipped program would be: the host grants no more. */
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def main(args)\n  exit(3)\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_error(&console, "exit needs the feature console");
    tool_expect_error(&console, "(Badger::FeatureMissing)");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_feature_refused_is_a_diagnostic)
{
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "\"teleport\"", "def main(args)\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_error(&console, "project.json:1:1: error: features names \"teleport\", which is "
                                "no feature the engine knows [feature]\n");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_missing_main_names_the_fix)
{
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def helper(args)\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    TB_TEST_EXPECT_STRING(console.error, ==,
                          "main.rb:1:1: error: a tool defines main(args): add \"def "
                          "main(args)\" to main.rb [tool-main]\n");
    tool_console_release(&console);
    tool_close(&tree);

    tool_open(&tree, "", NULL);
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    TB_TEST_EXPECT_STRING(console.error, ==,
                          "main.rb:1:1: error: a tool's entrypoint is main.rb, which is "
                          "missing: add it, defining main(args) [tool-main]\n");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_syntax_error_is_a_diagnostic)
{
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def main(args)\n  puts(\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_error(&console, "main.rb:");
    tool_expect_error(&console, ": error: ");
    tool_expect_error(&console, " [syntax]\n");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_directory_without_a_project_is_a_diagnostic)
{
    tool_tree tree = TB_ZERO;
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, tree.root, sizeof(tree.root)), ==,
        TB_FS_OK);
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_error(&console, "no project file");
    tool_expect_error(&console, " [manifest]\n");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_project_of_another_type_is_not_run_as_a_tool)
{
    /* A version 1 game is an app, which starts in a scene, not in main. */
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def main(args)\nend\n");
    TB_TEST_REQUIRE_UINT(tree.count, ==, 2);
    static const char app[] = "{\"format\":\"badger-project\",\"version\":2,\"type\":\"app\","
                              "\"id\":\"io.github.someone.game\",\"name\":\"Game\","
                              "\"startup\":{\"scene\":\"/Game/title.scene.json\"}}";
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file(TB_LITERAL(tb_path_view){tree.made[0], tb_str_length(tree.made[0])}, app,
                         sizeof(app) - 1),
        ==, TB_FS_OK);
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    TB_TEST_EXPECT_STRING(console.error, ==,
                          "project.json:1:1: error: a project of type \"app\" is not a tool, "
                          "which runs main(args): set \"type\": \"tool\" [tool-type]\n");
    tool_console_release(&console);

    /* Its tests are not a tool's either. */
    TB_TEST_EXPECT_INT(tool_test(&tree, &console, NULL, false), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_error(&console, "[tool-type]");
    tool_console_release(&console);
    tool_close(&tree);
}

/* ---------------------------------------------------------------------------
 * Tests of a tool.
 * ------------------------------------------------------------------------- */

static const char tool_greeting[] = "module Greeting\n"
                                    "  def self.greet(name)\n"
                                    "    return \"Hello, #{name}!\"\n"
                                    "  end\n"
                                    "end\n";

TB_TEST(tool, every_test_file_is_found_and_its_tests_pass)
{
    /* Beside the code, at any depth; never in a hidden directory, one
     * beginning with "_", or out/. */
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def main(args)\nend\n");
    tool_directory(&tree, "lib");
    tool_file(&tree, "lib/greeting.rb", tool_greeting);
    tool_file(&tree, "lib/greeting_test.rb",
              "require(\"lib/greeting\")\n"
              "\n"
              "class GreetingTest < Badger::Test\n"
              "  def test_greets_a_name\n"
              "    assert_equal(\"Hello, Seattle!\", Greeting.greet(\"Seattle\"))\n"
              "  end\n"
              "end\n");
    tool_directory(&tree, "internal");
    tool_directory(&tree, "internal/deep");
    tool_file(&tree, "internal/deep/sum_test.rb",
              "class SumTest < Badger::Test\n"
              "  def test_adds\n"
              "    assert_equal(4, 2 + 2)\n"
              "  end\n"
              "end\n");
    static const char failing[] = "class NeverTest < Badger::Test\n"
                                  "  def test_never\n"
                                  "    assert_true(false)\n"
                                  "  end\n"
                                  "end\n";
    tool_directory(&tree, ".hidden");
    tool_file(&tree, ".hidden/never_test.rb", failing);
    tool_directory(&tree, "_scratch");
    tool_file(&tree, "_scratch/never_test.rb", failing);
    tool_directory(&tree, "out");
    tool_file(&tree, "out/never_test.rb", failing);
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_test(&tree, &console, NULL, false), ==, TB_TOOL_EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(console.output, ==,
                          "PASS  internal/deep/sum_test.rb SumTest#test_adds\n"
                          "PASS  lib/greeting_test.rb GreetingTest#test_greets_a_name\n"
                          "ok    2 passed\n");
    TB_TEST_EXPECT_STRING(console.error, ==, "");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_failure_says_where_and_an_error_says_what)
{
    TOOL_REQUIRE_CONSOLE();
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "\"console\"", "def main(args)\nend\n");
    tool_file(&tree, "checks_test.rb",
              "class ChecksTest < Badger::Test\n"
              "  def test_fails\n"
              "    puts(\"looking\")\n"
              "    assert_equal(1, 2)\n"
              "  end\n"
              "\n"
              "  def test_raises\n"
              "    raise(\"jammed\")\n"
              "  end\n"
              "\n"
              "  def test_passes\n"
              "    assert_true(true)\n"
              "  end\n"
              "end\n");
    tool_file(&tree, "broken_test.rb", "class BrokenTest < Badger::Test\n  def test_x(\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_test(&tree, &console, NULL, false), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_output(&console, "ERROR broken_test.rb\n    broken_test.rb:");
    tool_expect_output(&console, " [syntax]\n");
    tool_expect_output(&console, "FAIL  checks_test.rb ChecksTest#test_fails\n"
                                 "    checks_test.rb:4: expected 1, got 2\n"
                                 "    wrote:\n"
                                 "    looking\n");
    tool_expect_output(&console, "PASS  checks_test.rb ChecksTest#test_passes\n");
    tool_expect_output(&console, "ERROR checks_test.rb ChecksTest#test_raises\n"
                                 "    checks_test.rb:8:in test_raises: jammed (RuntimeError)\n");
    tool_expect_output(&console, "FAIL  1 passed, 1 failed, 2 errored\n");
    tool_console_release(&console);

    /* --run selects the tests whose names hold its text. */
    TB_TEST_EXPECT_INT(tool_test(&tree, &console, "test_passes", false), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_output(&console, "PASS  checks_test.rb ChecksTest#test_passes\n");
    tool_expect_no_output(&console, "ChecksTest#test_fails");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, the_tests_of_one_file_are_selected_and_reported_as_json)
{
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def main(args)\nend\n");
    tool_file(&tree, "checks_test.rb",
              "class ChecksTest < Badger::Test\n"
              "  def test_fails\n"
              "    assert_includes([1], 2)\n"
              "  end\n"
              "\n"
              "  def test_passes\n"
              "    assert_false(false)\n"
              "  end\n"
              "end\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_test(&tree, &console, "passes", true), ==, TB_TOOL_EXIT_SUCCESS);
    tb_arena *arena = tb_arena_create(4096);
    const tb_json_value *top = NULL;
    TB_TEST_CONTEXT("standard output: %s", console.output);
    TB_TEST_REQUIRE_UINT(
        tb_json_parse(console.output, tb_str_length(console.output), NULL, arena, &top, NULL), ==,
        TB_JSON_OK);
    const tb_json_value *tests = tb_json_find(top, "tests", 5);
    TB_TEST_REQUIRE_UINT(tb_json_count(tests), ==, 1);
    const tb_json_value *test = tb_json_at(tests, 0);
    size_t length = 0;
    TB_TEST_EXPECT_STRING(tb_json_as_text(tb_json_find(test, "name", 4), &length), ==,
                          "ChecksTest#test_passes");
    TB_TEST_EXPECT_STRING(tb_json_as_text(tb_json_find(test, "status", 6), &length), ==, "pass");
    TB_TEST_EXPECT_STRING(tb_json_as_text(tb_json_find(test, "file", 4), &length), ==,
                          "checks_test.rb");
    uint64_t passed = 0;
    TB_TEST_EXPECT(tb_json_as_uint64(tb_json_find(top, "passed", 6), &passed));
    TB_TEST_EXPECT_UINT(passed, ==, 1);
    tb_arena_destroy(arena);
    tool_console_release(&console);

    TB_TEST_EXPECT_INT(tool_test(&tree, &console, NULL, true), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_output(&console, "\"location\": \"checks_test.rb:3\"");
    tool_expect_output(&console, "\"message\": \"expected [1] to include 2\"");
    tool_expect_output(&console, "\"failed\": 1");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, tests_have_only_the_features_the_manifest_declares)
{
    /* As the shipped program would: a test that needs console, undeclared,
     * errs with the feature named. */
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def main(args)\nend\n");
    tool_file(&tree, "speaks_test.rb",
              "class SpeaksTest < Badger::Test\n"
              "  def test_speaks\n"
              "    STDOUT.puts(\"hi\")\n"
              "  end\n"
              "end\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_test(&tree, &console, NULL, false), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_output(&console, "ERROR speaks_test.rb SpeaksTest#test_speaks\n");
    tool_expect_output(&console, "(Badger::FeatureMissing)");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_project_without_tests_passes)
{
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def main(args)\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_test(&tree, &console, NULL, false), ==, TB_TOOL_EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(console.output, ==, "ok    no tests to run\n");
    tool_console_release(&console);
    tool_close(&tree);
}

/* ---------------------------------------------------------------------------
 * Color: a caller's console is colored only under always; what the program
 * writes, and JSON, never.
 * ------------------------------------------------------------------------- */

/* A diagnostic is colored in its parts: the place bold, error: red, the
 * rule dim. */
TB_TEST(tool, always_colors_a_diagnostic)
{
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def helper(args)\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run_colored(&tree, &console, NULL, 0, TB_COLOR_ALWAYS), ==,
                       TB_TOOL_EXIT_FAILURE);
    TB_TEST_EXPECT_STRING(console.error, ==,
                          "\x1b[1mmain.rb:1:1:\x1b[0m \x1b[1;31merror:\x1b[0m a tool defines "
                          "main(args): add \"def main(args)\" to main.rb "
                          "\x1b[2m[tool-main]\x1b[0m\n");
    tool_console_release(&console);
    tool_close(&tree);
}

/* What main writes is the program's: a line shaped like a diagnostic is
 * not colored. */
TB_TEST(tool, always_leaves_what_the_program_writes_alone)
{
    TOOL_REQUIRE_CONSOLE();
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "\"console\"",
              "def main(args)\n  $stderr.puts(\"x.rb:1:1: error: mine [own]\")\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run_colored(&tree, &console, NULL, 0, TB_COLOR_ALWAYS), ==,
                       TB_TOOL_EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(console.error, ==, "x.rb:1:1: error: mine [own]\n");
    tool_console_release(&console);
    tool_close(&tree);
}

/* PASS green, FAIL red and ERROR yellow, the names in their columns; the
 * summary's FAIL red; and none of it under auto, nor in JSON. */
TB_TEST(tool, always_colors_the_report_of_the_tests)
{
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def main(args)\nend\n");
    tool_file(&tree, "checks_test.rb",
              "class ChecksTest < Badger::Test\n"
              "  def test_fails\n"
              "    assert_equal(1, 2)\n"
              "  end\n"
              "\n"
              "  def test_raises\n"
              "    raise(\"jammed\")\n"
              "  end\n"
              "\n"
              "  def test_passes\n"
              "    assert_true(true)\n"
              "  end\n"
              "end\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_test_colored(&tree, &console, NULL, false, TB_COLOR_ALWAYS), ==,
                       TB_TOOL_EXIT_FAILURE);
    tool_expect_output(&console, "\x1b[1;31mFAIL\x1b[0m  checks_test.rb ChecksTest#test_fails\n");
    tool_expect_output(&console, "\x1b[32mPASS\x1b[0m  checks_test.rb ChecksTest#test_passes\n");
    tool_expect_output(&console, "\x1b[1;33mERROR\x1b[0m checks_test.rb ChecksTest#test_raises\n");
    tool_expect_output(&console, "\x1b[1;31mFAIL\x1b[0m  1 passed, 1 failed, 1 errored\n");
    tool_console_release(&console);

    const tb_color_when plain[] = {TB_COLOR_AUTO, TB_COLOR_NEVER};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(plain); index++)
    {
        TB_TEST_CONTEXT("%s", tb_color_when_name(plain[index]));
        (void)tool_test_colored(&tree, &console, NULL, false, plain[index]);
        tool_expect_output(&console, "PASS  checks_test.rb ChecksTest#test_passes\n");
        tool_expect_no_output(&console, "\x1b");
        tool_console_release(&console);
    }
    (void)tool_test_colored(&tree, &console, NULL, true, TB_COLOR_ALWAYS);
    tool_expect_output(&console, "\"passed\": 1");
    tool_expect_no_output(&console, "\x1b");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, always_colors_the_ok_of_a_project_that_passes)
{
    tool_tree tree = TB_ZERO;
    tool_open(&tree, "", "def main(args)\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_test_colored(&tree, &console, NULL, false, TB_COLOR_ALWAYS), ==,
                       TB_TOOL_EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(console.output, ==, "\x1b[32mok\x1b[0m    no tests to run\n");
    tool_console_release(&console);
    tool_close(&tree);
}
