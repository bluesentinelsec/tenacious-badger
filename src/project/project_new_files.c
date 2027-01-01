/* The files of a new project: the kinds of project, the files of each, their
 * text, and the manifest, which the data model writes. The files of a project
 * in C are templates, under src/project/templates; those of one in Ruby are
 * made here, since the project's namespace runs through them. */
#include "project_new_internal.h"

#include "badger/assert.h"
#include "badger/data.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/naming.h"
#include "badger/path.h"
#include "badger/project.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/text_builder.h"
#include "badger/version.h"

#include <string.h>

/* Bytes enough for a path the plan makes. */
#define TB_PROJECT_PATH_CAPACITY 4096

#define TB_PROJECT_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* The templates of the version control's own files. */
#define TB_PROJECT_IGNORE_TEMPLATE "gitignore"
#define TB_PROJECT_ATTRIBUTES_TEMPLATE "gitattributes"
/* Where the texts of licenses are, each named by its SPDX identifier. */
#define TB_PROJECT_LICENSE_TEMPLATES "licenses/"

/* The license's text, for the license the plan names. */
#define TB_PROJECT_LICENSE_FILE {.name = "LICENSE", .license = true}

/* In a file's name, and in a template, the project's name as C has names: weather_report. */
#define TB_PROJECT_SYMBOL "@SYMBOL@"
#define TB_PROJECT_SYMBOL_CAPACITY 128

/* What has CMake fetch the engine. It is the project's own, so that it is built without
 * badger too. */
#define TB_PROJECT_FETCH_FILE {.name = "cmake/badger.cmake", .template_path = "cmake/badger.cmake"}

/* -------------------------------------------------------------------------
 * The files.
 * ------------------------------------------------------------------------- */

/* What the Ruby is given: the project's names and words, made safe for
 * where they go. Each is from malloc. */
typedef struct tb_project_words
{
    char *name;        /* For a comment: as the user gave it. */
    char *binary;      /* For a Ruby string. */
    char *description; /* For a Ruby string. */
    char *version;     /* For a Ruby string. */
    char namespace_constant[TB_NAME_CAPACITY];
} tb_project_words;

/* Text for a Ruby string in double quotes: backslashes, quotes and `#`
 * escaped, so that nothing in it is interpolated. */
static char *tb_project_ruby_string(const char *text)
{
    char *result = tb_str_dup(NULL, "");
    for (size_t index = 0; text[index] != '\0'; index++)
    {
        const char c = text[index];
        const char *const escape = c == '\\' ? "\\\\" : c == '"' ? "\\\"" : c == '#' ? "\\#" : NULL;
        char single[2] = {c, '\0'};
        char *const next = tb_str_cat(NULL, result, escape != NULL ? escape : single);
        tb_str_free(NULL, result);
        result = next;
    }
    return result;
}

static tb_project_words tb_project_words_make(tb_project_plan *plan)
{
    tb_project_words words = {0};
    words.name = tb_str_dup(NULL, tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME));
    words.binary = tb_project_ruby_string(tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY));
    words.description =
        tb_project_ruby_string(tb_project_plan_get(plan, TB_PROJECT_FIELD_DESCRIPTION));
    words.version = tb_project_ruby_string(tb_project_plan_get(plan, TB_PROJECT_FIELD_VERSION));
    /* The binary was checked before anything is written, so this is too. */
    (void)tb_name_namespace(tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY),
                            words.namespace_constant, sizeof(words.namespace_constant));
    return words;
}

static void tb_project_words_release(tb_project_words *words)
{
    tb_str_free(NULL, words->name);
    tb_str_free(NULL, words->binary);
    tb_str_free(NULL, words->description);
    tb_str_free(NULL, words->version);
}

/* main.rb: the entry point. It creates the private command line, opens the
 * console log, and asks the greeter for the words, or greets by itself when
 * --no-scaffold left the greeter out. */
static char *tb_project_main_rb(tb_project_plan *plan)
{
    const bool examples = tb_project_plan_examples(plan);
    tb_project_words words = tb_project_words_make(plan);
    char spoken[TB_PROJECT_VALUE_CAPACITY] = {0};
    if (examples)
    {
        (void)tb_fmt_buffer(spoken, sizeof(spoken), "%s::Greeting.greet(name)",
                            words.namespace_constant);
    }
    else
    {
        (void)tb_fmt_buffer(spoken, sizeof(spoken), "\"Hello, #{name}!\"");
    }
    char *const text =
        tb_fmt_string(NULL,
                      "# %s: the entry point. It wires the command line, the console log and\n"
                      "# the greeter. It holds no rule of its own.\n"
                      "require(\"internal/cli/app\")\n"
                      "%s"
                      "\n"
                      "def main(args)\n"
                      "  app = %s::Internal::Cli::App.new\n"
                      "  values = app.run(args)\n"
                      "  log = Badger::Log.get(\"%s\")\n"
                      "  if values[:verbose]\n"
                      "    log.level = :debug\n"
                      "  else\n"
                      "    log.level = :info\n"
                      "  end\n"
                      "  name = values[:name]\n"
                      "  text = %s\n"
                      "  log.debug(\"debug: greeting #{name}\")\n"
                      "  log.info(text)\n"
                      "  log.warning(\"warning: greeting #{name}\")\n"
                      "  log.error(\"error: greeting #{name}\")\n"
                      "end\n",
                      words.name, examples ? "require(\"lib/greeting\")\n" : "",
                      words.namespace_constant, words.binary, spoken);
    tb_project_words_release(&words);
    return text;
}

