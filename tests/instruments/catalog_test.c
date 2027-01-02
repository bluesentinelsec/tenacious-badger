/* The engine's own instruments: that each loads, is small, sounds, is in tune and ends, and does
 * what the scorecard (docs/sound-benchmarks.md) asks of it. */
#include "instrument_play.h"

#include "badger/instrument_catalog.h"
#include "badger/memory.h"

static float left[4 * RATE];

static tb_instrument_preset *from_catalog(const char *name)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *preset = NULL;
    TB_TEST_CONTEXT("%s", name);
    TB_TEST_REQUIRE(tb_instrument_catalog_load(types, name, NULL, &preset) == TB_INSTRUMENT_OK);
    tb_instrument_types_destroy(types);
    return preset;
}

static bool is_drums(const char *name)
{
    return tb_str_find(name, 0, tb_str_length(name), "drums") < tb_str_length(name);
}

TB_TEST(catalog, every_instrument_loads_and_is_small)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    size_t all = 0;
    for (size_t index = 0; index < tb_instrument_catalog_count(); index++)
    {
        const tb_instrument_catalog_entry entry = tb_instrument_catalog_at(index);
        const bool is_chip = tb_str_equal(entry.family, "chips");
        tb_instrument_preset *preset = NULL;
        tb_sound_file_error error = TB_ZERO;
        tb_stream cooked = TB_ZERO;
        size_t length = 0;
        size_t found = 0;
        const tb_instrument_result result =
            tb_instrument_preset_load(types, entry.text, entry.length, NULL, &preset, &error);
        TB_TEST_CONTEXT("%s/%s: %s %s", entry.family, entry.name, error.where, error.message);
        TB_TEST_REQUIRE(result == TB_INSTRUMENT_OK);
        TB_TEST_EXPECT(tb_instrument_catalog_find(entry.name, &found) && found == index);
        tb_stream_open_buffer(NULL, &cooked);
        TB_TEST_REQUIRE(tb_instrument_preset_cook(preset, &cooked) == TB_INSTRUMENT_OK);
        (void)tb_stream_buffer_bytes(&cooked, &length);
        TB_TEST_EXPECT_UINT(length, <, is_chip ? 16384 : 65536);
        TB_TEST_EXPECT_UINT(entry.length, <, 65536);
        all += entry.length;
        tb_stream_close(&cooked);
        tb_instrument_preset_destroy(preset);
    }
    TB_TEST_EXPECT_UINT(all, <, 10u * 1024u * 1024u);
    tb_instrument_types_destroy(types);
}

TB_TEST(catalog, what_it_has_not_is_said)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *preset = NULL;
    TB_TEST_EXPECT(!tb_instrument_catalog_find("hurdy-gurdy", NULL));
    TB_TEST_EXPECT(tb_instrument_catalog_load(types, "hurdy-gurdy", NULL, &preset) ==
                   TB_INSTRUMENT_NOT_FOUND);
    TB_TEST_EXPECT(preset == NULL);
    tb_instrument_types_destroy(types);
}

TB_TEST(catalog, every_instrument_is_in_tune_loud_enough_and_ends)
{
    for (size_t index = 0; index < tb_instrument_catalog_count(); index++)
    {
        const tb_instrument_catalog_entry entry = tb_instrument_catalog_at(index);
        tb_instrument_preset *const preset = from_catalog(entry.name);
        const bool is_drum = is_drums(entry.name);
        const bool is_low = tb_str_find(entry.name, 0, tb_str_length(entry.name), "bass") <
                            tb_str_length(entry.name);
        const float note = is_drum ? 38.0f : (is_low ? 33.0f : 57.0f);
        const double pitch = (double)tb_dsp_note_frequency(note);
        play(preset, (float)RATE, note, SECOND, 4 * SECOND, 512, left);
        const float peak = tb_dsp_peak(left, SECOND);
        TB_TEST_CONTEXT("%s peaks at %.3f", entry.name, (double)peak);
        TB_TEST_EXPECT_FLOAT(peak, >, 0.08f);
        TB_TEST_EXPECT_FLOAT(peak, <, 1.0f);
        TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + 4 * SECOND - 4800, 4800), <, 0.05f * peak);
        if (!is_drum && !tb_str_equal(entry.name, "c64-chords"))
        {
            /* Its note, or the octave above, is louder than what is a semitone away. */
            const float there = tone(left + 9600, 36000, pitch, (double)RATE) +
                                tone(left + 9600, 36000, 2.0 * pitch, (double)RATE);
            const float beside = tone(left + 9600, 36000, pitch * 1.0595, (double)RATE) +
                                 tone(left + 9600, 36000, 2.0 * pitch * 1.0595, (double)RATE);
            TB_TEST_EXPECT_FLOAT(there, >, 4.0f * beside);
        }
        tb_instrument_preset_destroy(preset);
    }
}

