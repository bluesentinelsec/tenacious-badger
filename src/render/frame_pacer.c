/* When a frame should begin (frame_pacer.h). */
#include "frame_pacer.h"

/* A frame that takes longer than the last is believed sooner than one that
 * takes less: expecting too little of a frame leaves the GPU idle. */
#define TB_PACER_RISE 2u
#define TB_PACER_FALL 16u
/* The margin grows by this when a frame held back came too late, and shrinks
 * by the other when it did not. */
#define TB_PACER_MARGIN_STEP 250000u
#define TB_PACER_MARGIN_EASE 5000u

static uint64_t tb_pacer_smooth(uint64_t old, uint64_t measured)
{
    if (old == 0)
    {
        return measured;
    }
    if (measured > old)
    {
        return old + (measured - old) / TB_PACER_RISE;
    }
    return old - (old - measured) / TB_PACER_FALL;
}

uint64_t tb_frame_pacer_begin(tb_frame_pacer *pacer, uint64_t now)
{
    const uint64_t lead = pacer->cpu + pacer->margin;

    pacer->held = false;
    if (pacer->gpu == 0 || pacer->free_at <= now || pacer->free_at - now <= lead)
    {
        return now;
    }
    pacer->held = true;
    /* Never longer than a frame, however wrong the reckoning. */
    const uint64_t wait = pacer->free_at - now - lead;
    return now + (wait < pacer->gpu ? wait : pacer->gpu);
}

void tb_frame_pacer_turned(tb_frame_pacer *pacer, uint64_t now)
{
    if (!pacer->timed && pacer->turned_at != 0 && pacer->turns > 0)
    {
        pacer->gpu = tb_pacer_smooth(pacer->gpu, (now - pacer->turned_at) / pacer->turns);
    }
    pacer->turned_at = now;
    pacer->turns = 0;
    pacer->free_at = now + pacer->gpu;
}

void tb_frame_pacer_idle(tb_frame_pacer *pacer, uint64_t now)
{
    if (pacer->free_at > now)
    {
        pacer->free_at = now;
    }
}

uint64_t tb_frame_pacer_submitted(tb_frame_pacer *pacer, uint64_t began, uint64_t submitted,
                                  uint64_t gpu, bool starved)
{
    const uint64_t most = pacer->gpu / 2;

    pacer->timed = gpu != 0;
    pacer->turns++;
    if (starved)
    {
        pacer->turned_at = 0;
    }
    if (pacer->held && starved)
    {
        pacer->margin += TB_PACER_MARGIN_STEP;
        if (!pacer->timed)
        {
            /* It may take less than was learned, which only a turn can tell:
             * expecting less of it brings one. */
            pacer->gpu -= pacer->gpu / TB_PACER_FALL;
        }
    }
    else if (pacer->held && pacer->margin >= TB_PACER_MARGIN_EASE)
    {
        pacer->margin -= TB_PACER_MARGIN_EASE;
    }
    if (pacer->margin > most)
    {
        pacer->margin = most;
    }
    pacer->cpu = tb_pacer_smooth(pacer->cpu, submitted - began);
    if (pacer->timed)
    {
        pacer->gpu = tb_pacer_smooth(pacer->gpu, gpu);
    }
    if (starved || pacer->free_at < submitted)
    {
        pacer->free_at = submitted;
    }
    pacer->free_at += pacer->gpu;
    return pacer->free_at;
}
