/* The project's Ruby, held to AGENTS.md's "Ruby style" by the runtime's
 * formatter (badger/ruby_format.h), as `badger format --check` holds a
 * project: every .rb file the project owns is formatted and breaks no rule,
 * and so is every ```ruby block of its Markdown and every @code{.rb} block
 * of its public headers' documentation, each block a source of its own
 * whose lines map back to the document's.
 *
 * Out of scope, each for its reason: src/mruby, mruby's own Ruby, which the
 * engine carries as upstream wrote it; tests/data/mruby, the tests of
 * mruby's language support, which exist to prove the very forms the style
 * rules out; and tests/data/script/game/broken.rb, which tests what the
 * engine makes of a script that does not parse. The formatter's own tests
 * hold the first two to its promises.
 *
 * TB_RUBY_STYLE_ROOT is the source tree, and TB_RUBY_STYLE_BUILD the build
 * tree, which is left out when it is inside the source tree. */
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

#ifndef TB_RUBY_STYLE_ROOT
#error "TB_RUBY_STYLE_ROOT names the source tree"
#endif
#ifndef TB_RUBY_STYLE_BUILD
#error "TB_RUBY_STYLE_BUILD names the build tree"
#endif

/* The largest document read: far past any the project holds. */
#define STYLE_MAX_DOCUMENT_BYTES ((size_t)16 * 1024 * 1024)

static const char *const style_out_of_scope[] = {"src/mruby", "tests/data/mruby",
                                                 "tests/data/script/game/broken.rb"};

/* The build tree's path relative to the source tree, with /, or "" when it
 * is elsewhere. The caller frees it with tb_str_free(). */
static char *style_build_inside_root(void)
{
    const char *root = TB_RUBY_STYLE_ROOT;
    const char *build = TB_RUBY_STYLE_BUILD;
    size_t length = tb_str_length(root);
    bool inside = tb_str_length(build) > length + 1 && memcmp(build, root, length) == 0 &&
                  (build[length] == '/' || build[length] == '\\');
    char *relative = tb_str_dup(NULL, inside ? build + length + 1 : "");
    for (size_t at = 0; relative[at] != '\0'; at++)
    {
        relative[at] = relative[at] == '\\' ? '/' : relative[at];
    }
    return relative;
}

static bool style_is_out_of_scope(const char *relative, const char *build)
{
    for (size_t index = 0; index < TB_TEST_COUNT_OF(style_out_of_scope); index++)
    {
        size_t length = tb_str_length(style_out_of_scope[index]);
        if (tb_str_starts_with(relative, style_out_of_scope[index]) &&
            (relative[length] == '\0' || relative[length] == '/'))
        {
            return true;
        }
    }
    size_t build_length = tb_str_length(build);
    return build_length > 0 && tb_str_starts_with(relative, build) &&
           (relative[build_length] == '\0' || relative[build_length] == '/');
}

/* ---------------------------------------------------------------------------
 * Ruby files.
 * ------------------------------------------------------------------------- */

