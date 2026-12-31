/* `badger new` with a person at the terminal, played from a script of
 * answers: the questions and their defaults, refused answers asked again,
 * the summary and its edits, cancelling, and the line that makes the same
 * project without questions; and without a person, from flags. Each case
 * runs in a temporary directory of its own, with a version-control backend
 * of the test's, so that none depends on the machine's git. */
#include "host/host_commands.h"

#include "badger/color.h"
#include "badger/command.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/vcs.h"

#include "badger/test.h"

#include <stdlib.h>
#include <string.h>

#define TEST_CAPTURE_CAPACITY 16384
#define TEST_PATH_CAPACITY 4096

/* -------------------------------------------------------------------------
 * Streams: output kept, answers read from a script.
 * ------------------------------------------------------------------------- */

typedef struct capture
{
    char text[TEST_CAPTURE_CAPACITY];
    size_t length;
} capture;

static void capture_write(void *context, const char *bytes, size_t length)
{
    capture *const into = (capture *)context;
    const size_t room = TEST_CAPTURE_CAPACITY - 1 - into->length;
    const size_t taken = length < room ? length : room;
    memcpy(into->text + into->length, bytes, taken);
    into->length += taken;
    into->text[into->length] = '\0';
}

typedef struct script
{
    const char *const *answers;
    size_t count;
    size_t next;
} script;

static bool script_read(void *context, char *buffer, size_t capacity, size_t *length)
{
    script *const answers = (script *)context;
    if (answers->next >= answers->count)
    {
        return false;
    }
    (void)tb_fmt_buffer(buffer, capacity, "%s", answers->answers[answers->next]);
    *length = tb_str_length(buffer);
    answers->next++;
    return true;
}

/* -------------------------------------------------------------------------
 * A version-control backend that makes a repository's directory.
 * ------------------------------------------------------------------------- */

/* What the fake git does, set by a test before its run; run_new() puts
 * them back to a git that is found, outside any repository, and works. */
typedef struct fake_git
{
    bool missing;
    bool inside;
    bool fails;
    size_t created_repositories;
} fake_git;

static fake_git git_behavior = {0};

static bool fake_available(void *context)
{
    (void)context;
    return !git_behavior.missing;
}

static bool fake_inside(void *context, const char *path)
{
    (void)context;
    (void)path;
    return git_behavior.inside;
}

static bool fake_create(void *context, const char *path, char *message, size_t capacity)
{
    char metadata[TEST_PATH_CAPACITY] = {0};
    (void)context;
    git_behavior.created_repositories++;
    (void)tb_fmt_buffer(metadata, sizeof(metadata), "%s/.git", path);
    const bool made = tb_fs_make_directory(
                          TB_LITERAL(tb_path_view){metadata, tb_str_length(metadata)}) == TB_FS_OK;
    if (git_behavior.fails)
    {
        (void)tb_fmt_buffer(message, capacity, "git init failed: fatal: no room");
        return false;
    }
    return made;
}

static bool fake_user_name(void *context, char *buffer, size_t capacity)
{
    (void)context;
    (void)tb_fmt_buffer(buffer, capacity, "Michael Long");
    return true;
}

static tb_vcs_registry *fake_registry(void)
{
    tb_vcs_registry *const registry = tb_vcs_registry_create();
    const tb_vcs_backend git = {.name = "git",
                                .summary = "git",
                                .metadata_directory = ".git",
                                .ignore_file = ".gitignore",
                                .version = 1,
                                .available = fake_available,
                                .install_hint = "Install git.",
                                .inside_repository = fake_inside,
                                .create_repository = fake_create,
                                .user_name = fake_user_name};
    tb_vcs_register(registry, &git);
    return registry;
}

/* -------------------------------------------------------------------------
 * A run of `badger new` in a temporary directory.
 * ------------------------------------------------------------------------- */

typedef struct run
{
    capture output;
    capture error;
    char workspace[TEST_PATH_CAPACITY];
    int status;
} run;

