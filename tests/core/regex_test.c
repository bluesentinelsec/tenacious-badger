/* A regular expression is compiled once and matched many times, so its
 * promises are of two kinds. What it accepts: the syntax of the safe subset,
 * every other form refused when it is compiled with where and why. And what
 * it finds: the leftmost-first match and its groups, on character boundaries,
 * in time linear in the text. The tables here state the matches, written as
 * every match of the pattern in order, each as `[whole|group 1|...]` with `~`
 * for a group that did not take part. A random test compares the matcher
 * with a backtracking reference written here, which is slow and obviously
 * right on the patterns it is given. */
#include "badger/regex.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/text_builder.h"
#include "badger/utf8.h"
#include "test_allocator.h"

#include <string.h>

#define MATCH_LIMIT 16
#define GROUP_LIMIT 8

/* Compiles a pattern that must compile, ending the case with the error when
 * it does not. */
static tb_regex *compile(const char *pattern, uint32_t flags)
{
    tb_regex *regex = NULL;
    tb_regex_error error = TB_REGEX_ERROR_INIT;
    const tb_regex_options options = {flags, 0};
    const tb_regex_result result =
        tb_regex_compile(NULL, tb_text_from_cstr(pattern), &options, &regex, &error);

    if (result != TB_REGEX_OK)
    {
        TB_TEST_FAIL("'%s' did not compile: %s at %zu: %s", pattern, tb_regex_result_name(result),
                     error.offset, error.message);
    }
    return regex;
}

/* Every match of a compiled pattern in a text, as the tables write them. */
static void describe_matches(tb_regex *regex, tb_text input, tb_text_builder *description)
{
    tb_regex_matcher *const matcher = tb_regex_matcher_create(NULL, regex);
    tb_regex_span groups[GROUP_LIMIT] = {{0, 0}};
    const size_t group_count =
        tb_regex_group_count(regex) < GROUP_LIMIT ? tb_regex_group_count(regex) : GROUP_LIMIT;
    tb_regex_iterator iterator = tb_regex_iterate(matcher, input);
    size_t matches = 0;

    while (matches < MATCH_LIMIT && tb_regex_next(&iterator, groups, group_count))
    {
        tb_text_builder_append_byte(description, '[');
        for (size_t group = 0; group < group_count; group++)
        {
            if (group > 0)
            {
                tb_text_builder_append_byte(description, '|');
            }
            if (tb_regex_span_found(groups[group]))
            {
                tb_text_builder_append(description, tb_regex_span_text(input, groups[group]));
            }
            else
            {
                tb_text_builder_append_byte(description, '~');
            }
        }
        tb_text_builder_append_byte(description, ']');
        matches++;
    }
    tb_regex_matcher_destroy(matcher);
}

typedef struct match_row
{
    const char *pattern;
    uint32_t flags;
    const char *input;
    const char *expected; /* Every match; "" for none. */
} match_row;

static void expect_rows(const match_row *rows, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        const match_row row = rows[index];
        tb_text_builder description = TB_TEXT_BUILDER_INIT;

        TB_TEST_CONTEXT("/%s/ (flags 0x%X) on \"%s\"", row.pattern, (unsigned)row.flags, row.input);
        tb_regex *const regex = compile(row.pattern, row.flags);
        describe_matches(regex, tb_text_from_cstr(row.input), &description);
        TB_TEST_EXPECT_STRING(tb_text_builder_cstr(&description), ==, row.expected);
        tb_text_builder_release(&description);
        tb_regex_destroy(regex);
    }
}

/* --- the syntax it accepts ---------------------------------------------------------- */

