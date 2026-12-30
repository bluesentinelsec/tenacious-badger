/* The raster lighting mode's lights and passes: the scene's lights, kept
 * by handle; the lighting pass, which lights the G-buffer with them and
 * with the sky into the scene's color; and the tonemap pass, which maps
 * that color into the swap chain's. */
#include "light_grid.h"
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/sky.h"
#include "badger/sort.h"

#include <math.h>

/* A light's handle: its slot plus 1 in the low bits, its generation above. */
#define TB_LIGHT_SLOT_BITS 16u
#define TB_LIGHT_SLOT_MASK 0xFFFFu
#define TB_LIGHT_GENERATION_MASK 0xFFFFu
/* Bytes of a light as the lighting shader reads it. */
#define TB_PACKED_LIGHT_BYTES 64u
/* The masks of the grid are read a word at a time. */
#define TB_LIGHT_MASK_ALIGNMENT 16u
/* The ambient light of a frame without a sky, unless set. */
#define TB_AMBIENT_SKY 0.25f
#define TB_AMBIENT_GROUND 0.08f
/* The lighting pass's flags. */
#define TB_LIGHTING_SPECULAR_AMBIENT 1u
/* Above it, a bit for each tb_ray_effect, and TB_RAY_PATHS. */
#define TB_LIGHTING_RAYS_SHIFT 1u
/* The ambient occlusion was found. */
#define TB_LIGHTING_OCCLUDED 64u

TB_STATIC_ASSERT(sizeof(tb_packed_light) == TB_PACKED_LIGHT_BYTES, "a light in 64 bytes");
TB_STATIC_ASSERT(TB_RENDERER_MAX_LIGHTS <= TB_LIGHT_SLOT_MASK, "a light's slot in its handle");

/* The lighting pass's constants, as the lighting shader's
 * LightingConstants lays them out. */
typedef struct tb_lighting_constants
{
    tb_mat4 clip_to_world; /* the inverse of the frame's clip from the world */
    tb_vec4 eye;           /* the camera's position; w 1 for perspective, 0 orthographic */
    tb_vec4 forward;       /* the way the camera looks */
    tb_vec4 clear;         /* where nothing was drawn */
    tb_vec4 zenith;        /* the ambient light from straight up */
    tb_vec4 horizon;       /* from the horizon */
    tb_vec4 ground;        /* from below */
    tb_vec4 size;          /* the G-buffer's pixels, and one over each */
    uint32_t lights[4];    /* the uploads' bindless index, the lights' offset, count, flags */
    uint32_t sky[4];       /* 1 for a cube map, its index, its sampler's, its levels */
    /* the cascades, their offset in the uploads, a part's side; and the texture of the
     * tiles of lights with maps of their own */
    uint32_t shadows[4];
    /* the offset of the lights' masks (light_grid.h), a mask's words; and the offset of the
     * tiles */
    uint32_t grid[4];
    tb_vec4 slices; /* a tb_light_slicing */
} tb_lighting_constants;

TB_STATIC_ASSERT(sizeof(tb_lighting_constants) <= 256u, "the lighting's constants in 256 bytes");

/* How far the most sharpening takes a pixel from the average beside it. */
#define TB_TONEMAP_MOST_SHARPENING 2.0f

/* What the tonemap shader reads, as its ToneConstants lays it out. */
typedef struct tb_tonemap_constants
{
    uint32_t scene;   /* the bindless index of the scene's color */
    float exposure;   /* what the scene's color is multiplied by first */
    uint32_t sampler; /* the bindless index of a bilinear, clamped sampler */
    float peak;       /* the brightest shown, where the interface's white is 1 */
    float inverse[2]; /* one over the scene's rectangle's width and height */
    float origin[2];  /* its top left in the output's pixels */
    float sharpen;    /* how far a pixel goes from those beside it; 0 for not at all */
    uint32_t metered; /* 1 where the exposure has stops found from the scene */
    uint32_t stops;   /* the bindless index of the texel that holds them */
    uint32_t bloom;   /* the bindless index of the light a lens spreads */
    float spread;     /* the share of the scene's that it is; 0 for no bloom */
    tb_picture_grade grade;
} tb_tonemap_constants;

TB_STATIC_ASSERT(sizeof(tb_tonemap_constants) <= TB_RHI_PUSH_CONSTANT_BYTES,
                 "the output transform's constants as push constants");

