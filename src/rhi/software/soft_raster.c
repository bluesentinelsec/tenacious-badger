/* One tile of a pass: its triangles drawn in the order they were given, a quad of two by
 * two pixels at a time. Quads are gathered, whichever triangles of a draw they are of, and
 * shaded together. A tile is one thread's. */
#include "soft_internal.h"

#include "badger/memory.h"

/* What a pixel has in fixed point, and half of it. */
#define UNITS 256
#define HALF_PIXEL 128
/* Words of a vertex before what a pixel shader takes: its clip position. */
#define POSITION_WORDS 4u
/* Every lane of a quad. */
#define WHOLE 0xfu

/* A quad to shade. */
typedef struct quad
{
    const soft_triangle *triangle;
    int32_t x, y;
    uint32_t mask;
} quad;

typedef struct tile
{
    const soft_device *device;
    const soft_pass *pass;
    soft_bounds bounds;
    const soft_chunk *chunk; /* the one whose quads are gathered */
    soft_scratch *scratch;
    uint32_t count;
    /* Depth waits for the shader, which may discard a pixel. */
    bool late;
    bool tests, writes;
    quad quads[TB_SOFT_BATCH];
    tb_lanes *depths; /* of each */
} tile;

/* ---------------------------------------------------------------------------
 * Depth.
 * ------------------------------------------------------------------------- */

static uint32_t compare(tb_rhi_compare how, tb_lanes fresh, tb_lanes old)
{
    switch (how)
    {
    case TB_RHI_COMPARE_NEVER:
        return 0;
    case TB_RHI_COMPARE_LESS:
        return tb_lanes_set(tb_lanes_lt_f(fresh, old));
    case TB_RHI_COMPARE_EQUAL:
        return tb_lanes_set(tb_lanes_eq_f(fresh, old));
    case TB_RHI_COMPARE_LESS_EQUAL:
        return tb_lanes_set(tb_lanes_le_f(fresh, old));
    case TB_RHI_COMPARE_GREATER:
        return tb_lanes_set(tb_lanes_lt_f(old, fresh));
    case TB_RHI_COMPARE_NOT_EQUAL:
        return tb_lanes_set(tb_lanes_ne_f(fresh, old));
    case TB_RHI_COMPARE_GREATER_EQUAL:
        return tb_lanes_set(tb_lanes_le_f(old, fresh));
    case TB_RHI_COMPARE_ALWAYS:
    default:
        return WHOLE;
    }
}

/* The lanes of a quad that pass the depth test, whose depths are written if they are to
 * be now. */
static uint32_t test_depth(const tile *t, int32_t x, int32_t y, uint32_t mask, tb_lanes depth,
                           bool write)
{
    const soft_target *const target = &t->pass->depth;
    const tb_rhi_compare how = t->chunk->draw->pipeline->desc.depth_compare;
    uint32_t passed = mask;

    if (t->tests)
    {
        passed &= compare(how, depth, tb_soft_read_depth(target, x, y));
    }
    if (write && passed != 0)
    {
        tb_soft_write_depth(target, x, y, passed, depth);
    }
    return passed;
}

/* ---------------------------------------------------------------------------
 * Shading.
 * ------------------------------------------------------------------------- */

/* 0, 1, 0, 1 and 0, 0, 1, 1: where a quad's pixels are from its first. */
static tb_lanes steps_across(void)
{
    return tb_lanes_load((const uint32_t[4]){0u, 0x3f800000u, 0u, 0x3f800000u});
}

static tb_lanes steps_down(void)
{
    return tb_lanes_load((const uint32_t[4]){0u, 0u, 0x3f800000u, 0x3f800000u});
}

/* The middles of a quad's pixels. */
static tb_lanes middles(int32_t first, tb_lanes steps)
{
    return tb_lanes_add_f(tb_lanes_number((float)first + 0.5f), steps);
}

/* What the pixel shader takes for a quad: its triangle's corners' values, each by its
 * weight at each pixel, with the distance made right. */
