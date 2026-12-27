/* When a frame should begin, so that its work reaches the GPU just as the GPU
 * is free for it: no sooner, since its input would grow old in a queue, and no
 * later, since the GPU would stand idle. It is told of times and tells one,
 * and calls no clock. Times are nanoseconds of any one clock. */
#ifndef TB_FRAME_PACER_H
#define TB_FRAME_PACER_H

#include <stdbool.h>
#include <stdint.h>

/* All zero for one that has seen nothing, which holds no frame back. */
typedef struct tb_frame_pacer
{
    uint64_t cpu;       /* from a frame's beginning to its submission, smoothed */
    uint64_t gpu;       /* the GPU's work on a frame, smoothed; 0 for unknown yet */
    uint64_t free_at;   /* when the GPU is expected to have finished all it has */
    uint64_t margin;    /* how much sooner than expected to be there */
    bool held;          /* the frame begun last was held back */
    bool timed;         /* the GPU's times are measured, and not learned from its turns */
    uint64_t turned_at; /* when the GPU was last seen to turn from frame to frame; 0 for never */
    uint64_t turns;     /* frames submitted since, the GPU busy all along */
} tb_frame_pacer;

/* When the next frame should begin: `now`, or later. */
uint64_t tb_frame_pacer_begin(tb_frame_pacer *pacer, uint64_t now);

/* The GPU finished the frame before the last one, and began the last, at
 * `now`: seen, where the rest is reckoned. Where the GPU's times are not
 * measured, how long a frame takes it is learned from this. */
void tb_frame_pacer_turned(tb_frame_pacer *pacer, uint64_t now);

/* The GPU has nothing left to do at `now`. */
void tb_frame_pacer_idle(tb_frame_pacer *pacer, uint64_t now);

/* A frame begun at `began` was submitted at `submitted`; `gpu` is what the
 * GPU last took for one, 0 where it is not measured, and `starved` whether it had nothing
 * to do as the frame came. Returns when the GPU should finish it. */
uint64_t tb_frame_pacer_submitted(tb_frame_pacer *pacer, uint64_t began, uint64_t submitted,
                                  uint64_t gpu, bool starved);

#endif
