/* What holds for every kind of instrument that the engine has, whatever it sounds like. */
#include "instrument_play.h"

static float left[4 * RATE];
static float again[4 * RATE];

static size_t count_types(void)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    const size_t count = tb_instrument_types_count(types);
    tb_instrument_types_destroy(types);
    return count;
}

static const char *name_of(size_t type)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    const char *const name = tb_instrument_types_at(types, type)->name;
    tb_instrument_types_destroy(types);
    return name;
}

static bool is_in_tune(size_t type)
{
    return !tb_str_equal(name_of(type), "drum") && !tb_str_equal(name_of(type), "cymbal");
}

TB_TEST(instrument_type, each_is_in_tune_at_every_rate)
{
    static const float rates[] = {44100.0f, 48000.0f, 96000.0f};
    for (size_t type = 0; type < count_types(); type++)
    {
        tb_instrument_preset *const preset = preset_of_type(name_of(type));
        for (size_t rate = 0; rate < 3 && is_in_tune(type); rate++)
        {
            TB_TEST_CONTEXT("%s at %.0f", name_of(type), (double)rates[rate]);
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

TB_TEST(instrument_type, blocks_change_nothing_and_a_note_ends_in_silence)
{
    for (size_t type = 0; type < count_types(); type++)
    {
        tb_instrument_preset *const preset = preset_of_type(name_of(type));
        TB_TEST_CONTEXT("%s", name_of(type));
        if (tb_str_equal(name_of(type), "cymbal"))
        {
            /* It rings on when it is let go, unless a hand closes it. */
            set_value(preset, "release", 0.1f);
        }
        play(preset, (float)RATE, 50.3f, 7001, SECOND, SECOND, left);
        play(preset, (float)RATE, 50.3f, 7001, SECOND, 77, again);
        TB_TEST_EXPECT_BYTES(left, again, SECOND * sizeof(float));
        TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, 7000), >, 0.02f);
        TB_TEST_EXPECT(tb_dsp_peak(left + SECOND - 1000, 1000) == 0.0f);
        tb_instrument_preset_destroy(preset);
    }
}

TB_TEST(instrument_type, a_preset_of_each_is_the_same_from_either_form)
{
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    for (size_t type = 0; type < count_types(); type++)
    {
        tb_instrument_preset *const preset = preset_of_type(name_of(type));
        const size_t count = tb_instrument_preset_parameter_count(preset);
        TB_TEST_CONTEXT("%s", name_of(type));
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

TB_TEST(instrument_type, no_setting_makes_what_is_no_sound)
{
    for (size_t type = 0; type < count_types(); type++)
    {
        tb_instrument_preset *const preset = preset_of_type(name_of(type));
        const size_t count = tb_instrument_preset_parameter_count(preset);
        uint32_t random = 7;
        for (size_t round = 0; round < 60; round++)
        {
            TB_TEST_CONTEXT("%s, round %zu", name_of(type), round);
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
