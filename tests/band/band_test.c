/* A band: what each part plays, when, and that both of its threads' work meets. Its instruments are
 * plain sines, so that which note sounds is found by its tone. */
#include "badger/band.h"

#include "../instruments/instrument_play.h"
#include "../support/counting_allocator.h"

#include "badger/language.h"
#include "badger/platform.h"
#include "badger/thread.h"

#include <string.h>

#define QUARTER ((size_t)24000) /* At 120 a minute. */
#define WINDOW ((size_t)4800)

static float sound[2 * 4 * RATE];
static float left_side[4 * RATE];

static double pitch_of(double key)
{
    return 440.0 * pow(2.0, (key - 69.0) / 12.0);
}

/* A sine that begins and ends at once, some semitones from the key. */
static tb_instrument_preset *sine(float volume)
{
    tb_instrument_preset *const preset = preset_of_type("subtractive");
    make_plain(preset);
    set_choice(preset, "wave_1", "sine");
    set_value(preset, "volume", volume);
    return preset;
}

static tb_band *band_of(size_t parts)
{
    tb_band *band = NULL;
    tb_instrument_preset *const preset = sine(-12.0f);
    TB_TEST_REQUIRE_UINT(tb_band_create(NULL, &band), ==, TB_BAND_OK);
    for (size_t part = 0; part < parts; part++)
    {
        size_t number = 99;
        TB_TEST_REQUIRE_UINT(tb_band_add_preset(band, "part", preset, &number), ==, TB_BAND_OK);
        TB_TEST_EXPECT_UINT(number, ==, part);
    }
    tb_instrument_preset_destroy(preset);
    return band;
}

static void add_note(tb_sequence *piece, size_t track, int64_t at, int64_t length, float key)
{
    const tb_sequence_note note = {.at = tb_sequence_time(at, 1),
                                   .length = tb_sequence_time(length, 1),
                                   .note = key,
                                   .velocity = 1.0f};
    TB_TEST_REQUIRE_UINT(tb_sequence_add_note(piece, track, &note), ==, TB_SEQUENCE_OK);
}

static tb_sequence *piece_of(size_t tracks)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    for (size_t track = 0; track < tracks; track++)
    {
        TB_TEST_REQUIRE_UINT(tb_sequence_add_track(piece, "track", NULL), ==, TB_SEQUENCE_OK);
    }
    return piece;
}

/* Render some frames in blocks of a size, and keep the left side apart. */
static void listen(tb_band *band, size_t frames, size_t block)
{
    for (size_t at = 0; at < frames; at += block)
    {
        const size_t count = block < frames - at ? block : frames - at;
        tb_band_render(band, sound + 2 * at, count, 2);
    }
    for (size_t frame = 0; frame < frames; frame++)
    {
        left_side[frame] = sound[2 * frame];
    }
}

/* How much of a key is heard from a frame on. */
static float key_at(size_t frame, double key)
{
    return tone(left_side + frame, WINDOW, pitch_of(key), RATE);
}

TB_TEST(band, a_piece_plays_on_the_parts_in_their_order)
{
    static float before[TB_TEST_COUNT_OF(sound)];
    tb_sequence *const piece = piece_of(3);
    add_note(piece, 0, 0, 1, 60.0f);
    add_note(piece, 1, 1, 1, 67.0f);
    add_note(piece, 2, 0, 2, 76.0f); /* No part plays it. */
    for (int pass = 0; pass < 2; pass++)
    {
        tb_band *const band = band_of(2);
        tb_band_status status = TB_ZERO;
        TB_TEST_REQUIRE_UINT(tb_band_play(band, piece), ==, TB_BAND_OK);
        listen(band, 3 * QUARTER, pass == 0 ? 1000 : 37);
        TB_TEST_EXPECT_FLOAT(key_at(4000, 60.0), >, 0.05f);
        TB_TEST_EXPECT_FLOAT(key_at(4000, 67.0), <, 0.001f);
        TB_TEST_EXPECT_FLOAT(key_at(QUARTER + 4000, 67.0), >, 0.05f);
        TB_TEST_EXPECT_FLOAT(key_at(QUARTER + 4000, 60.0), <, 0.001f);
        TB_TEST_EXPECT_FLOAT(key_at(4000, 76.0), <, 0.001f);
        tb_band_get_status(band, &status);
        TB_TEST_EXPECT(!status.playing && status.silent);
        TB_TEST_EXPECT_UINT(status.voices, ==, 0);
        if (pass == 0)
        {
            memcpy(before, sound, sizeof(sound));
        }
        tb_band_destroy(band);
    }
    /* How large the blocks are changes nothing. */
    TB_TEST_EXPECT_BYTES(before, sound, 2 * 3 * QUARTER * sizeof(float));
    tb_sequence_destroy(piece);
}