/* ---------------------------------------------------------------------------
 * A phrase for each, of what it is asked to do.
 * ------------------------------------------------------------------------- */

typedef struct phrase
{
    tb_music_event events[256];
    size_t count;
} phrase;

static void strike(phrase *to, float seconds, float length, float note, float velocity,
                   tb_articulation articulation)
{
    TB_TEST_REQUIRE(to->count + 2 <= TB_TEST_COUNT_OF(to->events));
    const uint32_t id = (uint32_t)to->count + 1;
    const uint32_t frame = (uint32_t)(seconds * (float)RATE);
    to->events[to->count] = tb_music_note_on(frame, id, note, velocity);
    to->events[to->count].articulation = articulation;
    to->events[to->count + 1] = tb_music_note_off(frame + (uint32_t)(length * (float)RATE), id);
    to->count += 2;
}

static void control(phrase *to, float seconds, tb_music_event_kind kind, float value)
{
    TB_TEST_REQUIRE(to->count < TB_TEST_COUNT_OF(to->events));
    to->events[to->count] = tb_music_control((uint32_t)(seconds * (float)RATE), kind, value);
    to->count++;
}

/* Put them in the order of their frames, and keep those of a frame as they were written. */
static void sort(phrase *of)
{
    for (size_t index = 1; index < of->count; index++)
    {
        const tb_music_event one = of->events[index];
        size_t at = index;
        while (at > 0 && of->events[at - 1].frame > one.frame)
        {
            of->events[at] = of->events[at - 1];
            at--;
        }
        of->events[at] = one;
    }
}

/* Play a phrase of four seconds, and end with nothing that sounds but what rings. */
static void perform(const tb_instrument_preset *preset, phrase *of)
{
    tb_instrument *instrument = NULL;
    sort(of);
    TB_TEST_REQUIRE(tb_instrument_create(preset, (float)RATE, NULL, &instrument) ==
                    TB_INSTRUMENT_OK);
    tb_instrument_render(instrument, of->events, of->count, left, right, 4 * SECOND);
    TB_TEST_EXPECT_UINT(tb_dsp_clean(left, 4 * SECOND), ==, 0);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, 4 * SECOND), <, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(right, 4 * SECOND), <, 1.0f);
    /* No note is stuck: whatever rings is over some seconds later. */
    static float rest[2][RATE];
    tb_instrument_status status = TB_ZERO;
    for (size_t second = 0; second < 8; second++)
    {
        tb_instrument_render(instrument, NULL, 0, rest[0], rest[1], SECOND);
    }
    tb_instrument_get_status(instrument, &status);
    TB_TEST_EXPECT_UINT(status.voices, ==, 0);
    TB_TEST_EXPECT_UINT(status.faults, ==, 0);
    tb_instrument_destroy(instrument);
}

/* How much there is of a note between two times, or of what is beside it. */
static float note_at(float seconds, float length, float note)
{
    return tone(left + (size_t)(seconds * (float)RATE), (size_t)(length * (float)RATE),
                (double)tb_dsp_note_frequency(note), (double)RATE);
}

static float peak_at(float seconds, float length)
{
    return tb_dsp_peak(left + (size_t)(seconds * (float)RATE), (size_t)(length * (float)RATE));
}

