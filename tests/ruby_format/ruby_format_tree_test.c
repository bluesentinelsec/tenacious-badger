/* badger/ruby_format.h over a tree: which files the format applies to, a
 * project formatted and checked as gofmt -l and -w do, and the unified
 * diffs gofmt -d prints. Each case builds its project in a temporary
 * directory, and removes it. */
#include "badger/test.h"

#include "badger/array.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/ruby_format.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* A temporary project: its root, and what was made in it, to remove. */
typedef struct tree_project
{
    char root[4096];
    tb_array *made; /* char *: full paths, files and directories, in order made */
} tree_project;

static char *tree_join(const char *first, const char *second)
{
    tb_path_view left = {first, tb_str_length(first)};
    tb_path_view right = {second, tb_str_length(second)};
    tb_path_result result = TB_PATH_OK;
    char *joined = tb_path_join_new(NULL, tb_fs_native_style(), left, right, &result);
    TB_TEST_REQUIRE(result == TB_PATH_OK);
    return joined;
}

static void tree_open(tree_project *project)
{
    TB_TEST_REQUIRE(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, project->root,
                                         sizeof(project->root)) == TB_FS_OK);
    project->made = TB_ARRAY_CREATE(NULL, char *);
}

/* Writes a file at a path relative to the root, with / between its parts,
 * making the directories it is in. */
static void tree_write(tree_project *project, const char *relative, const char *text)
{
    char *partial = tb_str_dup(NULL, relative);
    for (size_t at = 0; partial[at] != '\0'; at++)
    {
        if (partial[at] != '/')
        {
            continue;
        }
        partial[at] = '\0';
        char *directory = tree_join(project->root, partial);
        tb_path_view view = {directory, tb_str_length(directory)};
        if (tb_fs_make_directory(view) == TB_FS_OK)
        {
            tb_array_push(project->made, &directory);
        }
        else
        {
            tb_str_free(NULL, directory);
        }
        partial[at] = '/';
    }
    tb_str_free(NULL, partial);
    char *path = tree_join(project->root, relative);
    tb_path_view view = {path, tb_str_length(path)};
    TB_TEST_REQUIRE(tb_fs_write_file(view, text, tb_str_length(text)) == TB_FS_OK);
    tb_array_push(project->made, &path);
}

/* The text of a file of the project, which the caller frees with tb_str_free(). */
static char *tree_read(const tree_project *project, const char *relative)
{
    char *path = tree_join(project->root, relative);
    tb_path_view view = {path, tb_str_length(path)};
    tb_fs_buffer buffer = {0};
    TB_TEST_REQUIRE(tb_fs_read_file(view, NULL, 1 << 20, &buffer) == TB_FS_OK);
    char *text = tb_str_dup(NULL, (const char *)buffer.data);
    tb_fs_buffer_free(&buffer);
    tb_str_free(NULL, path);
    return text;
}

static void tree_close(tree_project *project)
{
    size_t count = tb_array_length(project->made);
    for (size_t index = count; index > 0; index--)
    {
        char *path = *TB_ARRAY_AT(project->made, char *, index - 1);
        (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
        tb_str_free(NULL, path);
    }
    tb_array_destroy(project->made);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){project->root, tb_str_length(project->root)});
}

static const tb_ruby_format_file *tree_find(const tb_ruby_format_report *report, const char *path)
{
    for (size_t index = 0; index < tb_ruby_format_report_count(report); index++)
    {
        const tb_ruby_format_file *file = tb_ruby_format_report_file(report, index);
        if (tb_str_equal(file->path, path))
        {
            return file;
        }
    }
    return NULL;
}

static const char formatted_ship[] =
    "class Ship\n  def fire(target)\n    return target\n  end\nend\n";
static const char unformatted_ship[] = "class Ship\ndef fire target\nreturn target\nend\nend\n";

/* ---------------------------------------------------------------------------
 * Which files the format applies to.
 * ------------------------------------------------------------------------- */

TB_TEST(ruby_format_tree, the_format_applies_to_ruby_files_and_their_tests)
{
    TB_TEST_EXPECT(tb_ruby_format_selects("main.rb"));
    TB_TEST_EXPECT(tb_ruby_format_selects("lib/cli/app.rb"));
    TB_TEST_EXPECT(tb_ruby_format_selects("lib/cli/app_test.rb"));
    TB_TEST_EXPECT(tb_ruby_format_selects("internal\\punctuation.rb"));
    /* An out/ below the root is the project's own directory, not its builds. */
    TB_TEST_EXPECT(tb_ruby_format_selects("lib/out/shape.rb"));
}

