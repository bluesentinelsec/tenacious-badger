/* Foundry: a map of corridors, halls and lava, indoors and dark, lit by many lamps.
 *
 * - foundry.c is the host's scene: walking, the camera's own way, and the keys.
 * - foundry_map.c is the map, with no renderer: its sectors, faces, lamps and paths.
 * - foundry_world.c is what is seen of it. */
#ifndef FOUNDRY_H
#define FOUNDRY_H

#include "badger/host.h"

typedef struct foundry_world foundry_world;

/* A world with nothing in it yet. */
foundry_world *foundry_world_create(tb_host_context *context);
void foundry_world_destroy(foundry_world *world);

/* Load the next part, and say how far it is, from 0 to 1. */
tb_host_load foundry_world_load(foundry_world *world, float *progress);

/* Move the lamps, the smoke and what flows on to a time, before the frame begins. */
void foundry_world_update(foundry_world *world, double seconds);

/* Draw it, inside a frame. */
void foundry_world_draw(const foundry_world *world);

#endif
