/* The sound chips of old machines: that each makes the waves that its documentation describes, at
 * any rate, and nothing else. */
#include "badger/instrument.h"

#include "badger/dsp.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"

#include <math.h>

#define RATE 48000
#define SECOND ((size_t)RATE)
/* What a chip's wave is scaled by, and how many frames late it is. */
#define LEVEL 0.6f
#define LATE 8
#define TYPES 8

static const char *const chips[TYPES] = {"c64",     "gameboy", "nes", "snes",
                                         "genesis", "psg",     "opl", "pc_speaker"};

static float left[2 * RATE];
static float right[2 * RATE];
static float again[2 * RATE];

static tb_instrument_preset *chip(const char *type)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *preset = NULL;
    TB_TEST_REQUIRE(tb_instrument_preset_create(types, type, NULL, &preset) == TB_INSTRUMENT_OK);
    tb_instrument_types_destroy(types);
    return preset;
}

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

static void set_choice(tb_instrument_preset *preset, const char *name, const char *choice)
{
    const size_t index = number_of(preset, name);
    const tb_sound_parameter *const parameter = tb_instrument_preset_parameter(preset, index, NULL);
    float value = 0.0f;
    TB_TEST_REQUIRE(tb_sound_parameter_choice(parameter, choice, tb_str_length(choice), &value));
    tb_instrument_preset_set(preset, index, value);
}

/* As loud as can be from its first frame, in the middle, and not turned down. */
static void make_plain(tb_instrument_preset *preset)
{
    static const char *const names[] = {"attack", "decay", "release"};
    for (size_t index = 0; index < 3; index++)
    {
        set_value(preset, names[index], 0.0f);
    }
    set_value(preset, "sustain", 1.0f);
    set_value(preset, "volume", 0.0f);
}

/* Play a note for some frames and let it go, at a rate and in blocks of a size. */
static void play(const tb_instrument_preset *preset, float rate, float note, size_t held,
                 size_t frames, size_t block, float *to)
{
    tb_instrument *instrument = NULL;
    TB_TEST_REQUIRE(tb_instrument_create(preset, rate, NULL, &instrument) == TB_INSTRUMENT_OK);
    for (size_t at = 0; at < frames; at += block)
    {
        const size_t count = block < frames - at ? block : frames - at;
        tb_music_event events[2] = {{TB_MUSIC_NOTE_ON}};
        size_t event_count = 0;
        if (at == 0)
        {
            events[event_count] = tb_music_note_on(0, 1, note, 1.0f);
            event_count++;
        }
        if (held >= at && held < at + count)
        {
            events[event_count] = tb_music_note_off((uint32_t)(held - at), 1);
            event_count++;
        }
        tb_instrument_render(instrument, events, event_count, to + at, right + at, count);
    }
    tb_instrument_destroy(instrument);
}

/* What the middle gives each side: a chip's level as it is heard. */
static float side_gain(void)
{
    tb_instrument_preset *const preset = chip("nes");
    make_plain(preset);
    set_choice(preset, "wave", "pulse_50");
    play(preset, (float)RATE, 12.0f, SECOND, 400, 400, left);
    const float gain = fabsf(left[200]) / LEVEL;
    tb_instrument_preset_destroy(preset);
    TB_TEST_REQUIRE(gain > 0.1f);
    return gain;
}

/* How much of a frequency there is. */
static float tone(const float *samples, size_t count, double frequency, double rate)
{
    double sine = 0.0;
    double cosine = 0.0;
    double weight = 0.0;
    for (size_t frame = 0; frame < count; frame++)
    {
        const double window = 0.5 + 0.5 * tb_dsp_sine((double)frame / (double)count - 0.25);
        const double turns = frequency * (double)frame / rate;
        sine += (double)samples[frame] * window * tb_dsp_sine(turns);
        cosine += (double)samples[frame] * window * tb_dsp_sine(turns + 0.25);
        weight += window;
    }
    return (float)(2.0 * sqrt(sine * sine + cosine * cosine) / weight);
}

/* ---------------------------------------------------------------------------
 * All of them.
 * ------------------------------------------------------------------------- */

