/* badger/sound_graph.h: routing as data, and a graph at work. */
#include "badger/sound_graph.h"

#include "../support/counting_allocator.h"
#include "badger/dsp.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/thread.h"

#include <math.h>
#include <string.h>

#define RATE 48000
#define SECOND ((size_t)RATE)
#define MOST_PORTS 4

static float in[MOST_PORTS][2][RATE];
static float out[MOST_PORTS][2][RATE];
static float again[MOST_PORTS][2][RATE];

static tb_effect_types *types;

static tb_sound_graph *begin(void)
{
    types = tb_effect_types_create(NULL);
    memset(in, 0, sizeof(in));
    memset(out, 0, sizeof(out));
    return tb_sound_graph_create(NULL);
}

static void end(tb_sound_graph *graph, tb_sound_rack *rack)
{
    tb_sound_rack_destroy(rack);
    tb_sound_graph_destroy(graph);
    tb_effect_types_destroy(types);
}

static void add(tb_sound_graph *graph, tb_sound_node_kind kind, const char *name)
{
    TB_TEST_REQUIRE(tb_sound_graph_add(graph, kind, name) == TB_SOUND_GRAPH_OK);
}

static void add_effect(tb_sound_graph *graph, const char *type, const char *name)
{
    TB_TEST_REQUIRE(tb_sound_graph_add_effect(graph, types, type, name) == TB_SOUND_GRAPH_OK);
}

static void send(tb_sound_graph *graph, const char *from, const char *to, float level)
{
    TB_TEST_REQUIRE(tb_sound_graph_send(graph, from, to, level) == TB_SOUND_GRAPH_OK);
}

static size_t number_of(const tb_sound_graph *graph, const char *name)
{
    const size_t index = tb_sound_graph_find(graph, name);
    TB_TEST_REQUIRE(index < tb_sound_graph_parameter_count(graph));
    return index;
}

static void set_value(tb_sound_graph *graph, const char *name, float value)
{
    tb_sound_graph_set(graph, number_of(graph, name), value);
}

static tb_sound_rack *rack_of(const tb_sound_graph *graph)
{
    tb_sound_rack *rack = NULL;
    TB_TEST_REQUIRE(tb_sound_rack_create(graph, (float)RATE, NULL, &rack) == TB_SOUND_GRAPH_OK);
    return rack;
}

static tb_sound_rack_status status_of(const tb_sound_rack *rack)
{
    tb_sound_rack_status status = TB_ZERO;
    tb_sound_rack_get_status(rack, &status);
    return status;
}

/* Process from a frame of `in` into the same of `to`, in blocks of a size. */
static void process(tb_sound_rack *rack, float (*to)[2][RATE], size_t from, size_t frames,
                    size_t block)
{
    for (size_t at = from; at < from + frames; at += block)
    {
        tb_sound_in inputs[MOST_PORTS] = {TB_ZERO};
        tb_sound_out outputs[MOST_PORTS] = {TB_ZERO};
        for (size_t port = 0; port < MOST_PORTS; port++)
        {
            inputs[port] =
                TB_LITERAL(tb_sound_in){.left = in[port][0] + at, .right = in[port][1] + at};
            outputs[port] =
                TB_LITERAL(tb_sound_out){.left = to[port][0] + at, .right = to[port][1] + at};
        }
        tb_sound_rack_process(rack, NULL, 0, inputs, MOST_PORTS, outputs, MOST_PORTS,
                              block < from + frames - at ? block : from + frames - at);
    }
}

static void fill(size_t port, float value)
{
    for (size_t frame = 0; frame < SECOND; frame++)
    {
        in[port][0][frame] = value;
        in[port][1][frame] = value;
    }
}

static void noise(size_t port, uint32_t seed, size_t frames)
{
    tb_noise source = TB_ZERO;
    tb_noise_start(&source, seed);
    tb_noise_render(&source, TB_NOISE_PINK, in[port][0], frames);
    tb_noise_render(&source, TB_NOISE_PINK, in[port][1], frames);
}

/* ---------------------------------------------------------------------------
 * Graphs.
 * ------------------------------------------------------------------------- */