TB_TEST(ruby_format_tree, hidden_files_build_output_and_other_files_are_left_out)
{
    TB_TEST_EXPECT(!tb_ruby_format_selects("README.md"));
    TB_TEST_EXPECT(!tb_ruby_format_selects("project.json"));
    TB_TEST_EXPECT(!tb_ruby_format_selects("main.rbx"));
    TB_TEST_EXPECT(!tb_ruby_format_selects(".hidden.rb"));
    TB_TEST_EXPECT(!tb_ruby_format_selects(".badger/github.com/acme/geo/lib/geo.rb"));
    TB_TEST_EXPECT(!tb_ruby_format_selects(".git/hooks/x.rb"));
    TB_TEST_EXPECT(!tb_ruby_format_selects("lib/.cache/x.rb"));
    TB_TEST_EXPECT(!tb_ruby_format_selects("out/package/main.rb"));
    TB_TEST_EXPECT(!tb_ruby_format_selects("_scratch/try.rb"));
    TB_TEST_EXPECT(!tb_ruby_format_selects("lib/_old/x.rb"));
    /* A file may begin with _: only a directory is set aside. */
    TB_TEST_EXPECT(tb_ruby_format_selects("lib/_helpers.rb"));
}

/* ---------------------------------------------------------------------------
 * Trees.
 * ------------------------------------------------------------------------- */

TB_TEST(ruby_format_tree, a_check_lists_unformatted_files_and_changes_none)
{
    tree_project project = TB_ZERO;
    tree_open(&project);
    tree_write(&project, "main.rb", "def main(args)\n  return 0\nend\n");
    tree_write(&project, "lib/ship.rb", unformatted_ship);
    tree_write(&project, "lib/ship_test.rb", "x = 'a'\n");
    tree_write(&project, ".badger/cache.rb", unformatted_ship);
    tree_write(&project, "out/build.rb", unformatted_ship);
    tree_write(&project, "README.md", "# Not Ruby\n");

    tb_ruby_format_report *report = NULL;
    TB_TEST_EXPECT(tb_ruby_format_tree(project.root, NULL, &report) == TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_ruby_format_report_count(report), ==, 3);
    /* In order of path. */
    TB_TEST_EXPECT_STRING(tb_ruby_format_report_file(report, 0)->path, ==, "lib/ship.rb");
    TB_TEST_EXPECT_STRING(tb_ruby_format_report_file(report, 1)->path, ==, "lib/ship_test.rb");
    TB_TEST_EXPECT_STRING(tb_ruby_format_report_file(report, 2)->path, ==, "main.rb");
    const tb_ruby_format_file *ship = tree_find(report, "lib/ship.rb");
    TB_TEST_EXPECT(ship->changed && !ship->written && ship->io == TB_FS_OK);
    TB_TEST_EXPECT(ship->result == TB_RUBY_FORMAT_OK);
    TB_TEST_EXPECT(ship->diff_length > 0);
    TB_TEST_EXPECT(tb_str_find(ship->diff, 0, TB_STR_END, "+def fire(target)") == TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(ship->diff, 0, TB_STR_END, "+  def fire(target)") !=
                   TB_STR_NOT_FOUND);
    const tb_ruby_format_file *main_file = tree_find(report, "main.rb");
    TB_TEST_EXPECT(!main_file->changed && main_file->diff_length == 0);
    TB_TEST_EXPECT_STRING(main_file->diff, ==, "");
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_count(main_file->output), ==, 0);
    tb_ruby_format_report_destroy(report);

    char *text = tree_read(&project, "lib/ship.rb");
    TB_TEST_EXPECT_STRING(text, ==, unformatted_ship);
    tb_str_free(NULL, text);
    tree_close(&project);
}

