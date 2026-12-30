/* badger/completion.h: finding the word, asking sources, matching and
 * ranking (exact, prefix, case folded, Unicode, subsequence), choosing and
 * accepting into a buffer, narrowing without asking again, laying out
 * columns and pages, and a hundred thousand candidates. */
#include "badger/completion.h"
#include "badger/text_builder.h"

#include "badger/test.h"
#include "test_allocator.h"

/* A source that offers the texts its user names, a NULL ending them, and
 * counts the times it was asked. */
typedef struct offer
{
    const char *const *texts;
    size_t asked;
} offer;

static void give(tb_completion *completion, const tb_completion_request *request, void *user)
{
    offer *source = (offer *)user;
    (void)request;
    source->asked++;
    for (size_t index = 0; source->texts[index] != NULL; index++)
    {
        tb_completion_candidate candidate = TB_ZERO;
        candidate.text = tb_text_from_cstr(source->texts[index]);
        (void)tb_completion_add(completion, &candidate);
    }
}

static tb_completion *make(tb_completion_matching matching, offer *source)
{
    tb_completion_options options = {0};
    options.matching = matching;
    tb_completion *completion = NULL;
    tb_completion_create(&options, &completion);
    tb_completion_source registered = {0};
    registered.name = "words";
    registered.function = give;
    registered.user = source;
    TB_TEST_REQUIRE_INT(tb_completion_add_source(completion, &registered), ==, TB_COMPLETION_OK);
    return completion;
}

/* Begin at the end of a text. */
static size_t begin_at_end(tb_completion *completion, const char *text)
{
    const tb_text whole = tb_text_from_cstr(text);
    return tb_completion_begin(completion, whole, whole.length);
}

static bool candidate_is(const tb_completion *completion, size_t index, const char *expected)
{
    return tb_text_equal(tb_completion_at(completion, index)->text, tb_text_from_cstr(expected));
}

/* ---------------------------------------------------------------------------
 * The word.
 * ------------------------------------------------------------------------- */