static void interpolate(const tile *t, const quad *at, tb_lanes depth, tb_lanes *in)
{
    const soft_chunk *const chunk = t->chunk;
    const soft_pipeline *const pipeline = chunk->draw->pipeline;
    const soft_triangle *const triangle = at->triangle;
    const uint32_t *const values = chunk->kept + POSITION_WORDS;
    const uint32_t *const first = values + (size_t)triangle->vertex[0] * chunk->stride;
    const uint32_t *const second = values + (size_t)triangle->vertex[1] * chunk->stride;
    const uint32_t *const third = values + (size_t)triangle->vertex[2] * chunk->stride;
    const uint32_t *const flat = values + (size_t)triangle->flat * chunk->stride;
    const tb_lanes x = middles(at->x, steps_across());
    const tb_lanes y = middles(at->y, steps_down());
    const tb_lanes across =
        tb_lanes_sub_f(x, tb_lanes_number((float)triangle->x[0] / (float)UNITS));
    const tb_lanes down = tb_lanes_sub_f(y, tb_lanes_number((float)triangle->y[0] / (float)UNITS));
    const tb_lanes b =
        tb_lanes_mul_f(tb_lanes_add_f(tb_lanes_mul_f(across, tb_lanes_number(triangle->second_x)),
                                      tb_lanes_mul_f(down, tb_lanes_number(triangle->second_y))),
                       tb_lanes_number(triangle->inverse_w[1]));
    const tb_lanes c =
        tb_lanes_mul_f(tb_lanes_add_f(tb_lanes_mul_f(across, tb_lanes_number(triangle->third_x)),
                                      tb_lanes_mul_f(down, tb_lanes_number(triangle->third_y))),
                       tb_lanes_number(triangle->inverse_w[2]));
    const float inverse = triangle->inverse_w[0];
    /* 1 / w at each pixel: the first corner's weight is what the others leave of 1. */
    const tb_lanes inverse_w = tb_lanes_add_f(
        tb_lanes_number(inverse),
        tb_lanes_add_f(
            tb_lanes_mul_f(b, tb_lanes_number(1.0f - inverse / triangle->inverse_w[1])),
            tb_lanes_mul_f(c, tb_lanes_number(1.0f - inverse / triangle->inverse_w[2]))));
    const tb_lanes w = tb_lanes_rcp_f(inverse_w);
    const tb_lanes to_second = tb_lanes_mul_f(b, w);
    const tb_lanes to_third = tb_lanes_mul_f(c, w);
    const tb_lanes position[4] = {x, y, depth, w};

    for (uint32_t index = 0; index < pipeline->varying_count; index++)
    {
        const soft_varying *const varying = &pipeline->varyings[index];
        switch (varying->kind)
        {
        case SOFT_VARYING_SMOOTH: {
            const tb_lanes one = tb_lanes_bits(first[varying->kept]);
            const tb_lanes two = tb_lanes_sub_f(tb_lanes_bits(second[varying->kept]), one);
            const tb_lanes three = tb_lanes_sub_f(tb_lanes_bits(third[varying->kept]), one);
            in[index] = tb_lanes_add_f(one, tb_lanes_add_f(tb_lanes_mul_f(two, to_second),
                                                           tb_lanes_mul_f(three, to_third)));
            break;
        }
        case SOFT_VARYING_FLAT:
            in[index] = tb_lanes_bits(flat[varying->kept]);
            break;
        case SOFT_VARYING_POSITION:
            in[index] = position[varying->kept];
            break;
        case SOFT_VARYING_FRONT:
            in[index] = tb_lanes_bits(triangle->front ? UINT32_MAX : 0u);
            break;
        case SOFT_VARYING_NONE:
        default:
            in[index] = tb_lanes_bits(0u);
            break;
        }
    }
}

/* Write what the pixel shader gave a quad. */
static void write_quad(const tile *t, const quad *at, uint32_t mask, const tb_lanes *out)
{
    const soft_pipeline *const pipeline = t->chunk->draw->pipeline;
    const tb_lanes zero = tb_lanes_bits(0u);

    for (uint32_t index = 0; index < t->pass->ref.color_count; index++)
    {
        const soft_target *const target = &t->pass->colors[index];
        const tb_rhi_blend *const blend = &pipeline->desc.blend[index];
        const uint32_t lane = pipeline->colors[index];
        tb_lanes4 color = {{zero, zero, zero, tb_lanes_number(1.0f)}};
        if (target->texels == NULL || lane == TB_SOFT_NO_LANE)
        {
            continue;
        }
        for (uint32_t part = 0; part < pipeline->color_parts[index]; part++)
        {
            color.part[part] = out[lane + part];
        }
        if (blend->enabled || blend->write_mask_off != 0)
        {
            tb_soft_blend_color(target, blend, t->device->light, at->x, at->y, mask, &color);
        }
        else
        {
            tb_soft_write_color(target, at->x, at->y, mask, &color);
        }
    }
}