TB_TEST(band, a_change_of_instrument_takes_the_notes_from_there_on)
{
    tb_band *const band = band_of(1);
    tb_sequence *const piece = piece_of(1);
    tb_instrument_preset *const octave = sine(-12.0f);
    tb_band_status status = TB_ZERO;
    set_value(octave, "transpose", 12.0f);
    TB_TEST_REQUIRE_UINT(tb_band_set_instrument(band, 0, 7, octave), ==, TB_BAND_OK);
    add_note(piece, 0, 0, 2, 60.0f); /* Held over the change. */
    add_note(piece, 0, 1, 1, 64.0f);
    add_note(piece, 0, 3, 1, 65.0f);
    const tb_sequence_change changes[] = {
        {.at = tb_sequence_time(1, 1), .kind = TB_MUSIC_INSTRUMENT, .index = 7},
        {.at = tb_sequence_time(3, 1), .kind = TB_MUSIC_INSTRUMENT, .index = 42}};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(changes); index++)
    {
        TB_TEST_REQUIRE_UINT(tb_sequence_add_change(piece, 0, &changes[index]), ==, TB_SEQUENCE_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_band_play(band, piece), ==, TB_BAND_OK);
    listen(band, 4 * QUARTER, 480);
    /* The note before rings on, on the instrument it began on. */
    TB_TEST_EXPECT_FLOAT(key_at(QUARTER + 4000, 60.0), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(key_at(QUARTER + 4000, 76.0), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(key_at(QUARTER + 4000, 64.0), <, 0.001f);
    /* And ends there. */
    TB_TEST_EXPECT_FLOAT(key_at(2 * QUARTER + 4000, 60.0), <, 0.001f);
    /* What the part was not given changes nothing, and is counted. */
    TB_TEST_EXPECT_FLOAT(key_at(3 * QUARTER + 4000, 77.0), >, 0.05f);
    tb_band_get_status(band, &status);
    TB_TEST_EXPECT_UINT(status.missing, ==, 1);
    tb_instrument_preset_destroy(octave);
    tb_sequence_destroy(piece);
    tb_band_destroy(band);
}

/* A sine, and another an octave above it, behind some layers that no note of these tests reaches.
 */
static tb_instrument_preset *layered(size_t behind)
{
    static const tb_instrument_zone nowhere = {
        .low_note = 126.0f, .high_note = 127.0f, .high_velocity = 1.0f, .fixed_note = -1.0f};
    static const char *const names[] = {"a", "b"};
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *const preset = sine(-12.0f);
    for (size_t index = 0; index < behind; index++)
    {
        TB_TEST_REQUIRE_UINT(
            tb_instrument_preset_add_layer(preset, types, "nes", names[index], &nowhere), ==,
            TB_INSTRUMENT_OK);
    }
    TB_TEST_REQUIRE_UINT(
        tb_instrument_preset_add_layer(preset, types, "subtractive", "above", NULL), ==,
        TB_INSTRUMENT_OK);
    set_choice(preset, "above.wave_1", "sine");
    set_value(preset, "above.transpose", 12.0f);
    set_value(preset, "above.attack", 0.0f);
    set_value(preset, "above.sustain", 1.0f);
    tb_instrument_types_destroy(types);
    return preset;
}

/* A piece says `above.layer_level`, and each instrument finds its own number for it. */
TB_TEST(band, a_piece_moves_parameters_by_their_names)
{
    tb_band *const band = band_of(0);
    tb_sequence *const piece = piece_of(1);
    tb_instrument_preset *const near_one = layered(0);
    tb_instrument_preset *const far_one = layered(2);
    uint32_t unknown = 0;
    uint32_t level = 0;
    TB_TEST_REQUIRE_UINT(number_of(near_one, "above.layer_level"), !=,
                         number_of(far_one, "above.layer_level"));
    TB_TEST_REQUIRE_UINT(tb_band_add_preset(band, "two", near_one, NULL), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_sequence_parameter(piece, 0, "nobody.has_this", &unknown), ==,
                         TB_SEQUENCE_OK);
    TB_TEST_REQUIRE_UINT(tb_sequence_parameter(piece, 0, "above.layer_level", &level), ==,
                         TB_SEQUENCE_OK);
    add_note(piece, 0, 0, 4, 60.0f);
    const tb_sequence_change changes[] = {
        {.at = tb_sequence_time(1, 1), .kind = TB_MUSIC_PARAMETER, .index = unknown, .value = 9.0f},
        {.at = tb_sequence_time(2, 1),
         .kind = TB_MUSIC_PARAMETER,
         .index = level,
         .value = -60.0f}};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(changes); index++)
    {
        TB_TEST_REQUIRE_UINT(tb_sequence_add_change(piece, 0, &changes[index]), ==, TB_SEQUENCE_OK);
    }
    for (size_t pass = 0; pass < 2; pass++)
    {
        TB_TEST_CONTEXT("pass %zu", pass);
        TB_TEST_REQUIRE_UINT(tb_band_play(band, piece), ==, TB_BAND_OK);
        listen(band, 3 * QUARTER, 480);
        TB_TEST_EXPECT_FLOAT(key_at(QUARTER + 4000, 72.0), >, 0.02f);
        TB_TEST_EXPECT_FLOAT(key_at(2 * QUARTER + 8000, 72.0), <, 0.001f);
        TB_TEST_EXPECT_FLOAT(key_at(2 * QUARTER + 8000, 60.0), >, 0.02f);
        if (pass == 0)
        {
            /* Another preset under the same number, and the piece again. */
            TB_TEST_REQUIRE_UINT(tb_band_set_instrument(band, 0, 0, far_one), ==, TB_BAND_OK);
            TB_TEST_EXPECT_UINT(tb_band_set_instrument(band, 0, 0, far_one), ==, TB_BAND_BUSY);
        }
    }
    /* By hand, from the controlling side. */
    TB_TEST_EXPECT(tb_band_set_parameter(band, 0, "above.layer_level", 0.0f));
    TB_TEST_EXPECT(!tb_band_set_parameter(band, 0, "nobody.has_this", 1.0f));
    listen(band, QUARTER / 2, 480);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 72.0), >, 0.02f);
    tb_instrument_preset_destroy(near_one);
    tb_instrument_preset_destroy(far_one);
    tb_sequence_destroy(piece);
    tb_band_destroy(band);
}

