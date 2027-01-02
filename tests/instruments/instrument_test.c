/* badger/instrument.h: what plays a preset. Notes are heard through the engine's subtractive type,
 * and where what matters is what a type is told, through a type of this test that writes it down.
 */
#include "badger/instrument.h"

#include "../support/counting_allocator.h"
#include "badger/dsp.h"
#include "badger/memory.h"
#include "badger/test.h"
#include "badger/thread.h"

#include <math.h>
#include <string.h>

#define RATE 48000
#define SECOND ((size_t)RATE)

static float left[2 * RATE];
static float right[2 * RATE];
static float left_again[2 * RATE];
static float right_again[2 * RATE];

/* ---------------------------------------------------------------------------
 * A type that writes down what it is told. It sounds 0.5 until it is let go, and its frequency and
 * the value of its one parameter are kept.
 * ------------------------------------------------------------------------- */

typedef struct probe_log
{
    size_t starts;
    size_t releases;
    float last_note;
    float last_velocity;
    float last_pitch;
    float last_value;
    uint32_t last_seed;
    float sample_roots; /* Of all the recordings it is given, added up. */
    tb_articulation last_articulation;
} probe_log;

static probe_log probed;

typedef struct probe_voice
{
    bool released;
} probe_voice;

static const tb_sound_parameter probe_parameters[] = {
    {.name = "amount", .maximum = 1.0f, .normal = 0.5f},
    {.name = "steps", .unit = TB_SOUND_UNIT_COUNT, .maximum = 9.0f, .normal = 1.0f},
    {.name = "bad", .unit = TB_SOUND_UNIT_SWITCH, .maximum = 1.0f},
};

static void probe_start(const tb_voice *voice)
{
    probed.starts++;
    probed.last_note = voice->note;
    probed.last_velocity = voice->velocity;
    probed.last_seed = voice->seed;
    probed.last_articulation = voice->articulation;
    probed.sample_roots = 0.0f;
    for (size_t index = 0; index < voice->sample_count; index++)
    {
        probed.sample_roots += voice->samples[index].root + voice->samples[index].samples[0];
    }
}

static void probe_release(const tb_voice *voice)
{
    ((probe_voice *)voice->state)->released = true;
    probed.releases++;
}

static bool probe_render(const tb_voice *voice)
{
    const probe_voice *const state = (const probe_voice *)voice->state;
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        voice->samples_out[frame] = state->released ? 0.0f : 0.5f;
        if (voice->parameters[2] > 0.5f)
        {
            voice->samples_out[frame] = NAN;
        }
    }
    probed.last_pitch = voice->pitch[voice->frames - 1];
    probed.last_value = voice->parameters[0];
    return !state->released;
}

static const tb_instrument_type probe = {
    .name = "probe",
    .label = "Probe",
    .version = 1,
    .parameters = probe_parameters,
    .parameter_count = 3,
    .voice_size = sizeof(probe_voice),
    .start = probe_start,
    .release = probe_release,
    .render = probe_render,
};

static tb_instrument_preset *preset_of(const tb_instrument_type *extra, const char *type)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *preset = NULL;
    if (extra != NULL)
    {
        TB_TEST_REQUIRE(tb_instrument_types_add(types, extra) == TB_INSTRUMENT_OK);
    }
    TB_TEST_REQUIRE(tb_instrument_preset_create(types, type, NULL, &preset) == TB_INSTRUMENT_OK);
    tb_instrument_types_destroy(types);
    return preset;
}

