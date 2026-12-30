/* The text editor demo's documents and highlighters, without its GUI: a
 * file's language by its name, its text read and written with its line
 * endings kept, a tab's title, every match replaced, and the tokens of C
 * and JSON in a range of a text. */
#include "text_document.h"
#include "text_highlight.h"

#include "badger/test.h"

#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"

#include <stddef.h>
#include <string.h>

#define PATH_CAPACITY ((size_t)1024)

static tb_path_view view_of(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

/* A file of the test's own, in a directory of its own. */
static void temp_file(char *directory, char *path, const char *name)
{
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, PATH_CAPACITY), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view_of(directory), view_of(name), path,
                                      PATH_CAPACITY, &required),
                         ==, TB_PATH_OK);
}

static void remove_temp(const char *directory, const char *path)
{
    (void)tb_fs_remove(view_of(path));
    (void)tb_fs_remove(view_of(directory));
}

/* A file's language is its extension's, in either case. */
TB_TEST(text_document, a_files_name_says_its_language)
{
    TB_TEST_EXPECT(text_language_of("main.c") == TEXT_LANGUAGE_C);
    TB_TEST_EXPECT(text_language_of("gui.H") == TEXT_LANGUAGE_C);
    TB_TEST_EXPECT(text_language_of("project.json") == TEXT_LANGUAGE_JSON);
    TB_TEST_EXPECT(text_language_of("PROJECT.JSON") == TEXT_LANGUAGE_JSON);
    TB_TEST_EXPECT(text_language_of("notes.txt") == TEXT_LANGUAGE_PLAIN);
    TB_TEST_EXPECT(text_language_of("Makefile") == TEXT_LANGUAGE_PLAIN);
    TB_TEST_EXPECT(text_language_of("archive.c.bak") == TEXT_LANGUAGE_PLAIN);
    TB_TEST_EXPECT(text_language_of("") == TEXT_LANGUAGE_PLAIN);
    TB_TEST_EXPECT(text_language_of(NULL) == TEXT_LANGUAGE_PLAIN);
    TB_TEST_EXPECT_STRING(text_language_name(TEXT_LANGUAGE_C), ==, "C");
    TB_TEST_EXPECT_STRING(text_language_name(TEXT_LANGUAGE_JSON), ==, "JSON");
    TB_TEST_EXPECT_STRING(text_language_name(TEXT_LANGUAGE_PLAIN), ==, "Plain text");
    TB_TEST_EXPECT_STRING(text_language_name(TEXT_LANGUAGE_COUNT), ==, "Plain text");
}

/* A tab is titled by its file's name, or as untitled by its number, with
 * a mark while it holds changes. */
TB_TEST(text_document, a_tab_is_titled_by_its_file)
{
    char title[TEXT_TITLE_CAPACITY] = {0};

    text_document_title("some/where/main.c", 3, false, title, sizeof(title));
    TB_TEST_EXPECT_STRING(title, ==, "main.c");
    text_document_title("some/where/main.c", 3, true, title, sizeof(title));
    TB_TEST_EXPECT_STRING(title, ==, "* main.c");
    text_document_title(NULL, 3, false, title, sizeof(title));
    TB_TEST_EXPECT_STRING(title, ==, "untitled 3");
    text_document_title("", 12, true, title, sizeof(title));
    TB_TEST_EXPECT_STRING(title, ==, "* untitled 12");
}

/* A file's text comes back as it was written: lines that ended in CRLF
 * are held with LF, and written with CRLF again. */
