/* XML documents: nodes and how they are joined, what is kept and what is not,
 * files in each encoding, and hostile files: every truncation, random
 * mutation, and an arena that fills at every size. */
#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/utf8.h"
#include "badger/xml.h"

#include <string.h>

/* Every form of markup, with two lines, white space, and characters of two to four bytes. */
static const char everything[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone='no'?>\r\n"
    "<!DOCTYPE song PUBLIC \"-//A//B\" 'c.dtd'>\n"
    "<!-- before --><song key=\"G&#9839;\" name='&lt;a&gt;'>\n"
    "  <title>Caf\xC3\xA9 &amp; <![CDATA[<tea>]]></title><?app now ?>\n"
    "  <empty/><space> </space>\n"
    "  <clef>\xF0\x9D\x84\x9E</clef>\xE2\x99\xAD</song><!-- after -->\n";

/* Where a part of it begins. */
static size_t place_of(tb_text part)
{
    const size_t place = tb_text_find(TB_TEXT(everything), 0, TB_TEXT_END, part);
    TB_TEST_REQUIRE_UINT(place, !=, TB_TEXT_NOT_FOUND);
    return place;
}

static const tb_xml_document *parse_with(tb_text text, unsigned flags, tb_arena *arena)
{
    const tb_xml_document *document = NULL;
    tb_xml_options options = TB_ZERO;
    tb_xml_error error = TB_ZERO;
    options.flags = flags;
    TB_TEST_REQUIRE_UINT(tb_xml_parse(text.bytes, text.length, &options, arena, &document, &error),
                         ==, TB_XML_OK);
    TB_TEST_EXPECT_STRING(error.reason, ==, "");
    return document;
}

static void expect_text(tb_text actual, const char *expected)
{
    TB_TEST_CONTEXT("is \"%.*s\", not \"%s\"", (int)actual.length,
                    actual.length > 0 ? actual.bytes : "", expected);
    TB_TEST_EXPECT(tb_text_equal(actual, tb_text_from_cstr(expected)));
}

/* A node and all within it, on one line. */
static size_t draw(const tb_xml_document *document, tb_xml_node node, char *output, size_t capacity)
{
    static const char *const before[] = {"(", "'", "#", "?"};
    size_t length = 0;
    for (; node != TB_XML_NO_NODE; node = tb_xml_next(document, node))
    {
        const tb_xml_kind kind = tb_xml_kind_of(document, node);
        const tb_text name = tb_xml_name(document, node);
        const tb_text text = kind == TB_XML_ELEMENT ? name : tb_xml_text(document, node);
        length += tb_fmt_buffer(output + length, capacity - length, "%s%.*s", before[kind],
                                (int)text.length, text.length > 0 ? text.bytes : "");
        if (kind == TB_XML_ELEMENT)
        {
            const tb_xml_node first = tb_xml_first(document, node);
            TB_TEST_EXPECT(first == TB_XML_NO_NODE || tb_xml_parent(document, first) == node);
            length += draw(document, first, output + length, capacity - length);
            length += tb_fmt_buffer(output + length, capacity - length, ")");
        }
    }
    TB_TEST_REQUIRE_UINT(length, <, capacity);
    return length;
}

static void expect_tree(const char *text, unsigned flags, const char *expected)
{
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    const tb_xml_document *const document = parse_with(tb_text_from_cstr(text), flags, arena);
    char output[1024] = {0};
    TB_TEST_CONTEXT("%s", text);
    (void)draw(document, tb_xml_first(document, TB_XML_NO_NODE), output, sizeof(output));
    TB_TEST_EXPECT_STRING(output, ==, expected);
    tb_arena_destroy(arena);
}

TB_TEST(serialize_xml, a_document_holds_everything_after_the_file_is_gone)
{
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    char file[sizeof(everything)] = {0};
    const tb_xml_document *document = NULL;
    tb_xml_node song = TB_XML_NO_NODE;
    tb_xml_node title = TB_XML_NO_NODE;
    tb_xml_doctype doctype = TB_ZERO;
    tb_text name = TB_ZERO;
    tb_text value = TB_ZERO;
    size_t line = 0;
    size_t column = 0;
    memcpy(file, everything, sizeof(everything));
    document = parse_with(tb_text_make(file, sizeof(file) - 1), 0, arena);
    memset(file, 'x', sizeof(file));

    song = tb_xml_root(document);
    TB_TEST_EXPECT_UINT(tb_xml_encoding_of(document), ==, TB_XML_UTF8);
    TB_TEST_REQUIRE(tb_xml_doctype_of(document, &doctype));
    expect_text(doctype.name, "song");
    expect_text(doctype.public_id, "-//A//B");
    expect_text(doctype.system_id, "c.dtd");
    expect_text(tb_xml_name(document, song), "song");
    TB_TEST_EXPECT_UINT(tb_xml_parent(document, song), ==, TB_XML_NO_NODE);
    TB_TEST_EXPECT_UINT(tb_xml_next(document, song), ==, TB_XML_NO_NODE);
    /* It holds more than a text, so it has none of its own. */
    expect_text(tb_xml_text(document, song), "");
    TB_TEST_REQUIRE_UINT(tb_xml_attribute_count(document, song), ==, 2);
    tb_xml_attribute_at(document, song, 1, &name, &value);
    expect_text(name, "name");
    expect_text(value, "<a>");
    TB_TEST_REQUIRE(tb_xml_find_attribute(document, song, TB_TEXT("key"), &value));
    expect_text(value, "G\xE2\x99\xAF");
    TB_TEST_EXPECT(!tb_xml_find_attribute(document, song, TB_TEXT("none"), &value));

    title = tb_xml_child(document, song, TB_TEXT("title"));
    expect_text(tb_xml_text(document, title), "Caf\xC3\xA9 & <tea>");
    TB_TEST_EXPECT_UINT(tb_xml_locate(document, title, &line, &column), ==,
                        place_of(TB_TEXT("<title>")));
    TB_TEST_EXPECT_UINT(line, ==, 4);
    TB_TEST_EXPECT_UINT(column, ==, 3);
    expect_text(tb_xml_text(document, tb_xml_next_named(document, title, TB_TEXT("space"))), " ");
    expect_text(tb_xml_text(document, tb_xml_child(document, song, TB_TEXT("empty"))), "");
    expect_text(tb_xml_text(document, tb_xml_child(document, song, TB_TEXT("clef"))),
                "\xF0\x9D\x84\x9E");
    /* What is not there is asked about like what is. */
    TB_TEST_EXPECT_UINT(tb_xml_child(document, song, TB_TEXT("none")), ==, TB_XML_NO_NODE);
    TB_TEST_EXPECT_UINT(tb_xml_child(document, TB_XML_NO_NODE, TB_TEXT("a")), ==, TB_XML_NO_NODE);
    expect_text(tb_xml_text(document, TB_XML_NO_NODE), "");
    expect_text(tb_xml_name(document, TB_XML_NO_NODE), "");
    tb_arena_destroy(arena);
}

TB_TEST(serialize_xml, white_space_and_notes_are_kept_only_when_asked_for)
{
    expect_tree("<a> <b> </b>\n<c/> </a>", 0, "(a(b' )(c))");
    expect_tree("<a> <b> </b>\n<c/> </a>", TB_XML_KEEP_SPACE, "(a' (b' )'\n(c)' )");
    expect_tree("<a> </a>", 0, "(a' )");
    expect_tree("<a>x <b/> y</a>", 0, "(a'x (b)' y)");
    expect_tree("<!--1--><a><!--2-->x<!--3-->y<?z w?></a><!--4-->", 0, "(a'xy)");
    expect_tree("<!--1--><a><!--2-->x<!--3-->y<?z w?></a><!--4-->", TB_XML_KEEP_COMMENTS,
                "#1(a#2'x#3'y?w)#4");
    /* White space a reference or a section makes is no indentation. */
    expect_tree("<a>&#32;<b/></a>", 0, "(a' (b))");
    expect_tree("<a> <![CDATA[ ]]><b/></a>", 0, "(a'  (b))");
    expect_tree("<a> <!--1--> <b/></a>", 0, "(a(b))");
    expect_tree("<a>&amp;<!--1-->&lt;<![CDATA[]]>&gt;</a>", 0, "(a'&<>)");
    expect_tree("<a><![CDATA[]]>x</a>", 0, "(a'x)");
}

TB_TEST(serialize_xml, nodes_are_numbered_as_they_begin_over_many_blocks)
{
    enum
    {
        COUNT = 5000
    };
    static char text[COUNT * 32];
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    const tb_xml_document *document = NULL;
    tb_xml_node node = TB_XML_NO_NODE;
    size_t length = tb_fmt_buffer(text, sizeof(text), "<all>");
    for (size_t index = 0; index < COUNT; index++)
    {
        length += tb_fmt_buffer(text + length, sizeof(text) - length, "\n <n i='%zu'>%zu</n>",
                                index, index * 2);
    }
    length += tb_fmt_buffer(text + length, sizeof(text) - length, "\n</all>");
    document = parse_with(tb_text_make(text, length), 0, arena);
    TB_TEST_EXPECT_UINT(tb_xml_node_count(document), ==, 1 + COUNT * 2);
    node = tb_xml_child(document, tb_xml_root(document), TB_TEXT("n"));
    for (size_t index = 0; index < COUNT; index++)
    {
        char expected[32] = {0};
        tb_text value = TB_ZERO;
        size_t line = 0;
        size_t column = 0;
        TB_TEST_REQUIRE_UINT(node, ==, 2 + index * 2);
        TB_TEST_REQUIRE(tb_xml_find_attribute(document, node, TB_TEXT("i"), &value));
        (void)tb_fmt_buffer(expected, sizeof(expected), "%zu", index);
        TB_TEST_REQUIRE(tb_text_equal(value, tb_text_from_cstr(expected)));
        (void)tb_fmt_buffer(expected, sizeof(expected), "%zu", index * 2);
        TB_TEST_REQUIRE(tb_text_equal(tb_xml_text(document, node), tb_text_from_cstr(expected)));
        (void)tb_xml_locate(document, node, &line, &column);
        TB_TEST_REQUIRE_UINT(line, ==, index + 2);
        TB_TEST_REQUIRE_UINT(column, ==, 2);
        node = tb_xml_next(document, node);
    }
    TB_TEST_EXPECT_UINT(node, ==, TB_XML_NO_NODE);
    tb_arena_destroy(arena);
}

/* -------------------------------------------------------------------------
 * Encodings.
 * ------------------------------------------------------------------------- */

/* Write a text as UTF-16, the byte order given and a mark when asked for. */
static size_t to_utf16(const char *text, bool big, bool mark, unsigned char *output)
{
    static uint16_t units[1024];
    size_t count = 0;
    size_t length = 0;
    TB_TEST_REQUIRE(
        tb_utf8_to_utf16(text, tb_str_length(text), units, TB_TEST_COUNT_OF(units), &count));
    for (size_t index = 0; index < count + (mark ? 1u : 0u); index++)
    {
        const uint16_t unit =
            mark ? (index == 0 ? (uint16_t)0xFEFF : units[index - 1]) : units[index];
        output[length++] = (unsigned char)(big ? unit >> 8 : unit & 0xFF);
        output[length++] = (unsigned char)(big ? unit & 0xFF : unit >> 8);
    }
    return length;
}

TB_TEST(serialize_xml, a_file_reads_the_same_in_every_encoding)
{
    static const char body[] = "<a b='\xE2\x99\xAD'>\n<c>\xF0\x9D\x84\x9E\xC3\xA9</c></a>";
    static const char *const declarations[] = {"", "<?xml version='1.0'?>",
                                               "<?xml version='1.0' encoding='UTF-16'?>"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(declarations) * 4; index++)
    {
        const bool big = (index & 1) != 0;
        tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
        unsigned char file[512] = {0};
        char text[256] = {0};
        const tb_xml_document *document = NULL;
        size_t length = 0;
        tb_text value = TB_ZERO;
        TB_TEST_CONTEXT("form %zu", index);
        (void)tb_fmt_buffer(text, sizeof(text), "%s%s", declarations[index / 4], body);
        length = to_utf16(text, big, (index & 2) != 0, file);
        document = parse_with(tb_text_make((const char *)file, length), 0, arena);
        TB_TEST_EXPECT_UINT(tb_xml_encoding_of(document), ==,
                            big ? TB_XML_UTF16BE : TB_XML_UTF16LE);
        TB_TEST_REQUIRE(
            tb_xml_find_attribute(document, tb_xml_root(document), TB_TEXT("b"), &value));
        expect_text(value, "\xE2\x99\xAD");
        expect_text(
            tb_xml_text(document, tb_xml_child(document, tb_xml_root(document), TB_TEXT("c"))),
            "\xF0\x9D\x84\x9E\xC3\xA9");
        tb_arena_destroy(arena);
    }
}

static void expect_refused(const void *bytes, size_t length, tb_xml_result expected, size_t line,
                           size_t column, const char *name)
{
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    const tb_xml_document *document = NULL;
    tb_xml_error error = TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_xml_parse(bytes, length, NULL, arena, &document, &error), ==, expected);
    TB_TEST_EXPECT_POINTER(document, ==, NULL);
    TB_TEST_EXPECT_UINT(error.result, ==, expected);
    TB_TEST_EXPECT_UINT(error.line, ==, line);
    TB_TEST_EXPECT_UINT(error.column, ==, column);
    TB_TEST_EXPECT_STRING(error.name, ==, name);
    TB_TEST_EXPECT(error.reason[0] != '\0');
    tb_arena_destroy(arena);
}

