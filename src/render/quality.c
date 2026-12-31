/* What the renderer's frames are made with: the profile a device allows,
 * the quality asked for within it, the render size that follows, and the
 * quality the engine's settings describe. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/engine_settings.h"
#include "badger/fmt.h"

#include <math.h>

/* The choices of the settings the quality reads, in the order
 * engine_settings.c declares them. */
enum
{
    TB_QUALITY_UPSCALER_MODE_NATIVE,
    TB_QUALITY_UPSCALER_MODE_QUALITY,
    TB_QUALITY_UPSCALER_MODE_BALANCED,
    TB_QUALITY_UPSCALER_MODE_PERFORMANCE,
    TB_QUALITY_UPSCALER_MODE_ULTRA_PERFORMANCE,
    TB_QUALITY_UPSCALER_MODE_CUSTOM
};
enum
{
    TB_QUALITY_ANTI_ALIASING_OFF,
    TB_QUALITY_ANTI_ALIASING_TAA
};

enum
{
    TB_QUALITY_LIGHTING_RASTER,
    TB_QUALITY_LIGHTING_HYBRID,
    TB_QUALITY_LIGHTING_PATH_TRACING
};

/* The render scale of each upscaler mode before custom, as the vendors
 * name them: DLSS's and FSR's quality, balanced, performance and ultra
 * performance. */
static const float tb_quality_mode_scales[] = {1.0f, 2.0f / 3.0f, 0.58f, 0.5f, 1.0f / 3.0f};
/* The choice of `graphics.upscaler` that is the engine's own. */
#define TB_QUALITY_UPSCALER_NATIVE 1u
/* Pixels a side of each part of the sun's shadow map, and how far shadows
 * reach, at each level of `graphics.shadow_quality`. */
static const uint32_t tb_quality_shadow_sizes[] = {1024u, 1536u, 2048u, 4096u};
static const float tb_quality_shadow_distances[] = {40.0f, 70.0f, 100.0f, 150.0f};
/* Of point and spot lights: how many cast one, and the side of the texture they share. */
static const uint32_t tb_quality_light_shadows[] = {8u, 16u, 32u, TB_RENDERER_MAX_LIGHT_SHADOWS};
static const uint32_t tb_quality_light_shadow_sizes[] = {2048u, 2048u, 4096u, 4096u};
/* The lights of each level of `graphics.light_quality`, low to ultra. */
#define TB_QUALITY_LEVELS 4u
static const uint32_t tb_quality_lights[TB_QUALITY_LEVELS] = {16u, 64u, 256u,
                                                              TB_RENDERER_MAX_LIGHTS};

/* The places a ray of the screen's reflections looks, at each level of
 * `graphics.reflection_quality`. */
static const uint32_t tb_quality_reflection_steps[TB_QUALITY_LEVELS] = {0u, 12u, 24u, 48u};
/* The same of what is seen through, at each level of `graphics.water_quality`. */
static const uint32_t tb_quality_seen_through_steps[TB_QUALITY_LEVELS] = {0u, 12u, 24u, 48u};
/* The part of an effect's particles drawn at each level of `graphics.particle_quality`, and
 * the most texels a side of a texture at each of `graphics.texture_quality`; 0 for any. */
static const float tb_quality_particle_shares[TB_QUALITY_LEVELS] = {0.35f, 0.65f, 1.0f, 1.0f};
static const uint32_t tb_quality_texture_sides[TB_QUALITY_LEVELS] = {512u, 1024u, 4096u, 0u};
/* The least a decal is seen at, at each level of `graphics.decal_quality`; and the slices
 * the fog is cut in, at each level of `graphics.volumetric_quality`. */
static const float tb_quality_decal_pixels[TB_QUALITY_LEVELS] = {32.0f, 16.0f, 8.0f, 3.0f};
/* How many pixels a level of detail may be off by, at each level of
 * `graphics.geometry_quality`. */
