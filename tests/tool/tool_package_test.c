/* A tool shipped as a package (badger/tool.h's tb_tool_run_package), as
 * `badger build` makes one: its Ruby compiled to bytecode with
 * tb_script_compile() and its data/ beside it, in a package held in memory
 * or written to a file, plain or obfuscated. And what a state that reads
 * bytecode does with it (badger/script.h). */
#include "badger/test.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/package.h"
#include "badger/path.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/tool.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* A file of a test's package: a script, compiled when its name ends in
 * ".rb", or data, stored as it is. */
typedef struct shipped_file
{
    const char *name;
    const char *text;
} shipped_file;

/* A package, as `badger build` writes one. */
typedef struct shipped_package
{
    uint8_t *bytes;
    size_t size;
} shipped_package;

static const uint8_t shipped_key[TB_PACKAGE_KEY_SIZE] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11,
                                                         12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
                                                         23, 24, 25, 26, 27, 28, 29, 30, 31, 32};

static const char *const shipped_console_feature[] = {"console"};

/* The bytecode of a script, under the name of its bytecode. */
static void shipped_add_script(tb_package_writer *writer, const shipped_file *file)
{
    uint8_t *bytecode = NULL;
    size_t size = 0;
    tb_script_syntax syntax = {0};
    tb_script_result compiled = tb_script_compile(file->name, file->text, tb_str_length(file->text),
                                                  &bytecode, &size, &syntax);
    TB_TEST_CONTEXT("%s:%d: %s", file->name, (int)syntax.line, syntax.message);
    TB_TEST_REQUIRE_UINT(compiled, ==, TB_SCRIPT_OK);
    size_t stem = tb_str_length(file->name) - 3;
    char *base = tb_str_sub(NULL, file->name, 0, stem);
    char *name = tb_str_cat(NULL, base, TB_SCRIPT_BYTECODE_SUFFIX);
    TB_TEST_REQUIRE_UINT(tb_package_add(writer, name, tb_str_length(name), bytecode, size, 6), ==,
                         TB_PACKAGE_OK);
    tb_str_free(NULL, name);
    tb_str_free(NULL, base);
    tb_free(bytecode);
}

static shipped_package shipped_make(const shipped_file *files, size_t count, const uint8_t *key)
{
    tb_stream sink = {0};
    tb_stream_open_buffer(NULL, &sink);
    tb_package_writer *writer = NULL;
    TB_TEST_REQUIRE_UINT(tb_package_writer_create(&sink, key, NULL, &writer), ==, TB_PACKAGE_OK);
    for (size_t index = 0; index < count; index++)
    {
        const shipped_file *file = &files[index];
        if (tb_str_ends_with(file->name, ".rb"))
        {
            shipped_add_script(writer, file);
            continue;
        }
        TB_TEST_REQUIRE_UINT(tb_package_add(writer, file->name, tb_str_length(file->name),
                                            file->text, tb_str_length(file->text), 6),
                             ==, TB_PACKAGE_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_package_writer_finish(writer), ==, TB_PACKAGE_OK);
    tb_package_writer_destroy(writer);
    size_t size = 0;
    const unsigned char *bytes = tb_stream_buffer_bytes(&sink, &size);
    shipped_package package = {(uint8_t *)tb_malloc(size), size};
    memcpy(package.bytes, bytes, size);
    (void)tb_stream_close(&sink);
    return package;
}

/* ---------------------------------------------------------------------------
 * A console the test reads.
 * ------------------------------------------------------------------------- */

typedef struct shipped_console
{
    char *output;
    char *error;
} shipped_console;

static bool shipped_write(void *context, tb_script_stream stream, const char *bytes, size_t length)
{
    shipped_console *console = (shipped_console *)context;
    char **text = stream == TB_SCRIPT_ERROR ? &console->error : &console->output;
    char *longer = tb_fmt_string(NULL, "%s%.*s", *text, (int)length, bytes);
    tb_str_free(NULL, *text);
    *text = longer;
    return true;
}

static bool shipped_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    (void)bytes;
    (void)capacity;
    *length = 0;
    return true;
}

static bool shipped_flush(void *context)
{
    (void)context;
    return true;
}