TB_TEST(completion, finding_the_word)
{
    const tb_text shell = TB_TEXT("git che");
    TB_TEST_EXPECT_UINT(tb_completion_word_spaced(shell, shell.length, NULL), ==, 4);
    TB_TEST_EXPECT_UINT(tb_completion_word_spaced(shell, 3, NULL), ==, 0);
    const tb_text tabbed = TB_TEXT("a\tb\nc");
    TB_TEST_EXPECT_UINT(tb_completion_word_spaced(tabbed, 3, NULL), ==, 2);
    TB_TEST_EXPECT_UINT(tb_completion_word_spaced(tabbed, 5, NULL), ==, 4);
    const tb_text ruby = TB_TEXT("puts(list.fir");
    TB_TEST_EXPECT_UINT(tb_completion_word_spaced(ruby, ruby.length, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(tb_completion_word_identifier(ruby, ruby.length, NULL), ==, 10);
    /* Letters of any script, marks and '_' are an identifier's. */
    const tb_text unicode = TB_TEXT("x = caf\xC3\xA9_ne\xCC\x81");
    TB_TEST_EXPECT_UINT(tb_completion_word_identifier(unicode, unicode.length, NULL), ==, 4);
    TB_TEST_EXPECT_UINT(tb_completion_word_identifier(TB_TEXT(""), 0, NULL), ==, 0);
}

/* A word function of the program's own decides the word sources are
 * asked about; a source widens what is replaced. */
static size_t word_after_colon(tb_text text, size_t cursor, void *user)
{
    (void)user;
    size_t start = cursor;
    while (start > 0 && text.bytes[start - 1u] != ':')
    {
        start--;
    }
    return start;
}

typedef struct seen
{
    tb_text word;
    size_t start;
    size_t cursor;
} seen;

static void remember_request(tb_completion *completion, const tb_completion_request *request,
                             void *user)
{
    seen *got = (seen *)user;
    got->word = request->word;
    got->start = request->start;
    got->cursor = request->cursor;
    tb_completion_candidate candidate = TB_ZERO;
    candidate.text = TB_TEXT("key:value");
    tb_completion_set_start(completion, 0);
    (void)tb_completion_add(completion, &candidate);
}

TB_TEST(completion, a_word_function_and_a_wider_start)
{
    tb_completion_options options = {0};
    options.word = word_after_colon;
    tb_completion *completion = NULL;
    tb_completion_create(&options, &completion);
    seen got = TB_ZERO;
    tb_completion_source source = {0};
    source.name = "pairs";
    source.function = remember_request;
    source.user = &got;
    TB_TEST_REQUIRE_INT(tb_completion_add_source(completion, &source), ==, TB_COMPLETION_OK);
    TB_TEST_EXPECT_UINT(begin_at_end(completion, "key:va"), ==, 1);
    TB_TEST_EXPECT(tb_text_equal(got.word, TB_TEXT("va")));
    TB_TEST_EXPECT_UINT(got.start, ==, 4);
    TB_TEST_EXPECT_UINT(got.cursor, ==, 6);
    TB_TEST_EXPECT_UINT(tb_completion_start(completion), ==, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_completion_word(completion), TB_TEXT("key:va")));
    tb_completion_destroy(completion);
}

/* ---------------------------------------------------------------------------
 * Matching and ranking.
 * ------------------------------------------------------------------------- */

/* The word itself first, then what begins with it, in byte order; what
 * does not match is dropped; a text given twice is one candidate. */
TB_TEST(completion, matching_by_prefix)
{
    static const char *const texts[] = {"print", "puts", "p", "pp", "Puts", "exit", "puts", NULL};
    offer source = {texts, 0};
    tb_completion *completion = make(TB_COMPLETION_PREFIX, &source);
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "x = p"), ==, 4);
    TB_TEST_EXPECT(candidate_is(completion, 0, "p"));
    TB_TEST_EXPECT_INT(tb_completion_kind_at(completion, 0), ==, TB_COMPLETION_EXACT);
    TB_TEST_EXPECT(candidate_is(completion, 1, "pp"));
    TB_TEST_EXPECT(candidate_is(completion, 2, "print"));
    TB_TEST_EXPECT(candidate_is(completion, 3, "puts"));
    TB_TEST_EXPECT_INT(tb_completion_kind_at(completion, 3), ==, TB_COMPLETION_STARTS);
    TB_TEST_EXPECT_UINT(tb_completion_total(completion), ==, 6);
    TB_TEST_EXPECT_UINT(tb_completion_start(completion), ==, 4);
    TB_TEST_EXPECT(tb_text_equal(tb_completion_common(completion), TB_TEXT("p")));
    TB_TEST_EXPECT_UINT(begin_at_end(completion, "z"), ==, 0);
    TB_TEST_EXPECT(tb_completion_is_active(completion));
    TB_TEST_EXPECT_UINT(tb_completion_common(completion).length, ==, 0);
    tb_completion_destroy(completion);
}

/* Ignoring case by Unicode's simple folding: a capital matches as its
 * small letter does, Greek and accented letters too; those that match
 * exactly rank first. */
TB_TEST(completion, matching_ignoring_case)
{
    static const char *const texts[] = {"Puts",
                                        "puts",
                                        "\xC3\x89t\xC3\xA9",                        /* Été */
                                        "\xCE\xA3\xCE\x9F\xCE\xA6\xCE\x9F\xCE\xA3", /* ΣΟΦΟΣ */
                                        "PUTS!",
                                        NULL};
    offer source = {texts, 0};
    tb_completion *completion = make(TB_COMPLETION_PREFIX_IGNORING_CASE, &source);
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "pu"), ==, 3);
    TB_TEST_EXPECT(candidate_is(completion, 0, "puts"));
    TB_TEST_EXPECT_INT(tb_completion_kind_at(completion, 0), ==, TB_COMPLETION_STARTS);
    TB_TEST_EXPECT_INT(tb_completion_kind_at(completion, 1), ==,
                       TB_COMPLETION_STARTS_IGNORING_CASE);
    TB_TEST_EXPECT(candidate_is(completion, 1, "PUTS!"));
    TB_TEST_EXPECT(candidate_is(completion, 2, "Puts"));
    /* Agreement ignoring case is not agreement: nothing is typed. */
    TB_TEST_EXPECT_UINT(tb_completion_common(completion).length, ==, 0);
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "\xC3\xA9T"), ==, 1);
    TB_TEST_EXPECT(candidate_is(completion, 0, "\xC3\x89t\xC3\xA9"));
    /* A final sigma folds as a sigma does. */
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "\xCF\x83\xCE\xBF\xCF\x86\xCE\xBF\xCF\x82"), ==,
                         1);
    TB_TEST_EXPECT_INT(tb_completion_kind_at(completion, 0), ==,
                       TB_COMPLETION_STARTS_IGNORING_CASE);
    tb_completion_destroy(completion);
}