/* A light of the scene, as the frame chooses which to shade. */
typedef struct tb_light_choice
{
    float order; /* -1 for a directional light, else its distance squared */
    uint32_t slot;
} tb_light_choice;

/* ---------------------------------------------------------------------------
 * Lights.
 * ------------------------------------------------------------------------- */

static tb_vec4 tb_light_vec4(tb_vec3 v, float w)
{
    return TB_LITERAL(tb_vec4){v.x, v.y, v.z, w};
}

/* The way a light goes, of unit length; straight down for none. */
static tb_vec3 tb_light_direction(tb_vec3 direction)
{
    const float length = tb_vec3_length(direction);
    return length > 0.0f ? tb_vec3_scale(direction, 1.0f / length)
                         : TB_LITERAL(tb_vec3){0.0f, -1.0f, 0.0f};
}

tb_packed_light tb_light_pack(const tb_light *light)
{
    const tb_vec3 radiance = tb_vec3_scale(light->color, light->intensity * TB_PI);
    tb_packed_light packed = TB_ZERO;

    packed.direction =
        tb_light_vec4(tb_light_direction(light->direction), (float)(uint32_t)light->kind);
    packed.radiance =
        tb_light_vec4(radiance, light->kind == TB_LIGHT_DIRECTIONAL ? tanf(light->source_angle)
                                                                    : light->source_radius);
    if (light->kind == TB_LIGHT_DIRECTIONAL)
    {
        return packed;
    }
    packed.position = tb_light_vec4(light->position, 1.0f / (light->range * light->range));
    if (light->kind == TB_LIGHT_SPOT)
    {
        const float outer = cosf(light->outer_angle);
        const float inner = cosf(light->inner_angle);
        packed.cone = TB_LITERAL(tb_vec4){outer, 1.0f / fmaxf(inner - outer, 1e-4f), 0.0f, 0.0f};
    }
    return packed;
}

static void tb_light_check(const tb_light *light)
{
    TB_ASSERT(light != NULL);
    TB_ASSERT_MSG(light->kind <= TB_LIGHT_SPOT, "a light of a kind there is");
    TB_ASSERT_MSG(light->intensity >= 0.0f, "an intensity of 0 or more");
    TB_ASSERT_MSG(light->kind == TB_LIGHT_POINT || tb_vec3_length(light->direction) > 0.0f,
                  "a direction that is not zero");
    TB_ASSERT_MSG(light->kind == TB_LIGHT_DIRECTIONAL || light->range > 0.0f,
                  "a range of more than 0");
    TB_ASSERT_MSG(light->source_radius >= 0.0f && light->source_angle >= 0.0f &&
                      light->source_angle < TB_PI * 0.25f,
                  "a source of a radius of 0 or more, and an angle below an eighth of a turn");
    TB_ASSERT_MSG(light->kind != TB_LIGHT_SPOT ||
                      (light->inner_angle >= 0.0f && light->inner_angle < light->outer_angle &&
                       light->outer_angle < TB_PI * 0.5f),
                  "a cone of angles from 0 to less than a quarter turn, inner below outer");
}

static uint32_t tb_light_handle(size_t slot, uint32_t generation)
{
    return generation << TB_LIGHT_SLOT_BITS | (uint32_t)(slot + 1u);
}

/* The slot a handle names, or SIZE_MAX when it names no light. */
static size_t tb_light_find(const tb_renderer *renderer, tb_light_id id)
{
    const size_t slot = (size_t)(id.id & TB_LIGHT_SLOT_MASK);

    if (slot == 0 || slot > renderer->light_slots)
    {
        return SIZE_MAX;
    }
    if (!renderer->lights[slot - 1].used ||
        renderer->lights[slot - 1].generation != id.id >> TB_LIGHT_SLOT_BITS)
    {
        return SIZE_MAX;
    }
    return slot - 1;
}