static void set_value(tb_instrument_preset *preset, const char *name, float value)
{
    const size_t index = tb_instrument_preset_find(preset, name);
    TB_TEST_REQUIRE(index < tb_instrument_preset_parameter_count(preset));
    tb_instrument_preset_set(preset, index, value);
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

static void play(tb_instrument *instrument, tb_music_event event, size_t frames)
{
    tb_instrument_render(instrument, &event, 1, left, right, frames);
}

static size_t rising_crossings(const float *samples, size_t count)
{
    size_t crossings = 0;
    for (size_t frame = 1; frame < count; frame++)
    {
        crossings += samples[frame - 1] < 0.0f && samples[frame] >= 0.0f ? 1u : 0u;
    }
    return crossings;
}

static float largest_step(const float *samples, size_t count)
{
    float largest = 0.0f;
    for (size_t frame = 1; frame < count; frame++)
    {
        const float step = fabsf(samples[frame] - samples[frame - 1]);
        largest = step > largest ? step : largest;
    }
    return largest;
}

/* A sine with nothing done to it. */
static tb_instrument_preset *plain_sine(void)
{
    tb_instrument_preset *const preset = preset_of(NULL, "subtractive");
    set_value(preset, "wave_1", 0.0f);
    set_value(preset, "cutoff", 20000.0f);
    set_value(preset, "filter_amount", 0.0f);
    set_value(preset, "sustain", 1.0f);
    return preset;
}

TB_TEST(instrument, a_note_sounds_at_its_pitch_and_ends)
{
    tb_instrument_preset *const preset = plain_sine();
    tb_instrument *const instrument = instrument_of(preset);
    play(instrument, tb_music_note_on(0, 1, 69.0f, 1.0f), SECOND);
    const size_t crossings = rising_crossings(left, SECOND);
    TB_TEST_EXPECT(crossings >= 439 && crossings <= 441);
    TB_TEST_EXPECT(tb_dsp_peak(left, SECOND) > 0.1f);
    TB_TEST_EXPECT(memcmp(left, right, sizeof(float) * SECOND) == 0);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 1);
    play(instrument, tb_music_note_off(0, 1), SECOND);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 0);
    TB_TEST_EXPECT(tb_dsp_peak(left + SECOND / 2, SECOND / 2) == 0.0f);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

/* A busy passage: chords, bends, the wheel, the pedal, a sweep of the filter. */
static size_t passage(tb_music_event *events)
{
    size_t count = 0;
    for (uint32_t step = 0; step < 20; step++)
    {
        const uint32_t frame = step * 1777u;
        events[count] = tb_music_note_on(frame, step + 1, 40.0f + (float)(step * 7 % 36),
                                         0.3f + 0.03f * (float)step);
        count++;
        events[count] = tb_music_parameter(frame + 100, 0, -3.0f - (float)step);
        count++;
        events[count] = tb_music_control(frame + 333, TB_MUSIC_BEND, (float)(step % 3));
        count++;
        events[count] = tb_music_control(frame + 777, TB_MUSIC_MODULATION, (float)(step % 2));
        count++;
        events[count] = tb_music_control(frame + 1000, TB_MUSIC_SUSTAIN, (float)(step % 4 == 1));
        count++;
        events[count] = tb_music_note_off(frame + 1500, step + 1);
        count++;
    }
    return count;
}

static void render_in_blocks(tb_instrument *instrument, const tb_music_event *events, size_t count,
                             size_t block, float *to_left, float *to_right, size_t frames)
{
    size_t next = 0;
    for (size_t at = 0; at < frames; at += block)
    {
        tb_music_event now[130] = {{TB_MUSIC_NOTE_ON}};
        size_t taken = 0;
        const size_t size = block < frames - at ? block : frames - at;
        while (next < count && events[next].frame < at + size)
        {
            now[taken] = events[next];
            now[taken].frame -= (uint32_t)at;
            taken++;
            next++;
        }
        tb_instrument_render(instrument, now, taken, to_left + at, to_right + at, size);
    }
}