/* The word's characters in order, others between: those together or at a
 * word's start rank higher, prefixes higher still. */
TB_TEST(completion, matching_a_subsequence)
{
    static const char *const texts[] = {"puts_string", "post", "pause_stat",  "peek",
                                        "posts",       "pst",  "ParseStatus", NULL};
    offer source = {texts, 0};
    tb_completion *completion = make(TB_COMPLETION_SUBSEQUENCE, &source);
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "pst"), ==, 6);
    TB_TEST_EXPECT(candidate_is(completion, 0, "pst"));
    TB_TEST_EXPECT_INT(tb_completion_kind_at(completion, 0), ==, TB_COMPLETION_EXACT);
    for (size_t index = 1; index < 6; index++)
    {
        TB_TEST_EXPECT_INT(tb_completion_kind_at(completion, index), ==, TB_COMPLETION_SCATTERED);
    }
    /* "s" and "t" together in "post" and "posts", at word starts in
     * "puts_string", "pause_stat" and "ParseStatus". */
    TB_TEST_EXPECT(candidate_is(completion, 5, "peek") == false);
    const tb_text last = tb_completion_at(completion, 5)->text;
    TB_TEST_EXPECT(!tb_text_equal(last, TB_TEXT("puts_string")));
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "PS"), ==, 6);
    tb_completion_destroy(completion);
}

/* The order the sources gave, when the options say to keep it, within each
 * rank. */
TB_TEST(completion, keeping_the_sources_order)
{
    static const char *const texts[] = {"zeta", "alpha", "z", "zap", NULL};
    offer source = {texts, 0};
    tb_completion_options options = {0};
    options.keep_order = true;
    tb_completion *completion = NULL;
    tb_completion_create(&options, &completion);
    tb_completion_source registered = {0};
    registered.name = "words";
    registered.function = give;
    registered.user = &source;
    TB_TEST_REQUIRE_INT(tb_completion_add_source(completion, &registered), ==, TB_COMPLETION_OK);
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "z"), ==, 3);
    TB_TEST_EXPECT(candidate_is(completion, 0, "z"));
    TB_TEST_EXPECT(candidate_is(completion, 1, "zeta"));
    TB_TEST_EXPECT(candidate_is(completion, 2, "zap"));
    tb_completion_destroy(completion);
}

/* ---------------------------------------------------------------------------
 * Choosing.
 * ------------------------------------------------------------------------- */

/* Accepting puts the candidate in place of the word, as one step of undo,
 * and ends completing; cancelling leaves the buffer alone. */
TB_TEST(completion, accepting_and_cancelling)
{
    static const char *const texts[] = {"require", "rescue", "return", NULL};
    offer source = {texts, 0};
    tb_completion *completion = make(TB_COMPLETION_PREFIX, &source);
    tb_edit_buffer *buffer = NULL;
    tb_edit_buffer_create(NULL, &buffer);
    TB_TEST_REQUIRE_INT(tb_edit_buffer_insert(buffer, TB_TEXT("x = re rest")), ==, TB_EDIT_OK);
    tb_edit_buffer_set_cursor(buffer, 6);
    TB_TEST_REQUIRE_UINT(tb_completion_begin(completion, tb_edit_buffer_text(buffer), 6), ==, 3);
    /* More than one, none selected: nothing to accept. */
    TB_TEST_EXPECT(!tb_completion_accept(completion, buffer));
    TB_TEST_EXPECT_UINT(tb_completion_selected(completion), ==, TB_COMPLETION_NONE);
    TB_TEST_EXPECT_UINT(tb_completion_select_previous(completion), ==, 2);
    TB_TEST_EXPECT_UINT(tb_completion_select_next(completion), ==, 0);
    TB_TEST_EXPECT_UINT(tb_completion_select_next(completion), ==, 1);
    TB_TEST_EXPECT(tb_completion_accept(completion, buffer));
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_text(buffer), TB_TEXT("x = rescue rest")));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 10);
    TB_TEST_EXPECT(!tb_completion_is_active(completion));
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_text(buffer), TB_TEXT("x = re rest")));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 6);

    TB_TEST_REQUIRE_UINT(tb_completion_begin(completion, tb_edit_buffer_text(buffer), 6), ==, 3);
    tb_completion_cancel(completion);
    TB_TEST_EXPECT(!tb_completion_is_active(completion));
    TB_TEST_EXPECT_UINT(tb_completion_count(completion), ==, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_text(buffer), TB_TEXT("x = re rest")));

    /* The word changed under it: refused, nothing changed. */
    TB_TEST_REQUIRE_UINT(tb_completion_begin(completion, tb_edit_buffer_text(buffer), 6), ==, 3);
    tb_completion_select(completion, 2);
    TB_TEST_REQUIRE_INT(tb_edit_buffer_replace(buffer, 4, 6, TB_TEXT("ZZ")), ==, TB_EDIT_OK);
    TB_TEST_EXPECT(!tb_completion_accept(completion, buffer));
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_text(buffer), TB_TEXT("x = ZZ rest")));
    tb_edit_buffer_destroy(buffer);
    tb_completion_destroy(completion);
}

