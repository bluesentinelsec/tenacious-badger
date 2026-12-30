/* When a frame should begin, against a GPU made of arithmetic: frames held
 * back are as many as frames that are not, and show input that is newer. */
#include "render/frame_pacer.h"

#include "badger/test.h"

#define MILLISECOND UINT64_C(1000000)
#define FRAMES 600u
#define SETTLED 300u /* what comes before is not measured */

/* What a run of frames came to, once settled. */
typedef struct outcome
{
    uint64_t frame_time; /* from one frame finished to the next, on average */
    uint64_t latency;    /* from a frame's beginning to its finishing, on average */
    uint64_t mistaken;   /* the furthest the pacer reckoned a finish from what it was */
} outcome;

/* A frame's costs: the GPU's may swing by `swing` either way. */
typedef struct load
{
    uint64_t cpu;
    uint64_t gpu;
    uint64_t swing;
    bool untimed; /* the GPU has no timestamps */
} load;

/* Run frames on a GPU that does one after another, with at most two under way,
 * as the renderer has. */
static outcome run(const load *cost, bool paced)
{
    tb_frame_pacer pacer = {0};
    uint64_t finished[FRAMES] = {0};
    uint64_t took[FRAMES] = {0};
    uint64_t now = 0;
    outcome result = {0};

    for (size_t frame = 0; frame < FRAMES; frame++)
    {
        const uint64_t before = frame >= 2 ? finished[frame - 2] : 0;
        const uint64_t last = frame >= 1 ? finished[frame - 1] : 0;
        uint64_t began = now;

        if (before > now)
        {
            now = before;
            tb_frame_pacer_turned(&pacer, now);
        }
        else if (last <= now)
        {
            tb_frame_pacer_idle(&pacer, now);
        }
        if (paced)
        {
            now = tb_frame_pacer_begin(&pacer, now);
            began = now;
        }
        now += cost->cpu;
        took[frame] = frame % 3 == 0 ? cost->gpu - cost->swing : cost->gpu + cost->swing / 2;
        finished[frame] = (last > now ? last : now) + took[frame];
        /* The GPU's times are read back two frames late. */
        const uint64_t reckoned = tb_frame_pacer_submitted(
            &pacer, began, now, frame >= 2 && !cost->untimed ? took[frame - 2] : 0, last <= now);
        const uint64_t mistaken =
            reckoned > finished[frame] ? reckoned - finished[frame] : finished[frame] - reckoned;
        if (frame >= SETTLED && mistaken > result.mistaken)
        {
            result.mistaken = mistaken;
        }
        result.latency += frame >= SETTLED ? finished[frame] - began : 0;
    }
    result.frame_time = (finished[FRAMES - 1] - finished[SETTLED - 1]) / (FRAMES - SETTLED);
    result.latency /= FRAMES - SETTLED;
    return result;
}

/* Where the GPU is the slower, a frame that begins at once queues behind the
 * last. Held back, it shows newer input, and frames come as often. */
TB_TEST(frame_pacer, a_busy_gpu_draws_as_many_frames_of_newer_input)
{
    const load cost = {.cpu = 3 * MILLISECOND, .gpu = 12 * MILLISECOND};
    const outcome unpaced = run(&cost, false);
    const outcome paced = run(&cost, true);

    TB_TEST_EXPECT_UINT(unpaced.latency, >, 20 * MILLISECOND);
    TB_TEST_EXPECT_UINT(paced.latency, <, 17 * MILLISECOND);
    TB_TEST_EXPECT_UINT(paced.frame_time, <, unpaced.frame_time + unpaced.frame_time / 50);
}