/* The first note of a piece has the number 1, as the first key of many programs does. */
TB_TEST(band, live_notes_go_beside_those_of_the_piece)
{
    tb_band *const band = band_of(1);
    tb_sequence *const piece = piece_of(1);
    tb_band_status status = TB_ZERO;
    add_note(piece, 0, 0, 3, 60.0f);
    TB_TEST_REQUIRE_UINT(tb_band_play(band, piece), ==, TB_BAND_OK);
    for (uint32_t id = 1; id <= 3; id++)
    {
        const tb_music_event key = tb_music_note_on(7, id, 71.0f + (float)id, 1.0f);
        TB_TEST_EXPECT(tb_band_send(band, 0, &key));
    }
    tb_band_get_status(band, &status);
    TB_TEST_EXPECT(!status.silent); /* They wait to be played. */
    listen(band, QUARTER, 480);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 60.0), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 72.0), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 74.0), >, 0.05f);
    for (uint32_t id = 1; id <= 3; id++)
    {
        const tb_music_event key = tb_music_note_off(0, id);
        TB_TEST_EXPECT(tb_band_send(band, 0, &key));
    }
    listen(band, QUARTER, 480);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 60.0), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 72.0), <, 0.001f);
    /* Nothing is lost without a word. */
    const tb_music_event wheel = tb_music_control(0, TB_MUSIC_MODULATION, 0.0f);
    size_t taken = 0;
    while (tb_band_send(band, 0, &wheel))
    {
        taken++;
    }
    tb_band_get_status(band, &status);
    TB_TEST_EXPECT_UINT(taken, ==, 256);
    TB_TEST_EXPECT_UINT(status.dropped, ==, 1);
    tb_sequence_destroy(piece);
    tb_band_destroy(band);
}