static void remove_tree(const char *path)
{
    tb_directory directory = {0};
    char name[TEST_PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_fs_info info = TB_ZERO;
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

static bool exists_in(const run *result, const char *name)
{
    char path[TEST_PATH_CAPACITY] = {0};
    tb_fs_info info = TB_ZERO;
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", result->workspace, name);
    return tb_fs_query(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, &info) == TB_FS_OK;
}

static bool said(const capture *text, const char *expected)
{
    return tb_str_find(text->text, 0, TB_STR_END, expected) != TB_STR_NOT_FOUND;
}

/* Runs `badger new` with its arguments, the answers, a person at the
 * terminal or not, and git as `git` has it, in a new temporary directory,
 * which the caller removes. */
static void run_new_with_git(run *result, const char *const *arguments, size_t argument_count,
                             const char *const *answers, size_t answer_count, bool interactive,
                             fake_git git)
{
    char previous[TEST_PATH_CAPACITY] = {0};
    const char *line[32] = {"badger", "new"};
    script played = {answers, answer_count, 0};
    tb_vcs_registry *const registry = fake_registry();
    tb_command_registry *const commands = tb_command_registry_create();
    const tb_command create = {.name = "new",
                               .summary = "Create a project.",
                               .run = tb_host_command_new,
                               .context = registry,
                               .version = 1};
    const tb_command_program program = {.name = "badger"};
    const tb_command_io io = {.output = capture_write,
                              .output_context = &result->output,
                              .error = capture_write,
                              .error_context = &result->error,
                              .read_line = script_read,
                              .input_context = &played,
                              .interactive = interactive};

    memset(result, 0, sizeof(*result));
    TB_TEST_REQUIRE_UINT(argument_count + 2u, <=, 32u);
    for (size_t index = 0; index < argument_count; index++)
    {
        line[index + 2u] = arguments[index];
    }
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, result->workspace,
                                              sizeof(result->workspace)),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(previous, sizeof(previous)), >, 0);
    TB_TEST_REQUIRE(tb_process_set_current_directory(result->workspace));
    (void)tb_command_register(commands, &create);
    git_behavior = git;
    git_behavior.created_repositories = 0;
    result->status = tb_command_main(commands, &program, argument_count + 2u, line, &io);
    TB_TEST_EXPECT(tb_process_set_current_directory(previous));
    tb_command_registry_destroy(commands);
    tb_vcs_registry_destroy(registry);
}

/* As run_new_with_git(), with a git that is found and works. */
static void run_new(run *result, const char *const *arguments, size_t argument_count,
                    const char *const *answers, size_t answer_count, bool interactive)
{
    const fake_git working = {0};
    run_new_with_git(result, arguments, argument_count, answers, answer_count, interactive,
                     working);
}

/* -------------------------------------------------------------------------
 * With a person at the terminal.
 * ------------------------------------------------------------------------- */