/* internal/cli/app.rb: the command line, private to this project. It reads
 * arguments and returns them. It does not greet, and it does not log. */
static char *tb_project_app_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text = tb_fmt_string(
        NULL,
        "module %s\n"
        "  module Internal\n"
        "    module Cli\n"
        "      # The command line. Add an argument with program.argument, or an option\n"
        "      # with program.option. --verbose asks the console log for debug.\n"
        "      class App\n"
        "        def run(args)\n"
        "          program = Badger::Cli.program(\"%s\", version: \"%s\", description: \"%s\")\n"
        "          program.argument(:name, doc: \"Who to greet.\")\n"
        "          program.option(:verbose, :flag, short: \"v\", doc: \"Log at debug.\")\n"
        "          return program.parse(args)\n"
        "        end\n"
        "      end\n"
        "    end\n"
        "  end\n"
        "end\n",
        words.namespace_constant, words.binary, words.version, words.description);
    tb_project_words_release(&words);
    return text;
}

static char *tb_project_app_test_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text = tb_fmt_string(NULL,
                                     "module %s\n"
                                     "  module Internal\n"
                                     "    module Cli\n"
                                     "      class AppTest < Badger::Test\n"
                                     "        def test_without_a_name_it_says_how_to_use_it\n"
                                     "          result = run_main([])\n"
                                     "          assert_equal(2, result.exit_code)\n"
                                     "          assert_includes(result.stderr, \"usage: %s\")\n"
                                     "        end\n"
                                     "\n"
                                     "        def test_it_says_its_version\n"
                                     "          result = run_main([\"--version\"])\n"
                                     "          assert_equal(0, result.exit_code)\n"
                                     "          assert_includes(result.stdout, \"%s\")\n"
                                     "        end\n"
                                     "\n"
                                     "        def test_it_greets_a_name\n"
                                     "          result = run_main([\"Seattle\"])\n"
                                     "          assert_equal(0, result.exit_code)\n"
                                     "          assert_equal(\"\", result.stdout)\n"
                                     "        end\n"
                                     "\n"
                                     "        def test_it_logs_at_debug_when_asked\n"
                                     "          result = run_main([\"--verbose\", \"Seattle\"])\n"
                                     "          assert_equal(0, result.exit_code)\n"
                                     "          assert_equal(\"\", result.stdout)\n"
                                     "        end\n"
                                     "      end\n"
                                     "    end\n"
                                     "  end\n"
                                     "end\n",
                                     words.namespace_constant, words.binary, words.version);
    tb_project_words_release(&words);
    return text;
}

static char *tb_project_greeting_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text =
        tb_fmt_string(NULL,
                      "module %s\n"
                      "  # Greets a name. This is the tool's own work, and the part another\n"
                      "  # project can require. Delete it when the tool does something else.\n"
                      "  module Greeting\n"
                      "    # The greeting for name.\n"
                      "    def self.greet(name)\n"
                      "      return \"Hello, #{name}!\"\n"
                      "    end\n"
                      "  end\n"
                      "end\n",
                      words.namespace_constant);
    tb_project_words_release(&words);
    return text;
}

static char *tb_project_greeting_test_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text =
        tb_fmt_string(NULL,
                      "require(\"lib/greeting\")\n"
                      "\n"
                      "module %s\n"
                      "  class GreetingTest < Badger::Test\n"
                      "    def test_greets_a_name\n"
                      "      assert_equal(\"Hello, Seattle!\", %s::Greeting.greet(\"Seattle\"))\n"
                      "    end\n"
                      "  end\n"
                      "end\n",
                      words.namespace_constant, words.namespace_constant);
    tb_project_words_release(&words);
    return text;
}

static char *tb_project_ruby_readme(tb_project_plan *plan)
{
    return tb_fmt_string(NULL,
                         "# %s\n"
                         "\n"
                         "%s\n"
                         "\n"
                         "A command-line tool made with badger.\n"
                         "\n"
                         "## Run it\n"
                         "\n"
                         "```\n"
                         "badger run --args Seattle\n"
                         "```\n"
                         "\n"
                         "## Test it\n"
                         "\n"
                         "```\n"
                         "badger test\n"
                         "```\n"
                         "\n"
                         "## Ship it\n"
                         "\n"
                         "```\n"
                         "badger build\n"
                         "```\n"
                         "\n"
                         "One native program that needs nothing installed, in `out/dist`, "
                         "with its archive. `--data archive` puts the data beside it, and "
                         "`--obfuscate` obfuscates it; `badger build --help` says more.\n"
                         "\n"
                         "## Where things are\n"
                         "\n"
                         "- `main.rb`: the one entry point, `main(args)`. It wires the command\n"
                         "  line, the console log and the greeter.\n"
                         "- `lib/`: the public code, which other projects may require.\n"
                         "  `lib/greeting.rb` is this tool's own work; delete it when the\n"
                         "  tool does something else. `main.rb` logs with `Badger::Log`.\n"
                         "- `internal/`: code only this project may require. `internal/cli/`\n"
                         "  is the command line.\n"
                         "- `data/`: files the tool reads with `Badger::Data.read`, by "
                         "their names under it; they ship with it.\n"
                         "- `*_test.rb`: tests, beside the code they test.\n"
                         "- `.badger/`: badger's own files, such as the package key; never "
                         "committed.\n"
                         "\n"
                         "%s. Licensed under %s.\n",
                         tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME),
                         tb_project_plan_get(plan, TB_PROJECT_FIELD_DESCRIPTION),
                         tb_project_plan_get(plan, TB_PROJECT_FIELD_COPYRIGHT),
                         tb_project_plan_get(plan, TB_PROJECT_FIELD_LICENSE));
}