tb_light_id tb_renderer_add_light(tb_renderer *renderer, const tb_light *light)
{
    size_t slot = 0;
    tb_light_slot *made = NULL;

    TB_ASSERT(renderer != NULL);
    tb_light_check(light);
    if (renderer->light_count == TB_RENDERER_MAX_LIGHTS)
    {
        return TB_LITERAL(tb_light_id){0};
    }
    while (slot < renderer->light_slots && renderer->lights[slot].used)
    {
        slot++;
    }
    if (slot == renderer->light_slots)
    {
        if (renderer->light_slots == renderer->light_capacity)
        {
            renderer->light_capacity =
                renderer->light_capacity == 0 ? 16 : renderer->light_capacity * 2;
            renderer->lights = (tb_light_slot *)tb_realloc_array(
                renderer->lights, renderer->light_capacity, sizeof(*renderer->lights));
        }
        renderer->lights[slot] = TB_LITERAL(tb_light_slot) TB_ZERO;
        renderer->light_slots++;
    }
    made = &renderer->lights[slot];
    /* A slot's generation moves on each time it is taken, skipping 0, so a
     * handle of a light removed from it names nothing. */
    made->generation = (made->generation + 1u) & TB_LIGHT_GENERATION_MASK;
    if (made->generation == 0)
    {
        made->generation = 1;
    }
    made->light = *light;
    made->used = true;
    renderer->light_count++;
    return TB_LITERAL(tb_light_id){tb_light_handle(slot, made->generation)};
}

bool tb_renderer_set_light(tb_renderer *renderer, tb_light_id id, const tb_light *light)
{
    size_t slot = 0;

    TB_ASSERT(renderer != NULL);
    tb_light_check(light);
    slot = tb_light_find(renderer, id);
    if (slot == SIZE_MAX)
    {
        return false;
    }
    renderer->lights[slot].light = *light;
    return true;
}

bool tb_renderer_get_light(const tb_renderer *renderer, tb_light_id id, tb_light *light)
{
    size_t slot = 0;

    TB_ASSERT(renderer != NULL && light != NULL);
    slot = tb_light_find(renderer, id);
    if (slot == SIZE_MAX)
    {
        return false;
    }
    *light = renderer->lights[slot].light;
    return true;
}

void tb_renderer_remove_light(tb_renderer *renderer, tb_light_id id)
{
    size_t slot = 0;

    TB_ASSERT(renderer != NULL);
    slot = tb_light_find(renderer, id);
    if (slot == SIZE_MAX)
    {
        return;
    }
    renderer->lights[slot].used = false;
    renderer->light_count--;
}

size_t tb_renderer_light_count(const tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    return renderer->light_count;
}

void tb_renderer_set_ambient(tb_renderer *renderer, tb_vec3 sky, tb_vec3 ground)
{
    TB_ASSERT(renderer != NULL);
    renderer->ambient_sky = sky;
    renderer->ambient_ground = ground;
}

tb_light tb_renderer_default_light(const tb_renderer *renderer)
{
    const tb_sky *const sky = &renderer->sky;
    tb_light light = TB_LIGHT_INIT;
    tb_vec3 forward = {0};

    light.kind = TB_LIGHT_DIRECTIONAL;
    if (sky->kind == TB_SKY_PROCEDURAL && tb_vec3_length(sky->sun_direction) > 0.0f &&
        sky->sun_radius > 0.0f)
    {
        light.direction = tb_vec3_normalize(tb_vec3_negate(sky->sun_direction));
        light.color = sky->sun_color;
        return light;
    }
    /* From above and a little behind the camera, as meshes were lit before
     * the lighting mode. */
    forward = tb_quat_rotate(renderer->camera.orientation, TB_LITERAL(tb_vec3){0, 0, -1});
    light.direction = tb_vec3_normalize(
        tb_vec3_add(TB_LITERAL(tb_vec3){0.3f, -1.0f, 0.2f}, tb_vec3_scale(forward, 0.5f)));
    return light;
}

static int tb_light_choice_compare(const void *left, const void *right, void *context)
{
    const tb_light_choice *const a = (const tb_light_choice *)left;
    const tb_light_choice *const b = (const tb_light_choice *)right;

    (void)context;
    if (a->order != b->order)
    {
        return a->order < b->order ? -1 : 1;
    }
    return a->slot < b->slot ? -1 : (a->slot > b->slot ? 1 : 0);
}

/* Mark a packed light, of a slot, for the shadow map or for a channel of
 * the traced shadows. The map's light has the first channel, and `next` is
 * the one for the next light that casts, which stays past the last once each
 * is taken. */
static void tb_light_mark(const tb_renderer *renderer, size_t slot, size_t caster,
                          const tb_light_shadow_recording *maps, uint32_t *next,
                          tb_packed_light *packed)
{
    if (slot == caster)
    {
        packed->cone.z = 1.0f;
        packed->cone.w = renderer->rays.effects != 0 ? 1.0f : 0.0f;
        return;
    }
    packed->cone.z = tb_light_shadow_mark(maps, slot);
    if (renderer->rays.effects != 0 && renderer->lights[slot].light.casts_shadow)
    {
        packed->cone.w = (float)*next;
        *next += *next <= TB_RAY_SHADOW_CHANNELS ? 1u : 0u;
    }
}

