/* What the cases of the software renderer draw with: a device with no window, a target
 * to read back, and a few shaders of their own. */
#ifndef SOFT_EASEL_H
#define SOFT_EASEL_H

#include "badger/rhi.h"

#include <stddef.h>

/* More than a tile each way, and neither a whole number of tiles nor of quads. */
#define EASEL_WIDE 151
#define EASEL_HIGH 101
#define EASEL_PIXELS (EASEL_WIDE * EASEL_HIGH)
/* The most vertices that are set at once. */
#define EASEL_VERTICES 4096

typedef struct easel_vertex
{
    float position[4]; /* in clip space */
    float color[4];
} easel_vertex;

typedef enum easel_shader
{
    VS_THROUGH,     /* a vertex's position and its color, as they are */
    VS_EVERYWHERE,  /* a triangle over everything, blue by its instance's number */
    VS_NO_POSITION, /* a vertex shader that gives no position */
    PS_COLOR,       /* the color between the corners */
    PS_FLAT,        /* the first corner's color */
    PS_PLACE,       /* where the pixel is, its depth, and 1 on a front face */
    PS_DISCARD,     /* the color, where its red is 0.25 or more */
    PS_CONSTANTS,   /* the first of the push constants, and two of buffer 0 */
    PS_TWO,         /* the color, and what it lacks of white */
    EASEL_SHADERS
} easel_shader;

typedef struct easel
{
    tb_rhi_device *device;
    tb_rhi_shader shaders[EASEL_SHADERS];
    tb_rhi_texture color, depth;
    tb_rhi_buffer vertices, indices, readback;
    tb_rhi_command_list *list;
    float pixels[EASEL_HIGH][EASEL_WIDE][4]; /* what was read back last */
} easel;

easel *easel_open(void);
void easel_close(easel *e);

tb_rhi_buffer easel_buffer(easel *e, uint64_t size, uint32_t usage, tb_rhi_memory memory);
tb_rhi_texture easel_target(easel *e, tb_rhi_format format, uint32_t usage);

/* A pipeline of two shaders on the easel's target, to change before it is made. */
tb_rhi_graphics_pipeline_desc easel_describe(const easel *e, easel_shader vertex,
                                             easel_shader pixel);
tb_rhi_pipeline easel_pipeline(easel *e, const tb_rhi_graphics_pipeline_desc *desc);

/* Begin a list and a pass on the target, cleared; with depth, cleared to a value, when
 * the value is 0 or more. */
void easel_begin(easel *e, float depth);
void easel_set_vertices(easel *e, const easel_vertex *vertices, size_t count);
void easel_draw(easel *e, tb_rhi_pipeline pipeline, uint32_t first, uint32_t count);
/* End the pass, run the list, and read the target, or another of its format, back. */
void easel_finish(easel *e);
void easel_finish_from(easel *e, tb_rhi_texture texture);

/* A corner at a pixel's place on the target, `w` from the eye. */
easel_vertex easel_corner(float x, float y, float depth, float w, const float color[4]);
/* Two triangles that make a rectangle, wound counter-clockwise. */
void easel_rectangle(easel_vertex out[6], float left, float top, float right, float bottom,
                     float depth, const float color[4]);
/* How many pixels have a value in a channel. */
size_t easel_count(const easel *e, size_t channel, float value);

#endif
