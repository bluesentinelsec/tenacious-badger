/* The shadows of point and spot lights: a map of depth for a spot, and six, the faces of
 * a cube, for a point or a wide spot, all of them tiles of one texture that is kept from
 * frame to frame. A light has larger tiles the larger it is in the view, and keeps those
 * it has while they are near what it wants. A tile is drawn again only when its light, or
 * something the light reaches, is not what it was, as Doom's and Unreal's cached shadow
 * maps are (Sousa and Geffroy, "The Devil is in the Details: idTech 666", 2016), so that
 * a room where nothing moves costs nothing but the looking up. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/hash.h"
#include "badger/memory.h"
#include "badger/sort.h"

#include <math.h>
#include <string.h>

/* The nearest a light's map sees: so many meters, or so many times the light's own radius,
 * so that a lamp does not shade what it lights; as LightShadow.hlsli has it. */
#define NEAREST 0.02f
#define NEAREST_RADII 1.05f
/* Texels at each edge of a tile that are beyond its light, for the filter to read, as
 * LightShadow.hlsli has it. */
#define BORDER 4.0f
/* A cone wider than this, from its axis, is mapped as a cube. */
#define WIDEST_TILE 1.05f
/* A light keeps tiles from this share of what it wants to this many times it. */
#define KEEPS_FROM 0.45f
#define KEEPS_TO 2.2f

TB_STATIC_ASSERT(sizeof(tb_packed_light_tile) == 64u, "a tile in 64 bytes");

/* A light that casts a shadow in the view. */
typedef struct shadow_choice
{
    float size; /* the texels a side that suit it */
    uint32_t slot;
} shadow_choice;

/* ---------------------------------------------------------------------------
 * Tiles: an eighth of the texture's side over its first half, a sixteenth over the next
 * quarter, and a thirty-second over the last.
 * ------------------------------------------------------------------------- */

static const uint32_t shadow_class_first[TB_LIGHT_TILE_CLASSES + 1u] = {0u, 32u, 96u,
                                                                        TB_LIGHT_TILES};
static const uint32_t shadow_class_share[TB_LIGHT_TILE_CLASSES] = {8u, 16u, 32u};
static const uint32_t shadow_class_down[TB_LIGHT_TILE_CLASSES][2] = {{0u, 1u}, {1u, 2u}, {3u, 4u}};

static uint32_t shadow_class_room(uint32_t kind)
{
    return shadow_class_first[kind + 1u] - shadow_class_first[kind];
}

tb_rhi_rect tb_light_tile_rect(uint32_t tile, uint32_t atlas)
{
    uint32_t kind = 0;

    TB_ASSERT(tile < TB_LIGHT_TILES);
    while (tile >= shadow_class_first[kind + 1u])
    {
        kind++;
    }
    const uint32_t at = tile - shadow_class_first[kind];
    const uint32_t across = shadow_class_share[kind];
    const uint32_t side = atlas / across;
    const uint32_t top = shadow_class_down[kind][0] * atlas / shadow_class_down[kind][1];

    return TB_LITERAL(tb_rhi_rect){(int32_t)(at % across * side),
                                   (int32_t)(top + at / across * side), side, side};
}

uint32_t tb_light_tile_count(const tb_light *light)
{
    return light->kind == TB_LIGHT_SPOT && light->outer_angle <= WIDEST_TILE ? 1u : 6u;
}

/* The class whose tiles are at least so large, or the largest. */
static uint32_t shadow_class_for(float size, uint32_t atlas)
{
    uint32_t kind = TB_LIGHT_TILE_CLASSES - 1u;

    while (kind > 0 && (float)(atlas / shadow_class_share[kind]) < size)
    {
        kind--;
    }
    return kind;
}

/* ---------------------------------------------------------------------------
 * Which lights have a map, and of what size.
 * ------------------------------------------------------------------------- */

static int shadow_choice_compare(const void *left, const void *right, void *context)
{
    const shadow_choice *const a = (const shadow_choice *)left;
    const shadow_choice *const b = (const shadow_choice *)right;

    (void)context;
    if (a->size != b->size)
    {
        return a->size > b->size ? -1 : 1;
    }
    return a->slot < b->slot ? -1 : (a->slot > b->slot ? 1 : 0);
}

