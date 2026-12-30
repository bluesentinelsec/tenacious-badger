/* badger/line_history.h: what a history keeps and lets go, finding entries
 * both ways, the incremental search step by step and taken back, its
 * encoding and its files, and a history of a hundred thousand entries. */
#include "badger/fs.h"
#include "badger/line_history.h"
#include "badger/text_builder.h"

#include "badger/test.h"
#include "test_allocator.h"

static tb_line_history *make(size_t capacity)
{
    tb_line_history_options options = {0};
    options.capacity = capacity;
    tb_line_history *history = NULL;
    tb_line_history_create(&options, &history);
    return history;
}

static void add(tb_line_history *history, const char *line)
{
    TB_TEST_REQUIRE_INT(tb_line_history_add(history, tb_text_from_cstr(line), 0), ==,
                        TB_LINE_HISTORY_ADDED);
}

static bool entry_is(const tb_line_history *history, size_t index, const char *expected)
{
    return tb_text_equal(tb_line_history_at(history, index).text, tb_text_from_cstr(expected));
}

/* ---------------------------------------------------------------------------
 * What is kept.
 * ------------------------------------------------------------------------- */

/* Empty lines, a line the same as the newest, and text that is not UTF-8
 * are not added; past the capacity the oldest goes; an entry keeps its
 * line feeds and its time. */
TB_TEST(line_history, what_is_kept)
{
    tb_line_history *history = make(3);
    TB_TEST_EXPECT_UINT(tb_line_history_capacity(history), ==, 3);
    TB_TEST_EXPECT_INT(tb_line_history_add(history, TB_TEXT(""), 0), ==, TB_LINE_HISTORY_EMPTY);
    TB_TEST_EXPECT_INT(tb_line_history_add(history, TB_TEXT("one"), 7), ==, TB_LINE_HISTORY_ADDED);
    TB_TEST_EXPECT_INT(tb_line_history_add(history, TB_TEXT("one"), 8), ==,
                       TB_LINE_HISTORY_DUPLICATE);
    TB_TEST_EXPECT_INT(tb_line_history_add(history, TB_TEXT("\xC3"), 0), ==,
                       TB_LINE_HISTORY_INVALID_UTF8);
    add(history, "def f\n  1\nend");
    add(history, "one");
    add(history, "three");
    TB_TEST_REQUIRE_UINT(tb_line_history_count(history), ==, 3);
    TB_TEST_EXPECT(entry_is(history, 0, "def f\n  1\nend"));
    TB_TEST_EXPECT(entry_is(history, 1, "one"));
    TB_TEST_EXPECT(entry_is(history, 2, "three"));
    TB_TEST_EXPECT_UINT(tb_line_history_at(history, 1).time, ==, 0);
    tb_line_history_clear(history);
    TB_TEST_EXPECT_UINT(tb_line_history_count(history), ==, 0);
    TB_TEST_EXPECT_INT(tb_line_history_add(history, TB_TEXT("again"), 42), ==,
                       TB_LINE_HISTORY_ADDED);
    TB_TEST_EXPECT_UINT(tb_line_history_at(history, 0).time, ==, 42);
    tb_line_history_destroy(history);
    tb_line_history_destroy(NULL);
}

TB_TEST(line_history, keeping_empty_lines_and_duplicates)
{
    tb_line_history_options options = {0};
    options.keep_empty = true;
    options.keep_duplicates = true;
    tb_line_history *history = NULL;
    tb_line_history_create(&options, &history);
    TB_TEST_EXPECT_UINT(tb_line_history_capacity(history), ==, 1000);
    add(history, "");
    add(history, "x");
    add(history, "x");
    TB_TEST_EXPECT_UINT(tb_line_history_count(history), ==, 3);
    tb_line_history_destroy(history);
}

/* The ring lets the oldest go in order, round and round, and every block
 * goes back to the allocator. */
TB_TEST(line_history, eviction_round_the_ring)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_line_history_options options = {0};
    options.allocator = &allocator;
    options.capacity = 4;
    tb_line_history *history = NULL;
    tb_line_history_create(&options, &history);
    char line[8] = {0};
    for (unsigned index = 0; index < 11; index++)
    {
        line[0] = (char)('a' + index);
        add(history, line);
    }
    TB_TEST_REQUIRE_UINT(tb_line_history_count(history), ==, 4);
    TB_TEST_EXPECT(entry_is(history, 0, "h"));
    TB_TEST_EXPECT(entry_is(history, 3, "k"));
    tb_line_history_destroy(history);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}

/* ---------------------------------------------------------------------------
 * Finding.
 * ------------------------------------------------------------------------- */