TB_TEST(chip, each_is_in_tune_at_every_rate)
{
    static const float rates[] = {44100.0f, 48000.0f, 96000.0f};
    for (size_t type = 0; type < TYPES; type++)
    {
        tb_instrument_preset *const preset = chip(chips[type]);
        for (size_t rate = 0; rate < 3; rate++)
        {
            TB_TEST_CONTEXT("%s at %.0f", chips[type], (double)rates[rate]);
            play(preset, rates[rate], 69.0f, 2 * SECOND, 24000, 512, left);
            const float there = tone(left + 4000, 20000, 440.0, (double)rates[rate]);
            TB_TEST_EXPECT_FLOAT(there, >, 0.01f);
            TB_TEST_EXPECT_FLOAT(tone(left + 4000, 20000, 440.0 * 1.03, (double)rates[rate]), <,
                                 there * 0.25f);
            TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, 24000), <, 1.0f);
        }
        tb_instrument_preset_destroy(preset);
    }
}

TB_TEST(chip, blocks_change_nothing_and_a_note_ends_in_silence)
{
    for (size_t type = 0; type < TYPES; type++)
    {
        tb_instrument_preset *const preset = chip(chips[type]);
        TB_TEST_CONTEXT("%s", chips[type]);
        play(preset, (float)RATE, 50.3f, 7001, SECOND, SECOND, left);
        play(preset, (float)RATE, 50.3f, 7001, SECOND, 77, again);
        TB_TEST_EXPECT_BYTES(left, again, SECOND * sizeof(float));
        TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, 7000), >, 0.02f);
        TB_TEST_EXPECT(tb_dsp_peak(left + SECOND - 1000, 1000) == 0.0f);
        tb_instrument_preset_destroy(preset);
    }
}

TB_TEST(chip, a_preset_of_each_is_the_same_from_either_form)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    for (size_t type = 0; type < TYPES; type++)
    {
        tb_instrument_preset *const preset = chip(chips[type]);
        const size_t count = tb_instrument_preset_parameter_count(preset);
        TB_TEST_CONTEXT("%s", chips[type]);
        /* Each parameter away from what it is unless set. */
        for (size_t index = 0; index < count; index++)
        {
            const tb_sound_parameter *const parameter =
                tb_instrument_preset_parameter(preset, index, NULL);
            tb_instrument_preset_set(preset, index,
                                     0.3f * parameter->minimum + 0.7f * parameter->maximum);
        }
        for (size_t form = 0; form < 2; form++)
        {
            tb_stream file = TB_ZERO;
            tb_instrument_preset *read = NULL;
            size_t length = 0;
            tb_stream_open_buffer(NULL, &file);
            TB_TEST_REQUIRE((form == 0
                                 ? tb_instrument_preset_save(preset, &file)
                                 : tb_instrument_preset_cook(preset, &file)) == TB_INSTRUMENT_OK);
            const unsigned char *const bytes = tb_stream_buffer_bytes(&file, &length);
            TB_TEST_EXPECT_UINT(length, <, 16384);
            TB_TEST_REQUIRE(tb_instrument_preset_load(types, bytes, length, NULL, &read, NULL) ==
                            TB_INSTRUMENT_OK);
            for (size_t index = 0; index < count; index++)
            {
                TB_TEST_REQUIRE(tb_instrument_preset_get(read, index) ==
                                tb_instrument_preset_get(preset, index));
            }
            tb_instrument_preset_destroy(read);
            tb_stream_close(&file);
        }
        tb_instrument_preset_destroy(preset);
    }
    tb_instrument_types_destroy(types);
}

TB_TEST(chip, no_setting_makes_what_is_no_sound)
{
    for (size_t type = 0; type < TYPES; type++)
    {
        tb_instrument_preset *const preset = chip(chips[type]);
        const size_t count = tb_instrument_preset_parameter_count(preset);
        uint32_t random = 7;
        for (size_t round = 0; round < 60; round++)
        {
            TB_TEST_CONTEXT("%s, round %zu", chips[type], round);
            for (size_t index = 0; index < count; index++)
            {
                const tb_sound_parameter *const parameter =
                    tb_instrument_preset_parameter(preset, index, NULL);
                random = random * 1664525u + 1013904223u;
                const float share = (float)(random >> 16) / 65535.0f;
                /* Of the type's own only: the instrument's would silence it. */
                if (index >= number_of(preset, "tune") + 1 && !parameter->fixed)
                {
                    tb_instrument_preset_set(preset, index,
                                             parameter->minimum +
                                                 share * (parameter->maximum - parameter->minimum));
                }
            }
            tb_instrument *instrument = NULL;
            tb_instrument_status status = TB_ZERO;
            const float rate = round % 2 == 0 ? 8000.0f : 192000.0f;
            const tb_music_event events[] = {tb_music_note_on(0, 1, (float)(random % 128u), 1.0f),
                                             tb_music_note_off(1500, 1)};
            TB_TEST_REQUIRE(tb_instrument_create(preset, rate, NULL, &instrument) ==
                            TB_INSTRUMENT_OK);
            tb_instrument_render(instrument, events, 2, left, right, 3000);
            tb_instrument_get_status(instrument, &status);
            TB_TEST_EXPECT_UINT(status.faults, ==, 0);
            TB_TEST_EXPECT_UINT(tb_dsp_clean(left, 3000), ==, 0);
            TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, 3000), <, 8.0f);
            tb_instrument_destroy(instrument);
        }
        tb_instrument_preset_destroy(preset);
    }
}