/* Shade the quads gathered, and write them in their order. */
static void flush(tile *t)
{
    const uint32_t count = t->count;

    if (count == 0)
    {
        return;
    }
    const soft_draw *const draw = t->chunk->draw;
    const tb_soft_shader *const shader = draw->pipeline->pixel;
    const uint32_t given = shader->output_count + (shader->discards ? 1u : 0u);
    t->count = 0;
    for (uint32_t index = 0; index < count; index++)
    {
        interpolate(t, &t->quads[index], t->depths[index],
                    t->scratch->in + (size_t)index * shader->input_count);
    }
    shader->run(&draw->pixel, count, t->scratch->in, t->scratch->out);
    for (uint32_t index = 0; index < count; index++)
    {
        const quad *const at = &t->quads[index];
        const tb_lanes *const out = t->scratch->out + (size_t)index * given;
        uint32_t mask = at->mask;
        if (t->late)
        {
            mask &= ~tb_lanes_set(out[shader->output_count]);
            mask = test_depth(t, at->x, at->y, mask, t->depths[index], t->writes);
        }
        if (mask != 0)
        {
            write_quad(t, at, mask, out);
        }
    }
}

/* Draw what follows from another chunk. */
static void take_chunk(tile *t, const soft_chunk *chunk)
{
    const soft_pipeline *const pipeline = chunk->draw->pipeline;
    const tb_soft_shader *const pixel = pipeline->pixel;
    const bool depth = t->pass->depth.texels != NULL;

    flush(t);
    t->chunk = chunk;
    /* A pipeline that writes depth and does not test it writes every pixel's. */
    t->tests = depth && pipeline->desc.depth_test;
    t->writes = depth && pipeline->desc.depth_write && !t->pass->ref.depth.read_only;
    t->late = pixel != NULL && pixel->discards;
}

/* ---------------------------------------------------------------------------
 * Coverage.
 * ------------------------------------------------------------------------- */

/* A side of a triangle: a sum that is not negative within, at the middle of the first
 * pixel, and what it grows by a pixel across and a pixel down. All zeros is a side that
 * every pixel looked at is within. */
typedef struct side
{
    int32_t start, across, down;
} side;

/* A number divided by a pixel's units and rounded down. */
static int64_t whole_units(int64_t value)
{
    return value >= 0 ? value / UNITS : -((UNITS - 1 - value) / UNITS);
}

/* A side's sum at the middle of the pixel at (x, y), for pixels to `right` and `bottom`.
 * False where none of them is within. */
static bool make_side(const soft_triangle *t, int at, const soft_bounds *box, side *made)
{
    const int next = (at + 1) % 3;
    const int32_t across = t->y[at] - t->y[next];
    const int32_t down = t->x[next] - t->x[at];
    /* A pixel on a side is of the triangle that has it above or to the left. */
    const bool owns = across > 0 || (across == 0 && down > 0);
    const int64_t x = (int64_t)box->left * UNITS + HALF_PIXEL - t->x[at];
    const int64_t y = (int64_t)box->top * UNITS + HALF_PIXEL - t->y[at];
    /* A pixel's step is so many whole units, so what is less than one never matters. */
    const int64_t start = whole_units(across * x + down * y - (owns ? 0 : 1));
    const int64_t last_across = (int64_t)across * (box->right - box->left);
    const int64_t last_down = (int64_t)down * (box->bottom - box->top);
    const int64_t least =
        start + (last_across < 0 ? last_across : 0) + (last_down < 0 ? last_down : 0);
    const int64_t most =
        start + (last_across > 0 ? last_across : 0) + (last_down > 0 ? last_down : 0);

    *made = (side){0};
    if (most < 0)
    {
        return false;
    }
    if (least < 0)
    {
        *made = (side){(int32_t)start, across, down};
    }
    return true;
}

/* The lanes of the quad at (x, y) that are within bounds. */
static uint32_t within(const soft_bounds *bounds, int32_t x, int32_t y)
{
    uint32_t mask = WHOLE;

    mask &= x < bounds->left ? 0xau : WHOLE;
    mask &= x + 1 > bounds->right ? 0x5u : WHOLE;
    mask &= y < bounds->top ? 0xcu : WHOLE;
    mask &= y + 1 > bounds->bottom ? 0x3u : WHOLE;
    return mask;
}

