/* XML writing: the exact text in both styles, every escape, what XML cannot hold refused, documents
 * that read back the same, a sink that fails, memory that runs out, and structure misuse caught. */
#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/xml.h"
#include "test_allocator.h"

#include <string.h>

/* A writer into a buffer stream, and what it wrote as a C string. */
typedef struct written
{
    tb_stream sink;
    tb_xml_writer *writer;
    char text[4096];
} written;

static void start(written *output, tb_xml_style style)
{
    *output = TB_LITERAL(written) TB_ZERO;
    tb_stream_open_buffer(NULL, &output->sink);
    TB_TEST_REQUIRE_UINT(tb_xml_writer_create(&output->sink, style, NULL, &output->writer), ==,
                         TB_XML_OK);
}

static void finish(written *output, const char *expected)
{
    size_t length = 0;
    const unsigned char *bytes = NULL;
    TB_TEST_EXPECT_UINT(tb_xml_writer_finish(output->writer), ==, TB_XML_OK);
    bytes = tb_stream_buffer_bytes(&output->sink, &length);
    TB_TEST_REQUIRE_UINT(length, <, sizeof(output->text));
    memcpy(output->text, bytes, length);
    output->text[length] = '\0';
    tb_xml_writer_destroy(output->writer);
    (void)tb_stream_close(&output->sink);
    TB_TEST_EXPECT_STRING(output->text, ==, expected);
}

static void write_sample(tb_xml_writer *writer)
{
    const tb_xml_doctype doctype = {.name = TB_TEXT("song"), .system_id = TB_TEXT("a.dtd")};
    (void)tb_xml_write_declaration(writer);
    (void)tb_xml_write_doctype(writer, &doctype);
    (void)tb_xml_write_comment(writer, TB_TEXT(" made "));
    (void)tb_xml_write_begin(writer, TB_TEXT("song"));
    (void)tb_xml_write_attribute(writer, TB_TEXT("key"), TB_TEXT("G"));
    (void)tb_xml_write_attribute(writer, TB_TEXT("xml:lang"), TB_TEXT(""));
    (void)tb_xml_write_begin(writer, TB_TEXT("pitch"));
    (void)tb_xml_write_element(writer, TB_TEXT("step"), TB_TEXT("C"));
    (void)tb_xml_write_element(writer, TB_TEXT("rest"), TB_TEXT(""));
    (void)tb_xml_write_end(writer);
    (void)tb_xml_write_instruction(writer, TB_TEXT("app"), TB_TEXT("now"));
    (void)tb_xml_write_instruction(writer, TB_TEXT("app"), TB_TEXT(""));
    TB_TEST_EXPECT_UINT(tb_xml_write_end(writer), ==, TB_XML_OK);
}

TB_TEST(serialize_xml_writer, both_styles_write_the_same_elements)
{
    written output = TB_ZERO;
    start(&output, TB_XML_COMPACT);
    write_sample(output.writer);
    finish(&output,
           "<?xml version=\"1.0\" encoding=\"UTF-8\"?><!DOCTYPE song SYSTEM \"a.dtd\">"
           "<!-- made --><song key=\"G\" xml:lang=\"\"><pitch><step>C</step><rest/></pitch>"
           "<?app now?><?app?></song>");
    start(&output, TB_XML_INDENTED);
    write_sample(output.writer);
    finish(&output, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE song SYSTEM \"a.dtd\">\n"
                    "<!-- made -->\n<song key=\"G\" xml:lang=\"\">\n  <pitch>\n    <step>C</step>\n"
                    "    <rest/>\n  </pitch>\n  <?app now?>\n  <?app?>\n</song>\n");
}

TB_TEST(serialize_xml_writer, what_would_be_markup_is_escaped)
{
    written output = TB_ZERO;
    start(&output, TB_XML_COMPACT);
    (void)tb_xml_write_begin(output.writer, TB_TEXT("a"));
    (void)tb_xml_write_attribute(output.writer, TB_TEXT("b"), TB_TEXT("<&>\"'\t\r\n\xE2\x99\xAF"));
    (void)tb_xml_write_text(output.writer, TB_TEXT("<&>\"'\t\r\n\xE2\x99\xAF]]>"));
    (void)tb_xml_write_end(output.writer);
    finish(&output, "<a b=\"&lt;&amp;&gt;&quot;'&#9;&#13;&#10;\xE2\x99\xAF\">"
                    "&lt;&amp;&gt;\"'\t&#13;\n\xE2\x99\xAF]]&gt;</a>");
}