TB_TEST(serialize_xml, bytes_in_no_encoding_it_reads_are_refused)
{
    static const unsigned char lone_high[] = {0xFF, 0xFE, '<', 0, 'a', 0, '>', 0, '\n', 0, 0, 0xD8};
    static const unsigned char lone_low[] = {0xFF, 0xFE, '<', 0, 0, 0xDC, '>', 0};
    static const unsigned char high_twice[] = {0xFE, 0xFF, 0, '<', 0xD8, 0, 0xD8, 0};
    static const unsigned char half_a_unit[] = {0xFF, 0xFE, '<', 0, 'a'};
    static const unsigned char utf32[] = {0xFF, 0xFE, 0, 0, '<', 0, 0, 0};
    static const char latin[] = "<?xml version='1.0' encoding='ISO-8859-1'?>\n<a>Caf\xE9</a>";
    static const char wrong_claim[] = "<?xml version='1.0' encoding='UTF-16'?><a/>";
    unsigned char file[256] = {0};
    const size_t length = to_utf16("<?xml version='1.0' encoding='UTF-8'?><a/>", false, true, file);
    expect_refused(lone_high, sizeof(lone_high), TB_XML_BAD_ENCODING, 2, 1, "");
    expect_refused(lone_low, sizeof(lone_low), TB_XML_BAD_ENCODING, 1, 2, "");
    expect_refused(high_twice, sizeof(high_twice), TB_XML_BAD_ENCODING, 1, 2, "");
    expect_refused(half_a_unit, sizeof(half_a_unit), TB_XML_BAD_ENCODING, 1, 2, "");
    expect_refused(utf32, sizeof(utf32), TB_XML_UNSUPPORTED, 1, 1, "");
    expect_refused("<a>\n\xFF</a>", 9, TB_XML_BAD_ENCODING, 2, 1, "");
    /* A file that says what else it is in is not broken. */
    expect_refused(latin, sizeof(latin) - 1, TB_XML_UNSUPPORTED, 1, 31, "ISO-8859-1");
    /* What a file says of itself must be so. */
    expect_refused(wrong_claim, sizeof(wrong_claim) - 1, TB_XML_BAD_ENCODING, 1, 31, "UTF-16");
    expect_refused(file, length, TB_XML_BAD_ENCODING, 1, 31, "UTF-8");
}

