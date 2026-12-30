/* What a frame's draws come to: those that differ only in where they are, put together so
 * that one call draws them all, and for each view, the camera's or a light's, which of them
 * it sees.
 *
 * Each draw has a row in the frame's uploads, its transforms, whatever sees it. A view has a
 * list of the rows it sees, batch after batch, and a run of the list for each batch: the
 * vertex shader finds its row by its instance's place in the list. So a draw that a view
 * does not see costs it nothing, and does not cut a batch in two. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/hash.h"
#include "badger/memory.h"

#include <string.h>

/* The rows written to the uploads at once. */
#define TB_BATCH_ROWS_AT_ONCE 64u

/* A row as Instance.hlsli reads it: the rows of the transform, and of the last frame's. */
typedef struct tb_draw_row
{
    tb_vec4 now[3];
    tb_vec4 before[3];
} tb_draw_row;

/* What two draws have the same of to be drawn as one. */
typedef struct tb_batch_key
{
    const tb_mesh *mesh;
    const tb_material *material;
    tb_vec4 color;
    uint16_t shading;
    uint16_t level;
    uint32_t mirrored; /* its triangles are turned over, which takes another pipeline */
} tb_batch_key;

TB_STATIC_ASSERT(sizeof(tb_draw_row) == TB_DRAW_ROW_BYTES, "a row as the shader reads it");
TB_STATIC_ASSERT(sizeof(tb_batch_key) == sizeof(void *) * 2u + 24u, "a key with no padding");

static tb_batch_key tb_batch_key_of(const tb_renderer_draw *draw)
{
    return TB_LITERAL(tb_batch_key){.mesh = draw->mesh,
                                    .material = draw->material,
                                    .color = draw->color,
                                    .shading = (uint16_t)draw->shading,
                                    .level = (uint16_t)draw->level,
                                    .mirrored = tb_transform_mirrors(&draw->transform) ? 1u : 0u};
}

static void tb_batches_make_room(tb_batches *batches, size_t draws)
{
    size_t slots = batches->slot_count == 0 ? 256u : batches->slot_count;

    if (draws > batches->draw_capacity)
    {
        batches->draw_capacity = draws + draws / 2u;
        batches->order = (uint32_t *)tb_realloc_array(batches->order, batches->draw_capacity,
                                                      sizeof(*batches->order));
        batches->of =
            (uint32_t *)tb_realloc_array(batches->of, batches->draw_capacity, sizeof(*batches->of));
        batches->list = (uint32_t *)tb_realloc_array(batches->list, batches->draw_capacity,
                                                     sizeof(*batches->list));
        batches->batches = (tb_draw_batch *)tb_realloc_array(
            batches->batches, batches->draw_capacity, sizeof(*batches->batches));
    }
    while (slots < draws * 2u)
    {
        slots *= 2u;
    }
    if (slots != batches->slot_count)
    {
        batches->slots =
            (uint32_t *)tb_realloc_array(batches->slots, slots, sizeof(*batches->slots));
        batches->slot_count = slots;
    }
    memset(batches->slots, 0, batches->slot_count * sizeof(*batches->slots));
}

static uint32_t tb_batch_add(tb_batches *batches, uint32_t draw)
{
    batches->batches[batches->count] = TB_LITERAL(tb_draw_batch){.draw = draw};
    batches->count++;
    return (uint32_t)(batches->count - 1u);
}

/* The batch of a draw that may share one: an earlier draw's, or its own. */
static uint32_t tb_batch_find(tb_batches *batches, const tb_renderer *renderer, uint32_t draw)
{
    const tb_batch_key key = tb_batch_key_of(&renderer->draws[draw]);
    size_t slot = (size_t)tb_hash_bytes(&key, sizeof(key)) & (batches->slot_count - 1u);

    while (batches->slots[slot] != 0)
    {
        const uint32_t batch = batches->slots[slot] - 1u;
        const tb_batch_key other = tb_batch_key_of(&renderer->draws[batches->batches[batch].draw]);
        if (memcmp(&key, &other, sizeof(key)) == 0)
        {
            return batch;
        }
        slot = (slot + 1u) & (batches->slot_count - 1u);
    }
    batches->slots[slot] = tb_batch_add(batches, draw) + 1u;
    return batches->slots[slot] - 1u;
}

/* Draws with vertices of their own, and those drawn in the order of their distance, are
 * each alone. */
static bool tb_batch_shares(const tb_renderer_draw *draw)
{
    return !draw->skinned && !tb_material_is_transparent(draw->material);
}

/* Put the draws in the order of their batches, which are in the order of their first. */
static void tb_batches_order(tb_batches *batches, size_t draws)
{
    uint32_t first = 0;

    for (size_t index = 0; index < batches->count; index++)
    {
        batches->batches[index].first = first;
        first += batches->batches[index].count;
        batches->batches[index].count = 0;
    }
    for (size_t index = 0; index < draws; index++)
    {
        tb_draw_batch *const batch = &batches->batches[batches->of[index]];
        batches->order[batch->first + batch->count] = (uint32_t)index;
        batch->count++;
    }
}