static const float tb_quality_mesh_errors[TB_QUALITY_LEVELS] = {3.0f, 1.5f, 1.0f, 0.5f};
static const uint32_t tb_quality_fog_slices[TB_QUALITY_LEVELS] = {0u, 24u, 48u, 64u};
/* The places motion blur looks at along a pixel's way, at each choice of
 * `graphics.motion_blur`: off, low, medium and high. */
static const uint32_t tb_quality_motion_blur_samples[TB_QUALITY_LEVELS] = {0u, 8u, 12u, 24u};
/* The places depth of field looks at in a pixel's disc, at each level of
 * `graphics.shading_quality`. */
static const uint32_t tb_quality_lens_samples[TB_QUALITY_LEVELS] = {16u, 32u, 48u, 96u};
/* The directions of ambient occlusion, and the places each way along them, at each
 * level of `graphics.directional_occlusion_quality`. */
static const uint32_t tb_quality_occlusion_slices[TB_QUALITY_LEVELS] = {0u, 1u, 2u, 4u};
static const uint32_t tb_quality_occlusion_steps[TB_QUALITY_LEVELS] = {4u, 4u, 4u, 6u};

/* Whether a device that draws the full profile traces rays, and why not. */
static void tb_quality_check_rays(const tb_rhi_device_info *info,
                                  tb_renderer_capabilities *capabilities)
{
    capabilities->ray_tracing = capabilities->profile == TB_RENDERER_PROFILE_FULL &&
                                (info->features & TB_RHI_FEATURE_RAY_QUERY) != 0;
    if (!capabilities->ray_tracing)
    {
        (void)tb_fmt_buffer(
            capabilities->ray_tracing_reason, sizeof(capabilities->ray_tracing_reason), "%s",
            capabilities->reason[0] != '\0' ? capabilities->reason
                                            : "the device has no ray queries through this backend");
    }
}

static tb_renderer_capabilities tb_quality_raster_for(const tb_rhi_device_info *info,
                                                      tb_renderer_profile profile)
{
    tb_renderer_capabilities capabilities = TB_ZERO;
    const bool bindless = (info->features & TB_RHI_FEATURE_HEAP_INDICES) != 0;

    capabilities.profile = TB_RENDERER_PROFILE_FULL;
    capabilities.raster_lighting = bindless;
    capabilities.max_render_scale = TB_RENDERER_MAX_RENDER_SCALE;
    capabilities.temporal_aa = true;
    capabilities.max_lights = TB_RENDERER_MAX_LIGHTS;
    capabilities.reflections = true;
    capabilities.shadows = true;
    if (!bindless)
    {
        /* Without the raster lighting mode, meshes are drawn straight into
         * the swap chain, at its size, lit by one light. */
        capabilities.profile = TB_RENDERER_PROFILE_LOW;
        capabilities.max_render_scale = 1.0f;
        capabilities.temporal_aa = false;
        capabilities.max_lights = 1;
        capabilities.reflections = false;
        capabilities.shadows = false;
        (void)tb_fmt_buffer(capabilities.reason, sizeof(capabilities.reason),
                            "%s has no bindless resources, which the raster lighting mode needs",
                            info->adapter);
        return capabilities;
    }
    if (profile == TB_RENDERER_PROFILE_FULL ||
        (profile == TB_RENDERER_PROFILE_AUTOMATIC && !info->software))
    {
        return capabilities;
    }
    capabilities.profile = TB_RENDERER_PROFILE_LOW;
    capabilities.max_render_scale = TB_RENDERER_LOW_RENDER_SCALE;
    capabilities.temporal_aa = false;
    capabilities.max_lights = TB_RENDERER_LOW_LIGHTS;
    capabilities.reflections = false;
    capabilities.shadows = false;
    if (profile == TB_RENDERER_PROFILE_LOW)
    {
        (void)tb_fmt_buffer(capabilities.reason, sizeof(capabilities.reason),
                            "the low profile was asked for");
        return capabilities;
    }
    (void)tb_fmt_buffer(capabilities.reason, sizeof(capabilities.reason), "%s runs on the CPU",
                        info->adapter);
    return capabilities;
}

