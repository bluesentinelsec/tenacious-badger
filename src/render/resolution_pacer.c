/* The scale that holds a frame rate: down at once and as far as needed when
 * the GPU takes too long, and up a step at a time when it has long had room. */
#include "resolution_pacer.h"

#include "badger/assert.h"

#include <math.h>
#include <stdbool.h>

/* Frames between one drawn and its time read back, and one more. */
#define TB_RESOLUTION_SETTLING 6u
/* Frames measured together, so that one slow frame decides nothing. */
#define TB_RESOLUTION_WINDOW 10u
/* Measurements in a row with room to spare before a step up. */
#define TB_RESOLUTION_PATIENCE 3u
/* How much of a frame's time the GPU may take: the rest is for what is not
 * measured, the display's own work among it. */
#define TB_RESOLUTION_SHARE 0.9
/* How much of that a step up may be expected to take, so that it is not taken
 * back at once. */
#define TB_RESOLUTION_ROOM 0.92

static float tb_resolution_clamp(float scale, float lowest, float highest)
{
    return fmaxf(lowest, fminf(scale, highest));
}

/* Draw at another scale from now, and measure anew. */
static void tb_resolution_move(tb_resolution_pacer *pacer, float scale)
{
    pacer->scale = scale;
    pacer->settling = TB_RESOLUTION_SETTLING;
    pacer->measured = 0;
    pacer->seconds = 0.0;
    pacer->spare = 0;
}

/* The whole steps in a scale, a rounding error short of the next one or not. */
static float tb_resolution_steps(float scale)
{
    return floorf(scale / TB_RESOLUTION_STEP + 0.01f);
}

/* Decide by what a frame took on average at the present scale. */
static void tb_resolution_decide(tb_resolution_pacer *pacer, double allowed, double mean)
{
    const float steps = tb_resolution_steps(pacer->scale);
    const float up =
        tb_resolution_clamp((steps + 1.0f) * TB_RESOLUTION_STEP, pacer->lowest, pacer->highest);
    const double grown = (double)(up / pacer->scale);

    if (mean > allowed)
    {
        /* As if all of a frame's cost were its pixels', which asks too little
         * where some is not, and is asked again. */
        const float wanted = pacer->scale * (float)sqrt(allowed / mean);
        const float down = fminf(tb_resolution_steps(wanted) * TB_RESOLUTION_STEP,
                                 pacer->scale - TB_RESOLUTION_STEP * 0.5f);
        const float scale = tb_resolution_clamp(down, pacer->lowest, pacer->highest);
        pacer->spare = 0;
        if (scale < pacer->scale)
        {
            tb_resolution_move(pacer, scale);
        }
        return;
    }
    const bool room = up > pacer->scale && mean * grown * grown < allowed * TB_RESOLUTION_ROOM;
    pacer->spare = room ? pacer->spare + 1u : 0u;
    if (pacer->spare == TB_RESOLUTION_PATIENCE)
    {
        tb_resolution_move(pacer, up);
    }
}

float tb_resolution_pacer_frame(tb_resolution_pacer *pacer, float lowest, float highest,
                                double budget, double gpu)
{
    TB_ASSERT(pacer != NULL && lowest > 0.0f && lowest <= highest && budget > 0.0);
    if (pacer->scale <= 0.0f)
    {
        tb_resolution_move(pacer, highest);
    }
    if (pacer->lowest != lowest || pacer->highest != highest)
    {
        const float scale = tb_resolution_clamp(pacer->scale, lowest, highest);
        pacer->lowest = lowest;
        pacer->highest = highest;
        if (scale != pacer->scale)
        {
            tb_resolution_move(pacer, scale);
        }
    }
    if (pacer->settling > 0)
    {
        pacer->settling--;
        return pacer->scale;
    }
    if (gpu <= 0.0)
    {
        return pacer->scale;
    }
    pacer->seconds += gpu;
    pacer->measured++;
    if (pacer->measured == TB_RESOLUTION_WINDOW)
    {
        const double mean = pacer->seconds / (double)pacer->measured;
        pacer->measured = 0;
        pacer->seconds = 0.0;
        tb_resolution_decide(pacer, budget * TB_RESOLUTION_SHARE, mean);
    }
    return pacer->scale;
}
