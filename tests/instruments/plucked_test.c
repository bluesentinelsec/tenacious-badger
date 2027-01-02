/* `plucked`: that a model of a string is in tune, and does what strings do. */
#include "instrument_play.h"

static float left[4 * RATE];

/* A string that is heard as it is: no pickup, no tone control, nothing but the string. */
static tb_instrument_preset *bare_string(void)
{
    tb_instrument_preset *const preset = preset_of_type("plucked");
    set_value(preset, "pickup", 0.0f);
    set_value(preset, "tone", 16000.0f);
    set_value(preset, "tone_resonance", 0.7f);
    set_value(preset, "stiffness", 0.0f);
    set_value(preset, "pick_noise", 0.0f);
    set_value(preset, "volume", 0.0f);
    return preset;
}

/* The frequency of a tone that is near one, from how far its phase turns in some frames. */
static double exact_tone(const float *samples, double near, double rate)
{
    const size_t count = (size_t)(12.0 * rate / near);
    const size_t apart = (size_t)(4.0 * rate / near);
    double phases[2] = {0.0};
    for (size_t part = 0; part < 2; part++)
    {
        double sine = 0.0;
        double cosine = 0.0;
        for (size_t frame = 0; frame < count; frame++)
        {
            const double window = 0.5 + 0.5 * tb_dsp_sine((double)frame / (double)count - 0.25);
            const double turns = near * (double)(frame + part * apart) / rate;
            const double sample = (double)samples[frame + part * apart] * window;
            sine += sample * tb_dsp_sine(turns);
            cosine += sample * tb_dsp_sine(turns + 0.25);
        }
        phases[part] = atan2(cosine, sine) / 6.283185307179586;
    }
    return near + remainder(phases[1] - phases[0], 1.0) * rate / (double)apart;
}

static double cents_off(const tb_instrument_preset *preset, float note, float rate)
{
    const double wanted = (double)tb_dsp_note_frequency(note);
    const size_t frames = (size_t)(18.0 * (double)rate / wanted);
    play(preset, rate, note, SECOND * 4, frames, 512, left);
    return 1200.0 *
           log2(exact_tone(left + (size_t)(2.0 * (double)rate / wanted), wanted, (double)rate) /
                wanted);
}