tb_renderer_capabilities tb_renderer_capabilities_for(const tb_rhi_device_info *info,
                                                      tb_renderer_profile profile)
{
    tb_renderer_capabilities capabilities = tb_quality_raster_for(info, profile);

    tb_quality_check_rays(info, &capabilities);
    capabilities.dynamic_resolution =
        (info->features & TB_RHI_FEATURE_TIMESTAMPS) != 0 && capabilities.raster_lighting;
    return capabilities;
}

tb_renderer_quality tb_renderer_quality_within(const tb_renderer_quality *asked,
                                               const tb_renderer_capabilities *capabilities)
{
    tb_renderer_quality quality = *asked;

    quality.render_scale = fminf(quality.render_scale, capabilities->max_render_scale);
    quality.target_frame_rate = capabilities->dynamic_resolution ? quality.target_frame_rate : 0.0f;
    quality.temporal_aa = quality.temporal_aa && capabilities->temporal_aa;
    quality.max_lights = quality.max_lights < capabilities->max_lights ? quality.max_lights
                                                                       : capabilities->max_lights;
    quality.reflections = quality.reflections && capabilities->reflections;
    quality.reflection_steps = quality.reflections ? quality.reflection_steps : 0u;
    quality.seen_through_steps = quality.reflections ? quality.seen_through_steps : 0u;
    quality.brightness = quality.brightness > 0.0f ? quality.brightness : 1.0f;
    quality.particle_share = quality.particle_share > 0.0f ? quality.particle_share : 1.0f;
    quality.shadow_size = capabilities->shadows ? quality.shadow_size : 0u;
    quality.light_shadows = capabilities->shadows ? quality.light_shadows : 0u;
    /* The low profile's devices could draw it, and not in time. */
    quality.occlusion_slices =
        capabilities->profile == TB_RENDERER_PROFILE_FULL ? quality.occlusion_slices : 0u;
    quality.fog_slices =
        capabilities->profile == TB_RENDERER_PROFILE_FULL ? quality.fog_slices : 0u;
    quality.bloom = quality.bloom && capabilities->profile == TB_RENDERER_PROFILE_FULL;
    quality.depth_of_field_samples =
        capabilities->profile == TB_RENDERER_PROFILE_FULL ? quality.depth_of_field_samples : 0u;
    quality.motion_blur_samples =
        capabilities->profile == TB_RENDERER_PROFILE_FULL ? quality.motion_blur_samples : 0u;
    quality.chromatic_aberration =
        quality.chromatic_aberration && capabilities->profile == TB_RENDERER_PROFILE_FULL;
    quality.ray_shadows = quality.ray_shadows && capabilities->ray_tracing;
    quality.ray_reflections = quality.ray_reflections && capabilities->ray_tracing;
    quality.ray_bounce = quality.ray_bounce && capabilities->ray_tracing;
    quality.path_tracing = quality.path_tracing && capabilities->ray_tracing;
    quality.ray_spacing = quality.ray_spacing == 0 ? 1u : quality.ray_spacing;
    return quality;
}

void tb_render_size_of(uint32_t width, uint32_t height, float scale, uint32_t largest,
                       uint32_t *render_width, uint32_t *render_height)
{
    const float across = roundf((float)width * scale);
    const float down = roundf((float)height * scale);

    *render_width = across < 1.0f ? 1u : (uint32_t)fminf(across, (float)largest);
    *render_height = down < 1.0f ? 1u : (uint32_t)fminf(down, (float)largest);
}

