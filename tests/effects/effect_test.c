/* badger/sound_effect.h: what each effect does is measured, and what holds for every type is asked
 * of each that is registered. */
#include "badger/sound_effect.h"

#include "../support/counting_allocator.h"
#include "badger/dsp.h"
#include "badger/memory.h"
#include "badger/test.h"

#include <math.h>
#include <string.h>

#define RATE 48000
#define SECOND ((size_t)RATE)
#define TWO_PI 6.283185307179586

static float left[4 * RATE];
static float right[4 * RATE];
static float left_again[4 * RATE];
static float right_again[4 * RATE];

static tb_effect *effect_of(const tb_effect_type *type)
{
    tb_effect *effect = NULL;
    TB_TEST_REQUIRE(tb_effect_create(type, (float)RATE, NULL, NULL, &effect) == TB_EFFECT_OK);
    return effect;
}

static void set_value(tb_effect *effect, const char *name, float value)
{
    TB_TEST_REQUIRE(tb_effect_set(effect, tb_effect_find(effect, name), value));
}

/* A tone on both sides. */
static void tone(float frequency, float level, size_t frames)
{
    for (size_t frame = 0; frame < frames; frame++)
    {
        left[frame] = level * (float)sin(TWO_PI * (double)frequency * (double)frame / (double)RATE);
        right[frame] = left[frame];
    }
}

static void silence(size_t frames)
{
    memset(left, 0, frames * sizeof(float));
    memset(right, 0, frames * sizeof(float));
}

/* A burst of noise, rests and a tone: something of everything, and not the same on both sides. */
static void passage(size_t frames)
{
    tb_noise noise = TB_ZERO;
    tone(220.0f, 0.5f, frames);
    tb_noise_start(&noise, 7);
    tb_noise_render(&noise, TB_NOISE_WHITE, right + 5000, 6000);
    memset(left + 17003, 0, 9000 * sizeof(float));
    memset(right + 17003, 0, 9000 * sizeof(float));
}

static void process(tb_effect *effect, size_t frames)
{
    tb_effect_process(effect, left, right, NULL, NULL, frames);
}

static float level_from(const float *samples, size_t from, size_t to)
{
    double sum = 0.0;
    for (size_t frame = from; frame < to; frame++)
    {
        sum += (double)samples[frame] * (double)samples[frame];
    }
    return tb_dsp_decibels((float)sqrt(2.0 * sum / (double)(to - from)));
}

/* How much louder a tone of a frequency leaves an effect, in decibels. */
static float response(tb_effect *effect, float frequency)
{
    tb_effect_reset(effect);
    tone(frequency, 0.1f, SECOND);
    process(effect, SECOND);
    return level_from(left, SECOND / 2, SECOND) + 20.0f;
}

/* ---------------------------------------------------------------------------
 * What holds for every type.
 * ------------------------------------------------------------------------- */

TB_TEST(effect, the_size_of_blocks_changes_no_sample_of_any)
{
    static const size_t blocks[] = {1, 31, 32, 100, 1024};
    const size_t frames = 40000;
    tb_effect_types *const types = tb_effect_types_create(NULL);
    for (size_t index = 0; index < tb_effect_types_count(types); index++)
    {
        const tb_effect_type *const type = tb_effect_types_at(types, index);
        tb_effect *effect = effect_of(type);
        passage(frames);
        process(effect, 20000);
        tb_effect_set(effect, 0, type->parameters[0].maximum);
        tb_effect_process(effect, left + 20000, right + 20000, NULL, NULL, frames - 20000);
        tb_effect_destroy(effect);
        memcpy(left_again, left, frames * sizeof(float));
        memcpy(right_again, right, frames * sizeof(float));
        for (size_t size = 0; size < sizeof(blocks) / sizeof(blocks[0]); size++)
        {
            effect = effect_of(type);
            passage(frames);
            for (size_t at = 0; at < frames;)
            {
                const size_t end = at < 20000 ? 20000 : frames;
                const size_t count = blocks[size] < end - at ? blocks[size] : end - at;
                if (at == 20000)
                {
                    tb_effect_set(effect, 0, type->parameters[0].maximum);
                }
                tb_effect_process(effect, left + at, right + at, NULL, NULL, count);
                at += count;
            }
            TB_TEST_EXPECT_BYTES(left, left_again, frames * sizeof(float));
            TB_TEST_EXPECT_BYTES(right, right_again, frames * sizeof(float));
            tb_effect_destroy(effect);
        }
    }
    tb_effect_types_destroy(types);
}

