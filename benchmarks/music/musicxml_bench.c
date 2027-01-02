/* MusicXML from a file's bytes to a score, and to what is played of it: a lead
 * sheet of eight notes and a chord symbol a measure, as notation programs write it. Operations are
 * measures, and the target is 10 microseconds for each (decision 0067), in a short
 * piece and in one of ten thousand measures alike. */
#include "tb_bench.h"

#include "badger/arena.h"
#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/musicxml.h"

#include <stddef.h>

#define MUSICXML_BENCH_NOTES ((size_t)8)
#define MUSICXML_BENCH_MEASURE_BYTES ((size_t)4096)

typedef struct musicxml_state
{
    char *text;
    size_t length;
    tb_arena *arena;
    const tb_xml_document *document;
    const tb_musicxml_score *score; /* Read once, to play. */
} musicxml_state;

static void run_parse(void *context)
{
    musicxml_state *const state = (musicxml_state *)context;
    tb_arena_reset(state->arena);
    (void)tb_xml_parse(state->text, state->length, NULL, state->arena, &state->document, NULL);
    tb_bench_keep(state->document == NULL ? 0 : tb_xml_node_count(state->document));
}

static void run_validate(void *context)
{
    musicxml_state *const state = (musicxml_state *)context;
    run_parse(context);
    tb_bench_keep(
        state->document == NULL ? 0 : (uint64_t)tb_musicxml_validate(state->document, NULL, NULL));
}

static void run_read(void *context)
{
    musicxml_state *const state = (musicxml_state *)context;
    const tb_musicxml_score *score = NULL;
    tb_arena_reset(state->arena);
    (void)tb_musicxml_read(state->text, state->length, NULL, state->arena, &score, NULL);
    tb_bench_keep(score == NULL ? 0 : tb_musicxml_measure_count(score));
}

/* With memory the system has just given, as a program that opens one file has it. */
static void run_read_new(void *context)
{
    musicxml_state *const state = (musicxml_state *)context;
    const tb_musicxml_score *score = NULL;
    tb_arena *const arena = tb_arena_create(0);
    (void)tb_musicxml_read(state->text, state->length, NULL, arena, &score, NULL);
    tb_bench_keep(score == NULL ? 0 : tb_musicxml_measure_count(score));
    tb_arena_destroy(arena);
}

static void run_play(void *context)
{
    musicxml_state *const state = (musicxml_state *)context;
    const tb_arena_mark mark = tb_arena_get_mark(state->arena);
    tb_musicxml_playback playback = TB_ZERO;
    (void)tb_musicxml_play(state->score, NULL, NULL, state->arena, &playback, NULL);
    tb_bench_keep(playback.event_count);
    tb_arena_rewind(state->arena, mark);
}

static size_t write_measure(char *output, size_t capacity, size_t number)
{
    size_t length = tb_fmt_buffer(output, capacity,
                                  "    <measure number=\"%zu\" width=\"210.5\">\n"
                                  "      <harmony default-y=\"40\">\n        <root>\n"
                                  "          <root-step>%c</root-step>\n        </root>\n"
                                  "        <kind text=\"7\">dominant</kind>\n      </harmony>\n",
                                  number + 1, (char)('A' + number % 7));
    for (size_t note = 0; note < MUSICXML_BENCH_NOTES; note++)
    {
        length += tb_fmt_buffer(
            output + length, capacity - length,
            "      <note default-x=\"%zu.5\">\n        <pitch>\n          <step>%c</step>\n"
            "          <octave>%zu</octave>\n        </pitch>\n        <duration>1</duration>\n"
            "        <voice>1</voice>\n        <type>eighth</type>\n        <stem>up</stem>\n"
            "        <beam number=\"1\">%s</beam>\n      </note>\n",
            20 * note, (char)('A' + (number + note) % 7), 3 + note % 3,
            note % 4 == 0 ? "begin" : (note % 4 == 3 ? "end" : "continue"));
    }
    return length + tb_fmt_buffer(output + length, capacity - length, "    </measure>\n");
}

static void bench_score(tb_bench *bench, size_t size, const char *read_name, const char *play_name)
{
    musicxml_state state = {0};
    const size_t measures = tb_bench_size(bench, size);
    const size_t capacity = (measures + 1) * MUSICXML_BENCH_MEASURE_BYTES;
    tb_bench_case cases[4] = {
        {.name = read_name, .variant = "tb_xml_parse alone", .run = run_parse},
        {.name = read_name, .variant = "tb_musicxml_validate too", .run = run_validate},
        {.name = read_name, .variant = "tb_musicxml_read", .run = run_read},
        {.name = read_name, .variant = "tb_musicxml_read, new memory", .run = run_read_new},
    };
    tb_bench_case play = {
        .name = play_name, .variant = "tb_musicxml_play", .run = run_play, .context = &state};
    state.text = (char *)tb_malloc(capacity);
    state.length = tb_fmt_buffer(
        state.text, capacity,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<score-partwise version=\"4.0\">\n"
        "  <part-list>\n    <score-part id=\"P1\">\n      <part-name>Lead</part-name>\n"
        "    </score-part>\n  </part-list>\n  <part id=\"P1\">\n");
    for (size_t measure = 0; measure < measures; measure++)
    {
        state.length += write_measure(state.text + state.length, capacity - state.length, measure);
    }
    state.length += tb_fmt_buffer(state.text + state.length, capacity - state.length,
                                  "  </part>\n</score-partwise>\n");
    state.arena = tb_arena_create(0);
    run_parse(&state);
    /* A score that is refused would be measured only as far as its first fault. */
    if (state.document == NULL ||
        tb_musicxml_validate(state.document, NULL, NULL) != TB_MUSICXML_OK)
    {
        tb_fatal("the benchmark's score is not valid");
    }
    play.operations = (double)measures;
    for (size_t index = 0; index < 4; index++)
    {
        cases[index].context = &state;
        cases[index].operations = (double)measures;
    }
    tb_bench_measure(bench, "musicxml", cases, 4);
    tb_arena_reset(state.arena);
    (void)tb_musicxml_read(state.text, state.length, NULL, state.arena, &state.score, NULL);
    tb_bench_measure(bench, "musicxml", &play, 1);
    tb_arena_destroy(state.arena);
    tb_free(state.text);
}

void tb_bench_musicxml(tb_bench *bench)
{
    if (!tb_bench_wants(bench, "musicxml"))
    {
        return;
    }
    bench_score(bench, 32, "read 32 measures", "play 32 measures");
    bench_score(bench, 1000, "read 1000 measures", "play 1000 measures");
    bench_score(bench, 10000, "read 10000 measures", "play 10000 measures");
}