TB_TEST(serialize_xml, an_error_after_decoded_text_gives_the_line_of_the_file)
{
    static const char text[] = "<a>\r\n<b c='&#10;&#10;\r\n'>&#10;&#10;\r\n</b>\r\n</d>";
    expect_refused(text, sizeof(text) - 1, TB_XML_MALFORMED, 5, 1, "a");
}

/* -------------------------------------------------------------------------
 * Hostile files.
 * ------------------------------------------------------------------------- */

TB_TEST(serialize_xml, every_truncation_is_an_error_of_its_own)
{
    /* All after the root element is white space and a comment. */
    const size_t root_end = place_of(TB_TEXT("</song>")) + 7;
    const size_t whole = place_of(TB_TEXT("after -->")) + 9;
    for (size_t length = 0; length < sizeof(everything) - 1; length++)
    {
        tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
        const tb_xml_document *document = NULL;
        tb_xml_error error = TB_ZERO;
        /* A block of its own, so that a sanitizer sees a read past the end. */
        char *const file = (char *)tb_arena_alloc(arena, length + 1, 1);
        tb_xml_result expected = TB_XML_TRUNCATED;
        size_t wrong = 0;
        memcpy(file, everything, length);
        if (length == root_end || length >= whole)
        {
            expected = TB_XML_OK;
        }
        else if (!tb_utf8_validate(everything, length, &wrong))
        {
            expected = TB_XML_BAD_ENCODING;
        }
        TB_TEST_CONTEXT("%zu bytes", length);
        TB_TEST_EXPECT_UINT(tb_xml_parse(file, length, NULL, arena, &document, &error), ==,
                            expected);
        tb_arena_destroy(arena);
    }
}