TB_TEST(line_history, finding_both_ways)
{
    tb_line_history *history = make(0);
    add(history, "git status");
    add(history, "make test");
    add(history, "git push");
    size_t offset = 99;
    const size_t count = tb_line_history_count(history);
    TB_TEST_EXPECT_UINT(tb_line_history_find(history, TB_TEXT("git"), count, TB_LINE_HISTORY_OLDER,
                                             TB_LINE_HISTORY_SUBSTRING, &offset),
                        ==, 2);
    TB_TEST_EXPECT_UINT(offset, ==, 0);
    TB_TEST_EXPECT_UINT(tb_line_history_find(history, TB_TEXT("git"), 2, TB_LINE_HISTORY_OLDER,
                                             TB_LINE_HISTORY_SUBSTRING, NULL),
                        ==, 0);
    TB_TEST_EXPECT_UINT(tb_line_history_find(history, TB_TEXT("test"), 0, TB_LINE_HISTORY_NEWER,
                                             TB_LINE_HISTORY_SUBSTRING, &offset),
                        ==, 1);
    TB_TEST_EXPECT_UINT(offset, ==, 5);
    TB_TEST_EXPECT_UINT(tb_line_history_find(history, TB_TEXT("git"), 1, TB_LINE_HISTORY_NEWER,
                                             TB_LINE_HISTORY_SUBSTRING, NULL),
                        ==, 2);
    /* A prefix must begin the entry. */
    TB_TEST_EXPECT_UINT(tb_line_history_find(history, TB_TEXT("test"), count, TB_LINE_HISTORY_OLDER,
                                             TB_LINE_HISTORY_PREFIX, NULL),
                        ==, TB_LINE_HISTORY_NONE);
    TB_TEST_EXPECT_UINT(tb_line_history_find(history, TB_TEXT("make"), count, TB_LINE_HISTORY_OLDER,
                                             TB_LINE_HISTORY_PREFIX, NULL),
                        ==, 1);
    /* An empty query matches the nearest, at 0; nothing past the ends. */
    TB_TEST_EXPECT_UINT(tb_line_history_find(history, TB_TEXT(""), count, TB_LINE_HISTORY_OLDER,
                                             TB_LINE_HISTORY_SUBSTRING, &offset),
                        ==, 2);
    TB_TEST_EXPECT_UINT(tb_line_history_find(history, TB_TEXT("git"), 0, TB_LINE_HISTORY_OLDER,
                                             TB_LINE_HISTORY_SUBSTRING, NULL),
                        ==, TB_LINE_HISTORY_NONE);
    TB_TEST_EXPECT_UINT(tb_line_history_find(history, TB_TEXT("git"), count, TB_LINE_HISTORY_NEWER,
                                             TB_LINE_HISTORY_SUBSTRING, NULL),
                        ==, TB_LINE_HISTORY_NONE);
    tb_line_history_destroy(history);
}

/* ---------------------------------------------------------------------------
 * The incremental search.
 * ------------------------------------------------------------------------- */

/* The query grows a character at a time and the match follows it, staying
 * on the entry it matched while that still matches; again finds the next;
 * each step is taken back exactly. */
TB_TEST(line_history, an_incremental_search)
{
    tb_line_history *history = make(0);
    add(history, "git status");
    add(history, "grep -r todo");
    add(history, "git push");
    tb_line_search *search = NULL;
    tb_line_search_create(NULL, &search);
    tb_line_search_start(search, history, TB_LINE_HISTORY_OLDER);
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, TB_LINE_HISTORY_NONE);
    TB_TEST_EXPECT(!tb_line_search_failed(search));
    TB_TEST_EXPECT(tb_line_search_type(search, history, TB_TEXT("g")));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, 2);
    TB_TEST_EXPECT(tb_line_search_type(search, history, TB_TEXT("r")));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, 1);
    TB_TEST_EXPECT_UINT(tb_line_search_offset(search), ==, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_line_search_query(search), TB_TEXT("gr")));
    TB_TEST_EXPECT(tb_line_search_erase(search));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, 2);
    TB_TEST_EXPECT(tb_text_equal(tb_line_search_query(search), TB_TEXT("g")));
    TB_TEST_EXPECT(tb_line_search_type(search, history, TB_TEXT("it")));
    TB_TEST_EXPECT(tb_line_search_again(search, history, TB_LINE_HISTORY_OLDER));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, 0);
    /* No older match: it fails and stays; erasing the step comes back. */
    TB_TEST_EXPECT(!tb_line_search_again(search, history, TB_LINE_HISTORY_OLDER));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, 0);
    TB_TEST_EXPECT(tb_line_search_failed(search));
    TB_TEST_EXPECT(tb_line_search_erase(search));
    TB_TEST_EXPECT(!tb_line_search_failed(search));
    /* Turned round, it goes toward the newest. */
    TB_TEST_EXPECT(tb_line_search_again(search, history, TB_LINE_HISTORY_NEWER));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, 2);
    TB_TEST_EXPECT_INT(tb_line_search_direction(search), ==, TB_LINE_HISTORY_NEWER);
    TB_TEST_EXPECT(tb_line_search_erase(search));
    TB_TEST_EXPECT(tb_line_search_erase(search));
    TB_TEST_EXPECT(tb_line_search_erase(search));
    TB_TEST_EXPECT(tb_line_search_erase(search));
    TB_TEST_EXPECT(!tb_line_search_erase(search));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, TB_LINE_HISTORY_NONE);
    TB_TEST_EXPECT_UINT(tb_line_search_query(search).length, ==, 0);
    tb_line_search_destroy(search);
    tb_line_search_destroy(NULL);
    tb_line_history_destroy(history);
}

