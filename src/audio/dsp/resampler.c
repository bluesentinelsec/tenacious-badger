/* badger/resampler.h: a sinc under a Kaiser window. The table holds the weights for 256 places
 * between two samples, and the two nearest a place are read and blended. */
#include "dsp_internal.h"

#include "badger/assert.h"
#include "badger/resampler.h"

#include <string.h>

#define TB_RESAMPLER_PHASES ((size_t)256)
#define TB_RESAMPLER_MOST_STEP 64.0
#define TB_RESAMPLER_PI 3.14159265358979323846
/* Weights of an oversampler's filter on the samples it is given. */
#define TB_OVERSAMPLER_TAPS ((size_t)32)
#define TB_OVERSAMPLER_MIDDLE ((size_t)16)
#define TB_OVERSAMPLER_WINDOW 8.0

struct tb_resampler
{
    tb_allocator allocator;
    size_t size;    /* Bytes of it. */
    size_t reach;   /* Samples on each side. */
    double cut;     /* Of half the rate. */
    double window;  /* The Kaiser window's shape. */
    float *weights; /* After it: 2 * reach for each place, and one place more than phases. */
};

/* The modified Bessel function of the first kind and order 0. */
static double bessel(double x)
{
    const double quarter = 0.25 * x * x;
    double term = 1.0;
    double sum = 1.0;
    for (int index = 1; index < 60; index++)
    {
        term *= quarter / ((double)index * (double)index);
        sum += term;
    }
    return sum;
}

/* A low pass at `cut` of half the rate, `away` samples from its middle, over `reach`. */
static double weight_at(double away, double reach, double cut, double window)
{
    const double share = away / reach;
    const double angle = TB_RESAMPLER_PI * cut * away;
    if (share <= -1.0 || share >= 1.0)
    {
        return 0.0;
    }
    return (fabs(angle) < 1e-9 ? 1.0 : sin(angle) / angle) *
           bessel(window * sqrt(1.0 - share * share)) / bessel(window);
}

tb_resampler *tb_resampler_create(tb_resampler_quality quality, const tb_allocator *allocator)
{
    static const size_t reaches[] = {8, 16, 32};
    static const double cuts[] = {0.85, 0.89, 0.91};
    static const double windows[] = {6.0, 8.0, 9.0};
    TB_ASSERT((unsigned)quality <= TB_RESAMPLER_BEST);
    const tb_allocator resolved = tb_allocator_resolve(allocator);
    const size_t reach = reaches[quality];
    const size_t size =
        sizeof(tb_resampler) + (TB_RESAMPLER_PHASES + 1) * 2 * reach * sizeof(float);
    tb_resampler *const resampler =
        (tb_resampler *)tb_allocator_calloc(&resolved, 1, size, TB_ALIGN_OF(tb_resampler));
    resampler->allocator = resolved;
    resampler->size = size;
    resampler->weights = (float *)(resampler + 1);
    resampler->reach = reach;
    resampler->cut = cuts[quality];
    resampler->window = windows[quality];
    for (size_t phase = 0; phase <= TB_RESAMPLER_PHASES; phase++)
    {
        const double part = (double)phase / (double)TB_RESAMPLER_PHASES;
        float *const row = resampler->weights + phase * 2 * reach;
        double weights[64] = {0};
        double sum = 0.0;
        for (size_t tap = 0; tap < 2 * reach; tap++)
        {
            /* The place is `part` after the sample numbered reach - 1. */
            weights[tap] = weight_at((double)tap - (double)(reach - 1) - part, (double)reach,
                                     cuts[quality], windows[quality]);
            sum += weights[tap];
        }
        for (size_t tap = 0; tap < 2 * reach; tap++)
        {
            row[tap] = (float)(weights[tap] / sum);
        }
    }
    return resampler;
}

void tb_resampler_destroy(tb_resampler *resampler)
{
    if (resampler != NULL)
    {
        const tb_allocator allocator = resampler->allocator;
        tb_allocator_free(&allocator, resampler, resampler->size, TB_ALIGN_OF(tb_resampler));
    }
}