TB_TEST(effect, none_runs_away_at_any_setting)
{
    static const float rates[] = {8000.0f, 44100.0f, 192000.0f};
    tb_effect_types *const types = tb_effect_types_create(NULL);
    tb_noise noise = TB_ZERO;
    uint32_t dice = 12345;
    tb_noise_start(&noise, 3);
    for (size_t index = 0; index < tb_effect_types_count(types); index++)
    {
        const tb_effect_type *const type = tb_effect_types_at(types, index);
        for (size_t round = 0; round < 24; round++)
        {
            float values[32] = {0};
            tb_effect *effect = NULL;
            TB_TEST_REQUIRE(type->parameter_count <= 32);
            for (size_t at = 0; at < type->parameter_count; at++)
            {
                const tb_sound_parameter *const parameter = &type->parameters[at];
                dice = dice * 1664525u + 1013904223u;
                /* Mostly the ends of the range, where it is hardest. */
                const float share = (dice >> 30) == 0   ? 0.0f
                                    : (dice >> 30) == 1 ? 1.0f
                                                        : (float)((dice >> 8) & 0xFFFFu) / 65535.0f;
                values[at] = parameter->minimum + share * (parameter->maximum - parameter->minimum);
            }
            TB_TEST_REQUIRE(tb_effect_create(type, rates[round % 3], values, NULL, &effect) ==
                            TB_EFFECT_OK);
            tb_noise_render(&noise, TB_NOISE_WHITE, left, SECOND / 2);
            tb_noise_render(&noise, TB_NOISE_WHITE, right, SECOND / 2);
            left[100] = NAN;
            right[200] = INFINITY;
            process(effect, SECOND / 2);
            /* Sixty decibels is more than any gain there is with a resonance over it. */
            TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, SECOND / 2), <, 1000.0f);
            TB_TEST_EXPECT_FLOAT(tb_dsp_peak(right, SECOND / 2), <, 1000.0f);
            TB_TEST_EXPECT_UINT(tb_dsp_clean(left, SECOND / 2), ==, 0);
            tb_effect_destroy(effect);
        }
    }
    tb_effect_types_destroy(types);
}

TB_TEST(effect, silence_stays_silence)
{
    tb_effect_types *const types = tb_effect_types_create(NULL);
    for (size_t index = 0; index < tb_effect_types_count(types); index++)
    {
        tb_effect *const effect = effect_of(tb_effect_types_at(types, index));
        silence(SECOND);
        process(effect, SECOND);
        TB_TEST_EXPECT(tb_dsp_peak(left, SECOND) == 0.0f);
        TB_TEST_EXPECT(tb_dsp_peak(right, SECOND) == 0.0f);
        tb_effect_destroy(effect);
    }
    tb_effect_types_destroy(types);
}

TB_TEST(effect, a_tail_is_as_long_as_it_says)
{
    tb_effect_types *const types = tb_effect_types_create(NULL);
    for (size_t index = 0; index < tb_effect_types_count(types); index++)
    {
        tb_effect *const effect = effect_of(tb_effect_types_at(types, index));
        const size_t tail = (size_t)(tb_effect_tail(effect) * (float)RATE);
        const size_t begins = SECOND / 4;
        const size_t ends = begins + tb_effect_latency(effect) + tail + 2 * TB_EFFECT_MOST_FRAMES;
        silence(4 * SECOND);
        tone(330.0f, 0.5f, begins);
        process(effect, 4 * SECOND);
        if (ends < 4 * SECOND)
        {
            /* What is cut off when it ends was too soft to hear, and after it there is nothing. */
            if (tail > 400)
            {
                TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left + ends - 200, 100), <, 1e-4f);
            }
            TB_TEST_EXPECT(tb_dsp_peak(left + ends, 4 * SECOND - ends) == 0.0f);
        }
        tb_effect_destroy(effect);
    }
    tb_effect_types_destroy(types);
}

TB_TEST(effect, one_let_through_is_the_sound_as_late_as_it_says)
{
    tb_effect_types *const types = tb_effect_types_create(NULL);
    for (size_t index = 0; index < tb_effect_types_count(types); index++)
    {
        tb_effect *const effect = effect_of(tb_effect_types_at(types, index));
        const size_t late = tb_effect_latency(effect);
        tone(440.0f, 0.25f, SECOND);
        memcpy(left_again, left, SECOND * sizeof(float));
        tb_effect_bypass(effect, true);
        process(effect, SECOND);
        TB_TEST_EXPECT_BYTES(left + 1000, left_again + 1000 - late, 40000 * sizeof(float));
        tb_effect_destroy(effect);
    }
    tb_effect_types_destroy(types);
}