TB_TEST(host_new, enter_accepts_each_default_and_the_summary_shows_every_value)
{
    /* docs/badger-new.md's first session: a name and a description typed,
     * every other question answered with Enter. */
    static const char *const answers[] = {
        "Weather Report", "", "", "", "Prints today's forecast for a city", "", "", ""};
    run result;

    run_new(&result, NULL, 0, answers, TB_TEST_COUNT_OF(answers), true);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(said(&result.output, "Let's create a badger project.\n"));
    TB_TEST_EXPECT(said(&result.output, "Name\n  The name people see. The program's file name is "
                                        "made from it.\n\n  My Game \xe2\x80\xba "));
    TB_TEST_EXPECT(
        said(&result.output, "    \xe2\x97\x8b tool           a command-line program\n"));
    TB_TEST_EXPECT(said(&result.output, "    \xe2\x97\x8f app            a game or a multi-media "
                                        "application\n"));
    TB_TEST_EXPECT(
        said(&result.output, "    \xe2\x97\x8f c              built by your C compiler\n"));
    TB_TEST_EXPECT(
        said(&result.output, "    \xe2\x97\x8b cpp            C++, built by your C++ compiler\n"));
    TB_TEST_EXPECT(said(&result.output, "    \xe2\x97\x8b library        Ruby code other projects "
                                        "require    later\n"));
    TB_TEST_EXPECT(said(&result.output, "\n  0.1.0 \xe2\x80\xba "));
    TB_TEST_EXPECT(said(&result.output, "\n  Michael Long \xe2\x80\xba "));
    TB_TEST_EXPECT(said(&result.output, "    \xe2\x97\x8f MIT           \n"));
    TB_TEST_EXPECT(said(&result.output, "  Weather-Report\n  A game or a multi-media application, "
                                        "in ./Weather-Report\n"));
    TB_TEST_EXPECT(said(&result.output, "  Name             Weather Report\n"));
    TB_TEST_EXPECT(said(&result.output, "  Program          Weather-Report\n"));
    TB_TEST_EXPECT(said(&result.output, "(the program: Weather-Report.exe on Windows)"));
    TB_TEST_EXPECT(said(&result.output, "  Copyright        Copyright "));
    TB_TEST_EXPECT(said(&result.output, "  Identifier       "
                                        "io.github.michaellong.weather-report\n"));
    TB_TEST_EXPECT(said(&result.output, "  Module           "
                                        "github.com/michaellong/weather-report\n"));
    TB_TEST_EXPECT(said(&result.output, "  Directory        ./Weather-Report\n"));
    TB_TEST_EXPECT(said(&result.output, "  Version control  git\n"));
    TB_TEST_EXPECT(said(&result.output, "  Create this project?\n"
                                        "    Accept    Revise    Cancel\n"));
    TB_TEST_EXPECT(said(&result.output, "Created app `Weather-Report` in ./Weather-Report\n"));
    TB_TEST_EXPECT(said(&result.output,
                        "  To make the same project without questions:\n"
                        "    badger new --name \"Weather Report\" --description \"Prints "
                        "today's forecast for a city\" --yes\n"));
    TB_TEST_EXPECT(said(&result.output, "Next:\n  cd Weather-Report\n  badger run"));
    TB_TEST_EXPECT_UINT(result.error.length, ==, 0);
    TB_TEST_EXPECT(exists_in(&result, "Weather-Report/project.json"));
    TB_TEST_EXPECT(exists_in(&result, "Weather-Report/src/main.c"));
    TB_TEST_EXPECT(exists_in(&result, "Weather-Report/src/player/player_test.c"));
    TB_TEST_EXPECT(exists_in(&result, "Weather-Report/data/player.png"));
    TB_TEST_EXPECT(exists_in(&result, "Weather-Report/.git"));
    TB_TEST_EXPECT_UINT(git_behavior.created_repositories, ==, 1);
    remove_tree(result.workspace);
}

TB_TEST(host_new, a_wrong_answer_says_why_and_is_asked_again)
{
    static const char *const answers[] = {
        "3D Viewer", "con", "Weather Report", "", "", "1.0", "", "", "", "GPL", "", ""};
    run result;

    run_new(&result, NULL, 0, answers, TB_TEST_COUNT_OF(answers), true);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(said(&result.output, "  \xe2\x9c\x97 A name must start with a letter. Try "
                                        "\"Viewer 3D\".\n"));
    TB_TEST_EXPECT(said(&result.output, "  \xe2\x9c\x97 \"con\" is reserved by Windows and can't "
                                        "be a program's name. Try \"Con Tool\".\n"));
    TB_TEST_EXPECT(said(&result.output, "  \xe2\x9c\x97 \"1.0\" is not a semantic version. Use "
                                        "MAJOR.MINOR.PATCH, such as 1.0.0.\n"));
    TB_TEST_EXPECT(said(&result.output, "  \xe2\x9c\x97 \"GPL\" is not an SPDX license "
                                        "identifier. Did you mean GPL-3.0-only or "
                                        "GPL-3.0-or-later?\n"));
    TB_TEST_EXPECT(exists_in(&result, "Weather-Report/project.json"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, edit_changes_a_derived_value_before_anything_is_written)
{
    static const char *const answers[] = {"Weather Report",
                                          "",
                                          "",
                                          "",
                                          "",
                                          "",
                                          "",
                                          "edit",
                                          "--module",
                                          "github.com/bluesentinelsec/weather",
                                          ""};
    run result;
    tb_fs_buffer manifest = {0};
    char path[TEST_PATH_CAPACITY] = {0};

    run_new(&result, NULL, 0, answers, TB_TEST_COUNT_OF(answers), true);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(said(&result.output, "Revise\n\n  Name\n  Type\n  Language\n"));
    TB_TEST_EXPECT(said(&result.output, "  Module path\n"));
    TB_TEST_EXPECT(said(&result.output, "Module path\n  Where the package is fetched from.\n\n  "
                                        "github.com/michaellong/weather-report \xe2\x80\xba "));
    (void)tb_fmt_buffer(path, sizeof(path), "%s/Weather-Report/project.json", result.workspace);
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, NULL,
                                         65536, &manifest),
                         ==, TB_FS_OK);
    TB_TEST_EXPECT(tb_str_find((const char *)manifest.data, 0, TB_STR_END,
                               "\"module\": \"github.com/bluesentinelsec/weather\"") !=
                   TB_STR_NOT_FOUND);
    tb_fs_buffer_free(&manifest);
    remove_tree(result.workspace);
}

