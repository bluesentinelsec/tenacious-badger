/* Drawing particles: the groups a frame is given, sorted and written to its uploads, and
 * drawn among what is seen through. Particles.hlsl draws them. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/size.h"
#include "badger/sort.h"

#include <string.h>

/* As Particles.hlsl reads a group's, by rows. */
typedef struct tb_packed_particle_group
{
    tb_vec4 clip[4];
    tb_vec4 previous_clip[4];
    tb_vec4 right; /* the camera's, and the picture's frames across, 0 for a dot */
    tb_vec4 up;    /* and those down */
    float additive;
    float lit;
    float softness;
    float streak;
    tb_vec2 jitter;
    float moved; /* seconds, since the last frame */
    float unused;
} tb_packed_particle_group;

/* One particle of it. */
typedef struct tb_packed_particle
{
    tb_vec4 middle; /* and the size */
    tb_vec4 color;
    tb_vec4 velocity; /* and the turn */
    float frame;
    float unused[3];
} tb_packed_particle;

/* As ParticleIndices lays them out. */
typedef struct tb_particle_indices
{
    uint32_t at;
    uint32_t texture;
    uint32_t sampler;
    uint32_t shadows;
    uint32_t depth_behind;
    uint32_t fog_gathered;
} tb_particle_indices;

/* Where a particle is in the order it is drawn in. */
typedef struct tb_particle_order
{
    float away;
    uint32_t index;
} tb_particle_order;

/* A group, its particles after it. */
#define TB_PARTICLE_GROUP_ALIGNMENT 16u

TB_STATIC_ASSERT(sizeof(tb_packed_particle_group) == 192, "GROUP_BYTES of Particles.hlsl");
TB_STATIC_ASSERT(sizeof(tb_packed_particle) == 64, "PARTICLE_BYTES of Particles.hlsl");

/* ---------------------------------------------------------------------------
 * What a frame is given.
 * ------------------------------------------------------------------------- */

void tb_renderer_draw_particles(tb_renderer *renderer, const tb_particle_look *look,
                                const tb_particle *particles, size_t count)
{
    tb_frame_particles *const held = renderer != NULL ? &renderer->particles : NULL;

    TB_ASSERT(renderer != NULL && look != NULL && (particles != NULL || count == 0));
    TB_ASSERT_MSG(renderer->in_frame, "particles drawn outside a frame");
    TB_ASSERT_MSG(look->columns >= 1u && look->rows >= 1u, "a picture of a frame or more");
    TB_ASSERT_MSG(look->additive >= 0.0f && look->additive <= 1.0f && look->lit >= 0.0f &&
                      look->lit <= 1.0f,
                  "a look's additive and lit from 0 to 1");
    if (count == 0 || !renderer->deferred)
    {
        return;
    }
    if (held->group_count == held->group_capacity)
    {
        held->group_capacity = held->group_capacity == 0 ? 16 : held->group_capacity * 2;
        held->groups = (tb_particle_group *)tb_realloc_array(held->groups, held->group_capacity,
                                                             sizeof(*held->groups));
    }
    if (count > held->capacity - held->count)
    {
        if (!tb_size_grow(held->capacity, held->count + count, sizeof(*held->all), &held->capacity))
        {
            return; /* more than a frame's uploads could hold */
        }
        held->all = (tb_particle *)tb_realloc_array(held->all, held->capacity, sizeof(*held->all));
    }
    held->groups[held->group_count] = TB_LITERAL(tb_particle_group){
        .look = *look, .first = held->count, .count = count, .offset = UINT64_MAX};
    held->group_count++;
    memcpy(&held->all[held->count], particles, count * sizeof(*particles));
    held->count += count;
    held->soft = held->soft || look->softness > 0.0f;
    held->lit = held->lit || look->lit > 0.0f;
}

void tb_renderer_particles_begin_frame(tb_renderer *renderer)
{
    tb_frame_particles *const held = &renderer->particles;

    held->count = 0;
    held->group_count = 0;
    held->soft = false;
    held->lit = false;
}

bool tb_renderer_lights_air(const tb_renderer *renderer)
{
    return renderer->particles.lit || tb_renderer_lights_fog(renderer);
}

/* ---------------------------------------------------------------------------
 * What the shader reads.
 * ------------------------------------------------------------------------- */

/* The farthest first; of two as far away, the one given first. */
static int tb_particle_compare(const void *left, const void *right, void *context)
{
    const tb_particle_order *const a = (const tb_particle_order *)left;
    const tb_particle_order *const b = (const tb_particle_order *)right;

    (void)context;
    if (a->away > b->away || a->away < b->away)
    {
        return a->away > b->away ? -1 : 1;
    }
    return a->index < b->index ? -1 : 1;
}

static void tb_particle_rows(tb_mat4 matrix, tb_vec4 rows[4])
{
    const tb_mat4 turned = tb_mat4_transpose(matrix);

    memcpy(rows, turned.columns, sizeof(turned.columns));
}