/* Whether a sphere is on the inner side of the view's edges, and not all behind it. */
static bool shadow_in_view(const tb_mat4 *clip, tb_vec3 center, float radius)
{
    const tb_mat4 rows = tb_mat4_transpose(*clip);
    const tb_vec4 *const row = rows.columns;

    for (size_t side = 0; side < 4; side++)
    {
        const float way = (side & 1u) == 0 ? 1.0f : -1.0f;
        const tb_vec4 plane = tb_vec4_add(row[3], tb_vec4_scale(row[side / 2u], way));
        const tb_vec3 normal = {plane.x, plane.y, plane.z};
        if (tb_vec3_dot(normal, center) + plane.w < -radius * tb_vec3_length(normal))
        {
            return false;
        }
    }
    return true;
}

/* How many of the view's pixels a face of a light's map is as wide as, where the light
 * is: the texels that suit it. */
static float shadow_size_of(const tb_renderer *renderer, const tb_mat4 *projection,
                            const tb_light *light)
{
    const float pixels =
        light->range * projection->columns[1].y * (float)renderer->render_height * 0.5f;
    const float away = tb_vec3_length(tb_vec3_sub(light->position, renderer->camera.position));

    return renderer->camera.projection == TB_CAMERA_PERSPECTIVE
               ? pixels / fmaxf(away, light->range * 0.5f)
               : pixels;
}

/* The lights to map, the largest in the view first: how many. */
static size_t shadow_choose(const tb_renderer *renderer, shadow_choice *choices)
{
    const tb_mat4 projection = tb_renderer_projection(renderer);
    const tb_mat4 clip = tb_mat4_mul(projection, tb_camera_view(&renderer->camera));
    size_t count = 0;

    for (size_t slot = 0; slot < renderer->light_slots; slot++)
    {
        const tb_light *const light = &renderer->lights[slot].light;
        if (renderer->lights[slot].used && light->casts_shadow && light->intensity > 0.0f &&
            light->kind != TB_LIGHT_DIRECTIONAL &&
            shadow_in_view(&clip, light->position, light->range))
        {
            choices[count] = TB_LITERAL(shadow_choice){shadow_size_of(renderer, &projection, light),
                                                       (uint32_t)slot};
            count++;
        }
    }
    tb_sort(choices, count, sizeof(*choices), shadow_choice_compare, NULL);
    return count < renderer->quality.light_shadows ? count : renderer->quality.light_shadows;
}

/* ---------------------------------------------------------------------------
 * Tiles held.
 * ------------------------------------------------------------------------- */

static tb_light_map *shadow_held(tb_light_shadows *shadows, uint32_t slot, uint32_t generation)
{
    for (size_t index = 0; index < TB_RENDERER_MAX_LIGHT_SHADOWS; index++)
    {
        tb_light_map *const map = &shadows->maps[index];
        if (map->tile_count > 0 && map->slot == slot && map->generation == generation)
        {
            return map;
        }
    }
    return NULL;
}

static void shadow_give_back(tb_light_shadows *shadows, tb_light_map *map)
{
    for (uint32_t face = 0; face < map->tile_count; face++)
    {
        shadows->tiles[map->tiles[face]] = TB_LITERAL(tb_light_tile){0};
    }
    *map = TB_LITERAL(tb_light_map){0};
}

/* A light's new map, of a class that has room for it. */
static tb_light_map *shadow_take(tb_light_shadows *shadows, uint32_t slot, uint32_t generation,
                                 uint32_t kind, uint32_t tile_count)
{
    size_t index = 0;
    uint32_t tile = shadow_class_first[kind];

    while (index + 1u < TB_RENDERER_MAX_LIGHT_SHADOWS && shadows->maps[index].tile_count > 0)
    {
        index++;
    }
    tb_light_map *const map = &shadows->maps[index];
    *map = TB_LITERAL(tb_light_map){.slot = slot, .generation = generation, .kind = kind};
    while (map->tile_count < tile_count)
    {
        TB_ASSERT_MSG(tile < shadow_class_first[kind + 1u], "room that was counted");
        if (!shadows->tiles[tile].taken)
        {
            shadows->tiles[tile] = TB_LITERAL(tb_light_tile){.taken = true};
            map->tiles[map->tile_count] = tile;
            map->tile_count++;
        }
        tile++;
    }
    return map;
}

/* The class to take tiles from: the one wanted, or the next smaller that has room, or the
 * next larger; TB_LIGHT_TILE_CLASSES for none. */