TB_TEST(host_new, no_at_the_summary_cancels_and_leaves_nothing)
{
    static const char *const answers[] = {"", "", "", "", "", "", "", "n"};
    run result;

    run_new(&result, NULL, 0, answers, TB_TEST_COUNT_OF(answers), true);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_FAILURE);
    TB_TEST_EXPECT(said(&result.output, "Cancelled. Nothing was created.\n"));
    TB_TEST_EXPECT(!exists_in(&result, "My-Game"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, input_that_ends_cancels_and_leaves_nothing)
{
    /* Ctrl+D, or Ctrl+Z on Windows, at a question. */
    static const char *const answers[] = {"Weather Report", ""};
    run result;

    run_new(&result, NULL, 0, answers, TB_TEST_COUNT_OF(answers), true);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_FAILURE);
    TB_TEST_EXPECT(said(&result.output, "Cancelled. Nothing was created.\n"));
    TB_TEST_EXPECT(!exists_in(&result, "Weather-Report"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, flags_given_are_not_asked_for)
{
    static const char *const arguments[] = {"--name", "Weather Report", "--license", "Apache-2.0"};
    static const char *const answers[] = {"", "", "", "", "", ""};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), answers, TB_TEST_COUNT_OF(answers),
            true);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(!said(&result.output, "The name people see."));
    TB_TEST_EXPECT(!said(&result.output, "The SPDX license."));
    TB_TEST_EXPECT(said(&result.output, "  License          Apache-2.0\n"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, yes_asks_nothing_even_at_a_terminal)
{
    static const char *const arguments[] = {"--name", "Weather Report", "--yes"};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), NULL, 0, true);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==,
                          "Created app `Weather-Report` in ./Weather-Report\n");
    remove_tree(result.workspace);
}

/* -------------------------------------------------------------------------
 * Without a person: flags and defaults only.
 * ------------------------------------------------------------------------- */

