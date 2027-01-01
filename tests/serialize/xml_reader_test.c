/* XML reading: every kind of markup, every rule of well-formedness the reader
 * keeps with the place and the name its error gives, the limits, and what is
 * refused because it is not read here. */
#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/xml.h"

#include "counting_allocator.h"

#include <string.h>

/* Write each event of a text as one mark and its texts, and return the result. */
static tb_xml_result describe(tb_text text, const tb_xml_options *options, char *output,
                              size_t capacity, tb_xml_error *error)
{
    static const char marks[] = {'?', '!', '<', '>', '"', '[', '#', '%', '.'};
    tb_xml_reader *reader = NULL;
    tb_xml_result result = tb_xml_reader_create(text, options, NULL, &reader);
    tb_xml_token token = TB_ZERO;
    size_t length = 0;
    TB_TEST_REQUIRE_UINT(result, ==, TB_XML_OK);
    output[0] = '\0';
    do
    {
        result = tb_xml_reader_next(reader, &token);
        if (result != TB_XML_OK)
        {
            break;
        }
        length +=
            tb_fmt_buffer(output + length, capacity - length, "%c%.*s", marks[token.event],
                          (int)token.name.length, token.name.length > 0 ? token.name.bytes : "");
        for (size_t index = 0; index < token.attribute_count; index++)
        {
            const tb_xml_attribute *const attribute = &token.attributes[index];
            length += tb_fmt_buffer(output + length, capacity - length, " %.*s=%.*s",
                                    (int)attribute->name.length, attribute->name.bytes,
                                    (int)attribute->value.length, attribute->value.bytes);
        }
        length += tb_fmt_buffer(output + length, capacity - length, "%.*s|", (int)token.text.length,
                                token.text.length > 0 ? token.text.bytes : "");
        TB_TEST_REQUIRE_UINT(length, <, capacity);
    } while (token.event != TB_XML_EVENT_END);
    tb_xml_reader_error(reader, error);
    TB_TEST_EXPECT_UINT(error->result, ==, result);
    if (result != TB_XML_OK)
    {
        /* A failure is kept. */
        TB_TEST_EXPECT_UINT(tb_xml_reader_next(reader, &token), ==, result);
    }
    tb_xml_reader_destroy(reader);
    return result;
}

static void expect_events(const char *text, const char *events)
{
    char output[1024] = {0};
    tb_xml_error error = TB_ZERO;
    TB_TEST_CONTEXT("%s", text);
    TB_TEST_EXPECT_UINT(describe(tb_text_from_cstr(text), NULL, output, sizeof(output), &error), ==,
                        TB_XML_OK);
    TB_TEST_EXPECT_STRING(output, ==, events);
    TB_TEST_EXPECT_STRING(error.reason, ==, "");
}

static void expect_error_with(const char *text, const tb_xml_options *options,
                              tb_xml_result expected, size_t line, size_t column, const char *name)
{
    char output[1024] = {0};
    tb_xml_error error = TB_ZERO;
    TB_TEST_CONTEXT("%s", text);
    TB_TEST_EXPECT_UINT(describe(tb_text_from_cstr(text), options, output, sizeof(output), &error),
                        ==, expected);
    TB_TEST_EXPECT_UINT(error.line, ==, line);
    TB_TEST_EXPECT_UINT(error.column, ==, column);
    TB_TEST_EXPECT_STRING(error.name, ==, name);
    TB_TEST_EXPECT(error.reason != NULL && error.reason[0] != '\0');
}

static void expect_malformed(const char *text, size_t line, size_t column, const char *name)
{
    expect_error_with(text, NULL, TB_XML_MALFORMED, line, column, name);
}

