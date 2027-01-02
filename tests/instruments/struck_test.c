/* `drum`, `cymbal` and `sampler`: what is struck, and what was recorded of it. */
#include "instrument_play.h"

static float left[4 * RATE];

/* How much of a sound is above a frequency, as a share of its power. */
static float share_above(const float *samples, size_t count, float frequency)
{
    static float high[4 * RATE];
    tb_filter filter = TB_ZERO;
    const tb_filter_desc desc = {.kind = TB_FILTER_HIGH_PASS, .frequency = frequency};
    double of_high = 0.0;
    double of_all = 1e-20;
    tb_filter_render(&filter, &desc, (float)RATE, NULL, samples, high, count);
    for (size_t frame = 0; frame < count; frame++)
    {
        of_high += (double)high[frame] * (double)high[frame];
        of_all += (double)samples[frame] * (double)samples[frame];
    }
    return (float)(of_high / of_all);
}

TB_TEST(drum, a_skin_falls_to_its_note_and_rings_out)
{
    tb_instrument_preset *const preset = preset_of_type("drum");
    set_value(preset, "volume", 0.0f);
    set_value(preset, "drop", 24.0f);
    set_value(preset, "drop_time", 0.1f);
    set_value(preset, "skin_decay", 1.0f);
    set_value(preset, "click", 0.0f);
    /* It is let go at once, and sounds on. */
    play(preset, (float)RATE, 36.0f, 10, SECOND + 24000, 512, left);
    size_t crossings[2] = {0};
    for (size_t frame = 1; frame < 2000; frame++)
    {
        crossings[0] += left[frame - 1] < 0.0f && left[frame] >= 0.0f ? 1u : 0u;
        crossings[1] += left[24000 + frame - 1] < 0.0f && left[24000 + frame] >= 0.0f ? 1u : 0u;
    }
    TB_TEST_EXPECT_UINT(crossings[0], >, 2 * crossings[1]);
    const double low = (double)tb_dsp_note_frequency(36.0f);
    TB_TEST_EXPECT_FLOAT(tone(left + 24000, 12000, low, (double)RATE), >, 0.01f);
    TB_TEST_EXPECT(tb_dsp_peak(left + SECOND + 200, 20000) == 0.0f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(drum, noise_is_wires_or_a_brush)
{
    tb_instrument_preset *const preset = preset_of_type("drum");
    set_value(preset, "volume", 0.0f);
    set_value(preset, "click", 0.0f);
    play(preset, (float)RATE, 55.0f, SECOND, 9600, 512, left);
    const float skin = share_above(left, 9600, 2000.0f);
    set_value(preset, "noise", 1.0f);
    play(preset, (float)RATE, 55.0f, SECOND, 9600, 512, left);
    TB_TEST_EXPECT_FLOAT(share_above(left, 9600, 2000.0f), >, 10.0f * skin);
    /* A brush swells. */
    set_value(preset, "skin", 0.0f);
    set_value(preset, "noise_attack", 0.1f);
    play(preset, (float)RATE, 55.0f, SECOND, 9600, 512, left);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + 4000, 1000), >, 3.0f * tb_dsp_peak(left, 500));
    tb_instrument_preset_destroy(preset);
}

