/* The effects that are part of a preset: what is written and read of them, and that an instrument
 * plays them, moves them, replaces them and lets them ring. */
#include "badger/instrument.h"

#include "badger/dsp.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"

#include <math.h>
#include <string.h>

#define RATE 48000
#define SECOND ((size_t)RATE)

static float left[3 * RATE];
static float right[3 * RATE];
static float left_again[3 * RATE];
static float right_again[3 * RATE];

static size_t number_of(const tb_instrument_preset *preset, const char *name)
{
    const size_t index = tb_instrument_preset_find(preset, name);
    TB_TEST_REQUIRE(index < tb_instrument_preset_parameter_count(preset));
    return index;
}

static void set_value(tb_instrument_preset *preset, const char *name, float value)
{
    tb_instrument_preset_set(preset, number_of(preset, name), value);
}

static float value_of(const tb_instrument_preset *preset, const char *name)
{
    return tb_instrument_preset_get(preset, number_of(preset, name));
}

/* A guitar's order: strings of some kind, an amplifier, its speaker and echoes. */
static tb_instrument_preset *chain(tb_instrument_types *types)
{
    tb_instrument_preset *preset = NULL;
    TB_TEST_REQUIRE(tb_instrument_preset_create(types, "subtractive", NULL, &preset) ==
                    TB_INSTRUMENT_OK);
    TB_TEST_REQUIRE(tb_instrument_preset_add_effect(preset, types, "amplifier", "amp") ==
                    TB_INSTRUMENT_OK);
    TB_TEST_REQUIRE(tb_instrument_preset_add_effect(preset, types, "cabinet", NULL) ==
                    TB_INSTRUMENT_OK);
    TB_TEST_REQUIRE(tb_instrument_preset_add_effect(preset, types, "delay", "echo") ==
                    TB_INSTRUMENT_OK);
    set_value(preset, "echo.time", 0.25f);
    return preset;
}

static tb_instrument *instrument_of(const tb_instrument_preset *preset)
{
    tb_instrument *instrument = NULL;
    TB_TEST_REQUIRE(tb_instrument_create(preset, (float)RATE, NULL, &instrument) ==
                    TB_INSTRUMENT_OK);
    return instrument;
}

static tb_instrument_status status_of(const tb_instrument *instrument)
{
    tb_instrument_status status = TB_ZERO;
    tb_instrument_get_status(instrument, &status);
    return status;
}

/* A short note, and some frames after it, in blocks of a size. */
static void play(tb_instrument *instrument, float *to_left, float *to_right, size_t frames,
                 size_t block)
{
    const tb_music_event events[] = {tb_music_note_on(0, 1, 45.0f, 0.9f),
                                     tb_music_note_off(5000, 1)};
    size_t next = 0;
    for (size_t at = 0; at < frames; at += block)
    {
        tb_music_event here[2] = {TB_ZERO};
        size_t count = 0;
        while (next < 2 && events[next].frame < at + block)
        {
            here[count] = events[next];
            here[count].frame = (uint32_t)(events[next].frame - at);
            count++;
            next++;
        }
        tb_instrument_render(instrument, here, count, to_left + at, to_right + at,
                             block < frames - at ? block : frames - at);
    }
}

