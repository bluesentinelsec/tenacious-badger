/* The grid of lights: each light's reach, as a sphere, projected to the tiles
 * and the slices it touches. */
#include "light_grid.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

#define LIGHTS_A_WORD 32u
/* The nearest depth a slice begins at, in meters: what is nearer to the eye than
 * this is in the first. */
#define LEAST_DEPTH 0.1f
/* How far past its bounds a light is put, in slices and in tiles, against what
 * rounding makes of a pixel's place in the shader. */
#define SLICE_SLACK 0.02f
#define TILE_SLACK 0.02f

/* A light's reach. */
typedef struct light_reach
{
    tb_vec3 middle;
    float radius;
    bool everywhere;
} light_reach;

/* The view's own directions, and how a step along one moves a point a meter
 * before the eye, or anywhere for an orthographic view, in clip coordinates. */
typedef struct light_axis
{
    tb_vec3 way;
    float middle;
    float step;
} light_axis;

size_t tb_light_grid_words(size_t count)
{
    return (count + LIGHTS_A_WORD - 1u) / LIGHTS_A_WORD;
}

static light_reach light_reach_of(const tb_packed_light *light)
{
    light_reach reach = {.middle = {light->position.x, light->position.y, light->position.z},
                         .everywhere = true};

    if (light->direction.w == (float)TB_LIGHT_DIRECTIONAL || !(light->position.w > 0.0f))
    {
        return reach;
    }
    reach.radius = 1.0f / sqrtf(light->position.w);
    reach.everywhere = false;
    if (light->direction.w == (float)TB_LIGHT_SPOT && light->cone.x > 0.5f)
    {
        /* The sphere through a narrow cone's point and the rim of its end. */
        const float radius = reach.radius / (2.0f * light->cone.x);
        const tb_vec3 way = {light->direction.x, light->direction.y, light->direction.z};
        reach.middle = tb_vec3_add(reach.middle, tb_vec3_scale(way, radius));
        reach.radius = radius;
    }
    return reach;
}

/* Of a point in the world, clip x over w, or y. */
static float light_project(const tb_mat4 *clip, tb_vec3 point, bool down)
{
    const tb_vec4 at =
        tb_mat4_transform(*clip, TB_LITERAL(tb_vec4){point.x, point.y, point.z, 1.0f});
    return (down ? at.y : at.x) / at.w;
}

static light_axis light_axis_of(const tb_light_view *view, tb_vec3 way, bool down)
{
    const tb_vec3 ahead = tb_vec3_add(
        view->position, tb_quat_rotate(view->orientation, TB_LITERAL(tb_vec3){0.0f, 0.0f, -1.0f}));
    light_axis axis = {.way = tb_quat_rotate(view->orientation, way)};

    axis.middle = light_project(&view->clip, ahead, down);
    axis.step = light_project(&view->clip, tb_vec3_add(ahead, axis.way), down) - axis.middle;
    return axis;
}

/* The clip coordinates a sphere spans along an axis: `along` it from the eye, and
 * `depth` ahead of it. The whole view for one that the eye's plane cuts. */
static void light_span(const light_axis *axis, bool perspective, float along, float depth,
                       float radius, float *from, float *to)
{
    float low = along - radius;
    float high = along + radius;

    if (perspective)
    {
        /* The slopes of the two lines from the eye that touch the circle. */
        const float square = depth * depth - radius * radius;
        const float touch = radius * sqrtf(fmaxf(along * along + square, 0.0f));
        if (depth <= radius || square <= 0.0f)
        {
            *from = -1.0f;
            *to = 1.0f;
            return;
        }
        low = (along * depth - touch) / square;
        high = (along * depth + touch) / square;
    }
    low = axis->middle + low * axis->step;
    high = axis->middle + high * axis->step;
    *from = fminf(low, high);
    *to = fmaxf(low, high);
}

/* The cells, of `count`, from one place to another of 0 to 1 across them; false
 * where they are all outside it. */
static bool light_cells(float from, float to, uint32_t count, uint32_t *first, uint32_t *last)
{
    const float begin = floorf(from * (float)count - TILE_SLACK);
    const float end = floorf(to * (float)count + TILE_SLACK);

    if (!(end >= 0.0f) || !(begin < (float)count))
    {
        return false;
    }
    *first = begin > 0.0f ? (uint32_t)begin : 0u;
    *last = end < (float)(count - 1u) ? (uint32_t)end : count - 1u;
    return true;
}