/* The files of a tool in Ruby, in the layout of decision 0011. */
static const tb_project_file tb_project_ruby_tool_files[] = {
    {.name = TB_PROJECT_FILE_NAME},
    {.name = "README.md", .make = tb_project_ruby_readme},
    TB_PROJECT_LICENSE_FILE,
    {.template_path = TB_PROJECT_IGNORE_TEMPLATE},
    {.template_path = TB_PROJECT_ATTRIBUTES_TEMPLATE},
    {.name = "main.rb", .make = tb_project_main_rb},
    {.name = "internal/cli/app.rb", .make = tb_project_app_rb},
    {.name = "internal/cli/app_test.rb", .make = tb_project_app_test_rb},
    {.name = "lib/greeting.rb", .example = true, .make = tb_project_greeting_rb},
    {.name = "lib/greeting_test.rb", .example = true, .make = tb_project_greeting_test_rb},
};

/* The workflows and what they share, whose places are GitHub's. */
#define TB_PROJECT_WORKFLOWS                                                                       \
    {.name = ".github/workflows/ci.yml", .ci = true, .template_path = "ci/github.yml.in"},         \
        {.name = ".github/workflows/release.yml",                                                  \
         .ci = true,                                                                               \
         .template_path = "ci/release.yml.in"},                                                    \
        {.name = ".github/actions/badger/action.yml",                                              \
         .ci = true,                                                                               \
         .template_path = "ci/badger.yml.in"}

/* The files of a desktop application, a game and a tool in C, in the layout of decision 0056. */
static const tb_project_file tb_project_c_desktop_files[] = {
    {.name = TB_PROJECT_FILE_NAME},
    {.name = "CMakeLists.txt", .template_path = "CMakeLists.txt.in"},
    TB_PROJECT_FETCH_FILE,
    {.name = "README.md", .template_path = "desktop/README.md.in"},
    TB_PROJECT_LICENSE_FILE,
    {.template_path = TB_PROJECT_IGNORE_TEMPLATE},
    {.template_path = TB_PROJECT_ATTRIBUTES_TEMPLATE},
    {.name = "src/main.c", .template_path = "desktop/src/main.c"},
    {.name = "src/window.h",
     .template_path = "desktop/src/window.h",
     .bare_path = "desktop/bare/window.h"},
    {.name = "src/window.c",
     .template_path = "desktop/src/window.c",
     .bare_path = "desktop/bare/window.c"},
    {.name = "src/window_test.c",
     .template_path = "desktop/src/window_test.c",
     .bare_path = "desktop/bare/window_test.c"},
    {.name = "src/words/words.h", .example = true, .template_path = "desktop/src/words/words.h"},
    {.name = "src/words/words.c", .example = true, .template_path = "desktop/src/words/words.c"},
    {.name = "src/words/words_test.c",
     .example = true,
     .template_path = "desktop/src/words/words_test.c"},
    TB_PROJECT_WORKFLOWS,
};

static const tb_project_file tb_project_c_game_files[] = {
    {.name = TB_PROJECT_FILE_NAME},
    {.name = "CMakeLists.txt", .template_path = "CMakeLists.txt.in"},
    TB_PROJECT_FETCH_FILE,
    {.name = "README.md", .template_path = "app/README.md.in"},
    TB_PROJECT_LICENSE_FILE,
    {.template_path = TB_PROJECT_IGNORE_TEMPLATE},
    {.template_path = TB_PROJECT_ATTRIBUTES_TEMPLATE},
    {.name = "src/main.c", .template_path = "app/src/main.c"},
    {.name = "src/game.h", .template_path = "app/src/game.h", .bare_path = "app/bare/game.h"},
    {.name = "src/game.c", .template_path = "app/src/game.c", .bare_path = "app/bare/game.c"},
    {.name = "src/player/player.h", .example = true, .template_path = "app/src/player/player.h"},
    {.name = "src/player/player.c", .example = true, .template_path = "app/src/player/player.c"},
    {.name = "src/player/player_test.c",
     .example = true,
     .template_path = "app/src/player/player_test.c"},
    {.name = "src/game_test.c", .starter = true, .template_path = "app/bare/game_test.c"},
    {.name = "data/player.png", .example = true, .template_path = "app/data/player.png"},
    TB_PROJECT_WORKFLOWS,
};

static const tb_project_file tb_project_c_tool_files[] = {
    {.name = TB_PROJECT_FILE_NAME},
    {.name = "CMakeLists.txt", .template_path = "CMakeLists.txt.in"},
    TB_PROJECT_FETCH_FILE,
    {.name = "README.md", .template_path = "tool/README.md.in"},
    TB_PROJECT_LICENSE_FILE,
    {.template_path = TB_PROJECT_IGNORE_TEMPLATE},
    {.template_path = TB_PROJECT_ATTRIBUTES_TEMPLATE},
    {.name = "src/main.c", .template_path = "tool/src/main.c", .bare_path = "tool/bare/main.c"},
    {.name = "src/greeting/greeting.h",
     .example = true,
     .template_path = "tool/src/greeting/greeting.h"},
    {.name = "src/greeting/greeting.c",
     .example = true,
     .template_path = "tool/src/greeting/greeting.c"},
    {.name = "src/greeting/greeting_test.c",
     .example = true,
     .template_path = "tool/src/greeting/greeting_test.c"},
    {.name = "src/project_test.c", .starter = true, .template_path = "tool/bare/project_test.c"},
    TB_PROJECT_WORKFLOWS,
};