TB_TEST(text_document, a_file_keeps_its_line_endings)
{
    static const char windows[] = "one\r\ntwo\r\n\r\nlast";
    static const char unix_text[] = "one\ntwo\n";
    char directory[PATH_CAPACITY] = {0};
    char path[PATH_CAPACITY] = {0};
    char reason[TEXT_REASON_CAPACITY] = {0};
    tb_fs_buffer written = {0};
    text_file file = {0};

    temp_file(directory, path, "lines.txt");
    TB_TEST_REQUIRE_UINT(tb_fs_write_file_cached(view_of(path), windows, sizeof(windows) - 1), ==,
                         TB_FS_OK);
    TB_TEST_REQUIRE(text_file_read(path, &file, reason, sizeof(reason)));
    TB_TEST_EXPECT(file.crlf);
    TB_TEST_EXPECT_STRING(file.text, ==, "one\ntwo\n\nlast");
    TB_TEST_EXPECT_UINT(file.length, ==, 13);
    /* Edited, and written back with the endings it came with. */
    TB_TEST_REQUIRE(text_file_write(path, "one\n2\n", 6, file.crlf, reason, sizeof(reason)));
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(view_of(path), NULL, 1024, &written), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(written.length, ==, 8);
    TB_TEST_EXPECT(memcmp(written.data, "one\r\n2\r\n", 8) == 0);
    tb_fs_buffer_free(&written);
    text_file_free(&file);
    TB_TEST_EXPECT(file.text == NULL);

    TB_TEST_REQUIRE_UINT(tb_fs_write_file_cached(view_of(path), unix_text, sizeof(unix_text) - 1),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE(text_file_read(path, &file, reason, sizeof(reason)));
    TB_TEST_EXPECT(!file.crlf);
    TB_TEST_EXPECT_STRING(file.text, ==, "one\ntwo\n");
    TB_TEST_REQUIRE(
        text_file_write(path, file.text, file.length, file.crlf, reason, sizeof(reason)));
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(view_of(path), NULL, 1024, &written), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(written.length, ==, 8);
    tb_fs_buffer_free(&written);
    text_file_free(&file);
    remove_temp(directory, path);
}

/* A file that is not there, or is not text, is not read, and why is said. */
TB_TEST(text_document, a_file_that_is_not_text_is_refused)
{
    static const char binary[] = {'a', 'b', '\0', 'c'};
    /* "caf" and an e with an accent as Latin-1 writes it: no UTF-8. */
    static const char latin[] = "caf\xE9";
    char directory[PATH_CAPACITY] = {0};
    char path[PATH_CAPACITY] = {0};
    char reason[TEXT_REASON_CAPACITY] = {0};
    text_file file = {0};

    temp_file(directory, path, "data.bin");
    TB_TEST_EXPECT(!text_file_read(path, &file, reason, sizeof(reason)));
    TB_TEST_EXPECT_STRING(reason, ==, "The file was not opened: it is not there.");
    TB_TEST_EXPECT(file.text == NULL);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file_cached(view_of(path), binary, sizeof(binary)), ==,
                         TB_FS_OK);
    TB_TEST_EXPECT(!text_file_read(path, &file, reason, sizeof(reason)));
    TB_TEST_EXPECT_STRING(reason, ==, "The file was not opened: it is not UTF-8 text.");
    TB_TEST_REQUIRE_UINT(tb_fs_write_file_cached(view_of(path), latin, sizeof(latin) - 1), ==,
                         TB_FS_OK);
    TB_TEST_EXPECT(!text_file_read(path, &file, reason, sizeof(reason)));
    TB_TEST_EXPECT(file.text == NULL);
    /* A directory is no file to write to. */
    TB_TEST_EXPECT(!text_file_write(directory, "x", 1, false, reason, sizeof(reason)));
    TB_TEST_EXPECT(tb_str_length(reason) > 0);
    remove_temp(directory, path);
}

/* Every match is counted and replaced, by the case and the word as asked;
 * a replacement longer or shorter than what it replaces fits. */
TB_TEST(text_document, every_match_is_replaced)
{
    static const char text[] = "cat Cat concat cat.";
    const text_search loose = {0};
    const text_search exact = {.match_case = true};
    const text_search word = {.whole_word = true};
    size_t length = 0;
    size_t replaced = 0;

    TB_TEST_EXPECT_UINT(text_count_matches(text, sizeof(text) - 1, "cat", &loose), ==, 4);
    TB_TEST_EXPECT_UINT(text_count_matches(text, sizeof(text) - 1, "cat", &exact), ==, 3);
    TB_TEST_EXPECT_UINT(text_count_matches(text, sizeof(text) - 1, "cat", &word), ==, 3);
    TB_TEST_EXPECT_UINT(text_count_matches(text, sizeof(text) - 1, "dog", &loose), ==, 0);
    TB_TEST_EXPECT_UINT(text_count_matches(text, sizeof(text) - 1, "", &loose), ==, 0);
    /* Matches that overlap are counted once: "aa" in "aaaa" is two. */
    TB_TEST_EXPECT_UINT(text_count_matches("aaaa", 4, "aa", &loose), ==, 2);

    char *result =
        text_replace_all(text, sizeof(text) - 1, "cat", "badger", &loose, &length, &replaced);
    TB_TEST_REQUIRE(result != NULL);
    TB_TEST_EXPECT_UINT(replaced, ==, 4);
    TB_TEST_EXPECT_STRING(result, ==, "badger badger conbadger badger.");
    TB_TEST_EXPECT_UINT(length, ==, tb_str_length(result));
    tb_free(result);
    result = text_replace_all(text, sizeof(text) - 1, "cat", "", &word, &length, &replaced);
    TB_TEST_REQUIRE(result != NULL);
    TB_TEST_EXPECT_UINT(replaced, ==, 3);
    TB_TEST_EXPECT_STRING(result, ==, "  concat .");
    tb_free(result);
    result = text_replace_all(text, sizeof(text) - 1, "dog", "x", &loose, &length, &replaced);
    TB_TEST_EXPECT(result == NULL);
    TB_TEST_EXPECT_UINT(replaced, ==, 0);
    TB_TEST_EXPECT_UINT(length, ==, 0);
}