TB_TEST(serialize_xml, mutated_files_are_survived)
{
    static const char replacements[] = "<>/&;!?-[]='\" \r\n#x0a:\x00\x80\xFF\xEF\xD8";
    for (size_t trial = 0; trial < 2000; trial++)
    {
        tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
        const bool wide = tb_test_random_below(4) == 0;
        unsigned char file[sizeof(everything) * 2 + 2] = {0};
        size_t length = sizeof(everything) - 1;
        const tb_xml_document *document = NULL;
        tb_xml_options options = TB_ZERO;
        tb_xml_error error = TB_ZERO;
        char output[2048] = {0};
        memcpy(file, everything, length);
        if (wide)
        {
            length = to_utf16(everything, false, true, file);
        }
        for (size_t change = 0; change < 1 + tb_test_random_below(4); change++)
        {
            file[tb_test_random_below(length)] =
                (unsigned char)replacements[tb_test_random_below(sizeof(replacements) - 1)];
        }
        options.flags = (unsigned)tb_test_random_below(4);
        {
            const tb_xml_result result =
                tb_xml_parse(file, length, &options, arena, &document, &error);
            TB_TEST_CONTEXT("trial %zu", trial);
            TB_TEST_REQUIRE((result == TB_XML_OK) == (document != NULL));
            TB_TEST_REQUIRE((result == TB_XML_OK) == (error.reason[0] == '\0'));
        }
        if (document != NULL)
        {
            (void)draw(document, tb_xml_first(document, TB_XML_NO_NODE), output, sizeof(output));
        }
        tb_arena_destroy(arena);
    }
}