/* What is looked for in a triangle's part of a tile. */
typedef struct search
{
    const soft_triangle *triangle;
    side sides[3];
    soft_bounds box;         /* the pixels looked at, from an even column and row */
    soft_bounds bounds;      /* those drawn */
    uint32_t depth_steps[4]; /* from a quad's first pixel to each */
    float first_x, first_y;  /* the first corner, in pixels */
} search;

static void add_quad(tile *t, const search *s, int32_t x, int32_t y, uint32_t covered)
{
    const soft_triangle *const triangle = s->triangle;
    const float first = triangle->depth + ((float)x + 0.5f - s->first_x) * triangle->depth_x +
                        ((float)y + 0.5f - s->first_y) * triangle->depth_y;
    const tb_lanes sum = tb_lanes_add_f(tb_lanes_number(first), tb_lanes_load(s->depth_steps));
    const tb_lanes depth =
        tb_lanes_min_f(tb_lanes_max_f(sum, tb_lanes_bits(0u)), tb_lanes_number(1.0f));
    const uint32_t mask = test_depth(t, x, y, covered, depth, t->writes && !t->late);

    if (mask == 0 || t->chunk->draw->pipeline->pixel == NULL)
    {
        return;
    }
    t->quads[t->count] = (quad){triangle, x, y, mask};
    t->depths[t->count] = depth;
    t->count++;
    if (t->count == TB_SOFT_BATCH)
    {
        flush(t);
    }
}

/* A side's sum at a pixel, from the first looked at. */
static int32_t sum_at(const side *of, int32_t across, int32_t down)
{
    return of->start + of->across * across + of->down * down;
}

static int32_t if_negative(int32_t value)
{
    return value < 0 ? value : 0;
}

static int32_t if_positive(int32_t value)
{
    return value > 0 ? value : 0;
}

/* The quads of a block that a triangle covers. */
static void search_block(tile *t, const search *s, int32_t x, int32_t y)
{
    const int32_t last = TB_SOFT_BLOCK - 1;
    const int32_t right = x + last < s->box.right ? x + last : s->box.right;
    const int32_t bottom = y + last < s->box.bottom ? y + last : s->box.bottom;
    const tb_lanes zero = tb_lanes_bits(0u);
    tb_lanes sums[3] = {zero, zero, zero};
    tb_lanes across[3] = {zero, zero, zero};
    tb_lanes down[3] = {zero, zero, zero};
    bool parts = false;

    for (int at = 0; at < 3; at++)
    {
        const side *const of = &s->sides[at];
        const int32_t start = sum_at(of, x - s->box.left, y - s->box.top);
        const uint32_t one = (uint32_t)of->across;
        const uint32_t row = (uint32_t)of->down;
        if (start + if_positive(of->across * last) + if_positive(of->down * last) < 0)
        {
            return;
        }
        if (start + if_negative(of->across * last) + if_negative(of->down * last) >= 0)
        {
            continue;
        }
        parts = true;
        sums[at] = tb_lanes_add_i(tb_lanes_bits((uint32_t)start),
                                  tb_lanes_load((const uint32_t[4]){0u, one, row, one + row}));
        across[at] = tb_lanes_bits(one * 2u);
        down[at] = tb_lanes_bits(row * 2u);
    }
    for (int32_t row = y; row <= bottom; row += 2)
    {
        tb_lanes at_row[3] = {sums[0], sums[1], sums[2]};
        for (int32_t column = x; column <= right; column += 2)
        {
            uint32_t covered = within(&s->bounds, column, row);
            if (parts)
            {
                const tb_lanes outside = tb_lanes_or(tb_lanes_or(at_row[0], at_row[1]), at_row[2]);
                covered &= ~tb_lanes_set(tb_lanes_lt_i(outside, zero));
                at_row[0] = tb_lanes_add_i(at_row[0], across[0]);
                at_row[1] = tb_lanes_add_i(at_row[1], across[1]);
                at_row[2] = tb_lanes_add_i(at_row[2], across[2]);
            }
            if (covered != 0)
            {
                add_quad(t, s, column, row, covered);
            }
        }
        sums[0] = tb_lanes_add_i(sums[0], down[0]);
        sums[1] = tb_lanes_add_i(sums[1], down[1]);
        sums[2] = tb_lanes_add_i(sums[2], down[2]);
    }
}

static int32_t larger(int32_t a, int32_t b)
{
    return a > b ? a : b;
}