/* Space beside text would be text. */
TB_TEST(serialize_xml_writer, text_with_elements_in_it_is_given_no_space)
{
    written output = TB_ZERO;
    start(&output, TB_XML_INDENTED);
    (void)tb_xml_write_begin(output.writer, TB_TEXT("p"));
    (void)tb_xml_write_text(output.writer, TB_TEXT("so "));
    (void)tb_xml_write_begin(output.writer, TB_TEXT("b"));
    (void)tb_xml_write_element(output.writer, TB_TEXT("i"), TB_TEXT("very"));
    (void)tb_xml_write_end(output.writer);
    (void)tb_xml_write_text(output.writer, TB_TEXT(" good"));
    (void)tb_xml_write_end(output.writer);
    finish(&output, "<p>so <b>\n    <i>very</i>\n  </b> good</p>\n");
}

/* ---------------------------------------------------------------------------
 * What is refused.
 * ------------------------------------------------------------------------- */

typedef tb_xml_result write_something(tb_xml_writer *writer, tb_text text);

static tb_xml_result write_value(tb_xml_writer *writer, tb_text text)
{
    return tb_xml_write_attribute(writer, TB_TEXT("other"), text);
}

static tb_xml_result write_named_attribute(tb_xml_writer *writer, tb_text text)
{
    return tb_xml_write_attribute(writer, text, TB_TEXT(""));
}

static tb_xml_result write_target(tb_xml_writer *writer, tb_text text)
{
    return tb_xml_write_instruction(writer, text, TB_TEXT(""));
}

static tb_xml_result write_instruction_text(tb_xml_writer *writer, tb_text text)
{
    return tb_xml_write_instruction(writer, TB_TEXT("app"), text);
}

static void expect_refused(const char *what, write_something *try_it, tb_text text)
{
    written output = TB_ZERO;
    size_t length = 0;
    TB_TEST_CONTEXT("%s: %.*s", what, (int)text.length, text.bytes);
    start(&output, TB_XML_COMPACT);
    (void)tb_xml_write_begin(output.writer, TB_TEXT("a"));
    (void)tb_xml_write_attribute(output.writer, TB_TEXT("there"), TB_TEXT(""));
    TB_TEST_EXPECT_UINT(try_it(output.writer, text), ==, TB_XML_INVALID);
    /* The failure is kept, and nothing more is asked of the calls after it. */
    TB_TEST_EXPECT_UINT(tb_xml_write_text(output.writer, TB_TEXT("b")), ==, TB_XML_INVALID);
    TB_TEST_EXPECT_UINT(tb_xml_writer_finish(output.writer), ==, TB_XML_INVALID);
    (void)tb_stream_buffer_bytes(&output.sink, &length);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    tb_xml_writer_destroy(output.writer);
    (void)tb_stream_close(&output.sink);
}

TB_TEST(serialize_xml_writer, what_xml_cannot_hold_is_refused)
{
    static const tb_text texts[] = {TB_TEXT_INIT("\x01"), TB_TEXT_INIT("a\x1F"),
                                    TB_TEXT_INIT("\xFF"), TB_TEXT_INIT("\xEF\xBF\xBF"),
                                    TB_TEXT_INIT("a\0b")};
    static const tb_text names[] = {TB_TEXT_INIT(""), TB_TEXT_INIT("1a"), TB_TEXT_INIT("a b"),
                                    TB_TEXT_INIT("a>"), TB_TEXT_INIT("\xFF")};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(texts); index++)
    {
        expect_refused("text", tb_xml_write_text, texts[index]);
        expect_refused("value", write_value, texts[index]);
        expect_refused("comment", tb_xml_write_comment, texts[index]);
        expect_refused("instruction", write_instruction_text, texts[index]);
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        expect_refused("element", tb_xml_write_begin, names[index]);
        expect_refused("attribute", write_named_attribute, names[index]);
        expect_refused("target", write_target, names[index]);
    }
    expect_refused("attribute again", write_named_attribute, TB_TEXT("there"));
    expect_refused("target", write_target, TB_TEXT("XML"));
    expect_refused("comment", tb_xml_write_comment, TB_TEXT("a--b"));
    expect_refused("comment", tb_xml_write_comment, TB_TEXT("a-"));
    expect_refused("comment", tb_xml_write_comment, TB_TEXT("a\rb"));
    expect_refused("instruction", write_instruction_text, TB_TEXT("a?>b"));
    expect_refused("instruction", write_instruction_text, TB_TEXT(" a"));
}

