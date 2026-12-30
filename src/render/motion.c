/* Motion: what each object of the last frame was drawn as, so that a draw
 * of the same object finds where it was, and the G-buffer says how far each
 * of its pixels moved. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/hash.h"
#include "badger/memory.h"

#include <string.h>

/* The least room of a frame's objects, and of their index: a power of two. */
#define TB_MOTION_MIN_SLOTS 64u

void tb_renderer_set_object(tb_renderer *renderer, uint64_t object)
{
    TB_ASSERT(renderer != NULL);
    TB_ASSERT_MSG(renderer->in_frame, "an object named outside a frame");
    renderer->object = object;
    renderer->object_part = 0;
}

static size_t tb_motion_slot(const tb_motion_frame *frame, uint64_t object, uint32_t part)
{
    const uint64_t hash = tb_hash_u64(object ^ tb_hash_u64((uint64_t)part + 1u));

    return (size_t)hash & (frame->slot_count - 1u);
}

/* Index a frame's draws by object and part, so that the next finds them. */
static void tb_motion_index(tb_motion_frame *frame)
{
    size_t wanted = TB_MOTION_MIN_SLOTS;

    while (wanted < frame->count * 2u)
    {
        wanted *= 2u;
    }
    if (wanted > frame->slot_count)
    {
        frame->slots = (size_t *)tb_realloc_array(frame->slots, wanted, sizeof(*frame->slots));
        frame->slot_count = wanted;
    }
    memset(frame->slots, 0, frame->slot_count * sizeof(*frame->slots));
    for (size_t index = 0; index < frame->count; index++)
    {
        const tb_motion_draw *const draw = &frame->draws[index];
        size_t slot = tb_motion_slot(frame, draw->object, draw->part);
        while (frame->slots[slot] != 0)
        {
            slot = (slot + 1u) & (frame->slot_count - 1u);
        }
        frame->slots[slot] = index + 1u;
    }
}

static const tb_motion_draw *tb_motion_find(const tb_motion_frame *frame, uint64_t object,
                                            uint32_t part)
{
    if (frame->count == 0)
    {
        return NULL;
    }
    size_t slot = tb_motion_slot(frame, object, part);
    while (frame->slots[slot] != 0)
    {
        const tb_motion_draw *const draw = &frame->draws[frame->slots[slot] - 1u];
        if (draw->object == object && draw->part == part)
        {
            return draw;
        }
        slot = (slot + 1u) & (frame->slot_count - 1u);
    }
    return NULL;
}

void tb_renderer_motion_begin_frame(tb_renderer *renderer)
{
    tb_motion_frame *const last = &renderer->motion[renderer->motion_written];

    if (last->count > 0)
    {
        tb_motion_index(last);
    }
    renderer->motion_written = 1u - renderer->motion_written;
    renderer->motion[renderer->motion_written].count = 0;
    renderer->object = 0;
    renderer->object_part = 0;
}

static void tb_motion_keep(tb_motion_frame *frame, const tb_motion_draw *draw)
{
    if (frame->count == frame->capacity)
    {
        frame->capacity = frame->capacity == 0 ? TB_MOTION_MIN_SLOTS : frame->capacity * 2u;
        frame->draws = (tb_motion_draw *)tb_realloc_array(frame->draws, frame->capacity,
                                                          sizeof(*frame->draws));
    }
    frame->draws[frame->count] = *draw;
    frame->count++;
}

void tb_renderer_motion_follow(tb_renderer *renderer, tb_renderer_draw *draw)
{
    const uint32_t written = renderer->motion_written;
    const tb_motion_draw now = {.object = renderer->object,
                                .part = renderer->object_part,
                                .mesh = draw->mesh,
                                .transform = draw->transform,
                                .skinned = draw->skinned,
                                .on_cpu = draw->skinned_on_cpu,
                                .skinned_offset = draw->skinned_offset};
    const tb_motion_draw *before = NULL;

    draw->previous_transform = draw->transform;
    draw->previous_offset = draw->skinned_offset;
    if (now.object == 0)
    {
        return;
    }
    before = tb_motion_find(&renderer->motion[1u - written], now.object, now.part);
    if (before != NULL && before->mesh == now.mesh)
    {
        draw->previous_transform = before->transform;
        if (now.skinned && before->on_cpu == now.on_cpu)
        {
            draw->previous_offset = before->skinned_offset;
            draw->previous_skinned = true;
        }
    }
    tb_motion_keep(&renderer->motion[written], &now);
    renderer->object_part++;
}

void tb_renderer_motion_forget(tb_renderer *renderer)
{
    renderer->motion[0].count = 0;
    renderer->motion[1].count = 0;
    renderer->previous_clip_known = false;
    renderer->blur_drawn = 0;
}

void tb_renderer_motion_destroy(tb_renderer *renderer)
{
    for (size_t index = 0; index < 2; index++)
    {
        tb_free(renderer->motion[index].draws);
        tb_free(renderer->motion[index].slots);
        renderer->motion[index] = TB_LITERAL(tb_motion_frame){0};
    }
}