/* The same three in C++. */
static const tb_project_file tb_project_cpp_desktop_files[] = {
    {.name = TB_PROJECT_FILE_NAME},
    {.name = "CMakeLists.txt", .template_path = "CMakeLists.txt.in"},
    TB_PROJECT_FETCH_FILE,
    {.name = "README.md", .template_path = "desktop/README.md.in"},
    TB_PROJECT_LICENSE_FILE,
    {.template_path = TB_PROJECT_IGNORE_TEMPLATE},
    {.template_path = TB_PROJECT_ATTRIBUTES_TEMPLATE},
    {.name = "src/main.cpp", .template_path = "cpp/desktop/src/main.cpp"},
    {.name = "src/window.h",
     .template_path = "cpp/desktop/src/window.h",
     .bare_path = "cpp/desktop/bare/window.h"},
    {.name = "src/window.cpp",
     .template_path = "cpp/desktop/src/window.cpp",
     .bare_path = "cpp/desktop/bare/window.cpp"},
    {.name = "src/window_test.cpp",
     .template_path = "cpp/desktop/src/window_test.cpp",
     .bare_path = "cpp/desktop/bare/window_test.cpp"},
    {.name = "src/words/words.h",
     .example = true,
     .template_path = "cpp/desktop/src/words/words.h"},
    {.name = "src/words/words.cpp",
     .example = true,
     .template_path = "cpp/desktop/src/words/words.cpp"},
    {.name = "src/words/words_test.cpp",
     .example = true,
     .template_path = "cpp/desktop/src/words/words_test.cpp"},
    TB_PROJECT_WORKFLOWS,
};

static const tb_project_file tb_project_cpp_game_files[] = {
    {.name = TB_PROJECT_FILE_NAME},
    {.name = "CMakeLists.txt", .template_path = "CMakeLists.txt.in"},
    TB_PROJECT_FETCH_FILE,
    {.name = "README.md", .template_path = "app/README.md.in"},
    TB_PROJECT_LICENSE_FILE,
    {.template_path = TB_PROJECT_IGNORE_TEMPLATE},
    {.template_path = TB_PROJECT_ATTRIBUTES_TEMPLATE},
    {.name = "src/main.cpp", .template_path = "cpp/app/src/main.cpp"},
    {.name = "src/game.h",
     .template_path = "cpp/app/src/game.h",
     .bare_path = "cpp/app/bare/game.h"},
    {.name = "src/game.cpp",
     .template_path = "cpp/app/src/game.cpp",
     .bare_path = "cpp/app/bare/game.cpp"},
    {.name = "src/player/player.h",
     .example = true,
     .template_path = "cpp/app/src/player/player.h"},
    {.name = "src/player/player.cpp",
     .example = true,
     .template_path = "cpp/app/src/player/player.cpp"},
    {.name = "src/player/player_test.cpp",
     .example = true,
     .template_path = "cpp/app/src/player/player_test.cpp"},
    {.name = "src/game_test.cpp", .starter = true, .template_path = "cpp/app/bare/game_test.cpp"},
    {.name = "data/player.png", .example = true, .template_path = "app/data/player.png"},
    TB_PROJECT_WORKFLOWS,
};

static const tb_project_file tb_project_cpp_tool_files[] = {
    {.name = TB_PROJECT_FILE_NAME},
    {.name = "CMakeLists.txt", .template_path = "CMakeLists.txt.in"},
    TB_PROJECT_FETCH_FILE,
    {.name = "README.md", .template_path = "tool/README.md.in"},
    TB_PROJECT_LICENSE_FILE,
    {.template_path = TB_PROJECT_IGNORE_TEMPLATE},
    {.template_path = TB_PROJECT_ATTRIBUTES_TEMPLATE},
    {.name = "src/main.cpp",
     .template_path = "cpp/tool/src/main.cpp",
     .bare_path = "cpp/tool/bare/main.cpp"},
    {.name = "src/greeting/greeting.h",
     .example = true,
     .template_path = "cpp/tool/src/greeting/greeting.h"},
    {.name = "src/greeting/greeting.cpp",
     .example = true,
     .template_path = "cpp/tool/src/greeting/greeting.cpp"},
    {.name = "src/greeting/greeting_test.cpp",
     .example = true,
     .template_path = "cpp/tool/src/greeting/greeting_test.cpp"},
    {.name = "src/project_test.cpp",
     .starter = true,
     .template_path = "cpp/tool/bare/project_test.cpp"},
    TB_PROJECT_WORKFLOWS,
};

/* A shared library, whose headers are in C in either language. What is named after the
 * library is so that no other's header has its name (tb_project_file_name()). */
#define TB_PROJECT_LIBRARY_HEADERS                                                                 \
    {.name = "include/" TB_PROJECT_SYMBOL "/export.h",                                             \
     .template_path = "library/include/export.h.in"},                                              \
        {.name = "include/" TB_PROJECT_SYMBOL "/" TB_PROJECT_SYMBOL ".h",                          \
         .template_path = "library/include/library.h.in"},                                         \
        {.name = "include/" TB_PROJECT_SYMBOL "/greeting.h",                                       \
         .example = true,                                                                          \
         .template_path = "library/include/greeting.h.in"}