static void tb_quality_check(const tb_renderer_quality *quality)
{
    TB_ASSERT(quality != NULL);
    TB_ASSERT_MSG(quality->render_scale >= TB_RENDERER_MIN_RENDER_SCALE &&
                      quality->render_scale <= TB_RENDERER_MAX_RENDER_SCALE,
                  "a render scale from 0.25 to 2");
    TB_ASSERT_MSG(quality->target_frame_rate >= 0.0f, "a frame rate to hold, or 0");
    TB_ASSERT_MSG(quality->target_frame_rate <= 0.0f ||
                      quality->lowest_render_scale >= TB_RENDERER_MIN_RENDER_SCALE,
                  "a lowest render scale of 0.25 or more");
    TB_ASSERT_MSG(quality->sharpening >= 0.0f && quality->sharpening <= 1.0f,
                  "sharpening from 0 to 1");
    TB_ASSERT_MSG(quality->depth_of_field_samples <= TB_RENDERER_MAX_DEPTH_OF_FIELD_SAMPLES,
                  "depth of field of at most TB_RENDERER_MAX_DEPTH_OF_FIELD_SAMPLES places");
    TB_ASSERT_MSG(quality->motion_blur_samples <= TB_RENDERER_MAX_MOTION_BLUR_SAMPLES,
                  "motion blur of at most TB_RENDERER_MAX_MOTION_BLUR_SAMPLES places");
    TB_ASSERT_MSG(quality->film_grain >= 0.0f && quality->film_grain <= 1.0f,
                  "film grain from 0 to 1");
    TB_ASSERT_MSG(quality->max_lights >= 1, "at least one light");
    TB_ASSERT_MSG(quality->shadow_size <= TB_RENDERER_MAX_SHADOW_SIZE,
                  "shadows of at most TB_RENDERER_MAX_SHADOW_SIZE pixels a side");
    TB_ASSERT_MSG(quality->shadow_size == 0 || quality->shadow_distance >= 1.0f,
                  "shadows that reach a meter or more");
    TB_ASSERT_MSG(quality->light_shadows <= TB_RENDERER_MAX_LIGHT_SHADOWS,
                  "at most TB_RENDERER_MAX_LIGHT_SHADOWS shadows of lights");
    TB_ASSERT_MSG(quality->light_shadows == 0 ||
                      (quality->light_shadow_size >= TB_RENDERER_MIN_LIGHT_SHADOW_SIZE &&
                       quality->light_shadow_size <= TB_RENDERER_MAX_LIGHT_SHADOW_SIZE &&
                       (quality->light_shadow_size & (quality->light_shadow_size - 1u)) == 0),
                  "shadows of lights in a texture of a power of two, from 1024 to 8192");
    TB_ASSERT_MSG(quality->reflection_steps <= TB_RENDERER_MAX_REFLECTION_STEPS,
                  "reflections of at most TB_RENDERER_MAX_REFLECTION_STEPS steps");
    TB_ASSERT_MSG(quality->seen_through_steps <= TB_RENDERER_MAX_REFLECTION_STEPS,
                  "reflections of at most TB_RENDERER_MAX_REFLECTION_STEPS steps in what is "
                  "seen through");
    TB_ASSERT_MSG(quality->brightness <= 0.0f ||
                      (quality->brightness >= 0.5f && quality->brightness <= 2.0f),
                  "a brightness from 0.5 to 2, or 0");
    TB_ASSERT_MSG(quality->color_vision < TB_COLOR_VISION_COUNT, "a color vision there is");
    TB_ASSERT_MSG(quality->color_vision_strength >= 0.0f && quality->color_vision_strength <= 1.0f,
                  "a correction of colors from 0 to 1");
    TB_ASSERT_MSG(quality->particle_share >= 0.0f && quality->particle_share <= 1.0f,
                  "a part of the particles, from 0 to 1");
    TB_ASSERT_MSG(quality->fog_slices <= TB_RENDERER_MAX_FOG_SLICES,
                  "fog of at most TB_RENDERER_MAX_FOG_SLICES slices");
    TB_ASSERT_MSG(quality->decal_pixels >= 0.0f, "decals of 0 pixels or more");
    TB_ASSERT_MSG(quality->mesh_error >= 0.0f, "levels of detail off by 0 pixels or more");
    TB_ASSERT_MSG(quality->occlusion_slices <= TB_RENDERER_MAX_OCCLUSION_SLICES,
                  "ambient occlusion of at most TB_RENDERER_MAX_OCCLUSION_SLICES directions");
    TB_ASSERT_MSG(quality->occlusion_slices == 0 ||
                      (quality->occlusion_steps >= 1 &&
                       quality->occlusion_steps <= TB_RENDERER_MAX_OCCLUSION_STEPS &&
                       quality->occlusion_radius > 0.0f),
                  "ambient occlusion of a step or more, over a radius");
    TB_ASSERT_MSG(quality->ray_spacing <= 2, "a ray for a pixel, or for two a side");
}