/* Runs the tool from the options, its console the test's; the exit code. */
static int shipped_run(tb_tool_package_options *options, shipped_console *console,
                       const char *const *arguments, size_t count)
{
    console->output = tb_str_dup(NULL, "");
    console->error = tb_str_dup(NULL, "");
    tb_script_console functions = {shipped_write, shipped_read, shipped_flush, console};
    options->name = "Greet";
    options->arguments = arguments;
    options->argument_count = count;
    options->console = &functions;
    options->color = TB_COLOR_NEVER;
    return tb_tool_run_package(options);
}

/* Runs a package held in memory, granted the console feature. */
static int shipped_run_memory(const shipped_package *package, const uint8_t *key,
                              shipped_console *console, const char *const *arguments, size_t count)
{
    tb_tool_package_options options = TB_TOOL_PACKAGE_OPTIONS_INIT;
    options.bytes = package->bytes;
    options.length = package->size;
    options.key = key;
    options.features = shipped_console_feature;
    options.feature_count = 1;
    return shipped_run(&options, console, arguments, count);
}

static void shipped_expect(const char *stream, const char *text, const char *found)
{
    TB_TEST_CONTEXT("%s: %s", stream, found);
    TB_TEST_EXPECT(tb_str_find(found, 0, TB_STR_END, text) != TB_STR_NOT_FOUND);
}

static void shipped_release(shipped_console *console, shipped_package *package)
{
    tb_str_free(NULL, console->output);
    tb_str_free(NULL, console->error);
    tb_free(package->bytes);
}

#define SHIPPED_REQUIRE_CONSOLE()                                                                  \
    if (!tb_script_feature_find("console")->compiled)                                              \
    {                                                                                              \
        TB_TEST_SKIP("this build does not carry the console feature");                             \
        return;                                                                                    \
    }

/* A tool of two files that greets its first argument with a line of data. */
static const shipped_file shipped_greeter[] = {
    {"main.rb", "require(\"lib/greeting\")\n"
                "def main(args)\n"
                "  puts(Greet::Greeting.greet(args[0]))\n"
                "end\n"},
    {"lib/greeting.rb", "module Greet\n"
                        "  module Greeting\n"
                        "    def self.greet(name)\n"
                        "      word = Badger::Data.read(\"words/hello.txt\")\n"
                        "      return \"#{word}, #{name}!\"\n"
                        "    end\n"
                        "  end\n"
                        "end\n"},
    {"data/words/hello.txt", "Hello"},
};

#define SHIPPED_GREETER_COUNT (sizeof(shipped_greeter) / sizeof(shipped_greeter[0]))

/* ---------------------------------------------------------------------------
 * Compiling.
 * ------------------------------------------------------------------------- */

/* Bytecode is made from source without running it, and a syntax error says
 * where and why. */
TB_TEST(tool_package, compiling_makes_bytecode_and_reports_syntax_errors)
{
    static const char good[] = "def answer\n  return 42\nend\n";
    uint8_t *bytecode = NULL;
    size_t size = 0;
    TB_TEST_REQUIRE_UINT(
        tb_script_compile("answer.rb", good, sizeof(good) - 1, &bytecode, &size, NULL), ==,
        TB_SCRIPT_OK);
    TB_TEST_EXPECT_POINTER(bytecode, !=, NULL);
    /* mruby's bytecode begins with its own signature. */
    TB_TEST_EXPECT_UINT(size, >, 4);
    TB_TEST_EXPECT(memcmp(bytecode, "RITE", 4) == 0);
    tb_free(bytecode);

    static const char bad[] = "def answer\n  return (42\nend\n";
    tb_script_syntax syntax = {0};
    TB_TEST_EXPECT_UINT(
        tb_script_compile("bad.rb", bad, sizeof(bad) - 1, &bytecode, &size, &syntax), ==,
        TB_SCRIPT_SYNTAX_ERROR);
    TB_TEST_EXPECT_POINTER(bytecode, ==, NULL);
    TB_TEST_EXPECT_UINT(size, ==, 0);
    TB_TEST_EXPECT_INT(syntax.line, >, 0);
    TB_TEST_EXPECT(syntax.message[0] != '\0');

    TB_TEST_EXPECT_UINT(tb_script_compile("empty.rb", NULL, 0, &bytecode, &size, NULL), ==,
                        TB_SCRIPT_OK);
    tb_free(bytecode);
    TB_TEST_EXPECT_UINT(
        tb_script_compile("huge.rb", good, TB_SCRIPT_MOST_SOURCE + 1, &bytecode, &size, NULL), ==,
        TB_SCRIPT_LIMIT);
}