TB_TEST(effect, letting_through_and_back_does_not_click)
{
    tb_effect *const effect = effect_of(tb_effect_type_distortion());
    float steepest = 0.0f;
    tone(220.0f, 0.25f, SECOND);
    for (size_t at = 0; at + 4000 <= SECOND; at += 4000)
    {
        tb_effect_bypass(effect, at / 4000 % 2 == 1);
        tb_effect_process(effect, left + at, right + at, NULL, NULL, 4000);
    }
    for (size_t frame = 1; frame < SECOND; frame++)
    {
        const float step = fabsf(left[frame] - left[frame - 1]);
        steepest = step > steepest ? step : steepest;
    }
    /* The distortion itself goes up by 0.05 a frame. */
    TB_TEST_EXPECT_FLOAT(steepest, <, 0.08f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, processing_allocates_nothing_and_all_is_given_back)
{
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    tb_effect_types *const types = tb_effect_types_create(&allocator);
    for (size_t index = 0; index < tb_effect_types_count(types); index++)
    {
        tb_effect *effect = NULL;
        TB_TEST_REQUIRE(tb_effect_create(tb_effect_types_at(types, index), (float)RATE, NULL,
                                         &allocator, &effect) == TB_EFFECT_OK);
        passage(SECOND);
        const size_t before = tb_counting_allocator_made(&counting);
        const size_t heap_before = tb_memory_allocations_made();
        process(effect, SECOND);
        TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&counting), ==, before);
        TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, heap_before);
        tb_effect_destroy(effect);
    }
    tb_effect_types_destroy(types);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
}

/* ---------------------------------------------------------------------------
 * The registry, and one effect.
 * ------------------------------------------------------------------------- */

static void halve(const tb_effect_block *block)
{
    tb_dsp_scale(block->left, 0.5f, block->frames);
    tb_dsp_scale(block->right, 0.5f, block->frames);
}

TB_TEST(effect, a_program_registers_its_own)
{
    static const tb_effect_type half = {
        .name = "half", .label = "Half", .version = 1, .process = halve};
    tb_effect_types *const types = tb_effect_types_create(NULL);
    tb_effect_type wrong = half;
    TB_TEST_EXPECT(tb_effect_types_add(types, &half) == TB_EFFECT_OK);
    TB_TEST_EXPECT(tb_effect_types_add(types, &half) == TB_EFFECT_DUPLICATE);
    wrong.process = NULL;
    TB_TEST_EXPECT(tb_effect_types_add(types, &wrong) == TB_EFFECT_INVALID);
    static const tb_sound_parameter taken[] = {{.name = "bypass", .maximum = 1.0f}};
    wrong = half;
    wrong.name = "other";
    wrong.parameters = taken;
    wrong.parameter_count = 1;
    TB_TEST_EXPECT(tb_effect_types_add(types, &wrong) == TB_EFFECT_INVALID);
    tb_effect *const effect = effect_of(tb_effect_types_find(types, "half"));
    tone(440.0f, 0.5f, 1000);
    memcpy(left_again, left, 1000 * sizeof(float));
    process(effect, 1000);
    TB_TEST_EXPECT(left[10] == 0.5f * left_again[10]);
    tb_effect_destroy(effect);
    TB_TEST_EXPECT(tb_effect_types_remove(types, "half") == TB_EFFECT_OK);
    TB_TEST_EXPECT(tb_effect_types_remove(types, "half") == TB_EFFECT_NOT_FOUND);
    TB_TEST_EXPECT(tb_effect_types_find(types, "half") == NULL);
    tb_effect_types_destroy(types);
    tb_effect_types_destroy(NULL);
}