TB_TEST(ruby_format_tree, writing_formats_each_changed_file_in_place)
{
    tree_project project = TB_ZERO;
    tree_open(&project);
    tree_write(&project, "lib/ship.rb", unformatted_ship);
    tree_write(&project, "lib/ship_test.rb", "x = 'a'\n");
    tb_ruby_format_tree_options options = {0};
    options.write = true;
    tb_ruby_format_report *report = NULL;
    TB_TEST_EXPECT(tb_ruby_format_tree(project.root, &options, &report) == TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_ruby_format_report_count(report), ==, 2);
    TB_TEST_EXPECT(tree_find(report, "lib/ship.rb")->written);
    TB_TEST_EXPECT(tree_find(report, "lib/ship_test.rb")->written);
    tb_ruby_format_report_destroy(report);

    char *text = tree_read(&project, "lib/ship.rb");
    TB_TEST_EXPECT_STRING(text, ==, formatted_ship);
    tb_str_free(NULL, text);
    text = tree_read(&project, "lib/ship_test.rb");
    TB_TEST_EXPECT_STRING(text, ==, "x = \"a\"\n");
    tb_str_free(NULL, text);

    /* Formatted, the tree has nothing left to change. */
    TB_TEST_EXPECT(tb_ruby_format_tree(project.root, &options, &report) == TB_FS_OK);
    for (size_t index = 0; index < tb_ruby_format_report_count(report); index++)
    {
        const tb_ruby_format_file *file = tb_ruby_format_report_file(report, index);
        TB_TEST_EXPECT(!file->changed && !file->written);
    }
    tb_ruby_format_report_destroy(report);
    tree_close(&project);
}

TB_TEST(ruby_format_tree, a_file_the_formatter_refuses_is_reported_and_left_as_it_is)
{
    tree_project project = TB_ZERO;
    tree_open(&project);
    tree_write(&project, "broken.rb", "def broken\n  x = (1 +\nend\n");
    tb_ruby_format_tree_options options = {0};
    options.write = true;
    tb_ruby_format_report *report = NULL;
    TB_TEST_EXPECT(tb_ruby_format_tree(project.root, &options, &report) == TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_ruby_format_report_count(report), ==, 1);
    const tb_ruby_format_file *file = tb_ruby_format_report_file(report, 0);
    TB_TEST_EXPECT(file->result == TB_RUBY_FORMAT_SYNTAX_ERROR);
    TB_TEST_EXPECT(!file->changed && !file->written);
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_count(file->output), ==, 1);
    TB_TEST_EXPECT_STRING(tb_ruby_format_diagnostic_at(file->output, 0)->file, ==, "broken.rb");
    tb_ruby_format_report_destroy(report);
    tree_close(&project);
}

TB_TEST(ruby_format_tree, excluded_paths_are_left_out)
{
    tree_project project = TB_ZERO;
    tree_open(&project);
    tree_write(&project, "lib/ship.rb", unformatted_ship);
    tree_write(&project, "vendor/geo/geo.rb", unformatted_ship);
    tree_write(&project, "vendor_notes.rb", formatted_ship);
    static const char *const excluded[] = {"vendor/"};
    tb_ruby_format_tree_options options = {0};
    options.exclude = excluded;
    options.exclude_count = 1;
    tb_ruby_format_report *report = NULL;
    TB_TEST_EXPECT(tb_ruby_format_tree(project.root, &options, &report) == TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_ruby_format_report_count(report), ==, 2);
    TB_TEST_EXPECT(tree_find(report, "lib/ship.rb") != NULL);
    /* A path is excluded with what is under it, not with what shares its name's start. */
    TB_TEST_EXPECT(tree_find(report, "vendor_notes.rb") != NULL);
    tb_ruby_format_report_destroy(report);
    tree_close(&project);
}

TB_TEST(ruby_format_tree, a_root_that_is_a_file_is_formatted_alone)
{
    tree_project project = TB_ZERO;
    tree_open(&project);
    tree_write(&project, "script.txt", "x = 'a'\n");
    char *path = tree_join(project.root, "script.txt");
    tb_ruby_format_report *report = NULL;
    TB_TEST_EXPECT(tb_ruby_format_tree(path, NULL, &report) == TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_ruby_format_report_count(report), ==, 1);
    TB_TEST_EXPECT_STRING(tb_ruby_format_report_file(report, 0)->path, ==, path);
    TB_TEST_EXPECT(tb_ruby_format_report_file(report, 0)->changed);
    tb_ruby_format_report_destroy(report);
    tb_str_free(NULL, path);
    tree_close(&project);
}

TB_TEST(ruby_format_tree, a_missing_root_is_reported)
{
    tree_project project = TB_ZERO;
    tree_open(&project);
    char *path = tree_join(project.root, "missing");
    tb_ruby_format_report *report = NULL;
    TB_TEST_EXPECT(tb_ruby_format_tree(path, NULL, &report) == TB_FS_NOT_FOUND);
    TB_TEST_REQUIRE_POINTER(report, !=, NULL);
    TB_TEST_EXPECT_UINT(tb_ruby_format_report_count(report), ==, 0);
    tb_ruby_format_report_destroy(report);
    tb_ruby_format_report_destroy(NULL);
    tb_str_free(NULL, path);
    tree_close(&project);
}