TB_TEST(instrument, the_size_of_blocks_changes_no_sample)
{
    static const size_t blocks[] = {1, 7, 32, 63, 256, 479, 4096};
    tb_music_event events[130] = {{TB_MUSIC_NOTE_ON}};
    const size_t count = passage(events);
    const size_t frames = 20 * 1777 + 4000;
    tb_instrument_preset *const preset = preset_of(NULL, "subtractive");
    set_value(preset, "voices", 4.0f);
    set_value(preset, "unison", 3.0f);
    set_value(preset, "noise_level", 0.2f);
    set_value(preset, "wave_1", 3.0f);
    set_value(preset, "lfo_duty", 0.5f);
    set_value(preset, "lfo_filter", 1.0f);
    set_value(preset, "lfo_wave", 5.0f);
    set_value(preset, "lfo_rate", 20.0f);
    set_value(preset, "drive", 0.4f);
    tb_instrument *const whole = instrument_of(preset);
    tb_instrument_render(whole, events, count, left, right, frames);
    TB_TEST_EXPECT(status_of(whole).stolen > 0);
    for (size_t index = 0; index < sizeof(blocks) / sizeof(blocks[0]); index++)
    {
        tb_instrument *const parts = instrument_of(preset);
        render_in_blocks(parts, events, count, blocks[index], left_again, right_again, frames);
        TB_TEST_EXPECT(memcmp(left, left_again, frames * sizeof(float)) == 0);
        TB_TEST_EXPECT(memcmp(right, right_again, frames * sizeof(float)) == 0);
        tb_instrument_destroy(parts);
    }
    tb_instrument_destroy(whole);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, after_a_reset_it_is_as_new)
{
    tb_music_event events[130] = {{TB_MUSIC_NOTE_ON}};
    const size_t count = passage(events);
    tb_instrument_preset *const preset = preset_of(NULL, "subtractive");
    set_value(preset, "noise_level", 0.3f);
    tb_instrument *const instrument = instrument_of(preset);
    /* The passage moves the volume, which a reset keeps: put where the next passage ends too. */
    tb_instrument_render(instrument, events, count, left, right, SECOND);
    tb_instrument_reset(instrument);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 0);
    tb_instrument_render(instrument, events, count, left, right, SECOND);
    tb_instrument_reset(instrument);
    tb_instrument_render(instrument, events, count, left_again, right_again, SECOND);
    TB_TEST_EXPECT(memcmp(left, left_again, SECOND * sizeof(float)) == 0);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, a_note_without_room_takes_the_place_of_the_least_missed)
{
    tb_instrument_preset *const preset = plain_sine();
    set_value(preset, "voices", 3.0f);
    set_value(preset, "release", 1.0f);
    set_value(preset, "attack", 0.02f);
    tb_instrument *const instrument = instrument_of(preset);
    for (uint32_t index = 0; index < 3; index++)
    {
        play(instrument, tb_music_note_on(0, index + 1, 60.0f + (float)index, 1.0f), 3000);
    }
    /* The second is let go, so it goes first though the first is older. */
    play(instrument, tb_music_note_off(0, 2), 3000);
    play(instrument, tb_music_note_on(100, 4, 72.0f, 1.0f), 3000);
    /* Nothing jumps: the steepest of four sines at once is under 0.06 a frame. */
    TB_TEST_EXPECT(largest_step(left, 3000) < 0.06f);
    TB_TEST_EXPECT_UINT(status_of(instrument).stolen, ==, 1);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 3);
    /* The first and the third still sound: both can be let go. */
    play(instrument, tb_music_note_off(0, 1), SECOND + 4000);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 2);
    play(instrument, tb_music_note_off(0, 3), SECOND + 4000);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 1);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, one_note_at_a_time_strikes_or_moves)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    set_value(preset, "mode", 1.0f);
    probed = TB_LITERAL(probe_log){0};
    tb_instrument *instrument = instrument_of(preset);
    play(instrument, tb_music_note_on(0, 1, 60.0f, 1.0f), 1000);
    play(instrument, tb_music_note_on(0, 2, 64.0f, 1.0f), 1000);
    TB_TEST_EXPECT_UINT(probed.starts, ==, 2);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 1);
    /* The key under it is still down. */
    play(instrument, tb_music_note_off(0, 2), 1000);
    TB_TEST_EXPECT_UINT(probed.starts, ==, 3);
    TB_TEST_EXPECT(probed.last_note == 60.0f);
    play(instrument, tb_music_note_off(0, 1), 1000);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 0);
    tb_instrument_destroy(instrument);

    set_value(preset, "mode", 2.0f);
    set_value(preset, "glide", 0.1f);
    probed = TB_LITERAL(probe_log){0};
    instrument = instrument_of(preset);
    play(instrument, tb_music_note_on(0, 1, 57.0f, 1.0f), 1000);
    play(instrument, tb_music_note_on(0, 2, 69.0f, 1.0f), 2400);
    TB_TEST_EXPECT_UINT(probed.starts, ==, 1);
    /* Half the time is half the way. */
    TB_TEST_EXPECT(fabsf(probed.last_pitch - 311.1f) < 0.5f);
    play(instrument, tb_music_note_off(0, 2), 4800);
    TB_TEST_EXPECT(fabsf(probed.last_pitch - 220.0f) < 0.1f);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 0);
    play(instrument, tb_music_note_off(0, 1), 10);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 1);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, a_slide_reaches_a_note_from_the_one_before)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    tb_instrument *const instrument = instrument_of(preset);
    tb_music_event slide = tb_music_note_on(0, 2, 69.0f, 1.0f);
    slide.articulation = TB_ARTICULATION_SLIDE;
    probed = TB_LITERAL(probe_log){0};
    play(instrument, tb_music_note_on(0, 1, 57.0f, 1.0f), 100);
    play(instrument, slide, 100);
    TB_TEST_EXPECT_UINT(probed.starts, ==, 1);
    TB_TEST_EXPECT(probed.last_pitch > 220.0f && probed.last_pitch < 240.0f);
    play(instrument, tb_music_note_off(8000, 2), 8000);
    TB_TEST_EXPECT(fabsf(probed.last_pitch - 440.0f) < 0.1f);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 1);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