TB_TEST(effect, what_is_fixed_is_given_when_it_is_made)
{
    tb_effect *effect = effect_of(tb_effect_type_distortion());
    const size_t quality = tb_effect_find(effect, "quality");
    TB_TEST_EXPECT(!tb_effect_set(effect, quality, 0.0f));
    TB_TEST_EXPECT(tb_effect_set(effect, tb_effect_find(effect, "drive"), 1000.0f));
    TB_TEST_EXPECT(tb_effect_get(effect, tb_effect_find(effect, "drive")) == 60.0f);
    TB_TEST_EXPECT_UINT(tb_effect_latency(effect), >, 0);
    tb_effect_destroy(effect);
    const float values[] = {0.0f, 12.0f, 6000.0f, 0.0f, 1.0f, 0.0f};
    TB_TEST_REQUIRE(tb_effect_create(tb_effect_type_distortion(), (float)RATE, values, NULL,
                                     &effect) == TB_EFFECT_OK);
    TB_TEST_EXPECT_UINT(tb_effect_latency(effect), ==, 0);
    tb_effect_destroy(effect);
    TB_TEST_EXPECT(tb_effect_create(tb_effect_type_distortion(), 1.0f, NULL, NULL, &effect) ==
                   TB_EFFECT_INVALID);
    TB_TEST_EXPECT(effect == NULL);
    tb_effect_destroy(NULL);
}

/* ---------------------------------------------------------------------------
 * Each of them.
 * ------------------------------------------------------------------------- */

TB_TEST(effect, a_compressor_keeps_its_ratio_and_its_times)
{
    tb_effect *const effect = effect_of(tb_effect_type_compressor());
    set_value(effect, "threshold", -20.0f);
    set_value(effect, "ratio", 4.0f);
    set_value(effect, "knee", 0.0f);
    set_value(effect, "attack", 0.0f);
    set_value(effect, "release", 1.0f);
    tb_effect_reset(effect);
    /* Twelve decibels above become three: a steady level shows it without a wave's own rise. */
    for (size_t frame = 0; frame < 2 * SECOND; frame++)
    {
        left[frame] = frame < SECOND ? tb_dsp_gain(-8.0f) : tb_dsp_gain(-40.0f);
        right[frame] = left[frame];
    }
    process(effect, 2 * SECOND);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_dsp_decibels(left[SECOND - 1]), -17.0f, 0.05f);
    /* A second after, all but a part in e of the nine decibels are given back. */
    TB_TEST_EXPECT_FLOAT_NEAR(tb_dsp_decibels(left[2 * SECOND - 1]), -40.0f - 9.0f / 2.71828f,
                              0.05f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, a_compressor_listens_to_its_key)
{
    tb_effect *const effect = effect_of(tb_effect_type_compressor());
    set_value(effect, "attack", 0.0f);
    tone(440.0f, 0.01f, SECOND);
    for (size_t frame = 0; frame < SECOND; frame++)
    {
        left_again[frame] = 1.0f;
    }
    tb_effect_process(effect, left, right, left_again, left_again, SECOND);
    TB_TEST_EXPECT_FLOAT_NEAR(level_from(left, SECOND / 2, SECOND), -52.0f, 0.1f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, nothing_goes_above_a_limiter)
{
    tb_effect *const effect = effect_of(tb_effect_type_limiter());
    tb_noise noise = TB_ZERO;
    set_value(effect, "threshold", -6.0f);
    set_value(effect, "gain", 12.0f);
    tb_effect_reset(effect);
    tb_noise_start(&noise, 5);
    tb_noise_render(&noise, TB_NOISE_WHITE, left, SECOND);
    tb_noise_render(&noise, TB_NOISE_WHITE, right, SECOND);
    process(effect, SECOND);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, SECOND), <=, tb_dsp_gain(-6.0f) * 1.00001f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, SECOND), >, tb_dsp_gain(-7.0f));
    /* What is below its threshold is only late. */
    set_value(effect, "gain", 0.0f);
    tb_effect_reset(effect);
    tone(440.0f, 0.25f, SECOND);
    memcpy(left_again, left, SECOND * sizeof(float));
    process(effect, SECOND);
    const size_t late = tb_effect_latency(effect);
    TB_TEST_EXPECT_UINT(late, ==, 72);
    for (size_t frame = late; frame < SECOND; frame += 97)
    {
        TB_TEST_EXPECT_FLOAT_NEAR(left[frame], left_again[frame - late], 1e-6f);
    }
    tb_effect_destroy(effect);
}