/* A state reads bytecode only when it is asked to: the VM runs bytecode
 * without verifying it, so a VFS of source, such as a mod's, never has its
 * .mrb files run. */
TB_TEST(tool_package, bytecode_is_read_only_by_a_state_that_asks)
{
    static const shipped_file files[] = {{"main.rb", "$ran = 7\n"}};
    shipped_package package = shipped_make(files, 1, NULL);
    tb_vfs *vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount_archive_memory(vfs, "", 0, package.bytes, package.size, NULL, 0), ==,
        TB_VFS_OK);

    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(script, "main"), ==, TB_SCRIPT_NOT_FOUND);
    tb_script_destroy(script);

    config.bytecode = true;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(script, "main"), ==, TB_SCRIPT_OK);
    static const char check[] = "if $ran != 7\n  raise(\"not run\")\nend\n";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(check)", check, sizeof(check) - 1), ==,
                        TB_SCRIPT_OK);
    /* Required by its source's name, it runs once. */
    TB_TEST_EXPECT_UINT(tb_script_require(script, "main.rb"), ==, TB_SCRIPT_OK);
    tb_script_destroy(script);
    tb_vfs_destroy(vfs);
    tb_free(package.bytes);
}

/* Every kind of constant and scope the compiler writes comes back from
 * bytecode as it went in: floats, integers small and large, strings,
 * symbols, nested blocks and methods with their local variables. */
TB_TEST(tool_package, bytecode_keeps_every_kind_of_value)
{
    static const shipped_file files[] = {
        {"main.rb", "$float = 2.5 * 4.0\n"
                    "$negative = -0.125\n"
                    "$large = 9007199254740993\n"
                    "$string = \"bytes \" + \"and \\u00e9\"\n"
                    "$symbol = :answer\n"
                    "def twice(value)\n"
                    "  doubled = value * 2\n"
                    "  return doubled\n"
                    "end\n"
                    "total = 0\n"
                    "[1, 2, 3].each do |number|\n"
                    "  inner = twice(number)\n"
                    "  total = total + inner\n"
                    "end\n"
                    "$total = total\n"
                    "$hash = {\"key\" => [1.5, nil, true]}\n"},
    };
    shipped_package package = shipped_make(files, 1, NULL);
    tb_vfs *vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount_archive_memory(vfs, "", 0, package.bytes, package.size, NULL, 0), ==,
        TB_VFS_OK);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    config.bytecode = true;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(script, "main"), ==, TB_SCRIPT_OK);
    static const char check[] =
        "if $float != 10.0 || $negative != -0.125 || $large != 9007199254740993\n"
        "  raise(\"numbers\")\n"
        "end\n"
        "if $string != \"bytes and \\u00e9\" || $symbol != :answer || $total != 12\n"
        "  raise(\"values\")\n"
        "end\n"
        "if $hash[\"key\"] != [1.5, nil, true]\n"
        "  raise(\"hash\")\n"
        "end\n";
    tb_script_result checked = tb_script_eval(script, "(check)", check, sizeof(check) - 1);
    if (checked != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(checked, ==, TB_SCRIPT_OK);
    tb_script_destroy(script);
    tb_vfs_destroy(vfs);
    tb_free(package.bytes);
}

/* ---------------------------------------------------------------------------
 * Running.
 * ------------------------------------------------------------------------- */

/* Its main is called with the arguments, its requires and its data found in
 * the package by the names they have in the project. */
TB_TEST(tool_package, main_runs_from_bytecode_with_its_data)
{
    SHIPPED_REQUIRE_CONSOLE();
    shipped_package package = shipped_make(shipped_greeter, SHIPPED_GREETER_COUNT, NULL);
    shipped_console console = {0};
    static const char *const arguments[] = {"Seattle"};
    TB_TEST_EXPECT_INT(shipped_run_memory(&package, NULL, &console, arguments, 1), ==,
                       TB_TOOL_EXIT_SUCCESS);
    shipped_expect("standard output", "Hello, Seattle!\n", console.output);
    TB_TEST_EXPECT_STRING(console.error, ==, "");
    shipped_release(&console, &package);
}