TB_TEST(serialize_xml_writer, a_doctype_has_identifiers_that_can_be_quoted)
{
    const tb_xml_doctype refused[] = {
        {.name = TB_TEXT("")},
        {.name = TB_TEXT("a"), .public_id = TB_TEXT("p")},
        {.name = TB_TEXT("a"), .public_id = TB_TEXT("{"), .system_id = TB_TEXT("s")},
        {.name = TB_TEXT("a"), .system_id = TB_TEXT("\"'")},
    };
    const tb_xml_doctype doctype = {.name = TB_TEXT("a"),
                                    .public_id = TB_TEXT("-//X//Y's"),
                                    .system_id = TB_TEXT("say \"so\"")};
    written output = TB_ZERO;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(refused); index++)
    {
        TB_TEST_CONTEXT("doctype %zu", index);
        start(&output, TB_XML_COMPACT);
        TB_TEST_EXPECT_UINT(tb_xml_write_doctype(output.writer, &refused[index]), ==,
                            TB_XML_INVALID);
        tb_xml_writer_destroy(output.writer);
        (void)tb_stream_close(&output.sink);
    }
    start(&output, TB_XML_COMPACT);
    (void)tb_xml_write_doctype(output.writer, &doctype);
    (void)tb_xml_write_element(output.writer, TB_TEXT("a"), TB_TEXT(""));
    finish(&output, "<!DOCTYPE a PUBLIC \"-//X//Y's\" 'say \"so\"'><a/>");
}

/* ---------------------------------------------------------------------------
 * Documents.
 * ------------------------------------------------------------------------- */

static const tb_xml_document *parse(const void *bytes, size_t length, tb_arena *arena)
{
    const tb_xml_document *document = NULL;
    const tb_xml_options options = {.flags = TB_XML_KEEP_COMMENTS};
    tb_xml_error error = TB_ZERO;
    TB_TEST_REQUIRE_UINT(tb_xml_parse(bytes, length, &options, arena, &document, &error), ==,
                         TB_XML_OK);
    return document;
}

static void expect_text(tb_text actual, tb_text expected)
{
    TB_TEST_EXPECT_UINT(actual.length, ==, expected.length);
    TB_TEST_EXPECT(tb_text_equal(actual, expected));
}

/* Nodes are numbered as they are written, so the same documents have the same nodes. */
static void expect_same(const tb_xml_document *actual, const tb_xml_document *expected)
{
    TB_TEST_REQUIRE_UINT(tb_xml_node_count(actual), ==, tb_xml_node_count(expected));
    for (tb_xml_node node = 1; node <= tb_xml_node_count(expected); node++)
    {
        TB_TEST_CONTEXT("node %u", (unsigned)node);
        TB_TEST_EXPECT_UINT(tb_xml_kind_of(actual, node), ==, tb_xml_kind_of(expected, node));
        TB_TEST_EXPECT_UINT(tb_xml_parent(actual, node), ==, tb_xml_parent(expected, node));
        expect_text(tb_xml_name(actual, node), tb_xml_name(expected, node));
        expect_text(tb_xml_text(actual, node), tb_xml_text(expected, node));
        TB_TEST_REQUIRE_UINT(tb_xml_attribute_count(actual, node), ==,
                             tb_xml_attribute_count(expected, node));
        for (size_t index = 0; index < tb_xml_attribute_count(expected, node); index++)
        {
            tb_text names[2] = TB_ZERO;
            tb_text values[2] = TB_ZERO;
            tb_xml_attribute_at(actual, node, index, &names[0], &values[0]);
            tb_xml_attribute_at(expected, node, index, &names[1], &values[1]);
            expect_text(names[0], names[1]);
            expect_text(values[0], values[1]);
        }
    }
}