TB_TEST(serialize_xml, every_kind_of_markup_is_an_event)
{
    expect_events("<a/>", "<a|>a|.|");
    expect_events("<a></a>", "<a|>a|.|");
    expect_events("<a b='1' c = \"'2'\" ></a >", "<a b=1 c='2'|>a|.|");
    expect_events("<a>x<b/>y</a>", "<a|\"x|<b|>b|\"y|>a|.|");
    expect_events("<a><![CDATA[<&]]]></a>", "<a|[<&]|>a|.|");
    expect_events("<!-- c --><a><!--d-e--></a><!---->", "# c |<a|#d-e|>a|#|.|");
    expect_events("<?go now?><a><?stop?></a>", "%gonow|<a|%stop|>a|.|");
    expect_events("<?xml version='1.0' encoding=\"utf-8\" standalone='no'?>\n<a/>\r\n",
                  "? version=1.0 encoding=utf-8 standalone=no|<a|>a|.|");
    expect_events("<!DOCTYPE a><a/>", "!a|<a|>a|.|");
    expect_events("<!DOCTYPE a SYSTEM 'x.dtd' ><a/>", "!a system=x.dtd|<a|>a|.|");
    expect_events("<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" "
                  "\"http://www.musicxml.org/dtds/partwise.dtd\"><score-partwise/>",
                  "!score-partwise public=-//Recordare//DTD MusicXML 4.0 Partwise//EN "
                  "system=http://www.musicxml.org/dtds/partwise.dtd|<score-partwise|"
                  ">score-partwise|.|");
    /* A name may be of any script, with a prefix that is left as it is. */
    expect_events("<xml:\xC3\xA9t\xC3\xA9 \xE6\x9B\xB2-1.a=''/>",
                  "<xml:\xC3\xA9t\xC3\xA9 \xE6\x9B\xB2-1.a=|>xml:\xC3\xA9t\xC3\xA9|.|");
    expect_events("\xEF\xBB\xBF<?xml version='1.0'?><a/>", "? version=1.0|<a|>a|.|");
}

/* Decode the one text, or the one attribute, of an element. */
static void expect_decoded(const char *text, const char *decoded)
{
    tb_xml_reader *reader = NULL;
    tb_xml_token token = TB_ZERO;
    char output[64] = {0};
    tb_text raw = TB_ZERO;
    tb_xml_text_kind kind = TB_XML_ATTRIBUTE_VALUE;
    bool escaped = false;
    size_t length = 0;
    TB_TEST_CONTEXT("%s", text);
    TB_TEST_REQUIRE_UINT(tb_xml_reader_create(tb_text_from_cstr(text), NULL, NULL, &reader), ==,
                         TB_XML_OK);
    TB_TEST_REQUIRE_UINT(tb_xml_reader_next(reader, &token), ==, TB_XML_OK);
    if (token.attribute_count > 0)
    {
        raw = token.attributes[0].value;
        escaped = token.attributes[0].escaped;
    }
    else
    {
        TB_TEST_REQUIRE_UINT(tb_xml_reader_next(reader, &token), ==, TB_XML_OK);
        raw = token.text;
        escaped = token.escaped;
        kind = token.event == TB_XML_EVENT_CDATA ? TB_XML_LITERAL : TB_XML_CONTENT;
    }
    TB_TEST_REQUIRE_UINT(raw.length, <=, sizeof(output));
    length = tb_xml_unescape(raw, kind, output);
    TB_TEST_EXPECT(tb_text_equal(tb_text_make(output, length), tb_text_from_cstr(decoded)));
    TB_TEST_EXPECT(escaped == !tb_text_equal(raw, tb_text_from_cstr(decoded)));
    tb_xml_reader_destroy(reader);
}

TB_TEST(serialize_xml, references_and_line_ends_decode)
{
    expect_decoded("<a>&amp;&lt;&gt;&quot;&apos;</a>", "&<>\"'");
    expect_decoded("<a>&#9837;&#x266F;&#x1D11E;</a>", "\xE2\x99\xAD\xE2\x99\xAF\xF0\x9D\x84\x9E");
    expect_decoded("<a>&#00000000000000000065;</a>", "A");
    /* What a reference makes is not read again. */
    expect_decoded("<a>&amp;lt;</a>", "&lt;");
    expect_decoded("<a>1\r\n2\r3\n4</a>", "1\n2\n3\n4");
    expect_decoded("<a>plain</a>", "plain");
    expect_decoded("<a><![CDATA[&amp;\r\n]]></a>", "&amp;\n");
    /* In a value white space is a space, but for what a reference makes. */
    expect_decoded("<a b='1\r\n2\t3\n4&#10;5'/>", "1 2 3 4\n5");
}