TB_TEST(instrument_effect, one_is_found_by_its_name)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *const preset = chain(types);
    const char *name = NULL;
    TB_TEST_EXPECT_UINT(tb_instrument_preset_effects(preset), ==, 3);
    TB_TEST_EXPECT(tb_instrument_preset_effect(preset, 0, &name) == tb_effect_type_amplifier());
    TB_TEST_EXPECT_STRING(name, ==, "amp");
    TB_TEST_EXPECT(tb_instrument_preset_effect(preset, 1, NULL) == tb_effect_type_cabinet());
    TB_TEST_EXPECT_STRING(
        tb_instrument_preset_parameter(preset, number_of(preset, "cabinet.size"), &name)->name, ==,
        "size");
    TB_TEST_EXPECT_STRING(name, ==, "cabinet");
    TB_TEST_EXPECT_STRING(
        tb_instrument_preset_parameter(preset, number_of(preset, "cutoff"), &name)->name, ==,
        "cutoff");
    TB_TEST_EXPECT_STRING(name, ==, "");
    TB_TEST_EXPECT(tb_instrument_preset_add_effect(preset, types, "delay", "amp") ==
                   TB_INSTRUMENT_DUPLICATE);
    TB_TEST_EXPECT(tb_instrument_preset_add_effect(preset, types, "none", NULL) ==
                   TB_INSTRUMENT_NOT_FOUND);
    TB_TEST_EXPECT(tb_instrument_preset_add_effect(preset, types, "delay", "No") ==
                   TB_INSTRUMENT_INVALID);
    TB_TEST_EXPECT(tb_instrument_preset_add_layer(preset, types, "subtractive", "amp", NULL) ==
                   TB_INSTRUMENT_DUPLICATE);
    static const char *const names[] = {"a", "b", "c", "d", "e", "f", "g",
                                        "h", "i", "j", "k", "l", "m"};
    for (size_t index = 0; index < 13; index++)
    {
        TB_TEST_REQUIRE(tb_instrument_preset_add_effect(preset, types, "gate", names[index]) ==
                        TB_INSTRUMENT_OK);
    }
    TB_TEST_EXPECT(tb_instrument_preset_add_effect(preset, types, "gate", "n") ==
                   TB_INSTRUMENT_TOO_LARGE);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_effect, one_is_replaced_and_taken_out)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *const preset = chain(types);
    /* A layer added last has its numbers after the effects', and moves with them. */
    TB_TEST_REQUIRE(tb_instrument_preset_add_layer(preset, types, "subtractive", "low", NULL) ==
                    TB_INSTRUMENT_OK);
    set_value(preset, "low.cutoff", 321.0f);
    set_value(preset, "cutoff", 654.0f);
    set_value(preset, "cabinet.size", 0.75f);
    TB_TEST_EXPECT(tb_instrument_preset_replace_effect(preset, types, 0, "none") ==
                   TB_INSTRUMENT_NOT_FOUND);
    TB_TEST_EXPECT(tb_instrument_preset_replace_effect(preset, types, 0, "distortion") ==
                   TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(value_of(preset, "amp.drive") == 12.0f);
    TB_TEST_EXPECT(value_of(preset, "cabinet.size") == 0.75f);
    TB_TEST_EXPECT(value_of(preset, "echo.time") == 0.25f);
    TB_TEST_EXPECT(value_of(preset, "low.cutoff") == 321.0f);
    /* A longer table than the one before it. */
    TB_TEST_EXPECT(tb_instrument_preset_replace_effect(preset, types, 0, "equalizer") ==
                   TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(value_of(preset, "echo.time") == 0.25f);
    tb_instrument_preset *const copy = tb_instrument_preset_duplicate(preset, NULL);
    tb_instrument_preset_remove_effect(preset, 0);
    TB_TEST_EXPECT_UINT(tb_instrument_preset_effects(preset), ==, 2);
    TB_TEST_EXPECT_UINT(tb_instrument_preset_find(preset, "amp.low_cut"), ==,
                        tb_instrument_preset_parameter_count(preset));
    const tb_instrument_preset *const both[] = {preset, copy};
    for (size_t index = 0; index < 2; index++)
    {
        TB_TEST_EXPECT(value_of(both[index], "cabinet.size") == 0.75f);
        TB_TEST_EXPECT(value_of(both[index], "echo.time") == 0.25f);
        TB_TEST_EXPECT(value_of(both[index], "low.cutoff") == 321.0f);
        TB_TEST_EXPECT(value_of(both[index], "cutoff") == 654.0f);
    }
    tb_instrument_preset_destroy(copy);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_effect, both_forms_keep_them)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *const preset = chain(types);
    set_value(preset, "amp.gain", 0.9f);
    set_value(preset, "echo.bypass", 1.0f);
    for (size_t form = 0; form < 2; form++)
    {
        tb_stream sink = TB_ZERO;
        tb_instrument_preset *again = NULL;
        size_t length = 0;
        tb_stream_open_buffer(NULL, &sink);
        TB_TEST_REQUIRE((form == 0 ? tb_instrument_preset_save(preset, &sink)
                                   : tb_instrument_preset_cook(preset, &sink)) == TB_INSTRUMENT_OK);
        const void *const bytes = tb_stream_buffer_bytes(&sink, &length);
        TB_TEST_REQUIRE(tb_instrument_preset_load(types, bytes, length, NULL, &again, NULL) ==
                        TB_INSTRUMENT_OK);
        TB_TEST_REQUIRE(tb_instrument_preset_parameter_count(again) ==
                        tb_instrument_preset_parameter_count(preset));
        for (size_t index = 0; index < tb_instrument_preset_parameter_count(preset); index++)
        {
            TB_TEST_EXPECT(tb_instrument_preset_get(again, index) ==
                           tb_instrument_preset_get(preset, index));
        }
        tb_instrument_preset_destroy(again);
        if (form == 1)
        {
            /* Cut anywhere, it is refused. */
            for (size_t cut = 0; cut < length; cut++)
            {
                TB_TEST_EXPECT(tb_instrument_preset_load(types, bytes, cut, NULL, &again, NULL) !=
                               TB_INSTRUMENT_OK);
            }
            tb_sound_file_error error = TB_ZERO;
            TB_TEST_REQUIRE(tb_effect_types_remove(tb_instrument_types_effects(types), "cabinet") ==
                            TB_EFFECT_OK);
            TB_TEST_EXPECT(tb_instrument_preset_load(types, bytes, length, NULL, &again, &error) ==
                           TB_INSTRUMENT_NOT_FOUND);
            TB_TEST_EXPECT_STRING(error.where, ==, "effects[1]");
        }
        tb_stream_close(&sink);
    }
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_effect, one_rings_after_the_notes_and_then_rests)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *const preset = chain(types);
    set_value(preset, "release", 0.01f);
    tb_instrument *const instrument = instrument_of(preset);
    TB_TEST_EXPECT(status_of(instrument).silent);
    TB_TEST_EXPECT_UINT(tb_instrument_latency(instrument), >, 0);
    play(instrument, left, right, 3 * SECOND, 256);
    /* The echo of a note that ended long before, a quarter of a second after it. */
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + 8000, 3000), <, 0.001f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + 12500, 4000), >, 0.01f);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 0);
    TB_TEST_EXPECT(!status_of(instrument).silent);
    for (size_t second = 0; second < 8 && !status_of(instrument).silent; second++)
    {
        tb_instrument_render(instrument, NULL, 0, left, right, SECOND);
    }
    TB_TEST_EXPECT(status_of(instrument).silent);
    tb_instrument_render(instrument, NULL, 0, left, right, SECOND);
    TB_TEST_EXPECT(tb_dsp_peak(left, SECOND) == 0.0f);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_effect, the_size_of_blocks_changes_no_sample)
{
    static const size_t blocks[] = {1, 33, 480};
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *const preset = chain(types);
    tb_instrument *const instrument = instrument_of(preset);
    play(instrument, left, right, 30000, 30000);
    for (size_t index = 0; index < 3; index++)
    {
        /* And a reset forgets what was ringing. */
        tb_instrument_reset(instrument);
        play(instrument, left_again, right_again, 30000, blocks[index]);
        TB_TEST_EXPECT_BYTES(left_again, left, 30000 * sizeof(float));
        TB_TEST_EXPECT_BYTES(right_again, right, 30000 * sizeof(float));
    }
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

static float rms(const float *samples, size_t frames)
{
    return sqrtf(tb_dsp_dot(samples, samples, frames) / (float)frames);
}

/* The greatest step from a frame to the next. */
static float steepest(const float *samples, size_t frames)
{
    float most = 0.0f;
    for (size_t frame = 1; frame < frames; frame++)
    {
        const float step = fabsf(samples[frame] - samples[frame - 1]);
        most = step > most ? step : most;
    }
    return most;
}

TB_TEST(instrument_effect, one_moves_and_is_bypassed_while_it_plays)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *preset = NULL;
    TB_TEST_REQUIRE(tb_instrument_preset_create(types, "subtractive", NULL, &preset) ==
                    TB_INSTRUMENT_OK);
    TB_TEST_REQUIRE(tb_instrument_preset_add_effect(preset, types, "filter", "wah") ==
                    TB_INSTRUMENT_OK);
    set_value(preset, "wah.cutoff", 60.0f);
    set_value(preset, "sustain", 1.0f);
    tb_instrument *const instrument = instrument_of(preset);
    const tb_music_event struck = tb_music_note_on(0, 1, 69.0f, 1.0f);
    tb_instrument_render(instrument, &struck, 1, left, right, SECOND);
    const float closed = rms(left + SECOND / 2, SECOND / 2);
    TB_TEST_REQUIRE(tb_instrument_set(instrument, number_of(preset, "wah.bypass"), 1.0f));
    tb_instrument_render(instrument, NULL, 0, left, right, SECOND);
    const float open = rms(left + SECOND / 2, SECOND / 2);
    TB_TEST_EXPECT_FLOAT(open, >, 10.0f * closed);
    TB_TEST_EXPECT_FLOAT(steepest(left, 2000), <=, steepest(left + SECOND / 2, 2000) * 1.1f);
    TB_TEST_REQUIRE(tb_instrument_set(instrument, number_of(preset, "wah.cutoff"), 20000.0f));
    TB_TEST_REQUIRE(tb_instrument_set(instrument, number_of(preset, "wah.bypass"), 0.0f));
    tb_instrument_render(instrument, NULL, 0, left, right, SECOND);
    TB_TEST_EXPECT_FLOAT_NEAR(rms(left + SECOND / 2, SECOND / 2), open, 0.1f * open);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument_effect, another_amplifier_is_put_in_while_a_note_rings)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *const preset = chain(types);
    tb_instrument *const instrument = instrument_of(preset);
    const tb_music_event struck = tb_music_note_on(0, 1, 45.0f, 1.0f);
    const size_t before = tb_memory_allocations_made();
    tb_instrument_render(instrument, &struck, 1, left, right, SECOND / 4);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, before);
    /* Only a value: the same voices and the same effects go on. */
    set_value(preset, "amp.gain", 0.8f);
    TB_TEST_REQUIRE(tb_instrument_replace(instrument, preset) == TB_INSTRUMENT_OK);
    tb_instrument_render(instrument, NULL, 0, left, right, 256);
    TB_TEST_EXPECT(status_of(instrument).settled);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, >, 0);
    /* Another type: what sounds rings out through what it was played with. */
    TB_TEST_REQUIRE(tb_instrument_preset_replace_effect(preset, types, 0, "distortion") ==
                    TB_INSTRUMENT_OK);
    TB_TEST_REQUIRE(tb_instrument_replace(instrument, preset) == TB_INSTRUMENT_OK);
    tb_instrument_render(instrument, NULL, 0, left, right, 256);
    TB_TEST_EXPECT(!status_of(instrument).settled);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, 256), >, 0.0f);
    /* A third cuts the first short in a few milliseconds, echoes and all. */
    tb_instrument_preset_remove_effect(preset, 0);
    TB_TEST_REQUIRE(tb_instrument_replace(instrument, preset) == TB_INSTRUMENT_OK);
    for (size_t block = 0; block < 8; block++)
    {
        tb_instrument_render(instrument, NULL, 0, left, right, 256);
        TB_TEST_REQUIRE(tb_instrument_replace(instrument, preset) != TB_INSTRUMENT_INVALID);
    }
    TB_TEST_EXPECT(tb_dsp_peak(left, 256) < 2.0f);
    for (size_t block = 0; block < 8 && !status_of(instrument).settled; block++)
    {
        tb_instrument_render(instrument, NULL, 0, left, right, SECOND);
    }
    TB_TEST_EXPECT(status_of(instrument).settled);
    TB_TEST_EXPECT_UINT(tb_instrument_latency(instrument), ==, 0);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}