/* Frames of uneven cost cost few frames a second: the margin learns them. */
TB_TEST(frame_pacer, uneven_frames_leave_the_gpu_little_idle)
{
    const load cost = {.cpu = 2 * MILLISECOND, .gpu = 10 * MILLISECOND, .swing = 2 * MILLISECOND};
    const outcome unpaced = run(&cost, false);
    const outcome paced = run(&cost, true);

    TB_TEST_EXPECT_UINT(paced.latency, <, unpaced.latency);
    TB_TEST_EXPECT_UINT(paced.frame_time, <, unpaced.frame_time + unpaced.frame_time / 20);
}

/* Where the CPU is the slower there is no queue, and no frame is held back. */
TB_TEST(frame_pacer, an_idle_gpu_holds_no_frame_back)
{
    const load cost = {.cpu = 10 * MILLISECOND, .gpu = 4 * MILLISECOND};
    const outcome unpaced = run(&cost, false);
    const outcome paced = run(&cost, true);

    TB_TEST_EXPECT_UINT(paced.frame_time, ==, unpaced.frame_time);
    TB_TEST_EXPECT_UINT(paced.latency, ==, unpaced.latency);
}

/* A GPU without timestamps is learned from when it turns from one frame to
 * the next, and paced nearly as well. */
TB_TEST(frame_pacer, a_gpu_without_times_is_learned_from_its_turns)
{
    const load costs[] = {
        {.cpu = 3 * MILLISECOND, .gpu = 12 * MILLISECOND, .untimed = true},
        {.cpu = 2 * MILLISECOND, .gpu = 10 * MILLISECOND, .swing = MILLISECOND, .untimed = true}};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(costs); index++)
    {
        TB_TEST_CONTEXT("load %zu", index);
        const outcome unpaced = run(&costs[index], false);
        const outcome paced = run(&costs[index], true);
        TB_TEST_EXPECT_UINT(paced.latency, <, unpaced.latency - unpaced.latency / 5);
        TB_TEST_EXPECT_UINT(paced.frame_time, <, unpaced.frame_time + unpaced.frame_time / 20);
    }
}

/* Nothing is waited for before anything is known. */
TB_TEST(frame_pacer, a_new_pacer_holds_no_frame_back)
{
    tb_frame_pacer pacer = {0};

    TB_TEST_EXPECT_UINT(tb_frame_pacer_begin(&pacer, 5), ==, 5u);
    TB_TEST_EXPECT_UINT(tb_frame_pacer_submitted(&pacer, 5, 9, 0, true), ==, 9u);
    TB_TEST_EXPECT_UINT(tb_frame_pacer_begin(&pacer, 9), ==, 9u);
}

/* When the GPU finishes a frame is reckoned right whether or not frames are
 * held back, however many there were before. */
TB_TEST(frame_pacer, a_finish_is_reckoned_near_what_it_is)
{
    const load costs[] = {{.cpu = 3 * MILLISECOND, .gpu = 12 * MILLISECOND, .swing = MILLISECOND},
                          {.cpu = 9 * MILLISECOND, .gpu = 4 * MILLISECOND, .swing = MILLISECOND}};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(costs); index++)
    {
        TB_TEST_CONTEXT("load %zu", index);
        TB_TEST_EXPECT_UINT(run(&costs[index], false).mistaken, <, 4 * MILLISECOND);
        TB_TEST_EXPECT_UINT(run(&costs[index], true).mistaken, <, 4 * MILLISECOND);
    }
}

/* However wrong the reckoning, a frame waits no longer than one takes. */
TB_TEST(frame_pacer, a_wait_is_never_longer_than_a_frame)
{
    tb_frame_pacer pacer = {.gpu = 10 * MILLISECOND, .free_at = 5000 * MILLISECOND};

    TB_TEST_EXPECT_UINT(tb_frame_pacer_begin(&pacer, MILLISECOND), ==, 11 * MILLISECOND);
    tb_frame_pacer_idle(&pacer, 2 * MILLISECOND);
    TB_TEST_EXPECT_UINT(tb_frame_pacer_begin(&pacer, 2 * MILLISECOND), ==, 2 * MILLISECOND);
}