static const char everything[] =
    "<!DOCTYPE song PUBLIC \"-//A//B\" 'c.dtd'><!-- before --><song key=\"G&#9839;&#10;\" a='&lt;'>"
    "<title>Caf\xC3\xA9 &amp; <![CDATA[<tea>]]>&#13;</title><?app now?><empty/><space> </space>"
    "<mixed><b>x</b> and <i><u/></i></mixed><deep><er><est/></er></deep></song><!-- after -->";

TB_TEST(serialize_xml_writer, a_document_reads_back_the_same)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_xml_document *const document = parse(everything, sizeof(everything) - 1, arena);
    const tb_xml_style styles[] = {TB_XML_COMPACT, TB_XML_INDENTED};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(styles); index++)
    {
        written output = TB_ZERO;
        size_t length = 0;
        const unsigned char *bytes = NULL;
        tb_xml_doctype doctype = TB_ZERO;
        start(&output, styles[index]);
        TB_TEST_EXPECT_UINT(tb_xml_write_document(output.writer, document), ==, TB_XML_OK);
        TB_TEST_EXPECT_UINT(tb_xml_writer_finish(output.writer), ==, TB_XML_OK);
        bytes = tb_stream_buffer_bytes(&output.sink, &length);
        const tb_xml_document *const again = parse(bytes, length, arena);
        expect_same(again, document);
        TB_TEST_REQUIRE(tb_xml_doctype_of(again, &doctype));
        expect_text(doctype.public_id, TB_TEXT("-//A//B"));
        tb_xml_writer_destroy(output.writer);
        (void)tb_stream_close(&output.sink);
    }
    tb_arena_destroy(arena);
}

TB_TEST(serialize_xml_writer, a_node_is_written_into_another_document)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_xml_document *const document = parse(everything, sizeof(everything) - 1, arena);
    const tb_xml_node song = tb_xml_root(document);
    written output = TB_ZERO;
    start(&output, TB_XML_INDENTED);
    (void)tb_xml_write_begin(output.writer, TB_TEXT("list"));
    (void)tb_xml_write_node(output.writer, document, tb_xml_child(document, song, TB_TEXT("deep")));
    (void)tb_xml_write_node(output.writer, document,
                            tb_xml_child(document, song, TB_TEXT("mixed")));
    (void)tb_xml_write_end(output.writer);
    finish(&output, "<list>\n  <deep>\n    <er>\n      <est/>\n    </er>\n  </deep>\n"
                    "  <mixed><b>x</b> and <i>\n      <u/>\n    </i></mixed>\n</list>\n");
    tb_arena_destroy(arena);
}

/* ---------------------------------------------------------------------------
 * A sink, and memory, that fail.
 * ------------------------------------------------------------------------- */

static tb_stream_result refusing_write(void *state, const void *bytes, size_t length,
                                       size_t *transferred)
{
    (void)state;
    (void)bytes;
    (void)length;
    (void)transferred;
    return TB_STREAM_NO_SPACE;
}

static tb_stream_result nothing_to_release(void *state)
{
    (void)state;
    return TB_STREAM_OK;
}

TB_TEST(serialize_xml_writer, a_sink_that_refuses_is_reported)
{
    static const tb_stream_functions refusing = {.write_bytes = refusing_write,
                                                 .release = nothing_to_release};
    tb_stream sink = {&refusing, NULL};
    tb_xml_writer *writer = NULL;
    /* Small: refused at the finish. */
    TB_TEST_REQUIRE_UINT(tb_xml_writer_create(&sink, TB_XML_COMPACT, NULL, &writer), ==, TB_XML_OK);
    TB_TEST_EXPECT_UINT(tb_xml_write_element(writer, TB_TEXT("a"), TB_TEXT("")), ==, TB_XML_OK);
    TB_TEST_EXPECT_UINT(tb_xml_writer_finish(writer), ==, TB_XML_OUTPUT_FAILED);
    TB_TEST_EXPECT_UINT(tb_xml_writer_finish(writer), ==, TB_XML_OUTPUT_FAILED);
    tb_xml_writer_destroy(writer);
    /* Large: refused when the buffer first fills. */
    TB_TEST_REQUIRE_UINT(tb_xml_writer_create(&sink, TB_XML_COMPACT, NULL, &writer), ==, TB_XML_OK);
    (void)tb_xml_write_begin(writer, TB_TEXT("a"));
    for (size_t index = 0; index < 2000; index++)
    {
        (void)tb_xml_write_element(writer, TB_TEXT("b"), TB_TEXT("text"));
    }
    TB_TEST_EXPECT_UINT(tb_xml_write_end(writer), ==, TB_XML_OUTPUT_FAILED);
    tb_xml_writer_destroy(writer);
    tb_xml_writer_destroy(NULL);
}