TB_TEST(sound_graph, what_cannot_be_is_refused)
{
    tb_sound_graph *const graph = begin();
    const tb_sound_connection keyed = {.from = "lead", .to = "echo", .key = true};
    const tb_sound_connection loud = {.from = "lead", .to = "master", .level = 13.0f};
    const tb_sound_connection late = {.from = "lead", .to = "master", .delay = 3.0f};
    add(graph, TB_SOUND_NODE_INPUT, "lead");
    add_effect(graph, "delay", "echo");
    TB_TEST_EXPECT(tb_sound_graph_add(graph, TB_SOUND_NODE_BUS, "master") ==
                   TB_SOUND_GRAPH_DUPLICATE);
    TB_TEST_EXPECT(tb_sound_graph_add(graph, TB_SOUND_NODE_BUS, "A b") == TB_SOUND_GRAPH_INVALID);
    TB_TEST_EXPECT(tb_sound_graph_add(graph, TB_SOUND_NODE_EFFECT, "x") == TB_SOUND_GRAPH_INVALID);
    TB_TEST_EXPECT(tb_sound_graph_add_effect(graph, types, "none", "x") ==
                   TB_SOUND_GRAPH_NOT_FOUND);
    TB_TEST_EXPECT(tb_sound_graph_send(graph, "lead", "x", 0.0f) == TB_SOUND_GRAPH_NOT_FOUND);
    TB_TEST_EXPECT(tb_sound_graph_send(graph, NULL, "master", 0.0f) == TB_SOUND_GRAPH_NOT_FOUND);
    TB_TEST_EXPECT(tb_sound_graph_send(graph, "echo", "lead", 0.0f) == TB_SOUND_GRAPH_INVALID);
    TB_TEST_EXPECT(tb_sound_graph_connect(graph, &keyed) == TB_SOUND_GRAPH_INVALID);
    TB_TEST_EXPECT(tb_sound_graph_connect(graph, &loud) == TB_SOUND_GRAPH_INVALID);
    TB_TEST_EXPECT(tb_sound_graph_connect(graph, &late) == TB_SOUND_GRAPH_INVALID);
    send(graph, "lead", "master", 0.0f);
    TB_TEST_EXPECT(tb_sound_graph_send(graph, "lead", "master", 0.0f) == TB_SOUND_GRAPH_DUPLICATE);
    TB_TEST_EXPECT(tb_sound_graph_remove(graph, "master") == TB_SOUND_GRAPH_INVALID);
    TB_TEST_EXPECT(tb_sound_graph_remove(graph, "x") == TB_SOUND_GRAPH_NOT_FOUND);
    TB_TEST_EXPECT(tb_sound_graph_disconnect(graph, "lead", "echo", false) ==
                   TB_SOUND_GRAPH_NOT_FOUND);
    for (size_t index = tb_sound_graph_nodes(graph); index < TB_SOUND_GRAPH_MOST_NODES; index++)
    {
        char name[8] = {0};
        for (size_t digit = 0, rest = index; digit < 4; digit++, rest /= 10)
        {
            name[digit] = (char)('0' + (char)(rest % 10));
        }
        add(graph, TB_SOUND_NODE_BUS, name);
    }
    TB_TEST_EXPECT(tb_sound_graph_add(graph, TB_SOUND_NODE_BUS, "more") ==
                   TB_SOUND_GRAPH_TOO_LARGE);
    end(graph, NULL);
}

TB_TEST(sound_graph, a_loop_needs_a_delay)
{
    tb_sound_graph *const graph = begin();
    const tb_sound_connection back = {.from = "c", .to = "a", .level = -6.0f, .delay = 0.1f};
    add(graph, TB_SOUND_NODE_BUS, "a");
    add(graph, TB_SOUND_NODE_BUS, "b");
    add(graph, TB_SOUND_NODE_BUS, "c");
    send(graph, "a", "b", 0.0f);
    send(graph, "b", "c", 0.0f);
    TB_TEST_EXPECT(tb_sound_graph_send(graph, "c", "a", 0.0f) == TB_SOUND_GRAPH_CYCLE);
    TB_TEST_EXPECT(tb_sound_graph_send(graph, "a", "a", 0.0f) == TB_SOUND_GRAPH_CYCLE);
    TB_TEST_EXPECT(tb_sound_graph_connect(graph, &back) == TB_SOUND_GRAPH_OK);
    end(graph, NULL);
}