bool tb_renderer_shares_shadows(const tb_renderer *renderer)
{
    size_t casting = 0;

    for (size_t slot = 0; slot < renderer->light_slots; slot++)
    {
        casting += renderer->lights[slot].used && renderer->lights[slot].light.casts_shadow;
    }
    return casting > TB_RAY_SHADOW_CHANNELS &&
           renderer->quality.max_lights > TB_RAY_SHADOW_CHANNELS;
}

/* The slots of the lights the frame shades when it has more than the quality
 * allows: the directional first, then the nearest to the camera. */
static void tb_lights_choose_nearest(const tb_renderer *renderer, tb_light_choice *choices)
{
    size_t chosen = 0;

    for (size_t slot = 0; slot < renderer->light_slots; slot++)
    {
        const tb_light *const light = &renderer->lights[slot].light;
        if (!renderer->lights[slot].used)
        {
            continue;
        }
        choices[chosen].slot = (uint32_t)slot;
        choices[chosen].order =
            light->kind == TB_LIGHT_DIRECTIONAL
                ? -1.0f
                : tb_vec3_length_squared(tb_vec3_sub(light->position, renderer->camera.position));
        chosen++;
    }
    tb_sort(choices, chosen, sizeof(*choices), tb_light_choice_compare, NULL);
}

/* Pack the frame's lights, or its default light when it has none, the one of the
 * sun's shadow map and those with maps of their own marked: how many. */
static size_t tb_lights_pack(tb_renderer *renderer, size_t caster,
                             const tb_light_shadow_recording *maps)
{
    const size_t most = renderer->light_count + 1u;
    uint32_t channel = caster == SIZE_MAX ? 1u : 2u;
    size_t count = 0;

    if (renderer->packed_capacity < most)
    {
        renderer->packed_capacity = most;
        renderer->packed_lights = (tb_packed_light *)tb_realloc_array(
            renderer->packed_lights, most, sizeof(*renderer->packed_lights));
    }
    if (renderer->light_count == 0)
    {
        const tb_light light = tb_renderer_default_light(renderer);
        renderer->packed_lights[0] = tb_light_pack(&light);
        renderer->packed_lights[0].cone.z = 1.0f;
        renderer->packed_lights[0].cone.w = renderer->rays.effects != 0 ? 1.0f : 0.0f;
        return 1;
    }
    if (renderer->light_count > renderer->quality.max_lights)
    {
        tb_light_choice *const choices =
            (tb_light_choice *)tb_calloc(renderer->light_count, sizeof(*choices));
        tb_lights_choose_nearest(renderer, choices);
        for (count = 0; count < renderer->quality.max_lights; count++)
        {
            tb_packed_light *const packed = &renderer->packed_lights[count];
            *packed = tb_light_pack(&renderer->lights[choices[count].slot].light);
            tb_light_mark(renderer, choices[count].slot, caster, maps, &channel, packed);
        }
        tb_free(choices);
        return count;
    }
    for (size_t slot = 0; slot < renderer->light_slots; slot++)
    {
        if (renderer->lights[slot].used)
        {
            tb_packed_light *const packed = &renderer->packed_lights[count];
            *packed = tb_light_pack(&renderer->lights[slot].light);
            tb_light_mark(renderer, slot, caster, maps, &channel, packed);
            count++;
        }
    }
    return count;
}

/* Write which of the packed lights may reach each part of the view to the
 * frame's uploads, and where that is to the constants; false when there is no
 * room. */