/* What a player does on arriving at a place: everything as a player's hands rest. */
TB_TEST(instrument, controls_and_parameters_go_back_to_rest)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    tb_instrument *const instrument = instrument_of(preset);
    probed = TB_LITERAL(probe_log){0};
    play(instrument, tb_music_note_on(0, 1, 57.0f, 1.0f), 100);
    play(instrument, tb_music_control(0, TB_MUSIC_BEND, 12.0f), 4800);
    TB_TEST_EXPECT(fabsf(probed.last_pitch - 440.0f) < 0.1f);
    play(instrument, tb_music_control(0, TB_MUSIC_RESET_CONTROLS, 0.0f), 4800);
    TB_TEST_EXPECT(fabsf(probed.last_pitch - 220.0f) < 0.1f);
    play(instrument, tb_music_control(0, TB_MUSIC_SUSTAIN, 1.0f), 100);
    play(instrument, tb_music_note_off(0, 1), 100);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 0);
    play(instrument, tb_music_control(0, TB_MUSIC_RESET_CONTROLS, 0.0f), 100);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 1);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, the_pedal_holds_what_is_let_go)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    tb_instrument *const instrument = instrument_of(preset);
    probed = TB_LITERAL(probe_log){0};
    play(instrument, tb_music_note_on(0, 1, 60.0f, 1.0f), 100);
    play(instrument, tb_music_control(0, TB_MUSIC_SUSTAIN, 1.0f), 100);
    play(instrument, tb_music_note_off(0, 1), 100);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 0);
    play(instrument, tb_music_control(0, TB_MUSIC_SUSTAIN, 0.0f), 100);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 1);
    play(instrument, tb_music_control(0, TB_MUSIC_SUSTAIN, 1.0f), 100);
    play(instrument, tb_music_note_on(0, 2, 60.0f, 1.0f), 100);
    play(instrument, tb_music_control(0, TB_MUSIC_RELEASE_ALL, 0.0f), 100);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 2);
    play(instrument, tb_music_note_on(0, 3, 60.0f, 1.0f), 100);
    play(instrument, tb_music_control(0, TB_MUSIC_SILENCE, 0.0f), 300);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 0);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 2);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, players_bend_and_shake_notes)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    set_value(preset, "vibrato_delay", 0.0f);
    tb_instrument *const instrument = instrument_of(preset);
    tb_music_event own = tb_music_control(0, TB_MUSIC_BEND, 12.0f);
    play(instrument, tb_music_note_on(0, 1, 69.0f, 1.0f), 100);
    play(instrument, tb_music_control(0, TB_MUSIC_BEND, -12.0f), 1000);
    TB_TEST_EXPECT(fabsf(probed.last_pitch - 220.0f) < 0.1f);
    own.id = 1;
    play(instrument, own, 1000);
    TB_TEST_EXPECT(fabsf(probed.last_pitch - 440.0f) < 0.1f);
    play(instrument, tb_music_control(0, TB_MUSIC_MODULATION, 1.0f), SECOND);
    float lowest = 1000.0f;
    float highest = 0.0f;
    for (size_t step = 0; step < 1000; step++)
    {
        tb_instrument_render(instrument, NULL, 0, left, right, 48);
        lowest = probed.last_pitch < lowest ? probed.last_pitch : lowest;
        highest = probed.last_pitch > highest ? probed.last_pitch : highest;
    }
    /* Fifty cents each way. */
    TB_TEST_EXPECT(fabsf(lowest - 427.5f) < 0.5f);
    TB_TEST_EXPECT(fabsf(highest - 452.9f) < 0.5f);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, loudness_follows_velocity_expression_and_pan)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    set_value(preset, "volume", 0.0f);
    set_value(preset, "velocity", 1.0f);
    tb_instrument *const instrument = instrument_of(preset);
    const size_t pan = tb_instrument_preset_find(preset, "pan");
    play(instrument, tb_music_note_on(0, 1, 60.0f, 0.5f), 1000);
    /* A quarter of 0.5, at 3 dB less on each side of the middle. */
    TB_TEST_EXPECT(fabsf(left[999] - 0.125f * 0.70711f) < 1e-4f);
    play(instrument, tb_music_control(0, TB_MUSIC_EXPRESSION, 0.5f), 1000);
    TB_TEST_EXPECT(fabsf(left[999] - 0.0625f * 0.70711f) < 1e-4f);
    play(instrument, tb_music_parameter(0, (uint32_t)pan, 1.0f), 9000);
    TB_TEST_EXPECT(fabsf(left[8999]) < 1e-4f);
    TB_TEST_EXPECT(fabsf(right[8999] - 0.0625f) < 1e-4f);
    /* It went there without a jump. */
    TB_TEST_EXPECT(largest_step(left, 9000) < 0.002f);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, layers_answer_to_their_notes_and_choke_each_other)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *preset = NULL;
    const tb_instrument_zone open = {.low_note = 46.0f,
                                     .high_note = 46.0f,
                                     .high_velocity = 1.0f,
                                     .fixed_note = 80.0f,
                                     .choke = 1};
    const tb_instrument_zone closed = {.low_note = 42.0f,
                                       .high_note = 42.0f,
                                       .high_velocity = 1.0f,
                                       .fixed_note = 90.0f,
                                       .choke = 1};
    TB_TEST_REQUIRE(tb_instrument_types_add(types, &probe) == TB_INSTRUMENT_OK);
    TB_TEST_REQUIRE(tb_instrument_preset_create(types, "probe", NULL, &preset) == TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(tb_instrument_preset_add_layer(preset, types, "probe", "open", &open) ==
                   TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(tb_instrument_preset_add_layer(preset, types, "probe", "closed", &closed) ==
                   TB_INSTRUMENT_OK);
    tb_instrument *const instrument = instrument_of(preset);
    play(instrument, tb_music_note_on(0, 1, 60.0f, 1.0f), 100);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 1);
    play(instrument, tb_music_note_on(0, 2, 46.0f, 1.0f), 100);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 3);
    TB_TEST_EXPECT(probed.last_note == 80.0f);
    /* The closed one ends the open one, and no other layer of either. */
    play(instrument, tb_music_note_on(0, 3, 42.0f, 1.0f), 400);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 4);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument, a_voice_is_given_every_recording_of_its_layer)
{
    static const float recorded[2] = {0.5f, 0.0f};
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    for (size_t index = 0; index < 3; index++)
    {
        const tb_instrument_sample sample = {.name = "one",
                                             .samples = recorded,
                                             .count = 2,
                                             .rate = 48000.0f,
                                             .root = 10.0f * (float)(index + 1),
                                             .high_note = 127.0f};
        TB_TEST_REQUIRE(tb_instrument_preset_add_sample(preset, 0, &sample) == TB_INSTRUMENT_OK);
    }
    tb_instrument *const instrument = instrument_of(preset);
    play(instrument, tb_music_note_on(0, 1, 60.0f, 1.0f), 100);
    TB_TEST_EXPECT_FLOAT(probed.sample_roots, ==, 61.5f);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, each_note_has_a_seed_of_its_own)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    tb_instrument *const instrument = instrument_of(preset);
    play(instrument, tb_music_note_on(0, 1, 60.0f, 1.0f), 10);
    const uint32_t first = probed.last_seed;
    play(instrument, tb_music_note_on(0, 2, 60.0f, 1.0f), 10);
    TB_TEST_EXPECT(probed.last_seed != first);
    tb_instrument_reset(instrument);
    play(instrument, tb_music_note_on(0, 1, 60.0f, 1.0f), 10);
    TB_TEST_EXPECT(probed.last_seed == first);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, what_is_no_sound_is_ended_and_counted)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    set_value(preset, "bad", 1.0f);
    tb_instrument *const instrument = instrument_of(preset);
    play(instrument, tb_music_note_on(0, 1, 60.0f, 1.0f), 100);
    TB_TEST_EXPECT(tb_dsp_peak(left, 100) == 0.0f);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 0);
    TB_TEST_EXPECT_UINT(status_of(instrument).faults, ==, 1);
    /* Nor does an event that is no number do harm. */
    play(instrument, tb_music_note_on(0, 2, NAN, NAN), 100);
    play(instrument, tb_music_control(0, TB_MUSIC_BEND, INFINITY), 100);
    play(instrument, tb_music_control(0, TB_MUSIC_EXPRESSION, NAN), 100);
    play(instrument, tb_music_parameter(0, 100000, 1.0f), 100);
    TB_TEST_EXPECT(isfinite(left[99]));
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, the_controlling_thread_s_events_come_with_the_next_block)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    tb_instrument *const instrument = instrument_of(preset);
    const size_t amount = tb_instrument_preset_find(preset, "amount");
    const size_t voices = tb_instrument_preset_find(preset, "voices");
    const tb_music_event struck = tb_music_note_on(99, 1, 60.0f, 1.0f);
    TB_TEST_EXPECT(tb_instrument_send(instrument, &struck));
    TB_TEST_EXPECT(tb_instrument_set(instrument, amount, 1.0f));
    TB_TEST_EXPECT(!tb_instrument_set(instrument, voices, 2.0f));
    TB_TEST_EXPECT(tb_instrument_preset_get(tb_instrument_get_preset(instrument), amount) == 1.0f);
    tb_instrument_render(instrument, NULL, 0, left, right, 4800);
    TB_TEST_EXPECT(left[0] != 0.0f);
    TB_TEST_EXPECT(probed.last_value == 1.0f);
    for (size_t index = 0; index < 256; index++)
    {
        TB_TEST_REQUIRE(tb_instrument_send(instrument, &struck));
    }
    TB_TEST_EXPECT(!tb_instrument_set(instrument, amount, 0.0f));
    TB_TEST_EXPECT(tb_instrument_preset_get(tb_instrument_get_preset(instrument), amount) == 1.0f);
    TB_TEST_EXPECT_UINT(status_of(instrument).dropped, ==, 1);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, a_preset_is_replaced_while_it_plays)
{
    tb_instrument_preset *const preset = preset_of(&probe, "probe");
    tb_instrument_preset *const other = plain_sine();
    tb_instrument *const instrument = instrument_of(preset);
    probed = TB_LITERAL(probe_log){0};
    play(instrument, tb_music_note_on(0, 1, 60.0f, 1.0f), 100);
    /* The same kind of voices: the note goes on, with the new value. */
    set_value(preset, "amount", 0.25f);
    TB_TEST_EXPECT(tb_instrument_replace(instrument, preset) == TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(!status_of(instrument).settled);
    TB_TEST_EXPECT(tb_instrument_replace(instrument, preset) == TB_INSTRUMENT_BUSY);
    tb_instrument_render(instrument, NULL, 0, left, right, 4800);
    TB_TEST_EXPECT(status_of(instrument).settled);
    TB_TEST_EXPECT(probed.last_value == 0.25f);
    TB_TEST_EXPECT_UINT(probed.starts, ==, 1);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 0);
    /* Another kind: the note is let go as it was, and new ones are the new preset's. */
    TB_TEST_EXPECT(tb_instrument_replace(instrument, other) == TB_INSTRUMENT_OK);
    const size_t cutoff = tb_instrument_preset_find(other, "cutoff");
    TB_TEST_EXPECT(tb_instrument_set(instrument, cutoff, 300.0f));
    play(instrument, tb_music_note_on(0, 2, 69.0f, 1.0f), 4800);
    TB_TEST_EXPECT_UINT(probed.releases, ==, 1);
    TB_TEST_EXPECT_UINT(probed.starts, ==, 1);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 1);
    TB_TEST_EXPECT(status_of(instrument).settled);
    TB_TEST_EXPECT(tb_dsp_peak(left, 4800) > 0.01f);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(other);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, a_second_replacement_cuts_short_what_still_rings)
{
    tb_instrument_preset *const sine = plain_sine();
    tb_instrument_preset *const two = plain_sine();
    tb_instrument_preset *const three = plain_sine();
    set_value(sine, "release", 20.0f);
    set_value(two, "voices", 2.0f);
    set_value(three, "voices", 3.0f);
    tb_instrument *const instrument = instrument_of(sine);
    play(instrument, tb_music_note_on(0, 1, 60.0f, 1.0f), 4800);
    TB_TEST_EXPECT(tb_instrument_replace(instrument, two) == TB_INSTRUMENT_OK);
    tb_instrument_render(instrument, NULL, 0, left, right, 4800);
    TB_TEST_EXPECT(!status_of(instrument).settled);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 1);
    TB_TEST_EXPECT(tb_instrument_replace(instrument, three) == TB_INSTRUMENT_OK);
    for (size_t block = 0; block < 8; block++)
    {
        tb_instrument_render(instrument, NULL, 0, left, right, 480);
    }
    /* It is taken up however long the controlling thread stays away. */
    TB_TEST_EXPECT(status_of(instrument).settled);
    TB_TEST_EXPECT_UINT(status_of(instrument).voices, ==, 0);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(three);
    tb_instrument_preset_destroy(two);
    tb_instrument_preset_destroy(sine);
}