/* A query that matches nothing fails, the match staying the one before or
 * none; a failed search of an empty history; again with an empty query. */
TB_TEST(line_history, searches_that_match_nothing)
{
    tb_line_history *history = make(0);
    tb_line_search *search = NULL;
    tb_line_search_create(NULL, &search);
    tb_line_search_start(search, history, TB_LINE_HISTORY_OLDER);
    TB_TEST_EXPECT(!tb_line_search_type(search, history, TB_TEXT("x")));
    TB_TEST_EXPECT(tb_line_search_failed(search));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, TB_LINE_HISTORY_NONE);
    add(history, "make");
    tb_line_search_start(search, history, TB_LINE_HISTORY_OLDER);
    TB_TEST_EXPECT(!tb_line_search_again(search, history, TB_LINE_HISTORY_OLDER));
    TB_TEST_EXPECT(!tb_line_search_failed(search));
    TB_TEST_EXPECT(tb_line_search_type(search, history, TB_TEXT("m")));
    TB_TEST_EXPECT(!tb_line_search_type(search, history, TB_TEXT("q")));
    TB_TEST_EXPECT(tb_line_search_failed(search));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, 0);
    /* Typing on after a failure fails too, and is taken back alone. */
    TB_TEST_EXPECT(!tb_line_search_type(search, history, TB_TEXT("a")));
    TB_TEST_EXPECT(tb_line_search_erase(search));
    TB_TEST_EXPECT(tb_text_equal(tb_line_search_query(search), TB_TEXT("mq")));
    TB_TEST_EXPECT(tb_line_search_erase(search));
    TB_TEST_EXPECT(!tb_line_search_failed(search));
    tb_line_search_destroy(search);
    tb_line_history_destroy(history);
}

/* ---------------------------------------------------------------------------
 * Persistence.
 * ------------------------------------------------------------------------- */

/* Entries of several lines, backslashes and carriage returns come back the
 * same; times are not written. */
TB_TEST(line_history, encoding_round_trip)
{
    tb_line_history *history = make(0);
    add(history, "plain");
    add(history, "def f\n  1\r\nend");
    add(history, "a \\ b \\n c");
    add(history, "caf\xC3\xA9");
    tb_text_builder text = TB_TEXT_BUILDER_INIT;
    tb_line_history_encode(history, &text);
    TB_TEST_EXPECT(
        tb_text_equal(tb_text_builder_text(&text),
                      TB_TEXT("plain\ndef f\\n  1\\r\\nend\na \\\\ b \\\\n c\ncaf\xC3\xA9\n")));
    tb_line_history *loaded = make(0);
    size_t refused = 99;
    TB_TEST_EXPECT_UINT(tb_line_history_decode(loaded, tb_text_builder_text(&text), &refused), ==,
                        4);
    TB_TEST_EXPECT_UINT(refused, ==, 0);
    for (size_t index = 0; index < 4; index++)
    {
        TB_TEST_EXPECT(tb_text_equal(tb_line_history_at(loaded, index).text,
                                     tb_line_history_at(history, index).text));
    }
    tb_text_builder_release(&text);
    tb_line_history_destroy(loaded);
    tb_line_history_destroy(history);
}

/* Lines ending in "\r\n" and a last line without an ending are entries; an
 * unknown escape is kept; a line that is not UTF-8 is refused and counted;
 * what the history does not add, it does not count. */
TB_TEST(line_history, decoding_what_others_wrote)
{
    tb_line_history *history = make(0);
    size_t refused = 0;
    const size_t added =
        tb_line_history_decode(history, TB_TEXT("one\r\n\\t\xC3\n\none\ntwo\\q\nthree"), &refused);
    TB_TEST_EXPECT_UINT(added, ==, 3);
    TB_TEST_EXPECT_UINT(refused, ==, 1);
    TB_TEST_REQUIRE_UINT(tb_line_history_count(history), ==, 3);
    TB_TEST_EXPECT(entry_is(history, 0, "one"));
    TB_TEST_EXPECT(entry_is(history, 1, "two\\q"));
    TB_TEST_EXPECT(entry_is(history, 2, "three"));
    TB_TEST_EXPECT_UINT(tb_line_history_decode(history, TB_TEXT(""), NULL), ==, 0);
    tb_line_history_destroy(history);
}