void tb_renderer_set_quality(tb_renderer *renderer, const tb_renderer_quality *quality)
{
    TB_ASSERT(renderer != NULL);
    tb_quality_check(quality);
    renderer->quality_asked = *quality;
}

void tb_renderer_quality_of(const tb_renderer *renderer, tb_renderer_quality *quality)
{
    TB_ASSERT(renderer != NULL && quality != NULL);
    *quality = tb_renderer_quality_within(&renderer->quality_asked, &renderer->capabilities);
}

void tb_renderer_capabilities_of(const tb_renderer *renderer,
                                 tb_renderer_capabilities *capabilities)
{
    TB_ASSERT(renderer != NULL && capabilities != NULL);
    *capabilities = renderer->capabilities;
}

void tb_renderer_render_size(const tb_renderer *renderer, uint32_t *width, uint32_t *height)
{
    TB_ASSERT(renderer != NULL && width != NULL && height != NULL);
    *width = renderer->render_width;
    *height = renderer->render_height;
}

/* The scale to draw at: the quality's, or under it while that holds the frame
 * rate the quality asks for. */
static float tb_quality_scale(tb_renderer *renderer)
{
    const tb_renderer_quality *const quality = &renderer->quality;

    if (quality->target_frame_rate <= 0.0f)
    {
        renderer->resolution = TB_LITERAL(tb_resolution_pacer){0};
        return quality->render_scale;
    }
    return tb_resolution_pacer_frame(
        &renderer->resolution, fminf(quality->lowest_render_scale, quality->render_scale),
        quality->render_scale, 1.0 / (double)quality->target_frame_rate,
        tb_render_graph_gpu_seconds(renderer->graph));
}

void tb_renderer_quality_begin_frame(tb_renderer *renderer)
{
    const uint32_t last_width = renderer->render_width;
    const uint32_t last_height = renderer->render_height;
    const bool was_temporal = renderer->quality.temporal_aa;
    const bool was_upscaling = renderer->upscaling;
    const bool was_reconstructing = renderer->reconstructing;

    if (renderer->quality_asked.ray_shadows || renderer->quality_asked.ray_reflections ||
        renderer->quality_asked.ray_bounce)
    {
        (void)tb_renderer_rays_ready(renderer); /* the capabilities say whether */
    }
    renderer->quality =
        tb_renderer_quality_within(&renderer->quality_asked, &renderer->capabilities);
    tb_render_size_of(renderer->scene_rect.width, renderer->scene_rect.height,
                      tb_quality_scale(renderer), renderer->info.max_texture_size,
                      &renderer->render_width, &renderer->render_height);
    if (!renderer->deferred)
    {
        /* coverage-off: only a device without bindless resources draws this way,
         * and no backend that tests run on lacks them */
        renderer->render_width = renderer->scene_rect.width;
        renderer->render_height = renderer->scene_rect.height;
        /* coverage-on */
    }
    if (tb_renderer_upscaler_begin_frame(renderer))
    {
        renderer->quality.temporal_aa = true;
        renderer->resolution = TB_LITERAL(tb_resolution_pacer){0};
    }
    /* A history of a viewport of another size, of frames drawn another way, or
     * seen through another kind of projection does not follow from this frame.
     * The engine's own is of the output's size whatever the scene is drawn at,
     * and goes on; a vendor's may not. */
    if (!was_temporal || was_upscaling != renderer->upscaling ||
        was_reconstructing != renderer->reconstructing ||
        (renderer->upscaling &&
         (renderer->render_width != last_width || renderer->render_height != last_height)) ||
        renderer->scene_rect.width != renderer->history_width ||
        renderer->scene_rect.height != renderer->history_height ||
        renderer->camera.projection != renderer->previous_projection)
    {
        renderer->history_valid = false;
    }
}