TB_TEST(chip, a_high_note_folds_nothing_back)
{
    static const struct
    {
        const char *type;
        const char *wave;
    } waves[] = {{"gameboy", "pulse_25"}, {"nes", "pulse_50"}, {"nes", "triangle"},
                 {"psg", "square"},       {"c64", "sawtooth"}, {"c64", "pulse"}};
    for (size_t index = 0; index < 6; index++)
    {
        tb_instrument_preset *const preset = chip(waves[index].type);
        TB_TEST_CONTEXT("%s, %s", waves[index].type, waves[index].wave);
        make_plain(preset);
        set_choice(preset, "wave", waves[index].wave);
        if (index >= 4)
        {
            set_choice(preset, "filter", "off");
            set_value(preset, "duty_sweep", 0.0f);
        }
        /* 3520 Hz: the seventh is at 24640, which would fold to 23360, and the ninth to 16320. */
        play(preset, (float)RATE, 105.0f, 2 * SECOND, 24000, 512, left);
        const float there = tone(left + 4000, 16000, 3520.0, (double)RATE);
        for (size_t harmonic = 8; harmonic < 26; harmonic++)
        {
            const double frequency = 3520.0 * (double)harmonic;
            const double turned = fmod(frequency, (double)RATE);
            const double folded = turned > 24000.0 ? 48000.0 - turned : turned;
            if (folded < 18000.0 && fabs(remainder(folded, 3520.0)) > 50.0)
            {
                TB_TEST_EXPECT_FLOAT(tone(left + 4000, 16000, folded, (double)RATE), <,
                                     there * 0.001f);
            }
        }
        tb_instrument_preset_destroy(preset);
    }
}

TB_TEST(chip, one_voice_makes_a_chord_and_a_slide)
{
    tb_instrument_preset *const preset = chip("pc_speaker");
    make_plain(preset);
    set_value(preset, "arpeggio_1", 12.0f);
    set_value(preset, "arpeggio_2", 24.0f);
    set_value(preset, "arpeggio_rate", 10.0f);
    play(preset, (float)RATE, 57.0f, 2 * SECOND, 24000, 512, left);
    for (size_t step = 0; step < 4; step++)
    {
        const double frequency = 220.0 * exp2((double)(step % 3));
        TB_TEST_EXPECT_FLOAT(tone(left + 4800 * step + 200, 4400, frequency, (double)RATE), >,
                             0.08f);
    }
    /* A chord of two has no third step. */
    set_value(preset, "arpeggio_2", 0.0f);
    play(preset, (float)RATE, 57.0f, 2 * SECOND, 24000, 512, left);
    TB_TEST_EXPECT_FLOAT(tone(left + 9800, 4400, 220.0, (double)RATE), >, 0.08f);
    set_value(preset, "arpeggio_1", 0.0f);
    set_value(preset, "slide", 24.0f);
    set_value(preset, "slide_time", 0.2f);
    play(preset, (float)RATE, 57.0f, 2 * SECOND, 24000, 512, left);
    TB_TEST_EXPECT_FLOAT(tone(left, 1000, 850.0, (double)RATE), >, 0.08f);
    TB_TEST_EXPECT_FLOAT(tone(left + 10000, 4400, 220.0, (double)RATE), >, 0.08f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(chip, chips_play_many_notes_and_through_effects)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *preset = NULL;
    tb_instrument *instrument = NULL;
    tb_instrument_status status = TB_ZERO;
    tb_music_event chord[32] = {{TB_MUSIC_NOTE_ON}};
    TB_TEST_REQUIRE(tb_instrument_preset_create(types, "gameboy", NULL, &preset) ==
                    TB_INSTRUMENT_OK);
    TB_TEST_REQUIRE(tb_instrument_preset_add_effect(preset, types, "chorus", "chorus") ==
                    TB_INSTRUMENT_OK);
    set_value(preset, "voices", 32.0f);
    for (size_t index = 0; index < 32; index++)
    {
        chord[index] = tb_music_note_on(0, (uint32_t)index + 1, 40.0f + (float)index, 0.3f);
    }
    TB_TEST_REQUIRE(tb_instrument_create(preset, (float)RATE, NULL, &instrument) ==
                    TB_INSTRUMENT_OK);
    const size_t before = tb_memory_allocations_made();
    tb_instrument_render(instrument, chord, 32, left, right, 9600);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, before);
    tb_instrument_get_status(instrument, &status);
    TB_TEST_EXPECT_UINT(status.voices, ==, 32);
    TB_TEST_EXPECT_UINT(status.stolen, ==, 0);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
    tb_instrument_types_destroy(types);
}