/* What every candidate begins with is typed, stopping at a whole
 * character; the only candidate is accepted without a selection. */
TB_TEST(completion, the_common_text_and_the_only_candidate)
{
    static const char *const texts[] = {"caf\xC3\xA9", "caf\xC3\xA8", "cafeteria", NULL};
    offer source = {texts, 0};
    tb_completion *completion = make(TB_COMPLETION_PREFIX, &source);
    tb_edit_buffer *buffer = NULL;
    tb_edit_buffer_create(NULL, &buffer);
    TB_TEST_REQUIRE_INT(tb_edit_buffer_insert(buffer, TB_TEXT("c")), ==, TB_EDIT_OK);
    TB_TEST_REQUIRE_UINT(tb_completion_begin(completion, tb_edit_buffer_text(buffer), 1), ==, 3);
    TB_TEST_EXPECT(tb_completion_insert_common(completion, buffer));
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_text(buffer), TB_TEXT("caf")));
    TB_TEST_EXPECT(!tb_completion_insert_common(completion, buffer));
    TB_TEST_REQUIRE_INT(tb_edit_buffer_insert(buffer, TB_TEXT("e")), ==, TB_EDIT_OK);
    TB_TEST_REQUIRE_UINT(tb_completion_begin(completion, tb_edit_buffer_text(buffer), 4), ==, 1);
    TB_TEST_EXPECT(tb_completion_accept(completion, buffer));
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_text(buffer), TB_TEXT("cafeteria")));
    tb_edit_buffer_destroy(buffer);
    tb_completion_destroy(completion);
}

/* Typing further narrows the candidates without asking the sources again;
 * a word moved away from, or text before it changed, matches nothing. */
TB_TEST(completion, narrowing_without_asking_again)
{
    static const char *const texts[] = {"select", "send", "sort", NULL};
    offer source = {texts, 0};
    tb_completion *completion = make(TB_COMPLETION_PREFIX, &source);
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "a s"), ==, 3);
    TB_TEST_EXPECT_UINT(tb_completion_update(completion, TB_TEXT("a se"), 4), ==, 2);
    TB_TEST_EXPECT_UINT(tb_completion_update(completion, TB_TEXT("a sel"), 5), ==, 1);
    TB_TEST_EXPECT(tb_text_equal(tb_completion_word(completion), TB_TEXT("sel")));
    TB_TEST_EXPECT_UINT(tb_completion_update(completion, TB_TEXT("a s"), 3), ==, 3);
    TB_TEST_EXPECT_UINT(source.asked, ==, 1);
    TB_TEST_EXPECT_UINT(tb_completion_update(completion, TB_TEXT("a "), 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_completion_update(completion, TB_TEXT("b se"), 4), ==, 0);
    tb_completion_destroy(completion);
}

/* ---------------------------------------------------------------------------
 * Sources.
 * ------------------------------------------------------------------------- */

/* A provider of a program's own reads the request's context: the methods
 * of what is before the dot, with a description and a tag each. */
static void methods(tb_completion *completion, const tb_completion_request *request, void *user)
{
    (void)user;
    const bool after_dot = request->start > 0 && request->text.bytes[request->start - 1u] == '.';
    if (!after_dot)
    {
        return;
    }
    tb_completion_candidate candidate = TB_ZERO;
    candidate.text = TB_TEXT("length");
    candidate.display = TB_TEXT("length()");
    candidate.description = TB_TEXT("How many elements.");
    candidate.tag = TB_TEXT("method");
    (void)tb_completion_add(completion, &candidate);
    candidate.text = TB_TEXT("last");
    candidate.display = TB_LITERAL(tb_text){0};
    candidate.description = TB_LITERAL(tb_text){0};
    (void)tb_completion_add(completion, &candidate);
    candidate.text = TB_TEXT("bad\xC3");
    TB_TEST_EXPECT(!tb_completion_add(completion, &candidate));
    candidate.text = TB_LITERAL(tb_text){0};
    TB_TEST_EXPECT(!tb_completion_add(completion, &candidate));
}