void tb_renderer_quality_from_settings(const tb_engine_settings *engine,
                                       tb_renderer_quality *quality)
{
    size_t mode = 0;
    size_t lights = 0;
    size_t reflections = 0;
    size_t shadows = 0;
    size_t occlusion = 0;
    size_t volumetrics = 0;
    size_t blur = 0;
    size_t shading = 0;
    size_t decals = 0;
    size_t geometry = 0;
    size_t textures = 0;
    size_t particles = 0;
    size_t water = 0;
    size_t upscaler = 0;
    size_t lighting = 0;
    bool taa = false;

    TB_ASSERT(engine != NULL && quality != NULL);
    mode = tb_setting_choice(engine->graphics.upscaler_mode);
    upscaler = tb_setting_choice(engine->graphics.upscaler);
    lighting = tb_setting_choice(engine->graphics.lighting);
    lights = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_LIGHTS]);
    reflections = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_REFLECTIONS]);
    shadows = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_SHADOWS]);
    occlusion = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_DIRECTIONAL_OCCLUSION]);
    decals = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_DECALS]);
    geometry = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_GEOMETRY]);
    volumetrics = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_VOLUMETRICS]);
    shading = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_SHADING]);
    textures = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_TEXTURES]);
    particles = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_PARTICLES]);
    water = tb_setting_choice(engine->graphics.quality[TB_QUALITY_GROUP_WATER]);
    blur = tb_setting_choice(engine->graphics.motion_blur);
    taa = tb_setting_choice(engine->graphics.anti_aliasing) == TB_QUALITY_ANTI_ALIASING_TAA;
    *quality = TB_LITERAL(tb_renderer_quality) TB_RENDERER_QUALITY_INIT;
    quality->render_scale = mode < TB_QUALITY_UPSCALER_MODE_CUSTOM
                                ? tb_quality_mode_scales[mode]
                                : (float)tb_setting_number(engine->graphics.render_scale);
    quality->target_frame_rate = (float)tb_setting_integer(engine->graphics.dynamic_resolution);
    quality->lowest_render_scale = (float)tb_setting_number(engine->graphics.lowest_render_scale);
    /* The engine's own upscaler is its temporal anti-aliasing, as Unreal's
     * TAAU is; `graphics.anti_aliasing` says how edges are smoothed when
     * nothing upscales. A vendor's has modes and no scale of a player's
     * own, and the engine's stands in for one that cannot run. */
    quality->temporal_aa = quality->render_scale < 1.0f || quality->target_frame_rate > 0.0f || taa;
    quality->sharpening = (float)tb_setting_number(engine->graphics.sharpening);
    quality->brightness = (float)tb_setting_number(engine->display.brightness);
    quality->color_vision =
        (tb_color_vision)tb_setting_choice(engine->accessibility.color_blind_mode);
    quality->color_vision_strength =
        (float)tb_setting_number(engine->accessibility.color_blind_strength);
    quality->reduce_flashing = tb_setting_boolean(engine->accessibility.reduce_flashing);
    if (textures < TB_QUALITY_LEVELS)
    {
        quality->texture_side = tb_quality_texture_sides[textures];
    }
    if (particles < TB_QUALITY_LEVELS)
    {
        quality->particle_share = tb_quality_particle_shares[particles];
    }
    if (water < TB_QUALITY_LEVELS)
    {
        quality->seen_through_steps = tb_quality_seen_through_steps[water];
    }
    quality->bloom = tb_setting_boolean(engine->graphics.bloom);
    if (shading < TB_QUALITY_LEVELS)
    {
        quality->depth_of_field_samples = tb_setting_boolean(engine->graphics.depth_of_field)
                                              ? tb_quality_lens_samples[shading]
                                              : 0u;
    }
    if (blur < TB_QUALITY_LEVELS)
    {
        quality->motion_blur_samples = tb_quality_motion_blur_samples[blur];
    }
    quality->chromatic_aberration = tb_setting_boolean(engine->graphics.chromatic_aberration);
    quality->film_grain = (float)tb_setting_number(engine->graphics.film_grain);
    quality->ray_reconstruction = tb_setting_boolean(engine->graphics.ray_reconstruction);
    if (upscaler != TB_QUALITY_UPSCALER_NATIVE && mode < TB_QUALITY_UPSCALER_MODE_CUSTOM)
    {
        quality->upscaler = tb_setting_choice_name(engine->graphics.upscaler, upscaler);
        quality->upscaler_mode = (tb_upscaler_mode)mode;
    }
    quality->max_lights =
        lights < TB_QUALITY_LEVELS ? tb_quality_lights[lights] : TB_RENDERER_MAX_LIGHTS;
    quality->reflections = reflections != (size_t)TB_GRAPHICS_QUALITY_LOW;
    if (shadows < TB_QUALITY_LEVELS)
    {
        quality->shadow_size = tb_quality_shadow_sizes[shadows];
        quality->shadow_distance = tb_quality_shadow_distances[shadows];
        quality->light_shadows = tb_quality_light_shadows[shadows];
        quality->light_shadow_size = tb_quality_light_shadow_sizes[shadows];
    }
    if (reflections < TB_QUALITY_LEVELS)
    {
        quality->reflection_steps = tb_quality_reflection_steps[reflections];
    }
    if (occlusion < TB_QUALITY_LEVELS)
    {
        quality->occlusion_slices = tb_quality_occlusion_slices[occlusion];
        quality->occlusion_steps = tb_quality_occlusion_steps[occlusion];
    }
    if (decals < TB_QUALITY_LEVELS)
    {
        quality->decal_pixels = tb_quality_decal_pixels[decals];
    }
    if (geometry < TB_QUALITY_LEVELS)
    {
        quality->mesh_error = tb_quality_mesh_errors[geometry];
    }
    if (volumetrics < TB_QUALITY_LEVELS)
    {
        quality->fog_slices = tb_quality_fog_slices[volumetrics];
    }
    if (!tb_setting_boolean(engine->graphics.shadows))
    {
        quality->shadow_size = 0;
        quality->light_shadows = 0;
    }
    quality->ray_spacing = (uint32_t)tb_setting_integer(engine->graphics.ray_spacing);
    if (lighting != TB_QUALITY_LIGHTING_RASTER)
    {
        /* Path tracing is every effect; the hybrid mode's are chosen. */
        const bool paths = lighting == TB_QUALITY_LIGHTING_PATH_TRACING;
        quality->path_tracing = paths;
        quality->ray_shadows = quality->shadow_size > 0 &&
                               (paths || tb_setting_boolean(engine->graphics.ray_traced_shadows));
        quality->ray_reflections =
            paths || tb_setting_boolean(engine->graphics.ray_traced_reflections);
        quality->ray_bounce = paths || tb_setting_boolean(engine->graphics.ray_traced_bounce);
    }
}