TB_TEST(band, a_part_listens_to_a_midi_port)
{
    tb_band *const band = band_of(2);
    tb_midi_system *const midi = tb_midi_system_create_virtual(NULL);
    tb_midi_map *const map = tb_midi_map_create(NULL, NULL);
    tb_midi_input *input = NULL;
    const tb_midi_message down = tb_midi_note_on(0, 69, 127);
    const tb_midi_message up = tb_midi_note_off(0, 69);
    TB_TEST_REQUIRE(tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Keys"));
    TB_TEST_REQUIRE(tb_midi_input_open(midi, NULL, &input, NULL) == TB_MIDI_OK);
    tb_band_listen(band, 1, input, map);
    TB_TEST_EXPECT(tb_midi_virtual_play(midi, "Keys", &down));
    /* In the very next block: nothing is in between. */
    listen(band, QUARTER, 64);
    TB_TEST_EXPECT_FLOAT(fabsf(left_side[30]), >, 0.01f);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 69.0), >, 0.05f);
    TB_TEST_EXPECT(tb_midi_virtual_play(midi, "Keys", &up));
    listen(band, QUARTER, 64);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 69.0), <, 0.001f);
    /* What is held as it listens no more is let go of. */
    TB_TEST_EXPECT(tb_midi_virtual_play(midi, "Keys", &down));
    listen(band, 4800, 64);
    tb_band_listen(band, 1, NULL, NULL);
    tb_midi_map_destroy(map);
    tb_midi_input_close(input);
    tb_midi_system_close(midi);
    listen(band, QUARTER, 64);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 69.0), <, 0.001f);
    tb_band_destroy(band);
}

TB_TEST(band, parts_have_a_volume_and_a_side)
{
    static const struct
    {
        float gain;
        float pan;
        float sides[2];
    } cases[] = {{1.0f, 0.0f, {1.0f, 1.0f}}, {0.5f, 0.0f, {0.5f, 0.5f}},
                 {1.0f, 1.0f, {0.0f, 1.0f}}, {1.0f, -0.25f, {1.0f, 0.75f}},
                 {9.0f, 0.0f, {4.0f, 4.0f}}, {NAN, NAN, {0.0f, 0.0f}}};
    tb_band *const band = band_of(1);
    const tb_music_event key = tb_music_note_on(0, 1, 60.0f, 1.0f);
    float whole[2] = {0};
    TB_TEST_EXPECT(tb_band_send(band, 0, &key));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        float most[2] = {0};
        TB_TEST_CONTEXT("case %zu", index);
        tb_band_set_gain(band, 0, cases[index].gain);
        tb_band_set_pan(band, 0, cases[index].pan);
        listen(band, 4800, 480); /* It is there within 5 ms. */
        listen(band, 4800, 480);
        for (size_t frame = 0; frame < 2 * (size_t)4800; frame++)
        {
            most[frame % 2] = fmaxf(most[frame % 2], fabsf(sound[frame]));
        }
        for (size_t side = 0; side < 2; side++)
        {
            whole[side] = index == 0 ? most[side] : whole[side];
            TB_TEST_EXPECT_FLOAT_NEAR(most[side], whole[side] * cases[index].sides[side], 0.002f);
        }
    }
    tb_band_destroy(band);
}