static const tb_project_file tb_project_c_library_files[] = {
    {.name = TB_PROJECT_FILE_NAME},
    {.name = "CMakeLists.txt", .template_path = "CMakeLists.txt.in"},
    TB_PROJECT_FETCH_FILE,
    {.name = "README.md", .template_path = "library/README.md.in"},
    TB_PROJECT_LICENSE_FILE,
    {.template_path = TB_PROJECT_IGNORE_TEMPLATE},
    {.template_path = TB_PROJECT_ATTRIBUTES_TEMPLATE},
    TB_PROJECT_LIBRARY_HEADERS,
    {.name = "src/" TB_PROJECT_SYMBOL ".c", .template_path = "library/src/library.c.in"},
    {.name = "src/" TB_PROJECT_SYMBOL "_test.c", .template_path = "library/src/library_test.c.in"},
    {.name = "src/greeting.c", .example = true, .template_path = "library/src/greeting.c.in"},
    {.name = "src/greeting_test.c",
     .example = true,
     .template_path = "library/src/greeting_test.c.in"},
    TB_PROJECT_WORKFLOWS,
};

static const tb_project_file tb_project_cpp_library_files[] = {
    {.name = TB_PROJECT_FILE_NAME},
    {.name = "CMakeLists.txt", .template_path = "CMakeLists.txt.in"},
    TB_PROJECT_FETCH_FILE,
    {.name = "README.md", .template_path = "library/README.md.in"},
    TB_PROJECT_LICENSE_FILE,
    {.template_path = TB_PROJECT_IGNORE_TEMPLATE},
    {.template_path = TB_PROJECT_ATTRIBUTES_TEMPLATE},
    TB_PROJECT_LIBRARY_HEADERS,
    {.name = "src/" TB_PROJECT_SYMBOL ".cpp", .template_path = "cpp/library/src/library.cpp.in"},
    {.name = "src/" TB_PROJECT_SYMBOL "_test.cpp",
     .template_path = "cpp/library/src/library_test.cpp.in"},
    {.name = "src/greeting.cpp",
     .example = true,
     .template_path = "cpp/library/src/greeting.cpp.in"},
    {.name = "src/greeting_test.cpp",
     .example = true,
     .template_path = "cpp/library/src/greeting_test.cpp.in"},
    TB_PROJECT_WORKFLOWS,
};

const tb_project_kind tb_project_kinds[] = {
    {.type = "app",
     .language = "c",
     .name = "My App",
     .description = "An application made with badger.",
     .macos_category = "public.app-category.utilities",
     .linux_category = "Utility",
     .files = tb_project_c_desktop_files,
     .file_count = TB_PROJECT_COUNT_OF(tb_project_c_desktop_files)},
    {.type = "game",
     .manifest_type = "app",
     .language = "c",
     .name = "My Game",
     .description = "A game made with badger.",
     .files = tb_project_c_game_files,
     .file_count = TB_PROJECT_COUNT_OF(tb_project_c_game_files)},
    {.type = "tool",
     .language = "c",
     .name = "My Tool",
     .description = "A command-line tool made with badger.",
     .feature = "console",
     .files = tb_project_c_tool_files,
     .file_count = TB_PROJECT_COUNT_OF(tb_project_c_tool_files)},
    {.type = "library",
     .language = "c",
     .name = "My Library",
     .description = "A library made with badger.",
     .files = tb_project_c_library_files,
     .file_count = TB_PROJECT_COUNT_OF(tb_project_c_library_files)},
    {.type = "app",
     .language = "cpp",
     .name = "My App",
     .description = "An application made with badger.",
     .macos_category = "public.app-category.utilities",
     .linux_category = "Utility",
     .files = tb_project_cpp_desktop_files,
     .file_count = TB_PROJECT_COUNT_OF(tb_project_cpp_desktop_files)},
    {.type = "game",
     .manifest_type = "app",
     .language = "cpp",
     .name = "My Game",
     .description = "A game made with badger.",
     .files = tb_project_cpp_game_files,
     .file_count = TB_PROJECT_COUNT_OF(tb_project_cpp_game_files)},
    {.type = "tool",
     .language = "cpp",
     .name = "My Tool",
     .description = "A command-line tool made with badger.",
     .feature = "console",
     .files = tb_project_cpp_tool_files,
     .file_count = TB_PROJECT_COUNT_OF(tb_project_cpp_tool_files)},
    {.type = "library",
     .language = "cpp",
     .name = "My Library",
     .description = "A library made with badger.",
     .files = tb_project_cpp_library_files,
     .file_count = TB_PROJECT_COUNT_OF(tb_project_cpp_library_files)},
    {.type = "tool",
     .language = "ruby",
     .name = "My Tool",
     .description = "A command-line tool made with badger.",
     .feature = "console",
     .files = tb_project_ruby_tool_files,
     .file_count = TB_PROJECT_COUNT_OF(tb_project_ruby_tool_files)},
};
const size_t tb_project_kind_count = TB_PROJECT_COUNT_OF(tb_project_kinds);

const tb_project_kind *tb_project_kind_find(const char *type, const char *language)
{
    for (size_t index = 0; index < tb_project_kind_count; index++)
    {
        const tb_project_kind *const kind = &tb_project_kinds[index];
        if ((type == NULL || tb_str_equal(kind->type, type)) &&
            (language == NULL || tb_str_equal(kind->language, language)))
        {
            return kind;
        }
    }
    return NULL;
}

const char *tb_project_kind_manifest_type(const tb_project_kind *kind)
{
    return kind->manifest_type != NULL ? kind->manifest_type : kind->type;
}

/* -------------------------------------------------------------------------
 * Templates.
 * ------------------------------------------------------------------------- */

/* A template by its path; NULL for one that is not built in. */
static const tb_project_template *tb_project_template_look(const char *path)
{
    const tb_project_template *found = NULL;

    for (size_t index = 0; index < tb_project_template_count && found == NULL; index++)
    {
        if (tb_str_equal(tb_project_templates[index].path, path))
        {
            found = &tb_project_templates[index];
        }
    }
    return found;
}

