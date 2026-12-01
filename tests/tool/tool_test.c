/* badger/tool.h: tool projects made in a temporary directory, each run as
 * `badger run` runs one, over a console the test records: what main writes,
 * the exit code, and the diagnostics of a project that cannot run. */
#include "tb_test.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/tool.h"

#include <stdbool.h>
#include <stddef.h>

/* Files at most a test's project holds, its directories counted. */
#define TOOL_MOST 8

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
                                  (tb_path_view){tree->root, tb_str_length(tree->root)},
                                  (tb_path_view){name, tb_str_length(name)}, &result);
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
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory((tb_path_view){path, tb_str_length(path)}), ==,
                         TB_FS_OK);
    tool_keep(tree, path);
}

static void tool_file(tool_tree *tree, const char *name, const char *text)
{
    char *path = tool_path(tree, name);
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file((tb_path_view){path, tb_str_length(path)}, text, tb_str_length(text)), ==,
        TB_FS_OK);
    tool_keep(tree, path);
}

static void tool_close(tool_tree *tree)
{
    for (size_t index = tree->count; index > 0; index--)
    {
        char *path = tree->made[index - 1];
        TB_TEST_EXPECT_UINT(tb_fs_remove((tb_path_view){path, tb_str_length(path)}), ==, TB_FS_OK);
        tb_str_free(NULL, path);
    }
    TB_TEST_EXPECT_UINT(tb_fs_remove((tb_path_view){tree->root, tb_str_length(tree->root)}), ==,
                        TB_FS_OK);
}

/* A manifest granting `features`, a JSON list's insides. */
static char *tool_manifest(const char *features)
{
    return tb_fmt_string(NULL,
                         "{\"format\":\"badger-project\",\"version\":1,"
                         "\"id\":\"io.github.someone.greet\",\"name\":\"Greet\","
                         "\"features\":[%s]}",
                         features);
}

/* A project: its manifest, and its src/main.rb unless `main` is NULL. */
static void tool_open(tool_tree *tree, const char *features, const char *main)
{
    *tree = (tool_tree){0};
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory((tb_path_view){0}, tree->root, sizeof(tree->root)),
                         ==, TB_FS_OK);
    char *manifest = tool_manifest(features);
    tool_file(tree, "project.json", manifest);
    tb_str_free(NULL, manifest);
    tool_directory(tree, "src");
    if (main != NULL)
    {
        tool_file(tree, "src/main.rb", main);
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
    tool_console *console = context;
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

/* Runs the project with arguments; its exit code. */
static int tool_run(const tool_tree *tree, tool_console *console, const char *const *arguments,
                    size_t count)
{
    console->output = tb_str_dup(NULL, "");
    console->error = tb_str_dup(NULL, "");
    tb_script_console functions = {tool_write, tool_read, tool_flush, console};
    tb_tool_options options = TB_TOOL_OPTIONS_INIT;
    options.directory = tree->root;
    options.arguments = arguments;
    options.argument_count = count;
    options.console = &functions;
    return tb_tool_run(&options);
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
    tool_tree tree = {0};
    tool_open(&tree, "\"console\"",
              "require(\"lib/greeting\")\n"
              "\n"
              "def main(args)\n"
              "  puts(Greeting.for(args))\n"
              "  warn(\"argv #{ARGV.size}\")\n"
              "end\n");
    tool_directory(&tree, "src/lib");
    tool_file(&tree, "src/lib/greeting.rb",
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

TB_TEST(tool, exit_sets_the_code_wherever_it_is_called)
{
    TOOL_REQUIRE_CONSOLE();
    tool_tree tree = {0};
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
    tool_tree tree = {0};
    tool_open(&tree, "", "def jam\n  raise(\"jammed\")\nend\n\ndef main(args)\n  jam\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_error(&console, "src/main.rb:2:in jam: jammed (RuntimeError)\n");
    tool_expect_error(&console, "\tfrom src/main.rb:6:in main\n");
    TB_TEST_EXPECT_STRING(console.output, ==, "");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_feature_the_manifest_does_not_declare_is_missing)
{
    /* As the shipped program would be: the host grants no more. */
    tool_tree tree = {0};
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
    tool_tree tree = {0};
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
    tool_tree tree = {0};
    tool_open(&tree, "", "def helper(args)\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    TB_TEST_EXPECT_STRING(console.error, ==,
                          "src/main.rb:1:1: error: a tool defines main(args): add \"def "
                          "main(args)\" to src/main.rb [tool-main]\n");
    tool_console_release(&console);
    tool_close(&tree);

    tool_open(&tree, "", NULL);
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    TB_TEST_EXPECT_STRING(console.error, ==,
                          "src/main.rb:1:1: error: a tool's entrypoint is src/main.rb, which is "
                          "missing: add it, defining main(args) [tool-main]\n");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_syntax_error_is_a_diagnostic)
{
    tool_tree tree = {0};
    tool_open(&tree, "", "def main(args)\n  puts(\nend\n");
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_error(&console, "src/main.rb:");
    tool_expect_error(&console, ": error: ");
    tool_expect_error(&console, " [syntax]\n");
    tool_console_release(&console);
    tool_close(&tree);
}

TB_TEST(tool, a_directory_without_a_project_is_a_diagnostic)
{
    tool_tree tree = {0};
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory((tb_path_view){0}, tree.root, sizeof(tree.root)), ==,
                         TB_FS_OK);
    tool_console console = {0};
    TB_TEST_EXPECT_INT(tool_run(&tree, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    tool_expect_error(&console, "no project file");
    tool_expect_error(&console, " [manifest]\n");
    tool_console_release(&console);
    tool_close(&tree);
}