/* ---------------------------------------------------------------------------
 * Each of them, beside what is written of it. A note so low that each step lasts for many frames is
 * read in the middle of its steps.
 * ------------------------------------------------------------------------- */

/* Read the steps of a wave that has `steps` of them in a second. */
static void read_steps(const tb_instrument_preset *preset, float note, double steps, size_t count,
                       float *levels)
{
    const float gain = side_gain() * LEVEL;
    play(preset, (float)RATE, note, 2 * SECOND, 2 * SECOND, 4096, left);
    for (size_t step = 0; step < count; step++)
    {
        const size_t frame = (size_t)(((double)step + 0.5) * (double)RATE / steps) + LATE;
        TB_TEST_REQUIRE(frame < 2 * SECOND);
        levels[step] = left[frame] / gain;
    }
}

TB_TEST(chip, pulses_are_high_for_their_eighths)
{
    static const char *const names[] = {"pulse_12", "pulse_25", "pulse_50", "pulse_75"};
    static const size_t eighths[] = {1, 2, 4, 6};
    for (size_t index = 0; index < 8; index++)
    {
        tb_instrument_preset *const preset = chip(index < 4 ? "gameboy" : "nes");
        float levels[32] = {0};
        size_t high = 0;
        float sum = 0.0f;
        make_plain(preset);
        set_choice(preset, "wave", names[index % 4]);
        read_steps(preset, 33.0f, 440.0, 32, levels);
        for (size_t step = 0; step < 32; step++)
        {
            high += levels[step] > 0.0f ? 1u : 0u;
            sum += levels[step];
        }
        TB_TEST_EXPECT_UINT(high, ==, 4 * eighths[index % 4]);
        TB_TEST_EXPECT_FLOAT_NEAR(sum, 0.0f, 0.05f);
        tb_instrument_preset_destroy(preset);
    }
}

TB_TEST(chip, the_nes_triangle_has_its_32_steps)
{
    tb_instrument_preset *const preset = chip("nes");
    float levels[64] = {0};
    make_plain(preset);
    set_choice(preset, "wave", "triangle");
    read_steps(preset, 21.0f, 880.0, 64, levels);
    for (size_t step = 0; step < 64; step++)
    {
        /* 0 to 15 and back, with both ends twice. */
        const size_t place = (step + 7) % 32;
        const float level = (float)(place < 16 ? place : 31 - place);
        TB_TEST_EXPECT_FLOAT_NEAR(levels[step], level / 7.5f - 1.0f, 0.01f);
    }
    tb_instrument_preset_destroy(preset);
}