static const tb_project_template *tb_project_template_find(const char *path)
{
    const tb_project_template *const found = tb_project_template_look(path);

    TB_ASSERT_MSG(found != NULL, "a kind of project names a template that is not built in");
    return found;
}

/* The text of the license the plan names; NULL where badger has none, as of a license
 * expression, whose texts are the author's to gather. */
static const tb_project_template *tb_project_license_template(tb_project_plan *plan)
{
    const char *const license = tb_project_plan_get(plan, TB_PROJECT_FIELD_LICENSE);
    char path[TB_PROJECT_PATH_CAPACITY] = {0};
    const tb_project_template *found = NULL;

    (void)tb_fmt_buffer(path, sizeof(path), TB_PROJECT_LICENSE_TEMPLATES "%s.in", license);
    found = tb_project_template_look(path);
    if (found == NULL)
    {
        (void)tb_fmt_buffer(path, sizeof(path), TB_PROJECT_LICENSE_TEMPLATES "%s", license);
        found = tb_project_template_look(path);
    }
    return found;
}

/* The template of a file as the plan stands; NULL for one that is made. */
static const tb_project_template *tb_project_file_template(tb_project_plan *plan,
                                                           const tb_project_file *file)
{
    if (file->license)
    {
        return tb_project_license_template(plan);
    }
    if (file->template_path == NULL)
    {
        return NULL;
    }
    const bool bare = file->bare_path != NULL && !tb_project_plan_examples(plan);
    return tb_project_template_find(bare ? file->bare_path : file->template_path);
}

/* The project's binary as C has names, which badger_project() makes of it too: small
 * letters, with _ for each hyphen. The rules of a binary leave nothing else to change. */
static void tb_project_symbol(tb_project_plan *plan, char *buffer, size_t capacity)
{
    const char *const binary = tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY);
    size_t length = 0;

    while (binary[length] != '\0' && length + 1 < capacity)
    {
        const char letter = binary[length];
        const bool upper = letter >= 'A' && letter <= 'Z';
        buffer[length] = letter == '-' ? '_' : letter;
        if (upper)
        {
            buffer[length] = (char)(letter - 'A' + 'a');
        }
        length++;
    }
    buffer[length] = '\0';
}

/* Whether the plan has a CI service build the project. */
static bool tb_project_has_ci(const tb_project_plan *plan)
{
    const char *const ci = plan->given[TB_PROJECT_FIELD_CI];
    return ci != NULL && !tb_str_equal(ci, "none");
}

/* The text of a template whose name ends in ".in", from malloc: a line that
 * begins with @EXAMPLE@ is of the examples, one with @CI@ of the workflows, @NAME@ and its like are
 * the plan's values, @LANGUAGE@ and its like say what its language is called, @SYMBOL@ and
 * @UPPER@ are its name in C, and @BADGER_VERSION@ is the engine's own. */
static char *tb_project_fill(tb_project_plan *plan, const tb_project_template *from)
{
    static const struct
    {
        const char *word;
        tb_project_field field;
    } words[] = {
        {"@NAME@", TB_PROJECT_FIELD_NAME},
        {"@BINARY@", TB_PROJECT_FIELD_BINARY},
        {"@DESCRIPTION@", TB_PROJECT_FIELD_DESCRIPTION},
        {"@COPYRIGHT@", TB_PROJECT_FIELD_COPYRIGHT},
        {"@LICENSE@", TB_PROJECT_FIELD_LICENSE},
    };
    /* What a line of one kind of project begins with, and whether this is of it. */
    const struct
    {
        const char *mark;
        bool written;
    } marks[] = {{"@EXAMPLE@", tb_project_plan_examples(plan)}, {"@CI@", tb_project_has_ci(plan)}};
    const bool cpp = tb_str_equal(tb_project_plan_kind(plan)->language, "cpp");
    char symbol[TB_PROJECT_SYMBOL_CAPACITY] = {0};
    tb_project_symbol(plan, symbol, sizeof(symbol));
    char upper[TB_PROJECT_SYMBOL_CAPACITY] = {0};
    for (size_t index = 0; symbol[index] != '\0'; index++)
    {
        const bool lower = symbol[index] >= 'a' && symbol[index] <= 'z';
        upper[index] = lower ? (char)(symbol[index] - 'a' + 'A') : symbol[index];
    }
    const struct
    {
        const char *word;
        const char *value;
    } said[] = {
        {TB_PROJECT_SYMBOL, symbol},
        {"@UPPER@", upper},
        {"@LANGUAGE@", cpp ? "C++" : "C"},
        /* CMake's names; what badger_project() writes for the program is in C. */
        {"@LANGUAGES@", cpp ? "C CXX" : "C"},
        {"@EXTENSION@", cpp ? "cpp" : "c"},
        {"@BADGER_VERSION@", TB_VERSION_RELEASE},
    };
    const char *const text = (const char *)from->bytes;
    tb_text_builder filled = {0};
    size_t at = 0;

    tb_text_builder_init(&filled, NULL);
    while (at < from->length)
    {
        const size_t newline = tb_str_find_char(text, at, from->length, '\n');
        const size_t end = newline == TB_STR_NOT_FOUND ? from->length : newline + 1;
        size_t begin = at;
        bool written = true;
        for (size_t index = 0; index < TB_PROJECT_COUNT_OF(marks); index++)
        {
            if (tb_str_starts_with(text + begin, marks[index].mark))
            {
                begin += tb_str_length(marks[index].mark);
                written = written && marks[index].written;
            }
        }
        if (written)
        {
            tb_text_builder_append(&filled, tb_text_make(text + begin, end - begin));
        }
        at = end;
    }
    for (size_t index = 0; index < TB_PROJECT_COUNT_OF(words); index++)
    {
        (void)tb_text_builder_replace(
            &filled, tb_text_from_cstr(words[index].word),
            tb_text_from_cstr(tb_project_plan_get(plan, words[index].field)), TB_TEXT_ALL);
    }
    for (size_t index = 0; index < TB_PROJECT_COUNT_OF(said); index++)
    {
        (void)tb_text_builder_replace(&filled, tb_text_from_cstr(said[index].word),
                                      tb_text_from_cstr(said[index].value), TB_TEXT_ALL);
    }
    return tb_text_builder_finish_cstr(&filled, NULL);
}