static bool tb_lights_upload_grid(tb_renderer *renderer, tb_mat4 clip, size_t count,
                                  tb_lighting_constants *constants)
{
    const tb_camera *const camera = &renderer->camera;
    const tb_light_view view = {.clip = clip,
                                .position = camera->position,
                                .orientation = camera->orientation,
                                .perspective = camera->projection == TB_CAMERA_PERSPECTIVE};
    const size_t words = tb_light_grid_words(count);
    const size_t whole = words * TB_LIGHT_MASKS;
    tb_light_slicing slicing = {0};
    uint64_t offset = 0;

    if (renderer->light_masks_capacity < whole)
    {
        renderer->light_masks_capacity = whole;
        renderer->light_masks = (uint32_t *)tb_realloc_array(renderer->light_masks, whole,
                                                             sizeof(*renderer->light_masks));
    }
    tb_light_grid_make(&view, renderer->packed_lights, count, renderer->light_masks, &slicing);
    offset = tb_renderer_upload(renderer, renderer->light_masks,
                                whole * sizeof(*renderer->light_masks), TB_LIGHT_MASK_ALIGNMENT);
    constants->grid[0] = (uint32_t)offset;
    constants->grid[1] = (uint32_t)words;
    constants->slices =
        TB_LITERAL(tb_vec4){slicing.shift, slicing.least, slicing.scale, slicing.bias};
    return offset != UINT64_MAX;
}

/* The sky's part of the lighting's constants: the ambient light's colors,
 * and its cube map. */
static void tb_lighting_sky(const tb_renderer *renderer, tb_lighting_constants *constants)
{
    const tb_sky *const sky = &renderer->sky;

    constants->zenith = tb_light_vec4(renderer->ambient_sky, 1.0f);
    constants->horizon = tb_light_vec4(renderer->ambient_sky, 1.0f);
    constants->ground = tb_light_vec4(renderer->ambient_ground, 1.0f);
    if (sky->kind == TB_SKY_PROCEDURAL)
    {
        constants->zenith = tb_light_vec4(sky->zenith, 1.0f);
        constants->horizon = tb_light_vec4(sky->horizon, 1.0f);
        constants->ground = tb_light_vec4(sky->ground, 1.0f);
    }
    if (sky->kind == TB_SKY_CUBE)
    {
        constants->sky[0] = 1;
        constants->sky[1] = tb_texture_bindless_index(sky->cube);
        constants->sky[2] = tb_rhi_sampler_index(renderer->device, renderer->material_sampler);
        constants->sky[3] = tb_rhi_texture_index(renderer->device, renderer->sky_light);
    }
}

uint64_t tb_renderer_lighting_upload(tb_renderer *renderer, tb_mat4 clip,
                                     const tb_shadow_recording *shadows,
                                     const tb_light_shadow_recording *light_shadows)
{
    const tb_camera *const camera = &renderer->camera;
    tb_lighting_constants constants = TB_ZERO;
    const size_t count = tb_lights_pack(renderer, shadows->caster, light_shadows);
    const uint64_t lights =
        tb_renderer_upload(renderer, renderer->packed_lights,
                           count * sizeof(*renderer->packed_lights), TB_PACKED_LIGHT_BYTES);

    if (lights == UINT64_MAX || !tb_mat4_inverse(clip, &constants.clip_to_world) ||
        !tb_lights_upload_grid(renderer, clip, count, &constants))
    {
        return UINT64_MAX;
    }
    constants.eye =
        tb_light_vec4(camera->position, camera->projection == TB_CAMERA_PERSPECTIVE ? 1.0f : 0.0f);
    constants.forward =
        tb_light_vec4(tb_quat_rotate(camera->orientation, TB_LITERAL(tb_vec3){0, 0, -1}), 0.0f);
    constants.clear = renderer->clear;
    constants.size = TB_LITERAL(tb_vec4){
        (float)renderer->render_width, (float)renderer->render_height,
        1.0f / (float)renderer->render_width, 1.0f / (float)renderer->render_height};
    constants.lights[0] =
        tb_rhi_buffer_index(renderer->device, renderer->frames[renderer->slot].upload);
    constants.lights[1] = (uint32_t)lights;
    constants.lights[2] = (uint32_t)count;
    constants.lights[3] = (renderer->quality.reflections ? TB_LIGHTING_SPECULAR_AMBIENT : 0u) |
                          (tb_renderer_occludes(renderer) ? TB_LIGHTING_OCCLUDED : 0u) |
                          renderer->rays.effects << TB_LIGHTING_RAYS_SHIFT;
    if (shadows->side != 0)
    {
        constants.shadows[0] = TB_SHADOW_CASCADES;
        constants.shadows[1] = (uint32_t)shadows->offset;
        constants.shadows[2] = shadows->side;
    }
    if (light_shadows->map_count > 0)
    {
        constants.shadows[3] =
            tb_rhi_texture_index(renderer->device, renderer->light_shadows.atlas);
        constants.grid[2] = (uint32_t)light_shadows->offset;
    }
    if (tb_renderer_has_fog(renderer))
    {
        const uint64_t fog = tb_renderer_fog_upload(renderer);
        if (fog == UINT64_MAX)
        {
            return UINT64_MAX;
        }
        constants.grid[3] = (uint32_t)fog + 1u;
    }
    tb_lighting_sky(renderer, &constants);
    return tb_renderer_upload(renderer, &constants, sizeof(constants), TB_RHI_CONSTANT_ALIGNMENT);
}

