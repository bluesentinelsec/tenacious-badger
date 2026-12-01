/* The sky scenes' shared parts: the shapes under a sky, procedural or a
 * cube map made in memory (sky.c). */
#ifndef SKY_H
#define SKY_H

#include "badger/host_kit.h"

#include <stdbool.h>

/* Make the shapes and the sky: a cube map's when `cube` is true. */
bool sky_create_any(tb_host_kit *box, void **state, bool cube);
void sky_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame);
void sky_destroy(tb_host_kit *box, void *state);

#endif