TB_TEST(sound_graph, parts_keep_their_values_when_others_go)
{
    tb_sound_graph *const graph = begin();
    const char *part = NULL;
    const char *name = NULL;
    const tb_effect_type *type = NULL;
    add(graph, TB_SOUND_NODE_INPUT, "lead");
    add_effect(graph, "delay", "echo");
    send(graph, "lead", "echo", -3.0f);
    add_effect(graph, "compressor", "squeeze");
    const tb_sound_connection key = {.from = "lead", .to = "squeeze", .level = 1.0f, .key = true};
    TB_TEST_REQUIRE(tb_sound_graph_connect(graph, &key) == TB_SOUND_GRAPH_OK);
    send(graph, "squeeze", "master", -9.0f);
    set_value(graph, "squeeze.ratio", 7.0f);
    set_value(graph, "lead.pan", 0.5f);
    set_value(graph, "lead>>squeeze.level", 2.0f);
    TB_TEST_EXPECT(tb_sound_graph_node(graph, 3, &name, &type) == TB_SOUND_NODE_EFFECT);
    TB_TEST_EXPECT_STRING(name, ==, "squeeze");
    TB_TEST_EXPECT(type == tb_effect_type_compressor());
    TB_TEST_REQUIRE(tb_sound_graph_remove(graph, "echo") == TB_SOUND_GRAPH_OK);
    TB_TEST_EXPECT_UINT(tb_sound_graph_nodes(graph), ==, 3);
    TB_TEST_EXPECT_UINT(tb_sound_graph_connections(graph), ==, 2);
    TB_TEST_EXPECT(tb_sound_graph_get(graph, number_of(graph, "squeeze.ratio")) == 7.0f);
    TB_TEST_EXPECT(tb_sound_graph_get(graph, number_of(graph, "lead.pan")) == 0.5f);
    const tb_sound_connection kept = tb_sound_graph_connection(graph, 0);
    TB_TEST_EXPECT(kept.key && kept.level == 2.0f);
    TB_TEST_EXPECT_STRING(kept.to, ==, "squeeze");
    TB_TEST_EXPECT_STRING(
        tb_sound_graph_parameter(graph, number_of(graph, "squeeze>master.level"), &part)->name, ==,
        "level");
    TB_TEST_EXPECT_STRING(part, ==, "squeeze>master");
    (void)tb_sound_graph_parameter(graph, number_of(graph, "squeeze.attack"), &part);
    TB_TEST_EXPECT_STRING(part, ==, "squeeze");
    static const char *const nowhere[] = {"level", "echo.time", "lead.none", "lead>master.level",
                                          "squeeze>master.pan"};
    for (size_t index = 0; index < 5; index++)
    {
        TB_TEST_EXPECT_UINT(tb_sound_graph_find(graph, nowhere[index]), ==,
                            tb_sound_graph_parameter_count(graph));
    }
    TB_TEST_EXPECT(tb_sound_graph_disconnect(graph, "lead", "squeeze", true) == TB_SOUND_GRAPH_OK);
    TB_TEST_EXPECT(tb_sound_graph_get(graph, number_of(graph, "squeeze>master.level")) == -9.0f);
    end(graph, NULL);
}