/* Write a group and its particles, in the order they are drawn in. */
static void tb_particle_pack(const tb_renderer *renderer, const tb_renderer_view *view,
                             tb_particle_group *group, tb_particle_order *order, uint8_t *packed)
{
    const tb_particle_look *const look = &group->look;
    const tb_particle *const all = &renderer->particles.all[group->first];
    const tb_quat orientation = renderer->camera.orientation;
    const tb_vec3 ahead = tb_quat_rotate(orientation, TB_LITERAL(tb_vec3){0, 0, -1});
    const tb_vec3 right = tb_quat_rotate(orientation, TB_LITERAL(tb_vec3){1, 0, 0});
    const tb_vec3 up = tb_quat_rotate(orientation, TB_LITERAL(tb_vec3){0, 1, 0});
    const bool pictured = look->texture != NULL;
    tb_packed_particle_group head = {
        .right = {right.x, right.y, right.z, pictured ? (float)look->columns : 0.0f},
        .up = {up.x, up.y, up.z, pictured ? (float)look->rows : 0.0f},
        .additive = look->additive,
        .lit = look->lit,
        .softness = look->softness,
        .streak = look->streak,
        .jitter = view->jitter,
        .moved = look->moved};
    float away = 0.0f;

    tb_particle_rows(view->clip, head.clip);
    tb_particle_rows(view->previous_clip, head.previous_clip);
    memcpy(packed, &head, sizeof(head));
    for (size_t index = 0; index < group->count; index++)
    {
        order[index].index = (uint32_t)index;
        order[index].away =
            tb_vec3_dot(tb_vec3_sub(all[index].position, renderer->camera.position), ahead);
        away += order[index].away;
    }
    group->away = away / (float)group->count;
    /* Light that is only added is the same in any order. */
    if (look->additive < 1.0f)
    {
        tb_sort(order, group->count, sizeof(*order), tb_particle_compare, NULL);
    }
    for (size_t index = 0; index < group->count; index++)
    {
        const tb_particle *const one = &all[order[index].index];
        const tb_packed_particle placed = {
            .middle = {one->position.x, one->position.y, one->position.z, one->size},
            .color = one->color,
            .velocity = {one->velocity.x, one->velocity.y, one->velocity.z, one->turn},
            .frame = one->frame};
        memcpy(packed + sizeof(head) + index * sizeof(placed), &placed, sizeof(placed));
    }
}

void tb_renderer_particles_upload(tb_renderer *renderer, const tb_renderer_view *view)
{
    tb_frame_particles *const held = &renderer->particles;

    for (size_t index = 0; index < held->group_count; index++)
    {
        tb_particle_group *const group = &held->groups[index];
        const size_t bytes =
            sizeof(tb_packed_particle_group) + group->count * sizeof(tb_packed_particle);
        tb_particle_order *order = NULL;
        uint8_t *packed = NULL;

        if (bytes > tb_renderer_upload_room(renderer, TB_PARTICLE_GROUP_ALIGNMENT))
        {
            continue;
        }
        order = (tb_particle_order *)tb_calloc(group->count, sizeof(*order));
        packed = (uint8_t *)tb_malloc(bytes);
        tb_particle_pack(renderer, view, group, order, packed);
        group->offset = tb_renderer_upload(renderer, packed, bytes, TB_PARTICLE_GROUP_ALIGNMENT);
        tb_free(packed);
        tb_free(order);
    }
}

void tb_renderer_particles_record(tb_renderer *renderer, tb_rhi_command_list *list, size_t index,
                                  uint64_t lighting, const tb_transparent_constants *shared)
{
    const tb_particle_group *const group = &renderer->particles.groups[index];
    const tb_texture *const texture =
        group->look.texture != NULL ? group->look.texture : renderer->material_white;
    const tb_particle_indices indices = {
        .at = (uint32_t)group->offset,
        .texture = tb_texture_bindless_index(texture),
        .sampler = tb_rhi_sampler_index(renderer->device, renderer->material_sampler),
        .shadows = shared->shadows,
        .depth_behind = shared->depth_behind,
        .fog_gathered = shared->fog_gathered};

    if (group->offset == UINT64_MAX)
    {
        return; /* the frame's uploads ran out */
    }
    tb_rhi_cmd_pipeline(list, renderer->particle_pipeline);
    tb_rhi_cmd_push_constants(list, &indices, sizeof(indices));
    tb_rhi_cmd_constant_buffer(list, 0, renderer->frames[renderer->slot].upload, lighting);
    tb_rhi_cmd_draw(list, 6, (uint32_t)group->count, 0, 0);
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_renderer_particles_create(tb_renderer *renderer, tb_rhi_error *error)
{
    /* What is written over a pixel's motion and its surface is by an alpha of its own. */
    const tb_rhi_blend over = {.enabled = true,
                               .color_source = TB_RHI_BLEND_SOURCE_ALPHA,
                               .color_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA,
                               .alpha_source = TB_RHI_BLEND_ONE,
                               .alpha_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA};
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 3, .name = "particles"};

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.depth_test = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    desc.depth = TB_RENDERER_DEPTH_FORMAT;
    desc.colors[0] = TB_RENDERER_SCENE_FORMAT;
    desc.colors[1] = TB_RENDERER_MOTION_FORMAT;
    desc.colors[2] = TB_RENDERER_SEEN_THROUGH_FORMAT;
    /* Light is added, and what is behind is hidden by the alpha alone. */
    desc.blend[0] = TB_LITERAL(tb_rhi_blend){.enabled = true,
                                             .color_source = TB_RHI_BLEND_ONE,
                                             .color_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA,
                                             .alpha_source = TB_RHI_BLEND_ONE,
                                             .alpha_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA};
    desc.blend[1] = over;
    desc.blend[2] = over;
    return tb_renderer_pipeline(renderer, "/Engine/Private/Particles.hlsl", NULL, &desc,
                                &renderer->particle_pipeline, error);
}

void tb_renderer_particles_destroy(tb_renderer *renderer)
{
    tb_free(renderer->particles.all);
    tb_free(renderer->particles.groups);
    renderer->particles = TB_LITERAL(tb_frame_particles){0};
    tb_rhi_pipeline_destroy(renderer->device, renderer->particle_pipeline);
}