static uint32_t shadow_class_with_room(const uint32_t room[TB_LIGHT_TILE_CLASSES], uint32_t wanted,
                                       uint32_t tiles)
{
    for (uint32_t kind = wanted; kind < TB_LIGHT_TILE_CLASSES; kind++)
    {
        if (room[kind] >= tiles)
        {
            return kind;
        }
    }
    for (uint32_t kind = wanted; kind > 0; kind--)
    {
        if (room[kind - 1u] >= tiles)
        {
            return kind - 1u;
        }
    }
    return TB_LIGHT_TILE_CLASSES;
}

/* Give each chosen light tiles of the class it wants, or of another that has room left
 * by those before it; and take back what no light has now. The maps, in order, are put
 * in the recording. */
static void shadow_deal(tb_renderer *renderer, const shadow_choice *choices, size_t count,
                        tb_light_shadow_recording *recording)
{
    tb_light_shadows *const shadows = &renderer->light_shadows;
    uint32_t planned[TB_RENDERER_MAX_LIGHT_SHADOWS] = {0};
    uint32_t room[TB_LIGHT_TILE_CLASSES] = {0};

    for (uint32_t kind = 0; kind < TB_LIGHT_TILE_CLASSES; kind++)
    {
        room[kind] = shadow_class_room(kind);
    }
    for (size_t index = 0; index < TB_RENDERER_MAX_LIGHT_SHADOWS; index++)
    {
        shadows->maps[index].wanted = false;
    }
    for (size_t index = 0; index < count; index++)
    {
        const tb_light_slot *const light = &renderer->lights[choices[index].slot];
        const uint32_t tiles = tb_light_tile_count(&light->light);
        tb_light_map *const held = shadow_held(shadows, choices[index].slot, light->generation);
        uint32_t kind = shadow_class_for(choices[index].size, shadows->side);
        if (held != NULL && held->tile_count == tiles)
        {
            TB_ASSERT(held->kind < TB_LIGHT_TILE_CLASSES);
            const float side = (float)(shadows->side / shadow_class_share[held->kind]);
            const bool suits =
                side >= choices[index].size * KEEPS_FROM && side <= choices[index].size * KEEPS_TO;
            kind = suits ? held->kind : kind;
        }
        kind = shadow_class_with_room(room, kind, tiles);
        planned[index] = kind;
        if (kind < TB_LIGHT_TILE_CLASSES)
        {
            room[kind] -= tiles;
        }
        if (held != NULL)
        {
            held->wanted = held->kind == kind && held->tile_count == tiles;
        }
    }
    for (size_t index = 0; index < TB_RENDERER_MAX_LIGHT_SHADOWS; index++)
    {
        if (!shadows->maps[index].wanted)
        {
            shadow_give_back(shadows, &shadows->maps[index]);
        }
    }
    for (size_t index = 0; index < count; index++)
    {
        const uint32_t slot = choices[index].slot;
        const uint32_t generation = renderer->lights[slot].generation;
        if (planned[index] < TB_LIGHT_TILE_CLASSES)
        {
            tb_light_map *map = shadow_held(shadows, slot, generation);
            if (map == NULL)
            {
                map = shadow_take(shadows, slot, generation, planned[index],
                                  tb_light_tile_count(&renderer->lights[slot].light));
                map->wanted = true;
            }
            recording->maps[recording->map_count] = map;
            recording->map_count++;
        }
    }
}

/* ---------------------------------------------------------------------------
 * What a tile sees.
 * ------------------------------------------------------------------------- */

tb_light_tile_view tb_light_tile_view_of(const tb_light *light, uint32_t face, uint32_t side)
{
    /* The faces of a cube, as LightShadow.hlsli numbers them. */
    static const tb_vec3 ways[6] = {{1, 0, 0},  {-1, 0, 0}, {0, 1, 0},
                                    {0, -1, 0}, {0, 0, 1},  {0, 0, -1}};
    const bool cone = tb_light_tile_count(light) == 1u;
    const float edge = cone ? tanf(light->outer_angle) : 1.0f;
    const float slope = edge * (float)side / ((float)side - 2.0f * BORDER);
    tb_light_tile_view view = TB_ZERO;

    view.forward = cone ? tb_vec3_normalize(light->direction) : ways[face];
    view.right = tb_vec3_normalize(tb_vec3_cross(view.forward, fabsf(view.forward.y) > 0.99f
                                                                   ? TB_LITERAL(tb_vec3){0, 0, 1}
                                                                   : TB_LITERAL(tb_vec3){0, 1, 0}));
    view.up = tb_vec3_cross(view.right, view.forward);
    view.position = light->position;
    view.range = light->range;
    view.nearest = fmaxf(light->source_radius * NEAREST_RADII, NEAREST);
    view.slope = slope;
    view.texel = 2.0f * slope / (float)side;
    return view;
}

