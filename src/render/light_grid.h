/* Which lights may reach a pixel, so that it is lit by those and no others. The
 * view is cut into columns, into rows, and into slices by depth; each has a mask
 * with a bit for each light whose reach touches it, and a pixel's lights are those
 * in all three of its masks. A light that reaches a pixel always has its bit there,
 * so the picture is the one that every light at every pixel would give, and lights
 * keep their order. A light touches a rectangle of the view, which a column and a
 * row say as well as a mask for each of their tiles would, for far less writing.
 *
 * Made on the CPU, from the lights as the shaders read them, for any backend. */
#ifndef TB_LIGHT_GRID_H
#define TB_LIGHT_GRID_H

#include "renderer_internal.h"

/* As shaders/Engine/Private/Lighting.hlsli has them. */
#define TB_LIGHT_COLUMNS 32u
#define TB_LIGHT_ROWS 18u
#define TB_LIGHT_SLICES 32u
/* The first mask of the rows, and of the slices, and how many there are. */
#define TB_LIGHT_FIRST_ROW TB_LIGHT_COLUMNS
#define TB_LIGHT_FIRST_SLICE (TB_LIGHT_COLUMNS + TB_LIGHT_ROWS)
#define TB_LIGHT_MASKS (TB_LIGHT_FIRST_SLICE + TB_LIGHT_SLICES)

/* Where the view is, and what it sees. */
typedef struct tb_light_view
{
    tb_mat4 clip; /* from the world, as the frame is drawn with it */
    tb_vec3 position;
    tb_quat orientation;
    bool perspective;
} tb_light_view;

/* A pixel's slice is log2(max(depth + shift, least)) * scale + bias, in whole
 * numbers from 0 to the last, where its depth is along the way the view looks. */
typedef struct tb_light_slicing
{
    float shift;
    float least;
    float scale;
    float bias;
} tb_light_slicing;

/* The words of 32 lights in a mask for `count` of them. */
size_t tb_light_grid_words(size_t count);

/* The masks, one after another: each column's from the left, each row's from the
 * top, then each slice's from the nearest. `masks` has tb_light_grid_words(count)
 * words for each of #TB_LIGHT_MASKS. A light without a range is in them all. */
void tb_light_grid_make(const tb_light_view *view, const tb_packed_light *lights, size_t count,
                        uint32_t *masks, tb_light_slicing *slicing);

#endif