TB_TEST(ruby_style, the_projects_ruby_files_are_formatted_and_break_no_rule)
{
    char *build = style_build_inside_root();
    const char *excluded[TB_TEST_COUNT_OF(style_out_of_scope) + 1] = {0};
    size_t excluded_count = 0;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(style_out_of_scope); index++)
    {
        excluded[excluded_count++] = style_out_of_scope[index];
    }
    if (build[0] != '\0')
    {
        excluded[excluded_count++] = build;
    }
    tb_ruby_format_tree_options options = {0};
    options.exclude = excluded;
    options.exclude_count = excluded_count;
    tb_ruby_format_report *report = NULL;
    TB_TEST_EXPECT(tb_ruby_format_tree(TB_RUBY_STYLE_ROOT, &options, &report) == TB_FS_OK);
    size_t files = tb_ruby_format_report_count(report);
    size_t faults = 0;
    for (size_t index = 0; index < files; index++)
    {
        const tb_ruby_format_file *file = tb_ruby_format_report_file(report, index);
        if (file->io != TB_FS_OK)
        {
            tb_fmt_print("%s: %s\n", file->path, tb_fs_result_name(file->io));
            faults++;
            continue;
        }
        for (size_t at = 0; at < tb_ruby_format_diagnostic_count(file->output); at++)
        {
            const tb_ruby_format_diagnostic *diagnostic =
                tb_ruby_format_diagnostic_at(file->output, at);
            tb_fmt_print("%s:%u:%u: error: %s [%s]\n", diagnostic->file, (unsigned)diagnostic->line,
                         (unsigned)diagnostic->column, diagnostic->message, diagnostic->rule);
            faults++;
        }
        if (file->changed)
        {
            tb_fmt_print("%s: not formatted; badger format writes it so:\n%.*s", file->path,
                         (int)file->diff_length, file->diff);
            faults++;
        }
    }
    /* The demos' scripts and the tests' at the least. */
    TB_TEST_EXPECT_UINT(files, >=, 10);
    TB_TEST_EXPECT_UINT(faults, ==, 0);
    tb_ruby_format_report_destroy(report);
    tb_str_free(NULL, build);
}

/* ---------------------------------------------------------------------------
 * Ruby in documentation.
 * ------------------------------------------------------------------------- */

/* Collects the documents under a directory, relative to the root: Markdown
 * anywhere, and the public headers. */
static void style_collect_documents(const char *relative, const char *build, tb_array *found)
{
    char *full = relative[0] == '\0' ? tb_str_dup(NULL, TB_RUBY_STYLE_ROOT)
                                     : tb_fmt_string(NULL, "%s/%s", TB_RUBY_STYLE_ROOT, relative);
    tb_directory directory = {0};
    tb_array *names = TB_ARRAY_CREATE(NULL, char *);
    char name[1024] = {0};
    size_t required = 0;
    if (tb_directory_open(TB_LITERAL(tb_path_view){full, tb_str_length(full)}, &directory) ==
        TB_FS_OK)
    {
        while (tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK)
        {
            char *copy = tb_str_dup(NULL, name);
            tb_array_push(names, &copy);
        }
        (void)tb_directory_close(&directory);
    }
    for (size_t index = 0; index < tb_array_length(names); index++)
    {
        const char *entry = *TB_ARRAY_AT(names, char *, index);
        char *child = relative[0] == '\0' ? tb_str_dup(NULL, entry)
                                          : tb_fmt_string(NULL, "%s/%s", relative, entry);
        char *child_full = tb_fmt_string(NULL, "%s/%s", full, entry);
        tb_fs_info info = TB_ZERO;
        bool listed = entry[0] != '.' && !style_is_out_of_scope(child, build) &&
                      tb_fs_query(TB_LITERAL(tb_path_view){child_full, tb_str_length(child_full)},
                                  &info) == TB_FS_OK;
        size_t length = tb_str_length(child);
        bool markdown = length > 3 && tb_str_equal(child + length - 3, ".md");
        bool header = tb_str_starts_with(child, "include/") && length > 2 &&
                      tb_str_equal(child + length - 2, ".h");
        if (listed && info.kind == TB_FS_DIRECTORY)
        {
            style_collect_documents(child, build, found);
            tb_str_free(NULL, child);
        }
        else if (listed && info.kind == TB_FS_REGULAR && (markdown || header))
        {
            tb_array_push(found, &child);
        }
        else
        {
            tb_str_free(NULL, child);
        }
        tb_str_free(NULL, child_full);
        tb_str_free(NULL, *TB_ARRAY_AT(names, char *, index));
    }
    tb_array_destroy(names);
    tb_str_free(NULL, full);
}

/* One block of Ruby in a document: its text, and the document's line its
 * first line is. */
typedef struct style_block
{
    tb_array *text; /* char */
    size_t first_line;
} style_block;