TB_TEST(catalog, jazz_guitar_plays_a_melody_and_chords)
{
    tb_instrument_preset *const preset = from_catalog("jazz-guitar");
    phrase of = {.count = 0};
    strike(&of, 0.0f, 0.9f, 62.0f, 0.8f, TB_ARTICULATION_NORMAL);
    strike(&of, 1.0f, 0.1f, 65.0f, 0.8f, TB_ARTICULATION_NORMAL);
    strike(&of, 1.5f, 0.4f, 69.0f, 0.3f, TB_ARTICULATION_LEGATO);
    strike(&of, 2.0f, 1.4f, 50.0f, 0.6f, TB_ARTICULATION_NORMAL);
    strike(&of, 2.0f, 1.4f, 60.0f, 0.6f, TB_ARTICULATION_NORMAL);
    strike(&of, 2.0f, 1.4f, 65.0f, 0.6f, TB_ARTICULATION_NORMAL);
    strike(&of, 2.0f, 1.4f, 69.0f, 0.6f, TB_ARTICULATION_NORMAL);
    perform(preset, &of);
    TB_TEST_EXPECT_FLOAT(note_at(0.1f, 0.7f, 62.0f), >, 8.0f * note_at(0.1f, 0.7f, 63.0f));
    /* A short note is over before the next, but for the room. */
    TB_TEST_EXPECT_FLOAT(peak_at(1.35f, 0.1f), <, 0.15f * peak_at(1.0f, 0.1f));
    /* Every note of a chord sounds, and none that is not in it. */
    TB_TEST_EXPECT_FLOAT(note_at(2.1f, 1.0f, 50.0f), >, 8.0f * note_at(2.1f, 1.0f, 52.0f));
    TB_TEST_EXPECT_FLOAT(note_at(2.1f, 1.0f, 60.0f), >, 8.0f * note_at(2.1f, 1.0f, 58.7f));
    TB_TEST_EXPECT_FLOAT(note_at(2.1f, 1.0f, 65.0f), >, 8.0f * note_at(2.1f, 1.0f, 67.0f));
    TB_TEST_EXPECT_FLOAT(note_at(2.1f, 1.0f, 69.0f), >, 8.0f * note_at(2.1f, 1.0f, 71.0f));
    tb_instrument_preset_destroy(preset);
}

/* How much of a note's power is not in its own tone. */
static float grit(const tb_instrument_preset *preset, float note)
{
    phrase of = {.count = 0};
    strike(&of, 0.0f, 2.0f, note, 0.9f, TB_ARTICULATION_NORMAL);
    strike(&of, 0.0f, 2.0f, note + 7.0f, 0.9f, TB_ARTICULATION_NORMAL);
    perform(preset, &of);
    /* Two notes a fifth apart make a third an octave below only where something bends them. */
    return note_at(0.3f, 1.0f, note - 12.0f) /
           (note_at(0.3f, 1.0f, note) + note_at(0.3f, 1.0f, note + 7.0f));
}

TB_TEST(catalog, an_overdriven_guitar_is_clean_or_dirty_by_its_amplifier)
{
    tb_instrument_preset *const preset = from_catalog("overdriven-guitar");
    set_value(preset, "amp.gain", 0.0f);
    const float clean = grit(preset, 52.0f);
    set_value(preset, "amp.gain", 0.35f);
    const float light = grit(preset, 52.0f);
    set_value(preset, "amp.gain", 0.9f);
    const float heavy = grit(preset, 52.0f);
    TB_TEST_EXPECT_FLOAT(light, >, 1.5f * clean);
    /* The harder it is driven, the more alike the loud and the soft of a note are. */
    const float held_of_heavy = peak_at(1.8f, 0.1f) / peak_at(0.1f, 0.1f);
    TB_TEST_EXPECT_FLOAT(heavy, >, 1.5f * clean);
    set_value(preset, "amp.gain", 0.0f);
    (void)grit(preset, 52.0f);
    TB_TEST_EXPECT_FLOAT(held_of_heavy, >, 1.5f * peak_at(1.8f, 0.1f) / peak_at(0.1f, 0.1f));
    /* A palm on the strings is heard through it. */
    phrase of = {.count = 0};
    strike(&of, 0.0f, 0.4f, 40.0f, 1.0f, TB_ARTICULATION_MUTE);
    strike(&of, 1.0f, 0.4f, 40.0f, 1.0f, TB_ARTICULATION_NORMAL);
    set_value(preset, "amp.gain", 0.35f);
    perform(preset, &of);
    TB_TEST_EXPECT_FLOAT(peak_at(0.3f, 0.1f), <, 0.5f * peak_at(1.3f, 0.1f));
    tb_instrument_preset_destroy(preset);
}