TB_TEST(line_history, files)
{
    static const char path[] = "line_history_test.txt";
    tb_line_history *history = make(0);
    add(history, "puts(1)");
    add(history, "[1,\n 2]");
    TB_TEST_REQUIRE_INT(tb_line_history_save_file(history, path), ==, TB_FS_OK);
    tb_line_history *loaded = make(0);
    TB_TEST_REQUIRE_INT(tb_line_history_load_file(loaded, path, NULL), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_line_history_count(loaded), ==, 2);
    TB_TEST_EXPECT(entry_is(loaded, 1, "[1,\n 2]"));
    const tb_path_view view = {path, sizeof(path) - 1};
    TB_TEST_EXPECT_INT(tb_fs_remove(view), ==, TB_FS_OK);
    TB_TEST_EXPECT_INT(tb_line_history_load_file(loaded, path, NULL), ==, TB_FS_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_line_history_count(loaded), ==, 2);
    tb_line_history_destroy(loaded);
    tb_line_history_destroy(history);
}

TB_TEST(line_history, names)
{
    TB_TEST_EXPECT_STRING(tb_line_history_result_name(TB_LINE_HISTORY_ADDED), ==, "added");
    TB_TEST_EXPECT_STRING(tb_line_history_result_name(TB_LINE_HISTORY_EMPTY), ==, "empty");
    TB_TEST_EXPECT_STRING(tb_line_history_result_name(TB_LINE_HISTORY_DUPLICATE), ==, "duplicate");
    TB_TEST_EXPECT_STRING(tb_line_history_result_name(TB_LINE_HISTORY_INVALID_UTF8), ==,
                          "invalid UTF-8");
    TB_TEST_EXPECT_STRING(tb_line_history_result_name((tb_line_history_result)42), ==,
                          "unknown result");
}

/* ---------------------------------------------------------------------------
 * A large history.
 * ------------------------------------------------------------------------- */

/* A hundred thousand entries, half again as many added: the oldest go in
 * order, a search from the newest reaches the oldest, and the history
 * survives an encoding round trip. tb_bench's edit group times the same. */
TB_TEST(line_history, a_hundred_thousand_entries)
{
    enum
    {
        CAPACITY = 100000,
        ADDED = 150000
    };
    tb_line_history *history = make(CAPACITY);
    tb_text_builder line = TB_TEXT_BUILDER_INIT;
    for (size_t index = 0; index < ADDED; index++)
    {
        tb_text_builder_truncate(&line, 0);
        TB_TEST_REQUIRE(tb_text_builder_append_format(&line, "entry %zu", index));
        TB_TEST_REQUIRE_INT(tb_line_history_add(history, tb_text_builder_text(&line), index), ==,
                            TB_LINE_HISTORY_ADDED);
    }
    TB_TEST_REQUIRE_UINT(tb_line_history_count(history), ==, CAPACITY);
    TB_TEST_EXPECT(entry_is(history, 0, "entry 50000"));
    TB_TEST_EXPECT_UINT(tb_line_history_at(history, CAPACITY - 1).time, ==, ADDED - 1);
    const size_t found = tb_line_history_find(history, TB_TEXT("entry 50000"), CAPACITY,
                                              TB_LINE_HISTORY_OLDER, TB_LINE_HISTORY_PREFIX, NULL);
    TB_TEST_EXPECT_UINT(found, ==, 0);

    tb_line_search *search = NULL;
    tb_line_search_create(NULL, &search);
    tb_line_search_start(search, history, TB_LINE_HISTORY_OLDER);
    TB_TEST_EXPECT(tb_line_search_type(search, history, TB_TEXT("entry 50000")));
    TB_TEST_EXPECT_UINT(tb_line_search_index(search), ==, 0);
    TB_TEST_EXPECT(!tb_line_search_type(search, history, TB_TEXT("x")));
    tb_line_search_destroy(search);

    tb_text_builder encoded = TB_TEXT_BUILDER_INIT;
    tb_line_history_encode(history, &encoded);
    tb_line_history *loaded = make(CAPACITY);
    TB_TEST_EXPECT_UINT(tb_line_history_decode(loaded, tb_text_builder_text(&encoded), NULL), ==,
                        CAPACITY);
    TB_TEST_EXPECT(entry_is(loaded, CAPACITY - 1, "entry 149999"));
    tb_line_history_destroy(loaded);
    tb_text_builder_release(&encoded);
    tb_text_builder_release(&line);
    tb_line_history_destroy(history);
}