/* The text of a line of a header's comment: less the * and one space. */
static void style_put_comment_line(tb_array *text, const char *line, size_t length)
{
    size_t at = 0;
    while (at < length && (line[at] == ' ' || line[at] == '\t'))
    {
        at++;
    }
    if (at < length && line[at] == '*')
    {
        at++;
        if (at < length && line[at] == ' ')
        {
            at++;
        }
    }
    else
    {
        at = 0;
    }
    if (length > at)
    {
        tb_array_append(text, line + at, length - at);
    }
}

static bool style_line_is(const char *line, size_t length, const char *text)
{
    size_t begin = 0;
    while (begin < length && (line[begin] == ' ' || line[begin] == '\t'))
    {
        begin++;
    }
    size_t end = length;
    while (end > begin && (line[end - 1] == ' ' || line[end - 1] == '\t' || line[end - 1] == '\r'))
    {
        end--;
    }
    return end - begin == tb_str_length(text) && memcmp(line + begin, text, end - begin) == 0;
}

static bool style_line_holds(const char *line, size_t length, const char *text)
{
    size_t text_length = tb_str_length(text);
    for (size_t at = 0; at + text_length <= length; at++)
    {
        if (memcmp(line + at, text, text_length) == 0)
        {
            return true;
        }
    }
    return false;
}

/* The Ruby blocks of a document: ```ruby to ``` in Markdown, @code{.rb} to
 * @endcode in a header. */
static void style_find_blocks(const char *text, size_t length, bool header, tb_array *blocks)
{
    size_t line = 1;
    size_t at = 0;
    style_block *open = NULL;
    while (at < length)
    {
        size_t end = at;
        while (end < length && text[end] != '\n')
        {
            end++;
        }
        const char *begin = text + at;
        size_t line_length = end - at;
        if (open == NULL)
        {
            bool opens = header ? style_line_holds(begin, line_length, "@code{.rb}")
                                : style_line_is(begin, line_length, "```ruby");
            if (opens)
            {
                style_block block = {TB_ARRAY_CREATE(NULL, char), line + 1};
                tb_array_push(blocks, &block);
                open = TB_ARRAY_AT(blocks, style_block, tb_array_length(blocks) - 1);
            }
        }
        else
        {
            bool closes = header ? style_line_holds(begin, line_length, "@endcode")
                                 : style_line_is(begin, line_length, "```");
            if (closes)
            {
                open = NULL;
            }
            else
            {
                if (header)
                {
                    style_put_comment_line(open->text, begin, line_length);
                }
                else if (line_length > 0)
                {
                    tb_array_append(open->text, begin, line_length);
                }
                tb_array_push(open->text, TB_TEMPORARY(char, '\n'));
            }
        }
        at = end + 1;
        line++;
    }
}