TB_TEST(instrument, rendering_allocates_nothing)
{
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    tb_music_event events[130] = {{TB_MUSIC_NOTE_ON}};
    const size_t count = passage(events);
    tb_instrument_preset *const preset = preset_of(NULL, "subtractive");
    tb_instrument *instrument = NULL;
    TB_TEST_REQUIRE(tb_instrument_create(preset, (float)RATE, &allocator, &instrument) ==
                    TB_INSTRUMENT_OK);
    TB_TEST_EXPECT(tb_instrument_replace(instrument, preset) == TB_INSTRUMENT_OK);
    const size_t before = tb_counting_allocator_made(&counting);
    const size_t heap_before = tb_memory_allocations_made();
    tb_instrument_render(instrument, events, count, left, right, SECOND);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&counting), ==, before);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, heap_before);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
}

/* The controlling thread of the test below. */
static void control(void *argument)
{
    tb_instrument *const instrument = (tb_instrument *)argument;
    tb_instrument_preset *const sine = plain_sine();
    tb_instrument_preset *const saw = preset_of(NULL, "subtractive");
    set_value(saw, "voices", 5.0f);
    for (uint32_t step = 0; step < 3000; step++)
    {
        const tb_music_event struck =
            tb_music_note_on(0, step + 1, 50.0f + (float)(step % 24), 0.5f);
        const tb_music_event lifted = tb_music_note_off(0, step);
        (void)tb_instrument_send(instrument, &struck);
        (void)tb_instrument_send(instrument, &lifted);
        (void)tb_instrument_set(instrument, 0, -(float)(step % 20));
        if (step % 10 == 0)
        {
            (void)tb_instrument_replace(instrument, step % 20 == 0 ? saw : sine);
        }
    }
    tb_instrument_preset_destroy(saw);
    tb_instrument_preset_destroy(sine);
}