/* A row of a tile's clip transform: how far a point of the world is along a way, of
 * `scale` a meter. */
static tb_vec4 shadow_row(const tb_light_tile_view *view, tb_vec3 way, float scale)
{
    return TB_LITERAL(tb_vec4){way.x * scale, way.y * scale, way.z * scale,
                               -tb_vec3_dot(way, view->position) * scale};
}

tb_mat4 tb_light_tile_clip(const tb_light_tile_view *view)
{
    const tb_mat4 rows = {.columns = {shadow_row(view, view->right, 1.0f / view->slope),
                                      shadow_row(view, view->up, 1.0f / view->slope),
                                      {0.0f, 0.0f, 0.0f, view->nearest},
                                      shadow_row(view, view->forward, 1.0f)}};
    return tb_mat4_transpose(rows);
}

bool tb_light_tile_reaches(const tb_light_tile_view *view, tb_vec3 center, float radius)
{
    const tb_vec3 offset = tb_vec3_sub(center, view->position);
    const float deep = tb_vec3_dot(offset, view->forward);
    const float reach = view->range + radius;
    const float room = view->slope * deep + radius * sqrtf(1.0f + view->slope * view->slope);

    return deep > -radius && tb_vec3_length_squared(offset) <= reach * reach &&
           fabsf(tb_vec3_dot(offset, view->right)) <= room &&
           fabsf(tb_vec3_dot(offset, view->up)) <= room;
}

static uint64_t shadow_mix(uint64_t hash, uint64_t next)
{
    return tb_hash_u64(hash * 3u + next);
}

/* What a draw's shadow depends on; 0 for one that casts none. What is skinned is taken to
 * move in every frame. */
static uint64_t shadow_draw_signature(const tb_renderer *renderer, const tb_renderer_draw *draw)
{
    struct
    {
        tb_mat4 transform;
        tb_vec4 uv;
        float cutoff;
        float alpha;
        uint32_t texture;
        uint32_t level;
    } seen = {.transform = draw->transform, .level = draw->level};
    uint64_t hash = 0;

    if (tb_material_is_transparent(draw->material))
    {
        return 0;
    }
    if (tb_material_cutout(draw->material, &seen.texture, &seen.uv, &seen.cutoff))
    {
        seen.alpha = draw->color.w;
    }
    hash = shadow_mix(tb_hash_bytes(&seen, sizeof(seen)), draw->mesh->vertices.index);
    hash = shadow_mix(hash, draw->mesh->vertices.generation);
    hash = shadow_mix(hash, draw->skinned ? renderer->light_shadows.frame : 0u);
    return hash == 0 ? 1u : hash;
}

/* Look at every draw once, for all the tiles. */
static void shadow_look(tb_renderer *renderer)
{
    tb_light_shadows *const shadows = &renderer->light_shadows;

    if (shadows->signature_capacity < renderer->draw_count)
    {
        shadows->signature_capacity = renderer->draw_count;
        shadows->signatures = (uint64_t *)tb_realloc_array(
            shadows->signatures, shadows->signature_capacity, sizeof(*shadows->signatures));
    }
    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        shadows->signatures[index] = shadow_draw_signature(renderer, &renderer->draws[index]);
    }
}

/* Whether a draw casts into what a tile sees. */
static bool shadow_tile_sees(const void *context, const tb_renderer *renderer, uint32_t draw)
{
    const tb_light_tile_view *const view = (const tb_light_tile_view *)context;
    const tb_shadow_sphere bounds = renderer->draws[draw].bounds;

    return renderer->light_shadows.signatures[draw] != 0 &&
           tb_light_tile_reaches(view, bounds.center, bounds.radius);
}

