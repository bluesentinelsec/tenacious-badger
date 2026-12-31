/* The fog: its numbers in the frame's uploads, which every pass that shows it reads; a
 * pass that lights the cells the view is cut in, among the lights and their shadows; one
 * that gathers them from the camera; and one that puts the fog over the lit scene.
 * Fog.hlsli, FogLight.hlsl, FogGather.hlsl and FogApply.hlsl say how. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"

#include <math.h>

#define TB_FOG_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT
/* How much of a cell's light is this frame's, where the last frames' is kept. */
#define TB_FOG_SHARE 0.1f
/* The least of its reach past its start, in meters. */
#define TB_FOG_LEAST_REACH 1.0f
/* The most cells across, for a view of any shape. */
#define TB_FOG_MOST_COLUMNS 512u
/* The most it sends one way, short of all, which has no middle. */
#define TB_FOG_MOST_FORWARD 0.9f

/* As ReadFog() of Fog.hlsli reads it. */
typedef struct tb_packed_fog
{
    tb_vec4 color; /* and the density */
    tb_vec4 glow;  /* and the falloff */
    float height;
    float start;
    float sky_light;
    float forward;
    tb_vec4 to_sun; /* and how much is over the sky */
    tb_vec4 sun;    /* its light, and the reach */
    tb_fog_grid grid;
} tb_packed_fog;

/* As FogIndices.hlsli lays them out. */
typedef struct tb_fog_indices
{
    tb_mat4 world_to_last;
    tb_vec4 last_eye;
    tb_vec4 within;
    uint32_t shadows;
    uint32_t input;
    uint32_t depth;
    uint32_t sampler;
} tb_fog_indices;

/* ---------------------------------------------------------------------------
 * What is asked.
 * ------------------------------------------------------------------------- */

static bool tb_fog_is_share(float value)
{
    return value >= 0.0f && value <= 1.0f;
}

void tb_renderer_set_fog(tb_renderer *renderer, const tb_fog *fog)
{
    TB_ASSERT(renderer != NULL);
    renderer->fog = fog != NULL ? *fog : TB_LITERAL(tb_fog) TB_FOG_INIT;
    fog = &renderer->fog;
    TB_ASSERT_MSG(fog->density >= 0.0f && fog->falloff >= 0.0f && fog->start >= 0.0f,
                  "a fog's density, falloff and start of 0 or more");
    TB_ASSERT_MSG(tb_fog_is_share(fog->sky_light) && tb_fog_is_share(fog->over_sky),
                  "a fog's sky_light and over_sky from 0 to 1");
    TB_ASSERT_MSG(fabsf(fog->forward) <= TB_FOG_MOST_FORWARD,
                  "a fog that sends light on from -0.9 to 0.9");
    TB_ASSERT_MSG(fog->density <= 0.0f || fog->reach > 0.0f, "a fog's reach of more than 0");
}

void tb_renderer_fog_of(const tb_renderer *renderer, tb_fog *fog)
{
    TB_ASSERT(renderer != NULL && fog != NULL);
    *fog = renderer->fog;
}

static float tb_fog_between(float from, float to, float share)
{
    return from + (to - from) * share;
}

tb_fog tb_fog_mix(const tb_fog *from, const tb_fog *to, float share)
{
    TB_ASSERT(from != NULL && to != NULL);
    return TB_LITERAL(tb_fog){.density = tb_fog_between(from->density, to->density, share),
                              .height = tb_fog_between(from->height, to->height, share),
                              .falloff = tb_fog_between(from->falloff, to->falloff, share),
                              .start = tb_fog_between(from->start, to->start, share),
                              .color = tb_vec3_lerp(from->color, to->color, share),
                              .glow = tb_vec3_lerp(from->glow, to->glow, share),
                              .sky_light = tb_fog_between(from->sky_light, to->sky_light, share),
                              .forward = tb_fog_between(from->forward, to->forward, share),
                              .over_sky = tb_fog_between(from->over_sky, to->over_sky, share),
                              .reach = tb_fog_between(from->reach, to->reach, share)};
}

bool tb_renderer_has_fog(const tb_renderer *renderer)
{
    return renderer->deferred && renderer->fog.density > 0.0f;
}

bool tb_renderer_lights_fog(const tb_renderer *renderer)
{
    return tb_renderer_has_fog(renderer) && renderer->quality.fog_slices > 0;
}