size_t tb_resampler_reach(const tb_resampler *resampler, double step)
{
    TB_ASSERT(resampler != NULL);
    const double speed = tb_dsp_within(step, 1.0, TB_RESAMPLER_MOST_STEP);
    return (size_t)ceil((double)resampler->reach * speed);
}

/* A place read faster than the rate: the filter is as much wider as the speed is greater, and its
 * weights are found between those of the table. */
static float at_speed(const tb_resampler *resampler, const float *samples, size_t count,
                      double position, double speed)
{
    const double reach = (double)resampler->reach;
    const double first = ceil(position - reach * speed);
    const double last = floor(position + reach * speed);
    double sum = 0.0;
    double whole = 0.0;
    for (double at = first; at <= last; at += 1.0)
    {
        /* In the table, a weight `away` from the middle is in the row of its part. */
        const double away = (at - position) / speed + (reach - 1.0);
        const double tap = ceil(away);
        const double place = (tap - away) * (double)TB_RESAMPLER_PHASES;
        const size_t phase = (size_t)place;
        double weight = 0.0;
        if (away <= -1.0 || tap >= 2.0 * reach)
        {
            continue;
        }
        const size_t column = (size_t)tap;
        const float *const row = resampler->weights + phase * 2 * resampler->reach + column;
        weight = (double)row[0];
        if (phase < TB_RESAMPLER_PHASES)
        {
            weight += (place - (double)phase) * ((double)row[2 * resampler->reach] - weight);
        }
        whole += weight;
        if (at >= 0.0 && at < (double)count)
        {
            sum += weight * (double)samples[(size_t)at];
        }
    }
    return whole > 0.0 ? (float)(sum / whole) : 0.0f;
}

float tb_resampler_at(const tb_resampler *resampler, const float *samples, size_t count,
                      double position, double step)
{
    TB_ASSERT(resampler != NULL);
    TB_ASSERT(samples != NULL || count == 0);
    const size_t taps = 2 * resampler->reach;
    const double whole = floor(position);
    float near_edge[64] = {0};
    const float *window = near_edge;
    if (!(position > -(double)taps * TB_RESAMPLER_MOST_STEP) ||
        !(position < (double)count + (double)taps * TB_RESAMPLER_MOST_STEP))
    {
        return 0.0f;
    }
    if (step > 1.0)
    {
        return at_speed(resampler, samples, count, position,
                        tb_dsp_within(step, 1.0, TB_RESAMPLER_MOST_STEP));
    }
    const double first = whole - (double)(resampler->reach - 1);
    if (first >= 0.0 && first + (double)taps <= (double)count)
    {
        window = samples + (size_t)first;
    }
    else
    {
        for (size_t tap = 0; tap < taps; tap++)
        {
            const double at = first + (double)tap;
            near_edge[tap] = at >= 0.0 && at < (double)count ? samples[(size_t)at] : 0.0f;
        }
    }
    const double place = (position - whole) * (double)TB_RESAMPLER_PHASES;
    const size_t phase = (size_t)place;
    const float *const row = resampler->weights + phase * taps;
    const float before = tb_dsp_dot(window, row, taps);
    if ((double)phase == place)
    {
        return before;
    }
    return before +
           (float)(place - (double)phase) * (tb_dsp_dot(window, row + taps, taps) - before);
}

void tb_resampler_render(const tb_resampler *resampler, const float *from, size_t length,
                         double *position, double step, float *samples, size_t count)
{
    TB_ASSERT(resampler != NULL);
    TB_ASSERT(position != NULL);
    TB_ASSERT(samples != NULL || count == 0);
    const double speed = tb_dsp_within(step, 0.0, TB_RESAMPLER_MOST_STEP);
    for (size_t frame = 0; frame < count; frame++)
    {
        samples[frame] = tb_resampler_at(resampler, from, length, *position, speed);
        *position += speed;
    }
}

/* A stage doubles the rate with a half-band filter of 63 weights, every other one of which is 0 but
 * for the middle one: half of what it writes is what it was given, late. */