/* What a tile's depth depends on: never 0. */
static uint64_t shadow_tile_signature(const tb_renderer *renderer, const tb_light_tile_view *view)
{
    const tb_light_shadows *const shadows = &renderer->light_shadows;
    uint64_t hash = tb_hash_bytes(view, sizeof(*view));

    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        if (shadow_tile_sees(view, renderer, (uint32_t)index))
        {
            hash = shadow_mix(hash, shadows->signatures[index]);
        }
    }
    return hash == 0 ? 1u : hash;
}

/* Work out the tiles of a map, for the shader, and which are to be drawn again. */
static void shadow_view_map(tb_renderer *renderer, const tb_light_map *map,
                            tb_packed_light_tile *packed)
{
    tb_light_shadows *const shadows = &renderer->light_shadows;

    for (uint32_t face = 0; face < map->tile_count; face++)
    {
        const uint32_t tile = map->tiles[face];
        const tb_rhi_rect rect = tb_light_tile_rect(tile, shadows->side);
        const tb_light_tile_view view =
            tb_light_tile_view_of(&renderer->lights[map->slot].light, face, rect.width);
        const uint64_t signature = shadow_tile_signature(renderer, &view);
        packed[face] = TB_LITERAL(tb_packed_light_tile){
            .across = shadow_row(&view, view.right, 1.0f / view.slope),
            .down = shadow_row(&view, view.up, 1.0f / view.slope),
            .deep = shadow_row(&view, view.forward, 1.0f),
            .place = {(float)rect.x, (float)rect.y, (float)rect.width, view.texel}};
        if (shadows->tiles[tile].signature != signature)
        {
            shadows->tiles[tile].signature = signature;
            shadows->drawn[shadows->drawn_count] = TB_LITERAL(tb_light_tile_draw){
                .tile = tile,
                .seen = tb_renderer_batches_see(renderer, shadow_tile_sees, &view),
                .view = view};
            shadows->drawn_count++;
        }
    }
}

/* ---------------------------------------------------------------------------
 * The frame's part.
 * ------------------------------------------------------------------------- */

void tb_renderer_light_shadows_forget(tb_renderer *renderer, bool alive)
{
    tb_light_shadows *const shadows = &renderer->light_shadows;

    if (alive)
    {
        tb_rhi_texture_destroy(renderer->device, shadows->atlas);
    }
    shadows->atlas = TB_LITERAL(tb_rhi_texture){0};
    shadows->side = 0;
    memset(shadows->tiles, 0, sizeof(shadows->tiles));
    memset(shadows->maps, 0, sizeof(shadows->maps));
}