TB_TEST(cymbal, it_rings_with_the_same_tones_at_every_strike)
{
    tb_instrument_preset *const preset = preset_of_type("cymbal");
    static float again[2 * RATE];
    set_value(preset, "volume", 0.0f);
    set_value(preset, "stick", 0.0f);
    set_value(preset, "wash", 0.0f);
    set_value(preset, "tones", 4.0f);
    play(preset, (float)RATE, 72.0f, 10, SECOND, 512, left);
    /* The loudest of a few tones is where it was, and is elsewhere on another cymbal. */
    double loudest = 0.0;
    float most = 0.0f;
    for (double frequency = 400.0; frequency < 14000.0; frequency += 5.0)
    {
        const float there = tone(left, 9600, frequency, (double)RATE);
        loudest = there > most ? frequency : loudest;
        most = fmaxf(there, most);
    }
    TB_TEST_EXPECT_FLOAT(most, >, 0.02f);
    play(preset, (float)RATE, 72.0f, 10, SECOND, 512, again);
    TB_TEST_EXPECT_FLOAT(tone(again, 9600, loudest, (double)RATE), >, 0.5f * most);
    set_value(preset, "character", 2.0f);
    play(preset, (float)RATE, 72.0f, 10, SECOND, 512, again);
    TB_TEST_EXPECT_FLOAT(tone(again, 9600, loudest, (double)RATE), <, 0.5f * most);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(cymbal, highs_die_first_and_a_foot_closes_it)
{
    tb_instrument_preset *const preset = preset_of_type("cymbal");
    set_value(preset, "volume", 0.0f);
    play(preset, (float)RATE, 60.0f, 10, 2 * SECOND, 512, left);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, 2 * SECOND), <, 1.5f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + SECOND, SECOND), >, 0.005f);
    TB_TEST_EXPECT_FLOAT(share_above(left, 4800, 5000.0f), >,
                         share_above(left + SECOND, 24000, 5000.0f));
    /* On its bell, fewer tones are louder. */
    set_value(preset, "bell", 1.0f);
    play(preset, (float)RATE, 60.0f, 10, 2 * SECOND, 512, left);
    const double low = (double)tb_dsp_note_frequency(60.0f);
    TB_TEST_EXPECT_FLOAT(tone(left + 2000, 20000, low, (double)RATE), >, 0.02f);
    set_value(preset, "release", 0.05f);
    play(preset, (float)RATE, 60.0f, 4800, 2 * SECOND, 512, left);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + 4000, 800), >, 0.05f);
    TB_TEST_EXPECT(tb_dsp_peak(left + 4800 + 2500, SECOND) == 0.0f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(sampler, recordings_play_at_their_pitch_round_their_loop)
{
    static float recorded[2][4000];
    tb_instrument_preset *const preset = preset_of_type("sampler");
    for (size_t index = 0; index < 4000; index++)
    {
        recorded[0][index] = 0.5f * (float)tb_dsp_sine((double)index * 200.0 / 16000.0);
        recorded[1][index] = 0.5f * (float)tb_dsp_sine((double)index * 1000.0 / 16000.0);
    }
    tb_instrument_sample sample = {.name = "low",
                                   .samples = recorded[0],
                                   .count = 4000,
                                   .rate = 16000.0f,
                                   .root = 48.0f,
                                   .high_note = 60.0f};
    TB_TEST_REQUIRE(tb_instrument_preset_add_sample(preset, 0, &sample) == TB_INSTRUMENT_OK);
    sample.name = "high";
    sample.samples = recorded[1];
    sample.low_note = 60.5f;
    sample.high_note = 127.0f;
    sample.root = 72.0f;
    sample.loop_start = 1600;
    sample.loop_end = 3200;
    TB_TEST_REQUIRE(tb_instrument_preset_add_sample(preset, 0, &sample) == TB_INSTRUMENT_OK);
    /* An octave down it lasts twice as long, and then it is over. */
    play(preset, (float)RATE, 36.0f, 2 * SECOND, SECOND, 512, left);
    TB_TEST_EXPECT_FLOAT(tone(left + 1000, 20000, 100.0, (double)RATE), >, 0.02f);
    TB_TEST_EXPECT(tb_dsp_peak(left + 24800, 20000) == 0.0f);
    /* One with a loop sounds for as long as it is held, without a seam. */
    play(preset, (float)RATE, 74.0f, 3 * SECOND, 4 * SECOND, 512, left);
    const double high = 1000.0 * exp2(2.0 / 12.0);
    const float there = tone(left + 1000, 20000, high, (double)RATE);
    TB_TEST_EXPECT_FLOAT_NEAR(tone(left + 2 * SECOND, 20000, high, (double)RATE) / there, 1.0f,
                              0.001f);
    for (size_t frame = 2000; frame < 2 * SECOND; frame++)
    {
        TB_TEST_REQUIRE(fabsf(left[frame] - left[frame - 1]) < 0.2f * there * 4.0f);
    }
    TB_TEST_EXPECT(tb_dsp_peak(left + 3 * SECOND + 4800, 20000) == 0.0f);
    /* A soft note is duller where it is asked to be, and a drum is not let go. */
    set_value(preset, "cutoff", 300.0f);
    play(preset, (float)RATE, 74.0f, 3 * SECOND, 30000, 512, left);
    TB_TEST_EXPECT_FLOAT(tone(left + 1000, 20000, high, (double)RATE), <, 0.15f * there);
    set_value(preset, "one_shot", 1.0f);
    play(preset, (float)RATE, 48.0f, 10, SECOND, 512, left);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + 10000, 1000), >, 0.02f);
    tb_instrument_preset_destroy(preset);
}
