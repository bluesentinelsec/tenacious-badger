/* A chunk of a draw's primitives, made triangles on the screen: its vertices fetched and
 * shaded, its triangles clipped and set up, and each put in the bins of the tiles it may
 * cover. A chunk is one thread's. */
#include "soft_internal.h"

#include "badger/memory.h"

#include <math.h>
#include <stdlib.h>

/* How many units a pixel has in fixed point, and half of one. */
#define UNITS 256
#define HALF_PIXEL 128
/* How far from the middle of the viewport, in pixels, a triangle may reach before it is
 * clipped. With a viewport's own size it keeps the edges' sums within 32 bits. */
#define REACH 8000.0f
#define FARTHEST 16383.0f
/* The least a clip position's last component may be. */
#define LEAST_W 1.0e-9f
/* The components of a clip position, kept before a vertex's others. */
#define POSITION_WORDS 4u
/* Places that remember which of a chunk's vertices were shaded. */
#define CACHE 512u
/* The most corners a triangle clipped by every plane has. */
#define MOST_CORNERS 12u

/* The planes a vertex may be outside of: those of the view, by which a triangle wholly
 * outside one is dropped, and those a triangle is clipped by. */
enum
{
    OUTSIDE_LEFT = 1u << 0,
    OUTSIDE_RIGHT = 1u << 1,
    OUTSIDE_TOP = 1u << 2,
    OUTSIDE_BOTTOM = 1u << 3,
    OUTSIDE_NEAR = 1u << 4,
    OUTSIDE_FAR = 1u << 5,
    OUTSIDE_REACH = 1u << 6,
    OUTSIDE_CLIPPED = OUTSIDE_NEAR | OUTSIDE_FAR | OUTSIDE_REACH,
    /* One side each: corners out of reach may be so on either side of what is seen. */
    OUTSIDE_VIEW =
        OUTSIDE_LEFT | OUTSIDE_RIGHT | OUTSIDE_TOP | OUTSIDE_BOTTOM | OUTSIDE_NEAR | OUTSIDE_FAR
};

/* A vertex on the screen. */
typedef struct corner
{
    int32_t x, y;
    float depth, inverse_w;
    uint32_t outside;
} corner;

/* A vertex to shade: the number its attributes are found by, and its instance. */
typedef struct wanted
{
    uint32_t number, instance;
} wanted;

typedef struct work
{
    soft_device *device;
    soft_chunk *chunk;
    const soft_draw *draw;
    const soft_pipeline *pipeline;
    soft_scratch *scratch;
    wanted *vertices;
    uint32_t vertex_count;
    uint32_t *references; /* a primitive's vertices, by their places in `vertices` */
    corner *corners;
    /* From a clip position to the screen: where the middle of the viewport is and how far
     * from it its edges are. */
    float middle_x, middle_y, half_x, half_y;
    float guard_x, guard_y; /* how many times farther than those a triangle may reach */
    uint32_t per_primitive;
} work;

/* ---------------------------------------------------------------------------
 * Which vertices.
 * ------------------------------------------------------------------------- */

static uint32_t vertices_of(tb_rhi_topology topology)
{
    switch (topology)
    {
    case TB_RHI_TOPOLOGY_POINTS:
        return 1;
    case TB_RHI_TOPOLOGY_LINES:
    case TB_RHI_TOPOLOGY_LINE_STRIP:
        return 2;
    case TB_RHI_TOPOLOGY_TRIANGLES:
    case TB_RHI_TOPOLOGY_TRIANGLE_STRIP:
    default:
        return 3;
    }
}

/* The place in a draw's vertices, or its indices, of a primitive's corner. */
static uint32_t place_of(tb_rhi_topology topology, uint32_t primitive, uint32_t at)
{
    switch (topology)
    {
    case TB_RHI_TOPOLOGY_TRIANGLE_STRIP:
        /* Every other triangle's last two are exchanged, so that all face one way. */
        return primitive + ((primitive & 1u) != 0 && at > 0 ? 3u - at : at);
    case TB_RHI_TOPOLOGY_LINES:
        return primitive * 2u + at;
    case TB_RHI_TOPOLOGY_LINE_STRIP:
    case TB_RHI_TOPOLOGY_POINTS:
        return primitive + at;
    case TB_RHI_TOPOLOGY_TRIANGLES:
    default:
        return primitive * 3u + at;
    }
}