/* Elements inside one another, with names long enough that the writer needs more memory twice. */
static tb_xml_result write_deep(tb_stream *sink, const tb_allocator *allocator)
{
    enum
    {
        DEPTH = 40
    };
    tb_xml_writer *writer = NULL;
    tb_xml_result result = tb_xml_writer_create(sink, TB_XML_INDENTED, allocator, &writer);
    if (result != TB_XML_OK)
    {
        TB_TEST_EXPECT_POINTER(writer, ==, NULL);
        return result;
    }
    for (size_t depth = 0; depth < DEPTH; depth++)
    {
        (void)tb_xml_write_begin(writer, TB_TEXT("an-element-of-a-long-name"));
        (void)tb_xml_write_attribute(writer, TB_TEXT("an-attribute-of-one"), TB_TEXT("1"));
    }
    for (size_t depth = 0; depth < DEPTH; depth++)
    {
        (void)tb_xml_write_end(writer);
    }
    result = tb_xml_writer_finish(writer);
    tb_xml_writer_destroy(writer);
    return result;
}

TB_TEST(serialize_xml_writer, memory_that_runs_out_is_a_result)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_xml_result result = TB_XML_NO_MEMORY;
    size_t successes = 0;
    for (; result == TB_XML_NO_MEMORY && successes < 50; successes++)
    {
        tb_stream sink = TB_ZERO;
        TB_TEST_CONTEXT("%zu allocations", successes);
        tb_stream_open_buffer(NULL, &sink);
        tb_test_allocator_fail_after(&tracker, successes);
        result = write_deep(&sink, &allocator);
        TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
        TB_TEST_EXPECT_UINT(tracker.violation_count, ==, 0);
        (void)tb_stream_close(&sink);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_XML_OK);
    TB_TEST_EXPECT_UINT(successes, >, 4);
}

static void writer_contract(void *context)
{
    const size_t choice = *(const size_t *)context;
    /* Everything comes from a fixed arena, so a trap leaves nothing on the heap. */
    static unsigned char memory[32768];
    tb_arena *const arena = tb_arena_create_fixed(memory, sizeof(memory));
    const tb_allocator allocator = tb_arena_allocator(arena);
    const tb_xml_doctype doctype = {.name = TB_TEXT("a")};
    tb_stream sink = TB_ZERO;
    tb_xml_writer *writer = NULL;
    tb_stream_open_buffer(&allocator, &sink);
    (void)tb_xml_writer_create(&sink, TB_XML_COMPACT, &allocator, &writer);
    (void)tb_xml_write_begin(writer, TB_TEXT("a"));
    switch (choice)
    {
    case 0:
        (void)tb_xml_write_declaration(writer);
        break;
    case 1:
        (void)tb_xml_write_doctype(writer, &doctype);
        break;
    case 2:
        (void)tb_xml_write_text(writer, TB_TEXT("b"));
        (void)tb_xml_write_attribute(writer, TB_TEXT("b"), TB_TEXT(""));
        break;
    case 3:
        (void)tb_xml_writer_finish(writer);
        break;
    case 4:
        (void)tb_xml_write_end(writer);
        (void)tb_xml_write_begin(writer, TB_TEXT("a"));
        break;
    case 5:
        (void)tb_xml_write_end(writer);
        (void)tb_xml_write_text(writer, TB_TEXT("b"));
        break;
    case 6:
        (void)tb_xml_write_end(writer);
        (void)tb_xml_write_end(writer);
        break;
    default:
        (void)tb_xml_write_end(writer);
        (void)tb_xml_writer_finish(writer);
        (void)tb_xml_write_comment(writer, TB_TEXT("b"));
        break;
    }
}

TB_TEST(serialize_xml_writer, structure_misuse_is_a_contract_violation)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    for (size_t choice = 0; choice < 8; choice++)
    {
        TB_TEST_CONTEXT("case %zu", choice);
        TB_TEST_EXPECT_TRAP(writer_contract, &choice, "assertion failed");
    }
}