TB_TEST(serialize_xml, what_is_not_well_formed_is_refused_where_it_is)
{
    expect_malformed("<a>\n<b></c></a>", 2, 4, "b");
    expect_malformed("<a b='1' b='2'/>", 1, 10, "b");
    expect_malformed("<a b='1'c='2'/>", 1, 9, "a");
    expect_malformed("<a b=1/>", 1, 6, "b");
    expect_malformed("<a b/>", 1, 5, "b");
    expect_malformed("<a b='<'/>", 1, 7, "b");
    expect_malformed("<a b='&'/>", 1, 8, "");
    expect_malformed("<a>&flat;</a>", 1, 4, "flat");
    expect_malformed("<a>&amp </a>", 1, 8, "amp");
    expect_malformed("<a>& b</a>", 1, 5, "");
    expect_malformed("<a>&#;</a>", 1, 6, "");
    expect_malformed("<a>&#x;</a>", 1, 7, "");
    expect_malformed("<a>&#X41;</a>", 1, 6, "");
    expect_malformed("<a>&#0;</a>", 1, 4, "&#0;");
    expect_malformed("<a>&#xD800;</a>", 1, 4, "&#xD800;");
    expect_malformed("<a>&#xFFFE;</a>", 1, 4, "&#xFFFE;");
    expect_malformed("<a>&#99999999999999999999;</a>", 1, 4, "&#99999999999999999999;");
    expect_malformed("<a>]]></a>", 1, 4, "a");
    expect_malformed("<a>\x01</a>", 1, 4, "a");
    expect_malformed("<a>\xEF\xBF\xBF</a>", 1, 4, "a");
    expect_malformed("<a b='\x1F'/>", 1, 7, "b");
    expect_malformed("<1a/>", 1, 2, "");
    expect_malformed("< a/>", 1, 2, "");
    expect_malformed("<a/ >", 1, 4, "a");
    expect_malformed("<a/><b/>", 1, 5, "b");
    expect_malformed("<a/>text", 1, 5, "");
    expect_malformed("text<a/>", 1, 1, "");
    expect_malformed("</a>", 1, 1, "a");
    expect_malformed("<a><!-- a -- b --></a>", 1, 13, "");
    expect_malformed("<a><!--a---></a>", 1, 11, "");
    expect_malformed("<a><!ELEMENT b ANY></a>", 1, 4, "");
    expect_malformed("<![CDATA[x]]><a/>", 1, 1, "");
    expect_malformed("<a><!DOCTYPE a></a>", 1, 4, "");
    expect_malformed("<a/><!DOCTYPE a>", 1, 5, "a");
    expect_malformed("<!DOCTYPE a><!DOCTYPE a><a/>", 1, 13, "a");
    expect_malformed("<!DOCTYPE><a/>", 1, 10, "");
    expect_malformed("<!DOCTYPE a PUBLIC 'x'><a/>", 1, 23, "system");
    expect_malformed("<!DOCTYPE a PUBLIC '{' 'y'><a/>", 1, 21, "public");
    expect_malformed("<!DOCTYPE a OTHER 'x'><a/>", 1, 13, "OTHER");
    expect_malformed("<a><? b?></a>", 1, 6, "");
    expect_malformed("<a><?b!?></a>", 1, 7, "b");
    /* The declaration comes first, and says what it says in order. */
    expect_malformed(" <?xml version='1.0'?><a/>", 1, 2, "xml");
    expect_malformed("<?XML version='1.0'?><a/>", 1, 1, "XML");
    expect_malformed("<?xml encoding='UTF-8'?><a/>", 1, 1, "");
    expect_malformed("<?xml version='1.0' standalone='no' encoding='UTF-8'?><a/>", 1, 37,
                     "encoding");
    expect_malformed("<?xml version='1.0' standalone='maybe'?><a/>", 1, 33, "maybe");
    expect_malformed("<?xml version='1.0' other='1'?><a/>", 1, 21, "other");
    expect_malformed("<?xml version='1.0'><a/>", 1, 20, "");
}

TB_TEST(serialize_xml, a_text_that_ends_early_says_so)
{
    expect_error_with("", NULL, TB_XML_TRUNCATED, 1, 1, "");
    expect_error_with("  \n", NULL, TB_XML_TRUNCATED, 2, 1, "");
    expect_error_with("<a>\n<b>", NULL, TB_XML_TRUNCATED, 2, 4, "b");
    expect_error_with("<a b='1", NULL, TB_XML_TRUNCATED, 1, 6, "b");
    expect_error_with("<a><!-- b", NULL, TB_XML_TRUNCATED, 1, 4, "");
    expect_error_with("<a><![CDATA[b]]", NULL, TB_XML_TRUNCATED, 1, 4, "");
    expect_error_with("<a>&am", NULL, TB_XML_TRUNCATED, 1, 7, "am");
}