/* The number a vertex's attributes are found by; an index past the buffer's end is 0. */
static uint32_t number_of(const soft_draw *draw, uint32_t place)
{
    const uint64_t at = (uint64_t)draw->first + place;
    uint32_t index = 0;

    if (!draw->indexed)
    {
        return (uint32_t)at;
    }
    if (draw->wide)
    {
        if ((at + 1u) * 4u <= draw->indices.size)
        {
            memcpy(&index, draw->indices.bytes + at * 4u, 4);
        }
        return index + (uint32_t)draw->base;
    }
    uint16_t narrow = 0;
    if ((at + 1u) * 2u <= draw->indices.size)
    {
        memcpy(&narrow, draw->indices.bytes + at * 2u, 2);
    }
    return narrow + (uint32_t)draw->base;
}

/* List each vertex the chunk's primitives have, most of them once. */
static void list_vertices(work *w, uint32_t *cache)
{
    const soft_draw *const draw = w->draw;
    const tb_rhi_topology topology = w->pipeline->desc.topology;
    uint32_t instance = (uint32_t)(w->chunk->first / draw->primitives);
    uint32_t primitive = (uint32_t)(w->chunk->first % draw->primitives);

    for (uint32_t index = 0; index < CACHE; index++)
    {
        cache[index] = UINT32_MAX;
    }
    for (uint32_t index = 0; index < w->chunk->count; index++)
    {
        for (uint32_t at = 0; at < w->per_primitive; at++)
        {
            const uint32_t number = number_of(draw, place_of(topology, primitive, at));
            uint32_t *const known = &cache[number % CACHE];
            if (*known == UINT32_MAX || w->vertices[*known].number != number ||
                w->vertices[*known].instance != instance)
            {
                *known = w->vertex_count;
                w->vertices[w->vertex_count] = TB_LITERAL(wanted){number, instance};
                w->vertex_count++;
            }
            w->references[index * w->per_primitive + at] = *known;
        }
        primitive++;
        if (primitive == draw->primitives)
        {
            primitive = 0;
            instance++;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Shading.
 * ------------------------------------------------------------------------- */

/* An attribute of four vertices, as numbers. */
static tb_lanes4 fetch(const soft_draw *draw, const soft_attribute *attribute,
                       const wanted *vertices)
{
    const soft_bytes *const from = &draw->vertices[attribute->buffer];
    const uint32_t bytes = tb_rhi_format_size(attribute->format);
    uint32_t words[4][4] = {{0}};
    tb_lanes lanes[4] = {tb_lanes_bits(0u), tb_lanes_bits(0u), tb_lanes_bits(0u),
                         tb_lanes_bits(0u)};

    for (uint32_t lane = 0; lane < 4; lane++)
    {
        const uint32_t number = attribute->per_instance
                                    ? vertices[lane].instance + draw->first_instance
                                    : vertices[lane].number;
        const uint64_t at = (uint64_t)number * attribute->stride + attribute->offset;
        if (at + bytes <= from->size)
        {
            memcpy(words[lane], from->bytes + at, bytes);
        }
        lanes[lane] = tb_lanes_load(words[lane]);
    }
    tb_lanes_transpose(lanes);
    return tb_soft_decode(attribute->format, lanes);
}

/* What the vertex shader takes for four vertices. */
static void fetch_vertices(const work *w, const wanted *vertices, tb_lanes *in)
{
    const soft_draw *const draw = w->draw;
    const uint32_t before = draw->indexed ? (uint32_t)draw->base : draw->first;
    uint32_t to = 0;

    for (uint32_t index = 0; index < w->pipeline->attribute_count; index++)
    {
        const soft_attribute *const attribute = &w->pipeline->attributes[index];
        if (attribute->source != SOFT_FROM_BUFFER)
        {
            uint32_t numbers[4] = {0};
            for (uint32_t lane = 0; lane < 4; lane++)
            {
                numbers[lane] = attribute->source == SOFT_FROM_VERTEX_ID
                                    ? vertices[lane].number - before
                                    : vertices[lane].instance;
            }
            in[to] = tb_lanes_load(numbers);
            to++;
            continue;
        }
        const tb_lanes4 numbers = fetch(draw, attribute, vertices);
        for (uint32_t component = 0; component < attribute->count; component++)
        {
            in[to] = numbers.part[component];
            to++;
        }
    }
}

/* Make room for more vertices, keeping those there are. */
static void reserve_kept(soft_chunk *chunk, uint32_t vertices)
{
    const uint32_t words = vertices * chunk->stride;

    if (words > chunk->vertex_capacity)
    {
        chunk->vertex_capacity = words + words / 2u;
        chunk->kept =
            (uint32_t *)tb_realloc_array(chunk->kept, chunk->vertex_capacity, sizeof(*chunk->kept));
    }
}

/* Keep what the vertex shader gave four vertices, each vertex's together. */
static void keep_vertices(const work *w, const tb_lanes *out, uint32_t first)
{
    const soft_pipeline *const pipeline = w->pipeline;
    soft_chunk *const chunk = w->chunk;

    for (uint32_t word = 0; word < chunk->stride; word += 4)
    {
        tb_lanes rows[4] = {tb_lanes_bits(0u), tb_lanes_bits(0u), tb_lanes_bits(0u),
                            tb_lanes_bits(0u)};
        for (uint32_t at = 0; at < 4; at++)
        {
            const uint32_t kept = word + at - POSITION_WORDS;
            if (word < POSITION_WORDS)
            {
                rows[at] = out[pipeline->position + at];
            }
            else if (kept < pipeline->kept_count)
            {
                rows[at] = out[pipeline->kept[kept]];
            }
        }
        tb_lanes_transpose(rows);
        for (uint32_t lane = 0; lane < 4; lane++)
        {
            tb_lanes_store(chunk->kept + (size_t)(first + lane) * chunk->stride + word, rows[lane]);
        }
    }
}

/* ---------------------------------------------------------------------------
 * To the screen.
 * ------------------------------------------------------------------------- */

/* A bit in the lanes that are not within: a number that is none is within nothing. */
static tb_lanes unless(tb_lanes within, uint32_t bit)
{
    return tb_lanes_and(tb_lanes_not(within), tb_lanes_bits(bit));
}

/* Which planes four clip positions are outside of. */
static tb_lanes find_outside(const work *w, const tb_lanes position[4])
{
    const tb_lanes x = position[0];
    const tb_lanes y = position[1];
    const tb_lanes z = position[2];
    const tb_lanes last = position[3];
    const tb_lanes negative = tb_lanes_neg_f(last);
    const tb_lanes reach = tb_lanes_and(
        tb_lanes_le_f(tb_lanes_abs_f(x), tb_lanes_mul_f(last, tb_lanes_number(w->guard_x))),
        tb_lanes_le_f(tb_lanes_abs_f(y), tb_lanes_mul_f(last, tb_lanes_number(w->guard_y))));
    const tb_lanes ahead = tb_lanes_and(tb_lanes_le_f(tb_lanes_bits(0u), z),
                                        tb_lanes_le_f(tb_lanes_number(LEAST_W), last));
    tb_lanes outside = unless(tb_lanes_le_f(negative, x), OUTSIDE_LEFT);

    outside = tb_lanes_or(outside, unless(tb_lanes_le_f(x, last), OUTSIDE_RIGHT));
    outside = tb_lanes_or(outside, unless(tb_lanes_le_f(y, last), OUTSIDE_TOP));
    outside = tb_lanes_or(outside, unless(tb_lanes_le_f(negative, y), OUTSIDE_BOTTOM));
    outside = tb_lanes_or(outside, unless(ahead, OUTSIDE_NEAR));
    outside = tb_lanes_or(outside, unless(tb_lanes_le_f(z, last), OUTSIDE_FAR));
    return tb_lanes_or(outside, unless(reach, OUTSIDE_REACH));
}

/* A place on the screen in fixed point, from one of -1 to 1. */
static tb_lanes to_units(tb_lanes from, float middle, float half)
{
    const tb_lanes most = tb_lanes_number(FARTHEST);
    const tb_lanes pixels =
        tb_lanes_add_f(tb_lanes_mul_f(from, tb_lanes_number(half)), tb_lanes_number(middle));
    const tb_lanes kept = tb_lanes_min_f(tb_lanes_max_f(pixels, tb_lanes_neg_f(most)), most);

    return tb_lanes_nearest_i(tb_lanes_mul_f(kept, tb_lanes_number((float)UNITS)));
}

/* Four clip positions on the screen. */
static void project(const work *w, const tb_lanes position[4], corner *corners)
{
    const soft_viewport *const view = &w->draw->viewport;
    const tb_lanes inverse = tb_lanes_rcp_f(position[3]);
    const tb_lanes range = tb_lanes_number(view->far_depth - view->near_depth);
    const tb_lanes depth =
        tb_lanes_add_f(tb_lanes_mul_f(tb_lanes_mul_f(position[2], inverse), range),
                       tb_lanes_number(view->near_depth));
    uint32_t words[5][4] = {{0}};

    tb_lanes_store(words[0],
                   to_units(tb_lanes_mul_f(position[0], inverse), w->middle_x, w->half_x));
    tb_lanes_store(words[1],
                   to_units(tb_lanes_mul_f(position[1], inverse), w->middle_y, -w->half_y));
    tb_lanes_store(words[2], depth);
    tb_lanes_store(words[3], inverse);
    tb_lanes_store(words[4], find_outside(w, position));
    for (uint32_t lane = 0; lane < 4; lane++)
    {
        corner *const made = &corners[lane];
        memcpy(&made->x, &words[0][lane], sizeof(made->x));
        memcpy(&made->y, &words[1][lane], sizeof(made->y));
        memcpy(&made->depth, &words[2][lane], sizeof(made->depth));
        memcpy(&made->inverse_w, &words[3][lane], sizeof(made->inverse_w));
        made->outside = words[4][lane];
    }
}

static void shade(work *w)
{
    const tb_soft_shader *const shader = w->pipeline->vertex;
    const uint32_t groups = (w->vertex_count + 3u) / 4u;

    /* The last group's places are filled with a vertex shaded already. */
    for (uint32_t index = w->vertex_count; index < groups * 4u; index++)
    {
        w->vertices[index] = w->vertices[0];
    }
    for (uint32_t group = 0; group < groups; group++)
    {
        fetch_vertices(w, w->vertices + (size_t)group * 4u,
                       w->scratch->in + (size_t)group * shader->input_count);
    }
    shader->run(&w->draw->vertex, groups, w->scratch->in, w->scratch->out);
    reserve_kept(w->chunk, groups * 4u);
    w->chunk->vertex_count = groups * 4u;
    for (uint32_t group = 0; group < groups; group++)
    {
        const tb_lanes *const out = w->scratch->out + (size_t)group * shader->output_count;
        keep_vertices(w, out, group * 4u);
        project(w, out + w->pipeline->position, w->corners + (size_t)group * 4u);
    }
}

/* ---------------------------------------------------------------------------
 * Triangles set up.
 * ------------------------------------------------------------------------- */

static int32_t least(int32_t a, int32_t b)
{
    return a < b ? a : b;
}

static int32_t most(int32_t a, int32_t b)
{
    return a > b ? a : b;
}

/* The pixels whose middles a triangle's box holds, within the draw's bounds. A place is
 * never less than -FARTHEST, so what is divided is made positive first. */
static soft_bounds pixels_of(const soft_draw *draw, const soft_triangle *t)
{
    const int32_t pixels = 1 << 15;
    const int32_t raised = pixels * UNITS;
    const int32_t left = least(t->x[0], least(t->x[1], t->x[2]));
    const int32_t top = least(t->y[0], least(t->y[1], t->y[2]));
    const int32_t right = most(t->x[0], most(t->x[1], t->x[2]));
    const int32_t bottom = most(t->y[0], most(t->y[1], t->y[2]));
    const soft_bounds box = {(left + raised + HALF_PIXEL - 1) / UNITS - pixels,
                             (top + raised + HALF_PIXEL - 1) / UNITS - pixels,
                             (right + raised - HALF_PIXEL) / UNITS - pixels,
                             (bottom + raised - HALF_PIXEL) / UNITS - pixels};

    return TB_LITERAL(soft_bounds){
        most(box.left, draw->bounds.left), most(box.top, draw->bounds.top),
        least(box.right, draw->bounds.right), least(box.bottom, draw->bounds.bottom)};
}

/* How far a pipeline moves depth: some steps of the format, and by the slope. */
static float bias_of(const tb_rhi_graphics_pipeline_desc *desc, const soft_triangle *t,
                     float farthest)
{
    if (desc->depth_bias == 0.0f && desc->depth_bias_slope == 0.0f)
    {
        return 0.0f;
    }
    const float slope = fmaxf(fabsf(t->depth_x), fabsf(t->depth_y));
    float step = ldexpf(1.0f, -24);
    if (desc->depth == TB_RHI_FORMAT_D32_FLOAT)
    {
        int exponent = 0;
        (void)frexpf(farthest, &exponent);
        /* A float's last bit is worth 2^-23 of its leading one, which is half of what
         * frexpf() gives. */
        step = ldexpf(1.0f, exponent - 24);
    }
    return desc->depth_bias * step + desc->depth_bias_slope * slope;
}

static float pixels(int32_t units)
{
    return (float)units / (float)UNITS;
}

/* Find how depth and the corners' weights change over the screen. */
static void set_up(const work *w, soft_triangle *t, const float depths[3])
{
    const float second_x = pixels(t->x[1] - t->x[0]);
    const float second_y = pixels(t->y[1] - t->y[0]);
    const float third_x = pixels(t->x[2] - t->x[0]);
    const float third_y = pixels(t->y[2] - t->y[0]);
    const float inverse = 1.0f / (second_x * third_y - third_x * second_y);
    const float second_depth = depths[1] - depths[0];
    const float third_depth = depths[2] - depths[0];

    t->second_x = third_y * inverse;
    t->second_y = -third_x * inverse;
    t->third_x = -second_y * inverse;
    t->third_y = second_x * inverse;
    t->depth_x = second_depth * t->second_x + third_depth * t->third_x;
    t->depth_y = second_depth * t->second_y + third_depth * t->third_y;
    t->depth =
        depths[0] + bias_of(&w->pipeline->desc, t, fmaxf(depths[0], fmaxf(depths[1], depths[2])));
}

static soft_triangle *next_triangle(soft_chunk *chunk)
{
    if (chunk->triangle_count == chunk->triangle_capacity)
    {
        chunk->triangle_capacity =
            chunk->triangle_capacity == 0 ? 256u : chunk->triangle_capacity * 2u;
        chunk->triangles = (soft_triangle *)tb_realloc_array(
            chunk->triangles, chunk->triangle_capacity, sizeof(*chunk->triangles));
    }
    return &chunk->triangles[chunk->triangle_count];
}

static int64_t twice_area(const corner *a, const corner *b, const corner *c)
{
    return (int64_t)(b->x - a->x) * (c->y - a->y) - (int64_t)(c->x - a->x) * (b->y - a->y);
}

/* Add a triangle of three corners, unless it covers no pixel. `vertex` are the vertices
 * whose values they have, and `flat` the one whose flat values it has. */
static void add_triangle(const work *w, const corner *const corners[3], const uint32_t vertex[3],
                         uint32_t flat, bool front)
{
    const int64_t area = twice_area(corners[0], corners[1], corners[2]);
    const int order[3] = {0, area > 0 ? 1 : 2, area > 0 ? 2 : 1};
    soft_triangle *const made = next_triangle(w->chunk);
    float depths[3] = {0.0f};

    if (area == 0)
    {
        return;
    }
    *made = TB_LITERAL(soft_triangle){.flat = flat, .front = front};
    for (int at = 0; at < 3; at++)
    {
        const corner *const from = corners[order[at]];
        made->x[at] = from->x;
        made->y[at] = from->y;
        made->inverse_w[at] = from->inverse_w;
        made->vertex[at] = vertex[order[at]];
        depths[at] = from->depth;
    }
    const soft_bounds box = pixels_of(w->draw, made);
    if (box.left > box.right || box.top > box.bottom)
    {
        return;
    }
    made->box = box;
    set_up(w, made, depths);
    w->chunk->triangle_count++;
}

/* ---------------------------------------------------------------------------
 * Lines and points, as thin triangles.
 * ------------------------------------------------------------------------- */

static corner moved(const corner *from, int32_t x, int32_t y)
{
    corner made = *from;

    made.x += x;
    made.y += y;
    return made;
}

/* A line a pixel wide: across it is down where it runs more along, else along. */
static void add_line(const work *w, const corner *a, const corner *b, uint32_t first,
                     uint32_t second, uint32_t flat, bool front)
{
    const bool along = labs((long)b->x - a->x) >= labs((long)b->y - a->y);
    const int32_t x = along ? 0 : HALF_PIXEL;
    const int32_t y = along ? HALF_PIXEL : 0;
    const corner sides[4] = {moved(a, -x, -y), moved(a, x, y), moved(b, -x, -y), moved(b, x, y)};
    const corner *const one[3] = {&sides[0], &sides[1], &sides[2]};
    const corner *const other[3] = {&sides[2], &sides[1], &sides[3]};

    const uint32_t one_vertices[3] = {first, first, second};
    const uint32_t other_vertices[3] = {second, first, second};

    add_triangle(w, one, one_vertices, flat, front);
    add_triangle(w, other, other_vertices, flat, front);
}

static void add_point(const work *w, const corner *a, uint32_t vertex)
{
    const corner sides[4] = {moved(a, -HALF_PIXEL, -HALF_PIXEL), moved(a, HALF_PIXEL, -HALF_PIXEL),
                             moved(a, -HALF_PIXEL, HALF_PIXEL), moved(a, HALF_PIXEL, HALF_PIXEL)};
    const corner *const one[3] = {&sides[0], &sides[1], &sides[2]};
    const corner *const other[3] = {&sides[2], &sides[1], &sides[3]};
    const uint32_t vertices[3] = {vertex, vertex, vertex};

    add_triangle(w, one, vertices, vertex, true);
    add_triangle(w, other, vertices, vertex, true);
}

/* Add the triangle, or its sides alone, if its face is drawn. */
static void add_face(const work *w, const corner *const corners[3], const uint32_t vertex[3],
                     uint32_t flat)
{
    const tb_rhi_graphics_pipeline_desc *const desc = &w->pipeline->desc;
    /* Down the screen, a positive area is wound clockwise. */
    const bool clockwise = twice_area(corners[0], corners[1], corners[2]) > 0;
    const bool front = clockwise == desc->clockwise_front;

    if (desc->cull != TB_RHI_CULL_NONE && front == (desc->cull == TB_RHI_CULL_FRONT))
    {
        return;
    }
    if (!desc->wireframe)
    {
        add_triangle(w, corners, vertex, flat, front);
        return;
    }
    for (int at = 0; at < 3; at++)
    {
        const int next = (at + 1) % 3;
        add_line(w, corners[at], corners[next], vertex[at], vertex[next], flat, front);
    }
}

/* ---------------------------------------------------------------------------
 * Clipping.
 * ------------------------------------------------------------------------- */

/* A plane as the weights of a clip position's components, and what is added: a position
 * is within where their sum is not negative. */
typedef struct plane
{
    float weight[4];
    float added;
} plane;

static float distance(const soft_chunk *chunk, const plane *by, uint32_t vertex)
{
    float position[4] = {0.0f};

    memcpy(position, chunk->kept + (size_t)vertex * chunk->stride, sizeof(position));
    return by->weight[0] * position[0] + by->weight[1] * position[1] + by->weight[2] * position[2] +
           by->weight[3] * position[3] + by->added;
}

/* A vertex on the way from one to another, `share` of it. */
static uint32_t add_between(soft_chunk *chunk, uint32_t from, uint32_t to, float share)
{
    const uint32_t made = chunk->vertex_count;

    reserve_kept(chunk, made + 1u);
    chunk->vertex_count++;
    for (uint32_t word = 0; word < chunk->stride; word++)
    {
        float a = 0.0f;
        float b = 0.0f;
        memcpy(&a, chunk->kept + (size_t)from * chunk->stride + word, sizeof(a));
        memcpy(&b, chunk->kept + (size_t)to * chunk->stride + word, sizeof(b));
        a += (b - a) * share;
        memcpy(chunk->kept + (size_t)made * chunk->stride + word, &a, sizeof(a));
    }
    return made;
}

/* What is left of a polygon within a plane; its corners are the chunk's vertices. */
static uint32_t clip_by(soft_chunk *chunk, const plane *by, uint32_t *polygon, uint32_t count)
{
    uint32_t kept[MOST_CORNERS] = {0};
    uint32_t left = 0;

    for (uint32_t at = 0; at < count; at++)
    {
        const uint32_t a = polygon[at];
        const uint32_t b = polygon[(at + 1u) % count];
        const float here = distance(chunk, by, a);
        const float there = distance(chunk, by, b);
        const bool within = here >= 0.0f;
        const bool next = there >= 0.0f;
        if (within && left < MOST_CORNERS)
        {
            kept[left] = a;
            left++;
        }
        if (within != next && left < MOST_CORNERS)
        {
            /* From the corner within, so that two triangles make of their side one place. */
            kept[left] = within ? add_between(chunk, a, b, here / (here - there))
                                : add_between(chunk, b, a, there / (there - here));
            left++;
        }
    }
    memcpy(polygon, kept, left * sizeof(*polygon));
    return left;
}

/* The clipped vertex on the screen, brought within what it was clipped to. */
static corner project_one(const work *w, uint32_t vertex)
{
    float position[4] = {0.0f};
    tb_lanes lanes[4] = {tb_lanes_bits(0u), tb_lanes_bits(0u), tb_lanes_bits(0u),
                         tb_lanes_bits(0u)};
    corner made[4] = {{0}};

    memcpy(position, w->chunk->kept + (size_t)vertex * w->chunk->stride, sizeof(position));
    for (int at = 0; at < 4; at++)
    {
        lanes[at] = tb_lanes_number(position[at]);
    }
    project(w, lanes, made);
    return made[0];
}

/* Clip a primitive of two or three corners, and add what is left of it. */
static void add_clipped(const work *w, const uint32_t *vertex, uint32_t count)
{
    const plane planes[] = {
        {{0.0f, 0.0f, 0.0f, 1.0f}, -LEAST_W},    {{0.0f, 0.0f, 1.0f, 0.0f}, 0.0f},
        {{0.0f, 0.0f, -1.0f, 1.0f}, 0.0f},       {{1.0f, 0.0f, 0.0f, w->guard_x}, 0.0f},
        {{-1.0f, 0.0f, 0.0f, w->guard_x}, 0.0f}, {{0.0f, 1.0f, 0.0f, w->guard_y}, 0.0f},
        {{0.0f, -1.0f, 0.0f, w->guard_y}, 0.0f}};
    uint32_t polygon[MOST_CORNERS] = {0};
    corner corners[MOST_CORNERS] = {{0}};
    uint32_t left = count;

    memcpy(polygon, vertex, count * sizeof(*polygon));
    for (size_t index = 0; index < sizeof(planes) / sizeof(planes[0]) && left > 0; index++)
    {
        left = clip_by(w->chunk, &planes[index], polygon, left);
    }
    for (uint32_t at = 0; at < left; at++)
    {
        corners[at] = project_one(w, polygon[at]);
    }
    if (count == 2)
    {
        /* A line there and back, whose first two corners are its ends. */
        if (left >= 2)
        {
            add_line(w, &corners[0], &corners[1], polygon[0], polygon[1], vertex[0], true);
        }
        return;
    }
    for (uint32_t at = 1; at + 1u < left; at++)
    {
        const corner *const three[3] = {&corners[0], &corners[at], &corners[at + 1u]};
        const uint32_t vertices[3] = {polygon[0], polygon[at], polygon[at + 1u]};
        add_face(w, three, vertices, vertex[0]);
    }
}

static void add_primitive(const work *w, const uint32_t *vertex)
{
    const corner *const a = &w->corners[vertex[0]];
    const corner *const b = &w->corners[vertex[w->per_primitive > 1 ? 1 : 0]];
    const corner *const c = &w->corners[vertex[w->per_primitive - 1u]];

    if ((a->outside & b->outside & c->outside & OUTSIDE_VIEW) != 0)
    {
        return;
    }
    if (w->per_primitive == 1)
    {
        if ((a->outside & OUTSIDE_CLIPPED) == 0)
        {
            add_point(w, a, vertex[0]);
        }
        return;
    }
    if (((a->outside | b->outside | c->outside) & OUTSIDE_CLIPPED) != 0)
    {
        add_clipped(w, vertex, w->per_primitive);
        return;
    }
    if (w->per_primitive == 2)
    {
        add_line(w, a, b, vertex[0], vertex[1], vertex[0], true);
        return;
    }
    const corner *const corners[3] = {a, b, c};
    add_face(w, corners, vertex, vertex[0]);
}

/* ---------------------------------------------------------------------------
 * Bins.
 * ------------------------------------------------------------------------- */

/* Put each triangle in the tiles its box meets, in the order they were added. */
static void bin(const work *w, uint32_t *cursors)
{
    soft_chunk *const chunk = w->chunk;
    const uint32_t across = w->device->pass.tiles_across;
    const uint32_t tiles = across * w->device->pass.tiles_down;
    uint32_t total = 0;

    if (tiles + 1u > chunk->start_capacity)
    {
        chunk->start_capacity = tiles + 1u;
        chunk->starts = (uint32_t *)tb_realloc_array(chunk->starts, chunk->start_capacity,
                                                     sizeof(*chunk->starts));
    }
    memset(cursors, 0, tiles * sizeof(*cursors));
    for (uint32_t index = 0; index < chunk->triangle_count; index++)
    {
        const soft_bounds *const box = &chunk->triangles[index].box;
        for (int32_t row = box->top / TB_SOFT_TILE; row <= box->bottom / TB_SOFT_TILE; row++)
        {
            for (int32_t at = box->left / TB_SOFT_TILE; at <= box->right / TB_SOFT_TILE; at++)
            {
                cursors[(uint32_t)row * across + (uint32_t)at]++;
            }
        }
    }
    for (uint32_t tile = 0; tile < tiles; tile++)
    {
        const uint32_t count = cursors[tile];
        chunk->starts[tile] = total;
        cursors[tile] = total;
        total += count;
    }
    chunk->starts[tiles] = total;
    if (total > chunk->binned_capacity)
    {
        chunk->binned_capacity = total + total / 2u;
        chunk->binned = (uint32_t *)tb_realloc_array(chunk->binned, chunk->binned_capacity,
                                                     sizeof(*chunk->binned));
    }
    for (uint32_t index = 0; index < chunk->triangle_count; index++)
    {
        const soft_bounds *const box = &chunk->triangles[index].box;
        for (int32_t row = box->top / TB_SOFT_TILE; row <= box->bottom / TB_SOFT_TILE; row++)
        {
            for (int32_t at = box->left / TB_SOFT_TILE; at <= box->right / TB_SOFT_TILE; at++)
            {
                uint32_t *const cursor = &cursors[(uint32_t)row * across + (uint32_t)at];
                chunk->binned[*cursor] = index;
                (*cursor)++;
            }
        }
    }
}

/* How many times farther than a viewport's edge a triangle may reach. */
static float guard(float half)
{
    return half > REACH ? 1.0f : REACH / fmaxf(half, 1.0f);
}

void tb_soft_run_chunk(soft_device *device, soft_chunk *chunk)
{
    const soft_draw *const draw = chunk->draw;
    const soft_pipeline *const pipeline = draw->pipeline;
    const soft_viewport *const view = &draw->viewport;
    const uint32_t per_primitive = vertices_of(pipeline->desc.topology);
    const uint32_t references = chunk->count * per_primitive;
    const uint32_t vertices = (references + 3u) / 4u * 4u;
    const uint32_t tiles = device->pass.tiles_across * device->pass.tiles_down;
    const size_t corner_words = sizeof(corner) / sizeof(uint32_t);
    const uint32_t rest = tiles > CACHE ? tiles : CACHE;
    soft_scratch *const scratch =
        tb_soft_borrow(device, (size_t)vertices / 4u * pipeline->vertex->input_count,
                       (size_t)vertices / 4u * pipeline->vertex->output_count,
                       rest + references + vertices * (2u + corner_words));
    uint32_t *const lists = scratch->words + rest;
    work w = {.device = device,
              .chunk = chunk,
              .draw = draw,
              .pipeline = pipeline,
              .scratch = scratch,
              .vertices = (wanted *)(void *)(lists + references),
              .references = lists,
              .corners = (corner *)(void *)(lists + references + (size_t)vertices * 2u),
              .half_x = view->width * 0.5f,
              .half_y = view->height * 0.5f,
              .per_primitive = per_primitive};

    w.middle_x = view->x + w.half_x;
    w.middle_y = view->y + w.half_y;
    w.guard_x = guard(w.half_x);
    w.guard_y = guard(w.half_y);
    chunk->triangle_count = 0;
    chunk->stride = (POSITION_WORDS + pipeline->kept_count + 3u) / 4u * 4u;
    list_vertices(&w, scratch->words);
    shade(&w);
    for (uint32_t index = 0; index < chunk->count; index++)
    {
        add_primitive(&w, w.references + (size_t)index * per_primitive);
    }
    if (chunk->triangle_count > 0)
    {
        bin(&w, scratch->words);
    }
    tb_soft_return(device, scratch);
}