tb_fog_grid tb_fog_grid_of(uint32_t slices, uint32_t width, uint32_t height)
{
    tb_fog_grid grid = {0};
    float across = 0.0f;

    if (slices == 0)
    {
        return grid;
    }
    grid.slices = slices;
    grid.rows = slices * 2u;
    across = ceilf((float)grid.rows * (float)width / (float)height);
    grid.columns = (uint32_t)fminf(across, (float)TB_FOG_MOST_COLUMNS);
    while (grid.side_by_side * grid.side_by_side < slices)
    {
        grid.side_by_side++;
    }
    return grid;
}

/* ---------------------------------------------------------------------------
 * The passes.
 * ------------------------------------------------------------------------- */

/* The directional light that lights fog evenly: the brightest. False with none. */
static bool tb_fog_sun(const tb_renderer *renderer, tb_light *sun)
{
    float brightest = 0.0f;

    if (renderer->light_count == 0)
    {
        *sun = tb_renderer_default_light(renderer);
        return true;
    }
    for (size_t slot = 0; slot < renderer->light_slots; slot++)
    {
        const tb_light *const light = &renderer->lights[slot].light;
        const float bright = light->intensity * (light->color.x + light->color.y + light->color.z);
        if (renderer->lights[slot].used && light->kind == TB_LIGHT_DIRECTIONAL &&
            bright > brightest)
        {
            brightest = bright;
            *sun = *light;
        }
    }
    return brightest > 0.0f;
}

uint64_t tb_renderer_fog_upload(tb_renderer *renderer)
{
    const tb_fog *const fog = &renderer->fog;
    tb_light sun = TB_ZERO;
    tb_packed_fog packed = {
        .color = {fog->color.x, fog->color.y, fog->color.z, fog->density},
        .glow = {fog->glow.x, fog->glow.y, fog->glow.z, fog->falloff},
        .height = fog->height,
        .start = fog->start,
        .sky_light = fog->sky_light,
        .forward = fog->forward,
        .to_sun = {0.0f, 1.0f, 0.0f, fog->over_sky},
        .sun = {0.0f, 0.0f, 0.0f, fmaxf(fog->reach, fog->start + TB_FOG_LEAST_REACH)},
        .grid = tb_fog_grid_of(renderer->quality.fog_slices, renderer->render_width,
                               renderer->render_height)};

    if (tb_fog_sun(renderer, &sun))
    {
        const tb_vec3 way = tb_vec3_normalize(sun.direction);
        const tb_vec3 light = tb_vec3_scale(sun.color, sun.intensity);
        packed.to_sun = TB_LITERAL(tb_vec4){-way.x, -way.y, -way.z, fog->over_sky};
        packed.sun = TB_LITERAL(tb_vec4){light.x, light.y, light.z, packed.sun.w};
    }
    return tb_renderer_upload(renderer, &packed, sizeof(packed), sizeof(tb_vec4));
}

static uint32_t tb_fog_index(const tb_render_graph_pass_context *pass,
                             tb_render_graph_texture texture)
{
    const tb_fog_recording *const recording = (const tb_fog_recording *)pass->context;

    if (texture.id == 0)
    {
        return 0;
    }
    return tb_rhi_texture_index(recording->renderer->device,
                                tb_render_graph_rhi_texture(pass->graph, texture));
}

