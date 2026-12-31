/* The sky: one triangle over the whole view at the far plane, behind what
 * the scene drew, its color a gradient and a sun computed for each pixel's
 * direction, or a cube map sampled by it. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/sky.h"

#include <math.h>

/* What the sky shader reads, as its SkyConstants lays it out. */
typedef struct tb_sky_constants
{
    tb_vec4 forward; /* the camera's, to the middle of the view */
    tb_vec4 right;   /* from the middle to the right edge of the view */
    tb_vec4 up;      /* from the middle to the top edge of the view */
    tb_vec4 zenith;
    tb_vec4 horizon;
    tb_vec4 ground;
    tb_vec4 sun;       /* the way to the sun, and the cosine of its radius */
    tb_vec4 sun_color; /* and 1 for a sun, 0 for none */
    uint32_t cube[4];  /* 1 for a cube map, its index, its sampler's */
} tb_sky_constants;

TB_STATIC_ASSERT(sizeof(tb_sky_constants) <= 256u, "the sky's constants in 256 bytes");

static tb_vec4 tb_sky_color(tb_vec3 color)
{
    return TB_LITERAL(tb_vec4){color.x, color.y, color.z, 1.0f};
}

void tb_renderer_set_sky(tb_renderer *renderer, const tb_sky *sky)
{
    TB_ASSERT(renderer != NULL);
    renderer->sky = sky != NULL ? *sky : TB_LITERAL(tb_sky) TB_ZERO;
    TB_ASSERT_MSG(renderer->sky.kind != TB_SKY_CUBE ||
                      (renderer->sky.cube != NULL && tb_texture_is_cube(renderer->sky.cube)),
                  "a cube sky has a cube map");
    TB_ASSERT_MSG(renderer->sky.sun_radius >= 0.0f && renderer->sky.sun_radius < TB_PI,
                  "a sun's radius from 0 to less than a half turn");
    if (renderer->sky.kind == TB_SKY_CUBE && tb_texture_is_borrowed(renderer->sky.cube))
    {
        /* Its caller may have drawn another sky into it. */
        renderer->sky_light_stale = true;
    }
}

uint64_t tb_renderer_sky_upload(tb_renderer *renderer)
{
    const tb_camera *const camera = &renderer->camera;
    const tb_sky *const sky = &renderer->sky;
    const float sun_length = tb_vec3_length(sky->sun_direction);
    const bool has_sun = sun_length > 0.0f && sky->sun_radius > 0.0f;
    tb_sky_constants constants = TB_ZERO;
    tb_vec2 half = {0};

    if (sky->kind == TB_SKY_NONE || renderer->sky_pipeline.generation == 0)
    {
        return UINT64_MAX;
    }
    /* An orthographic camera looks one way at every pixel. A perspective
     * one sees as far across and down as the scene's projection does. */
    const float placed_aspect = tb_renderer_camera_aspect(renderer);
    const tb_camera_rect placed = tb_renderer_camera_rect(renderer);
    tb_vec3 forward = tb_quat_rotate(camera->orientation, TB_LITERAL(tb_vec3){0, 0, -1});
    const tb_vec3 right = tb_quat_rotate(camera->orientation, TB_LITERAL(tb_vec3){1, 0, 0});
    const tb_vec3 up = tb_quat_rotate(camera->orientation, TB_LITERAL(tb_vec3){0, 1, 0});

    if (camera->projection == TB_CAMERA_PERSPECTIVE && placed_aspect > 0.0f)
    {
        /* The picture lies in a rectangle of the viewport: the viewport sees
         * as much more as it is larger, from a middle that is the
         * rectangle's, not its own. */
        const tb_vec2 lens = tb_camera_half_extent(camera, placed_aspect, 0.0f);
        const tb_vec2 center = {2.0f * (placed.x + placed.width * 0.5f) - 1.0f,
                                1.0f - 2.0f * (placed.y + placed.height * 0.5f)};
        half = TB_LITERAL(tb_vec2){lens.x / placed.width, lens.y / placed.height};
        forward = tb_vec3_sub(forward, tb_vec3_add(tb_vec3_scale(right, half.x * center.x),
                                                   tb_vec3_scale(up, half.y * center.y)));
    }
    else if (camera->projection == TB_CAMERA_PERSPECTIVE)
    {
        half = tb_camera_half_extent(camera, tb_viewport_aspect_of(&renderer->viewport),
                                     tb_viewport_design_aspect(&renderer->viewport));
    }
    constants.forward = tb_sky_color(forward);
    constants.right = tb_sky_color(tb_vec3_scale(right, half.x));
    constants.up = tb_sky_color(tb_vec3_scale(up, half.y));
    constants.zenith = tb_sky_color(sky->zenith);
    constants.horizon = tb_sky_color(sky->horizon);
    constants.ground = tb_sky_color(sky->ground);
    if (has_sun)
    {
        const tb_vec3 toward = tb_vec3_scale(sky->sun_direction, 1.0f / sun_length);
        constants.sun = TB_LITERAL(tb_vec4){toward.x, toward.y, toward.z, cosf(sky->sun_radius)};
        constants.sun_color =
            TB_LITERAL(tb_vec4){sky->sun_color.x, sky->sun_color.y, sky->sun_color.z, 1.0f};
    }
    if (sky->kind == TB_SKY_CUBE)
    {
        constants.cube[0] = 1;
        constants.cube[1] = tb_texture_bindless_index(sky->cube);
        constants.cube[2] = tb_rhi_sampler_index(renderer->device, renderer->material_sampler);
    }
    return tb_renderer_upload(renderer, &constants, sizeof(constants), TB_RHI_CONSTANT_ALIGNMENT);
}

void tb_renderer_sky_record(tb_renderer *renderer, tb_rhi_command_list *list, uint64_t constants)
{
    if (constants == UINT64_MAX)
    {
        return;
    }
    tb_rhi_cmd_pipeline(list, renderer->sky_pipeline);
    tb_rhi_cmd_constant_buffer(list, 0, renderer->frames[renderer->slot].upload, constants);
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
}

tb_rhi_result tb_renderer_sky_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;

    if ((renderer->info.features & TB_RHI_FEATURE_HEAP_INDICES) == 0)
    {
        /* The sky's shader reaches a cube map by index; without, there is
         * no sky, and the clear color shows. */
        return TB_RHI_OK;
    }
    desc.topology = TB_RHI_TOPOLOGY_TRIANGLES;
    desc.depth_test = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER_EQUAL;
    desc.colors[0] = TB_RENDERER_SCENE_FORMAT;
    desc.color_count = 1;
    desc.depth = TB_RENDERER_DEPTH_FORMAT;
    desc.name = "sky";
    return tb_renderer_pipeline(renderer, "/Engine/Private/Sky.hlsl", NULL, &desc,
                                &renderer->sky_pipeline, error);
}

void tb_renderer_sky_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->sky_pipeline);
}
