/* MIDI messages made into musical events, and played. */
#include "badger/midi_map.h"

#include "../instruments/instrument_play.h"

#include "badger/language.h"

#define ROOM TB_MIDI_MAP_MOST_EVENTS

static tb_music_event events[ROOM];

static size_t take(tb_midi_map *map, tb_midi_message message)
{
    return tb_midi_map_take(map, &message, 5, events, ROOM);
}

TB_TEST(midi_map, keys_become_notes)
{
    tb_midi_map *const map = tb_midi_map_create(NULL, NULL);
    TB_TEST_REQUIRE(take(map, tb_midi_note_on(0, 60, 127)) == 1);
    const uint32_t id = events[0].id;
    TB_TEST_EXPECT_INT(events[0].kind, ==, TB_MUSIC_NOTE_ON);
    TB_TEST_EXPECT_UINT(events[0].frame, ==, 5);
    TB_TEST_EXPECT_FLOAT(events[0].note, ==, 60.0f);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, 1.0f);
    /* The same key of another channel is another note. */
    TB_TEST_REQUIRE(take(map, tb_midi_note_on(1, 60, 64)) == 1);
    TB_TEST_EXPECT(events[0].id != id && events[0].id != 0);
    /* Struck with nothing, a key is let go. */
    TB_TEST_REQUIRE(take(map, tb_midi_note_on(0, 60, 0)) == 1);
    TB_TEST_EXPECT_INT(events[0].kind, ==, TB_MUSIC_NOTE_OFF);
    TB_TEST_EXPECT_UINT(events[0].id, ==, id);
    TB_TEST_EXPECT_UINT(take(map, tb_midi_note_off(0, 60)), ==, 0);
    TB_TEST_EXPECT_UINT(take(map, TB_LITERAL(tb_midi_message){.kind = TB_MIDI_CLOCK}), ==, 0);
    tb_midi_map_destroy(map);
    tb_midi_map_destroy(NULL);
}

TB_TEST(midi_map, a_map_of_one_channel_hears_no_other)
{
    const tb_midi_map_options options = {.channel = 2, .bend_range = 12.0f};
    tb_midi_map *const map = tb_midi_map_create(&options, NULL);
    TB_TEST_EXPECT_UINT(take(map, tb_midi_note_on(1, 60, 100)), ==, 0);
    TB_TEST_EXPECT_UINT(take(map, tb_midi_note_on(2, 60, 100)), ==, 1);
    /* Its wheel bends everything that sounds, what rings on with it. */
    TB_TEST_REQUIRE(take(map, tb_midi_bend(2, 16383)) == 1);
    TB_TEST_EXPECT_UINT(events[0].id, ==, 0);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, 12.0f);
    TB_TEST_REQUIRE(take(map, tb_midi_bend(2, 0)) == 1);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, -12.0f);
    TB_TEST_REQUIRE(take(map, tb_midi_bend(2, TB_MIDI_BEND_CENTER)) == 1);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, 0.0f);
    tb_midi_map_destroy(map);
}

/* As a guitar sends: a channel for each string. */
TB_TEST(midi_map, each_channel_bends_its_own_notes)
{
    tb_midi_map *const map = tb_midi_map_create(NULL, NULL);
    (void)take(map, tb_midi_note_on(0, 40, 100));
    const uint32_t low = events[0].id;
    (void)take(map, tb_midi_note_on(1, 45, 100));
    TB_TEST_REQUIRE(take(map, tb_midi_bend(0, 16383)) == 1);
    TB_TEST_EXPECT_UINT(events[0].id, ==, low);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, 2.0f);
    /* What begins on a bent string begins where that is, and bends from there. */
    TB_TEST_REQUIRE(take(map, tb_midi_note_on(0, 47, 100)) == 1);
    TB_TEST_EXPECT_FLOAT(events[0].note, ==, 49.0f);
    TB_TEST_REQUIRE(take(map, tb_midi_bend(0, TB_MIDI_BEND_CENTER)) == 2);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(events[1].value, ==, -2.0f);
    /* Registered parameter 0 says how far the wheel goes. */
    (void)take(map, tb_midi_control(1, TB_MIDI_CONTROLLER_REGISTERED, 0));
    (void)take(map, tb_midi_control(1, TB_MIDI_CONTROLLER_REGISTERED_FINE, 0));
    (void)take(map, tb_midi_control(1, TB_MIDI_CONTROLLER_DATA, 24));
    (void)take(map, tb_midi_control(1, TB_MIDI_CONTROLLER_DATA_FINE, 50));
    TB_TEST_REQUIRE(take(map, tb_midi_bend(1, 16383)) == 1);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, 24.5f);
    (void)take(map, tb_midi_control(1, TB_MIDI_CONTROLLER_OTHER, 0));
    (void)take(map, tb_midi_control(1, TB_MIDI_CONTROLLER_DATA, 3));
    TB_TEST_REQUIRE(take(map, tb_midi_bend(1, 16383)) == 1);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, 24.5f);
    tb_midi_map_destroy(map);
}

typedef struct control_case
{
    uint8_t controller;
    uint8_t value;
    tb_music_event_kind kind;
    float expected;
} control_case;