/* Write a row for each draw to the uploads. Where not all fit, the first ones have one. */
static void tb_batches_write_rows(tb_renderer *renderer)
{
    tb_batches *const batches = &renderer->batches;
    const tb_rhi_buffer uploads = renderer->frames[renderer->slot].upload;
    /* Half of what is left: the rest is for the lists, the constants and the lights. */
    const uint64_t most =
        tb_renderer_upload_room(renderer, sizeof(tb_vec4)) / 2u / TB_DRAW_ROW_BYTES;
    tb_draw_row rows[TB_BATCH_ROWS_AT_ONCE] = TB_ZERO;
    size_t held = 0;

    batches->row_count = renderer->draw_count < most ? renderer->draw_count : (size_t)most;
    batches->rows = tb_renderer_upload_reserve(renderer, batches->row_count * TB_DRAW_ROW_BYTES,
                                               sizeof(tb_vec4));
    for (size_t index = 0; index < batches->row_count; index++)
    {
        const tb_renderer_draw *const draw = &renderer->draws[index];
        const tb_mat4 now = tb_mat4_transpose(draw->transform);
        const tb_mat4 before = tb_mat4_transpose(draw->previous_transform);
        memcpy(rows[held].now, now.columns, sizeof(rows[held].now));
        memcpy(rows[held].before, before.columns, sizeof(rows[held].before));
        held++;
        if (held == TB_BATCH_ROWS_AT_ONCE || index + 1u == batches->row_count)
        {
            tb_rhi_buffer_write(renderer->device, uploads,
                                batches->rows + (index + 1u - held) * TB_DRAW_ROW_BYTES, rows,
                                held * sizeof(rows[0]));
            held = 0;
        }
    }
}

void tb_renderer_batches_prepare(tb_renderer *renderer)
{
    tb_batches *const batches = &renderer->batches;

    batches->count = 0;
    batches->run_count = 0;
    batches->row_count = 0;
    if (renderer->draw_count == 0)
    {
        return;
    }
    tb_batches_make_room(batches, renderer->draw_count);
    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        const uint32_t draw = (uint32_t)index;
        batches->of[index] = tb_batch_shares(&renderer->draws[index])
                                 ? tb_batch_find(batches, renderer, draw)
                                 : tb_batch_add(batches, draw);
        batches->batches[batches->of[index]].count++;
    }
    tb_batches_order(batches, renderer->draw_count);
    tb_batches_write_rows(renderer);
}

static void tb_batches_add_run(tb_batches *batches, tb_batch_run run)
{
    if (batches->run_count == batches->run_capacity)
    {
        batches->run_capacity = batches->run_capacity == 0 ? 256u : batches->run_capacity * 2u;
        batches->runs = (tb_batch_run *)tb_realloc_array(batches->runs, batches->run_capacity,
                                                         sizeof(*batches->runs));
    }
    batches->runs[batches->run_count] = run;
    batches->run_count++;
}

tb_batch_view tb_renderer_batches_see(tb_renderer *renderer, tb_batch_sees_function *sees,
                                      const void *context)
{
    tb_batches *const batches = &renderer->batches;
    tb_batch_view view = {.first_run = batches->run_count};
    uint32_t listed = 0;

    for (size_t index = 0; index < batches->count; index++)
    {
        const tb_draw_batch *const batch = &batches->batches[index];
        const uint32_t first = listed;
        for (uint32_t place = 0; place < batch->count; place++)
        {
            const uint32_t draw = batches->order[batch->first + place];
            if (draw < batches->row_count && sees(context, renderer, draw))
            {
                batches->list[listed] =
                    (uint32_t)(batches->rows + (uint64_t)draw * TB_DRAW_ROW_BYTES);
                listed++;
            }
        }
        if (listed > first)
        {
            tb_batches_add_run(batches, TB_LITERAL(tb_batch_run){.draw = batch->draw,
                                                                 .first = first,
                                                                 .count = listed - first});
        }
    }
    if (listed > 0)
    {
        view.list = tb_renderer_upload(renderer, batches->list, listed * sizeof(*batches->list),
                                       sizeof(tb_vec4));
    }
    if (view.list == UINT64_MAX)
    {
        batches->run_count = view.first_run; /* the frame's uploads ran out */
    }
    view.run_count = batches->run_count - view.first_run;
    view.draw_count = view.run_count == 0 ? 0 : listed;
    return view;
}

const tb_batch_run *tb_renderer_batch_run(const tb_renderer *renderer, const tb_batch_view *view,
                                          size_t index)
{
    TB_ASSERT(index < view->run_count);
    return &renderer->batches.runs[view->first_run + index];
}

bool tb_batch_seen_through(const void *context, const tb_renderer *renderer, uint32_t draw)
{
    const tb_frustum *const frustum = (const tb_frustum *)context;
    const tb_shadow_sphere bounds = renderer->draws[draw].bounds;

    return tb_frustum_test_sphere(
               frustum, TB_LITERAL(tb_sphere){.center = bounds.center, .radius = bounds.radius}) !=
           TB_CONTAINMENT_OUTSIDE;
}

void tb_renderer_batches_destroy(tb_renderer *renderer)
{
    tb_batches *const batches = &renderer->batches;

    tb_free(batches->batches);
    tb_free(batches->order);
    tb_free(batches->of);
    tb_free(batches->list);
    tb_free(batches->slots);
    tb_free(batches->runs);
    *batches = TB_LITERAL(tb_batches){0};
}