TB_TEST(completion, a_custom_provider)
{
    tb_completion_options options = {0};
    options.word = tb_completion_word_identifier;
    tb_completion *completion = NULL;
    tb_completion_create(&options, &completion);
    tb_completion_source source = {0};
    source.name = "methods";
    source.description = "Methods of an array.";
    source.function = methods;
    TB_TEST_REQUIRE_INT(tb_completion_add_source(completion, &source), ==, TB_COMPLETION_OK);
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "list.l"), ==, 2);
    const tb_completion_candidate *first = tb_completion_at(completion, 0);
    TB_TEST_EXPECT(tb_text_equal(first->text, TB_TEXT("last")));
    TB_TEST_EXPECT(tb_text_equal(first->display, TB_TEXT("last")));
    TB_TEST_EXPECT(tb_text_equal(first->tag, TB_TEXT("method")));
    const tb_completion_candidate *second = tb_completion_at(completion, 1);
    TB_TEST_EXPECT(tb_text_equal(second->display, TB_TEXT("length()")));
    TB_TEST_EXPECT(tb_text_equal(second->description, TB_TEXT("How many elements.")));
    TB_TEST_EXPECT_UINT(begin_at_end(completion, "l"), ==, 0);
    tb_completion_destroy(completion);
}

/* Sources are listed, replaced by name, and removed; a bad name is refused. */
TB_TEST(completion, the_sources)
{
    static const char *const one[] = {"one", NULL};
    static const char *const two[] = {"two", NULL};
    offer first = {one, 0};
    offer second = {two, 0};
    tb_completion *completion = make(TB_COMPLETION_PREFIX, &first);
    tb_completion_source source = {0};
    source.name = "Bad Name";
    source.function = give;
    source.user = &second;
    TB_TEST_EXPECT_INT(tb_completion_add_source(completion, &source), ==,
                       TB_COMPLETION_INVALID_NAME);
    source.name = "more";
    source.description = "More words.";
    TB_TEST_REQUIRE_INT(tb_completion_add_source(completion, &source), ==, TB_COMPLETION_OK);
    TB_TEST_REQUIRE_UINT(tb_completion_source_count(completion), ==, 2);
    TB_TEST_EXPECT_STRING(tb_completion_source_at(completion, 1)->description, ==, "More words.");
    TB_TEST_EXPECT_UINT(begin_at_end(completion, ""), ==, 2);
    source.name = "words";
    TB_TEST_REQUIRE_INT(tb_completion_add_source(completion, &source), ==, TB_COMPLETION_OK);
    TB_TEST_EXPECT_UINT(tb_completion_source_count(completion), ==, 2);
    TB_TEST_EXPECT_UINT(begin_at_end(completion, ""), ==, 1);
    TB_TEST_EXPECT(tb_completion_remove_source(completion, "more"));
    TB_TEST_EXPECT(!tb_completion_remove_source(completion, "more"));
    TB_TEST_EXPECT_STRING(tb_completion_source_at(completion, 0)->name, ==, "words");
    tb_completion_destroy(completion);
    tb_completion_destroy(NULL);
}

/* ---------------------------------------------------------------------------
 * Layout.
 * ------------------------------------------------------------------------- */

/* Columns as wide as the widest display text and two cells, down then
 * across; pages of a few rows; one a row with descriptions. */