TB_TEST(chip, the_game_boy_plays_32_steps_of_its_tables)
{
    static const float sample[40] = {-1.0f, 1.0f, 0.0f, 0.5f};
    tb_instrument_preset *const preset = chip("gameboy");
    float levels[64] = {0};
    make_plain(preset);
    set_choice(preset, "wave", "table");
    set_choice(preset, "table", "sawtooth");
    read_steps(preset, 21.0f, 880.0, 64, levels);
    for (size_t step = 0; step < 64; step++)
    {
        TB_TEST_EXPECT_FLOAT_NEAR(levels[step], ((float)(step % 32 / 2) - 7.5f) / 7.5f, 0.01f);
    }
    const tb_instrument_sample own = {
        .name = "own", .samples = sample, .count = 40, .rate = 8000.0f, .high_note = 127.0f};
    TB_TEST_REQUIRE(tb_instrument_preset_add_sample(preset, 0, &own) == TB_INSTRUMENT_OK);
    set_choice(preset, "table", "sample");
    read_steps(preset, 21.0f, 880.0, 32, levels);
    /* Sixteen levels: the lowest, the highest, the middle and three quarters. */
    TB_TEST_EXPECT_FLOAT_NEAR(levels[1] - levels[0], 2.0f, 0.02f);
    TB_TEST_EXPECT_FLOAT_NEAR(levels[2] - levels[0], 8.0f / 7.5f, 0.02f);
    TB_TEST_EXPECT_FLOAT_NEAR(levels[3] - levels[0], 11.0f / 7.5f, 0.02f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(chip, noise_comes_round_as_each_register_does)
{
    static const struct
    {
        const char *type;
        const char *wave;
        size_t round;
    } kinds[] = {{"gameboy", "noise_short", 127}, {"nes", "noise_short", 93}, {"psg", "buzz", 16}};
    static float levels[600];
    for (size_t index = 0; index < 3; index++)
    {
        tb_instrument_preset *const preset = chip(kinds[index].type);
        const size_t round = kinds[index].round;
        TB_TEST_CONTEXT("%s, %s", kinds[index].type, kinds[index].wave);
        make_plain(preset);
        set_choice(preset, "wave", kinds[index].wave);
        /* A register comes round as often as a note of this frequency. */
        const float note = 69.0f + 12.0f * log2f(3000.0f / (float)round / 440.0f);
        read_steps(preset, note, 3000.0, 600, levels);
        for (size_t step = 200; step < 400; step++)
        {
            TB_TEST_REQUIRE(fabsf(levels[step] - levels[step + round]) < 0.02f);
        }
        /* And not sooner. */
        for (size_t sooner = 1; sooner < round; sooner++)
        {
            size_t same = 0;
            for (size_t step = 200; step < 200 + round; step++)
            {
                same += fabsf(levels[step] - levels[step + sooner]) < 0.1f ? 1u : 0u;
            }
            TB_TEST_REQUIRE(same < round);
        }
        tb_instrument_preset_destroy(preset);
    }
}

TB_TEST(chip, loudness_has_the_steps_of_the_chip)
{
    const float gain = side_gain() * LEVEL;
    tb_instrument_preset *const sega = chip("psg");
    tb_instrument_preset *const nintendo = chip("nes");
    make_plain(sega);
    make_plain(nintendo);
    set_choice(nintendo, "wave", "pulse_50");
    for (size_t step = 0; step < 25; step++)
    {
        const float sustain = 1.0f - 0.037f * (float)step;
        set_value(sega, "sustain", sustain);
        set_value(nintendo, "sustain", sustain);
        play(sega, (float)RATE, 20.0f, SECOND, 4000, 4000, left);
        const float steps = -tb_dsp_decibels(fabsf(left[3900]) / gain) / 2.0f;
        play(nintendo, (float)RATE, 20.0f, SECOND, 4000, 4000, left);
        const float even = fabsf(left[3900]) / gain * 15.0f;
        TB_TEST_EXPECT_FLOAT_NEAR(steps, roundf(steps), 0.02f);
        TB_TEST_EXPECT_FLOAT_NEAR(even, roundf(even), 0.02f);
    }
    /* Half way down a square, where no step is near. */
    set_value(sega, "sustain", 0.5f);
    play(sega, (float)RATE, 12.0f, SECOND, 4000, 4000, left);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_dsp_decibels(fabsf(left[3900]) / gain), -6.0f, 0.02f);
    set_value(sega, "sustain", 0.55f);
    play(sega, (float)RATE, 12.0f, SECOND, 4000, 4000, left);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_dsp_decibels(fabsf(left[3900]) / gain), -6.0f, 0.02f);
    tb_instrument_preset_destroy(nintendo);
    tb_instrument_preset_destroy(sega);
}

TB_TEST(chip, authentic_pitches_are_what_a_divided_clock_gives)
{
    static const struct
    {
        const char *type;
        double clock;
    } kinds[] = {{"gameboy", 131072.0},
                 {"nes", 1789772.7 / 16.0},
                 {"psg", 3579545.0 / 32.0},
                 {"pc_speaker", 1193181.7}};
    for (size_t index = 0; index < 4; index++)
    {
        tb_instrument_preset *const preset = chip(kinds[index].type);
        const double exact = 440.0 * exp2(42.0 / 12.0);
        const double given = kinds[index].clock / floor(kinds[index].clock / exact + 0.5);
        TB_TEST_CONTEXT("%s", kinds[index].type);
        make_plain(preset);
        set_value(preset, "authentic_pitch", 1.0f);
        play(preset, (float)RATE, 111.0f, 2 * SECOND, 2 * SECOND, 4096, left);
        const float there = tone(left, 2 * SECOND, given, (double)RATE);
        TB_TEST_EXPECT_FLOAT(there, >, 0.1f);
        if (fabs(given - exact) > 3.0)
        {
            TB_TEST_EXPECT_FLOAT(tone(left, 2 * SECOND, exact, (double)RATE), <, there * 0.01f);
        }
        tb_instrument_preset_destroy(preset);
    }
}