void tb_oversampler_init(tb_oversampler *oversampler, unsigned factor)
{
    double weights[TB_OVERSAMPLER_TAPS] = {0};
    double sum = 0.0;
    TB_ASSERT(oversampler != NULL);
    *oversampler = TB_LITERAL(tb_oversampler){0};
    while (oversampler->stages < 3 && (2u << oversampler->stages) <= factor)
    {
        oversampler->stages++;
    }
    for (size_t tap = 0; tap < TB_OVERSAMPLER_TAPS; tap++)
    {
        weights[tap] = weight_at(2.0 * (double)tap - 31.0, 32.0, 0.5, TB_OVERSAMPLER_WINDOW);
        sum += weights[tap];
    }
    for (size_t tap = 0; tap < TB_OVERSAMPLER_TAPS; tap++)
    {
        oversampler->weights[tap] = (float)(weights[tap] / sum);
    }
}

unsigned tb_oversampler_factor(const tb_oversampler *oversampler)
{
    TB_ASSERT(oversampler != NULL);
    return 1u << oversampler->stages;
}

size_t tb_oversampler_latency(const tb_oversampler *oversampler)
{
    /* 31 samples of a stage's own rate, and a sample more where that is no whole number of them. */
    static const size_t late[] = {0, 31, 47, 55};
    TB_ASSERT(oversampler != NULL);
    return late[oversampler->stages];
}

/* Keep a sample twice, so that the last 32 always lie in a row. The oldest of them. */
static const float *keep_last(float *ring, size_t *next, float sample)
{
    ring[*next] = sample;
    ring[*next + TB_OVERSAMPLER_TAPS] = sample;
    *next = (*next + 1) % TB_OVERSAMPLER_TAPS;
    return ring + *next;
}

void tb_oversampler_up(tb_oversampler *oversampler, const float *from, float *samples, size_t count)
{
    TB_ASSERT(oversampler != NULL);
    TB_ASSERT((from != NULL && samples != NULL) || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        float made[TB_OVERSAMPLER_MOST] = {0};
        made[0] = from[frame];
        for (unsigned stage = 0; stage < oversampler->stages; stage++)
        {
            float given[TB_OVERSAMPLER_MOST] = {0};
            const size_t held = (size_t)1 << stage;
            for (size_t index = 0; index < held; index++)
            {
                given[index] = made[index];
            }
            for (size_t index = 0; index < held; index++)
            {
                const float *const last =
                    keep_last(oversampler->up[stage], &oversampler->next_up[stage], given[index]);
                made[2 * index] = tb_dsp_dot(last, oversampler->weights, TB_OVERSAMPLER_TAPS);
                made[2 * index + 1] = last[TB_OVERSAMPLER_MIDDLE];
            }
        }
        float *const to = samples + (frame << oversampler->stages);
        for (size_t index = 0; index < (size_t)1 << oversampler->stages; index++)
        {
            to[index] = made[index];
        }
    }
}

static float halve(tb_oversampler *oversampler, unsigned stage, float even, float odd)
{
    const size_t at = oversampler->next_down[stage];
    /* The sample between, 16 pairs ago, before this pair's takes its place half way round. */
    float *const between = oversampler->odd[stage];
    const float middle = between[(at + TB_OVERSAMPLER_MIDDLE) % TB_OVERSAMPLER_TAPS];
    const float *const last =
        keep_last(oversampler->even[stage], &oversampler->next_down[stage], even);
    const float made =
        0.5f * (middle + tb_dsp_dot(last, oversampler->weights, TB_OVERSAMPLER_TAPS));
    between[at] = odd;
    if (stage > 0)
    {
        const float late = oversampler->held[stage];
        oversampler->held[stage] = made;
        return late;
    }
    return made;
}

void tb_oversampler_down(tb_oversampler *oversampler, const float *from, float *samples,
                         size_t count)
{
    TB_ASSERT(oversampler != NULL);
    TB_ASSERT((from != NULL && samples != NULL) || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        float made[TB_OVERSAMPLER_MOST] = {0};
        memcpy(made, from + (frame << oversampler->stages), sizeof(*made) << oversampler->stages);
        for (unsigned stage = oversampler->stages; stage > 0; stage--)
        {
            for (size_t index = 0; index < (size_t)1 << (stage - 1); index++)
            {
                made[index] = halve(oversampler, stage - 1, made[2 * index], made[2 * index + 1]);
            }
        }
        samples[frame] = made[0];
    }
}
