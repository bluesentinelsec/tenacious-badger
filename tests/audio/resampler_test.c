/* badger/resampler.h: tones read at other speeds are compared with the tones they should be, and
 * what a lower rate cannot hold is looked for where it would fold back to. */
#include "badger/dsp.h"
#include "badger/resampler.h"
#include "badger/test.h"

#include "test_allocator.h"

#include <math.h>
#include <string.h>

#define RATE 48000
#define TWO_PI 6.283185307179586

static float tone[RATE];
static float made[RATE * 8];
static float back[RATE];

static void fill(double hertz)
{
    for (size_t frame = 0; frame < RATE; frame++)
    {
        tone[frame] = (float)sin(TWO_PI * hertz * (double)frame / RATE);
    }
}

/* The greatest difference from a sine, away from the ends. */
static double away_from(const float *samples, size_t count, double hertz, double late)
{
    double most = 0.0;
    for (size_t frame = 200; frame + 200 < count; frame++)
    {
        const double right = sin(TWO_PI * hertz * ((double)frame - late) / RATE);
        const double apart = fabs((double)samples[frame] - right);
        most = apart > most ? apart : most;
    }
    return most;
}

TB_TEST(resampler, the_dot_product_is_the_same_on_every_processor)
{
    float left[67];
    float right[67];
    for (size_t index = 0; index < 67; index++)
    {
        left[index] = (float)sin((double)index * 1.7);
        right[index] = (float)cos((double)index * 0.3);
    }
    for (size_t count = 0; count <= 67; count++)
    {
        float sums[4] = {0};
        for (size_t index = 0; index < count; index++)
        {
            sums[index % 4] += left[index] * right[index];
        }
        const float scalar = (sums[0] + sums[2]) + (sums[1] + sums[3]);
        TB_TEST_REQUIRE_FLOAT(tb_dsp_dot(left, right, count), ==, scalar);
    }
}

TB_TEST(resampler, a_tone_read_at_a_speed_is_another_tone)
{
    static const double speeds[] = {0.25, 0.5, 0.9439, 1.0, 1.4983, 2.0, 7.5};
    static const double most[] = {4e-3, 3e-4, 1e-4};
    for (size_t quality = 0; quality < 3; quality++)
    {
        tb_resampler *const resampler = tb_resampler_create((tb_resampler_quality)quality, NULL);
        for (size_t index = 0; index < TB_TEST_COUNT_OF(speeds); index++)
        {
            const size_t count = index > 4 ? 5000 : 20000;
            double position = 0.0;
            fill(440.0);
            tb_resampler_render(resampler, tone, RATE, &position, speeds[index], made, count);
            TB_TEST_CONTEXT("quality %zu, speed %f: %g", quality, speeds[index],
                            away_from(made, count, 440.0 * speeds[index], 0.0));
            TB_TEST_EXPECT(away_from(made, count, 440.0 * speeds[index], 0.0) < most[quality]);
            TB_TEST_EXPECT(fabs(position - speeds[index] * (double)count) < 1e-6);
        }
        tb_resampler_destroy(resampler);
    }
}

TB_TEST(resampler, what_a_speed_cannot_hold_is_taken_out)
{
    static const double most[] = {2e-2, 1e-3, 1e-4};
    for (size_t quality = 0; quality < 3; quality++)
    {
        tb_resampler *const resampler = tb_resampler_create((tb_resampler_quality)quality, NULL);
        double position = 2000.0;
        fill(18000.0);
        tb_resampler_render(resampler, tone, RATE, &position, 2.0, made, 10000);
        TB_TEST_CONTEXT("quality %zu: %g", quality, (double)tb_dsp_peak(made, 10000));
        TB_TEST_EXPECT((double)tb_dsp_peak(made, 10000) < most[quality]);
        tb_resampler_destroy(resampler);
    }
}

TB_TEST(resampler, a_signal_ends_in_silence_and_any_place_may_be_asked_for)
{
    const float few[3] = {1.0f, 1.0f, 1.0f};
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_resampler *const resampler = tb_resampler_create(TB_RESAMPLER_GOOD, &allocator);
    TB_TEST_EXPECT_UINT(tb_resampler_reach(resampler, 0.5), ==, 16);
    TB_TEST_EXPECT_UINT(tb_resampler_reach(resampler, 2.0), ==, 32);
    TB_TEST_EXPECT(tb_resampler_at(resampler, few, 3, 1.0, 1.0) > 0.8f);
    TB_TEST_EXPECT_FLOAT(tb_resampler_at(resampler, few, 3, 400.0, 1.0), ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_resampler_at(resampler, few, 3, -400.0, 2.0), ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_resampler_at(resampler, few, 3, 1e300, 2.0), ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_resampler_at(resampler, few, 3, (double)NAN, 1.0), ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_resampler_at(resampler, NULL, 0, 0.0, 1.0), ==, 0.0f);
    tb_resampler_destroy(resampler);
    tb_resampler_destroy(NULL);
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
}

TB_TEST(resampler, going_up_and_down_again_changes_nothing_but_the_time)
{
    static const size_t late[] = {0, 31, 47, 55};
    for (unsigned stages = 0; stages < 4; stages++)
    {
        const unsigned factor = 1u << stages;
        tb_oversampler oversampler = TB_ZERO;
        tb_oversampler_init(&oversampler, factor);
        TB_TEST_EXPECT_UINT(tb_oversampler_factor(&oversampler), ==, factor);
        TB_TEST_EXPECT_UINT(tb_oversampler_latency(&oversampler), ==, late[stages]);
        fill(5000.0);
        /* In blocks of uneven sizes: nothing depends on them. */
        for (size_t done = 0; done < 10000;)
        {
            const size_t block = 1 + done % 300;
            const size_t count = block < 10000 - done ? block : 10000 - done;
            tb_oversampler_up(&oversampler, tone + done, made, count);
            tb_oversampler_down(&oversampler, made, back + done, count);
            done += count;
        }
        TB_TEST_CONTEXT("factor %u: %g", factor,
                        away_from(back, 10000, 5000.0, (double)late[stages]));
        TB_TEST_EXPECT(away_from(back, 10000, 5000.0, (double)late[stages]) < 2e-4);
    }
}

TB_TEST(resampler, an_oversampled_distortion_does_not_fold_back)
{
    /* A 7 kHz tone cubed has one at 21 kHz. To the fifth it has one at 35 kHz, which folds back to
     * 13 kHz unless it is made at a higher rate. */
    double folded[2] = {0};
    for (size_t pass = 0; pass < 2; pass++)
    {
        const unsigned factor = pass == 0 ? 1 : 4;
        tb_oversampler oversampler = TB_ZERO;
        double real = 0.0;
        double imaginary = 0.0;
        tb_oversampler_init(&oversampler, factor);
        fill(7000.0);
        tb_oversampler_up(&oversampler, tone, made, RATE);
        for (size_t index = 0; index < (size_t)RATE * factor; index++)
        {
            const float value = made[index];
            made[index] = value * value * value * value * value;
        }
        tb_oversampler_down(&oversampler, made, back, RATE);
        for (size_t frame = 0; frame < RATE; frame++)
        {
            const double angle = TWO_PI * 13000.0 * (double)frame / RATE;
            real += (double)back[frame] * cos(angle);
            imaginary += (double)back[frame] * sin(angle);
        }
        folded[pass] = 2.0 * sqrt(real * real + imaginary * imaginary) / RATE;
    }
    TB_TEST_EXPECT(fabs(folded[0] - 1.0 / 16.0) < 1e-3);
    TB_TEST_EXPECT(folded[1] < 1e-4);
}