TB_TEST(band, a_graph_mixes_the_parts_and_gives_stems)
{
    static float stem[2][QUARTER];
    static float rest[2][QUARTER];
    tb_band *const band = band_of(3);
    tb_sound_graph *const graph = tb_sound_graph_create(NULL);
    TB_TEST_EXPECT(tb_band_rack(band) == NULL);
    TB_TEST_REQUIRE_UINT(tb_sound_graph_add(graph, TB_SOUND_NODE_INPUT, "first"), ==,
                         TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE_UINT(tb_sound_graph_add(graph, TB_SOUND_NODE_INPUT, "second"), ==,
                         TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE_UINT(tb_sound_graph_add(graph, TB_SOUND_NODE_OUTPUT, "stem"), ==,
                         TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE_UINT(tb_sound_graph_send(graph, "first", "master", 0.0f), ==,
                         TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE_UINT(tb_sound_graph_send(graph, "second", "stem", 0.0f), ==, TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE_UINT(tb_band_set_graph(band, graph), ==, TB_BAND_OK);
    TB_TEST_EXPECT(tb_band_rack(band) != NULL);
    for (size_t part = 0; part < 3; part++)
    {
        const tb_music_event key = tb_music_note_on(0, 1, 60.0f + 5.0f * (float)part, 1.0f);
        TB_TEST_EXPECT(tb_band_send(band, part, &key));
    }
    const tb_sound_out outputs[] = {{rest[0], rest[1]}, {stem[0], NULL}};
    tb_band_process(band, outputs, 2, QUARTER);
    /* The third part is past the inputs of the graph, and is heard as it is. */
    TB_TEST_EXPECT_FLOAT(tone(rest[0] + 4000, WINDOW, pitch_of(60.0), RATE), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(tone(rest[1] + 4000, WINDOW, pitch_of(70.0), RATE), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(tone(rest[0] + 4000, WINDOW, pitch_of(65.0), RATE), <, 0.001f);
    TB_TEST_EXPECT_FLOAT(tone(stem[0] + 4000, WINDOW, pitch_of(65.0), RATE), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(tone(stem[0] + 4000, WINDOW, pitch_of(60.0), RATE), <, 0.001f);
    /* Another graph while it plays, and one that waits until that is taken up. */
    TB_TEST_REQUIRE_UINT(tb_sound_graph_send(graph, "second", "master", 0.0f), ==,
                         TB_SOUND_GRAPH_OK);
    TB_TEST_EXPECT_UINT(tb_band_set_graph(band, graph), ==, TB_BAND_OK);
    TB_TEST_EXPECT_UINT(tb_band_set_graph(band, graph), ==, TB_BAND_BUSY);
    listen(band, QUARTER, 480);
    TB_TEST_EXPECT_FLOAT(key_at(8000, 65.0), >, 0.05f);
    tb_sound_graph_destroy(graph);
    tb_band_destroy(band);
}

TB_TEST(band, the_usual_graph_has_a_room_and_holds_the_loudest)
{
    tb_band *const band = band_of(8);
    tb_sound_graph *graph = NULL;
    tb_band_status status = TB_ZERO;
    float most = 0.0f;
    float after = 0.0f;
    TB_TEST_REQUIRE_UINT(tb_band_make_graph(band, &graph), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_set_graph(band, graph), ==, TB_BAND_OK);
    for (size_t part = 0; part < 8; part++)
    {
        const tb_music_event key = tb_music_note_on(0, 1, 60.0f, 1.0f);
        tb_band_set_gain(band, part, 4.0f);
        TB_TEST_EXPECT(tb_band_send(band, part, &key));
    }
    listen(band, 2 * QUARTER, 480);
    for (size_t frame = 0; frame < 2 * QUARTER; frame++)
    {
        most = fmaxf(most, fabsf(left_side[frame]));
    }
    TB_TEST_EXPECT_FLOAT(most, >, 0.5f);
    TB_TEST_EXPECT_FLOAT(most, <=, 1.0f);
    for (size_t part = 0; part < 8; part++)
    {
        const tb_music_event key = tb_music_note_off(0, 1);
        TB_TEST_EXPECT(tb_band_send(band, part, &key));
    }
    listen(band, QUARTER, 480);
    for (size_t frame = 2400; frame < QUARTER; frame++)
    {
        after = fmaxf(after, fabsf(left_side[frame]));
    }
    tb_band_get_status(band, &status);
    TB_TEST_EXPECT_FLOAT(after, >, 0.001f);
    TB_TEST_EXPECT_UINT(status.voices, ==, 0);
    TB_TEST_EXPECT(!status.silent); /* The room still sounds. */
    tb_sound_graph_destroy(graph);
    tb_band_destroy(band);
}

TB_TEST(band, a_piece_is_changed_where_it_is_and_begun_again)
{
    tb_band *const band = band_of(1);
    tb_sequence *const piece = piece_of(1);
    add_note(piece, 0, 0, 4, 60.0f);
    TB_TEST_EXPECT(tb_band_sequencer(band) == NULL);
    TB_TEST_REQUIRE_UINT(tb_band_change(band, piece), ==, TB_BAND_OK);
    TB_TEST_REQUIRE(tb_band_sequencer(band) != NULL);
    listen(band, QUARTER, 480); /* It waits. */
    TB_TEST_EXPECT_FLOAT(key_at(4000, 60.0), <, 0.001f);
    TB_TEST_REQUIRE_UINT(tb_band_play(band, piece), ==, TB_BAND_OK);
    TB_TEST_EXPECT_UINT(tb_band_play(band, piece), ==, TB_BAND_BUSY);
    listen(band, QUARTER, 480);
    add_note(piece, 0, 1, 2, 64.0f);
    TB_TEST_REQUIRE_UINT(tb_band_change(band, piece), ==, TB_BAND_OK);
    listen(band, QUARTER, 480);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 60.0), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(key_at(4000, 64.0), >, 0.05f);
    TB_TEST_EXPECT_FLOAT((float)tb_sequencer_position(tb_band_sequencer(band)), >, 1.9f);
    TB_TEST_REQUIRE_UINT(tb_band_play(band, piece), ==, TB_BAND_OK);
    listen(band, QUARTER / 2, 480);
    TB_TEST_EXPECT_FLOAT((float)tb_sequencer_position(tb_band_sequencer(band)), <, 0.6f);
    tb_sequence_destroy(piece);
    tb_band_destroy(band);
}

TB_TEST(band, rendering_allocates_nothing_and_everything_is_given_back)
{
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    const tb_band_options options = {.rate = 44100.0f, .allocator = &allocator};
    tb_band *band = NULL;
    tb_sound_graph *graph = NULL;
    tb_sequence *const piece = piece_of(2);
    uint32_t number = 0;
    TB_TEST_REQUIRE_UINT(tb_band_create(&options, &band), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_add(band, "guitar", "jazz-guitar", NULL), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_add(band, "drums", "jazz-drums", NULL), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_make_graph(band, &graph), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_set_graph(band, graph), ==, TB_BAND_OK);
    tb_sound_graph_destroy(graph);
    for (size_t index = 0; index < 16; index++)
    {
        add_note(piece, index % 2, (int64_t)index / 4, 1, 36.0f + (float)index);
    }
    TB_TEST_REQUIRE_UINT(tb_sequence_parameter(piece, 0, "volume", &number), ==, TB_SEQUENCE_OK);
    TB_TEST_REQUIRE_UINT(tb_band_play(band, piece), ==, TB_BAND_OK);
    const size_t made = tb_counting_allocator_made(&counting);
    listen(band, 2 * SECOND, 333);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&counting), ==, made);
    tb_band_destroy(band);
    tb_sequence_destroy(piece);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
}

TB_TEST(band, writes_as_many_channels_as_it_is_asked_for)
{
    float one[256] = {0};
    float four[4 * 256] = {0};
    for (uint32_t channels = 1; channels <= 4; channels += 3)
    {
        tb_band *const band = band_of(1);
        const tb_music_event key = tb_music_note_on(0, 1, 60.0f, 1.0f);
        tb_band_set_pan(band, 0, 1.0f);
        listen(band, 480, 480);
        TB_TEST_EXPECT(tb_band_send(band, 0, &key));
        tb_band_render(band, channels == 1 ? one : four, 256, channels);
        tb_band_destroy(band);
    }
    for (size_t frame = 0; frame < 256; frame++)
    {
        TB_TEST_EXPECT_FLOAT(one[frame], ==, 0.5f * four[4 * frame + 1]);
        TB_TEST_EXPECT_FLOAT(four[4 * frame], ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(four[4 * frame + 2], ==, 0.0f);
    }
}

TB_TEST(band, refuses_what_it_cannot_do_and_says_which)
{
    static const float rates[] = {0.0f, 7999.0f, 192001.0f, NAN};
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_sound_graph *graph = NULL;
    tb_band *band = NULL;
    size_t part = 0;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rates); index++)
    {
        const tb_band_options options = {.rate = rates[index]};
        TB_TEST_EXPECT_UINT(tb_band_create(&options, &band), ==, TB_BAND_INVALID);
        TB_TEST_EXPECT(band == NULL);
    }
    /* A band of a program's own types, from which it took the room. */
    const tb_band_options own = {.rate = 48000.0f, .types = types};
    TB_TEST_REQUIRE_UINT(tb_band_create(&own, &band), ==, TB_BAND_OK);
    TB_TEST_EXPECT(tb_band_types(band) == types);
    TB_TEST_EXPECT_UINT(tb_band_add(band, "x", "no-such-instrument", &part), ==, TB_BAND_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_band_part_count(band), ==, 0);
    TB_TEST_REQUIRE(tb_effect_types_remove(tb_instrument_types_effects(types), "reverb") ==
                    TB_EFFECT_OK);
    TB_TEST_EXPECT_UINT(tb_band_make_graph(band, &graph), ==, TB_BAND_NOT_FOUND);
    TB_TEST_EXPECT(graph == NULL);
    /* A name is cut at a character. */
    TB_TEST_REQUIRE_UINT(
        tb_band_add(band, "12345678901234567890123456789012345678901234567890123456789012\xC3\xA9",
                    "bass-guitar", &part),
        ==, TB_BAND_OK);
    TB_TEST_EXPECT_STRING(tb_band_part_name(band, part), ==,
                          "12345678901234567890123456789012345678901234567890123456789012");
    TB_TEST_EXPECT(tb_band_instrument(band, part, 1) == NULL);
    tb_band_destroy(band);
    tb_band_destroy(NULL);
    tb_instrument_types_destroy(types);
}

typedef struct render_work
{
    tb_band *band;
    tb_platform_atomic_u32 is_over;
    bool is_sound; /* Every sample was a number, and none was out of all bounds. */
} render_work;

static void render_on_and_on(void *argument)
{
    static float output[2 * 128];
    render_work *const work = (render_work *)argument;
    work->is_sound = true;
    while (tb_platform_atomic_u32_load(&work->is_over) == 0)
    {
        tb_band_render(work->band, output, 128, 2);
        for (size_t index = 0; index < TB_TEST_COUNT_OF(output); index++)
        {
            work->is_sound = work->is_sound && fabsf(output[index]) < 64.0f;
        }
    }
}

/* Everything that is controlled, while another thread renders. */
TB_TEST(band, is_controlled_while_another_thread_renders_it)
{
    enum
    {
        ROUNDS = 200
    };
    tb_band *const band = band_of(1);
    render_work work = {.band = band};
    tb_thread thread = TB_ZERO;
    tb_sequence *const piece = piece_of(3);
    tb_instrument_preset *const one = sine(-12.0f);
    tb_instrument_preset *const other = layered(1);
    tb_midi_system *const midi = tb_midi_system_create_virtual(NULL);
    uint32_t level = 0;
    TB_TEST_REQUIRE(tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Keys"));
    TB_TEST_REQUIRE_UINT(tb_sequence_parameter(piece, 0, "above.layer_level", &level), ==,
                         TB_SEQUENCE_OK);
    for (size_t index = 0; index < 8; index++)
    {
        const tb_sequence_change change = {.at = tb_sequence_time((int64_t)index, 16),
                                           .length = tb_sequence_time(1, 16),
                                           .kind = TB_MUSIC_PARAMETER,
                                           .index = level,
                                           .value = -6.0f * (float)(index % 3)};
        TB_TEST_REQUIRE_UINT(tb_sequence_add_change(piece, 0, &change), ==, TB_SEQUENCE_OK);
        add_note(piece, index % 3, (int64_t)index, 1, 60.0f + (float)index);
    }
    tb_thread_create(&thread, render_on_and_on, &work);
    for (size_t round = 0; round < ROUNDS; round++)
    {
        const size_t part = round % tb_band_part_count(band);
        const tb_music_event key = tb_music_note_on(0, 1, 60.0f, 1.0f);
        const tb_midi_message down = tb_midi_note_on(0, 69, 127);
        tb_midi_map *const map = tb_midi_map_create(NULL, NULL);
        tb_midi_input *input = NULL;
        tb_sound_graph *graph = NULL;
        tb_band_status status = TB_ZERO;
        if (round % 20 == 0)
        {
            TB_TEST_EXPECT_UINT(tb_band_add_preset(band, "more", one, NULL), ==, TB_BAND_OK);
        }
        (void)tb_band_set_instrument(band, part, (uint32_t)round % 3, round % 2 == 0 ? one : other);
        (void)tb_band_set_parameter(band, part, "above.layer_level", -3.0f);
        (void)tb_band_send(band, part, &key);
        (void)tb_band_play(band, piece);
        tb_band_set_gain(band, part, 0.5f);
        tb_band_set_pan(band, part, 0.5f);
        TB_TEST_REQUIRE_UINT(tb_band_make_graph(band, &graph), ==, TB_BAND_OK);
        (void)tb_band_set_graph(band, graph);
        tb_sound_graph_destroy(graph);
        /* The port and its map go as soon as the part listens no more. */
        TB_TEST_REQUIRE(tb_midi_input_open(midi, NULL, &input, NULL) == TB_MIDI_OK);
        tb_band_listen(band, part, input, map);
        (void)tb_midi_virtual_play(midi, "Keys", &down);
        tb_band_get_status(band, &status);
        tb_thread_yield();
        tb_band_listen(band, part, NULL, NULL);
        tb_midi_input_close(input);
        tb_midi_map_destroy(map);
    }
    tb_platform_atomic_u32_store(&work.is_over, 1);
    tb_thread_join(&thread);
    TB_TEST_EXPECT(work.is_sound);
    tb_midi_system_close(midi);
    tb_instrument_preset_destroy(one);
    tb_instrument_preset_destroy(other);
    tb_sequence_destroy(piece);
    tb_band_destroy(band);
}