TB_TEST(chip, the_c64_syncs_and_rings)
{
    tb_instrument_preset *const preset = chip("c64");
    make_plain(preset);
    set_choice(preset, "filter", "off");
    set_choice(preset, "wave", "sawtooth");
    /* A wave begun again by a lower one has the lower one's pitch. */
    set_value(preset, "other", -4.4f);
    play(preset, (float)RATE, 69.0f, SECOND, 24000, 512, left);
    const double lower = 440.0 * exp2(-4.4 / 12.0);
    TB_TEST_EXPECT_FLOAT(tone(left + 4000, 20000, lower, (double)RATE), <, 0.001f);
    set_value(preset, "sync", 1.0f);
    play(preset, (float)RATE, 69.0f, SECOND, 24000, 512, left);
    TB_TEST_EXPECT_FLOAT(tone(left + 4000, 20000, lower, (double)RATE), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(tone(left + 4000, 20000, 440.0, (double)RATE), <, 0.001f);
    /* A triangle turned over by another has their sums and differences, and not itself. */
    set_value(preset, "sync", 0.0f);
    set_value(preset, "ring", 1.0f);
    set_choice(preset, "wave", "triangle");
    play(preset, (float)RATE, 69.0f, SECOND, 24000, 512, left);
    TB_TEST_EXPECT_FLOAT(tone(left + 4000, 20000, 440.0 - lower, (double)RATE), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(tone(left + 4000, 20000, 440.0 + lower, (double)RATE), >, 0.05f);
    TB_TEST_EXPECT_FLOAT(tone(left + 4000, 20000, 440.0, (double)RATE), <, 0.001f);
    /* And a pulse is high for its duty. */
    set_value(preset, "ring", 0.0f);
    set_choice(preset, "wave", "pulse");
    set_value(preset, "duty", 0.3f);
    set_value(preset, "duty_sweep", 0.0f);
    play(preset, (float)RATE, 33.0f, SECOND, SECOND, 512, left);
    size_t high = 0;
    for (size_t frame = 0; frame < SECOND; frame++)
    {
        high += left[frame] > 0.0f ? 1u : 0u;
    }
    TB_TEST_EXPECT_FLOAT_NEAR((float)high / (float)SECOND, 0.3f, 0.005f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(chip, a_recording_is_told_in_steps_up_and_down)
{
    tb_instrument_preset *const preset = chip("nes");
    static float sample[4000];
    for (size_t index = 0; index < 4000; index++)
    {
        sample[index] = 0.5f * (float)tb_dsp_sine((double)index * 220.0 / 8000.0);
    }
    const tb_instrument_sample own = {.name = "own",
                                      .samples = sample,
                                      .count = 4000,
                                      .rate = 8000.0f,
                                      .root = 60.0f,
                                      .high_note = 127.0f};
    make_plain(preset);
    set_choice(preset, "wave", "delta");
    TB_TEST_REQUIRE(tb_instrument_preset_add_sample(preset, 0, &own) == TB_INSTRUMENT_OK);
    play(preset, (float)RATE, 60.0f, 2 * SECOND, SECOND, 512, left);
    const float gain = side_gain() * LEVEL;
    TB_TEST_EXPECT_FLOAT_NEAR(tone(left + 2000, 20000, 220.0, (double)RATE) / gain, 0.5f, 0.05f);
    /* An octave up it is twice as fast, and over in half the time, though the key is held. */
    play(preset, (float)RATE, 72.0f, 2 * SECOND, SECOND, 512, left);
    TB_TEST_EXPECT_FLOAT_NEAR(tone(left + 2000, 9000, 440.0, (double)RATE) / gain, 0.5f, 0.08f);
    TB_TEST_EXPECT(tb_dsp_peak(left + 13000, 30000) == 0.0f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(chip, the_snes_keeps_a_sample_as_its_format_does)
{
    tb_instrument_preset *const preset = chip("snes");
    static float sample[8000];
    static float exact[RATE];
    for (size_t index = 0; index < 8000; index++)
    {
        sample[index] = 0.4f * (float)(tb_dsp_sine((double)index * 300.0 / 16000.0) +
                                       tb_dsp_sine((double)index * 4700.0 / 16000.0));
    }
    const tb_instrument_sample own = {.name = "own",
                                      .samples = sample,
                                      .count = 8000,
                                      .rate = 16000.0f,
                                      .root = 60.0f,
                                      .high_note = 127.0f};
    TB_TEST_REQUIRE(tb_instrument_preset_add_sample(preset, 0, &own) == TB_INSTRUMENT_OK);
    make_plain(preset);
    set_value(preset, "compressed", 0.0f);
    play(preset, (float)RATE, 60.0f, 2 * SECOND, SECOND, 512, exact);
    TB_TEST_EXPECT(tb_dsp_peak(exact + 25000, 20000) == 0.0f);
    set_value(preset, "compressed", 1.0f);
    play(preset, (float)RATE, 60.0f, 2 * SECOND, SECOND, 512, left);
    double off = 0.0;
    double all = 0.0;
    for (size_t frame = 100; frame < 23000; frame++)
    {
        const double miss = (double)(left[frame] - exact[frame]);
        off += miss * miss;
        all += (double)exact[frame] * (double)exact[frame];
    }
    const double ratio = 10.0 * log10(all / off);
    /* Four bits with the best of its scales and predictions: heard, and not much. */
    TB_TEST_EXPECT_FLOAT((float)ratio, >, 20.0f);
    TB_TEST_EXPECT_FLOAT((float)ratio, <, 50.0f);
    /* The curve dulls what is high, by what a B-spline does: the fourth power of sin(x)/x. */
    const float low = tone(exact + 2000, 20000, 300.0, (double)RATE);
    const float high = tone(exact + 2000, 20000, 4700.0, (double)RATE);
    const double x = 3.14159265358979 * 4700.0 / 16000.0;
    TB_TEST_EXPECT_FLOAT_NEAR(high / low, (float)pow(sin(x) / x, 4.0), 0.02f);
    set_value(preset, "soft", 0.0f);
    play(preset, (float)RATE, 60.0f, 2 * SECOND, SECOND, 512, left);
    TB_TEST_EXPECT_FLOAT(tone(left + 2000, 20000, 4700.0, (double)RATE), >, high * 1.4f);
    tb_instrument_preset_destroy(preset);
}

/* ---------------------------------------------------------------------------
 * FM.
 * ------------------------------------------------------------------------- */

/* Operators that are there at once and stay, each at a level in decibels. */
static void hold_operators(tb_instrument_preset *preset, const float *levels)
{
    static const char *const names[4][5] = {
        {"level_1", "multiple_1", "detune_1", "attack_1", "sustain_1"},
        {"level_2", "multiple_2", "detune_2", "attack_2", "sustain_2"},
        {"level_3", "multiple_3", "detune_3", "attack_3", "sustain_3"},
        {"level_4", "multiple_4", "detune_4", "attack_4", "sustain_4"}};
    static const char *const falls[] = {"fall_1", "fall_2", "fall_3", "fall_4"};
    for (size_t index = 0; index < 4; index++)
    {
        set_value(preset, names[index][0], levels[index]);
        set_value(preset, names[index][1], (float)(index + 1));
        set_value(preset, names[index][2], 0.0f);
        set_value(preset, names[index][3], 0.0f);
        set_value(preset, names[index][4], 0.0f);
        set_value(preset, falls[index], 0.0f);
    }
    set_value(preset, "volume", 0.0f);
    set_value(preset, "feedback", 0.0f);
}

TB_TEST(chip, fm_is_its_formula_in_each_arrangement)
{
    /* Who pushes whom, from the manual of the YM2612: a bit for each operator. */
    static const unsigned char pushed_by[8][4] = {{0, 1, 2, 4}, {0, 0, 3, 4}, {0, 0, 2, 5},
                                                  {0, 1, 0, 6}, {0, 1, 0, 4}, {0, 1, 1, 1},
                                                  {0, 1, 0, 0}, {0, 0, 0, 0}};
    static const unsigned char heard[8] = {8, 8, 8, 8, 10, 14, 14, 15};
    static const float levels[] = {-30.0f, -28.0f, -32.0f, -6.0f};
    const float gain = side_gain() * LEVEL;
    tb_instrument_preset *const preset = chip("genesis");
    hold_operators(preset, levels);
    for (size_t algorithm = 0; algorithm < 8; algorithm++)
    {
        TB_TEST_CONTEXT("algorithm %zu", algorithm);
        set_value(preset, "algorithm", (float)algorithm);
        play(preset, (float)RATE, 57.0f, SECOND, 2000, 2000, left);
        size_t count = 0;
        for (size_t index = 0; index < 4; index++)
        {
            count += (size_t)(heard[algorithm] >> index & 1);
        }
        for (size_t frame = 10; frame < 2000; frame += 7)
        {
            double written[4] = {0.0};
            double sum = 0.0;
            for (size_t index = 0; index < 4; index++)
            {
                double phase = 220.0 * (double)(index + 1) * (double)frame / (double)RATE;
                for (size_t other = 0; other < index; other++)
                {
                    phase += (pushed_by[algorithm][index] >> other & 1) != 0 ? 4.0 * written[other]
                                                                             : 0.0;
                }
                written[index] = (double)tb_dsp_gain(levels[index]) * tb_dsp_sine(phase);
                sum += (heard[algorithm] >> index & 1) != 0 ? written[index] : 0.0;
            }
            TB_TEST_REQUIRE(fabs((double)(left[frame] / gain) - sum / sqrt((double)count)) < 2e-4);
        }
    }
    tb_instrument_preset_destroy(preset);
}

TB_TEST(chip, an_operator_falls_evenly_in_decibels)
{
    static const float levels[] = {-96.0f, 0.0f, -96.0f, -96.0f};
    const float gain = side_gain() * LEVEL;
    tb_instrument_preset *const preset = chip("opl");
    hold_operators(preset, levels);
    set_value(preset, "multiple_2", 1.0f);
    set_value(preset, "key_scale", 0.0f);
    set_value(preset, "decay_2", 2.0f);
    set_value(preset, "sustain_2", -24.0f);
    set_value(preset, "release_2", 1.0f);
    play(preset, (float)RATE, 81.0f, SECOND, 2 * SECOND, 4096, left);
    /* 48 dB a second until it is 24 down, where it is held; and 96 dB a second once let go. */
    static const struct
    {
        size_t frame;
        float level;
    } places[] = {{6000, -6.0f}, {12000, -12.0f}, {36000, -24.0f}, {60000, -48.0f}};
    for (size_t index = 0; index < 4; index++)
    {
        const float peak = tb_dsp_peak(left + places[index].frame - 60, 120) / gain;
        TB_TEST_EXPECT_FLOAT_NEAR(tb_dsp_decibels(peak), places[index].level, 0.2f);
    }
    TB_TEST_EXPECT(tb_dsp_peak(left + 90000, 6000) == 0.0f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(chip, the_eight_waves_of_ms_dos_are_theirs)
{
    static const float levels[] = {-96.0f, 0.0f, -96.0f, -96.0f};
    /* Where a turn is at its eighths and a bit, as the data sheet draws it. */
    static const float expected[8][4] = {{0.7071f, 0.7071f, -0.7071f, -0.7071f},
                                         {0.7071f, 0.7071f, 0.0f, 0.0f},
                                         {0.7071f, 0.7071f, 0.7071f, 0.7071f},
                                         {0.7071f, 0.0f, 0.7071f, 0.0f},
                                         {1.0f, -1.0f, 0.0f, 0.0f},
                                         {1.0f, 1.0f, 0.0f, 0.0f},
                                         {1.0f, 1.0f, -1.0f, -1.0f},
                                         {0.0631f, 0.00025f, -0.00025f, -0.0631f}};
    const float gain = side_gain() * LEVEL;
    tb_instrument_preset *const preset = chip("opl");
    hold_operators(preset, levels);
    set_value(preset, "multiple_2", 1.0f);
    for (size_t wave = 0; wave < 8; wave++)
    {
        TB_TEST_CONTEXT("wave %zu", wave);
        set_value(preset, "wave_2", (float)wave);
        /* 60 Hz: 800 frames in a turn. */
        play(preset, (float)RATE, 69.0f + 12.0f * log2f(60.0f / 440.0f), SECOND, 1600, 1600, left);
        for (size_t quarter = 0; quarter < 4; quarter++)
        {
            TB_TEST_EXPECT_FLOAT_NEAR(left[800 + 100 + 200 * quarter] / gain,
                                      expected[wave][quarter], 0.01f);
        }
    }
    tb_instrument_preset_destroy(preset);
}

TB_TEST(chip, grit_is_nine_bits)
{
    tb_instrument_preset *const preset = chip("genesis");
    const float gain = side_gain();
    set_value(preset, "volume", 0.0f);
    set_value(preset, "grit", 1.0f);
    play(preset, (float)RATE, 57.0f, SECOND, 4000, 4000, left);
    for (size_t frame = 0; frame < 4000; frame++)
    {
        const float steps = left[frame] / gain * 256.0f;
        TB_TEST_REQUIRE(fabsf(steps - roundf(steps)) < 0.01f);
    }
    tb_instrument_preset_destroy(preset);
}