/* The texture of the tiles, of the size the quality says. */
static void shadow_make_atlas(tb_renderer *renderer)
{
    tb_light_shadows *const shadows = &renderer->light_shadows;
    const uint32_t side = renderer->quality.light_shadow_size;
    const tb_rhi_texture_desc desc = {.format = TB_RENDERER_DEPTH_FORMAT,
                                      .width = side,
                                      .height = side,
                                      .usage = TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_DEPTH,
                                      .name = "light shadows"};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (shadows->side == side)
    {
        return;
    }
    tb_renderer_light_shadows_forget(renderer, true);
    if (tb_rhi_texture_create(renderer->device, &desc, &shadows->atlas, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no memory for the shadows of lights: %s", error.message);
    }
    shadows->side = side;
    shadows->state = TB_RHI_STATE_COMMON;
    shadows->fresh = true;
}

static bool shadow_wanted(const tb_renderer *renderer)
{
    return renderer->quality.light_shadow_size > 0 && renderer->quality.light_shadows > 0 &&
           renderer->light_count > 0 && renderer->draw_count > 0 &&
           ((renderer->rays.effects & (1u << TB_RAY_SHADOWS)) == 0 ||
            tb_renderer_lights_air(renderer));
}

void tb_renderer_light_shadows_prepare(tb_renderer *renderer, tb_light_shadow_recording *recording)
{
    tb_light_shadows *const shadows = &renderer->light_shadows;
    tb_packed_light_tile *packed = NULL;
    shadow_choice *choices = NULL;
    size_t chosen = 0;
    uint32_t tiles = 0;

    recording->renderer = renderer;
    recording->map_count = 0;
    shadows->drawn_count = 0;
    if (!shadow_wanted(renderer))
    {
        return;
    }
    shadow_make_atlas(renderer);
    shadows->frame++;
    choices = (shadow_choice *)tb_calloc(renderer->light_count, sizeof(*choices));
    chosen = shadow_choose(renderer, choices);
    shadow_deal(renderer, choices, chosen, recording);
    tb_free(choices);
    if (recording->map_count == 0)
    {
        return;
    }
    shadow_look(renderer);
    packed = (tb_packed_light_tile *)tb_calloc(TB_LIGHT_TILES, sizeof(*packed));
    for (size_t index = 0; index < recording->map_count; index++)
    {
        const tb_light_map *const map = recording->maps[index];
        shadow_view_map(renderer, map, &packed[tiles]);
        recording->first_tile[index] = tiles;
        tiles += map->tile_count;
    }
    recording->offset =
        tb_renderer_upload(renderer, packed, tiles * sizeof(*packed), sizeof(*packed));
    tb_free(packed);
    if (recording->offset == UINT64_MAX)
    {
        recording->map_count = 0; /* the tiles are drawn, and none is read */
    }
}

float tb_light_shadow_mark(const tb_light_shadow_recording *recording, size_t slot)
{
    for (size_t index = 0; index < recording->map_count; index++)
    {
        if (recording->maps[index]->slot == slot)
        {
            const uint32_t cube = recording->maps[index]->tile_count > 1u ? 1u : 0u;
            return (float)(TB_LIGHT_MAPPED + recording->first_tile[index] * 2u + cube);
        }
    }
    return 0.0f;
}

static void shadow_execute(const tb_render_graph_pass_context *pass)
{
    const tb_light_shadow_recording *const recording =
        (const tb_light_shadow_recording *)pass->context;
    tb_renderer *const renderer = recording->renderer;
    const tb_light_shadows *const shadows = &renderer->light_shadows;

    for (size_t index = 0; index < shadows->drawn_count; index++)
    {
        const tb_light_tile_draw *const tile = &shadows->drawn[index];
        const tb_rhi_rect rect = tb_light_tile_rect(tile->tile, shadows->side);
        const tb_mat4 clip = tb_light_tile_clip(&tile->view);
        const tb_rhi_pipeline bound = renderer->shadow_clear_pipeline;
        tb_rhi_cmd_viewport(pass->list, (float)rect.x, (float)rect.y, (float)rect.width,
                            (float)rect.height, 0.0f, 1.0f);
        tb_rhi_cmd_scissor(pass->list, rect);
        tb_rhi_cmd_pipeline(pass->list, bound);
        tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
        tb_shadow_draw_view(renderer, pass, &recording->skinned, &clip, &tile->seen, bound);
    }
}

void tb_renderer_light_shadows_record(tb_renderer *renderer, tb_light_shadow_recording *recording)
{
    tb_light_shadows *const shadows = &renderer->light_shadows;
    tb_render_graph_pass pass = {
        .name = "light shadows", .execute = shadow_execute, .context = recording};

    if (shadows->drawn_count == 0)
    {
        return;
    }
    recording->atlas = tb_render_graph_import_texture(
        renderer->graph, shadows->atlas, shadows->state, TB_RHI_STATE_SHADER_READ, "light shadows");
    if (recording->skinned.vertices.id != 0)
    {
        pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.buffer = recording->skinned.vertices,
                                                              .state = TB_RHI_STATE_GEOMETRY};
        pass.access_count = 1;
    }
    pass.depth = TB_LITERAL(tb_render_graph_depth){
        .texture = recording->atlas, .load = shadows->fresh ? TB_RHI_LOAD_CLEAR : TB_RHI_LOAD_KEEP};
    tb_render_graph_add_pass(renderer->graph, &pass);
    shadows->state = TB_RHI_STATE_SHADER_READ;
    shadows->fresh = false;
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_renderer_light_shadows_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.depth_test = true,
                                          .depth_write = true,
                                          .depth_compare = TB_RHI_COMPARE_ALWAYS,
                                          .depth = TB_RENDERER_DEPTH_FORMAT,
                                          .name = "shadow, cleared"};

    return tb_renderer_pipeline_of(renderer, "/Engine/Private/ShadowClear.hlsl", NULL, NULL, &desc,
                                   &renderer->shadow_clear_pipeline, error);
}

void tb_renderer_light_shadows_destroy(tb_renderer *renderer)
{
    tb_renderer_light_shadows_forget(renderer, true);
    tb_free(renderer->light_shadows.signatures);
    tb_rhi_pipeline_destroy(renderer->device, renderer->shadow_clear_pipeline);
}
