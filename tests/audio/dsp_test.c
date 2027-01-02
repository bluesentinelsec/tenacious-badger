/* badger/dsp.h: what each part sounds is measured, not listened to. Waves are checked for what they
 * hold at each multiple of their frequency and for what folds back between them; filters for how
 * loud a tone leaves them; envelopes frame by frame; and every part for giving the same bits
 * whatever the size of the blocks it is asked for. */
#include "badger/dsp.h"
#include "badger/test.h"

#include <math.h>
#include <string.h>

#define RATE 48000
#define TWO_PI 6.283185307179586

static float wave[RATE];
static float other[RATE];
static float control[RATE];

/* How much of a tone of a whole number of hertz a second of samples holds: the tone's amplitude. */
static double tone_in(const float *samples, size_t hertz)
{
    double real = 0.0;
    double imaginary = 0.0;
    for (size_t frame = 0; frame < RATE; frame++)
    {
        const double angle = TWO_PI * (double)((hertz * frame) % RATE) / (double)RATE;
        real += (double)samples[frame] * cos(angle);
        imaginary += (double)samples[frame] * sin(angle);
    }
    return 2.0 * sqrt(real * real + imaginary * imaginary) / (double)RATE;
}

static double power_of(const float *samples, size_t count)
{
    double sum = 0.0;
    for (size_t frame = 0; frame < count; frame++)
    {
        sum += (double)samples[frame] * (double)samples[frame];
    }
    return sum / (double)count;
}

static double decibels(double ratio)
{
    return 20.0 * log10(ratio);
}

static void sound(tb_wave kind, float frequency, float duty)
{
    tb_oscillator oscillator = TB_ZERO;
    const tb_oscillator_desc desc = {.wave = kind, .frequency = frequency, .duty = duty};
    tb_oscillator_render(&oscillator, &desc, (float)RATE, NULL, NULL, wave, RATE);
}

TB_TEST(dsp, a_sine_is_the_c_library_s)
{
    for (int step = -4000; step <= 4000; step++)
    {
        const double turns = (double)step / 1000.0 + 0.0003;
        TB_TEST_REQUIRE(fabs(tb_dsp_sine(turns) - sin(TWO_PI * turns)) < 2e-9);
    }
    TB_TEST_EXPECT(tb_dsp_sine(0.0) == 0.0);
    TB_TEST_EXPECT(fabs(tb_dsp_sine(0.25) - 1.0) < 1e-9);
}

TB_TEST(dsp, notes_levels_and_beats_are_converted)
{
    TB_TEST_EXPECT(fabs((double)tb_dsp_note_frequency(69.0f) - 440.0) < 1e-4);
    TB_TEST_EXPECT(fabs((double)tb_dsp_note_frequency(60.0f) - 261.6256) < 1e-3);
    TB_TEST_EXPECT(fabs((double)tb_dsp_note_frequency(69.5f) - 452.8930) < 1e-3);
    TB_TEST_EXPECT(fabs((double)tb_dsp_gain(-6.0206f) - 0.5) < 1e-5);
    TB_TEST_EXPECT_FLOAT(tb_dsp_gain(-120.0f), ==, 0.0f);
    TB_TEST_EXPECT(fabs((double)tb_dsp_decibels(-0.5f) + 6.0206) < 1e-4);
    TB_TEST_EXPECT_FLOAT(tb_dsp_decibels(0.0f), ==, -120.0f);
    /* An eighth note at 120 beats a minute comes four times a second. */
    TB_TEST_EXPECT_FLOAT(tb_dsp_beat_frequency(0.5f, 120.0f), ==, 4.0f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_beat_frequency(0.0f, 120.0f), ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_beat_frequency(1.0f, -1.0f), ==, 0.0f);
}

