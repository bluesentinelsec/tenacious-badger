/* What the passes that look around the screen share: the constants of
 * ScreenSpace.hlsli, by which a pixel of the depth buffer is a place before the
 * camera, and a place a pixel. */
#ifndef TB_RENDER_SCREEN_SPACE_H
#define TB_RENDER_SCREEN_SPACE_H

#include "renderer_internal.h"

/* As the shaders' ScreenConstants lays them out. */
typedef struct tb_screen_constants
{
    uint32_t depth;
    uint32_t normal;
    uint32_t input; /* a texture that some passes read besides, by its bindless index */
    uint32_t turn;  /* of the noise, from frame to frame; 0 where nothing averages frames */
    tb_vec4 unproject;
    tb_vec4 right;
    tb_vec4 up;
    tb_vec4 back;
    tb_vec4 distance;
    uint32_t slices;
    uint32_t steps;
    uint32_t surface;
    uint32_t unused;
} tb_screen_constants;

/* The constants of a frame of the camera seen through a projection, but for the
 * textures' indices, the slices and the steps, for a pass that looks `reach` meters
 * around. */
tb_screen_constants tb_screen_constants_of(const tb_renderer *renderer, const tb_mat4 *projection,
                                           float reach);

/* What makes meters away of a depth, seen through a projection: x / (depth + y) in
 * perspective, where z is 1, and x * depth + y without. */
tb_vec4 tb_screen_distance(const tb_renderer *renderer, const tb_mat4 *projection);

#endif
