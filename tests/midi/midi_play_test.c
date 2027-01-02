/* A virtual keyboard played into an instrument, as a program does it: port, map and sound. */
#include "badger/midi_map.h"
#include "badger/midi_port.h"

#include "../instruments/instrument_play.h"

#include "badger/language.h"

#define BLOCK ((size_t)256)

typedef struct played_rig
{
    tb_midi_system *midi;
    tb_midi_input *input;
    tb_midi_map *map;
    tb_instrument *instrument;
    size_t frames;
} played_rig;

static float heard[2 * RATE];

static played_rig rig_of(const tb_instrument_preset *preset)
{
    played_rig rig = TB_ZERO;
    rig.midi = tb_midi_system_create_virtual(NULL);
    rig.map = tb_midi_map_create(NULL, NULL);
    (void)tb_midi_virtual_add(rig.midi, TB_MIDI_INPUT, "Keys");
    TB_TEST_REQUIRE(tb_midi_input_open(rig.midi, NULL, &rig.input, NULL) == TB_MIDI_OK);
    TB_TEST_REQUIRE(tb_instrument_create(preset, (float)RATE, NULL, &rig.instrument) ==
                    TB_INSTRUMENT_OK);
    return rig;
}

static void release_rig(played_rig *rig)
{
    tb_instrument_destroy(rig->instrument);
    tb_midi_map_destroy(rig->map);
    tb_midi_input_close(rig->input);
    tb_midi_system_close(rig->midi);
}

static void press(played_rig *rig, tb_midi_message message)
{
    TB_TEST_EXPECT(tb_midi_virtual_play(rig->midi, "Keys", &message));
}

/* Render some frames, with what was pressed at the beginning of the first. */
static void listen(played_rig *rig, size_t frames)
{
    for (size_t at = 0; at < frames; at += BLOCK)
    {
        tb_music_event events[2 * TB_MIDI_MAP_MOST_EVENTS] = {{TB_MUSIC_NOTE_ON}};
        tb_midi_message message = TB_ZERO;
        size_t count = 0;
        while (count <= TB_MIDI_MAP_MOST_EVENTS && tb_midi_input_take(rig->input, &message))
        {
            count += tb_midi_map_take(rig->map, &message, 0, events + count,
                                      TB_TEST_COUNT_OF(events) - count);
        }
        const size_t length = frames - at < BLOCK ? frames - at : BLOCK;
        tb_instrument_render(rig->instrument, events, count, heard + at, right + at, length);
    }
}

static double pitch_of(double key)
{
    return 440.0 * pow(2.0, (key - 69.0) / 12.0);
}

static float loudness(size_t frames)
{
    float most = 0.0f;
    for (size_t frame = 0; frame < frames; frame++)
    {
        most = fmaxf(most, fabsf(heard[frame]));
    }
    return most;
}

TB_TEST(midi_play, keys_sound_while_they_are_held)
{
    tb_instrument_preset *const preset = preset_of_type("subtractive");
    make_plain(preset);
    played_rig rig = rig_of(preset);
    press(&rig, tb_midi_note_on(0, 69, 127));
    listen(&rig, SECOND / 2);
    TB_TEST_EXPECT(tone(heard, SECOND / 2, 440.0, RATE) > 0.05f);
    press(&rig, tb_midi_note_off(0, 69));
    listen(&rig, SECOND / 2);
    listen(&rig, SECOND / 10);
    TB_TEST_EXPECT(loudness(SECOND / 10) < 0.001f);
    /* A keyboard that is unplugged leaves nothing sounding. */
    press(&rig, tb_midi_note_on(0, 69, 127));
    listen(&rig, SECOND / 10);
    (void)tb_midi_virtual_remove(rig.midi, TB_MIDI_INPUT, "Keys");
    TB_TEST_EXPECT(!tb_midi_input_check(rig.input));
    listen(&rig, SECOND / 2);
    listen(&rig, SECOND / 10);
    TB_TEST_EXPECT(loudness(SECOND / 10) < 0.001f);
    release_rig(&rig);
    tb_instrument_preset_destroy(preset);
}

/* As of a guitar: one string is bent, and the other is not. */
TB_TEST(midi_play, one_channel_bends_and_another_holds)
{
    tb_instrument_preset *const preset = preset_of_type("subtractive");
    make_plain(preset);
    played_rig rig = rig_of(preset);
    press(&rig, tb_midi_note_on(0, 57, 127));
    press(&rig, tb_midi_note_on(1, 72, 127));
    press(&rig, tb_midi_bend(0, 16383));
    listen(&rig, SECOND / 4);
    listen(&rig, SECOND);
    const float bent = tone(heard, SECOND, pitch_of(59.0), RATE);
    TB_TEST_EXPECT(bent > 0.05f);
    TB_TEST_EXPECT(tone(heard, SECOND, pitch_of(57.0), RATE) < bent * 0.02f);
    TB_TEST_EXPECT(tone(heard, SECOND, pitch_of(72.0), RATE) > bent * 0.5f);
    TB_TEST_EXPECT(tone(heard, SECOND, pitch_of(74.0), RATE) < bent * 0.02f);
    release_rig(&rig);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(midi_play, a_controller_turns_a_knob_of_the_instrument)
{
    tb_instrument_preset *const preset = preset_of_type("subtractive");
    make_plain(preset);
    played_rig rig = rig_of(preset);
    tb_midi_map_bind(rig.map, 21, (uint32_t)number_of(preset, "volume"), -40.0f, 0.0f);
    press(&rig, tb_midi_note_on(0, 69, 127));
    press(&rig, tb_midi_control(0, 21, 127));
    listen(&rig, SECOND / 2);
    const float loud = tone(heard, SECOND / 2, 440.0, RATE);
    press(&rig, tb_midi_control(0, 21, 0));
    listen(&rig, SECOND / 4);
    listen(&rig, SECOND / 2);
    const float soft = tone(heard, SECOND / 2, 440.0, RATE);
    TB_TEST_EXPECT(soft > 0.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(20.0f * log10f(soft / loud), -40.0f, 1.0f);
    release_rig(&rig);
    tb_instrument_preset_destroy(preset);
}