TB_TEST(serialize_xml, what_is_not_read_here_is_unsupported_and_not_malformed)
{
    expect_error_with("<?xml version='1.1'?><a/>", NULL, TB_XML_UNSUPPORTED, 1, 16, "1.1");
    expect_error_with("<?xml version='1.0' encoding='ISO-8859-1'?><a/>", NULL, TB_XML_UNSUPPORTED,
                      1, 31, "ISO-8859-1");
    /* No entity can be declared, so none can name a file or expand without end. */
    expect_error_with("<!DOCTYPE a [<!ENTITY b 'c'>]><a>&b;</a>", NULL, TB_XML_UNSUPPORTED, 1, 13,
                      "a");
    expect_error_with("<!DOCTYPE a [<!ENTITY b SYSTEM 'file:///etc/passwd'>]><a>&b;</a>", NULL,
                      TB_XML_UNSUPPORTED, 1, 13, "a");
    expect_error_with("<!DOCTYPE a SYSTEM 'b.dtd'><a>&b;</a>", NULL, TB_XML_UNSUPPORTED, 1, 31,
                      "b");
}

TB_TEST(serialize_xml, bytes_that_are_not_utf8_are_refused_where_they_are)
{
    expect_error_with("<a>\n\xFF</a>", NULL, TB_XML_BAD_ENCODING, 2, 1, "");
    expect_error_with("<a>\xC3</a>", NULL, TB_XML_BAD_ENCODING, 1, 4, "");
}

TB_TEST(serialize_xml, limits_stop_a_reader_just_past_them)
{
    tb_xml_options options = TB_ZERO;
    char output[1024] = {0};
    tb_xml_error error = TB_ZERO;
    options.max_depth = 2;
    TB_TEST_EXPECT_UINT(
        describe(TB_TEXT("<a><b/><b/></a>"), &options, output, sizeof(output), &error), ==,
        TB_XML_OK);
    expect_error_with("<a><b><c/></b></a>", &options, TB_XML_TOO_DEEP, 1, 7, "c");
    options.max_attributes = 2;
    TB_TEST_EXPECT_UINT(
        describe(TB_TEXT("<a b='' c=''/>"), &options, output, sizeof(output), &error), ==,
        TB_XML_OK);
    expect_error_with("<a b='' c='' d=''/>", &options, TB_XML_TOO_MANY_ATTRIBUTES, 1, 14, "d");
    options.max_length = 4;
    TB_TEST_EXPECT_UINT(describe(TB_TEXT("<a/>"), &options, output, sizeof(output), &error), ==,
                        TB_XML_OK);
    expect_error_with("<ab/>", &options, TB_XML_TOO_LARGE, 1, 1, "");
    options.max_length = 0;
    options.flags = 4;
    expect_error_with("<a/>", &options, TB_XML_INVALID, 1, 1, "");
}

TB_TEST(serialize_xml, a_long_name_is_cut_at_a_whole_character_in_an_error)
{
    char text[256] = {0};
    char output[1024] = {0};
    tb_xml_error error = TB_ZERO;
    size_t length = 0;
    text[length++] = '<';
    for (size_t index = 0; index < 62; index++)
    {
        text[length++] = 'n';
    }
    memcpy(text + length, "\xC3\xA9>", 3);
    TB_TEST_EXPECT_UINT(describe(tb_text_from_cstr(text), NULL, output, sizeof(output), &error), ==,
                        TB_XML_TRUNCATED);
    TB_TEST_EXPECT_UINT(tb_str_length(error.name), ==, 62);
}

TB_TEST(serialize_xml, lines_end_in_any_of_three_ways)
{
    static const struct
    {
        size_t offset;
        size_t line;
        size_t column;
    } places[] = {{0, 1, 1}, {1, 1, 2}, {2, 2, 1}, {3, 2, 2}, {5, 3, 1}, {7, 4, 1}, {99, 4, 2}};
    const tb_text text = TB_TEXT("a\nb\r\nc\rd");
    size_t line = 0;
    size_t column = 0;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(places); index++)
    {
        TB_TEST_CONTEXT("offset %zu", places[index].offset);
        tb_xml_locate_in(text, places[index].offset, &line, &column);
        TB_TEST_EXPECT_UINT(line, ==, places[index].line);
        TB_TEST_EXPECT_UINT(column, ==, places[index].column);
    }
    /* A byte order mark is no part of the first line. */
    tb_xml_locate_in(TB_TEXT("\xEF\xBB\xBF<a"), 4, &line, &column);
    TB_TEST_EXPECT_UINT(line, ==, 1);
    TB_TEST_EXPECT_UINT(column, ==, 2);
}