void tb_renderer_lighting_record(tb_renderer *renderer, tb_rhi_command_list *list,
                                 uint64_t constants, const tb_renderer_gbuffer_indices *gbuffer,
                                 bool shadowed)
{
    if (constants == UINT64_MAX)
    {
        return;
    }
    tb_rhi_cmd_pipeline(list, shadowed ? renderer->lighting_pipeline
                                       : renderer->lighting_unshadowed_pipeline);
    tb_rhi_cmd_push_constants(list, gbuffer, sizeof(*gbuffer));
    tb_rhi_cmd_constant_buffer(list, 0, renderer->frames[renderer->slot].upload, constants);
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
}

void tb_renderer_tonemap_record(tb_renderer *renderer, tb_rhi_command_list *list, uint32_t scene,
                                const uint32_t *stops, const uint32_t *bloom)
{
    const tb_tonemap_constants constants = {
        .scene = scene,
        .exposure = tb_renderer_exposure_scale(renderer),
        .sampler = tb_rhi_sampler_index(renderer->device, renderer->canvas_samplers[0]),
        .peak = renderer->hdr.on ? renderer->hdr.peak / renderer->hdr.white : 1.0f,
        .inverse = {1.0f / (float)renderer->scene_rect.width,
                    1.0f / (float)renderer->scene_rect.height},
        .origin = {(float)renderer->scene_rect.x, (float)renderer->scene_rect.y},
        /* What no temporal pass softened is as sharp as it was drawn. */
        .sharpen = renderer->quality.temporal_aa
                       ? renderer->quality.sharpening * TB_TONEMAP_MOST_SHARPENING
                       : 0.0f,
        .metered = stops != NULL ? 1u : 0u,
        .stops = stops != NULL ? *stops : 0u,
        .bloom = bloom != NULL ? *bloom : 0u,
        .spread = bloom != NULL ? renderer->picture.bloom : 0.0f,
        .grade = tb_picture_grade_of(&renderer->picture, &renderer->quality,
                                     renderer->scene_rect.height, renderer->picture_frame++)};

    tb_renderer_cmd_viewport(renderer, list);
    tb_rhi_cmd_pipeline(list, tb_renderer_output(renderer)->tonemap);
    tb_rhi_cmd_push_constants(list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_renderer_lighting_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;
    tb_rhi_result result = TB_RHI_OK;

    renderer->ambient_sky = TB_LITERAL(tb_vec3){TB_AMBIENT_SKY, TB_AMBIENT_SKY, TB_AMBIENT_SKY};
    renderer->ambient_ground =
        TB_LITERAL(tb_vec3){TB_AMBIENT_GROUND, TB_AMBIENT_GROUND, TB_AMBIENT_GROUND};
    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.colors[0] = TB_RENDERER_SCENE_FORMAT;
    desc.color_count = 1;
    desc.name = "lighting";
    result = tb_renderer_pipeline(renderer, "/Engine/Private/DeferredLighting.hlsl", NULL, &desc,
                                  &renderer->lighting_pipeline, error);
    if (result == TB_RHI_OK)
    {
        desc.name = "lighting, unshadowed";
        result = tb_renderer_pipeline(renderer, "/Engine/Private/DeferredLightingUnshadowed.hlsl",
                                      NULL, &desc, &renderer->lighting_unshadowed_pipeline, error);
    }
    if (result != TB_RHI_OK)
    {
        return result;
    }
    return tb_renderer_shadows_create(renderer, error);
}

tb_rhi_result tb_renderer_tonemap_pipeline(tb_renderer *renderer, tb_rhi_format format,
                                           tb_rhi_pipeline *pipeline, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "tonemap"};

    desc.colors[0] = format;
    return tb_renderer_pipeline(renderer, "/Engine/Private/Tonemap.hlsl", NULL, &desc, pipeline,
                                error);
}

void tb_renderer_lighting_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->lighting_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->lighting_unshadowed_pipeline);
}