TB_TEST(instrument, one_thread_controls_what_another_renders)
{
    tb_instrument_preset *const preset = plain_sine();
    tb_instrument *const instrument = instrument_of(preset);
    tb_thread thread = TB_ZERO;
    tb_thread_create(&thread, control, instrument);
    for (size_t block = 0; block < 2000; block++)
    {
        tb_instrument_render(instrument, NULL, 0, left, right, 64);
        TB_TEST_REQUIRE(tb_dsp_peak(left, 64) < 8.0f);
    }
    tb_thread_join(&thread);
    TB_TEST_EXPECT_UINT(status_of(instrument).faults, ==, 0);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, a_rate_out_of_range_is_refused)
{
    tb_instrument_preset *const preset = plain_sine();
    tb_instrument *instrument = NULL;
    TB_TEST_EXPECT(tb_instrument_create(preset, 100.0f, NULL, &instrument) ==
                   TB_INSTRUMENT_INVALID);
    TB_TEST_EXPECT(instrument == NULL);
    tb_instrument_destroy(NULL);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(instrument, every_form_of_a_preset_sounds_the_same)
{
    tb_music_event events[130] = {{TB_MUSIC_NOTE_ON}};
    const size_t count = passage(events);
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *const preset = preset_of(NULL, "subtractive");
    set_value(preset, "unison", 4.0f);
    set_value(preset, "detune", 17.3f);
    set_value(preset, "cutoff", 1234.567f);
    set_value(preset, "noise_level", 0.01f);
    tb_instrument *const first = instrument_of(preset);
    tb_instrument_render(first, events, count, left, right, SECOND);
    for (size_t form = 0; form < 2; form++)
    {
        tb_stream file = TB_ZERO;
        tb_instrument_preset *read = NULL;
        size_t length = 0;
        tb_stream_open_buffer(NULL, &file);
        TB_TEST_REQUIRE((form == 0 ? tb_instrument_preset_save(preset, &file)
                                   : tb_instrument_preset_cook(preset, &file)) == TB_INSTRUMENT_OK);
        const unsigned char *const bytes = tb_stream_buffer_bytes(&file, &length);
        /* A synthesizer without samples is a few hundred bytes once it is cooked. */
        TB_TEST_EXPECT(form == 0 || length < 256);
        TB_TEST_REQUIRE(tb_instrument_preset_load(types, bytes, length, NULL, &read, NULL) ==
                        TB_INSTRUMENT_OK);
        tb_instrument *const again = instrument_of(read);
        tb_instrument_render(again, events, count, left_again, right_again, SECOND);
        TB_TEST_EXPECT(memcmp(left, left_again, SECOND * sizeof(float)) == 0);
        TB_TEST_EXPECT(memcmp(right, right_again, SECOND * sizeof(float)) == 0);
        tb_instrument_destroy(again);
        tb_instrument_preset_destroy(read);
        tb_stream_close(&file);
    }
    tb_instrument_destroy(first);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

TB_TEST(instrument, a_faulty_one_leaves_the_others_as_they_are)
{
    tb_music_event events[130] = {{TB_MUSIC_NOTE_ON}};
    const size_t count = passage(events);
    tb_instrument_preset *const sound = preset_of(NULL, "subtractive");
    tb_instrument_preset *const broken = preset_of(&probe, "probe");
    set_value(broken, "bad", 1.0f);
    tb_instrument *const alone = instrument_of(sound);
    tb_instrument *const beside = instrument_of(sound);
    tb_instrument *const faulty = instrument_of(broken);
    tb_instrument_render(alone, events, count, left, right, SECOND);
    tb_instrument_render(faulty, events, count, left_again, right_again, SECOND);
    TB_TEST_EXPECT(status_of(faulty).faults > 0);
    tb_instrument_render(beside, events, count, left_again, right_again, SECOND);
    TB_TEST_EXPECT(memcmp(left, left_again, SECOND * sizeof(float)) == 0);
    TB_TEST_EXPECT_UINT(status_of(beside).faults, ==, 0);
    tb_instrument_destroy(faulty);
    tb_instrument_destroy(beside);
    tb_instrument_destroy(alone);
    tb_instrument_preset_destroy(broken);
    tb_instrument_preset_destroy(sound);
}