TB_TEST(sound_graph, a_channel_is_all_there_or_not_at_all)
{
    static const char *const strip[] = {"equalizer", "compressor"};
    static const char *const wrong[] = {"equalizer", "none"};
    tb_sound_graph *const graph = begin();
    TB_TEST_EXPECT(tb_sound_graph_add_channel(graph, types, "lead", wrong, 2, "master") ==
                   TB_SOUND_GRAPH_NOT_FOUND);
    TB_TEST_EXPECT(tb_sound_graph_add_channel(graph, types, "lead", strip, 2, "nowhere") ==
                   TB_SOUND_GRAPH_NOT_FOUND);
    TB_TEST_EXPECT(tb_sound_graph_add_channel(graph, types, "a_name_too_long_for_its_parts", strip,
                                              2, "master") == TB_SOUND_GRAPH_INVALID);
    TB_TEST_EXPECT_UINT(tb_sound_graph_nodes(graph), ==, 1);
    TB_TEST_EXPECT_UINT(tb_sound_graph_connections(graph), ==, 0);
    TB_TEST_EXPECT(tb_sound_graph_add_channel(graph, types, "lead", strip, 2, "master") ==
                   TB_SOUND_GRAPH_OK);
    TB_TEST_EXPECT_UINT(tb_sound_graph_nodes(graph), ==, 5);
    TB_TEST_EXPECT_UINT(tb_sound_graph_connections(graph), ==, 4);
    (void)number_of(graph, "lead_compressor.ratio");
    (void)number_of(graph, "lead.mute");
    end(graph, NULL);
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

static tb_sound_graph *band(void)
{
    static const char *const strip[] = {"compressor"};
    tb_sound_graph *const graph = begin();
    const tb_sound_connection duck = {
        .from = "drums", .to = "lead_compressor", .level = 3.0f, .key = true};
    const tb_sound_connection round = {.from = "echo", .to = "echo", .level = -6.0f, .delay = 0.1f};
    TB_TEST_REQUIRE(tb_sound_graph_add_channel(graph, types, "drums", NULL, 0, "master") ==
                    TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE(tb_sound_graph_add_channel(graph, types, "lead", strip, 1, "master") ==
                    TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE(tb_sound_graph_connect(graph, &duck) == TB_SOUND_GRAPH_OK);
    add(graph, TB_SOUND_NODE_BUS, "echo");
    add_effect(graph, "reverb", "room");
    add(graph, TB_SOUND_NODE_OUTPUT, "lead_stem");
    send(graph, "lead", "echo", -12.0f);
    send(graph, "lead", "room", -9.0f);
    send(graph, "drums", "room", -18.0f);
    send(graph, "echo", "master", 0.0f);
    send(graph, "room", "master", 0.0f);
    send(graph, "lead", "lead_stem", 0.0f);
    TB_TEST_REQUIRE(tb_sound_graph_connect(graph, &round) == TB_SOUND_GRAPH_OK);
    set_value(graph, "room.mix", 1.0f);
    set_value(graph, "lead.pan", -0.25f);
    set_value(graph, "master.level", -3.0f);
    return graph;
}

TB_TEST(sound_graph, what_is_written_reads_back_the_same)
{
    tb_sound_graph *const graph = band();
    tb_sound_graph *read = NULL;
    tb_stream first = TB_ZERO;
    tb_stream second = TB_ZERO;
    size_t length = 0;
    size_t second_length = 0;
    tb_stream_open_buffer(NULL, &first);
    tb_stream_open_buffer(NULL, &second);
    TB_TEST_REQUIRE(tb_sound_graph_save(graph, &first) == TB_SOUND_GRAPH_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&first, &length);
    TB_TEST_REQUIRE(tb_sound_graph_load(types, (const char *)bytes, length, NULL, &read, NULL) ==
                    TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE(tb_sound_graph_save(read, &second) == TB_SOUND_GRAPH_OK);
    const unsigned char *const second_bytes = tb_stream_buffer_bytes(&second, &second_length);
    TB_TEST_REQUIRE(second_length == length);
    TB_TEST_EXPECT_BYTES(second_bytes, bytes, length);
    /* And both sound the same. */
    noise(0, 1, SECOND);
    noise(1, 2, SECOND);
    tb_sound_rack *const one = rack_of(graph);
    tb_sound_rack *const other = rack_of(read);
    process(one, out, 0, SECOND, 512);
    process(other, again, 0, SECOND, 512);
    TB_TEST_EXPECT_BYTES(out, again, sizeof(out));
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(out[1][0], SECOND), >, 0.01f);
    tb_sound_rack_destroy(other);
    tb_sound_graph_destroy(read);
    tb_stream_close(&first);
    tb_stream_close(&second);
    end(graph, one);
}

#define HEAD "{\"format\":\"badger-sound-graph\",\"version\":1,"
#define NODES                                                                                      \
    HEAD "\"nodes\":[{\"name\":\"a\",\"kind\":\"input\"},{\"name\":\"b\",\"kind\":\"bus\"}],"

TB_TEST(sound_graph, what_is_wrong_is_told_with_its_place)
{
    static const struct
    {
        const char *text;
        tb_sound_graph_result result;
        const char *where;
        const char *says;
    } wrongs[] = {
        {"[]", TB_SOUND_GRAPH_MALFORMED, "", "an object"},
        {HEAD "\"extra\":1}", TB_SOUND_GRAPH_MALFORMED, "", "nodes"},
        {"{\"format\":\"badger-sound-graph\",\"version\":2}", TB_SOUND_GRAPH_UNSUPPORTED, "version",
         "newer"},
        {HEAD "\"nodes\":1}", TB_SOUND_GRAPH_MALFORMED, "nodes", "an array"},
        {HEAD "\"nodes\":[1]}", TB_SOUND_GRAPH_MALFORMED, "nodes[0]", "an object"},
        {HEAD "\"nodes\":[{\"name\":\"a\"}]}", TB_SOUND_GRAPH_MALFORMED, "nodes[0]", "a kind"},
        {HEAD "\"nodes\":[{\"name\":\"a\",\"kind\":\"x\"}]}", TB_SOUND_GRAPH_MALFORMED, "nodes[0]",
         "a kind"},
        {HEAD "\"nodes\":[{\"name\":\"a\",\"kind\":\"bus\",\"x\":1}]}", TB_SOUND_GRAPH_MALFORMED,
         "nodes[0]", "\"x\""},
        {HEAD "\"nodes\":[{\"name\":\"master\",\"kind\":\"bus\"}]}", TB_SOUND_GRAPH_MALFORMED,
         "nodes[0]", "no other"},
        {HEAD "\"nodes\":[{\"name\":\"a\",\"kind\":\"effect\"}]}", TB_SOUND_GRAPH_MALFORMED,
         "nodes[0]", "type"},
        {HEAD "\"nodes\":[{\"name\":\"a\",\"kind\":\"effect\",\"type\":\"x\"}]}",
         TB_SOUND_GRAPH_NOT_FOUND, "nodes[0]", "\"x\""},
        {HEAD "\"nodes\":[{\"name\":\"a\",\"kind\":\"effect\",\"type\":\"delay\","
              "\"type_version\":9}]}",
         TB_SOUND_GRAPH_UNSUPPORTED, "nodes[0]", "version 9"},
        {HEAD "\"nodes\":[{\"name\":\"a\",\"kind\":\"effect\",\"type\":\"delay\","
              "\"type_version\":0}]}",
         TB_SOUND_GRAPH_MALFORMED, "nodes[0]", "1 to"},
        {HEAD "\"nodes\":[{\"name\":\"a\",\"kind\":\"bus\",\"parameters\":{\"pan\":2}}]}",
         TB_SOUND_GRAPH_MALFORMED, "nodes[0].parameters.pan", "-1 to 1"},
        {NODES "\"connections\":[1]}", TB_SOUND_GRAPH_MALFORMED, "connections[0]", "an object"},
        {NODES "\"connections\":[{\"from\":\"a\"}]}", TB_SOUND_GRAPH_MALFORMED, "connections[0]",
         "names of nodes"},
        {NODES "\"connections\":[{\"from\":\"a\",\"to\":\"b\",\"x\":1}]}", TB_SOUND_GRAPH_MALFORMED,
         "connections[0]", "expected"},
        {NODES "\"connections\":[{\"from\":\"a\",\"to\":\"b\",\"level\":99}]}",
         TB_SOUND_GRAPH_MALFORMED, "connections[0]", "-60 to 12"},
        {NODES "\"connections\":[{\"from\":\"a\",\"to\":\"b\",\"delay\":99}]}",
         TB_SOUND_GRAPH_MALFORMED, "connections[0]", "0 to 2"},
        {NODES "\"connections\":[{\"from\":\"a\",\"to\":\"b\",\"key\":true}]}",
         TB_SOUND_GRAPH_MALFORMED, "connections[0]", "a key only"},
        {NODES "\"connections\":[{\"from\":\"b\",\"to\":\"b\"}]}", TB_SOUND_GRAPH_MALFORMED,
         "connections[0]", "a loop"},
        {NODES "\"connections\":[{\"from\":\"a\",\"to\":\"b\"},{\"from\":\"a\",\"to\":\"b\"}]}",
         TB_SOUND_GRAPH_MALFORMED, "connections[1]", "already"},
    };
    tb_sound_graph *const unused = begin();
    for (size_t index = 0; index < sizeof(wrongs) / sizeof(wrongs[0]); index++)
    {
        tb_sound_file_error error = TB_ZERO;
        tb_sound_graph *graph = NULL;
        const char *const text = wrongs[index].text;
        TB_TEST_CONTEXT("%s", text);
        TB_TEST_EXPECT(tb_sound_graph_load(types, text, tb_str_length(text), NULL, &graph,
                                           &error) == wrongs[index].result);
        TB_TEST_EXPECT(graph == NULL);
        TB_TEST_EXPECT_STRING(error.where, ==, wrongs[index].where);
        const size_t length = tb_str_length(error.message);
        TB_TEST_EXPECT_UINT(tb_str_find(error.message, 0, length, wrongs[index].says), <, length);
    }
    end(unused, NULL);
}

/* ---------------------------------------------------------------------------
 * Racks.
 * ------------------------------------------------------------------------- */

TB_TEST(sound_graph, sounds_part_and_meet_again)
{
    tb_sound_graph *const graph = begin();
    add(graph, TB_SOUND_NODE_INPUT, "one");
    add(graph, TB_SOUND_NODE_INPUT, "two");
    add(graph, TB_SOUND_NODE_BUS, "soft");
    add(graph, TB_SOUND_NODE_OUTPUT, "stem");
    send(graph, "one", "master", 0.0f);
    send(graph, "one", "soft", tb_dsp_decibels(0.5f));
    send(graph, "two", "soft", 0.0f);
    send(graph, "soft", "master", 0.0f);
    send(graph, "two", "stem", 0.0f);
    set_value(graph, "soft.pan", 1.0f);
    fill(0, 0.5f);
    fill(1, 0.125f);
    tb_sound_rack *const rack = rack_of(graph);
    process(rack, out, 0, 4096, 256);
    TB_TEST_EXPECT_FLOAT_NEAR(out[0][0][4000], 0.5f, 1e-6f);
    TB_TEST_EXPECT_FLOAT_NEAR(out[0][1][4000], 0.5f + 0.25f + 0.125f, 1e-6f);
    TB_TEST_EXPECT_FLOAT_NEAR(out[1][0][4000], 0.125f, 1e-6f);
    /* A gain is there from the first frame, and not on its way. */
    TB_TEST_EXPECT_FLOAT_NEAR(out[0][1][0], 0.875f, 1e-6f);
    /* A fader moves, and at its lowest there is nothing. */
    TB_TEST_EXPECT(tb_sound_rack_set(rack, number_of(graph, "one>master.level"), -60.0f));
    TB_TEST_EXPECT(tb_sound_rack_set(rack, number_of(graph, "soft.mute"), 1.0f));
    TB_TEST_EXPECT(
        tb_sound_graph_get(tb_sound_rack_get_graph(rack), number_of(graph, "soft.mute")) == 1.0f);
    process(rack, out, 4096, 16384, 256);
    TB_TEST_EXPECT(out[0][0][20000] == 0.0f && out[0][1][20000] == 0.0f);
    for (size_t frame = 4097; frame < 20000; frame++)
    {
        TB_TEST_REQUIRE(fabsf(out[0][1][frame] - out[0][1][frame - 1]) < 0.03f);
    }
    end(graph, rack);
}

TB_TEST(sound_graph, what_is_early_waits_for_what_is_late)
{
    tb_sound_graph *const graph = begin();
    add(graph, TB_SOUND_NODE_INPUT, "one");
    add_effect(graph, "limiter", "late");
    add(graph, TB_SOUND_NODE_OUTPUT, "stem");
    send(graph, "one", "late", 0.0f);
    send(graph, "late", "master", 0.0f);
    send(graph, "one", "master", 0.0f);
    send(graph, "one", "stem", 0.0f);
    in[0][0][100] = 0.25f;
    in[0][1][100] = 0.25f;
    tb_sound_rack *const rack = rack_of(graph);
    const size_t late = tb_sound_rack_latency(rack);
    TB_TEST_EXPECT_UINT(late, ==, 72);
    process(rack, out, 0, 1000, 64);
    /* Both ways to the master come together, and the stem with them. */
    for (size_t frame = 0; frame < 1000; frame++)
    {
        const bool there = frame == 100 + late;
        TB_TEST_REQUIRE(fabsf(out[0][0][frame] - (there ? 0.5f : 0.0f)) < 1e-6f);
        TB_TEST_REQUIRE(fabsf(out[1][0][frame] - (there ? 0.25f : 0.0f)) < 1e-6f);
    }
    end(graph, rack);
}

TB_TEST(sound_graph, a_loop_comes_round_and_dies_away)
{
    tb_sound_graph *const graph = begin();
    tb_sound_connection round = {.from = "echo", .to = "echo", .level = -6.0206f, .delay = 0.01f};
    add(graph, TB_SOUND_NODE_INPUT, "one");
    add(graph, TB_SOUND_NODE_BUS, "echo");
    send(graph, "one", "echo", 0.0f);
    send(graph, "echo", "master", 0.0f);
    TB_TEST_REQUIRE(tb_sound_graph_connect(graph, &round) == TB_SOUND_GRAPH_OK);
    in[0][0][10] = 0.5f;
    tb_sound_rack *rack = rack_of(graph);
    process(rack, out, 0, SECOND, 100);
    TB_TEST_EXPECT_FLOAT_NEAR(out[0][0][10], 0.5f, 1e-6f);
    TB_TEST_EXPECT_FLOAT_NEAR(out[0][0][490], 0.25f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(out[0][0][970], 0.125f, 1e-5f);
    TB_TEST_EXPECT(out[0][0][489] == 0.0f && out[0][0][491] == 0.0f);
    TB_TEST_EXPECT(status_of(rack).silent);
    tb_sound_rack_destroy(rack);
    /* One that grows is held. */
    TB_TEST_REQUIRE(tb_sound_graph_disconnect(graph, "echo", "echo", false) == TB_SOUND_GRAPH_OK);
    round.level = 12.0f;
    TB_TEST_REQUIRE(tb_sound_graph_connect(graph, &round) == TB_SOUND_GRAPH_OK);
    rack = rack_of(graph);
    process(rack, out, 0, SECOND, 100);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(out[0][0], SECOND), <, 17.0f);
    TB_TEST_EXPECT(!status_of(rack).silent);
    /* And cut short, some time after it is replaced. */
    TB_TEST_REQUIRE(tb_sound_graph_disconnect(graph, "echo", "echo", false) == TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE(tb_sound_rack_replace(rack, graph) == TB_SOUND_GRAPH_OK);
    for (size_t second = 0; second < 29; second++)
    {
        process(rack, out, 0, SECOND, SECOND);
    }
    TB_TEST_EXPECT(!status_of(rack).settled);
    process(rack, out, 0, SECOND, SECOND);
    process(rack, out, 0, SECOND, SECOND);
    TB_TEST_EXPECT(status_of(rack).settled);
    end(graph, rack);
}

TB_TEST(sound_graph, one_sound_ducks_another)
{
    tb_sound_graph *const graph = begin();
    const tb_sound_connection key = {.from = "voice", .to = "duck", .key = true};
    add(graph, TB_SOUND_NODE_INPUT, "music");
    add(graph, TB_SOUND_NODE_INPUT, "voice");
    add_effect(graph, "compressor", "duck");
    send(graph, "music", "duck", 0.0f);
    send(graph, "duck", "master", 0.0f);
    TB_TEST_REQUIRE(tb_sound_graph_connect(graph, &key) == TB_SOUND_GRAPH_OK);
    fill(0, 0.1f);
    for (size_t frame = SECOND / 2; frame < SECOND; frame++)
    {
        in[1][0][frame] = 1.0f;
        in[1][1][frame] = 1.0f;
    }
    tb_sound_rack *const rack = rack_of(graph);
    process(rack, out, 0, SECOND, 256);
    TB_TEST_EXPECT_FLOAT_NEAR(out[0][0][SECOND / 2 - 1], 0.1f, 1e-4f);
    /* Eighteen decibels over, at 3 to 1. */
    TB_TEST_EXPECT_FLOAT_NEAR(tb_dsp_decibels(out[0][0][SECOND - 1]), -32.0f, 0.1f);
    end(graph, rack);
}

TB_TEST(sound_graph, the_size_of_blocks_changes_no_sample)
{
    static const size_t blocks[] = {1, 33, 480, 20000};
    tb_sound_graph *const graph = band();
    tb_sound_rack *const rack = rack_of(graph);
    noise(0, 1, 9000);
    noise(1, 2, 7000);
    for (size_t index = 0; index < 4; index++)
    {
        tb_sound_rack_reset(rack);
        memset(again, 0, sizeof(again));
        for (size_t at = 0; at < 20000;)
        {
            const size_t ends = at < 5000 ? 5000 : 20000;
            const size_t count = blocks[index] < ends - at ? blocks[index] : ends - at;
            if (at == 5000)
            {
                (void)tb_sound_rack_set(rack, number_of(graph, "lead>room.level"), 0.0f);
            }
            process(rack, again, at, count, count);
            at += count;
        }
        if (index == 0)
        {
            memcpy(out, again, sizeof(out));
        }
        TB_TEST_EXPECT_BYTES(again, out, sizeof(out));
        (void)tb_sound_rack_set(rack, number_of(graph, "lead>room.level"), -9.0f);
        process(rack, again, 20000, 32, 32);
    }
    end(graph, rack);
}

TB_TEST(sound_graph, a_parameter_moves_at_its_frame)
{
    tb_sound_graph *const graph = begin();
    add(graph, TB_SOUND_NODE_INPUT, "one");
    send(graph, "one", "master", 0.0f);
    fill(0, 0.5f);
    tb_sound_rack *const rack = rack_of(graph);
    const uint32_t index = (uint32_t)number_of(graph, "one.level");
    const tb_music_event events[] = {
        tb_music_control(0, TB_MUSIC_SUSTAIN, 1.0f), tb_music_parameter(1000, index, -60.0f),
        tb_music_parameter(1000, 9999, 1.0f), tb_music_parameter(90000, index, 0.0f)};
    const tb_sound_in input = {.left = in[0][0], .right = NULL};
    const tb_sound_out output = {.left = out[0][0], .right = NULL};
    tb_sound_rack_process(rack, events, 4, &input, 1, &output, 1, 20000);
    TB_TEST_EXPECT(out[0][0][999] == 0.5f);
    TB_TEST_EXPECT(out[0][0][1100] < 0.5f);
    TB_TEST_EXPECT(out[0][0][19000] == 0.0f);
    /* What is past the end happens at the end. */
    tb_sound_rack_process(rack, NULL, 0, &input, 1, &output, 1, 20000);
    TB_TEST_EXPECT_FLOAT_NEAR(out[0][0][19000], 0.5f, 1e-4f);
    end(graph, rack);
}

TB_TEST(sound_graph, a_graph_is_replaced_while_it_sounds)
{
    tb_sound_graph *const graph = begin();
    add(graph, TB_SOUND_NODE_INPUT, "one");
    add_effect(graph, "delay", "echo");
    send(graph, "one", "echo", 0.0f);
    send(graph, "echo", "master", 0.0f);
    fill(0, 0.5f);
    tb_sound_rack *const rack = rack_of(graph);
    process(rack, out, 0, 9600, 480);
    /* An input before the first, which then has another number, and no echo. */
    tb_sound_graph *const plain = tb_sound_graph_create(NULL);
    add(plain, TB_SOUND_NODE_INPUT, "zero");
    add(plain, TB_SOUND_NODE_INPUT, "one");
    send(plain, "one", "master", 0.0f);
    TB_TEST_REQUIRE(tb_sound_rack_replace(rack, plain) == TB_SOUND_GRAPH_OK);
    TB_TEST_EXPECT(tb_sound_rack_replace(rack, plain) == TB_SOUND_GRAPH_BUSY);
    TB_TEST_EXPECT(tb_sound_rack_set(rack, number_of(plain, "one.pan"), -1.0f));
    memcpy(in[1], in[0], sizeof(in[0]));
    memset(in[0], 0, sizeof(in[0]));
    const size_t before = tb_memory_allocations_made();
    process(rack, out, 9600, 9600, 480);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, before);
    /* Before the echo comes, seven tenths of the sound; the whole of it once it is replaced, with
     * no step on the way; and then the echoes of what was before. */
    for (size_t frame = 9500; frame < 17000; frame++)
    {
        TB_TEST_REQUIRE(fabsf(out[0][0][frame] - out[0][0][frame - 1]) < 0.01f);
        TB_TEST_REQUIRE(out[0][0][frame] > 0.34f && out[0][0][frame] < 0.51f);
    }
    TB_TEST_EXPECT_FLOAT_NEAR(out[0][0][11000], 0.5f, 1e-4f);
    TB_TEST_EXPECT_FLOAT(out[0][0][19000], >, 0.55f);
    TB_TEST_EXPECT(!status_of(rack).settled);
    /* What was there before rings beside a graph that differs in values, and not beside another. */
    set_value(plain, "one.pan", -1.0f);
    TB_TEST_REQUIRE(tb_sound_rack_replace(rack, plain) == TB_SOUND_GRAPH_OK);
    process(rack, out, 19200, 480, 480);
    TB_TEST_EXPECT(!status_of(rack).settled);
    TB_TEST_REQUIRE(tb_sound_rack_replace(rack, graph) == TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE(tb_sound_rack_replace(rack, tb_sound_rack_get_graph(rack)) ==
                    TB_SOUND_GRAPH_BUSY);
    process(rack, out, 19680, 960, 240);
    TB_TEST_REQUIRE(tb_sound_rack_replace(rack, graph) == TB_SOUND_GRAPH_OK);
    process(rack, out, 20640, 480, 240);
    /* The last is taken up however long the controlling thread stays away. */
    process(rack, out, 21120, 20000, 480);
    TB_TEST_EXPECT(status_of(rack).settled);
    tb_sound_rack_reset(rack);
    memset(in, 0, sizeof(in));
    process(rack, out, 0, 4800, 480);
    TB_TEST_EXPECT(tb_dsp_peak(out[0][0], 4800) == 0.0f);
    TB_TEST_EXPECT(status_of(rack).silent);
    tb_sound_graph_destroy(plain);
    end(graph, rack);
}

TB_TEST(sound_graph, processing_allocates_nothing_and_all_is_given_back)
{
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    tb_sound_graph *const graph = band();
    tb_sound_graph *const copy = tb_sound_graph_duplicate(graph, &allocator);
    tb_sound_rack *rack = NULL;
    TB_TEST_EXPECT(tb_sound_rack_create(copy, 1.0f, &allocator, &rack) == TB_SOUND_GRAPH_INVALID);
    TB_TEST_REQUIRE(tb_sound_rack_create(copy, (float)RATE, &allocator, &rack) ==
                    TB_SOUND_GRAPH_OK);
    noise(0, 1, SECOND);
    const size_t made = tb_counting_allocator_made(&counting);
    const size_t heap = tb_memory_allocations_made();
    process(rack, out, 0, SECOND, 480);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&counting), ==, made);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, heap);
    /* Released with one given and not taken up. */
    TB_TEST_REQUIRE(tb_sound_graph_add(copy, TB_SOUND_NODE_BUS, "more") == TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE(tb_sound_rack_replace(rack, copy) == TB_SOUND_GRAPH_OK);
    tb_sound_graph_destroy(copy);
    tb_sound_rack_destroy(rack);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    end(graph, NULL);
}

typedef struct both_sides
{
    tb_sound_rack *rack;
    tb_sound_graph *graph;
    tb_sound_graph *other;
} both_sides;

static void control(void *context)
{
    const both_sides *const both = (const both_sides *)context;
    const size_t level = number_of(both->graph, "one.level");
    for (size_t round = 0; round < 400; round++)
    {
        (void)tb_sound_rack_set(both->rack, level, -(float)(round % 60));
        (void)tb_sound_rack_replace(both->rack, round % 3 == 0 ? both->other : both->graph);
        (void)status_of(both->rack);
    }
}

TB_TEST(sound_graph, one_thread_controls_what_another_processes)
{
    tb_sound_graph *const graph = begin();
    tb_thread thread = TB_ZERO;
    add(graph, TB_SOUND_NODE_INPUT, "one");
    send(graph, "one", "master", 0.0f);
    tb_sound_graph *const other = tb_sound_graph_duplicate(graph, NULL);
    add_effect(other, "delay", "echo");
    send(other, "one", "echo", 0.0f);
    send(other, "echo", "master", 0.0f);
    fill(0, 0.25f);
    both_sides both = {.rack = rack_of(graph), .graph = graph, .other = other};
    tb_thread_create(&thread, control, &both);
    for (size_t round = 0; round < 200; round++)
    {
        process(both.rack, out, 0, 1024, 256);
        TB_TEST_REQUIRE(tb_dsp_peak(out[0][0], 1024) < 2.0f);
    }
    tb_thread_join(&thread);
    tb_sound_graph_destroy(other);
    end(graph, both.rack);
}
