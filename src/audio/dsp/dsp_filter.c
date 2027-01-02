/* The filters and delay lines of badger/dsp.h. A filter is a state-variable one whose integrators
 * are solved together with their feedback, after Andrew Simper: one structure gives every response,
 * and stays stable while its frequency moves. */
#include "dsp_internal.h"

#include "badger/assert.h"

#define TB_FILTER_NO_PEAK 0.70710678118654752
#define TB_FILTER_LEAST_RESONANCE 0.1
#define TB_FILTER_MOST_RESONANCE 50.0
#define TB_FILTER_MOST_GAIN 60.0
#define TB_FILTER_HIGHEST 0.49

/* What stays the same while a filter's frequency moves. */
typedef struct tb_filter_shape
{
    double damping; /* 1 over its resonance. */
    double scale;   /* Of the tangent of its frequency. */
    double input;   /* How much of each signal there is in what comes out. */
    double band;
    double low;
} tb_filter_shape;

/* What a frequency makes of it. */
typedef struct tb_filter_step
{
    double a1;
    double a2;
    double a3;
} tb_filter_step;

static tb_filter_shape shape_of(const tb_filter_desc *desc)
{
    const double sharp = desc->resonance == 0.0f
                             ? TB_FILTER_NO_PEAK
                             : tb_dsp_within((double)desc->resonance, TB_FILTER_LEAST_RESONANCE,
                                             TB_FILTER_MOST_RESONANCE);
    const double decibels =
        tb_dsp_within((double)desc->gain, -TB_FILTER_MOST_GAIN, TB_FILTER_MOST_GAIN);
    const double root = decibels != 0.0 ? pow(10.0, decibels / 40.0) : 1.0; /* Of the gain. */
    const double damping = 1.0 / sharp;
    tb_filter_shape shape = {.damping = damping, .scale = 1.0};
    switch (desc->kind)
    {
    case TB_FILTER_LOW_PASS:
        shape.low = 1.0;
        break;
    case TB_FILTER_HIGH_PASS:
        shape.input = 1.0;
        shape.band = -damping;
        shape.low = -1.0;
        break;
    case TB_FILTER_BAND_PASS:
        shape.band = damping;
        break;
    case TB_FILTER_NOTCH:
        shape.input = 1.0;
        shape.band = -damping;
        break;
    case TB_FILTER_ALL_PASS:
        shape.input = 1.0;
        shape.band = -2.0 * damping;
        break;
    case TB_FILTER_PEAK:
        shape.damping = damping / root;
        shape.input = 1.0;
        shape.band = shape.damping * (root * root - 1.0);
        break;
    case TB_FILTER_LOW_SHELF:
        shape.scale = 1.0 / sqrt(root);
        shape.input = 1.0;
        shape.band = damping * (root - 1.0);
        shape.low = root * root - 1.0;
        break;
    case TB_FILTER_HIGH_SHELF:
        shape.scale = sqrt(root);
        shape.input = root * root;
        shape.band = damping * (1.0 - root) * root;
        shape.low = 1.0 - root * root;
        break;
    }
    return shape;
}

/* `frequency` is a share of the sample rate. */
static tb_filter_step step_at(const tb_filter_shape *shape, double frequency)
{
    const double half = 0.5 * frequency;
    const double tangent = shape->scale * tb_dsp_sine(half) / tb_dsp_sine(half + 0.25);
    tb_filter_step step = {.a1 = 1.0 / (1.0 + tangent * (tangent + shape->damping))};
    step.a2 = tangent * step.a1;
    step.a3 = tangent * step.a2;
    return step;
}

void tb_filter_render(tb_filter *filter, const tb_filter_desc *desc, float rate, const float *scale,
                      const float *from, float *samples, size_t count)
{
    TB_ASSERT(filter != NULL);
    TB_ASSERT(desc != NULL);
    TB_ASSERT((from != NULL && samples != NULL) || count == 0);
    const double frames = tb_dsp_within((double)rate, TB_DSP_MIN_RATE, TB_DSP_MAX_RATE);
    const double least = 1.0 / frames;
    const double frequency =
        tb_dsp_within((double)desc->frequency / frames, least, TB_FILTER_HIGHEST);
    const tb_filter_shape shape = shape_of(desc);
    tb_filter_step step = step_at(&shape, frequency);
    double band_state = tb_dsp_keep(filter->band);
    double low_state = tb_dsp_keep(filter->low);
    /* An envelope that is held leaves the frequency as it is for most of a note. */
    float scaled = 1.0f;
    for (size_t frame = 0; frame < count; frame++)
    {
        const double input = isfinite(from[frame]) ? (double)from[frame] : 0.0;
        double rest = 0.0;
        double band = 0.0;
        double low = 0.0;
        if (scale != NULL && scale[frame] != scaled)
        {
            scaled = scale[frame];
            step = step_at(&shape,
                           tb_dsp_within((double)desc->frequency / frames * (double)scale[frame],
                                         least, TB_FILTER_HIGHEST));
        }
        rest = input - low_state;
        band = step.a1 * band_state + step.a2 * rest;
        low = low_state + step.a2 * band_state + step.a3 * rest;
        band_state = tb_dsp_keep(2.0 * band - band_state);
        low_state = tb_dsp_keep(2.0 * low - low_state);
        samples[frame] = (float)(shape.input * input + shape.band * band + shape.low * low);
    }
    filter->band = band_state;
    filter->low = low_state;
}

void tb_delay_line_init(tb_delay_line *line, float *samples, size_t capacity)
{
    TB_ASSERT(line != NULL);
    TB_ASSERT(samples != NULL);
    TB_ASSERT(capacity >= 4);
    *line = TB_LITERAL(tb_delay_line){.samples = samples, .capacity = capacity};
    tb_dsp_clear(samples, capacity);
}

void tb_delay_line_write(tb_delay_line *line, float sample)
{
    TB_ASSERT(line != NULL);
    line->samples[line->next] = (float)tb_dsp_keep((double)sample);
    line->next = line->next + 1 < line->capacity ? line->next + 1 : 0;
}

float tb_delay_line_read(const tb_delay_line *line, size_t delay)
{
    TB_ASSERT(line != NULL);
    TB_ASSERT(delay >= 1 && delay <= line->capacity);
    return line
        ->samples[line->next >= delay ? line->next - delay : line->next + line->capacity - delay];
}

float tb_delay_line_read_between(const tb_delay_line *line, double delay)
{
    TB_ASSERT(line != NULL);
    const double within = tb_dsp_within(delay, 2.0, (double)line->capacity - 2.0);
    const size_t whole = (size_t)within;
    const double part = within - (double)whole;
    const double before = (double)tb_delay_line_read(line, whole - 1);
    const double first = (double)tb_delay_line_read(line, whole);
    const double second = (double)tb_delay_line_read(line, whole + 1);
    const double after = (double)tb_delay_line_read(line, whole + 2);
    const double slope = 0.5 * (second - before);
    const double bend = before - 2.5 * first + 2.0 * second - 0.5 * after;
    const double twist = 0.5 * (after - before) + 1.5 * (first - second);
    return (float)(first + part * (slope + part * (bend + part * twist)));
}