/* ---------------------------------------------------------------------------
 * Highlighters.
 * ------------------------------------------------------------------------- */

/* The token that covers a word of a text: its kind, or TEXT_TOKEN_COUNT
 * when the word has no token of its own. */
static text_token_kind kind_of(const char *text, const text_token *tokens, size_t count,
                               const char *word)
{
    const size_t begin = tb_str_find(text, 0, TB_STR_END, word);

    TB_TEST_REQUIRE_UINT(begin, !=, TB_STR_NOT_FOUND);
    for (size_t index = 0; index < count; index++)
    {
        if (tokens[index].begin == begin && tokens[index].end == begin + tb_str_length(word))
        {
            return tokens[index].kind;
        }
    }
    return TEXT_TOKEN_COUNT;
}

/* C's comments, strings, numbers, keywords, types and directives are each
 * a token of their kind, in order and apart; names are none. */
TB_TEST(text_highlight, c_is_read_into_tokens)
{
    static const char text[] = "#include <stdio.h>\n"
                               "#define LIMIT 0x2A\n"
                               "/* a block */ static const size_t count = 10; // the rest\n"
                               "char *name = \"a \\\"quoted\\\" word\"; char letter = '\\'';\n"
                               "if (count > 1.5e-3f) { return NULL; }\n";
    text_token tokens[64] = TB_ZERO;
    text_scan_state state = {0};
    const size_t length = sizeof(text) - 1;
    const size_t count =
        text_highlight_scan(TEXT_LANGUAGE_C, text, length, 0, length, 0, &state, tokens, 64);

    TB_TEST_EXPECT(!state.in_comment);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "#include") == TEXT_TOKEN_PREPROCESSOR);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "<stdio.h>") == TEXT_TOKEN_STRING);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "#define") == TEXT_TOKEN_PREPROCESSOR);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "0x2A") == TEXT_TOKEN_NUMBER);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "/* a block */") == TEXT_TOKEN_COMMENT);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "static") == TEXT_TOKEN_KEYWORD);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "const") == TEXT_TOKEN_KEYWORD);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "size_t") == TEXT_TOKEN_TYPE);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "10") == TEXT_TOKEN_NUMBER);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "// the rest") == TEXT_TOKEN_COMMENT);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "char") == TEXT_TOKEN_TYPE);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "\"a \\\"quoted\\\" word\"") == TEXT_TOKEN_STRING);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "'\\''") == TEXT_TOKEN_STRING);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "if") == TEXT_TOKEN_KEYWORD);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "1.5e-3f") == TEXT_TOKEN_NUMBER);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "return") == TEXT_TOKEN_KEYWORD);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "NULL") == TEXT_TOKEN_LITERAL);
    /* A name is no token, and neither is a word inside a comment. */
    TB_TEST_EXPECT(kind_of(text, tokens, count, "count") == TEXT_TOKEN_COUNT);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "LIMIT") == TEXT_TOKEN_COUNT);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "block") == TEXT_TOKEN_COUNT);
    /* In order, and apart. */
    for (size_t index = 1; index < count; index++)
    {
        TB_TEST_EXPECT_UINT(tokens[index].begin, >=, tokens[index - 1].end);
        TB_TEST_EXPECT_UINT(tokens[index].end, >, tokens[index].begin);
    }
    /* Plain text has no tokens; and more tokens than there is room for are
     * left out, the scan going on to the end. */
    TB_TEST_EXPECT_UINT(
        text_highlight_scan(TEXT_LANGUAGE_PLAIN, text, length, 0, length, 0, &state, tokens, 64),
        ==, 0);
    TB_TEST_EXPECT_UINT(
        text_highlight_scan(TEXT_LANGUAGE_C, text, length, 0, length, 0, &state, tokens, 3), ==, 3);
}

/* A block comment runs across lines: a range that begins inside one is
 * colored as a comment from its first byte, whether the state is kept or
 * worked out from the text's start; and an edit forgets what was kept. */