/* A backtrace names the source's files and lines, as badger run's does. */
TB_TEST(tool_package, a_backtrace_names_the_source_files)
{
    static const shipped_file files[] = {
        {"main.rb", "require(\"lib/jam\")\n"
                    "def main(args)\n"
                    "  Jam.jam\n"
                    "end\n"},
        {"lib/jam.rb", "module Jam\n"
                       "  def self.jam\n"
                       "    raise(\"jammed\")\n"
                       "  end\n"
                       "end\n"},
    };
    shipped_package package = shipped_make(files, 2, NULL);
    shipped_console console = {0};
    TB_TEST_EXPECT_INT(shipped_run_memory(&package, NULL, &console, NULL, 0), ==,
                       TB_TOOL_EXIT_FAILURE);
    shipped_expect("standard error", "lib/jam.rb:3", console.error);
    shipped_expect("standard error", "jammed (RuntimeError)", console.error);
    shipped_expect("standard error", "main.rb:3", console.error);
    shipped_release(&console, &package);
}

/* An obfuscated package runs with its key; without it, or with another,
 * the program says so and exits 1. */
TB_TEST(tool_package, an_obfuscated_package_needs_its_key)
{
    SHIPPED_REQUIRE_CONSOLE();
    shipped_package package = shipped_make(shipped_greeter, SHIPPED_GREETER_COUNT, shipped_key);
    shipped_console console = {0};
    static const char *const arguments[] = {"Tacoma"};
    TB_TEST_EXPECT_INT(shipped_run_memory(&package, shipped_key, &console, arguments, 1), ==,
                       TB_TOOL_EXIT_SUCCESS);
    shipped_expect("standard output", "Hello, Tacoma!\n", console.output);
    tb_str_free(NULL, console.output);
    tb_str_free(NULL, console.error);

    TB_TEST_EXPECT_INT(shipped_run_memory(&package, NULL, &console, arguments, 1), ==,
                       TB_TOOL_EXIT_FAILURE);
    shipped_expect("standard error", "Greet: error: its data, compiled into it, is obfuscated",
                   console.error);
    tb_str_free(NULL, console.output);
    tb_str_free(NULL, console.error);

    uint8_t other[TB_PACKAGE_KEY_SIZE] = {0};
    TB_TEST_EXPECT_INT(shipped_run_memory(&package, other, &console, arguments, 1), ==,
                       TB_TOOL_EXIT_FAILURE);
    shipped_expect("standard error", "was made with another key", console.error);
    TB_TEST_EXPECT_STRING(console.output, ==, "");
    shipped_release(&console, &package);
}

/* A package beside the program is read from its file; one that is missing
 * or damaged is a diagnostic. */
TB_TEST(tool_package, a_package_in_a_file_is_read_and_its_absence_reported)
{
    SHIPPED_REQUIRE_CONSOLE();
    shipped_package package = shipped_make(shipped_greeter, SHIPPED_GREETER_COUNT, NULL);
    char directory[4096] = {0};
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    tb_path_result joined = TB_PATH_OK;
    const char file_name[] = "Greet.bpk";
    char *path = tb_path_join_new(
        NULL, tb_fs_native_style(), TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
        TB_LITERAL(tb_path_view){file_name, sizeof(file_name) - 1}, &joined);
    TB_TEST_REQUIRE_POINTER(path, !=, NULL);
    const tb_path_view view = {path, tb_str_length(path)};

    tb_tool_package_options options = TB_TOOL_PACKAGE_OPTIONS_INIT;
    options.path = path;
    options.features = shipped_console_feature;
    options.feature_count = 1;
    shipped_console console = {0};
    static const char *const arguments[] = {"Olympia"};
    TB_TEST_EXPECT_INT(shipped_run(&options, &console, arguments, 1), ==, TB_TOOL_EXIT_FAILURE);
    shipped_expect("standard error", "is missing or cannot be read: ship it beside the program",
                   console.error);
    tb_str_free(NULL, console.output);
    tb_str_free(NULL, console.error);

    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view, package.bytes, package.size), ==, TB_FS_OK);
    TB_TEST_EXPECT_INT(shipped_run(&options, &console, arguments, 1), ==, TB_TOOL_EXIT_SUCCESS);
    shipped_expect("standard output", "Hello, Olympia!\n", console.output);
    tb_str_free(NULL, console.output);
    tb_str_free(NULL, console.error);

    static const char damaged[] = "not a package at all";
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view, damaged, sizeof(damaged) - 1), ==, TB_FS_OK);
    TB_TEST_EXPECT_INT(shipped_run(&options, &console, arguments, 1), ==, TB_TOOL_EXIT_FAILURE);
    shipped_expect("standard error", "is damaged or not a package", console.error);

    TB_TEST_EXPECT_UINT(tb_fs_remove(view), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)}),
                        ==, TB_FS_OK);
    tb_str_free(NULL, path);
    shipped_release(&console, &package);
}