TB_TEST(catalog, a_lead_guitar_sings_and_bends)
{
    tb_instrument_preset *const preset = from_catalog("lead-guitar");
    phrase of = {.count = 0};
    strike(&of, 0.0f, 0.6f, 64.0f, 0.9f, TB_ARTICULATION_NORMAL);
    strike(&of, 0.5f, 0.6f, 67.0f, 0.9f, TB_ARTICULATION_LEGATO);
    strike(&of, 1.0f, 2.0f, 69.0f, 0.9f, TB_ARTICULATION_SLIDE);
    for (size_t step = 0; step <= 40; step++)
    {
        control(&of, 1.5f + 0.005f * (float)step, TB_MUSIC_BEND, 2.0f * (float)step / 40.0f);
    }
    control(&of, 2.2f, TB_MUSIC_MODULATION, 1.0f);
    perform(preset, &of);
    TB_TEST_EXPECT_FLOAT(note_at(1.15f, 0.3f, 69.0f), >, 4.0f * note_at(1.15f, 0.3f, 71.0f));
    TB_TEST_EXPECT_FLOAT(note_at(1.8f, 0.35f, 71.0f), >, 4.0f * note_at(1.8f, 0.35f, 69.0f));
    /* It does not die while it is held, and it does once it is let go, echoes and all. */
    TB_TEST_EXPECT_FLOAT(peak_at(2.8f, 0.2f), >, 0.5f * peak_at(1.1f, 0.2f));
    TB_TEST_EXPECT_FLOAT(peak_at(3.9f, 0.1f), <, 0.2f * peak_at(2.8f, 0.2f));
    tb_instrument_preset_destroy(preset);
}

TB_TEST(catalog, a_bass_walks_with_every_note_apart)
{
    static const float line[] = {33.0f, 36.0f, 40.0f, 42.0f, 43.0f, 42.0f, 40.0f, 35.0f};
    tb_instrument_preset *const preset = from_catalog("bass-guitar");
    phrase of = {.count = 0};
    for (size_t index = 0; index < 8; index++)
    {
        strike(&of, 0.5f * (float)index, 0.42f, line[index], index % 2 == 0 ? 0.9f : 0.6f,
               index == 5 ? TB_ARTICULATION_GHOST : TB_ARTICULATION_NORMAL);
    }
    perform(preset, &of);
    for (size_t index = 0; index < 8; index++)
    {
        const float at = 0.5f * (float)index;
        TB_TEST_CONTEXT("note %zu", index);
        if (index == 5)
        {
            TB_TEST_EXPECT_FLOAT(peak_at(at + 0.2f, 0.1f), <, 0.1f * peak_at(at - 0.3f, 0.1f));
            continue;
        }
        const float there = note_at(at + 0.05f, 0.35f, line[index]);
        TB_TEST_EXPECT_FLOAT(there, >, 0.02f);
        TB_TEST_EXPECT_FLOAT(there, >, 4.0f * note_at(at + 0.05f, 0.35f, line[index] + 5.0f));
        TB_TEST_EXPECT_FLOAT(peak_at(at + 0.47f, 0.02f), <, 0.5f * peak_at(at + 0.05f, 0.1f));
    }
    tb_instrument_preset_destroy(preset);
}