TB_TEST(dsp, buffers_are_mixed_scaled_and_cleaned)
{
    float to[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    const float from[4] = {1.0f, -1.0f, 0.5f, 0.0f};
    float frames[6] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    float dirty[4] = {NAN, INFINITY, -0.25f, -INFINITY};
    tb_dsp_mix(to, from, 2.0f, 4);
    TB_TEST_EXPECT_FLOAT(to[0], ==, 3.0f);
    TB_TEST_EXPECT_FLOAT(to[1], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(to[2], ==, 4.0f);
    tb_dsp_scale(to, 0.5f, 4);
    TB_TEST_EXPECT_FLOAT(to[3], ==, 2.0f);
    tb_dsp_multiply(to, from, 4);
    TB_TEST_EXPECT_FLOAT(to[2], ==, 1.0f);
    tb_dsp_mix_channel(frames, 2, 1, from, 1.0f, 3);
    TB_TEST_EXPECT_FLOAT(frames[1], ==, 2.0f);
    TB_TEST_EXPECT_FLOAT(frames[3], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(frames[4], ==, 1.0f);
    TB_TEST_EXPECT_UINT(tb_dsp_clean(dirty, 4), ==, 3);
    TB_TEST_EXPECT_FLOAT(dirty[0], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(dirty, 4), ==, 0.25f);
    tb_dsp_clear(dirty, 4);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(dirty, 4), ==, 0.0f);
    /* No frames need no arrays. */
    tb_dsp_clear(NULL, 0);
    tb_dsp_mix(NULL, NULL, 1.0f, 0);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(NULL, 0), ==, 0.0f);
}

/* What is in a wave, up to 10 kHz, at no multiple of its frequency: decibels below the wave. */
static double folded_low(size_t hertz)
{
    double wrong = 0.0;
    for (size_t tone = 25; tone < 10000; tone += 25)
    {
        const double amplitude = tone % hertz == 0 ? 0.0 : tone_in(wave, tone);
        wrong += 0.5 * amplitude * amplitude;
    }
    return 10.0 * log10(wrong / power_of(wave, RATE) + 1e-15);
}

/* The same of the whole band. */
static double folded(size_t hertz)
{
    const double whole = power_of(wave, RATE);
    double mean = 0.0;
    double right = 0.0;
    for (size_t frame = 0; frame < RATE; frame++)
    {
        mean += (double)wave[frame] / (double)RATE;
    }
    right = mean * mean;
    for (size_t harmonic = hertz; harmonic < RATE / 2; harmonic += hertz)
    {
        const double amplitude = tone_in(wave, harmonic);
        right += 0.5 * amplitude * amplitude;
    }
    return 10.0 * log10((whole - right > 1e-14 ? whole - right : 1e-14) / whole);
}

TB_TEST(dsp, waves_hold_the_harmonics_of_their_shape)
{
    sound(TB_WAVE_SINE, 1000.0f, 0.0f);
    TB_TEST_EXPECT(fabs(tone_in(wave, 1000) - 1.0) < 1e-5);
    TB_TEST_EXPECT(folded(1000) < -100.0);
    sound(TB_WAVE_SAWTOOTH, 200.0f, 0.0f);
    for (size_t harmonic = 1; harmonic <= 10; harmonic++)
    {
        const double right = 2.0 / (TWO_PI * 0.5 * (double)harmonic);
        TB_TEST_EXPECT(fabs(decibels(tone_in(wave, 200 * harmonic) / right)) < 0.1);
    }
    sound(TB_WAVE_SQUARE, 200.0f, 0.0f);
    TB_TEST_EXPECT(fabs(tone_in(wave, 200) - 4.0 / (TWO_PI * 0.5)) < 1e-3);
    TB_TEST_EXPECT(tone_in(wave, 400) < 1e-3);
    sound(TB_WAVE_TRIANGLE, 200.0f, 0.0f);
    TB_TEST_EXPECT(fabs(tone_in(wave, 200) - 8.0 / (TWO_PI * TWO_PI * 0.25)) < 1e-3);
    TB_TEST_EXPECT(fabs(tone_in(wave, 600) - 8.0 / (TWO_PI * TWO_PI * 0.25 * 9.0)) < 1e-3);
    /* A pulse that is high a quarter of the time lacks each fourth harmonic. */
    sound(TB_WAVE_SQUARE, 200.0f, 0.25f);
    TB_TEST_EXPECT(tone_in(wave, 400) > 0.6);
    TB_TEST_EXPECT(tone_in(wave, 800) < 1e-3);
}

TB_TEST(dsp, little_of_a_wave_folds_back)
{
    static const struct
    {
        tb_wave kind;
        float frequency;
        double most;
        double most_low;
    } rows[] = {{TB_WAVE_SAWTOOTH, 1100.0f, -40.0, -80.0},
                {TB_WAVE_SQUARE, 1100.0f, -43.0, -80.0},
                {TB_WAVE_TRIANGLE, 1100.0f, -70.0, -110.0},
                {TB_WAVE_SAWTOOTH, 125.0f, -100.0, -140.0},
                {TB_WAVE_SAWTOOTH, 4400.0f, -34.0, -74.0}};
    for (size_t row = 0; row < TB_TEST_COUNT_OF(rows); row++)
    {
        sound(rows[row].kind, rows[row].frequency, 0.0f);
        const size_t hertz = (size_t)rows[row].frequency;
        const double all = folded(hertz);
        const double low = folded_low(hertz);
        TB_TEST_CONTEXT("row %zu: %f dB, %f dB below 10 kHz", row, all, low);
        TB_TEST_EXPECT(all < rows[row].most);
        TB_TEST_EXPECT(low < rows[row].most_low);
    }
}

TB_TEST(dsp, an_oscillator_begins_where_it_says_and_takes_any_setting)
{
    static const float starts[] = {0.0f, 0.0f, -1.0f, 1.0f};
    tb_oscillator oscillator = TB_ZERO;
    for (size_t kind = 0; kind < 4; kind++)
    {
        sound((tb_wave)kind, 20.0f, 0.0f);
        TB_TEST_EXPECT(fabs((double)(wave[3] - starts[kind])) < 0.01);
    }
    for (size_t kind = 0; kind < 4; kind++)
    {
        const float extremes[] = {-5.0f, 0.0f, 1e-10f, 23999.0f, 24000.0f, 1e9f, NAN, INFINITY};
        for (size_t index = 0; index < TB_TEST_COUNT_OF(extremes); index++)
        {
            sound((tb_wave)kind, extremes[index], extremes[index]);
            TB_TEST_EXPECT(tb_dsp_peak(wave, RATE) <= 1.3f);
            TB_TEST_EXPECT_UINT(tb_dsp_clean(wave, RATE), ==, 0);
        }
    }
    sound(TB_WAVE_SINE, 24000.0f, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(wave, RATE), ==, 0.0f);
    oscillator.phase = (double)NAN;
    const tb_oscillator_desc slow = {.frequency = 100.0f};
    tb_oscillator_render(&oscillator, &slow, 0.0f, NULL, NULL, wave, 10);
    TB_TEST_EXPECT_UINT(tb_dsp_clean(wave, 10), ==, 0);
}

TB_TEST(dsp, signals_move_an_oscillator)
{
    tb_oscillator oscillator = TB_ZERO;
    const tb_oscillator_desc desc = {.wave = TB_WAVE_SINE, .frequency = 1000.0f};
    for (size_t frame = 0; frame < RATE; frame++)
    {
        control[frame] = 2.0f;
    }
    tb_oscillator_render(&oscillator, &desc, (float)RATE, control, NULL, wave, RATE);
    TB_TEST_EXPECT(tone_in(wave, 2000) > 0.999);
    /* Shifted by a sine of index 1, in radians, it holds the Bessel functions of 1. */
    for (size_t frame = 0; frame < RATE; frame++)
    {
        control[frame] = (float)(tb_dsp_sine(100.0 * (double)frame / RATE) / TWO_PI);
    }
    oscillator.phase = 0.0;
    tb_oscillator_render(&oscillator, &desc, (float)RATE, NULL, control, wave, RATE);
    TB_TEST_EXPECT(fabs(tone_in(wave, 1000) - 0.7652) < 1e-3);
    TB_TEST_EXPECT(fabs(tone_in(wave, 1100) - 0.4401) < 1e-3);
    TB_TEST_EXPECT(fabs(tone_in(wave, 900) - 0.4401) < 1e-3);
}

TB_TEST(dsp, noise_is_its_seed_s_and_has_its_color)
{
    tb_noise noise = TB_ZERO;
    double low = 0.0;
    double high = 0.0;
    tb_noise_start(&noise, 7);
    tb_noise_render(&noise, TB_NOISE_WHITE, wave, RATE);
    tb_noise_start(&noise, 7);
    tb_noise_render(&noise, TB_NOISE_WHITE, other, RATE);
    TB_TEST_EXPECT(memcmp(wave, other, sizeof(wave)) == 0);
    tb_noise_start(&noise, 8);
    tb_noise_render(&noise, TB_NOISE_WHITE, other, RATE);
    TB_TEST_EXPECT(memcmp(wave, other, sizeof(wave)) != 0);
    /* Even numbers from -1 to 1 have a power of a third. */
    TB_TEST_EXPECT(fabs(power_of(wave, RATE) - 1.0 / 3.0) < 0.01);
    TB_TEST_EXPECT(tb_dsp_peak(wave, RATE) <= 1.0f);
    tb_noise_start(&noise, 7);
    tb_noise_render(&noise, TB_NOISE_PINK, wave, RATE);
    for (size_t tone = 0; tone < 200; tone++)
    {
        const double quiet = tone_in(wave, 200 + tone);
        const double loud = tone_in(wave, 3200 + tone * 2);
        low += quiet * quiet;
        high += loud * loud;
    }
    /* Four octaves up it has 12 dB less in each hertz. */
    TB_TEST_CONTEXT("%f dB", 10.0 * log10(low / high));
    TB_TEST_EXPECT(fabs(10.0 * log10(low / high) - 12.3) < 2.0);
}

TB_TEST(dsp, an_envelope_keeps_its_times_to_the_frame)
{
    const tb_envelope_desc desc = {.delay = 0.01f,
                                   .attack = 0.02f,
                                   .hold = 0.01f,
                                   .decay = 0.03f,
                                   .sustain = 0.5f,
                                   .release = 0.05f};
    tb_envelope envelope = TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_envelope_render(&envelope, &desc, 1000.0f, wave, 10), ==, 0);
    tb_envelope_release(&envelope, &desc, 1000.0f);
    TB_TEST_EXPECT_UINT(envelope.stage, ==, TB_ENVELOPE_IDLE);
    tb_envelope_start(&envelope, &desc, 1000.0f);
    TB_TEST_EXPECT_UINT(tb_envelope_render(&envelope, &desc, 1000.0f, wave, 100), ==, 100);
    TB_TEST_EXPECT_FLOAT(wave[9], ==, 0.0f);
    TB_TEST_EXPECT(fabs((double)wave[10] - 0.05) < 1e-6);
    TB_TEST_EXPECT(fabs((double)wave[19] - 0.5) < 1e-6);
    TB_TEST_EXPECT_FLOAT(wave[29], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(wave[39], ==, 1.0f);
    TB_TEST_EXPECT(wave[40] < 1.0f);
    TB_TEST_EXPECT(fabs((double)wave[54] - 0.75) < 1e-6);
    TB_TEST_EXPECT_FLOAT(wave[69], ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(wave[99], ==, 0.5f);
    TB_TEST_EXPECT_UINT(envelope.stage, ==, TB_ENVELOPE_SUSTAIN);
    tb_envelope_release(&envelope, &desc, 1000.0f);
    TB_TEST_EXPECT_UINT(tb_envelope_render(&envelope, &desc, 1000.0f, wave, 100), ==, 50);
    TB_TEST_EXPECT(fabs((double)wave[24] - 0.25) < 1e-6);
    TB_TEST_EXPECT_FLOAT(wave[49], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(wave[99], ==, 0.0f);
    TB_TEST_EXPECT_UINT(envelope.stage, ==, TB_ENVELOPE_IDLE);
}

TB_TEST(dsp, an_envelope_bends_restarts_and_ends_by_itself)
{
    const tb_envelope_desc desc = {.attack = 0.01f, .decay = 0.1f, .curve = 5.0f};
    const tb_envelope_desc none = TB_ZERO;
    tb_envelope envelope = TB_ZERO;
    tb_envelope_start(&envelope, &desc, 1000.0f);
    TB_TEST_EXPECT_UINT(tb_envelope_render(&envelope, &desc, 1000.0f, wave, 200), ==, 110);
    for (size_t frame = 10; frame < 110; frame++)
    {
        TB_TEST_REQUIRE(wave[frame] < wave[frame - 1]);
    }
    /* Half way it is well below half. */
    TB_TEST_EXPECT(fabs((double)wave[59] - 1.0 / (1.0 + exp(2.5))) < 1e-4);
    /* Struck again while it sounds, it rises from where it is. */
    tb_envelope_start(&envelope, &desc, 1000.0f);
    (void)tb_envelope_render(&envelope, &desc, 1000.0f, wave, 20);
    const float before = wave[19];
    tb_envelope_start(&envelope, &desc, 1000.0f);
    (void)tb_envelope_render(&envelope, &desc, 1000.0f, wave, 1);
    TB_TEST_EXPECT(wave[0] > before && wave[0] < before + 0.1f);
    /* One whose every time is none is over at once. */
    envelope = TB_LITERAL(tb_envelope) TB_ZERO;
    tb_envelope_start(&envelope, &none, 48000.0f);
    TB_TEST_EXPECT_UINT(tb_envelope_render(&envelope, &none, 48000.0f, wave, 8), ==, 0);
}

TB_TEST(dsp, a_ramp_arrives_exactly)
{
    tb_ramp ramp = TB_ZERO;
    tb_ramp_set(&ramp, 1.0f);
    tb_ramp_to(&ramp, 0.1f, 3);
    tb_ramp_render(&ramp, wave, 5);
    TB_TEST_EXPECT(fabs((double)wave[0] - 0.7) < 1e-6);
    TB_TEST_EXPECT_FLOAT(wave[2], ==, 0.1f);
    TB_TEST_EXPECT_FLOAT(wave[4], ==, 0.1f);
    tb_ramp_to(&ramp, 0.5f, 0);
    for (size_t frame = 0; frame < 4; frame++)
    {
        wave[frame] = 2.0f;
    }
    tb_ramp_apply(&ramp, wave, 1);
    TB_TEST_EXPECT_FLOAT(wave[0], ==, 1.0f);
    tb_ramp_to(&ramp, 1.0f, 2);
    tb_ramp_apply(&ramp, wave + 1, 3);
    TB_TEST_EXPECT_FLOAT(wave[1], ==, 1.5f);
    TB_TEST_EXPECT_FLOAT(wave[3], ==, 2.0f);
}

TB_TEST(dsp, slow_movements_have_their_shapes)
{
    static const double at_quarter[] = {1.0, 1.0, -0.5, 0.5, 1.0};
    tb_lfo lfo = TB_ZERO;
    for (size_t kind = 0; kind < TB_TEST_COUNT_OF(at_quarter); kind++)
    {
        tb_lfo_start(&lfo, 0.0f, 0);
        tb_lfo_render(&lfo, (tb_lfo_wave)kind, 1.0f, 1000.0f, wave, 1000);
        TB_TEST_CONTEXT("wave %zu", kind);
        TB_TEST_EXPECT(fabs((double)wave[250] - at_quarter[kind]) < 1e-5);
        TB_TEST_EXPECT(tb_dsp_peak(wave, 1000) <= 1.0f);
    }
    TB_TEST_EXPECT_FLOAT(wave[750], ==, -1.0f);
    /* It begins again where a note or a bar puts it. */
    tb_lfo_start(&lfo, 0.25f, 0);
    tb_lfo_render(&lfo, TB_LFO_SINE, 1.0f, 1000.0f, wave, 1);
    TB_TEST_EXPECT(wave[0] > 0.9999f);
    /* Ten turns a second of random values, each held for its turn. */
    tb_lfo_start(&lfo, 0.0f, 3);
    tb_lfo_render(&lfo, TB_LFO_RANDOM, 10.0f, 1000.0f, wave, 1000);
    size_t changes = 0;
    for (size_t frame = 1; frame < 1000; frame++)
    {
        changes += wave[frame] != wave[frame - 1] ? 1 : 0;
    }
    TB_TEST_EXPECT(changes >= 9 && changes <= 10);
}

/* The level, in decibels, that a filter leaves a tone at. */
static double passed(const tb_filter_desc *desc, float hertz)
{
    tb_filter filter = TB_ZERO;
    sound(TB_WAVE_SINE, hertz, 0.0f);
    tb_filter_render(&filter, desc, (float)RATE, NULL, wave, other, RATE);
    tb_filter_render(&filter, desc, (float)RATE, NULL, wave, other, RATE);
    return decibels(tone_in(other, (size_t)hertz) + 1e-9);
}

TB_TEST(dsp, filters_pass_what_they_should)
{
    static const struct
    {
        tb_filter_kind kind;
        float resonance;
        float gain;
        double below; /* At 100 Hz. */
        double at;    /* At 1 kHz, its frequency. */
        double above; /* At 10 kHz. */
    } rows[] = {
        {TB_FILTER_LOW_PASS, 0.0f, 0.0f, 0.0, -3.01, -42.9},
        {TB_FILTER_LOW_PASS, 4.0f, 0.0f, 0.08, 12.04, -42.8},
        {TB_FILTER_HIGH_PASS, 0.0f, 0.0f, -40.0, -3.01, 0.0},
        {TB_FILTER_BAND_PASS, 2.0f, 0.0f, -25.9, 0.0, -27.5},
        {TB_FILTER_NOTCH, 2.0f, 0.0f, 0.0, -180.0, 0.0},
        {TB_FILTER_ALL_PASS, 2.0f, 0.0f, 0.0, 0.0, 0.0},
        {TB_FILTER_PEAK, 1.0f, 12.0f, 0.05, 12.0, 0.05},
        {TB_FILTER_PEAK, 1.0f, -12.0f, -0.05, -12.0, -0.05},
        {TB_FILTER_LOW_SHELF, 0.0f, 12.0f, 12.0, 6.0, 0.0},
        {TB_FILTER_HIGH_SHELF, 0.0f, -12.0f, 0.0, -6.0, -12.0},
    };
    for (size_t row = 0; row < TB_TEST_COUNT_OF(rows); row++)
    {
        const tb_filter_desc desc = {.kind = rows[row].kind,
                                     .frequency = 1000.0f,
                                     .resonance = rows[row].resonance,
                                     .gain = rows[row].gain};
        const double below = passed(&desc, 100.0f);
        const double at = passed(&desc, 1000.0f);
        const double above = passed(&desc, 10000.0f);
        TB_TEST_CONTEXT("row %zu: %f %f %f", row, below, at, above);
        TB_TEST_EXPECT(fabs(below - rows[row].below) < 0.3);
        TB_TEST_EXPECT(rows[row].at < -100.0 ? at < -80.0 : fabs(at - rows[row].at) < 0.05);
        TB_TEST_EXPECT(fabs(above - rows[row].above) < 0.5);
    }
}

TB_TEST(dsp, a_filter_is_stable_at_every_setting)
{
    static const float frequencies[] = {-1.0f, 1.0f, 20.0f, 20000.0f, 1e9f, NAN};
    static const float resonances[] = {0.0f, 0.1f, 50.0f, 1e9f, NAN};
    tb_noise noise = TB_ZERO;
    tb_noise_render(&noise, TB_NOISE_WHITE, wave, RATE);
    for (size_t frame = 0; frame < RATE; frame++)
    {
        control[frame] = frame % 2 == 0 ? 0.001f : 1000.0f;
    }
    for (size_t kind = 0; kind <= TB_FILTER_HIGH_SHELF; kind++)
    {
        for (size_t setting = 0; setting < 30; setting++)
        {
            tb_filter filter = TB_ZERO;
            const tb_filter_desc desc = {.kind = (tb_filter_kind)kind,
                                         .frequency = frequencies[setting % 6],
                                         .resonance = resonances[setting / 6],
                                         .gain = 60.0f};
            TB_TEST_CONTEXT("kind %zu, setting %zu", kind, setting);
            tb_filter_render(&filter, &desc, (float)RATE, setting % 2 == 0 ? control : NULL, wave,
                             other, 4800);
            TB_TEST_EXPECT(tb_dsp_peak(other, 4800) < 1e5f);
            TB_TEST_EXPECT_UINT(tb_dsp_clean(other, 4800), ==, 0);
        }
    }
}

TB_TEST(dsp, what_is_no_number_leaves_no_trace_and_silence_ends)
{
    const tb_filter_desc desc = {.kind = TB_FILTER_LOW_PASS, .frequency = 50.0f};
    tb_filter filter = TB_ZERO;
    tb_dsp_clear(wave, RATE);
    wave[0] = 1.0f;
    wave[10] = NAN;
    wave[11] = INFINITY;
    wave[12] = -INFINITY;
    tb_filter_render(&filter, &desc, (float)RATE, NULL, wave, other, RATE);
    TB_TEST_EXPECT_UINT(tb_dsp_clean(other, RATE), ==, 0);
    TB_TEST_EXPECT(tb_dsp_peak(other, 2000) > 0.0f);
    /* A ring that has died away is zero, and not a number too small to be quick with. */
    TB_TEST_EXPECT(filter.band == 0.0 && filter.low == 0.0);
    TB_TEST_EXPECT_FLOAT(other[RATE - 1], ==, 0.0f);
}

TB_TEST(dsp, a_delay_line_gives_back_what_it_was_given)
{
    float memory[16] = {0};
    tb_delay_line line = TB_ZERO;
    tb_delay_line_init(&line, memory, 16);
    for (size_t frame = 0; frame < 40; frame++)
    {
        tb_delay_line_write(&line, (float)frame);
    }
    TB_TEST_EXPECT_FLOAT(tb_delay_line_read(&line, 1), ==, 39.0f);
    TB_TEST_EXPECT_FLOAT(tb_delay_line_read(&line, 16), ==, 24.0f);
    TB_TEST_EXPECT_FLOAT(tb_delay_line_read_between(&line, 5.0), ==, 35.0f);
    TB_TEST_EXPECT(fabs((double)tb_delay_line_read_between(&line, 5.25) - 34.75) < 1e-5);
    /* Out of range is the nearest in it. */
    TB_TEST_EXPECT_FLOAT(tb_delay_line_read_between(&line, 0.0), ==, 38.0f);
    TB_TEST_EXPECT_FLOAT(tb_delay_line_read_between(&line, 99.0), ==, 26.0f);
    tb_delay_line_write(&line, NAN);
    TB_TEST_EXPECT_FLOAT(tb_delay_line_read(&line, 1), ==, 0.0f);
}

/* A voice made of every part, a block at a time. */
static void play_voice(float *samples, size_t count, const size_t *blocks, size_t block_count)
{
    const tb_oscillator_desc saw = {.wave = TB_WAVE_SAWTOOTH, .frequency = 220.0f};
    const tb_envelope_desc shape = {
        .attack = 0.011f, .decay = 0.2f, .sustain = 0.4f, .release = 0.1f, .curve = 4.0f};
    const tb_filter_desc low = {.kind = TB_FILTER_LOW_PASS, .frequency = 900.0f, .resonance = 6.0f};
    static float movement[4096];
    static float noises[4096];
    tb_oscillator oscillator = TB_ZERO;
    tb_noise noise = TB_ZERO;
    tb_envelope envelope = TB_ZERO;
    tb_lfo lfo = TB_ZERO;
    tb_filter filter = TB_ZERO;
    tb_ramp ramp = TB_ZERO;
    tb_ramp_to(&ramp, 1.0f, 7001);
    tb_envelope_start(&envelope, &shape, (float)RATE);
    for (size_t done = 0, block = 0; done < count; block++)
    {
        const size_t wanted = blocks[block % block_count];
        const size_t frames = wanted < count - done ? wanted : count - done;
        float *const out = samples + done;
        tb_lfo_render(&lfo, TB_LFO_SINE, 5.0f, (float)RATE, movement, frames);
        for (size_t frame = 0; frame < frames; frame++)
        {
            movement[frame] = 1.0f + 0.3f * movement[frame];
        }
        tb_oscillator_render(&oscillator, &saw, (float)RATE, movement, NULL, out, frames);
        tb_noise_render(&noise, TB_NOISE_PINK, noises, frames);
        tb_dsp_mix(out, noises, 0.1f, frames);
        tb_filter_render(&filter, &low, (float)RATE, movement, out, out, frames);
        (void)tb_envelope_render(&envelope, &shape, (float)RATE, movement, frames);
        tb_dsp_multiply(out, movement, frames);
        tb_ramp_apply(&ramp, out, frames);
        done += frames;
    }
}

TB_TEST(dsp, the_size_of_a_block_changes_no_bit)
{
    static const size_t whole[] = {4096};
    static const size_t uneven[] = {1, 64, 0, 333, 2048, 7};
    play_voice(wave, RATE, whole, 1);
    play_voice(other, RATE, uneven, TB_TEST_COUNT_OF(uneven));
    TB_TEST_EXPECT(tb_dsp_peak(wave, RATE) > 0.1f);
    TB_TEST_EXPECT(memcmp(wave, other, sizeof(wave)) == 0);
}