TB_TEST(effect, a_gate_silences_what_is_soft)
{
    tb_effect *const effect = effect_of(tb_effect_type_gate());
    tone(440.0f, 0.5f, 2 * SECOND);
    for (size_t frame = SECOND; frame < 2 * SECOND; frame++)
    {
        left[frame] *= 0.002f;
        right[frame] *= 0.002f;
    }
    process(effect, 2 * SECOND);
    TB_TEST_EXPECT_FLOAT_NEAR(level_from(left, SECOND / 2, SECOND), -6.02f, 0.1f);
    TB_TEST_EXPECT_FLOAT(level_from(left, 2 * SECOND - 4800, 2 * SECOND), <, -110.0f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, an_equalizer_moves_what_it_says)
{
    tb_effect *const effect = effect_of(tb_effect_type_equalizer());
    TB_TEST_EXPECT_FLOAT_NEAR(response(effect, 1000.0f), 0.0f, 0.01f);
    set_value(effect, "band_2_gain", 12.0f);
    set_value(effect, "low_gain", -9.0f);
    set_value(effect, "high_gain", 6.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(response(effect, 2500.0f), 12.3f, 0.6f);
    TB_TEST_EXPECT_FLOAT_NEAR(response(effect, 25.0f), -9.0f, 0.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(response(effect, 18000.0f), 6.0f, 0.5f);
    /* A narrower band leaves more beside it as it was. */
    set_value(effect, "high_gain", 0.0f);
    const float wide = response(effect, 1500.0f);
    set_value(effect, "band_2_width", 0.3f);
    TB_TEST_EXPECT_FLOAT(response(effect, 1500.0f), <, wide - 3.0f);
    set_value(effect, "high_cut", 2000.0f);
    set_value(effect, "low_cut", 400.0f);
    TB_TEST_EXPECT_FLOAT(response(effect, 12000.0f), <, -25.0f);
    TB_TEST_EXPECT_FLOAT(response(effect, 50.0f), <, -40.0f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, a_cabinet_keeps_the_middle)
{
    tb_effect *const effect = effect_of(tb_effect_type_cabinet());
    const float middle = response(effect, 1000.0f);
    TB_TEST_EXPECT_FLOAT(fabsf(middle), <, 6.0f);
    TB_TEST_EXPECT_FLOAT(response(effect, 12000.0f), <, middle - 24.0f);
    TB_TEST_EXPECT_FLOAT(response(effect, 30.0f), <, middle - 12.0f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, a_filter_opens_for_a_loud_sound)
{
    tb_effect *const effect = effect_of(tb_effect_type_filter());
    set_value(effect, "cutoff", 300.0f);
    const float closed = response(effect, 3000.0f);
    TB_TEST_EXPECT_FLOAT(closed, <, -35.0f);
    set_value(effect, "follow", 6.0f);
    tb_effect_reset(effect);
    tone(3000.0f, 1.0f, SECOND);
    process(effect, SECOND);
    TB_TEST_EXPECT_FLOAT(level_from(left, SECOND / 2, SECOND), >, closed + 12.0f);
    tb_effect_destroy(effect);
}

/* How much of a second of sound is at some whole hertz, in decibels. */
static float tone_at(const float *samples, size_t hertz)
{
    double real = 0.0;
    double imaginary = 0.0;
    for (size_t frame = 0; frame < SECOND; frame++)
    {
        const double angle = TWO_PI * (double)((hertz * frame) % SECOND) / (double)RATE;
        real += (double)samples[frame] * cos(angle);
        imaginary += (double)samples[frame] * sin(angle);
    }
    return tb_dsp_decibels((float)(2.0 * sqrt(real * real + imaginary * imaginary) / RATE));
}

TB_TEST(effect, distortion_adds_multiples_and_little_else)
{
    tb_effect *const effect = effect_of(tb_effect_type_distortion());
    set_value(effect, "drive", 24.0f);
    set_value(effect, "level", 0.0f);
    set_value(effect, "tone", 20000.0f);
    tb_effect_reset(effect);
    tone(5000.0f, 0.5f, 2 * SECOND);
    process(effect, 2 * SECOND);
    const float *const settled = left + SECOND;
    TB_TEST_EXPECT_FLOAT(tone_at(settled, 5000), >, -3.0f);
    TB_TEST_EXPECT_FLOAT(tone_at(settled, 15000), >, -20.0f);
    /* The ninth multiple, 45 kHz, would fold to 3 kHz, and the eleventh to 7. */
    TB_TEST_EXPECT_FLOAT(tone_at(settled, 3000), <, -60.0f);
    TB_TEST_EXPECT_FLOAT(tone_at(settled, 7000), <, -60.0f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, both_sides_part_where_they_differ)
{
    /* A sound that is the same on both sides for a while comes to what it would have alone. */
    static const size_t parts = 10000;
    const tb_effect_type *const kinds[] = {tb_effect_type_distortion(), tb_effect_type_amplifier()};
    for (size_t kind = 0; kind < 2; kind++)
    {
        tb_effect *effect = effect_of(kinds[kind]);
        tone(220.0f, 0.5f, 2 * parts);
        for (size_t frame = parts; frame < 2 * parts; frame++)
        {
            right[frame] *= 0.3f;
        }
        memcpy(left_again, right, 2 * parts * sizeof(float));
        memcpy(right_again, right, 2 * parts * sizeof(float));
        process(effect, 2 * parts);
        tb_effect_destroy(effect);
        effect = effect_of(kinds[kind]);
        tb_effect_process(effect, left_again, right_again, NULL, NULL, 2 * parts);
        TB_TEST_EXPECT_BYTES(right, right_again, 2 * parts * sizeof(float));
        tb_effect_destroy(effect);
    }
}

TB_TEST(effect, an_amplifier_goes_from_clean_to_sustaining)
{
    tb_effect *const effect = effect_of(tb_effect_type_amplifier());
    float range[2] = {0};
    for (size_t step = 0; step < 2; step++)
    {
        set_value(effect, "gain", step == 0 ? 0.0f : 1.0f);
        set_value(effect, "stages", step == 0 ? 1.0f : 4.0f);
        tb_effect_reset(effect);
        tone(330.0f, 0.3f, SECOND);
        process(effect, SECOND);
        const float loud = level_from(left, SECOND / 2, SECOND);
        tb_effect_reset(effect);
        tone(330.0f, 0.03f, SECOND);
        process(effect, SECOND);
        range[step] = loud - level_from(left, SECOND / 2, SECOND);
    }
    /* Clean, 20 dB less in is about as much less out; driven hard, it is hardly any. */
    TB_TEST_EXPECT_FLOAT(range[0], >, 14.0f);
    TB_TEST_EXPECT_FLOAT(range[1], <, 3.0f);
    set_value(effect, "gate", -40.0f);
    tb_effect_reset(effect);
    tone(330.0f, 0.001f, SECOND);
    process(effect, SECOND);
    TB_TEST_EXPECT_FLOAT(level_from(left, SECOND / 2, SECOND), <, -70.0f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, a_crusher_keeps_few_steps)
{
    tb_effect *const effect = effect_of(tb_effect_type_crusher());
    set_value(effect, "bits", 3.0f);
    set_value(effect, "rate", 4800.0f);
    tb_effect_reset(effect);
    tone(50.0f, 0.9f, SECOND);
    process(effect, SECOND);
    size_t changes = 0;
    for (size_t frame = 1; frame < SECOND; frame++)
    {
        TB_TEST_REQUIRE(left[frame] * 4.0f == floorf(left[frame] * 4.0f));
        changes += left[frame] != left[frame - 1] ? 1u : 0u;
    }
    TB_TEST_EXPECT_UINT(changes, <=, 4800);
    tb_effect_destroy(effect);
}

/* One sample of sound, a second of what comes of it. */
static void click(tb_effect *effect, size_t frames)
{
    tb_effect_reset(effect);
    silence(frames);
    left[0] = 1.0f;
    right[0] = 1.0f;
    process(effect, frames);
}

static size_t loudest(const float *samples, size_t from, size_t to)
{
    size_t at = from;
    for (size_t frame = from; frame < to; frame++)
    {
        at = fabsf(samples[frame]) > fabsf(samples[at]) ? frame : at;
    }
    return at;
}

TB_TEST(effect, echoes_come_when_they_should)
{
    tb_effect *const effect = effect_of(tb_effect_type_delay());
    set_value(effect, "time", 0.25f);
    set_value(effect, "feedback", 0.5f);
    set_value(effect, "high_cut", 20000.0f);
    set_value(effect, "low_cut", 20.0f);
    set_value(effect, "mix", 1.0f);
    click(effect, SECOND);
    TB_TEST_EXPECT_UINT(loudest(left, 1, 20000), ==, 12000);
    TB_TEST_EXPECT_UINT(loudest(left, 20000, 30000), ==, 24000);
    TB_TEST_EXPECT_FLOAT_NEAR(left[12000], 1.0f, 1e-5f);
    TB_TEST_EXPECT_FLOAT(left[24000], <, 0.51f);
    set_value(effect, "ping_pong", 1.0f);
    click(effect, SECOND);
    TB_TEST_EXPECT_FLOAT(fabsf(left[12000]), >, 0.9f);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(right, 13000), <, 1e-6f);
    TB_TEST_EXPECT_FLOAT(fabsf(right[24000]), >, 0.3f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, a_room_dies_away_in_its_time)
{
    static const float decays[] = {0.5f, 1.5f};
    tb_effect *const effect = effect_of(tb_effect_type_reverb());
    set_value(effect, "mix", 1.0f);
    set_value(effect, "damping", 20000.0f);
    set_value(effect, "low_cut", 20.0f);
    set_value(effect, "predelay", 0.1f);
    set_value(effect, "motion", 0.0f);
    for (size_t index = 0; index < 2; index++)
    {
        set_value(effect, "decay", decays[index]);
        click(effect, 2 * SECOND);
        TB_TEST_EXPECT(tb_dsp_peak(left, 4800) < 1e-6f);
        /* Over half its time, a room falls by half of 60 dB. */
        const size_t half = (size_t)(decays[index] * 0.5f * (float)RATE);
        const float early = level_from(left, 14400, 24000);
        const float late = level_from(left, 14400 + half, 24000 + half);
        TB_TEST_EXPECT_FLOAT_NEAR(early - late, 30.0f, 3.0f);
    }
    /* Its two sides are not the same, until they are asked to be. */
    TB_TEST_EXPECT(memcmp(left, right, SECOND * sizeof(float)) != 0);
    set_value(effect, "width", 0.0f);
    click(effect, SECOND);
    for (size_t frame = 0; frame < SECOND; frame += 53)
    {
        TB_TEST_EXPECT_FLOAT_NEAR(left[frame], right[frame], 1e-6f);
    }
    tb_effect_destroy(effect);
}

TB_TEST(effect, a_phaser_has_a_notch_for_each_two_stages)
{
    static const float stages[] = {4.0f, 8.0f};
    tb_effect *const effect = effect_of(tb_effect_type_phaser());
    set_value(effect, "depth", 0.0f);
    set_value(effect, "feedback", 0.0f);
    for (size_t index = 0; index < 2; index++)
    {
        size_t notches = 0;
        bool inside = false;
        set_value(effect, "stages", stages[index]);
        for (float frequency = 60.0f; frequency < 15000.0f; frequency *= 1.03f)
        {
            const bool soft = response(effect, frequency) < -12.0f;
            notches += soft && !inside ? 1u : 0u;
            inside = soft;
        }
        TB_TEST_EXPECT_UINT(notches, ==, (size_t)stages[index] / 2);
    }
    tb_effect_destroy(effect);
}

TB_TEST(effect, a_flanger_cancels_what_half_fits_its_delay)
{
    tb_effect *const effect = effect_of(tb_effect_type_flanger());
    set_value(effect, "depth", 0.0f);
    set_value(effect, "feedback", 0.0f);
    set_value(effect, "delay", 0.001f);
    TB_TEST_EXPECT_FLOAT(response(effect, 500.0f), <, -40.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(response(effect, 1000.0f), 0.0f, 0.1f);
    tb_effect_destroy(effect);
}

TB_TEST(effect, a_chorus_spreads_and_a_tremolo_swings)
{
    tb_effect *effect = effect_of(tb_effect_type_chorus());
    tone(440.0f, 0.5f, SECOND);
    process(effect, SECOND);
    TB_TEST_EXPECT(memcmp(left, right, SECOND * sizeof(float)) != 0);
    TB_TEST_EXPECT_FLOAT(tb_dsp_peak(left, SECOND), <, 1.0f);
    tb_effect_destroy(effect);
    effect = effect_of(tb_effect_type_tremolo());
    set_value(effect, "depth", 1.0f);
    set_value(effect, "rate", 2.0f);
    set_value(effect, "spread", 1.0f);
    tb_effect_reset(effect);
    tone(1000.0f, 0.5f, SECOND);
    process(effect, SECOND);
    /* A quarter of a second in, the left is at its softest and the right at its loudest. */
    TB_TEST_EXPECT_FLOAT(level_from(left, 11800, 12200), <, -40.0f);
    TB_TEST_EXPECT_FLOAT(level_from(right, 11800, 12200), >, -7.0f);
    tb_effect_destroy(effect);
}
