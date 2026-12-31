/* The scale that holds a frame rate, against a GPU made of arithmetic, whose
 * times come back a few frames late, as a real one's do. */
#include "render/resolution_pacer.h"

#include "badger/language.h"
#include "badger/test.h"

#define LATE 4u
#define FRAMES 1200u
#define SIXTIETH (1.0 / 60.0)

/* What a frame costs: so much whatever its size, and so much at full size. */
typedef struct load
{
    double fixed;
    double pixels;
} load;

/* What a run of frames came to. */
typedef struct outcome
{
    float scale;      /* of the last frame */
    uint32_t changes; /* of scale, over the last half */
    double seconds;   /* the last frame's */
} outcome;

static double cost_of(const load *cost, float scale)
{
    return cost->fixed + cost->pixels * (double)(scale * scale);
}

static outcome run(tb_resolution_pacer *pacer, const load *cost, float lowest, float highest)
{
    double times[FRAMES] = {0};
    outcome result = {0};
    float last = 0.0f;

    for (uint32_t frame = 0; frame < FRAMES; frame++)
    {
        const double measured = frame >= LATE ? times[frame - LATE] : 0.0;
        const float scale = tb_resolution_pacer_frame(pacer, lowest, highest, SIXTIETH, measured);
        TB_TEST_REQUIRE_FLOAT(scale, >=, lowest);
        TB_TEST_REQUIRE_FLOAT(scale, <=, highest);
        times[frame] = cost_of(cost, scale);
        if (frame > FRAMES / 2u && scale != last)
        {
            result.changes++;
        }
        last = scale;
    }
    result.scale = last;
    result.seconds = times[FRAMES - 1u];
    return result;
}

/* A GPU with time to spare draws as large as it may, and stays there. */
TB_TEST(render_resolution_pacer, a_fast_gpu_draws_the_largest)
{
    const load cost = {0.001, 0.008};
    tb_resolution_pacer pacer = {0};
    const outcome made = run(&pacer, &cost, 0.5f, 1.0f);

    TB_TEST_EXPECT_FLOAT(made.scale, ==, 1.0f);
    TB_TEST_EXPECT_UINT(made.changes, ==, 0);
}

/* A slow one draws smaller until a frame fits, no smaller than a step or two
 * below what would, and does not go back and forth. */
TB_TEST(render_resolution_pacer, a_slow_gpu_draws_what_fits_and_settles)
{
    const load loads[] = {{0.002, 0.018}, {0.004, 0.025}, {0.001, 0.040}};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(loads); index++)
    {
        tb_resolution_pacer pacer = {0};
        const outcome made = run(&pacer, &loads[index], 0.4f, 1.0f);
        TB_TEST_CONTEXT("load %zu: a scale of %.2f", index, (double)made.scale);
        TB_TEST_EXPECT_FLOAT(made.seconds, <=, SIXTIETH * 0.9);
        TB_TEST_EXPECT_FLOAT(cost_of(&loads[index], made.scale + 2.0f * TB_RESOLUTION_STEP), >,
                             SIXTIETH * 0.8);
        TB_TEST_EXPECT_UINT(made.changes, ==, 0);
    }
}

/* A frame that fits at no scale is drawn at the least there may be. */
TB_TEST(render_resolution_pacer, too_slow_a_gpu_draws_the_smallest)
{
    const load cost = {0.030, 0.030};
    tb_resolution_pacer pacer = {0};
    const outcome made = run(&pacer, &cost, 0.5f, 0.67f);

    TB_TEST_EXPECT_FLOAT(made.scale, ==, 0.5f);
    TB_TEST_EXPECT_UINT(made.changes, ==, 0);
}

/* The scale comes back once a heavy scene is over, and follows the scales it
 * is allowed. */
TB_TEST(render_resolution_pacer, the_scale_comes_back_and_follows_what_is_allowed)
{
    const load heavy = {0.002, 0.040};
    const load light = {0.002, 0.004};
    tb_resolution_pacer pacer = {0};

    TB_TEST_EXPECT_FLOAT(run(&pacer, &heavy, 0.5f, 1.0f).scale, <, 0.7f);
    TB_TEST_EXPECT_FLOAT(run(&pacer, &light, 0.5f, 1.0f).scale, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(run(&pacer, &light, 0.5f, 0.58f).scale, ==, 0.58f);
    TB_TEST_EXPECT_FLOAT(run(&pacer, &heavy, 0.6f, 1.0f).scale, >=, 0.6f);
}

/* One slow frame, as the first with a new texture is, changes nothing; and with
 * nothing measured, nothing is decided. */
TB_TEST(render_resolution_pacer, one_slow_frame_changes_nothing)
{
    tb_resolution_pacer pacer = {0};

    for (uint32_t frame = 0; frame < 200; frame++)
    {
        const double took = frame == 100 ? 0.050 : 0.008;
        TB_TEST_REQUIRE_FLOAT(tb_resolution_pacer_frame(&pacer, 0.5f, 1.0f, SIXTIETH, took), ==,
                              1.0f);
    }
    pacer = TB_LITERAL(tb_resolution_pacer){0};
    for (uint32_t frame = 0; frame < 200; frame++)
    {
        TB_TEST_REQUIRE_FLOAT(tb_resolution_pacer_frame(&pacer, 0.5f, 0.75f, SIXTIETH, 0.0), ==,
                              0.75f);
    }
}
