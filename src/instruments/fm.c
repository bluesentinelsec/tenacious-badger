/* Operators that push each other's phases. Levels fall evenly in decibels, and rise as the chips'
 * do: the distance to the top shrinks by the same share each frame. */
#include "fm.h"

#include "badger/language.h"

#include "../audio/dsp/dsp_internal.h"

#include <string.h>

#define RANGE 96.0
/* From RANGE to a tenth of a decibel, in time constants. */
#define RISE_CONSTANTS 6.87
/* An operator at its loudest pushes others this many turns each way. */
#define PUSH_TURNS 4.0
#define LOG2_OF_10_OVER_20 0.16609640474436813

static double gain_of(double decibels)
{
    return decibels <= -RANGE ? 0.0 : exp2(decibels * LOG2_OF_10_OVER_20);
}

/* The factor of a frame that falls through the whole range in some seconds. */
static double falls_in(double seconds, double rate)
{
    return seconds <= 0.0 ? 0.0 : exp2(-RANGE * LOG2_OF_10_OVER_20 / (seconds * rate));
}

static tb_fm_plan plan_of(const tb_voice *voice, const tb_fm_desc *desc, const float *rows)
{
    const double rate = (double)voice->rate;
    const double quicker = exp2((double)(voice->note - 60.0f) / 12.0 * desc->key_scale);
    const double multiple = rows[TB_FM_MULTIPLE] < 0.5f ? 0.5 : (double)rows[TB_FM_MULTIPLE];
    const double softer = (double)(rows[TB_FM_VELOCITY] * (1.0f - voice->velocity)) * 30.0;
    const double rise = (double)rows[TB_FM_ATTACK] / quicker * rate;
    tb_fm_plan plan = {.speed = multiple * exp2((double)rows[TB_FM_DETUNE] / 1200.0) / rate,
                       .level = gain_of((double)rows[TB_FM_LEVEL] - softer),
                       .sustain = gain_of((double)rows[TB_FM_SUSTAIN]),
                       .rise = rise < 1.0 ? 0.0 : exp(-RISE_CONSTANTS / rise),
                       .decay = falls_in((double)rows[TB_FM_DECAY] / quicker, rate),
                       .fall = falls_in((double)rows[TB_FM_FALL] / quicker, rate),
                       .let_go = falls_in((double)rows[TB_FM_RELEASE] / quicker, rate)};
    if (rows[TB_FM_FALL] <= 0.0f)
    {
        plan.fall = 1.0;
    }
    return plan;
}

/* The loudness of an operator in the next frame. */
static double step_loudness(tb_fm_operator *state, const tb_fm_plan *plan)
{
    switch (state->stage)
    {
    case TB_FM_RISES:
        state->below *= plan->rise;
        state->gain = gain_of(-state->below);
        if (state->below < 0.1)
        {
            state->gain = 1.0;
            state->stage = TB_FM_FALLS;
        }
        break;
    case TB_FM_FALLS:
        state->gain *= plan->decay;
        if (state->gain <= plan->sustain)
        {
            state->gain = plan->sustain;
            state->stage = TB_FM_HELD;
        }
        break;
    case TB_FM_HELD:
        state->gain *= plan->fall;
        break;
    case TB_FM_LET_GO:
        state->gain *= plan->let_go;
        break;
    case TB_FM_SILENT:
        break;
    }
    if (state->stage != TB_FM_RISES && state->gain < 1.6e-5)
    {
        state->gain = 0.0;
        state->stage = TB_FM_SILENT;
    }
    return state->gain;
}

void tb_fm_release(tb_fm_voice *state, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        if (state->operators[index].stage != TB_FM_SILENT)
        {
            state->operators[index].stage = TB_FM_LET_GO;
        }
    }
}

static double write_frame(tb_fm_voice *state, const tb_fm_desc *desc, double pitch)
{
    const tb_fm_arrangement *const arrangement = desc->arrangement;
    double written[TB_FM_MOST_OPERATORS] = {0.0};
    double heard = 0.0;
    for (size_t index = 0; index < arrangement->count; index++)
    {
        tb_fm_operator *const own = &state->operators[index];
        const double loudness = step_loudness(own, &own->plan) * own->plan.level;
        double push = index == 0 ? 0.5 * (state->last[0] + state->last[1]) * desc->feedback : 0.0;
        for (size_t other = 0; other < index; other++)
        {
            if ((arrangement->pushed_by[index] >> other & 1) != 0)
            {
                push += written[other] * PUSH_TURNS;
            }
        }
        if (loudness > 0.0)
        {
            const double phase = own->phase + push;
            written[index] = loudness * (desc->wave == NULL
                                             ? tb_dsp_sine_at(phase)
                                             : desc->wave(desc->waves[index], tb_dsp_turn(phase)));
        }
        own->phase = tb_dsp_turn(own->phase + pitch * own->plan.speed);
        heard += (arrangement->heard >> index & 1) != 0 ? written[index] : 0.0;
    }
    state->last[1] = state->last[0];
    state->last[0] = written[0];
    return heard;
}

static bool is_heard(const tb_fm_voice *state, const tb_fm_arrangement *arrangement)
{
    for (size_t index = 0; index < arrangement->count; index++)
    {
        if ((arrangement->heard >> index & 1) != 0 && state->operators[index].stage != TB_FM_SILENT)
        {
            return true;
        }
    }
    return false;
}

/* Plan an operator again, if what it is planned by has changed. */
static void plan_again(tb_fm_operator *own, const tb_voice *voice, const tb_fm_desc *desc,
                       const float *rows)
{
    const float planned_for[3] = {voice->note, voice->velocity, (float)desc->key_scale};
    if (own->is_planned && memcmp(own->planned_for, planned_for, sizeof(planned_for)) == 0 &&
        memcmp(own->planned, rows, sizeof(own->planned)) == 0)
    {
        return;
    }
    own->plan = plan_of(voice, desc, rows);
    memcpy(own->planned, rows, sizeof(own->planned));
    memcpy(own->planned_for, planned_for, sizeof(planned_for));
    own->is_planned = true;
}

const float *tb_fm_vibrato(const float *slow, float cents, float *factors, size_t count)
{
    for (size_t frame = 0; frame < count && cents != 0.0f; frame++)
    {
        factors[frame] = exp2f(slow[frame] * cents / 1200.0f);
    }
    return cents != 0.0f ? factors : NULL;
}

const float *tb_fm_tremolo(const float *slow, float decibels, float *factors, size_t count)
{
    for (size_t frame = 0; frame < count && decibels != 0.0f; frame++)
    {
        factors[frame] = exp2f(-0.5f * (1.0f + slow[frame]) * decibels * (float)LOG2_OF_10_OVER_20);
    }
    return decibels != 0.0f ? factors : NULL;
}

bool tb_fm_render(tb_fm_voice *state, const tb_voice *voice, const tb_fm_desc *desc)
{
    size_t carriers = 0;
    for (size_t index = 0; index < desc->arrangement->count; index++)
    {
        plan_again(&state->operators[index], voice, desc, desc->rows + index * desc->stride);
        carriers += (size_t)(desc->arrangement->heard >> index & 1);
    }
    const double share = 0.6 / sqrt((double)carriers);
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        const float moved = desc->vibrato == NULL ? 1.0f : desc->vibrato[frame];
        const float loud = desc->tremolo == NULL ? 1.0f : desc->tremolo[frame];
        const double pitch = (double)(voice->pitch[frame] * moved);
        voice->samples_out[frame] = (float)(write_frame(state, desc, pitch) * share) * loud;
    }
    return is_heard(state, desc->arrangement);
}