TB_TEST(core_regex, literals_concatenation_and_alternation_match_leftmost_first)
{
    static const match_row rows[] = {
        {"abc", 0, "xabcxxabc", "[abc][abc]"},
        {"abc", 0, "ab", ""},
        {"a|b", 0, "cab", "[a][b]"},
        /* The first alternative that leads to a match is the one taken, as a
         * backtracking matcher takes it, not the longest. */
        {"a|ab", 0, "ab", "[a]"},
        {"ab|a", 0, "ab", "[ab]"},
        {"(a|ab)(c|bcd)(d*)", 0, "abcd", "[abcd|a|bcd|]"},
        {"cat|dog|bird", 0, "a dog, a cat", "[dog][cat]"},
        {"a||b", 0, "b", "[][]"},
        {"\\.\\*\\+\\?\\(\\)\\[\\]\\{\\}\\|\\\\\\^\\$", 0, "x.*+?()[]{}|\\^$", "[.*+?()[]{}|\\^$]"},
        {"\\x41\\x{1F9A1}\\t", 0, "A\xF0\x9F\xA6\xA1\t", "[A\xF0\x9F\xA6\xA1\t]"},
        {"a\\0b", 0, "a", ""},
        {"}", 0, "}", "[}]"},
        {"]", 0, "]", "[]]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, quantifiers_repeat_greedily_or_lazily_with_counts)
{
    static const match_row rows[] = {
        {"a*", 0, "aaab", "[aaa][]"},
        {"a+", 0, "baaab", "[aaa]"},
        {"ba?", 0, "bab", "[ba][b]"},
        {"a*?", 0, "aa", "[][][]"},
        {"a+?", 0, "aaa", "[a][a][a]"},
        {"a??b", 0, "ab", "[ab]"},
        {"<.+>", 0, "<a><b>", "[<a><b>]"},
        {"<.+?>", 0, "<a><b>", "[<a>][<b>]"},
        {"a{3}", 0, "aaaaaaa", "[aaa][aaa]"},
        {"a{2,}", 0, "a aa aaaa", "[aa][aaaa]"},
        {"a{2,3}", 0, "aaaaa", "[aaa][aa]"},
        {"a{2,3}?", 0, "aaaaa", "[aa][aa]"},
        {"a{0}b", 0, "ab", "[b]"},
        {"a{0,0}", 0, "a", "[][]"},
        {"(?:ab){2}", 0, "abababab", "[abab][abab]"},
        {"(ab)+", 0, "ababx", "[abab|ab]"},
        {"(a|b){2,3}", 0, "abba", "[abb|b]"},
        {"x(?:y|z)*?w", 0, "xyzw", "[xyzw]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, classes_and_their_escapes_match_one_character)
{
    static const match_row rows[] = {
        {"[abc]+", 0, "xcabx", "[cab]"},
        {"[^abc]+", 0, "abxyc", "[xy]"},
        {"[a-c]+", 0, "dabcd", "[abc]"},
        {"[]a]+", 0, "]a]", "[]a]]"},
        {"[^]a]", 0, "]ab", "[b]"},
        {"[a-]+", 0, "a-b", "[a-]"},
        {"[\\d.]+", 0, "v1.25!", "[1.25]"},
        {"[\\]\\-\\\\]+", 0, "]-\\", "[]-\\]"},
        {"[[:alpha:]]+", 0, "12ab34", "[ab]"},
        {"[[:^digit:][:space:]]+", 0, "a 1", "[a ]"},
        {"[^\\D]+", 0, "a12b", "[12]"},
        {"\\d+", 0, "a12b", "[12]"},
        {"\\D+", 0, "a12b", "[a][b]"},
        {"\\w+", 0, "hi_9 there", "[hi_9][there]"},
        {"\\W+", 0, "hi, there", "[, ]"},
        {"\\s+", 0, "a \t\n\r\f\vb", "[ \t\n\r\f\v]"},
        {"\\S+", 0, "a b", "[a][b]"},
        {"a.c", 0, "abc a\nc", "[abc]"},
        {"[\\x{E9}-\\x{EB}]+", 0, "e\xC3\xA9\xC3\xAA\xC3\xABz", "[\xC3\xA9\xC3\xAA\xC3\xAB]"},
        {"[\\p{Greek}\\d]+", 0,
         "x\xCE\xB1"
         "1\xCE\xB2y",
         "[\xCE\xB1"
         "1\xCE\xB2]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, anchors_and_word_boundaries_match_positions)
{
    static const match_row rows[] = {
        {"^a", 0, "aa", "[a]"},
        {"a$", 0, "aa", "[a]"},
        /* Without the multiline flag, $ is the end of the text alone: no
         * newline before the end is passed over, as in RE2 and Rust. */
        {"a$", 0, "a\n", ""},
        {"\\Aa", 0, "aa", "[a]"},
        {"a\\z", 0, "aa", "[a]"},
        {"^$", 0, "", "[]"},
        {"^", 0, "ab", "[]"},
        {"$", 0, "ab", "[]"},
        {"\\bfoo\\b", 0, "foo foobar barfoo foo", "[foo][foo]"},
        {"\\Bo\\B", 0, "foo boo o", "[o][o]"},
        {"\\b", 0, "ab cd", "[][][][]"},
        {"^\\w+$", TB_REGEX_MULTILINE, "one\ntwo\n", "[one][two]"},
        {"(?m)^", 0, "a\nb\n", "[][][]"},
        {"(?m)$", 0, "a\nb", "[][]"},
        {"(?m)\\Aa", 0, "a\na", "[a]"},
        {"(?m)a\\z", 0, "a\na", "[a]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, groups_capture_by_number_and_by_name_and_may_not_take_part)
{
    static const match_row rows[] = {
        {"(a)(b)?", 0, "ab a", "[ab|a|b][a|a|~]"},
        {"(?:a)(b)", 0, "ab", "[ab|b]"},
        {"(?<year>\\d{4})-(?P<month>\\d\\d)-(?'day'\\d\\d)", 0, "on 2026-12-20.",
         "[2026-12-20|2026|12|20]"},
        {"(a)|(b)", 0, "ba", "[b|~|b][a|a|~]"},
        {"((a)|(b))+", 0, "ab", "[ab|b|a|b]"},
        {"(a(b(c)))", 0, "abc", "[abc|abc|bc|c]"},
        {"(a*)*", 0, "b", "[|][|]"},
        {"(a*)+", 0, "b", "[|][|]"},
        {"(a|)+b", 0, "aab", "[aab|a]"},
        {"()", 0, "", "[|]"},
        {"(x)?y", 0, "y", "[y|~]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, a_bounded_lookahead_tests_what_follows_without_taking_it)
{
    static const match_row rows[] = {
        {"foo(?=bar)", 0, "foobaz foobar", "[foo]"},
        {"foo(?!bar)\\w+", 0, "foobar foobaz", "[foobaz]"},
        {"\\w+(?=,)", 0, "one, two, three", "[one][two]"},
        {"\\b(?=\\d{3}\\b)\\d+", 0, "12 345 6789", "[345]"},
        {"(?=\\d{3}\\b)\\d+", 0, "12 345 6789", "[345][789]"},
        {"(?!a)\\w", 0, "abc", "[b][c]"},
        {"a(?=b|c{2,5})", 0, "ab acc ac", "[a][a]"},
        {"(?=a{0,256})", 0, "", "[]"},
        {"x(?=)", 0, "x", "[x]"},
        {"(?:a(?=b))+", 0, "abab", "[a][a]"},
        {"q(?=\\p{Greek})", 0, "q\xCE\xB1 qa", "[q]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, flags_are_set_by_options_or_inline_for_the_rest_of_a_group)
{
    static const match_row rows[] = {
        {"abc", TB_REGEX_IGNORE_CASE, "xAbC", "[AbC]"},
        {"(?i)abc", 0, "ABC", "[ABC]"},
        {"a(?i)b", 0, "aB AB", "[aB]"},
        {"(?i:a)b", 0, "Ab AB", "[Ab]"},
        {"(?i)a(?-i)b", 0, "AB Ab", "[Ab]"},
        {"((?i)a)b", 0, "Ab AB", "[Ab|A]"},
        {"a.b", TB_REGEX_DOT_ALL, "a\nb", "[a\nb]"},
        {"(?s)a.b", 0, "a\nb", "[a\nb]"},
        {"(?s-s)a.b", 0, "a\nb", ""},
        {"(?ms)^.$", 0, "a\nb", "[a][b]"},
        {"\\w+", TB_REGEX_UNICODE_CLASSES, "h\xC3\xA9llo", "[h\xC3\xA9llo]"},
        {"(?u)\\d+", 0, "\xD9\xA1\xD9\xA2", "[\xD9\xA1\xD9\xA2]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

/* --- the syntax it refuses -------------------------------------------------------- */

typedef struct refusal_row
{
    const char *pattern;
    tb_regex_result result;
    size_t offset;
    size_t length;
} refusal_row;

TB_TEST(core_regex, every_unsafe_or_unknown_form_is_refused_where_it_is_written)
{
    static const refusal_row rows[] = {
        /* Forms that need a backtracking matcher. */
        {"(a)\\1", TB_REGEX_UNSUPPORTED, 3, 2},
        {"(?<n>a)\\k<n>", TB_REGEX_UNSUPPORTED, 7, 2},
        {"(a)\\g1", TB_REGEX_UNSUPPORTED, 3, 2},
        {"(?P<n>a)(?P=n)", TB_REGEX_UNSUPPORTED, 8, 4},
        {"(?R)", TB_REGEX_UNSUPPORTED, 0, 3},
        {"(a)(?1)", TB_REGEX_UNSUPPORTED, 3, 3},
        {"(?&name)", TB_REGEX_UNSUPPORTED, 0, 3},
        {"(?P>name)", TB_REGEX_UNSUPPORTED, 0, 4},
        {"(?(1)a|b)", TB_REGEX_UNSUPPORTED, 0, 3},
        {"(?<=a)b", TB_REGEX_UNSUPPORTED, 0, 4},
        {"(?<!a)b", TB_REGEX_UNSUPPORTED, 0, 4},
        {"(?>a)", TB_REGEX_UNSUPPORTED, 0, 3},
        {"a++", TB_REGEX_UNSUPPORTED, 1, 2},
        {"(?=a*)", TB_REGEX_UNBOUNDED, 0, 6},
        {"(?!a{257})", TB_REGEX_UNBOUNDED, 0, 10},
        {"(?=(a))", TB_REGEX_UNSUPPORTED, 3, 1},
        {"(?=a(?=b))", TB_REGEX_UNSUPPORTED, 4, 3},
        {"\\Z", TB_REGEX_UNSUPPORTED, 0, 2},
        {"\\G", TB_REGEX_UNSUPPORTED, 0, 2},
        {"\\C", TB_REGEX_UNSUPPORTED, 0, 2},
        {"\\012", TB_REGEX_UNSUPPORTED, 0, 3},
        {"(?x)a", TB_REGEX_UNSUPPORTED, 2, 1},
        {"(?#note)", TB_REGEX_UNSUPPORTED, 0, 3},
        /* Mistakes. */
        {"(abc", TB_REGEX_SYNTAX, 0, 1},
        {"abc)", TB_REGEX_SYNTAX, 3, 1},
        {"[abc", TB_REGEX_SYNTAX, 0, 1},
        {"[z-a]", TB_REGEX_SYNTAX, 1, 3},
        {"[\\d-z]", TB_REGEX_SYNTAX, 1, 3},
        {"*a", TB_REGEX_SYNTAX, 0, 1},
        {"a|*", TB_REGEX_SYNTAX, 2, 1},
        {"a**", TB_REGEX_SYNTAX, 2, 1},
        {"a{3,2}", TB_REGEX_SYNTAX, 1, 5},
        {"^*", TB_REGEX_SYNTAX, 1, 1},
        {"(?=a)*", TB_REGEX_SYNTAX, 5, 1},
        {"\\q", TB_REGEX_SYNTAX, 0, 2},
        {"\\", TB_REGEX_SYNTAX, 0, 1},
        {"\\x{110000}", TB_REGEX_SYNTAX, 0, 10},
        {"\\x{D800}", TB_REGEX_SYNTAX, 0, 8},
        {"\\xZ", TB_REGEX_SYNTAX, 0, 2},
        {"(?<>a)", TB_REGEX_SYNTAX, 0, 4},
        {"(?<1a>a)", TB_REGEX_SYNTAX, 0, 6},
        {"a{,3}", TB_REGEX_SYNTAX, 1, 1},
        {"a{x}", TB_REGEX_SYNTAX, 1, 1},
        {"[\\b]", TB_REGEX_SYNTAX, 1, 2},
        {"[[:alpah:]]", TB_REGEX_UNKNOWN_PROPERTY, 1, 9},
        {"\\p{Klingon}", TB_REGEX_UNKNOWN_PROPERTY, 0, 11},
        {"\\p{L", TB_REGEX_SYNTAX, 0, 4},
        {"(?<n>a)(?<n>b)", TB_REGEX_DUPLICATE_NAME, 10, 1},
        {"a{1001}", TB_REGEX_TOO_LARGE, 1, 6},
        {"a{2,1001}", TB_REGEX_TOO_LARGE, 1, 8},
        {"(?:a{1000}){1000}", TB_REGEX_TOO_LARGE, 0, 17},
        {"a\xFF", TB_REGEX_INVALID_UTF8, 1, 1},
    };

    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        const refusal_row row = rows[index];
        tb_regex *regex = (tb_regex *)(void *)&regex;
        tb_regex_error error = TB_REGEX_ERROR_INIT;

        TB_TEST_CONTEXT("/%s/", row.pattern);
        const tb_regex_result result =
            tb_regex_compile(NULL, tb_text_from_cstr(row.pattern), NULL, &regex, &error);
        TB_TEST_EXPECT_STRING(tb_regex_result_name(result), ==, tb_regex_result_name(row.result));
        TB_TEST_EXPECT_STRING(tb_regex_result_name(error.result), ==,
                              tb_regex_result_name(row.result));
        TB_TEST_EXPECT_UINT(error.offset, ==, row.offset);
        TB_TEST_EXPECT_UINT(error.length, ==, row.length);
        /* Every refusal says why, and what to write instead where there is
         * something; a refused compile leaves nothing to free. */
        TB_TEST_EXPECT_UINT(tb_str_length(error.message), >, 20);
        TB_TEST_EXPECT_POINTER(regex, ==, NULL);
    }
}

TB_TEST(core_regex, a_refusal_needs_no_error_to_be_reported_and_options_are_checked)
{
    tb_regex *regex = NULL;
    tb_regex_error error = TB_REGEX_ERROR_INIT;
    const tb_regex_options unknown_flag = {1u << 20, 0};
    const tb_regex_options huge_limit = {0, (size_t)TB_REGEX_PROGRAM_LIMIT_MAXIMUM + 1};
    const tb_regex_options small_limit = {0, 8};

    TB_TEST_EXPECT_INT(tb_regex_compile(NULL, TB_TEXT("("), NULL, &regex, NULL), ==,
                       TB_REGEX_SYNTAX);
    TB_TEST_EXPECT_INT(tb_regex_compile(NULL, TB_TEXT("a"), &unknown_flag, &regex, &error), ==,
                       TB_REGEX_INVALID_OPTIONS);
    TB_TEST_EXPECT_INT(tb_regex_compile(NULL, TB_TEXT("a"), &huge_limit, &regex, &error), ==,
                       TB_REGEX_INVALID_OPTIONS);
    /* A program limit of the caller's own refuses what the default allows. */
    TB_TEST_EXPECT_INT(tb_regex_compile(NULL, TB_TEXT("abcdefghij"), &small_limit, &regex, &error),
                       ==, TB_REGEX_TOO_LARGE);
    /* It points at the character that would not fit. */
    TB_TEST_EXPECT_UINT(error.offset, ==, 7);
    TB_TEST_EXPECT_INT(tb_regex_compile(NULL, TB_TEXT("abcdefghij"), NULL, &regex, &error), ==,
                       TB_REGEX_OK);
    tb_regex_destroy(regex);
    TB_TEST_EXPECT_STRING(tb_regex_result_name((tb_regex_result)99), ==, "TB_REGEX_UNKNOWN_RESULT");
}

/* Builds `count` nested groups around `a`. */
static void nest(char *pattern, size_t capacity, size_t count)
{
    size_t used = 0;

    TB_TEST_REQUIRE_UINT(count * 4 + 2, <, capacity);
    for (size_t index = 0; index < count; index++)
    {
        memcpy(pattern + used, "(?:", 3);
        used += 3;
    }
    pattern[used++] = 'a';
    for (size_t index = 0; index < count; index++)
    {
        pattern[used++] = ')';
    }
    pattern[used] = '\0';
}

TB_TEST(core_regex, the_limits_are_reached_exactly_and_refused_one_past)
{
    char pattern[2048] = {0};
    tb_regex *regex = NULL;
    tb_regex_error error = TB_REGEX_ERROR_INIT;

    nest(pattern, sizeof(pattern), TB_REGEX_NESTING_LIMIT);
    regex = compile(pattern, 0);
    TB_TEST_EXPECT(tb_regex_search(regex, TB_TEXT("a"), NULL, 0));
    tb_regex_destroy(regex);
    nest(pattern, sizeof(pattern), TB_REGEX_NESTING_LIMIT + 1);
    TB_TEST_EXPECT_INT(tb_regex_compile(NULL, tb_text_from_cstr(pattern), NULL, &regex, &error), ==,
                       TB_REGEX_TOO_LARGE);
    TB_TEST_EXPECT_UINT(error.offset, ==, TB_REGEX_NESTING_LIMIT * 3);

    regex = compile("a{1000}", 0);
    TB_TEST_EXPECT_UINT(tb_regex_group_count(regex), ==, 1);
    tb_regex_destroy(regex);
    regex = compile("a{0,1000}b{1000,}", 0);
    tb_regex_destroy(regex);

    /* A thousand groups, and one more. */
    size_t used = 0;
    for (size_t group = 0; group < TB_REGEX_GROUP_LIMIT; group++)
    {
        pattern[used++] = '(';
        pattern[used++] = ')';
    }
    pattern[used] = '\0';
    regex = compile(pattern, 0);
    TB_TEST_EXPECT_UINT(tb_regex_group_count(regex), ==, TB_REGEX_GROUP_LIMIT + 1);
    tb_regex_destroy(regex);
    pattern[used++] = '(';
    pattern[used++] = ')';
    pattern[used] = '\0';
    TB_TEST_EXPECT_INT(tb_regex_compile(NULL, tb_text_from_cstr(pattern), NULL, &regex, &error), ==,
                       TB_REGEX_TOO_LARGE);

    /* A lookahead of exactly the limit, and one character more. */
    regex = compile("(?=a{256})", 0);
    tb_regex_destroy(regex);
    TB_TEST_EXPECT_INT(tb_regex_compile(NULL, TB_TEXT("(?=a{256}b?)"), NULL, &regex, &error), ==,
                       TB_REGEX_UNBOUNDED);
}

TB_TEST(core_regex, the_empty_pattern_and_the_empty_text_match_as_documented)
{
    static const match_row rows[] = {
        {"", 0, "", "[]"},
        {"", 0, "ab", "[][][]"},
        {"", 0, "\xC3\xA9\xF0\x9F\xA6\xA1", "[][][]"},
        {"a", 0, "", ""},
        {"a*", 0, "", "[]"},
        {"x*", 0, "ab", "[][][]"},
        {"\\w*", 0, "ab cd", "[ab][cd]"},
        {"(?:)", 0, "a", "[][]"},
        {"|", 0, "a", "[][]"},
        {"()|a", 0, "a", "[|][|]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

/* --- matches on code points ---------------------------------------------------------- */

TB_TEST(core_regex, matches_over_two_three_and_four_byte_text_take_whole_characters)
{
    static const match_row rows[] = {
        /* é is 2 bytes, 漢 is 3, the badger is 4. */
        {".", 0, "\xC3\xA9\xE6\xBC\xA2\xF0\x9F\xA6\xA1",
         "[\xC3\xA9][\xE6\xBC\xA2][\xF0\x9F\xA6\xA1]"},
        {"..", 0,
         "a\xC3\xA9"
         "b",
         "[a\xC3\xA9]"},
        {"[^a]", 0, "a\xF0\x9F\xA6\xA1", "[\xF0\x9F\xA6\xA1]"},
        {"\xF0\x9F\xA6\xA1+", 0, "x\xF0\x9F\xA6\xA1\xF0\x9F\xA6\xA1y",
         "[\xF0\x9F\xA6\xA1\xF0\x9F\xA6\xA1]"},
        {"\\x{1F9A1}{2}", 0, "\xF0\x9F\xA6\xA1\xF0\x9F\xA6\xA1\xF0\x9F\xA6\xA1",
         "[\xF0\x9F\xA6\xA1\xF0\x9F\xA6\xA1]"},
        {"\xE6\xBC\xA2(\xE5\xAD\x97)?", 0, "\xE6\xBC\xA2\xE5\xAD\x97",
         "[\xE6\xBC\xA2\xE5\xAD\x97|\xE5\xAD\x97]"},
        {"[\xC3\xA9\xE6\xBC\xA2]+", 0,
         "a\xC3\xA9\xE6\xBC\xA2"
         "b",
         "[\xC3\xA9\xE6\xBC\xA2]"},
        {"\\W", 0, "\xC3\xA9", "[\xC3\xA9]"},
        {"(?u)\\b\\w+\\b", 0, "\xD0\xBC\xD0\xB8\xD1\x80 peace",
         "[\xD0\xBC\xD0\xB8\xD1\x80][peace]"},
        /* A mixed-script line: Latin, Greek, Cyrillic, Han, an emoji. */
        {"\\p{Greek}+|\\p{Cyrillic}+|\\p{Han}+", 0,
         "a\xCE\xB1\xCE\xB2 \xD0\xB4\xD0\xB0 \xE6\xBC\xA2\xE5\xAD\x97 \xF0\x9F\xA6\xA1",
         "[\xCE\xB1\xCE\xB2][\xD0\xB4\xD0\xB0][\xE6\xBC\xA2\xE5\xAD\x97]"},
        {"\xEF\xBF\xBD", 0,
         "a\xEF\xBF\xBD"
         "b",
         "[\xEF\xBF\xBD]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, bytes_that_are_not_utf8_match_nothing_so_a_match_is_always_utf8)
{
    static const match_row rows[] = {
        {".", 0,
         "a\xFF"
         "b",
         "[a][b]"},
        {"(?s).+", 0,
         "ab\xFF"
         "cd",
         "[ab][cd]"},
        {"[^a]+", 0,
         "b\xC3"
         "c",
         "[b][c]"},
        {"\\W+", 0, "!\xED\xA0\x80?", "[!][?]"},
        {"\\P{L}+", 0,
         "1\xF4\x90\x80\x80"
         "2",
         "[1][2]"},
        /* U+FFFD is a character like any other; an invalid byte is not it. */
        {"\xEF\xBF\xBD", 0, "\xFF\xEF\xBF\xBD", "[\xEF\xBF\xBD]"},
        {"a.b", 0,
         "a\xC3\xA9"
         "b a\xC3"
         "b",
         "[a\xC3\xA9"
         "b]"},
        {"x*", 0, "\xFF", "[][]"},
    };

    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        const match_row row = rows[index];
        tb_regex *const regex = compile(row.pattern, row.flags);
        tb_regex_matcher *const matcher = tb_regex_matcher_create(NULL, regex);
        const tb_text input = tb_text_from_cstr(row.input);
        tb_regex_iterator iterator = tb_regex_iterate(matcher, input);
        tb_regex_span span = {0, 0};

        TB_TEST_CONTEXT("/%s/ on row %zu", row.pattern, index);
        while (tb_regex_next(&iterator, &span, 1))
        {
            const tb_text text = tb_regex_span_text(input, span);
            size_t invalid = 0;

            TB_TEST_EXPECT(tb_utf8_validate(text.bytes, text.length, &invalid));
        }
        tb_regex_matcher_destroy(matcher);
        tb_regex_destroy(regex);
    }
    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, unicode_properties_and_scripts_match_their_characters)
{
    static const match_row rows[] = {
        {"\\p{L}+", 0, "1a\xC3\xA9\xCE\xB1\xE6\xBC\xA2!", "[a\xC3\xA9\xCE\xB1\xE6\xBC\xA2]"},
        {"\\pL+", 0, "ab1", "[ab]"},
        {"\\p{Lu}", 0, "aB\xC3\x89", "[B][\xC3\x89]"},
        {"\\p{Ll}+", 0, "AbcD", "[bc]"},
        {"\\p{N}+", 0,
         "a1\xD9\xA2\xE2\x85\xA2"
         "b",
         "[1\xD9\xA2\xE2\x85\xA2]"},
        {"\\p{Nd}+", 0,
         "\xE2\x85\xA2"
         "12",
         "[12]"},
        {"\\p{P}+", 0,
         "a,.\xE3\x80\x82\xC2\xBF"
         "b",
         "[,.\xE3\x80\x82\xC2\xBF]"},
        {"\\P{L}+", 0, "ab12cd", "[12]"},
        {"\\p{^L}+", 0, "ab12cd", "[12]"},
        {"\\p{S}", 0, "a+$", "[+][$]"},
        {"\\p{Zs}", 0, "a b\xC2\xA0", "[ ][\xC2\xA0]"},
        {"\\p{Greek}+", 0, "abc \xCE\xB1\xCE\xB2\xCE\xB3 def", "[\xCE\xB1\xCE\xB2\xCE\xB3]"},
        {"\\p{Script=Latin}+", 0, "ab\xCE\xB1", "[ab]"},
        {"\\p{sc=Cyrillic}", 0, "\xD0\x96", "[\xD0\x96]"},
        {"\\p{gc=Lu}", 0, "aB", "[B]"},
        {"\\p{General_Category=Nd}", 0, "x7", "[7]"},
        {"\\p{Hiragana}\\p{Katakana}", 0, "\xE3\x81\x82\xE3\x82\xA2", "[\xE3\x81\x82\xE3\x82\xA2]"},
        {"\\p{Hangul}", 0, "\xED\x95\x9C", "[\xED\x95\x9C]"},
        {"\\p{Arabic}", 0, "\xD8\xB9", "[\xD8\xB9]"},
        {"\\p{Hebrew}", 0, "\xD7\xA9", "[\xD7\xA9]"},
        {"\\p{Devanagari}", 0, "\xE0\xA4\x95", "[\xE0\xA4\x95]"},
        {"\\p{Thai}", 0, "\xE0\xB8\x81", "[\xE0\xB8\x81]"},
        {"\\p{Common}", 0, "a1", "[1]"},
        {"\\p{Any}+", 0, "a\xF0\x9F\xA6\xA1", "[a\xF0\x9F\xA6\xA1]"},
        {"\\p{ASCII}+", 0, "ab\xC3\xA9", "[ab]"},
        /* Names are matched loosely, as Unicode says: case, spaces, hyphens
         * and underscores are ignored, and "Is" may come first. */
        {"\\p{ isgreek }", 0, "\xCE\xB1", "[\xCE\xB1]"},
        {"\\p{letter}", 0, "a", "[a]"},
        {"\\p{Decimal_Number}", 0, "5", "[5]"},
        {"\\p{L}", 0, "\xF0\x9D\x90\x80", "[\xF0\x9D\x90\x80]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, case_is_ignored_by_simple_unicode_folding_on_ascii_and_beyond)
{
    static const match_row rows[] = {
        {"(?i)k", 0, "kK\xE2\x84\xAA", "[k][K][\xE2\x84\xAA]"},
        {"(?i)\xE2\x84\xAA", 0, "kK", "[k][K]"},
        {"(?i)\xCF\x83", 0, "\xCF\x83\xCE\xA3\xCF\x82", "[\xCF\x83][\xCE\xA3][\xCF\x82]"},
        {"(?i)\xC3\x9F", 0,
         "\xC3\x9F\xE1\xBA\x9E"
         "ss",
         "[\xC3\x9F][\xE1\xBA\x9E]"},
        {"(?i)stra\xC3\x9F"
         "e",
         0,
         "STRASSE Stra\xC3\x9F"
         "e STRA\xE1\xBA\x9E"
         "E",
         "[Stra\xC3\x9F"
         "e][STRA\xE1\xBA\x9E"
         "E]"},
        {"(?i)[a-z]+", 0, "Hello\xE2\x84\xAA", "[Hello\xE2\x84\xAA]"},
        {"(?i)[^a-z]", 0, "A1", "[1]"},
        {"(?i)\xD0\xB4", 0, "\xD0\x94", "[\xD0\x94]"},
        {"(?i)\xC3\xA9", 0, "\xC3\x89", "[\xC3\x89]"},
        {"(?i)\\p{Lu}", 0, "a", "[a]"},
        {"(?i)\xF0\x90\x90\x80", 0, "\xF0\x90\x90\xA8", "[\xF0\x90\x90\xA8]"},
        {"(?i)\\x{1F9A1}", 0, "\xF0\x9F\xA6\xA1", "[\xF0\x9F\xA6\xA1]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

TB_TEST(core_regex, the_word_classes_are_ascii_unless_the_unicode_flag_is_set)
{
    static const match_row rows[] = {
        {"\\w+", 0, "h\xC3\xA9llo", "[h][llo]"},
        {"\\d", 0, "\xD9\xA1", ""},
        {"\\s", 0, "\xC2\xA0", ""},
        /* By the ASCII policy, é is not a word character, so a word
         * boundary falls on each side of it. */
        {"\\bl", 0, "h\xC3\xA9llo", "[l]"},
        {"\\b\xC3\xA9", 0, "h\xC3\xA9llo", "[\xC3\xA9]"},
        {"\\w+", TB_REGEX_UNICODE_CLASSES, "h\xC3\xA9llo w\xC3\xB6rld",
         "[h\xC3\xA9llo][w\xC3\xB6rld]"},
        {"\\d+", TB_REGEX_UNICODE_CLASSES, "\xD9\xA1\xD9\xA2", "[\xD9\xA1\xD9\xA2]"},
        {"\\s", TB_REGEX_UNICODE_CLASSES, "\xC2\xA0", "[\xC2\xA0]"},
        {"\\bl", TB_REGEX_UNICODE_CLASSES, "h\xC3\xA9llo", ""},
        {"\\B\xC3\xA9", TB_REGEX_UNICODE_CLASSES, "h\xC3\xA9llo", "[\xC3\xA9]"},
        {"\\b.", TB_REGEX_UNICODE_CLASSES, "\xCE\xB1\xCE\xB2 \xCE\xB3", "[\xCE\xB1][ ][\xCE\xB3]"},
    };

    expect_rows(rows, TB_TEST_COUNT_OF(rows));
}

/* --- the interface -------------------------------------------------------------- */

TB_TEST(core_regex, a_compiled_pattern_knows_its_text_and_its_groups_by_number_and_name)
{
    tb_regex *const regex = compile("(?<key>\\w+)=(\\w+)(?P<end>;)?", 0);

    TB_TEST_EXPECT(
        tb_text_equal(tb_regex_pattern(regex), TB_TEXT("(?<key>\\w+)=(\\w+)(?P<end>;)?")));
    TB_TEST_EXPECT_UINT(tb_regex_group_count(regex), ==, 4);
    TB_TEST_EXPECT_UINT(tb_regex_group_index(regex, TB_TEXT("key")), ==, 1);
    TB_TEST_EXPECT_UINT(tb_regex_group_index(regex, TB_TEXT("end")), ==, 3);
    TB_TEST_EXPECT_UINT(tb_regex_group_index(regex, TB_TEXT("ke")), ==, TB_REGEX_NO_GROUP);
    TB_TEST_EXPECT_UINT(tb_regex_group_index(regex, TB_TEXT("")), ==, TB_REGEX_NO_GROUP);
    TB_TEST_EXPECT(tb_text_equal(tb_regex_group_name(regex, 1), TB_TEXT("key")));
    TB_TEST_EXPECT_UINT(tb_regex_group_name(regex, 0).length, ==, 0);
    TB_TEST_EXPECT_UINT(tb_regex_group_name(regex, 2).length, ==, 0);
    tb_regex_destroy(regex);
    tb_regex_destroy(NULL);
    tb_regex_matcher_destroy(NULL);
}

TB_TEST(core_regex, find_reports_the_spans_asked_for_and_starts_where_told)
{
    tb_regex *const regex = compile("(a)(b)?(c)", 0);
    tb_regex_matcher *const matcher = tb_regex_matcher_create(NULL, regex);
    const tb_text input = TB_TEXT("xac abc");
    tb_regex_span groups[6] = {{0, 0}};

    TB_TEST_REQUIRE(tb_regex_find(matcher, input, 0, groups, 6));
    TB_TEST_EXPECT_UINT(groups[0].begin, ==, 1);
    TB_TEST_EXPECT_UINT(groups[0].end, ==, 3);
    TB_TEST_EXPECT(!tb_regex_span_found(groups[2]));
    TB_TEST_EXPECT_UINT(groups[2].begin, ==, TB_REGEX_NO_MATCH);
    /* Spans past the pattern's groups are reported as not taking part. */
    TB_TEST_EXPECT(!tb_regex_span_found(groups[4]));
    TB_TEST_EXPECT(!tb_regex_span_found(groups[5]));
    TB_TEST_EXPECT_UINT(tb_regex_span_text(input, groups[5]).length, ==, 0);
    TB_TEST_EXPECT_POINTER(tb_regex_span_text(input, groups[5]).bytes, ==, NULL);

    /* Fewer spans than groups: only those are filled. */
    TB_TEST_REQUIRE(tb_regex_find(matcher, input, 3, groups, 1));
    TB_TEST_EXPECT_UINT(groups[0].begin, ==, 4);
    TB_TEST_EXPECT_UINT(groups[0].end, ==, 7);
    /* No spans at all: only whether there is a match. */
    TB_TEST_EXPECT(tb_regex_find(matcher, input, 0, NULL, 0));
    TB_TEST_EXPECT(!tb_regex_find(matcher, input, 5, NULL, 0));
    TB_TEST_EXPECT(!tb_regex_find(matcher, input, 7, groups, 1));

    tb_regex_matcher_destroy(matcher);
    tb_regex_destroy(regex);
}

TB_TEST(core_regex, a_search_from_a_later_start_still_sees_what_comes_before)
{
    tb_regex *const anchored = compile("^a", 0);
    tb_regex *const boundary = compile("\\bb", 0);
    tb_regex_matcher *const anchored_matcher = tb_regex_matcher_create(NULL, anchored);
    tb_regex_matcher *const boundary_matcher = tb_regex_matcher_create(NULL, boundary);

    /* The text before the start is context, not a new beginning. */
    TB_TEST_EXPECT(!tb_regex_find(anchored_matcher, TB_TEXT("aa"), 1, NULL, 0));
    TB_TEST_EXPECT(!tb_regex_find(boundary_matcher, TB_TEXT("ab"), 1, NULL, 0));
    TB_TEST_EXPECT(tb_regex_find(boundary_matcher, TB_TEXT("a b"), 1, NULL, 0));
    tb_regex_matcher_destroy(anchored_matcher);
    tb_regex_matcher_destroy(boundary_matcher);
    tb_regex_destroy(anchored);
    tb_regex_destroy(boundary);
}

TB_TEST(core_regex, a_matched_view_is_used_directly_with_the_string_library)
{
    tb_regex *const regex = compile("(?<user>[\\w.]+)@(?<host>[\\w.]+)", 0);
    const char source[] = "write to badger@example.org today";
    char *const copy = (char *)tb_malloc(sizeof(source));
    tb_regex_span groups[3] = {{0, 0}};

    memcpy(copy, source, sizeof(source));
    const tb_text input = tb_text_make(copy, sizeof(source) - 1);
    TB_TEST_REQUIRE(tb_regex_search(regex, input, groups, 3));
    const tb_text host = tb_regex_span_text(input, groups[2]);
    TB_TEST_EXPECT(tb_text_equal(host, TB_TEXT("example.org")));
    TB_TEST_EXPECT_UINT(tb_text_find_char(host, 0, TB_TEXT_END, '.'), ==, 7);
    /* A view points into the text, so it lives as long as the text does;
     * the spans are offsets, and outlive it. */
    TB_TEST_EXPECT_POINTER(host.bytes, ==, copy + groups[2].begin);
    tb_free(copy);
    TB_TEST_EXPECT_UINT(groups[1].begin, ==, 9);
    TB_TEST_EXPECT_UINT(groups[1].end, ==, 15);
    TB_TEST_EXPECT(
        tb_text_equal(tb_regex_span_text(TB_TEXT(source), groups[1]), TB_TEXT("badger")));
    tb_regex_destroy(regex);
}

TB_TEST(core_regex, replace_puts_groups_by_number_or_name_and_checks_the_template_first)
{
    tb_regex *const regex = compile("(?<key>\\w+)=(\\w+)", 0);
    tb_regex_matcher *const matcher = tb_regex_matcher_create(NULL, regex);
    tb_text_builder output = {0};
    tb_regex_error error = TB_REGEX_ERROR_INIT;
    size_t count = 0;

    tb_text_builder_init(&output, NULL);
    TB_TEST_EXPECT_INT(tb_regex_replace(&output, matcher, TB_TEXT("a=1, b=2."),
                                        TB_TEXT("$2:${key}$$"), SIZE_MAX, &count, &error),
                       ==, TB_REGEX_OK);
    TB_TEST_EXPECT_STRING(tb_text_builder_cstr(&output), ==, "1:a$, 2:b$.");
    TB_TEST_EXPECT_UINT(count, ==, 2);

    tb_text_builder_truncate(&output, 0);
    TB_TEST_EXPECT_INT(tb_regex_replace(&output, matcher, TB_TEXT("a=1, b=2."), TB_TEXT("${0}!"), 1,
                                        &count, &error),
                       ==, TB_REGEX_OK);
    TB_TEST_EXPECT_STRING(tb_text_builder_cstr(&output), ==, "a=1!, b=2.");
    TB_TEST_EXPECT_UINT(count, ==, 1);

    /* A template that cannot be used appends nothing. */
    static const struct
    {
        const char *replacement;
        tb_regex_result result;
        size_t offset;
    } bad[] = {
        {"$3", TB_REGEX_UNKNOWN_GROUP, 0},    {"x${nope}", TB_REGEX_UNKNOWN_GROUP, 1},
        {"${12}", TB_REGEX_UNKNOWN_GROUP, 0}, {"$", TB_REGEX_SYNTAX, 0},
        {"$x", TB_REGEX_SYNTAX, 0},           {"${key", TB_REGEX_SYNTAX, 0},
        {"${}", TB_REGEX_SYNTAX, 0},          {"ok\xFF", TB_REGEX_INVALID_UTF8, 2},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(bad); index++)
    {
        TB_TEST_CONTEXT("replacement '%s'", bad[index].replacement);
        tb_text_builder_truncate(&output, 0);
        TB_TEST_EXPECT_INT(tb_regex_replace(&output, matcher, TB_TEXT("a=1"),
                                            tb_text_from_cstr(bad[index].replacement), SIZE_MAX,
                                            NULL, &error),
                           ==, bad[index].result);
        TB_TEST_EXPECT_UINT(error.offset, ==, bad[index].offset);
        TB_TEST_EXPECT_UINT(tb_text_builder_text(&output).length, ==, 0);
    }
    tb_text_builder_release(&output);
    tb_regex_matcher_destroy(matcher);
    tb_regex_destroy(regex);
}

TB_TEST(core_regex, replace_over_empty_matches_follows_the_iteration_rule)
{
    tb_regex *const regex = compile("x*", 0);
    tb_regex_matcher *const matcher = tb_regex_matcher_create(NULL, regex);
    tb_text_builder output = {0};
    size_t count = 0;

    tb_text_builder_init(&output, NULL);
    TB_TEST_EXPECT_INT(tb_regex_replace(&output, matcher, TB_TEXT("a\xC3\xA9xb"), TB_TEXT("-"),
                                        SIZE_MAX, &count, NULL),
                       ==, TB_REGEX_OK);
    TB_TEST_EXPECT_STRING(tb_text_builder_cstr(&output), ==, "-a-\xC3\xA9-b-");
    TB_TEST_EXPECT_UINT(count, ==, 4);
    tb_text_builder_release(&output);
    tb_regex_matcher_destroy(matcher);
    tb_regex_destroy(regex);
}

TB_TEST(core_regex, a_pattern_and_a_matcher_take_all_their_memory_from_their_allocators)
{
    tb_test_allocator pattern_tracker = TB_ZERO;
    tb_test_allocator matcher_tracker = TB_ZERO;
    const tb_allocator pattern_allocator = tb_test_allocator_start(&pattern_tracker);
    const tb_allocator matcher_allocator = tb_test_allocator_start(&matcher_tracker);
    tb_regex *regex = NULL;
    tb_regex_error error = TB_REGEX_ERROR_INIT;
    tb_regex_span groups[4] = {{0, 0}};

    TB_TEST_REQUIRE_INT(tb_regex_compile(&pattern_allocator, TB_TEXT("(\\w+)@(?=\\w)(\\p{L}+)"),
                                         NULL, &regex, &error),
                        ==, TB_REGEX_OK);
    tb_regex_matcher *const matcher = tb_regex_matcher_create(&matcher_allocator, regex);
    TB_TEST_EXPECT(tb_regex_find(matcher, TB_TEXT("me@here"), 0, groups, 4));
    /* Once its slots have grown to the groups asked for, matching allocates
     * nothing, however often it is done. */
    const size_t requests = matcher_tracker.request_count;
    for (size_t round = 0; round < 100; round++)
    {
        TB_TEST_EXPECT(tb_regex_find(matcher, TB_TEXT("you@there and me@here"), 0, groups, 4));
        TB_TEST_EXPECT(!tb_regex_find(matcher, TB_TEXT("nobody"), 0, groups, 2));
    }
    TB_TEST_EXPECT_UINT(matcher_tracker.request_count, ==, requests);
    TB_TEST_EXPECT_UINT(pattern_tracker.live_block_count, >, 0);
    tb_regex_matcher_destroy(matcher);
    TB_TEST_EXPECT_UINT(matcher_tracker.live_block_count, ==, 0);
    tb_regex_destroy(regex);
    TB_TEST_EXPECT_UINT(pattern_tracker.live_block_count, ==, 0);
    TB_TEST_EXPECT_STRING(pattern_tracker.first_violation, ==, "none");
    TB_TEST_EXPECT_STRING(matcher_tracker.first_violation, ==, "none");

    /* A refused pattern leaves nothing behind. */
    TB_TEST_EXPECT_INT(tb_regex_compile(&pattern_allocator, TB_TEXT("(a|b"), NULL, &regex, &error),
                       ==, TB_REGEX_SYNTAX);
    TB_TEST_EXPECT_INT(
        tb_regex_compile(&pattern_allocator, TB_TEXT("(?:a{1000}){1000}"), NULL, &regex, &error),
        ==, TB_REGEX_TOO_LARGE);
    TB_TEST_EXPECT_UINT(pattern_tracker.live_block_count, ==, 0);
    TB_TEST_EXPECT_STRING(pattern_tracker.first_violation, ==, "none");
}

TB_TEST(core_regex, one_matcher_is_reused_across_texts_and_searches)
{
    tb_regex *const regex = compile("(\\d+)(?:\\.(\\d+))?", 0);
    tb_regex_matcher *const matcher = tb_regex_matcher_create(NULL, regex);
    tb_regex_span groups[3] = {{0, 0}};

    TB_TEST_REQUIRE(tb_regex_find(matcher, TB_TEXT("v1.25"), 0, groups, 3));
    TB_TEST_EXPECT_UINT(groups[2].begin, ==, 3);
    /* What the last search found does not leak into the next. */
    TB_TEST_REQUIRE(tb_regex_find(matcher, TB_TEXT("v7"), 0, groups, 3));
    TB_TEST_EXPECT_UINT(groups[0].begin, ==, 1);
    TB_TEST_EXPECT(!tb_regex_span_found(groups[2]));
    TB_TEST_EXPECT(!tb_regex_find(matcher, TB_TEXT("none"), 0, groups, 3));
    TB_TEST_REQUIRE(tb_regex_find(matcher, TB_TEXT("3.5"), 0, groups, 3));
    TB_TEST_EXPECT_UINT(groups[2].end, ==, 3);
    tb_regex_matcher_destroy(matcher);
    tb_regex_destroy(regex);
}

static void compile_with_no_memory(void *context)
{
    tb_regex *regex = NULL;

    (void)tb_regex_compile((const tb_allocator *)context, TB_TEXT("a(b)c"), NULL, &regex, NULL);
}

/* What a trap's body is given: a pattern and a matcher made before it, which
 * the case releases after, since a trap leaves the body without returning. */
typedef struct trap_context
{
    tb_allocator *allocator;
    tb_regex *regex;
    tb_regex_matcher *matcher;
} trap_context;

static void match_with_no_memory(void *context)
{
    const trap_context *const trap = (const trap_context *)context;

    (void)tb_regex_matcher_create(trap->allocator, trap->regex);
}

TB_TEST(core_regex, running_out_of_memory_ends_the_program_as_every_allocation_does)
{
    tb_test_allocator tracker = TB_ZERO;
    tb_allocator allocator = tb_test_allocator_start(&tracker);
    trap_context trap = {&allocator, compile("a", 0), NULL};

    tb_test_allocator_fail_after(&tracker, 0);
    TB_TEST_EXPECT_TRAP(compile_with_no_memory, &allocator, "out of memory");
    TB_TEST_EXPECT_TRAP(match_with_no_memory, &trap, "out of memory");
    tb_test_allocator_release_all(&tracker);
    tb_regex_destroy(trap.regex);
}

static void find_past_the_end(void *context)
{
    const trap_context *const trap = (const trap_context *)context;

    (void)tb_regex_find(trap->matcher, TB_TEXT("ab"), 3, NULL, 0);
}

static void find_inside_a_character(void *context)
{
    const trap_context *const trap = (const trap_context *)context;

    (void)tb_regex_find(trap->matcher, TB_TEXT("\xC3\xA9"), 1, NULL, 0);
}

static void find_with_no_matcher(void *context)
{
    (void)context;
    (void)tb_regex_find(NULL, TB_TEXT("a"), 0, NULL, 0);
}

static void find_with_counted_but_missing_groups(void *context)
{
    const trap_context *const trap = (const trap_context *)context;

    (void)tb_regex_find(trap->matcher, TB_TEXT("a"), 0, NULL, 1);
}

static void compile_to_nowhere(void *context)
{
    (void)context;
    (void)tb_regex_compile(NULL, TB_TEXT("a"), NULL, NULL, NULL);
}

static void name_a_group_that_is_not_there(void *context)
{
    const trap_context *const trap = (const trap_context *)context;

    (void)tb_regex_group_name(trap->regex, 1);
}

TB_TEST(core_regex, a_call_that_breaks_its_contract_is_caught)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("the engine was built without assertions");
    }
    trap_context trap = {NULL, compile("a", 0), NULL};

    trap.matcher = tb_regex_matcher_create(NULL, trap.regex);
    TB_TEST_EXPECT_TRAP(find_past_the_end, &trap, "a search begins within its text");
    TB_TEST_EXPECT_TRAP(find_inside_a_character, &trap, "not inside one");
    TB_TEST_EXPECT_TRAP(find_with_no_matcher, NULL, "a search needs a matcher");
    TB_TEST_EXPECT_TRAP(find_with_counted_but_missing_groups, &trap, "groups are required");
    TB_TEST_EXPECT_TRAP(compile_to_nowhere, NULL, "somewhere to put the pattern");
    TB_TEST_EXPECT_TRAP(name_a_group_that_is_not_there, &trap, "one of the pattern's");
    tb_regex_matcher_destroy(trap.matcher);
    tb_regex_destroy(trap.regex);
}

/* --- linear time ---------------------------------------------------------------- */

TB_TEST(core_regex, patterns_that_make_a_backtracker_exponential_finish_on_long_text)
{
    /* Each of these takes a backtracking matcher time exponential in the
     * text, or at least quadratic, and fails at the end. The Pike VM keeps
     * one thread per instruction, so each is a pass over the text; the
     * benchmarks show the time grows in proportion to it. */
    static const char *const patterns[] = {
        "(a*)*b",
        "(a|a)*b",
        "(a|aa)*b",
        "(a+)+b",
        "(?:a?){30}a{30}b",
        "(\\w+\\s?)+$x",
        "(?:a|(?=a{1,20}))*b",
    };
    const size_t length = 1u << 16;
    char *const text = (char *)tb_malloc(length);

    memset(text, 'a', length);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(patterns); index++)
    {
        TB_TEST_CONTEXT("/%s/", patterns[index]);
        tb_regex *const regex = compile(patterns[index], 0);

        TB_TEST_EXPECT(!tb_regex_search(regex, tb_text_make(text, length), NULL, 0));
        tb_regex_destroy(regex);
    }
    tb_free(text);
}

/* --- a backtracking reference -------------------------------------------------------- */

/* A pattern drawn at random, as a tree, with the text it is written as. The
 * reference walks the tree; the library compiles the text. */
typedef enum reference_kind
{
    REFERENCE_CHARACTER, /* `value`, a code point */
    REFERENCE_DOT,
    REFERENCE_CLASS,     /* [ab] */
    REFERENCE_NOT_CLASS, /* [^a] */
    REFERENCE_CONCAT,
    REFERENCE_ALTERNATE,
    REFERENCE_REPEAT,
    REFERENCE_CAPTURE,
} reference_kind;

#define REFERENCE_NODE_LIMIT 64
#define REFERENCE_UNBOUNDED 1000

typedef struct reference_node
{
    reference_kind kind;
    uint32_t value;
    size_t left;
    size_t right;
    int minimum;
    int maximum;
    bool greedy;
    size_t group;
} reference_node;

typedef struct reference_pattern
{
    reference_node nodes[REFERENCE_NODE_LIMIT];
    size_t node_count;
    size_t group_count; /* Including group 0. */
    char text[512];
    size_t length;
} reference_pattern;

static const uint32_t reference_alphabet[] = {'a', 'b', 0xE9, 0x1F9A1};

static void reference_write(reference_pattern *pattern, const char *text)
{
    const size_t length = tb_str_length(text);

    TB_TEST_REQUIRE_UINT(pattern->length + length, <, sizeof(pattern->text));
    memcpy(pattern->text + pattern->length, text, length + 1);
    pattern->length += length;
}

static bool reference_nullable(const reference_pattern *pattern, size_t index)
{
    const reference_node *const node = &pattern->nodes[index];

    switch (node->kind)
    {
    case REFERENCE_CONCAT:
        return reference_nullable(pattern, node->left) && reference_nullable(pattern, node->right);
    case REFERENCE_ALTERNATE:
        return reference_nullable(pattern, node->left) || reference_nullable(pattern, node->right);
    case REFERENCE_REPEAT:
        return node->minimum == 0 || reference_nullable(pattern, node->left);
    case REFERENCE_CAPTURE:
        return reference_nullable(pattern, node->left);
    case REFERENCE_CHARACTER:
    case REFERENCE_DOT:
    case REFERENCE_CLASS:
    case REFERENCE_NOT_CLASS:
        return false;
    }
    return false;
}

/* Draws a node no deeper than `depth`, writing its pattern as it goes. */
static size_t reference_draw(reference_pattern *pattern, int depth)
{
    TB_TEST_REQUIRE_UINT(pattern->node_count, <, REFERENCE_NODE_LIMIT);
    const size_t index = pattern->node_count++;
    reference_node *const node = &pattern->nodes[index];
    const uint64_t choice = depth <= 0 ? tb_test_random_below(4) : tb_test_random_below(9);
    char encoded[8] = {0};

    switch (choice)
    {
    case 0:
    case 1:
        node->kind = REFERENCE_CHARACTER;
        node->value =
            reference_alphabet[tb_test_random_below(TB_TEST_COUNT_OF(reference_alphabet))];
        encoded[tb_utf8_encode(node->value, encoded, sizeof(encoded))] = '\0';
        reference_write(pattern, encoded);
        return index;
    case 2:
        node->kind = REFERENCE_DOT;
        reference_write(pattern, ".");
        return index;
    case 3:
        node->kind = tb_test_random_below(2) == 0 ? REFERENCE_CLASS : REFERENCE_NOT_CLASS;
        reference_write(pattern, node->kind == REFERENCE_CLASS ? "[ab]" : "[^a]");
        return index;
    case 4:
    case 5:
        node->kind = REFERENCE_CONCAT;
        reference_write(pattern, "(?:");
        node->left = reference_draw(pattern, depth - 1);
        node->right = reference_draw(pattern, depth - 1);
        reference_write(pattern, ")");
        return index;
    case 6:
        node->kind = REFERENCE_ALTERNATE;
        reference_write(pattern, "(?:");
        node->left = reference_draw(pattern, depth - 1);
        reference_write(pattern, "|");
        node->right = reference_draw(pattern, depth - 1);
        reference_write(pattern, ")");
        return index;
    case 7: {
        static const char *const quantifiers[] = {"*", "+", "?", "{2}", "{1,3}", "{0,2}", "{2,}"};
        static const int minimums[] = {0, 1, 0, 2, 1, 0, 2};
        static const int maximums[] = {REFERENCE_UNBOUNDED, REFERENCE_UNBOUNDED, 1, 2, 3, 2,
                                       REFERENCE_UNBOUNDED};
        const size_t quantifier = (size_t)tb_test_random_below(TB_TEST_COUNT_OF(quantifiers));

        node->kind = REFERENCE_REPEAT;
        node->minimum = minimums[quantifier];
        node->maximum = maximums[quantifier];
        node->greedy = tb_test_random_below(2) == 0;
        reference_write(pattern, "(?:");
        node->left = reference_draw(pattern, depth - 1);
        reference_write(pattern, ")");
        reference_write(pattern, quantifiers[quantifier]);
        if (!node->greedy)
        {
            reference_write(pattern, "?");
        }
        return index;
    }
    default:
        node->kind = REFERENCE_CAPTURE;
        node->group = pattern->group_count++;
        reference_write(pattern, "(");
        node->left = reference_draw(pattern, depth - 1);
        reference_write(pattern, ")");
        return index;
    }
}

/* What remains to match after a node: a node, the rest of a repetition, or
 * the end of a group. */
typedef enum reference_step
{
    STEP_NODE,
    STEP_REPEAT,
    STEP_CLOSE,
} reference_step;

typedef struct reference_continuation
{
    reference_step step;
    size_t node;
    int count;
    size_t start;
    const struct reference_continuation *next;
} reference_continuation;

typedef struct reference_run
{
    const reference_pattern *pattern;
    const char *text;
    size_t length;
    size_t slots[2 * REFERENCE_NODE_LIMIT];
    size_t end;
} reference_run;

static bool reference_match(reference_run *run, size_t index, size_t position,
                            const reference_continuation *next);

static bool reference_continue(reference_run *run, size_t position,
                               const reference_continuation *continuation);

static bool reference_repeat(reference_run *run, size_t index, int count, size_t position,
                             const reference_continuation *next)
{
    const reference_node *const node = &run->pattern->nodes[index];
    const reference_continuation again = {STEP_REPEAT, index, count + 1, 0, next};
    const bool more = node->maximum == REFERENCE_UNBOUNDED || count < node->maximum;
    const bool enough = count >= node->minimum;

    if (node->greedy)
    {
        if (more && reference_match(run, node->left, position, &again))
        {
            return true;
        }
        return enough && reference_continue(run, position, next);
    }
    if (enough && reference_continue(run, position, next))
    {
        return true;
    }
    return more && reference_match(run, node->left, position, &again);
}

static bool reference_continue(reference_run *run, size_t position,
                               const reference_continuation *continuation)
{
    if (continuation == NULL)
    {
        run->end = position;
        return true;
    }
    switch (continuation->step)
    {
    case STEP_NODE:
        return reference_match(run, continuation->node, position, continuation->next);
    case STEP_REPEAT:
        return reference_repeat(run, continuation->node, continuation->count, position,
                                continuation->next);
    case STEP_CLOSE: {
        const size_t group = run->pattern->nodes[continuation->node].group;
        const size_t begin = run->slots[group * 2];
        const size_t end = run->slots[group * 2 + 1];

        run->slots[group * 2] = continuation->start;
        run->slots[group * 2 + 1] = position;
        if (reference_continue(run, position, continuation->next))
        {
            return true;
        }
        run->slots[group * 2] = begin;
        run->slots[group * 2 + 1] = end;
        return false;
    }
    }
    return false;
}

static bool reference_match(reference_run *run, size_t index, size_t position,
                            const reference_continuation *next)
{
    const reference_node *const node = &run->pattern->nodes[index];

    switch (node->kind)
    {
    case REFERENCE_CHARACTER:
    case REFERENCE_DOT:
    case REFERENCE_CLASS:
    case REFERENCE_NOT_CLASS: {
        uint32_t scalar = 0;
        size_t after = 0;

        if (position >= run->length ||
            !tb_utf8_decode(run->text, run->length, position, &scalar, &after))
        {
            return false;
        }
        bool taken = true;
        if (node->kind == REFERENCE_CHARACTER)
        {
            taken = scalar == node->value;
        }
        else if (node->kind == REFERENCE_CLASS)
        {
            taken = scalar == 'a' || scalar == 'b';
        }
        else if (node->kind == REFERENCE_NOT_CLASS)
        {
            taken = scalar != 'a';
        }
        return taken && reference_continue(run, after, next);
    }
    case REFERENCE_CONCAT: {
        const reference_continuation right = {STEP_NODE, node->right, 0, 0, next};

        return reference_match(run, node->left, position, &right);
    }
    case REFERENCE_ALTERNATE:
        return reference_match(run, node->left, position, next) ||
               reference_match(run, node->right, position, next);
    case REFERENCE_REPEAT:
        return reference_repeat(run, index, 0, position, next);
    case REFERENCE_CAPTURE: {
        const reference_continuation close = {STEP_CLOSE, index, 0, position, next};

        return reference_match(run, node->left, position, &close);
    }
    }
    return false;
}

TB_TEST(core_regex, random_patterns_match_as_a_backtracking_reference_does)
{
    static const char *const pieces[] = {"a", "b", "\xC3\xA9", "\xF0\x9F\xA6\xA1"};
    size_t compared = 0;

    for (size_t round = 0; round < 3000; round++)
    {
        reference_pattern pattern = TB_ZERO;
        char text[64] = {0};
        size_t length = 0;

        pattern.group_count = 1;
        const size_t root = reference_draw(&pattern, 4);
        /* A repetition of what can match the empty text is where engines
         * differ among themselves; the tables above state this one's. */
        bool unclear = false;
        for (size_t index = 0; index < pattern.node_count; index++)
        {
            const reference_node *const node = &pattern.nodes[index];

            if (node->kind == REFERENCE_REPEAT && reference_nullable(&pattern, node->left))
            {
                unclear = true;
            }
        }
        if (unclear)
        {
            continue;
        }
        const size_t pieces_drawn = (size_t)tb_test_random_below(9);
        for (size_t piece = 0; piece < pieces_drawn; piece++)
        {
            const char *const chosen = pieces[tb_test_random_below(TB_TEST_COUNT_OF(pieces))];

            memcpy(text + length, chosen, tb_str_length(chosen));
            length += tb_str_length(chosen);
        }
        TB_TEST_CONTEXT("/%s/ on \"%.*s\"", pattern.text, (int)length, text);

        /* The reference: the first start, then the first way, that matches. */
        reference_run run = {0};
        bool expected = false;
        run.pattern = &pattern;
        run.text = text;
        run.length = length;
        for (size_t start = 0; start <= length && !expected; start++)
        {
            if (start < length && (text[start] & 0xC0) == 0x80)
            {
                continue;
            }
            for (size_t slot = 0; slot < pattern.group_count * 2; slot++)
            {
                run.slots[slot] = TB_REGEX_NO_MATCH;
            }
            if (reference_match(&run, root, start, NULL))
            {
                expected = true;
                run.slots[0] = start;
                run.slots[1] = run.end;
            }
        }

        tb_regex *const regex = compile(pattern.text, 0);
        tb_regex_span groups[REFERENCE_NODE_LIMIT] = {{0, 0}};
        const bool found =
            tb_regex_search(regex, tb_text_make(text, length), groups, pattern.group_count);
        TB_TEST_REQUIRE_INT(found, ==, expected);
        for (size_t group = 0; found && group < pattern.group_count; group++)
        {
            TB_TEST_CONTEXT("/%s/ on \"%.*s\", group %zu", pattern.text, (int)length, text, group);
            TB_TEST_EXPECT_UINT(groups[group].begin, ==, run.slots[group * 2]);
            TB_TEST_EXPECT_UINT(groups[group].end, ==, run.slots[group * 2 + 1]);
        }
        tb_regex_destroy(regex);
        compared++;
    }
    /* Most draws are compared; the rest have a repetition of the empty text. */
    TB_TEST_EXPECT_UINT(compared, >, 1000);
}

TB_TEST(core_regex, random_texts_never_yield_a_match_that_splits_a_character)
{
    static const char *const patterns[] = {
        ".",       "(?s).*", "[^a]+", "\\W",         "\\P{L}*", "(?i)\\xE9|\xC3\x89",
        "(?u)\\b", "x*",     "",      "\\p{Any}{2}",
    };
    unsigned char text[48] = {0};

    for (size_t round = 0; round < 400; round++)
    {
        tb_test_random_bytes(text, sizeof(text));
        /* Mostly well-formed: keep some bytes as they are, and fold the rest
         * into ASCII, so both kinds of text are seen. */
        for (size_t index = 0; index < sizeof(text); index++)
        {
            if (tb_test_random_below(4) != 0)
            {
                text[index] = (unsigned char)('a' + text[index] % 26);
            }
        }
        const tb_text input = tb_text_make((const char *)text, sizeof(text));
        /* The positions inside a well-formed character, found by the UTF-8
         * decoder; a position after an invalid byte is a boundary. */
        bool inside[sizeof(text) + 1] = {0};
        for (size_t position = 0; position < sizeof(text);)
        {
            uint32_t scalar = 0;
            size_t after = 0;

            if (!tb_utf8_decode((const char *)text, sizeof(text), position, &scalar, &after))
            {
                position++;
                continue;
            }
            for (size_t middle = position + 1; middle < after; middle++)
            {
                inside[middle] = true;
            }
            position = after;
        }
        for (size_t index = 0; index < TB_TEST_COUNT_OF(patterns); index++)
        {
            tb_regex *const regex = compile(patterns[index], 0);
            tb_regex_matcher *const matcher = tb_regex_matcher_create(NULL, regex);
            tb_regex_iterator iterator = tb_regex_iterate(matcher, input);
            tb_regex_span span = {0, 0};
            size_t matches = 0;

            TB_TEST_CONTEXT("/%s/ in round %zu", patterns[index], round);
            while (tb_regex_next(&iterator, &span, 1))
            {
                const tb_text matched = tb_regex_span_text(input, span);
                size_t invalid = 0;

                TB_TEST_EXPECT_UINT(span.end, <=, input.length);
                TB_TEST_EXPECT(tb_utf8_validate(matched.bytes, matched.length, &invalid));
                TB_TEST_EXPECT(!inside[span.begin]);
                TB_TEST_EXPECT(!inside[span.end]);
                matches++;
                TB_TEST_REQUIRE_UINT(matches, <=, input.length + 1);
            }
            tb_regex_matcher_destroy(matcher);
            tb_regex_destroy(regex);
        }
    }
}
