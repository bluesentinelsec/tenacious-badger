/* XML reading, and writing back, of a text like a score's: small elements with a short text or an
 * attribute each, indented, as MusicXML is. Operations are bytes of text, so
 * the numbers are nanoseconds per byte. */
#include "tb_bench.h"

#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/xml.h"

#include <stddef.h>
#include <stdint.h>

#define XML_BENCH_NOTES ((size_t)20000)
#define XML_BENCH_NOTE_BYTES ((size_t)256)

typedef struct xml_state
{
    char *text;
    size_t length;
    tb_arena *arena;
    const tb_xml_document *document; /* In an arena that is not reset. */
} xml_state;

static void run_reader(void *context)
{
    const xml_state *const state = (const xml_state *)context;
    tb_xml_reader *reader = NULL;
    uint64_t events = 0;
    if (tb_xml_reader_create(tb_text_make(state->text, state->length), NULL, NULL, &reader) ==
        TB_XML_OK)
    {
        tb_xml_token token = TB_ZERO;
        while (tb_xml_reader_next(reader, &token) == TB_XML_OK && token.event != TB_XML_EVENT_END)
        {
            events++;
        }
    }
    tb_xml_reader_destroy(reader);
    tb_bench_keep(events);
}

static void run_parse(void *context)
{
    const xml_state *const state = (const xml_state *)context;
    const tb_xml_document *document = NULL;
    tb_arena_reset(state->arena);
    (void)tb_xml_parse(state->text, state->length, NULL, state->arena, &document, NULL);
    tb_bench_keep(document == NULL ? 0 : tb_xml_node_count(document));
}

/* The document back to a stream that keeps nothing. */
static tb_stream_result take_bytes(void *state, const void *bytes, size_t length,
                                   size_t *transferred)
{
    (void)state;
    (void)bytes;
    *transferred = length;
    return TB_STREAM_OK;
}

static tb_stream_result release_nothing(void *state)
{
    (void)state;
    return TB_STREAM_OK;
}

static void run_write(void *context)
{
    static const tb_stream_functions keeping_nothing = {.write_bytes = take_bytes,
                                                        .release = release_nothing};
    const xml_state *const state = (const xml_state *)context;
    tb_stream sink = {&keeping_nothing, NULL};
    tb_xml_writer *writer = NULL;
    if (tb_xml_writer_create(&sink, TB_XML_INDENTED, NULL, &writer) == TB_XML_OK)
    {
        (void)tb_xml_write_document(writer, state->document);
        tb_bench_keep((uint64_t)tb_xml_writer_finish(writer));
    }
    tb_xml_writer_destroy(writer);
}

void tb_bench_xml(tb_bench *bench)
{
    xml_state state = {0};
    tb_arena *kept = NULL;
    size_t notes = 0;
    size_t capacity = 0;
    tb_bench_case cases[3] = {
        {.name = "read a score", .variant = "tb_xml_reader_next", .run = run_reader},
        {.name = "read a score", .variant = "tb_xml_parse", .run = run_parse},
        {.name = "write a score", .variant = "tb_xml_write_document", .run = run_write},
    };
    if (!tb_bench_wants(bench, "xml"))
    {
        return;
    }
    notes = tb_bench_size(bench, XML_BENCH_NOTES);
    capacity = notes * XML_BENCH_NOTE_BYTES + XML_BENCH_NOTE_BYTES;
    state.text = (char *)tb_malloc(capacity);
    state.length = tb_fmt_buffer(state.text, capacity, "<?xml version=\"1.0\"?>\n<score>\n");
    for (size_t index = 0; index < notes; index++)
    {
        state.length +=
            tb_fmt_buffer(state.text + state.length, capacity - state.length,
                          "  <note default-x=\"%zu.5\">\n    <pitch>\n      <step>%c</step>\n"
                          "      <octave>%zu</octave>\n    </pitch>\n    <duration>%zu</duration>\n"
                          "    <voice>1</voice>\n    <type>quarter</type>\n  </note>\n",
                          index % 200, (char)('A' + index % 7), 2 + index % 5, 1 + index % 8);
    }
    state.length += tb_fmt_buffer(state.text + state.length, capacity - state.length, "</score>\n");
    state.arena = tb_arena_create(0);
    kept = tb_arena_create(0);
    (void)tb_xml_parse(state.text, state.length, NULL, kept, &state.document, NULL);
    for (size_t index = 0; index < 3; index++)
    {
        cases[index].context = &state;
        cases[index].operations = (double)state.length;
    }
    tb_bench_measure(bench, "xml", cases, 3);
    tb_arena_destroy(state.arena);
    tb_arena_destroy(kept);
    tb_free(state.text);
}