/* ---------------------------------------------------------------------------
 * Diffs.
 * ------------------------------------------------------------------------- */

static void expect_diff(const char *before, const char *after, const char *expected)
{
    size_t length = 0;
    char *diff = tb_ruby_format_diff("a.rb", before, tb_str_length(before), after,
                                     tb_str_length(after), &length);
    TB_TEST_EXPECT_UINT(length, ==, tb_str_length(diff));
    if (!tb_str_equal(diff, expected))
    {
        TB_TEST_FAIL("diff of\n%s\nand\n%s\nis\n%s\nexpected\n%s", before, after, diff, expected);
    }
    tb_free(diff);
}

TB_TEST(ruby_format_tree, equal_texts_have_an_empty_diff)
{
    expect_diff("a\nb\n", "a\nb\n", "");
    expect_diff("", "", "");
}

TB_TEST(ruby_format_tree, a_diff_shows_each_change_with_three_lines_of_context)
{
    expect_diff("1\n2\n3\n4\n5\n6\n7\n8\n", "1\n2\n3\n4\nfour\n6\n7\n8\n",
                "--- a/a.rb\n+++ b/a.rb\n@@ -2,7 +2,7 @@\n 2\n 3\n 4\n-5\n+four\n 6\n 7\n 8\n");
    /* Changes far apart are hunks of their own. */
    expect_diff("a\n1\n2\n3\n4\n5\n6\n7\n8\nb\n", "A\n1\n2\n3\n4\n5\n6\n7\n8\nB\n",
                "--- a/a.rb\n+++ b/a.rb\n@@ -1,4 +1,4 @@\n-a\n+A\n 1\n 2\n 3\n"
                "@@ -7,4 +7,4 @@\n 6\n 7\n 8\n-b\n+B\n");
}

TB_TEST(ruby_format_tree, a_diff_adds_and_removes_whole_texts)
{
    expect_diff("", "a\n", "--- a/a.rb\n+++ b/a.rb\n@@ -0,0 +1 @@\n+a\n");
    expect_diff("a\nb\n", "", "--- a/a.rb\n+++ b/a.rb\n@@ -1,2 +0,0 @@\n-a\n-b\n");
    expect_diff("x\n", "x\ny\n", "--- a/a.rb\n+++ b/a.rb\n@@ -1 +1,2 @@\n x\n+y\n");
}

TB_TEST(ruby_format_tree, a_diff_marks_a_last_line_without_its_newline)
{
    expect_diff(
        "a\nb", "a\nb\n",
        "--- a/a.rb\n+++ b/a.rb\n@@ -1,2 +1,2 @@\n a\n-b\n\\ No newline at end of file\n+b\n");
}

TB_TEST(ruby_format_tree, a_diff_of_texts_with_nothing_in_common_is_correct)
{
    /* Past the search's limit of differences, the middle is one change:
     * every line of the first text is removed, every one of the second added. */
    tb_array *before = TB_ARRAY_CREATE(NULL, char);
    tb_array *after = TB_ARRAY_CREATE(NULL, char);
    for (size_t line = 0; line < 3000; line++)
    {
        char text[32] = {0};
        size_t length = tb_fmt_buffer(text, sizeof(text), "old %zu\n", line);
        tb_array_append(before, text, length);
        length = tb_fmt_buffer(text, sizeof(text), "new %zu\n", line);
        tb_array_append(after, text, length);
    }
    size_t length = 0;
    char *diff =
        tb_ruby_format_diff("a.rb", (const char *)tb_array_data(before), tb_array_length(before),
                            (const char *)tb_array_data(after), tb_array_length(after), &length);
    TB_TEST_EXPECT(tb_str_find(diff, 0, TB_STR_END, "@@ -1,3000 +1,3000 @@\n") != TB_STR_NOT_FOUND);
    size_t removed = 0;
    size_t added = 0;
    for (size_t at = 0; at + 1 < length; at++)
    {
        if (diff[at] == '\n')
        {
            removed += diff[at + 1] == '-' ? 1u : 0u;
            added += diff[at + 1] == '+' ? 1u : 0u;
        }
    }
    /* The header's --- and +++ lines count as one of each. */
    TB_TEST_EXPECT_UINT(removed, ==, 3000);
    TB_TEST_EXPECT_UINT(added, ==, 3001);
    tb_free(diff);
    tb_array_destroy(after);
    tb_array_destroy(before);
}