static int32_t smaller(int32_t a, int32_t b)
{
    return a < b ? a : b;
}

static void draw_triangle(tile *t, const soft_triangle *triangle)
{
    const soft_bounds *const box = &triangle->box;
    search s = {.triangle = triangle,
                .bounds = {larger(t->bounds.left, box->left), larger(t->bounds.top, box->top),
                           smaller(t->bounds.right, box->right),
                           smaller(t->bounds.bottom, box->bottom)},
                .first_x = (float)triangle->x[0] / (float)UNITS,
                .first_y = (float)triangle->y[0] / (float)UNITS};

    s.box = (soft_bounds){s.bounds.left & ~1, s.bounds.top & ~1, s.bounds.right | 1,
                          s.bounds.bottom | 1};
    for (int at = 0; at < 3; at++)
    {
        if (!make_side(triangle, at, &s.box, &s.sides[at]))
        {
            return;
        }
    }
    tb_lanes_store(
        s.depth_steps,
        tb_lanes_add_f(tb_lanes_mul_f(steps_across(), tb_lanes_number(triangle->depth_x)),
                       tb_lanes_mul_f(steps_down(), tb_lanes_number(triangle->depth_y))));
    for (int32_t y = s.box.top; y <= s.box.bottom; y += TB_SOFT_BLOCK)
    {
        for (int32_t x = s.box.left; x <= s.box.right; x += TB_SOFT_BLOCK)
        {
            search_block(t, &s, x, y);
        }
    }
}

/* ---------------------------------------------------------------------------
 * A tile.
 * ------------------------------------------------------------------------- */

static void clear(const tile *t)
{
    const tb_rhi_pass_ref *const ref = &t->pass->ref;

    for (uint32_t index = 0; index < ref->color_count; index++)
    {
        if (ref->colors[index].load == TB_RHI_LOAD_CLEAR && t->pass->colors[index].texels != NULL)
        {
            tb_soft_fill(&t->pass->colors[index], t->bounds, ref->colors[index].clear);
        }
    }
    if (ref->depth.load == TB_RHI_LOAD_CLEAR && t->pass->depth.texels != NULL)
    {
        const float depth[4] = {ref->depth.clear, 0.0f, 0.0f, 0.0f};
        tb_soft_fill(&t->pass->depth, t->bounds, depth);
    }
}

/* The most lanes a pixel shader of the pass takes and gives. */
static void most_lanes(const soft_device *device, size_t *in, size_t *out)
{
    for (size_t index = 0; index < tb_array_length(device->draws); index++)
    {
        const tb_soft_shader *const pixel =
            TB_ARRAY_AT(device->draws, soft_draw, index)->pipeline->pixel;
        if (pixel != NULL)
        {
            *in = pixel->input_count > *in ? pixel->input_count : *in;
            *out = pixel->output_count + 1u > *out ? pixel->output_count + 1u : *out;
        }
    }
}

void tb_soft_run_tile(soft_device *device, uint32_t index)
{
    const soft_pass *const pass = &device->pass;
    const int32_t left = (int32_t)(index % pass->tiles_across) * TB_SOFT_TILE;
    const int32_t top = (int32_t)(index / pass->tiles_across) * TB_SOFT_TILE;
    tb_lanes depths[TB_SOFT_BATCH];
    tile t = {.device = device,
              .depths = depths,
              .pass = pass,
              .bounds = {left, top, smaller(left + TB_SOFT_TILE, pass->width) - 1,
                         smaller(top + TB_SOFT_TILE, pass->height) - 1}};
    size_t in = 0;
    size_t out = 0;

    if (!pass->cleared)
    {
        clear(&t);
    }
    most_lanes(device, &in, &out);
    t.scratch = tb_soft_borrow(device, in * TB_SOFT_BATCH, out * TB_SOFT_BATCH, 0);
    for (size_t at = 0; at < device->chunk_count; at++)
    {
        const soft_chunk *const chunk = &device->chunks[at];
        if (chunk->triangle_count == 0 || chunk->starts[index] == chunk->starts[index + 1u])
        {
            continue;
        }
        take_chunk(&t, chunk);
        for (uint32_t place = chunk->starts[index]; place < chunk->starts[index + 1u]; place++)
        {
            draw_triangle(&t, &chunk->triangles[chunk->binned[place]]);
        }
    }
    flush(&t);
    tb_soft_return(device, t.scratch);
}