TB_TEST(host_new, without_a_terminal_every_default_is_taken)
{
    run result;

    run_new(&result, NULL, 0, NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==, "Created app `My-Game` in ./My-Game\n");
    TB_TEST_EXPECT(exists_in(&result, "My-Game/project.json"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, a_tool_in_ruby_is_followed_by_the_commands_that_run_it)
{
    static const char *const arguments[] = {"--language", "ruby", "--name", "Weather Report"};
    static const char *const answers[] = {"", "", "", "", "", ""};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), answers, TB_TEST_COUNT_OF(answers),
            true);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(said(&result.output, "Created tool `Weather-Report` in ./Weather-Report\n"));
    TB_TEST_EXPECT(said(&result.output, "Next:\n  cd Weather-Report\n  badger run --args Seattle"));
    TB_TEST_EXPECT(exists_in(&result, "Weather-Report/lib/greeting.rb"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, every_flag_is_taken)
{
    static const char *const arguments[] = {"--type",
                                            "tool",
                                            "--name",
                                            "Weather Report",
                                            "--version",
                                            "1.2.3",
                                            "--description",
                                            "Forecasts",
                                            "--publisher",
                                            "bluesentinelsec",
                                            "--license",
                                            "Apache-2.0",
                                            "--module=github.com/bluesentinelsec/weather-report",
                                            "--directory",
                                            "tools/weather",
                                            "--binary",
                                            "weather",
                                            "--copyright",
                                            "Copyright 2026 bluesentinelsec",
                                            "--id",
                                            "io.github.bluesentinelsec.weather",
                                            "--vcs",
                                            "none"};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==, "Created tool `weather` in tools/weather\n");
    TB_TEST_EXPECT(exists_in(&result, "tools/weather/project.json"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, a_value_that_breaks_its_rule_is_a_usage_error)
{
    static const char *const arguments[] = {"--name", "Weather Report", "--version", "1.0"};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_STRING(result.error.text, ==,
                          "error: --version \"1.0\" is not a semantic version. Use "
                          "MAJOR.MINOR.PATCH, such as 1.0.0.\n");
    TB_TEST_EXPECT(!exists_in(&result, "Weather-Report"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, a_flag_given_twice_is_a_usage_error)
{
    static const char *const arguments[] = {"--name", "A", "--name=B"};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_STRING(result.error.text, ==,
                          "error: --name is given more than once; give each flag once.\n");
    remove_tree(result.workspace);
}

TB_TEST(host_new, a_dry_run_shows_what_would_be_made)
{
    static const char *const arguments[] = {"--name", "Weather Report", "--language",
                                            "ruby",   "--yes",          "--dry-run"};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==,
                          "Would create tool `Weather-Report` in ./Weather-Report:\n"
                          "  project.json\n"
                          "  README.md\n"
                          "  LICENSE\n"
                          "  .gitignore\n"
                          "  .gitattributes\n"
                          "  main.rb\n"
                          "  internal/cli/app.rb\n"
                          "  internal/cli/app_test.rb\n"
                          "  lib/greeting.rb\n"
                          "  lib/greeting_test.rb\n"
                          "and run `git init`.\n");
    TB_TEST_EXPECT(!exists_in(&result, "Weather-Report"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, no_scaffold_leaves_the_examples_out)
{
    static const char *const dry[] = {"--name", "Weather Report", "--type",
                                      "tool",   "--no-scaffold",  "--dry-run"};
    static const char *const made[] = {"--name", "Weather Report", "--no-scaffold"};
    run result;

    run_new(&result, dry, TB_TEST_COUNT_OF(dry), NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==,
                          "Would create tool `Weather-Report` in ./Weather-Report, without the "
                          "examples (--no-scaffold):\n"
                          "  project.json\n"
                          "  CMakeLists.txt\n"
                          "  cmake/badger.cmake\n"
                          "  README.md\n"
                          "  LICENSE\n"
                          "  .gitignore\n"
                          "  .gitattributes\n"
                          "  src/main.c\n"
                          "  src/project_test.c\n"
                          "and run `git init`.\n");
    remove_tree(result.workspace);

    run_new(&result, made, TB_TEST_COUNT_OF(made), NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(exists_in(&result, "Weather-Report/src/game.c"));
    TB_TEST_EXPECT(exists_in(&result, "Weather-Report/src/game_test.c"));
    TB_TEST_EXPECT(!exists_in(&result, "Weather-Report/src/player"));
    TB_TEST_EXPECT(!exists_in(&result, "Weather-Report/data"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, quiet_says_nothing_and_none_makes_no_repository)
{
    static const char *const arguments[] = {"--quiet", "--vcs", "none"};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_UINT(result.output.length, ==, 0);
    TB_TEST_EXPECT(exists_in(&result, "My-Game/project.json"));
    TB_TEST_EXPECT(!exists_in(&result, "My-Game/.git"));
    TB_TEST_EXPECT_UINT(git_behavior.created_repositories, ==, 0);
    remove_tree(result.workspace);
}

/* -------------------------------------------------------------------------
 * Version control: git missing, failing, or a repository around the project.
 * ------------------------------------------------------------------------- */

/* The warning `badger new` gives when git is not found and --vcs was not given. */
#define TEST_GIT_MISSING                                                                           \
    "warning: git was not found, so the project has no repository. Once git is installed, run "    \
    "`git init` in the project. Install git.\n"

TB_TEST(host_new, without_git_the_project_is_made_with_a_warning)
{
    const fake_git missing = {.missing = true};
    run result;

    /* Most projects want a repository: its absence is said, on standard
     * error, with what to do, and the project is still made. */
    run_new_with_git(&result, NULL, 0, NULL, 0, false, missing);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==, "Created app `My-Game` in ./My-Game\n");
    TB_TEST_EXPECT_STRING(result.error.text, ==, TEST_GIT_MISSING);
    TB_TEST_EXPECT(exists_in(&result, "My-Game/project.json"));
    TB_TEST_EXPECT(exists_in(&result, "My-Game/.gitignore"));
    TB_TEST_EXPECT(!exists_in(&result, "My-Game/.git"));
    TB_TEST_EXPECT_UINT(git_behavior.created_repositories, ==, 0);
    remove_tree(result.workspace);
}

TB_TEST(host_new, without_git_quiet_still_warns_and_a_dry_run_warns_too)
{
    static const char *const quiet[] = {"--quiet"};
    static const char *const dry[] = {"--dry-run"};
    const fake_git missing = {.missing = true};
    run result;

    /* --quiet silences what was made, not what needs fixing. */
    run_new_with_git(&result, quiet, TB_TEST_COUNT_OF(quiet), NULL, 0, false, missing);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_UINT(result.output.length, ==, 0);
    TB_TEST_EXPECT_STRING(result.error.text, ==, TEST_GIT_MISSING);
    remove_tree(result.workspace);

    /* A dry run says what would happen: no `git init`, and why. */
    run_new_with_git(&result, dry, TB_TEST_COUNT_OF(dry), NULL, 0, false, missing);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(!said(&result.output, "git init`.\n"));
    TB_TEST_EXPECT_STRING(result.error.text, ==, TEST_GIT_MISSING);
    TB_TEST_EXPECT(!exists_in(&result, "My-Game"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, without_git_the_summary_flags_it)
{
    static const char *const answers[] = {"", "", "", "", "", "", "", ""};
    const fake_git missing = {.missing = true};
    run result;

    run_new_with_git(&result, NULL, 0, answers, TB_TEST_COUNT_OF(answers), true, missing);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(said(&result.output, "  Version control  none\n"));
    TB_TEST_EXPECT(said(&result.output, "(warning: git was not found)"));
    TB_TEST_EXPECT_STRING(result.error.text, ==, TEST_GIT_MISSING);
    TB_TEST_EXPECT(exists_in(&result, "My-Game/project.json"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, asking_for_git_without_it_is_an_error_and_makes_nothing)
{
    static const char *const arguments[] = {"--vcs", "git"};
    const fake_git missing = {.missing = true};
    run result;

    /* Asked for by name, a repository is not optional: nothing is made. */
    run_new_with_git(&result, arguments, TB_TEST_COUNT_OF(arguments), NULL, 0, false, missing);
    TB_TEST_EXPECT_INT(result.status, ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_STRING(result.error.text, ==,
                          "error: --vcs \"git\": git was not found. Install git.\n");
    TB_TEST_EXPECT_UINT(result.output.length, ==, 0);
    TB_TEST_EXPECT(!exists_in(&result, "My-Game"));
    remove_tree(result.workspace);
}

TB_TEST(host_new, inside_a_repository_one_line_says_none_was_made)
{
    const fake_git inside = {.inside = true};
    run result;

    run_new_with_git(&result, NULL, 0, NULL, 0, false, inside);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==,
                          "Created app `My-Game` in ./My-Game\n"
                          "No git repository is made: the project is inside one already.\n");
    TB_TEST_EXPECT_UINT(result.error.length, ==, 0);
    TB_TEST_EXPECT(!exists_in(&result, "My-Game/.git"));
    TB_TEST_EXPECT_UINT(git_behavior.created_repositories, ==, 0);
    remove_tree(result.workspace);
}

TB_TEST(host_new, a_failed_git_init_warns_and_keeps_the_project)
{
    const fake_git failing = {.fails = true};
    run result;

    /* git's own reason, as a warning; the project stands without the
     * half-made repository, and the run succeeds. */
    run_new_with_git(&result, NULL, 0, NULL, 0, false, failing);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==, "Created app `My-Game` in ./My-Game\n");
    TB_TEST_EXPECT_STRING(result.error.text, ==,
                          "warning: git init failed: fatal: no room\n"
                          "  The project was made without a repository; run `git init` in it "
                          "to make one.\n");
    TB_TEST_EXPECT_UINT(git_behavior.created_repositories, ==, 1);
    TB_TEST_EXPECT(exists_in(&result, "My-Game/project.json"));
    TB_TEST_EXPECT(!exists_in(&result, "My-Game/.git"));
    remove_tree(result.workspace);
}

/* -------------------------------------------------------------------------
 * Color. `badger new --color` is badger's own --color, so it sets the
 * process's choice too; each test puts it back.
 * ------------------------------------------------------------------------- */

TB_TEST(host_new, color_always_colors_the_success_and_the_error)
{
    static const char *const made[] = {"--color", "always"};
    static const char *const wrong[] = {"--color=always", "--name", "Weather Report", "--version",
                                        "1.0"};
    run result;

    run_new(&result, made, TB_TEST_COUNT_OF(made), NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.output.text, ==,
                          "\x1b[32mCreated\x1b[0m app `My-Game` in ./My-Game\n");
    TB_TEST_EXPECT_UINT(tb_color_get_when(), ==, TB_COLOR_ALWAYS);
    remove_tree(result.workspace);

    run_new(&result, wrong, TB_TEST_COUNT_OF(wrong), NULL, 0, false);
    TB_TEST_EXPECT_INT(result.status, ==, TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT_STRING(result.error.text, ==,
                          "\x1b[1;31merror:\x1b[0m --version \"1.0\" is not a semantic version. "
                          "Use MAJOR.MINOR.PATCH, such as 1.0.0.\n");
    remove_tree(result.workspace);
    tb_color_set_when(TB_COLOR_AUTO);
}

/* At a terminal: a refused answer's mark red, the summary's name bold, and
 * its asides dim. */
TB_TEST(host_new, color_always_colors_the_questions_and_the_summary)
{
    static const char *const arguments[] = {"--color", "always", "--name", "Weather Report"};
    static const char *const answers[] = {"", "", "1.0", "", "", "", "", "n"};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), answers, TB_TEST_COUNT_OF(answers),
            true);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_FAILURE);
    TB_TEST_EXPECT(said(&result.output, "  \x1b[1;31m\xe2\x9c\x97\x1b[0m \"1.0\" is not a "
                                        "semantic version."));
    TB_TEST_EXPECT(said(&result.output, "  \x1b[1mWeather-Report\x1b[0m\n"));
    TB_TEST_EXPECT(said(&result.output, "\x1b[2m(the program: Weather-Report.exe on "
                                        "Windows)\x1b[0m\n"));
    remove_tree(result.workspace);
    tb_color_set_when(TB_COLOR_AUTO);
}

/* The warning that git is missing: warning: yellow on standard error, and
 * the summary's note yellow. */
TB_TEST(host_new, color_always_colors_the_warnings)
{
    static const char *const arguments[] = {"--color", "always"};
    static const char *const answers[] = {"", "", "", "", "", "", "", ""};
    const fake_git missing = {.missing = true};
    run result;

    run_new_with_git(&result, arguments, TB_TEST_COUNT_OF(arguments), answers,
                     TB_TEST_COUNT_OF(answers), true, missing);
    TB_TEST_EXPECT_INT(result.status, ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(result.error.text, ==,
                          "\x1b[1;33mwarning:\x1b[0m git was not found, so the project has no "
                          "repository. Once git is installed, run `git init` in the project. "
                          "Install git.\n");
    TB_TEST_EXPECT(said(&result.output, "\x1b[1;33m(warning: git was not found)\x1b[0m\n"));
    remove_tree(result.workspace);
    tb_color_set_when(TB_COLOR_AUTO);
}

TB_TEST(host_new, color_never_writes_no_escapes)
{
    static const char *const arguments[] = {"--color", "never", "--name", "A", "--name=B"};
    static const char *const made[] = {"--color", "never"};
    run result;

    run_new(&result, arguments, TB_TEST_COUNT_OF(arguments), NULL, 0, false);
    TB_TEST_EXPECT(!said(&result.error, "\x1b"));
    remove_tree(result.workspace);
    run_new(&result, made, TB_TEST_COUNT_OF(made), NULL, 0, false);
    TB_TEST_EXPECT_STRING(result.output.text, ==, "Created app `My-Game` in ./My-Game\n");
    TB_TEST_EXPECT_UINT(tb_color_get_when(), ==, TB_COLOR_NEVER);
    remove_tree(result.workspace);
    tb_color_set_when(TB_COLOR_AUTO);
}