TB_TEST(completion, columns_and_pages)
{
    static const char *const texts[] = {"a1", "a2", "a3", "a4", "a5", "a6", "a7", NULL};
    offer source = {texts, 0};
    tb_completion *completion = make(TB_COMPLETION_PREFIX, &source);
    TB_TEST_REQUIRE_UINT(begin_at_end(completion, "a"), ==, 7);
    tb_completion_layout layout = {0};
    tb_completion_layout_of(completion, 12, 0, 0, false, &layout);
    TB_TEST_EXPECT_UINT(layout.column_width, ==, 4);
    TB_TEST_EXPECT_UINT(layout.columns, ==, 3);
    TB_TEST_EXPECT_UINT(layout.rows, ==, 3);
    TB_TEST_EXPECT_UINT(layout.pages, ==, 1);
    TB_TEST_EXPECT_UINT(tb_completion_layout_item(&layout, 0, 1), ==, 3);
    TB_TEST_EXPECT_UINT(tb_completion_layout_item(&layout, 2, 2), ==, TB_COMPLETION_NONE);
    tb_completion_layout_of(completion, 12, 1, 2, false, &layout);
    TB_TEST_EXPECT_UINT(layout.pages, ==, 3);
    TB_TEST_EXPECT_UINT(layout.page, ==, 2);
    TB_TEST_EXPECT_UINT(layout.first, ==, 6);
    TB_TEST_EXPECT_UINT(layout.count, ==, 1);
    TB_TEST_EXPECT_UINT(layout.rows, ==, 1);
    /* One past the last page is the last. */
    tb_completion_layout_of(completion, 12, 1, 9, false, &layout);
    TB_TEST_EXPECT_UINT(layout.page, ==, 2);
    tb_completion_layout_of(completion, 80, 4, 0, true, &layout);
    TB_TEST_EXPECT_UINT(layout.columns, ==, 1);
    TB_TEST_EXPECT_UINT(layout.rows, ==, 4);
    TB_TEST_EXPECT_UINT(layout.pages, ==, 2);
    /* Too narrow for one column: one anyway. */
    tb_completion_layout_of(completion, 1, 0, 0, false, &layout);
    TB_TEST_EXPECT_UINT(layout.columns, ==, 1);
    TB_TEST_EXPECT_UINT(layout.rows, ==, 7);
    tb_completion_destroy(completion);
}

TB_TEST(completion, names)
{
    TB_TEST_EXPECT_STRING(tb_completion_result_name(TB_COMPLETION_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_completion_result_name(TB_COMPLETION_INVALID_NAME), ==,
                          "invalid name");
    TB_TEST_EXPECT_STRING(tb_completion_result_name((tb_completion_result)42), ==,
                          "unknown result");
}

/* ---------------------------------------------------------------------------
 * Many candidates.
 * ------------------------------------------------------------------------- */

static void many(tb_completion *completion, const tb_completion_request *request, void *user)
{
    const size_t *count = (const size_t *)user;
    tb_text_builder text = TB_TEXT_BUILDER_INIT;
    (void)request;
    for (size_t index = 0; index < *count; index++)
    {
        tb_text_builder_truncate(&text, 0);
        (void)tb_text_builder_append_format(&text, "name_%zu", index % (*count / 2u));
        tb_completion_candidate candidate = TB_ZERO;
        candidate.text = tb_text_builder_text(&text);
        (void)tb_completion_add(completion, &candidate);
    }
    tb_text_builder_release(&text);
}

/* A hundred thousand candidates, half of them given twice, are matched,
 * ranked and laid out in a time that grows as n log n: a quadratic step
 * would take minutes here. Every block goes back to the allocator. */
TB_TEST(completion, a_hundred_thousand_candidates)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    size_t count = 100000;
    tb_completion_options options = {0};
    options.allocator = &allocator;
    options.matching = TB_COMPLETION_SUBSEQUENCE;
    tb_completion *completion = NULL;
    tb_completion_create(&options, &completion);
    tb_completion_source source = {0};
    source.name = "many";
    source.function = many;
    source.user = &count;
    TB_TEST_REQUIRE_INT(tb_completion_add_source(completion, &source), ==, TB_COMPLETION_OK);
    TB_TEST_EXPECT_UINT(begin_at_end(completion, "name_"), ==, 50000);
    TB_TEST_EXPECT_UINT(tb_completion_total(completion), ==, 50000);
    TB_TEST_EXPECT(candidate_is(completion, 0, "name_0"));
    /* The numbers below 50000 with 4, 9, 9 and 9 in order in them; the
     * word itself first. */
    TB_TEST_EXPECT_UINT(tb_completion_update(completion, TB_TEXT("name_4999"), 9), ==, 41);
    TB_TEST_EXPECT(candidate_is(completion, 0, "name_4999"));
    /* Those with a 9: all but the 5 * 9^4 without one. */
    TB_TEST_EXPECT_UINT(begin_at_end(completion, "n9"), ==, 50000 - 5 * 9 * 9 * 9 * 9);
    tb_completion_layout layout = {0};
    tb_completion_layout_of(completion, 80, 20, 0, false, &layout);
    TB_TEST_EXPECT_UINT(layout.rows, ==, 20);
    tb_completion_destroy(completion);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}