static void tb_fog_draw(const tb_render_graph_pass_context *pass, tb_rhi_pipeline pipeline,
                        tb_fog_indices *indices)
{
    const tb_fog_recording *const recording = (const tb_fog_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;

    indices->sampler = tb_rhi_sampler_index(renderer->device, renderer->canvas_samplers[0]);
    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_push_constants(pass->list, indices, sizeof(*indices));
    tb_rhi_cmd_constant_buffer(pass->list, 0, renderer->frames[renderer->slot].upload,
                               recording->lighting);
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

tb_vec3 tb_fog_within(uint32_t frame)
{
    /* Spread evenly over any run of frames (Roberts, "The Unreasonable Effectiveness of
     * Quasirandom Sequences", 2018). */
    static const double steps[3] = {0.8191725133961645, 0.6710436067037893, 0.5497004779019703};
    double places[3] = {0};

    for (int way = 0; way < 3; way++)
    {
        places[way] = fmod(0.5 + (double)frame * steps[way], 1.0);
    }
    return TB_LITERAL(tb_vec3){(float)places[0], (float)places[1], (float)places[2]};
}

static void tb_fog_light(const tb_render_graph_pass_context *pass)
{
    const tb_fog_recording *const recording = (const tb_fog_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    tb_fog_indices indices = {.last_eye = {0.0f, 0.0f, 0.0f, 1.0f},
                              .within = {0.5f, 0.5f, 0.5f, 0.0f},
                              .shadows = tb_fog_index(pass, recording->shadows)};

    if (recording->last.id != 0)
    {
        const tb_vec3 within = tb_fog_within(renderer->fog_kept.frame);
        const tb_vec3 eye = recording->last_eye;
        indices.input = tb_fog_index(pass, recording->last);
        indices.world_to_last = recording->last_clip;
        indices.last_eye = TB_LITERAL(tb_vec4){eye.x, eye.y, eye.z, TB_FOG_SHARE};
        indices.within = TB_LITERAL(tb_vec4){within.x, within.y, within.z, 0.0f};
    }
    tb_fog_draw(pass, renderer->fog_light_pipeline, &indices);
}

static void tb_fog_gather(const tb_render_graph_pass_context *pass)
{
    const tb_fog_recording *const recording = (const tb_fog_recording *)pass->context;
    tb_fog_indices indices = {.input = tb_fog_index(pass, recording->cells)};

    tb_fog_draw(pass, recording->renderer->fog_gather_pipeline, &indices);
}

static void tb_fog_apply(const tb_render_graph_pass_context *pass)
{
    const tb_fog_recording *const recording = (const tb_fog_recording *)pass->context;
    tb_fog_indices indices = {.input = tb_fog_index(pass, recording->gathered),
                              .depth = tb_fog_index(pass, recording->depth)};

    tb_fog_draw(pass, recording->renderer->fog_apply_pipeline, &indices);
}

static tb_rhi_texture_desc tb_fog_texture(const tb_fog_grid *grid)
{
    const uint32_t down = (grid->slices + grid->side_by_side - 1u) / grid->side_by_side;

    return TB_LITERAL(tb_rhi_texture_desc){.format = TB_FOG_FORMAT,
                                           .width = grid->columns * grid->side_by_side,
                                           .height = grid->rows * down,
                                           .usage = TB_RHI_TEXTURE_SAMPLED |
                                                    TB_RHI_TEXTURE_RENDER_TARGET,
                                           .name = "fog"};
}

static void tb_fog_kept_destroy(tb_renderer *renderer)
{
    tb_rhi_texture_destroy(renderer->device, renderer->fog_kept.cells[0]);
    tb_rhi_texture_destroy(renderer->device, renderer->fog_kept.cells[1]);
    renderer->fog_kept = TB_LITERAL(tb_fog_kept){.frame = renderer->fog_kept.frame};
}

/* The two textures of cells, one read while the other is written. */
static void tb_fog_kept_make(tb_renderer *renderer, const tb_fog_grid *grid)
{
    const tb_rhi_texture_desc desc = tb_fog_texture(grid);

    tb_fog_kept_destroy(renderer);
    for (int index = 0; index < 2; index++)
    {
        tb_rhi_error error = TB_RHI_ERROR_INIT;
        if (tb_rhi_texture_create(renderer->device, &desc, &renderer->fog_kept.cells[index],
                                  &error) != TB_RHI_OK)
        {
            tb_fatal("renderer: no memory for the fog: %s", error.message);
        }
        renderer->fog_kept.state[index] = TB_RHI_STATE_COMMON;
    }
    renderer->fog_kept.grid = *grid;
}

static tb_render_graph_texture tb_fog_import(tb_renderer *renderer, uint32_t index,
                                             const char *name)
{
    tb_fog_kept *const kept = &renderer->fog_kept;
    const tb_render_graph_texture imported = tb_render_graph_import_texture(
        renderer->graph, kept->cells[index], kept->state[index], TB_RHI_STATE_SHADER_READ, name);

    kept->state[index] = TB_RHI_STATE_SHADER_READ;
    return imported;
}

/* The texture of the frame's cells, and the last frame's. They are kept only where frames
 * are blended, and not for a camera of parallel rays, whose cells spread from no eye. */
static void tb_fog_prepare_cells(tb_renderer *renderer, tb_fog_recording *recording)
{
    tb_fog_kept *const kept = &renderer->fog_kept;
    const tb_fog_grid *const grid = &recording->grid;

    if (!renderer->quality.temporal_aa || renderer->camera.projection != TB_CAMERA_PERSPECTIVE)
    {
        const tb_rhi_texture_desc desc = tb_fog_texture(grid);
        kept->holds = false;
        recording->cells = tb_render_graph_create_texture(renderer->graph, &desc, "fog light");
        return;
    }
    if (kept->grid.columns != grid->columns || kept->grid.slices != grid->slices)
    {
        tb_fog_kept_make(renderer, grid);
    }
    recording->cells = tb_fog_import(renderer, kept->written, "fog light");
    if (kept->holds)
    {
        recording->last = tb_fog_import(renderer, 1u - kept->written, "last fog light");
        recording->last_clip = kept->clip;
        recording->last_eye = kept->eye;
    }
    kept->clip = recording->clip;
    kept->eye = renderer->camera.position;
    kept->written = 1u - kept->written;
    kept->holds = true;
    kept->frame++;
}

static void tb_fog_read(tb_render_graph_pass *pass, tb_render_graph_texture texture)
{
    if (texture.id != 0)
    {
        pass->accesses[pass->access_count] = TB_LITERAL(tb_render_graph_access){
            .texture = texture, .state = TB_RHI_STATE_SHADER_READ};
        pass->access_count++;
    }
}

/* Add the passes that light the cells and gather them. */
static void tb_fog_add_cells(tb_renderer *renderer, tb_fog_recording *recording)
{
    tb_render_graph_pass light = {
        .name = "fog light", .color_count = 1, .execute = tb_fog_light, .context = recording};
    tb_render_graph_pass gather = {
        .name = "fog gather", .color_count = 1, .execute = tb_fog_gather, .context = recording};
    tb_rhi_texture_desc desc = TB_ZERO;

    recording->grid = tb_fog_grid_of(renderer->quality.fog_slices, renderer->render_width,
                                     renderer->render_height);
    desc = tb_fog_texture(&recording->grid);
    tb_fog_prepare_cells(renderer, recording);
    recording->gathered = tb_render_graph_create_texture(renderer->graph, &desc, "fog");

    tb_fog_read(&light, recording->shadows);
    tb_fog_read(&light, recording->light_shadows);
    tb_fog_read(&light, recording->last);
    light.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->cells, .load = TB_RHI_LOAD_ANY};
    tb_render_graph_add_pass(renderer->graph, &light);

    tb_fog_read(&gather, recording->cells);
    gather.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->gathered, .load = TB_RHI_LOAD_ANY};
    tb_render_graph_add_pass(renderer->graph, &gather);
}

void tb_renderer_fog_record(tb_renderer *renderer, tb_fog_recording *recording)
{
    tb_render_graph_pass apply = {
        .name = "fog", .color_count = 1, .execute = tb_fog_apply, .context = recording};

    recording->renderer = renderer;
    if (!tb_renderer_has_fog(renderer) || recording->lighting == UINT64_MAX)
    {
        renderer->fog_kept.holds = false;
        return;
    }
    if (tb_renderer_lights_fog(renderer))
    {
        tb_fog_add_cells(renderer, recording);
    }
    tb_fog_read(&apply, recording->depth);
    tb_fog_read(&apply, recording->gathered);
    apply.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->scene, .load = TB_RHI_LOAD_KEEP};
    tb_render_graph_add_pass(renderer->graph, &apply);
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

void tb_renderer_fog_forget(tb_renderer *renderer, bool textures_kept)
{
    renderer->fog_kept.holds = false;
    renderer->fog_kept.state[0] = TB_RHI_STATE_COMMON;
    renderer->fog_kept.state[1] = TB_RHI_STATE_COMMON;
    if (!textures_kept)
    {
        renderer->fog_kept = TB_LITERAL(tb_fog_kept) TB_ZERO;
    }
}

tb_rhi_result tb_renderer_fog_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "fog light"};
    tb_rhi_result result = TB_RHI_OK;

    renderer->fog = TB_LITERAL(tb_fog) TB_FOG_INIT;
    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.colors[0] = TB_FOG_FORMAT;
    result = tb_renderer_pipeline(renderer, "/Engine/Private/FogLight.hlsl", NULL, &desc,
                                  &renderer->fog_light_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.name = "fog gather";
    result = tb_renderer_pipeline(renderer, "/Engine/Private/FogGather.hlsl", NULL, &desc,
                                  &renderer->fog_gather_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.name = "fog";
    desc.colors[0] = TB_RENDERER_SCENE_FORMAT;
    /* The alpha the shader gives is the share of the scene's light that is left. */
    desc.blend[0] = TB_LITERAL(tb_rhi_blend){.enabled = true,
                                             .color_source = TB_RHI_BLEND_ONE,
                                             .color_dest = TB_RHI_BLEND_SOURCE_ALPHA,
                                             .color_op = TB_RHI_BLEND_ADD,
                                             .alpha_source = TB_RHI_BLEND_ZERO,
                                             .alpha_dest = TB_RHI_BLEND_ONE,
                                             .alpha_op = TB_RHI_BLEND_ADD};
    return tb_renderer_pipeline(renderer, "/Engine/Private/FogApply.hlsl", NULL, &desc,
                                &renderer->fog_apply_pipeline, error);
}

void tb_renderer_fog_destroy(tb_renderer *renderer)
{
    tb_fog_kept_destroy(renderer);
    tb_rhi_pipeline_destroy(renderer->device, renderer->fog_light_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->fog_gather_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->fog_apply_pipeline);
}
