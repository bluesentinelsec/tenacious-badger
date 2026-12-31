/* `badger doc` in process, over a tool project made in a temporary
 * directory: the project's summary, a symbol in go doc's forms, -u, -all,
 * -src and --json; and what it says of a symbol it cannot show, with the
 * exit code of each. */
#include "host/host_commands.h"

#include "badger/command.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/process.h"
#include "badger/str.h"

#include "badger/test.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define DOC_PATH_CAPACITY 4096
#define DOC_CAPTURE_CAPACITY 16384

typedef struct doc_capture
{
    char text[DOC_CAPTURE_CAPACITY];
    size_t length;
} doc_capture;

/* What one run of `badger doc` gave. */
typedef struct doc_run
{
    int status;
    doc_capture output;
    doc_capture error;
} doc_run;

static void doc_capture_write(void *context, const char *bytes, size_t length)
{
    doc_capture *const into = (doc_capture *)context;
    const size_t room = DOC_CAPTURE_CAPACITY - 1 - into->length;
    const size_t taken = length < room ? length : room;
    memcpy(into->text + into->length, bytes, taken);
    into->length += taken;
    into->text[into->length] = '\0';
}

static const char doc_manifest[] =
    "{\"format\":\"badger-project\",\"version\":2,\"type\":\"tool\",\"name\":\"Weather Report\","
    "\"binary\":\"Weather-Report\",\"description\":\"Says hello.\","
    "\"module\":\"github.com/someone/weather-report\",\"id\":\"io.github.someone.weather\"}";

static const char doc_greeting[] = "module WeatherReport\n"
                                   "  # Greets a name.\n"
                                   "  module Greeting\n"
                                   "    # Returns the greeting for `name`.\n"
                                   "    def self.greet(name)\n"
                                   "      return \"Hello, #{name}\"\n"
                                   "    end\n"
                                   "\n"
                                   "    # Says goodbye.\n"
                                   "    def self.part\n"
                                   "    end\n"
                                   "  end\n"
                                   "end\n";

static const char doc_report[] = "module WeatherReport\n"
                                 "  # A report.\n"
                                 "  class Report\n"
                                 "    def part\n"
                                 "    end\n"
                                 "\n"
                                 "    private\n"
                                 "\n"
                                 "    def hidden\n"
                                 "    end\n"
                                 "  end\n"
                                 "end\n";

static void doc_path(char *path, const char *root, const char *name)
{
    (void)tb_fmt_buffer(path, DOC_PATH_CAPACITY, "%s/%s", root, name);
}

static void doc_write(const char *root, const char *name, const char *text)
{
    char path[DOC_PATH_CAPACITY] = {0};
    doc_path(path, root, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, text,
                                          tb_str_length(text)),
                         ==, TB_FS_OK);
}

static void doc_remove(const char *root, const char *name)
{
    char path[DOC_PATH_CAPACITY] = {0};
    doc_path(path, root, name);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)}), ==,
                        TB_FS_OK);
}

/* Runs `badger doc` with its arguments in the test's project. */
static void doc_run_in_project(doc_run *result, const char *const *arguments, size_t count)
{
    char workspace[DOC_PATH_CAPACITY] = {0};
    char lib[DOC_PATH_CAPACITY] = {0};
    char previous[DOC_PATH_CAPACITY] = {0};
    const char *line[8] = {"badger", "doc"};
    tb_command_registry *const commands = tb_command_registry_create();
    const tb_command doc = {.name = "doc", .run = tb_host_command_doc, .version = 1};
    const tb_command_program program = {.name = "badger"};
    const tb_command_io io = {.output = doc_capture_write,
                              .output_context = &result->output,
                              .error = doc_capture_write,
                              .error_context = &result->error};

    memset(result, 0, sizeof(*result));
    TB_TEST_REQUIRE_UINT(count + 2u, <=, 8u);
    for (size_t index = 0; index < count; index++)
    {
        line[index + 2u] = arguments[index];
    }
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, workspace, sizeof(workspace)), ==,
        TB_FS_OK);
    doc_write(workspace, "project.json", doc_manifest);
    doc_write(workspace, "main.rb", "# Runs it.\ndef main(args)\nend\n");
    doc_path(lib, workspace, "lib");
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(TB_LITERAL(tb_path_view){lib, tb_str_length(lib)}),
                         ==, TB_FS_OK);
    doc_write(workspace, "lib/greeting.rb", doc_greeting);
    doc_write(workspace, "lib/report.rb", doc_report);
    doc_write(workspace, "lib/broken.rb", "class Broken\n  def x(\nend\n");
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(previous, sizeof(previous)), >, 0);
    TB_TEST_REQUIRE(tb_process_set_current_directory(workspace));
    (void)tb_command_register(commands, &doc);
    result->status = tb_command_main(commands, &program, count + 2u, line, &io);
    TB_TEST_EXPECT(tb_process_set_current_directory(previous));
    tb_command_registry_destroy(commands);
    doc_remove(workspace, "lib/broken.rb");
    doc_remove(workspace, "lib/report.rb");
    doc_remove(workspace, "lib/greeting.rb");
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){lib, tb_str_length(lib)}), ==,
                        TB_FS_OK);
    doc_remove(workspace, "main.rb");
    doc_remove(workspace, "project.json");
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){workspace, tb_str_length(workspace)}),
                        ==, TB_FS_OK);
}

static bool doc_said(const doc_capture *capture, const char *expected)
{
    return tb_str_find(capture->text, 0, TB_STR_END, expected) != TB_STR_NOT_FOUND;
}