/* -------------------------------------------------------------------------
 * The plan's files.
 * ------------------------------------------------------------------------- */

/* A file's name that has the project's in it, kept by the plan. */
static const char *tb_project_named_file(tb_project_plan *plan, const tb_project_file *file)
{
    char symbol[TB_PROJECT_SYMBOL_CAPACITY] = {0};
    const size_t index = (size_t)(file - tb_project_plan_kind(plan)->files);
    tb_text_builder name = {0};

    TB_ASSERT(index < TB_PROJECT_COUNT_OF(plan->file_names));
    tb_project_symbol(plan, symbol, sizeof(symbol));
    tb_text_builder_init(&name, NULL);
    tb_text_builder_append(&name, tb_text_from_cstr(file->name));
    (void)tb_text_builder_replace(&name, TB_TEXT(TB_PROJECT_SYMBOL), tb_text_from_cstr(symbol),
                                  TB_TEXT_ALL);
    char *const made = tb_text_builder_finish_cstr(&name, NULL);
    char *const kept = plan->file_names[index];
    if (kept != NULL && tb_str_equal(kept, made))
    {
        /* A caller may hold the name until the plan changes. */
        tb_str_free(NULL, made);
        return kept;
    }
    tb_str_free(NULL, kept);
    plan->file_names[index] = made;
    return made;
}

/* A file's name: its own, or what the version control calls it. */
static const char *tb_project_file_name(tb_project_plan *plan, const tb_project_file *file)
{
    if (file->name != NULL)
    {
        return tb_str_find(file->name, 0, TB_STR_END, TB_PROJECT_SYMBOL) != TB_STR_NOT_FOUND
                   ? tb_project_named_file(plan, file)
                   : file->name;
    }
    const tb_vcs_backend *const backend =
        tb_vcs_find(plan->vcs, tb_project_plan_get(plan, TB_PROJECT_FIELD_VCS));
    if (tb_str_equal(file->template_path, TB_PROJECT_ATTRIBUTES_TEMPLATE))
    {
        return backend != NULL && backend->attributes_file != NULL ? backend->attributes_file
                                                                   : ".gitattributes";
    }
    return backend != NULL && backend->ignore_file != NULL ? backend->ignore_file : ".gitignore";
}

/* Whether the plan writes a file of its kind. */
static bool tb_project_writes(tb_project_plan *plan, const tb_project_file *file)
{
    return (!file->example || tb_project_plan_examples(plan)) &&
           (!file->starter || !tb_project_plan_examples(plan)) &&
           (!file->ci || tb_project_has_ci(plan)) &&
           (!file->license || tb_project_license_template(plan) != NULL);
}

size_t tb_project_plan_files(tb_project_plan *plan, const char **names, size_t capacity)
{
    size_t count = 0;

    TB_ASSERT(plan != NULL && (names != NULL || capacity == 0));
    const tb_project_kind *const kind = tb_project_plan_kind(plan);
    for (size_t index = 0; index < kind->file_count && count < capacity; index++)
    {
        if (tb_project_writes(plan, &kind->files[index]))
        {
            names[count] = tb_project_file_name(plan, &kind->files[index]);
            count++;
        }
    }
    return count;
}

/* The bytes of a file of the plan, from malloc and terminated; NULL for the
 * manifest. */
static char *tb_project_file_bytes(tb_project_plan *plan, const tb_project_file *file,
                                   size_t *length)
{
    const tb_project_template *const from = tb_project_file_template(plan, file);
    char *bytes = NULL;

    if (from != NULL && !tb_str_ends_with(from->path, ".in"))
    {
        *length = from->length;
        bytes = (char *)tb_malloc(from->length + 1);
        /* The zero that follows a template's bytes is copied too. */
        memcpy(bytes, from->bytes, from->length + 1);
        return bytes;
    }
    if (from != NULL)
    {
        bytes = tb_project_fill(plan, from);
    }
    else if (file->make != NULL)
    {
        bytes = file->make(plan);
    }
    *length = bytes != NULL ? tb_str_length(bytes) : 0;
    return bytes;
}

const char *tb_project_plan_file_text(tb_project_plan *plan, const char *name)
{
    TB_ASSERT(plan != NULL && name != NULL);
    const tb_project_kind *const kind = tb_project_plan_kind(plan);
    for (size_t index = 0; index < kind->file_count; index++)
    {
        const tb_project_file *const file = &kind->files[index];
        size_t length = 0;
        if (tb_str_ends_with(name, ".png") || !tb_project_writes(plan, file) ||
            !tb_str_equal(tb_project_file_name(plan, file), name))
        {
            continue;
        }
        tb_str_free(NULL, plan->file_text);
        plan->file_text = tb_project_file_bytes(plan, file, &length);
        return plan->file_text;
    }
    return NULL;
}