/* An allocator that gives `left` blocks and then no more. */
typedef struct failing_allocator
{
    tb_allocator inner;
    size_t left;
} failing_allocator;

static void *fail_after(void *context, void *memory, size_t old_size, size_t new_size,
                        size_t alignment)
{
    failing_allocator *const failing = (failing_allocator *)context;
    if (new_size > 0)
    {
        if (failing->left == 0)
        {
            return NULL;
        }
        failing->left--;
    }
    return failing->inner.function(failing->inner.context, memory, old_size, new_size, alignment);
}

TB_TEST(serialize_xml, a_reader_without_memory_says_so_and_leaks_nothing)
{
    tb_counting_allocator counting = TB_ZERO;
    failing_allocator failing = TB_ZERO;
    tb_allocator allocator = TB_ZERO;
    size_t allowed = 0;
    bool read = false;
    char text[512] = {0};
    size_t length = 0;
    /* Deep and wide enough to grow both of the reader's arrays twice. */
    for (size_t index = 0; index < 20; index++)
    {
        length += tb_fmt_buffer(text + length, sizeof(text) - length, "<a>");
    }
    length += tb_fmt_buffer(text + length, sizeof(text) - length, "<b");
    for (size_t index = 0; index < 20; index++)
    {
        length += tb_fmt_buffer(text + length, sizeof(text) - length, " a%zu=''", index);
    }
    length += tb_fmt_buffer(text + length, sizeof(text) - length, "/>");
    for (size_t index = 0; index < 20; index++)
    {
        length += tb_fmt_buffer(text + length, sizeof(text) - length, "</a>");
    }
    failing.inner = tb_counting_allocator_start(&counting);
    allocator.function = fail_after;
    allocator.context = &failing;
    for (allowed = 0; !read; allowed++)
    {
        tb_xml_reader *reader = NULL;
        tb_xml_token token = TB_ZERO;
        tb_xml_result result = TB_XML_OK;
        TB_TEST_CONTEXT("%zu blocks", allowed);
        TB_TEST_REQUIRE_UINT(allowed, <, 16);
        failing.left = allowed;
        result = tb_xml_reader_create(tb_text_make(text, length), NULL, &allocator, &reader);
        TB_TEST_EXPECT((result == TB_XML_OK) == (reader != NULL));
        while (result == TB_XML_OK && token.event != TB_XML_EVENT_END)
        {
            result = tb_xml_reader_next(reader, &token);
        }
        read = result == TB_XML_OK;
        TB_TEST_EXPECT(read || result == TB_XML_NO_MEMORY);
        tb_xml_reader_destroy(reader);
        TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    }
    TB_TEST_EXPECT_UINT(allowed, >, 5);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
}

TB_TEST(serialize_xml_reader, tells_names_from_other_texts)
{
    static const char *const names[] = {"a",     "_",         ":",        "xlink:href",
                                        "a-1.b", "\xC3\xA9t", "e\xCC\x81"};
    static const char *const tokens[] = {"1", "-a", ".5", "\xC2\xB7"};
    static const char *const neither[] = {"", " a", "a b", "a,", "\xE2\x99\xAD", "a\xFF"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        TB_TEST_CONTEXT("\"%s\"", names[index]);
        TB_TEST_EXPECT(tb_xml_is_name(tb_text_from_cstr(names[index])));
        TB_TEST_EXPECT(tb_xml_is_name_token(tb_text_from_cstr(names[index])));
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(tokens); index++)
    {
        TB_TEST_CONTEXT("\"%s\"", tokens[index]);
        TB_TEST_EXPECT(!tb_xml_is_name(tb_text_from_cstr(tokens[index])));
        TB_TEST_EXPECT(tb_xml_is_name_token(tb_text_from_cstr(tokens[index])));
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(neither); index++)
    {
        TB_TEST_CONTEXT("\"%s\"", neither[index]);
        TB_TEST_EXPECT(!tb_xml_is_name(tb_text_from_cstr(neither[index])));
        TB_TEST_EXPECT(!tb_xml_is_name_token(tb_text_from_cstr(neither[index])));
    }
}
