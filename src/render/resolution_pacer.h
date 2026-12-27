/* At what share of the output's resolution to draw the scene, so that the GPU
 * finishes a frame in the time there is for one. It is told what frames took and
 * tells a scale, and calls no clock. A change of scale makes every texture of
 * the scene's size again, so it goes by steps, and waits to be sure of one. */
#ifndef TB_RESOLUTION_PACER_H
#define TB_RESOLUTION_PACER_H

#include <stdint.h>

/* A step from one scale to the next, of the output's resolution each way. */
#define TB_RESOLUTION_STEP 0.05f

/* All zero for one that has seen nothing. */
typedef struct tb_resolution_pacer
{
    float scale;   /* what frames are drawn at; 0 before the first */
    float highest; /* the scales it was last allowed */
    float lowest;
    uint32_t settling; /* frames until what is measured was drawn at `scale` */
    uint32_t measured; /* frames measured since, and what they took together */
    double seconds;
    uint32_t spare; /* measurements in a row that left room for a step up */
} tb_resolution_pacer;

/* The scale of the next frame, from `lowest` to `highest`. `budget` is the
 * seconds there are for a frame, over 0, and `gpu` what the GPU took over the
 * last one measured, 0 where none is yet. */
float tb_resolution_pacer_frame(tb_resolution_pacer *pacer, float lowest, float highest,
                                double budget, double gpu);

#endif