/* Sets a string at a dotted path of the manifest. */
static void tb_project_set_string(tb_data_node *root, const char *path, const char *value)
{
    tb_data_node *const node = tb_data_find(root, path);
    TB_ASSERT(node != NULL);
    tb_data_set_string(node, value, tb_str_length(value));
}

/* The manifest, written in full by the data model. */
static bool tb_project_manifest(tb_project_plan *plan, char **text, size_t *length)
{
    tb_data_node *root = NULL;
    tb_data_node *features = NULL;
    const tb_project_kind *const kind = tb_project_plan_kind(plan);
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_document *document = NULL;
    tb_stream stream = {0};
    bool written = false;

    if (tb_data_register_engine(registry) != TB_DATA_OK ||
        tb_data_document_create(registry, "badger-project", &document) != TB_DATA_OK)
    {
        /* coverage-off: the engine's own types always register */
        goto cleanup;
        /* coverage-on */
    }
    root = tb_data_root(document);
    tb_project_set_string(root, "type", tb_project_kind_manifest_type(kind));
    tb_project_set_string(root, "language", kind->language);
    tb_project_set_string(root, "name", tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME));
    tb_project_set_string(root, "binary", tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY));
    tb_project_set_string(root, "project_version",
                          tb_project_plan_get(plan, TB_PROJECT_FIELD_VERSION));
    tb_project_set_string(root, "description",
                          tb_project_plan_get(plan, TB_PROJECT_FIELD_DESCRIPTION));
    tb_project_set_string(root, "publisher", tb_project_plan_get(plan, TB_PROJECT_FIELD_PUBLISHER));
    tb_project_set_string(root, "copyright", tb_project_plan_get(plan, TB_PROJECT_FIELD_COPYRIGHT));
    tb_project_set_string(root, "license", tb_project_plan_get(plan, TB_PROJECT_FIELD_LICENSE));
    tb_project_set_string(root, "platforms.linux.project_license",
                          tb_project_plan_get(plan, TB_PROJECT_FIELD_LICENSE));
    tb_project_set_string(root, "id", tb_project_plan_get(plan, TB_PROJECT_FIELD_ID));
    tb_project_set_string(root, "module", tb_project_plan_get(plan, TB_PROJECT_FIELD_MODULE));
    tb_project_set_string(root, "engine", tb_project_plan_get(plan, TB_PROJECT_FIELD_ENGINE));
    features = tb_data_get(root, "features");
    TB_ASSERT(features != NULL);
    tb_data_set_array(features);
    if (kind->feature != NULL)
    {
        tb_data_set_string(tb_data_append(features), kind->feature, tb_str_length(kind->feature));
    }
    if (kind->macos_category != NULL)
    {
        tb_project_set_string(root, "platforms.macos.category", kind->macos_category);
    }
    if (kind->linux_category != NULL)
    {
        tb_data_node *const categories = tb_data_find(root, "platforms.linux.categories");
        TB_ASSERT(categories != NULL);
        tb_data_set_array(categories);
        tb_data_set_string(tb_data_append(categories), kind->linux_category,
                           tb_str_length(kind->linux_category));
    }
    /* A tool mounts no content, and a program in C carries its own. */
    tb_data_set_array(tb_data_find(root, "content.mounts"));
    if (tb_data_check_document(document, NULL, NULL) != TB_DATA_OK)
    {
        /* coverage-off: every value was checked by its rule before */
        goto cleanup;
        /* coverage-on */
    }
    tb_stream_open_buffer(NULL, &stream);
    if (tb_data_save(document, &stream) == TB_DATA_OK)
    {
        size_t size = 0;
        const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, &size);
        /* The buffer holds the bytes alone, with no terminator after them. */
        *text = tb_fmt_string(NULL, "%.*s", (int)size, (const char *)bytes);
        *length = size;
        written = true;
    }
    (void)tb_stream_close(&stream);
cleanup:
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
    return written;
}

/* Writes `text` to `name` under `root`, making its directory. */
static bool tb_project_write_file(const char *root, const char *name, const char *text,
                                  size_t length)
{
    char path[TB_PROJECT_PATH_CAPACITY] = {0};
    char parent[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t needed = 0;

    if (tb_path_join(tb_fs_native_style(), TB_LITERAL(tb_path_view){root, tb_str_length(root)},
                     TB_LITERAL(tb_path_view){name, tb_str_length(name)}, path, sizeof(path),
                     &needed) != TB_PATH_OK ||
        tb_path_parent(tb_fs_native_style(), TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                       parent, sizeof(parent), &needed) != TB_PATH_OK)
    {
        return false;
    }
    if (tb_fs_make_directories(TB_LITERAL(tb_path_view){parent, tb_str_length(parent)}) != TB_FS_OK)
    {
        return false;
    }
    return tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, text, length) ==
           TB_FS_OK;
}

bool tb_project_write_files(tb_project_plan *plan, const char *root)
{
    const tb_project_kind *const kind = tb_project_plan_kind(plan);
    bool written = true;

    for (size_t index = 0; written && index < kind->file_count; index++)
    {
        const tb_project_file *const file = &kind->files[index];
        char *bytes = NULL;
        size_t length = 0;
        if (!tb_project_writes(plan, file))
        {
            continue;
        }
        bytes = tb_project_file_bytes(plan, file, &length);
        written = (bytes != NULL || tb_project_manifest(plan, &bytes, &length)) &&
                  tb_project_write_file(root, tb_project_file_name(plan, file), bytes, length);
        tb_str_free(NULL, bytes);
    }
    return written;
}