static uint32_t light_slice(const tb_light_slicing *slicing, float depth, float slack)
{
    const float slice =
        log2f(fmaxf(depth + slicing->shift, slicing->least)) * slicing->scale + slicing->bias;
    return (uint32_t)fminf(fmaxf(slice + slack, 0.0f), (float)(TB_LIGHT_SLICES - 1u));
}

/* Slices from the nearest a light reaches to the farthest, each as many times as
 * deep as the last. An orthographic view sees what is behind its eye too, so its
 * depths are moved to begin at 1. */
static tb_light_slicing light_slice_view(const tb_light_view *view, const tb_packed_light *lights,
                                         size_t count, tb_vec3 forward)
{
    tb_light_slicing slicing = {.least = LEAST_DEPTH};
    float nearest = INFINITY;
    float farthest = -INFINITY;

    for (size_t index = 0; index < count; index++)
    {
        const light_reach reach = light_reach_of(&lights[index]);
        const float depth = tb_vec3_dot(tb_vec3_sub(reach.middle, view->position), forward);
        if (!reach.everywhere)
        {
            nearest = fminf(nearest, depth - reach.radius);
            farthest = fmaxf(farthest, depth + reach.radius);
        }
    }
    if (!(farthest > nearest))
    {
        return slicing;
    }
    if (!view->perspective)
    {
        slicing.shift = 1.0f - nearest;
        slicing.least = 1.0f;
    }
    nearest = fmaxf(nearest + slicing.shift, slicing.least);
    farthest = fmaxf(farthest + slicing.shift, nearest * 1.01f);
    slicing.scale = (float)TB_LIGHT_SLICES / log2f(farthest / nearest);
    slicing.bias = -log2f(nearest) * slicing.scale;
    return slicing;
}

/* Put a light in the masks from one to another. */
static void light_put(uint32_t *masks, size_t words, size_t light, size_t first, size_t last)
{
    for (size_t mask = first; mask <= last; mask++)
    {
        masks[mask * words + light / LIGHTS_A_WORD] |= 1u << (light % LIGHTS_A_WORD);
    }
}

void tb_light_grid_make(const tb_light_view *view, const tb_packed_light *lights, size_t count,
                        uint32_t *masks, tb_light_slicing *slicing)
{
    const tb_vec3 forward =
        tb_quat_rotate(view->orientation, TB_LITERAL(tb_vec3){0.0f, 0.0f, -1.0f});
    const light_axis across = light_axis_of(view, TB_LITERAL(tb_vec3){1.0f, 0.0f, 0.0f}, false);
    const light_axis up = light_axis_of(view, TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f}, true);
    const size_t words = tb_light_grid_words(count);

    TB_ASSERT(view != NULL && lights != NULL && masks != NULL && slicing != NULL);
    memset(masks, 0, TB_LIGHT_MASKS * words * sizeof(*masks));
    *slicing = light_slice_view(view, lights, count, forward);
    for (size_t index = 0; index < count; index++)
    {
        const light_reach reach = light_reach_of(&lights[index]);
        const tb_vec3 offset = tb_vec3_sub(reach.middle, view->position);
        const float depth = tb_vec3_dot(offset, forward);
        uint32_t columns[2] = {0};
        uint32_t rows[2] = {0};
        float left = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;
        float top = 0.0f;
        if (reach.everywhere)
        {
            light_put(masks, words, index, 0, TB_LIGHT_MASKS - 1u);
            continue;
        }
        if (view->perspective && depth + reach.radius <= 0.0f)
        {
            continue; /* behind the eye */
        }
        light_span(&across, view->perspective, tb_vec3_dot(offset, across.way), depth, reach.radius,
                   &left, &right);
        light_span(&up, view->perspective, tb_vec3_dot(offset, up.way), depth, reach.radius,
                   &bottom, &top);
        if (!light_cells(left * 0.5f + 0.5f, right * 0.5f + 0.5f, TB_LIGHT_COLUMNS, &columns[0],
                         &columns[1]) ||
            !light_cells(0.5f - top * 0.5f, 0.5f - bottom * 0.5f, TB_LIGHT_ROWS, &rows[0],
                         &rows[1]))
        {
            continue; /* out of view */
        }
        light_put(masks, words, index, columns[0], columns[1]);
        light_put(masks, words, index, TB_LIGHT_FIRST_ROW + rows[0], TB_LIGHT_FIRST_ROW + rows[1]);
        light_put(masks, words, index,
                  TB_LIGHT_FIRST_SLICE + light_slice(slicing, depth - reach.radius, -SLICE_SLACK),
                  TB_LIGHT_FIRST_SLICE + light_slice(slicing, depth + reach.radius, SLICE_SLACK));
    }
}