TB_TEST(serialize_xml, an_arena_that_fills_is_reported_wherever_it_fills)
{
    static unsigned char memory[1 << 17];
    size_t refused = 0;
    bool parsed = false;
    for (size_t size = 1024; !parsed; size += 1024)
    {
        tb_arena *arena = NULL;
        const tb_xml_document *document = NULL;
        tb_xml_error error = TB_ZERO;
        tb_xml_result result = TB_XML_OK;
        TB_TEST_REQUIRE_UINT(size, <=, sizeof(memory));
        arena = tb_arena_create_fixed(memory, size);
        result = tb_xml_parse(everything, sizeof(everything) - 1, NULL, arena, &document, &error);
        TB_TEST_CONTEXT("%zu bytes", size);
        parsed = result == TB_XML_OK;
        TB_TEST_EXPECT(parsed || result == TB_XML_NO_MEMORY);
        TB_TEST_EXPECT(parsed == (document != NULL));
        refused += parsed ? 0u : 1u;
        tb_arena_destroy(arena);
    }
    TB_TEST_EXPECT_UINT(refused, >, 0);
}

static void xml_contract(void *context)
{
    const size_t choice = *(const size_t *)context;
    /* A broken contract never returns, so nothing here may need releasing. */
    static unsigned char memory[1 << 17];
    tb_arena *const arena = tb_arena_create_fixed(memory, sizeof(memory));
    const tb_xml_document *document = NULL;
    tb_text name = TB_ZERO;
    tb_text value = TB_ZERO;
    (void)tb_xml_parse("<a b=''/>", 9, NULL, arena, &document, NULL);
    switch (choice)
    {
    case 0:
        (void)tb_xml_kind_of(document, TB_XML_NO_NODE);
        break;
    case 1:
        (void)tb_xml_next(document, 2);
        break;
    case 2:
        tb_xml_attribute_at(document, 1, 1, &name, &value);
        break;
    case 3:
        (void)tb_xml_parse(NULL, 1, NULL, arena, &document, NULL);
        break;
    default:
        (void)tb_xml_root(NULL);
        break;
    }
    tb_arena_destroy(arena);
}

TB_TEST(serialize_xml, contract_violations_are_assertions)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    for (size_t choice = 0; choice < 5; choice++)
    {
        TB_TEST_CONTEXT("case %zu", choice);
        TB_TEST_EXPECT_TRAP(xml_contract, &choice, "assertion failed");
    }
}
