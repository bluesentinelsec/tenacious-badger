/* What tests of kinds of instruments share: a preset of one, its parameters by name, a note played
 * for some frames, and how much of a tone there is in what was heard. */
#ifndef TB_TEST_INSTRUMENT_PLAY_H
#define TB_TEST_INSTRUMENT_PLAY_H

#include "badger/dsp.h"
#include "badger/instrument.h"
#include "badger/str.h"
#include "badger/test.h"

#include <math.h>

#define RATE 48000
#define SECOND ((size_t)RATE)
/* What a wave is scaled by in the engine's chips. */
#define CHIP_LEVEL 0.6f

/* What a note is heard as on the right, which tests pass over. */
static float right[4 * RATE];

static inline tb_instrument_preset *preset_of_type(const char *type)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    tb_instrument_preset *preset = NULL;
    TB_TEST_REQUIRE(tb_instrument_preset_create(types, type, NULL, &preset) == TB_INSTRUMENT_OK);
    tb_instrument_types_destroy(types);
    return preset;
}

static inline size_t number_of(const tb_instrument_preset *preset, const char *name)
{
    const size_t index = tb_instrument_preset_find(preset, name);
    TB_TEST_REQUIRE(index < tb_instrument_preset_parameter_count(preset));
    return index;
}

static inline void set_value(tb_instrument_preset *preset, const char *name, float value)
{
    tb_instrument_preset_set(preset, number_of(preset, name), value);
}

static inline void set_choice(tb_instrument_preset *preset, const char *name, const char *choice)
{
    const size_t index = number_of(preset, name);
    const tb_sound_parameter *const parameter = tb_instrument_preset_parameter(preset, index, NULL);
    float value = 0.0f;
    TB_TEST_REQUIRE(tb_sound_parameter_choice(parameter, choice, tb_str_length(choice), &value));
    tb_instrument_preset_set(preset, index, value);
}

/* As loud as can be from its first frame, in the middle, and not turned down. */
static inline void make_plain(tb_instrument_preset *preset)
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
static inline void play(const tb_instrument_preset *preset, float rate, float note, size_t held,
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
static inline float side_gain(void)
{
    float heard[400] = {0};
    tb_instrument_preset *const preset = preset_of_type("nes");
    make_plain(preset);
    set_choice(preset, "wave", "pulse_50");
    play(preset, (float)RATE, 12.0f, SECOND, 400, 400, heard);
    const float gain = fabsf(heard[200]) / CHIP_LEVEL;
    tb_instrument_preset_destroy(preset);
    TB_TEST_REQUIRE(gain > 0.1f);
    return gain;
}

/* How much of a frequency there is. */
static inline float tone(const float *samples, size_t count, double frequency, double rate)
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

#endif