TB_TEST(host_command_doc, alone_it_shows_the_project_and_lists_files_it_could_not_read)
{
    doc_run result = {0};
    doc_run_in_project(&result, NULL, 0);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==,
                          "module WeatherReport # github.com/someone/weather-report\n"
                          "\n"
                          "Says hello.\n"
                          "\n"
                          "def main(args)\n"
                          "    Runs it.\n"
                          "\n"
                          "module WeatherReport::Greeting\n"
                          "    Greets a name.\n"
                          "class WeatherReport::Report\n"
                          "    A report.\n");
    TB_TEST_EXPECT(doc_said(&result.error, "lib/broken.rb:"));
    TB_TEST_EXPECT(doc_said(&result.error, ": error: "));
}

TB_TEST(host_command_doc, a_symbol_shows_its_doc_and_its_members)
{
    static const char *const greeting[] = {"--symbol", "greeting"};
    static const char *const greet[] = {"-s", "Greeting.greet"};
    doc_run result = {0};

    doc_run_in_project(&result, greeting, TB_TEST_COUNT_OF(greeting));
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==,
                          "module WeatherReport::Greeting\n"
                          "    Greets a name.\n"
                          "\n"
                          "def self.greet(name)\n"
                          "    Returns the greeting for `name`.\n"
                          "def self.part\n"
                          "    Says goodbye.\n");

    doc_run_in_project(&result, greet, TB_TEST_COUNT_OF(greet));
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==,
                          "module WeatherReport::Greeting\n"
                          "\n"
                          "def self.greet(name)\n"
                          "    Returns the greeting for `name`.\n");
}

TB_TEST(host_command_doc, src_shows_the_source_and_json_the_index)
{
    static const char *const source[] = {"--src", "--symbol", "Greeting.greet"};
    static const char *const json[] = {"--json"};
    doc_run result = {0};

    doc_run_in_project(&result, source, TB_TEST_COUNT_OF(source));
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==,
                          "    # Returns the greeting for `name`.\n"
                          "    def self.greet(name)\n"
                          "      return \"Hello, #{name}\"\n"
                          "    end\n");

    doc_run_in_project(&result, json, TB_TEST_COUNT_OF(json));
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(doc_said(&result.output, "\"path\": \"WeatherReport::Greeting.greet\""));
    TB_TEST_EXPECT(!doc_said(&result.output, "Report#hidden"));
}

TB_TEST(host_command_doc, unexported_shows_what_is_private_and_all_the_whole_docs)
{
    static const char *const hidden[] = {"--symbol", "Report#hidden"};
    static const char *const shown[] = {"-u", "-s", "Report#hidden"};
    static const char *const all[] = {"--all", "--unexported"};
    doc_run result = {0};

    doc_run_in_project(&result, hidden, TB_TEST_COUNT_OF(hidden));
    TB_TEST_EXPECT_INT(result.status, ==, 1);
    TB_TEST_EXPECT(
        doc_said(&result.error, "badger doc --unexported --symbol Report#hidden shows it"));
    TB_TEST_EXPECT(doc_said(&result.error, "WeatherReport::Report#hidden (instance method"));

    doc_run_in_project(&result, shown, TB_TEST_COUNT_OF(shown));
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(doc_said(&result.output, "def hidden\n"));

    doc_run_in_project(&result, all, TB_TEST_COUNT_OF(all));
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(doc_said(&result.output, "class WeatherReport::Report\n    A report.\n"));
}

TB_TEST(host_command_doc, a_symbol_it_cannot_show_says_why)
{
    static const char *const part[] = {"--symbol", "part"};
    static const char *const nothing[] = {"--symbol", "Nothing"};
    static const char *const malformed[] = {"--symbol", "Report#"};
    static const char *const json_symbol[] = {"--json", "--symbol", "Greeting"};
    static const char *const source_alone[] = {"--src"};
    /* Every argument is a named flag (decision 0014): a bare word is no symbol. */
    static const char *const positional[] = {"Greeting"};
    static const char *const single_dash[] = {"-all"};
    doc_run result = {0};

    doc_run_in_project(&result, part, TB_TEST_COUNT_OF(part));
    TB_TEST_EXPECT_INT(result.status, ==, 1);
    TB_TEST_EXPECT(doc_said(&result.error, "part is ambiguous"));
    TB_TEST_EXPECT(doc_said(&result.error, "\tWeatherReport::Greeting.part (class method"));
    TB_TEST_EXPECT(doc_said(&result.error, "\tWeatherReport::Report#part (instance method"));

    doc_run_in_project(&result, nothing, TB_TEST_COUNT_OF(nothing));
    TB_TEST_EXPECT_INT(result.status, ==, 1);
    TB_TEST_EXPECT(doc_said(&result.error, "no symbol Nothing in the project"));

    doc_run_in_project(&result, malformed, TB_TEST_COUNT_OF(malformed));
    TB_TEST_EXPECT_INT(result.status, ==, TB_CLI_EXIT_USAGE);

    doc_run_in_project(&result, json_symbol, TB_TEST_COUNT_OF(json_symbol));
    TB_TEST_EXPECT_INT(result.status, ==, TB_CLI_EXIT_USAGE);

    doc_run_in_project(&result, source_alone, TB_TEST_COUNT_OF(source_alone));
    TB_TEST_EXPECT_INT(result.status, ==, TB_CLI_EXIT_USAGE);

    doc_run_in_project(&result, positional, TB_TEST_COUNT_OF(positional));
    TB_TEST_EXPECT_INT(result.status, ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_STRING(result.output.text, ==, "");

    doc_run_in_project(&result, single_dash, TB_TEST_COUNT_OF(single_dash));
    TB_TEST_EXPECT_INT(result.status, ==, TB_CLI_EXIT_USAGE);
}