TB_TEST(midi_map, controllers_do_what_they_are_named_for)
{
    static const control_case cases[] = {
        {TB_MIDI_CONTROLLER_MODULATION, 127, TB_MUSIC_MODULATION, 1.0f},
        {TB_MIDI_CONTROLLER_VOLUME, 127, TB_MUSIC_EXPRESSION, 1.0f},
        {TB_MIDI_CONTROLLER_EXPRESSION, 0, TB_MUSIC_EXPRESSION, 0.0f},
        {TB_MIDI_CONTROLLER_SUSTAIN, 64, TB_MUSIC_SUSTAIN, 1.0f},
        {TB_MIDI_CONTROLLER_SUSTAIN, 63, TB_MUSIC_SUSTAIN, 0.0f},
        {TB_MIDI_CONTROLLER_SOUND_OFF, 0, TB_MUSIC_SILENCE, 0.0f},
    };
    tb_midi_map *const map = tb_midi_map_create(NULL, NULL);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        TB_TEST_CONTEXT("case %zu", index);
        TB_TEST_REQUIRE(
            take(map, tb_midi_control(0, cases[index].controller, cases[index].value)) == 1);
        TB_TEST_EXPECT_INT(events[0].kind, ==, cases[index].kind);
        TB_TEST_EXPECT_FLOAT(events[0].value, ==, cases[index].expected);
    }
    TB_TEST_EXPECT_UINT(take(map, tb_midi_control(0, 74, 100)), ==, 0);
    TB_TEST_REQUIRE(take(map, TB_LITERAL(tb_midi_message){.kind = TB_MIDI_PROGRAM, .number = 9}) ==
                    1);
    TB_TEST_EXPECT_INT(events[0].kind, ==, TB_MUSIC_INSTRUMENT);
    TB_TEST_EXPECT_UINT(events[0].index, ==, 9);
    (void)take(map, tb_midi_note_on(3, 50, 90));
    TB_TEST_REQUIRE(take(map, TB_LITERAL(tb_midi_message){.kind = TB_MIDI_CHANNEL_PRESSURE,
                                                          .channel = 3,
                                                          .value = 127}) == 1);
    TB_TEST_EXPECT(events[0].kind == TB_MUSIC_PRESSURE && events[0].id != 0);
    TB_TEST_REQUIRE(
        take(map, TB_LITERAL(tb_midi_message){
                      .kind = TB_MIDI_KEY_PRESSURE, .channel = 3, .number = 50, .value = 0}) == 1);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, 0.0f);
    TB_TEST_EXPECT_UINT(take(map, tb_midi_control(3, TB_MIDI_CONTROLLER_RESET, 0)), ==, 4);
    TB_TEST_EXPECT_UINT(take(map, tb_midi_control(3, TB_MIDI_CONTROLLER_NOTES_OFF, 0)), ==, 1);
    TB_TEST_EXPECT_UINT(take(map, TB_LITERAL(tb_midi_message){.kind = TB_MIDI_RESET}), ==, 2);
    tb_midi_map_destroy(map);
}

/* The most that one message makes is within the room that a caller has for it. */
TB_TEST(midi_map, every_key_of_a_channel_fits_in_the_room)
{
    tb_midi_map *const map = tb_midi_map_create(NULL, NULL);
    for (uint8_t key = 0; key < 128; key++)
    {
        (void)take(map, tb_midi_note_on(0, key, 100));
    }
    TB_TEST_EXPECT_UINT(take(map, tb_midi_control(0, TB_MIDI_CONTROLLER_RESET, 0)), ==, 131);
    TB_TEST_EXPECT_UINT(take(map, tb_midi_control(0, TB_MIDI_CONTROLLER_NOTES_OFF, 0)), ==, 128);
    tb_midi_map_destroy(map);
}

TB_TEST(midi_map, a_controller_moves_a_parameter)
{
    tb_midi_map *const map = tb_midi_map_create(NULL, NULL);
    tb_midi_map_bind(map, 74, 12, 200.0f, 8000.0f);
    tb_midi_map_bind(map, TB_MIDI_CONTROLLER_MODULATION, 3, 1.0f, -1.0f);
    TB_TEST_REQUIRE(take(map, tb_midi_control(0, 74, 127)) == 1);
    TB_TEST_EXPECT_INT(events[0].kind, ==, TB_MUSIC_PARAMETER);
    TB_TEST_EXPECT_UINT(events[0].index, ==, 12);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, 8000.0f);
    TB_TEST_REQUIRE(take(map, tb_midi_control(0, TB_MIDI_CONTROLLER_MODULATION, 127)) == 1);
    TB_TEST_EXPECT_FLOAT(events[0].value, ==, -1.0f);
    tb_midi_map_unbind(map, TB_MIDI_CONTROLLER_MODULATION);
    TB_TEST_REQUIRE(take(map, tb_midi_control(0, TB_MIDI_CONTROLLER_MODULATION, 127)) == 1);
    TB_TEST_EXPECT_INT(events[0].kind, ==, TB_MUSIC_MODULATION);
    tb_midi_map_destroy(map);
}