TB_TEST(ruby_style, the_ruby_in_documentation_breaks_no_rule)
{
    char *build = style_build_inside_root();
    tb_array *documents = TB_ARRAY_CREATE(NULL, char *);
    style_collect_documents("", build, documents);
    size_t blocks_checked = 0;
    size_t faults = 0;
    for (size_t index = 0; index < tb_array_length(documents); index++)
    {
        const char *relative = *TB_ARRAY_AT(documents, char *, index);
        char *full = tb_fmt_string(NULL, "%s/%s", TB_RUBY_STYLE_ROOT, relative);
        tb_fs_buffer buffer = {0};
        TB_TEST_REQUIRE(tb_fs_read_file(TB_LITERAL(tb_path_view){full, tb_str_length(full)}, NULL,
                                        STYLE_MAX_DOCUMENT_BYTES, &buffer) == TB_FS_OK);
        size_t length = tb_str_length(relative);
        bool header = tb_str_equal(relative + length - 2, ".h");
        tb_array *blocks = TB_ARRAY_CREATE(NULL, style_block);
        style_find_blocks((const char *)buffer.data, buffer.length, header, blocks);
        for (size_t at = 0; at < tb_array_length(blocks); at++)
        {
            style_block *block = TB_ARRAY_AT(blocks, style_block, at);
            tb_ruby_format_output *output = NULL;
            /* A block is an example, not a file: the rules of a file, one
             * class named after it, are not its. */
            (void)tb_ruby_format_source(NULL, (const char *)tb_array_data(block->text),
                                        tb_array_length(block->text), &output);
            for (size_t number = 0; number < tb_ruby_format_diagnostic_count(output); number++)
            {
                const tb_ruby_format_diagnostic *diagnostic =
                    tb_ruby_format_diagnostic_at(output, number);
                if (tb_str_equal(diagnostic->rule, "one-class"))
                {
                    continue;
                }
                size_t line = diagnostic->line == 0 ? block->first_line
                                                    : block->first_line + diagnostic->line - 1;
                tb_fmt_print("%s:%u: error: %s [%s]\n", relative, (unsigned)line,
                             diagnostic->message, diagnostic->rule);
                faults++;
            }
            if (tb_ruby_format_changed(output))
            {
                size_t formatted_length = 0;
                const char *formatted = tb_ruby_format_text(output, &formatted_length);
                tb_fmt_print("%s:%u: the block is not formatted; it is written so:\n%.*s\n",
                             relative, (unsigned)block->first_line, (int)formatted_length,
                             formatted);
                faults++;
            }
            tb_ruby_format_destroy(output);
            tb_array_destroy(block->text);
            blocks_checked++;
        }
        tb_array_destroy(blocks);
        tb_fs_buffer_free(&buffer);
        tb_str_free(NULL, full);
    }
    TB_TEST_EXPECT_UINT(blocks_checked, >=, 5);
    TB_TEST_EXPECT_UINT(faults, ==, 0);
    for (size_t index = 0; index < tb_array_length(documents); index++)
    {
        tb_str_free(NULL, *TB_ARRAY_AT(documents, char *, index));
    }
    tb_array_destroy(documents);
    tb_str_free(NULL, build);
}

/* ---------------------------------------------------------------------------
 * The block reader, on documents with known answers.
 * ------------------------------------------------------------------------- */

TB_TEST(ruby_style, ruby_blocks_are_found_in_markdown_and_in_headers)
{
    static const char markdown[] = "text\n```ruby\nx = 1\n```\n```c\nint x;\n```\n";
    tb_array *blocks = TB_ARRAY_CREATE(NULL, style_block);
    style_find_blocks(markdown, sizeof(markdown) - 1, false, blocks);
    TB_TEST_REQUIRE_UINT(tb_array_length(blocks), ==, 1);
    style_block *block = TB_ARRAY_AT(blocks, style_block, 0);
    TB_TEST_EXPECT_UINT(block->first_line, ==, 3);
    TB_TEST_EXPECT_UINT(tb_array_length(block->text), ==, 6);
    TB_TEST_EXPECT(memcmp(tb_array_data(block->text), "x = 1\n", 6) == 0);
    tb_array_destroy(block->text);
    tb_array_clear(blocks);

    static const char header[] = "/**\n * @code{.rb}\n * def ready\n *\n * end\n * @endcode\n */\n";
    style_find_blocks(header, sizeof(header) - 1, true, blocks);
    TB_TEST_REQUIRE_UINT(tb_array_length(blocks), ==, 1);
    block = TB_ARRAY_AT(blocks, style_block, 0);
    TB_TEST_EXPECT_UINT(block->first_line, ==, 3);
    static const char expected[] = "def ready\n\nend\n";
    TB_TEST_EXPECT_UINT(tb_array_length(block->text), ==, sizeof(expected) - 1);
    TB_TEST_EXPECT(memcmp(tb_array_data(block->text), expected, sizeof(expected) - 1) == 0);
    tb_array_destroy(block->text);
    tb_array_destroy(blocks);
}