/* Only the features given are granted, as the program was built with them;
 * one the engine does not know is a diagnostic. */
TB_TEST(tool_package, only_the_features_given_are_granted)
{
    SHIPPED_REQUIRE_CONSOLE();
    static const shipped_file files[] = {
        {"main.rb", "def main(args)\n  STDOUT.puts(\"x\")\nend\n"}};
    shipped_package package = shipped_make(files, 1, NULL);
    tb_tool_package_options options = TB_TOOL_PACKAGE_OPTIONS_INIT;
    options.bytes = package.bytes;
    options.length = package.size;
    shipped_console console = {0};
    TB_TEST_EXPECT_INT(shipped_run(&options, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    shipped_expect("standard error", "Badger::FeatureMissing", console.error);
    tb_str_free(NULL, console.output);
    tb_str_free(NULL, console.error);

    static const char *const unknown[] = {"teleport"};
    options.features = unknown;
    options.feature_count = 1;
    TB_TEST_EXPECT_INT(shipped_run(&options, &console, NULL, 0), ==, TB_TOOL_EXIT_FAILURE);
    shipped_expect("standard error", "it needs the feature \"teleport\"", console.error);
    shipped_release(&console, &package);
}

/* A package without main.rb's bytecode says what a tool needs. */
TB_TEST(tool_package, a_package_without_main_names_the_fix)
{
    static const shipped_file files[] = {{"lib/other.rb", "$x = 1\n"}};
    shipped_package package = shipped_make(files, 1, NULL);
    shipped_console console = {0};
    TB_TEST_EXPECT_INT(shipped_run_memory(&package, NULL, &console, NULL, 0), ==,
                       TB_TOOL_EXIT_FAILURE);
    shipped_expect("standard error", "main.rb:1:1: error:", console.error);
    shipped_release(&console, &package);
}

/* Badger::Data reads data/ by name, tells whether a file is there, and
 * raises Badger::Data::Error for a name that is missing, a directory, or
 * not a data file's. */
TB_TEST(tool_package, data_is_read_and_refused_by_name)
{
    SHIPPED_REQUIRE_CONSOLE();
    static const shipped_file files[] = {
        {"main.rb", "def main(args)\n"
                    "  if Badger::Data.exist?(\"words/hello.txt\") != true\n"
                    "    raise(\"hello.txt\")\n"
                    "  end\n"
                    "  if Badger::Data.exist?(\"words/none.txt\") != false\n"
                    "    raise(\"none.txt\")\n"
                    "  end\n"
                    "  if Badger::Data.exist?(\"words\") != false\n"
                    "    raise(\"a directory\")\n"
                    "  end\n"
                    "  names = [\"words/none.txt\", \"words\", \"../main.rb\", \"\"]\n"
                    "  names.each do |name|\n"
                    "    begin\n"
                    "      Badger::Data.read(name)\n"
                    "      raise(\"read #{name}\")\n"
                    "    rescue Badger::Data::Error => error\n"
                    "      puts(error.message)\n"
                    "    end\n"
                    "  end\n"
                    "  if Badger::Data::Error.superclass != Badger::Error\n"
                    "    raise(\"superclass\")\n"
                    "  end\n"
                    "  puts(Badger::Data.read(\"words/hello.txt\").length)\n"
                    "end\n"},
        {"data/words/hello.txt", "Hello"},
    };
    shipped_package package = shipped_make(files, 2, NULL);
    shipped_console console = {0};
    TB_TEST_EXPECT_INT(shipped_run_memory(&package, NULL, &console, NULL, 0), ==,
                       TB_TOOL_EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(console.error, ==, "");
    shipped_expect("standard output", "no data file words/none.txt", console.output);
    shipped_expect("standard output", "data/words is a directory", console.output);
    shipped_expect("standard output", "../main.rb is not the name of a data file", console.output);
    shipped_expect("standard output", "\n5\n", console.output);
    shipped_release(&console, &package);
}
