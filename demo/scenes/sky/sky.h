/* The sky scenes' shared parts: the shapes under a sky, procedural or a
 * cube map made in memory (sky.c). */
#ifndef SKY_H
#define SKY_H

#include "demo_kit.h"

#include <stdbool.h>

/* Make the shapes and the sky: a cube map's when `cube` is true. */
bool sky_create_any(demo_kit *box, void **state, bool cube);
void sky_draw(demo_kit *box, void *state, const demo_kit_frame *frame);
void sky_destroy(demo_kit *box, void *state);

#endif