TB_TEST(plucked, strings_are_in_tune)
{
    static const float rates[] = {44100.0f, 48000.0f, 96000.0f};
    tb_instrument_preset *const preset = preset_of_type("plucked");
    /* From the low B of a bass to the last fret of a guitar, however stiff and dull. */
    for (float note = 23.0f; note < 89.0f; note += 5.37f)
    {
        for (size_t rate = 0; rate < 3; rate++)
        {
            TB_TEST_CONTEXT("note %.2f at %.0f", (double)note, (double)rates[rate]);
            TB_TEST_EXPECT_FLOAT((float)fabs(cents_off(preset, note, rates[rate])), <, 2.0f);
        }
    }
    set_value(preset, "stiffness", 1.0f);
    set_value(preset, "brightness", 0.1f);
    TB_TEST_EXPECT_FLOAT((float)fabs(cents_off(preset, 33.0f, 48000.0f)), <, 2.0f);
    TB_TEST_EXPECT_FLOAT((float)fabs(cents_off(preset, 64.0f, 48000.0f)), <, 2.0f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(plucked, every_string_is_about_as_loud)
{
    tb_instrument_preset *const preset = preset_of_type("plucked");
    float loudest = 0.0f;
    float softest = 100.0f;
    set_value(preset, "volume", 0.0f);
    for (float note = 28.0f; note < 89.0f; note += 4.0f)
    {
        play(preset, (float)RATE, note, SECOND, 12000, 512, left);
        const float peak = tb_dsp_peak(left, 12000);
        loudest = fmaxf(loudest, peak);
        softest = fminf(softest, peak);
    }
    TB_TEST_EXPECT_FLOAT(loudest, <, 1.5f);
    TB_TEST_EXPECT_FLOAT(softest, >, 0.2f);
    TB_TEST_EXPECT_FLOAT(loudest / softest, <, 4.0f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(plucked, it_falls_as_it_is_told_and_its_highs_sooner)
{
    tb_instrument_preset *const preset = bare_string();
    set_value(preset, "decay", 4.0f);
    play(preset, (float)RATE, 40.0f, 4 * SECOND, 3 * SECOND, 512, left);
    const double low = (double)tb_dsp_note_frequency(40.0f);
    const float early = tb_dsp_decibels(tone(left + 4800, 24000, low, (double)RATE));
    const float late = tb_dsp_decibels(tone(left + 4800 + 96000, 24000, low, (double)RATE));
    /* 60 dB in 4 seconds is 30 in two. */
    TB_TEST_EXPECT_FLOAT_NEAR(early - late, 30.0f, 1.0f);
    const float early_high = tb_dsp_decibels(tone(left + 4800, 24000, 15.0 * low, (double)RATE));
    const float late_high =
        tb_dsp_decibels(tone(left + 4800 + 96000, 24000, 15.0 * low, (double)RATE));
    TB_TEST_EXPECT_FLOAT(early_high - late_high, >, 33.0f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(plucked, a_node_is_not_heard)
{
    tb_instrument_preset *const preset = bare_string();
    const double low = (double)tb_dsp_note_frequency(45.0f);
    /* Plucked in the middle, it has no even tones. */
    set_value(preset, "pick_position", 0.5f);
    play(preset, (float)RATE, 45.0f, SECOND, 30000, 512, left);
    const float first = tone(left + 2000, 24000, low, (double)RATE);
    TB_TEST_EXPECT_FLOAT(tone(left + 2000, 24000, 2.0 * low, (double)RATE), <, first * 0.02f);
    TB_TEST_EXPECT_FLOAT(tone(left + 2000, 24000, 3.0 * low, (double)RATE), >, first * 0.2f);
    /* Heard at a fifth of it, it has no fifth. */
    set_value(preset, "pick_position", 0.13f);
    set_value(preset, "pickup", 1.0f);
    set_value(preset, "pickup_position", 0.2f);
    play(preset, (float)RATE, 45.0f, SECOND, 30000, 512, left);
    TB_TEST_EXPECT_FLOAT(tone(left + 2000, 24000, 5.0 * low, (double)RATE), <,
                         0.02f * tone(left + 2000, 24000, 4.0 * low, (double)RATE));
    tb_instrument_preset_destroy(preset);
}

/* Play a note of some articulation and velocity. */
static void play_as(const tb_instrument_preset *preset, tb_articulation articulation,
                    float velocity, size_t frames)
{
    tb_instrument *instrument = NULL;
    tb_music_event event = tb_music_note_on(0, 1, 52.0f, velocity);
    event.articulation = articulation;
    TB_TEST_REQUIRE(tb_instrument_create(preset, (float)RATE, NULL, &instrument) ==
                    TB_INSTRUMENT_OK);
    tb_instrument_render(instrument, &event, 1, left, right, frames);
    tb_instrument_destroy(instrument);
}

TB_TEST(plucked, how_it_is_played_is_heard)
{
    tb_instrument_preset *const preset = preset_of_type("plucked");
    const double low = (double)tb_dsp_note_frequency(52.0f);
    /* Harder is brighter. */
    float shares[2] = {0.0f};
    for (size_t hard = 0; hard < 2; hard++)
    {
        play_as(preset, TB_ARTICULATION_NORMAL, hard == 0 ? 0.2f : 1.0f, 24000);
        shares[hard] =
            tone(left, 20000, 11.0 * low, (double)RATE) / tone(left, 20000, low, (double)RATE);
    }
    TB_TEST_EXPECT_FLOAT(shares[1], >, 2.0f * shares[0]);
    /* Under a palm it is short, and softer still when it is a ghost. */
    const float open = tb_dsp_peak(left + 20000, 4000);
    play_as(preset, TB_ARTICULATION_MUTE, 1.0f, 24000);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + 20000, 4000), <, open * 0.1f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, 4000), >, 0.1f);
    play_as(preset, TB_ARTICULATION_GHOST, 1.0f, 24000);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + 20000, 4000), <, open * 0.01f);
    /* Touched in the middle, it sounds an octave up. */
    play_as(preset, TB_ARTICULATION_HARMONIC, 1.0f, 24000);
    TB_TEST_EXPECT_FLOAT(tone(left + 2000, 20000, low, (double)RATE), <,
                         0.02f * tone(left + 2000, 20000, 2.0 * low, (double)RATE));
    tb_instrument_preset_destroy(preset);
}

TB_TEST(plucked, feedback_holds_a_note_and_no_more)
{
    tb_instrument_preset *const preset = preset_of_type("plucked");
    set_value(preset, "volume", 0.0f);
    set_value(preset, "decay", 3.0f);
    set_value(preset, "feedback", 1.0f);
    play(preset, (float)RATE, 64.0f, 3 * SECOND, 4 * SECOND, 512, left);
    const float held = tb_dsp_peak(left + 2 * SECOND, 20000);
    TB_TEST_EXPECT_FLOAT(held, >, 0.05f);
    TB_TEST_EXPECT_FLOAT(held, <, 1.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_dsp_peak(left + 2 * SECOND + 24000, 20000) / held, 1.0f, 0.2f);
    /* Let go, it is over. */
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + 4 * SECOND - 12000, 12000), <, 0.001f);
    tb_instrument_preset_destroy(preset);
}

TB_TEST(plucked, a_bend_is_smooth)
{
    tb_instrument_preset *const preset = bare_string();
    tb_instrument *instrument = NULL;
    tb_music_event events[65] = {{TB_MUSIC_NOTE_ON}};
    set_value(preset, "hardness", 0.0f);
    events[0] = tb_music_note_on(0, 1, 52.0f, 0.5f);
    for (size_t index = 0; index < 64; index++)
    {
        events[index + 1] = tb_music_control((uint32_t)(12000 + 375 * index), TB_MUSIC_BEND,
                                             2.0f * (float)(index + 1) / 64.0f);
    }
    TB_TEST_REQUIRE(tb_instrument_create(preset, (float)RATE, NULL, &instrument) ==
                    TB_INSTRUMENT_OK);
    tb_instrument_render(instrument, events, 65, left, right, SECOND);
    float steepest = 0.0f;
    float steepest_bent = 0.0f;
    for (size_t frame = 9000; frame < SECOND; frame++)
    {
        const float step = fabsf(left[frame] - left[frame - 1]);
        steepest = frame < 12000 ? fmaxf(steepest, step) : steepest;
        steepest_bent = frame >= 12000 ? fmaxf(steepest_bent, step) : steepest_bent;
    }
    TB_TEST_EXPECT_FLOAT(steepest_bent, <, 1.3f * steepest);
    const double bent = (double)tb_dsp_note_frequency(54.0f);
    TB_TEST_EXPECT_FLOAT(
        (float)fabs(1200.0 * log2(exact_tone(left + 38000, bent, (double)RATE) / bent)), <, 3.0f);
    tb_instrument_destroy(instrument);
    tb_instrument_preset_destroy(preset);
}