TB_TEST(catalog, drums_swing_together_and_a_closed_hat_chokes_an_open_one)
{
    tb_instrument_preset *const preset = from_catalog("jazz-drums");
    phrase of = {.count = 0};
    for (size_t beat = 0; beat < 7; beat++)
    {
        const float at = 0.5f * (float)beat;
        strike(&of, at, 0.1f, 51.0f, 0.8f, TB_ARTICULATION_NORMAL);
        if (beat % 2 == 1)
        {
            strike(&of, at + 0.333f, 0.1f, 51.0f, 0.5f, TB_ARTICULATION_NORMAL);
            strike(&of, at, 0.1f, 44.0f, 0.8f, TB_ARTICULATION_NORMAL);
            strike(&of, at + 0.333f, 0.1f, 38.0f, 0.3f, TB_ARTICULATION_GHOST);
        }
        strike(&of, at, 0.1f, 36.0f, 0.4f, TB_ARTICULATION_NORMAL);
    }
    strike(&of, 3.0f, 0.1f, 49.0f, 0.9f, TB_ARTICULATION_NORMAL);
    perform(preset, &of);
    TB_TEST_EXPECT_FLOAT(peak_at(0.0f, 3.5f), >, 0.1f);
    /* A hat alone, open, and then closed. */
    for (size_t closed = 0; closed < 2; closed++)
    {
        static float rings[2];
        phrase hat = {.count = 0};
        strike(&hat, 0.0f, 0.1f, 46.0f, 1.0f, TB_ARTICULATION_NORMAL);
        if (closed == 1)
        {
            strike(&hat, 0.1f, 0.1f, 42.0f, 0.02f, TB_ARTICULATION_NORMAL);
        }
        set_value(preset, "room.bypass", 1.0f);
        perform(preset, &hat);
        rings[closed] = peak_at(0.2f, 0.1f);
        TB_TEST_EXPECT_FLOAT(rings[closed], <, closed == 1 ? 0.3f * rings[0] : 1.0f);
    }
    tb_instrument_preset_destroy(preset);
}

TB_TEST(catalog, every_drum_kit_has_its_pieces)
{
    static const struct
    {
        const char *name;
        float notes[16];
    } kits[] = {
        {"jazz-drums", {36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 49, 50, 51, 53}},
        {"c64-drums", {36, 38, 41, 42, 45, 46, 49, 51}},
        {"gameboy-drums", {36, 38, 41, 42, 45, 46, 49, 51}},
        {"nes-drums", {36, 38, 41, 42, 45, 46, 49, 51}},
        {"genesis-drums", {36, 38, 41, 42, 45, 46, 49, 51}},
        {"snes-drums", {36, 38, 42, 46}},
    };
    for (size_t kit = 0; kit < TB_TEST_COUNT_OF(kits); kit++)
    {
        tb_instrument_preset *const preset = from_catalog(kits[kit].name);
        for (size_t piece = 0; piece < 16 && kits[kit].notes[piece] > 0.0f; piece++)
        {
            TB_TEST_CONTEXT("%s, note %.0f", kits[kit].name, (double)kits[kit].notes[piece]);
            play(preset, (float)RATE, kits[kit].notes[piece], 10, 12000, 512, left);
            TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, 12000), >, 0.03f);
        }
        tb_instrument_preset_destroy(preset);
    }
}

TB_TEST(catalog, a_fusion_lead_moves_from_note_to_note_without_a_break)
{
    static const float melody[] = {69.0f, 71.0f, 74.0f, 78.0f, 76.0f, 73.0f};
    tb_instrument_preset *const preset = from_catalog("fusion-lead");
    phrase of = {.count = 0};
    for (size_t index = 0; index < 6; index++)
    {
        strike(&of, 0.5f * (float)index, 0.55f, melody[index], 0.8f, TB_ARTICULATION_LEGATO);
    }
    control(&of, 1.6f, TB_MUSIC_EXPRESSION, 0.5f);
    control(&of, 2.1f, TB_MUSIC_EXPRESSION, 1.0f);
    set_value(preset, "echo.bypass", 1.0f);
    perform(preset, &of);
    for (size_t index = 0; index < 6; index++)
    {
        const float at = 0.5f * (float)index;
        TB_TEST_CONTEXT("note %zu", index);
        TB_TEST_EXPECT_FLOAT(note_at(at + 0.2f, 0.28f, melody[index]), >,
                             3.0f * note_at(at + 0.2f, 0.28f, melody[index] - 1.5f));
        /* Joined to the next. */
        TB_TEST_EXPECT_FLOAT(peak_at(at + 0.49f, 0.03f), >, 0.3f * peak_at(at + 0.3f, 0.1f));
    }
    tb_instrument_preset_destroy(preset);
}