TB_TEST(text_highlight, a_block_comment_is_followed_across_lines)
{
    static const char text[] = "int a;\n"
                               "/* one\n"
                               "   two int\n"
                               "   three */ int b;\n"
                               "int c;\n";
    const size_t length = sizeof(text) - 1;
    const size_t two = tb_str_find(text, 0, TB_STR_END, "   two");
    const size_t three = tb_str_find(text, 0, TB_STR_END, "   three");
    const size_t last = tb_str_find(text, 0, TB_STR_END, "int c");
    text_highlight_cache cache = {0};
    text_token tokens[16] = TB_ZERO;

    /* The line "two": all of it is comment, and its "int" no type. */
    size_t count =
        text_highlight_range(TEXT_LANGUAGE_C, text, length, two, three, &cache, tokens, 16);
    TB_TEST_REQUIRE_UINT(count, ==, 1);
    TB_TEST_EXPECT(tokens[0].kind == TEXT_TOKEN_COMMENT);
    TB_TEST_EXPECT_UINT(tokens[0].begin, ==, two);
    TB_TEST_EXPECT_UINT(tokens[0].end, ==, three);
    TB_TEST_EXPECT(cache.valid);
    TB_TEST_EXPECT_UINT(cache.offset, ==, two);
    TB_TEST_EXPECT(cache.state.in_comment);
    /* On from there: the comment ends, and "int" is a type again. */
    count = text_highlight_range(TEXT_LANGUAGE_C, text, length, three, last, &cache, tokens, 16);
    TB_TEST_REQUIRE_UINT(count, ==, 2);
    TB_TEST_EXPECT(tokens[0].kind == TEXT_TOKEN_COMMENT);
    TB_TEST_EXPECT(tokens[1].kind == TEXT_TOKEN_TYPE);
    TB_TEST_EXPECT_UINT(cache.offset, ==, three);
    /* Back before what is kept: worked out from the start. */
    count = text_highlight_range(TEXT_LANGUAGE_C, text, length, 0, 6, &cache, tokens, 16);
    TB_TEST_REQUIRE_UINT(count, ==, 1);
    TB_TEST_EXPECT(tokens[0].kind == TEXT_TOKEN_TYPE);
    TB_TEST_EXPECT_UINT(cache.offset, ==, 0);
    TB_TEST_EXPECT(!cache.state.in_comment);
    /* The last line, from nothing kept. */
    cache = TB_LITERAL(text_highlight_cache){0};
    count = text_highlight_range(TEXT_LANGUAGE_C, text, length, last, length, &cache, tokens, 16);
    TB_TEST_REQUIRE_UINT(count, ==, 1);
    TB_TEST_EXPECT(tokens[0].kind == TEXT_TOKEN_TYPE);
    TB_TEST_EXPECT(!cache.state.in_comment);
    /* A range that begins within a line is given the tokens from there. */
    count =
        text_highlight_range(TEXT_LANGUAGE_C, text, length, three + 12, last, &cache, tokens, 16);
    TB_TEST_REQUIRE_UINT(count, ==, 1);
    TB_TEST_EXPECT(tokens[0].kind == TEXT_TOKEN_TYPE);
}

/* JSON's keys are told from its strings by the colon after them; numbers
 * and the three literals are tokens too. */
TB_TEST(text_highlight, json_is_read_into_tokens)
{
    static const char text[] = "{\n"
                               "  \"name\": \"badger\",\n"
                               "  \"size\" : -12.5e3,\n"
                               "  \"tags\": [\"a\", true, false, null]\n"
                               "}\n";
    const size_t length = sizeof(text) - 1;
    text_highlight_cache cache = {0};
    text_token tokens[32] = TB_ZERO;
    const size_t count =
        text_highlight_range(TEXT_LANGUAGE_JSON, text, length, 0, length, &cache, tokens, 32);

    TB_TEST_EXPECT(kind_of(text, tokens, count, "\"name\"") == TEXT_TOKEN_KEY);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "\"badger\"") == TEXT_TOKEN_STRING);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "\"size\"") == TEXT_TOKEN_KEY);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "-12.5e3") == TEXT_TOKEN_NUMBER);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "\"tags\"") == TEXT_TOKEN_KEY);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "\"a\"") == TEXT_TOKEN_STRING);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "true") == TEXT_TOKEN_LITERAL);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "false") == TEXT_TOKEN_LITERAL);
    TB_TEST_EXPECT(kind_of(text, tokens, count, "null") == TEXT_TOKEN_LITERAL);
    TB_TEST_EXPECT_UINT(count, ==, 9);
    /* A key whose colon is past the range asked for is a key all the same. */
    const size_t name_end = tb_str_find(text, 0, TB_STR_END, "\"name\"") + 6;
    cache = TB_LITERAL(text_highlight_cache){0};
    TB_TEST_REQUIRE_UINT(
        text_highlight_range(TEXT_LANGUAGE_JSON, text, length, 0, name_end, &cache, tokens, 32), ==,
        1);
    TB_TEST_EXPECT(tokens[0].kind == TEXT_TOKEN_KEY);
}
