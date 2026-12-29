/* The courtyard's scene: the camera that tours the yard or is dragged round
 * it, the options applied to the renderer each frame, and the keys. */
#include "courtyard.h"

#include "badger/fog.h"
#include "badger/graphics_presets.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/picture.h"
#include "badger/viewport.h"

#include <math.h>

/* What the camera turns around, and how far from it. */
#define COURTYARD_TARGET_HEIGHT 1.3f
#define COURTYARD_DISTANCE 11.5f
#define COURTYARD_NEAREST 2.0f
#define COURTYARD_FARTHEST 30.0f
/* Radians a unit of the mouse's motion turns the camera. */
#define COURTYARD_TURN 0.005f
/* The camera's lowest and highest pitch, in radians. */
#define COURTYARD_LOWEST 0.02f
#define COURTYARD_HIGHEST 1.45f
/* The tour: how far it swings each way, and seconds to swing over and back. */
#define COURTYARD_SWING 0.62f
#define COURTYARD_SWING_SECONDS 36.0
/* Stops brighter than a middle gray that the exposure is found for. */
#define COURTYARD_EXPOSURE_STOPS 0.5f
/* How wide the lens is open, in millimeters: as one of 135 mm is at f/2. */
#define COURTYARD_APERTURE 68.0f

const courtyard_preset courtyard_presets[COURTYARD_PRESET_COUNT] = {
    {"Native", COURTYARD_HIGH, COURTYARD_OFF, COURTYARD_OFF, COURTYARD_OFF},
    {"Low", COURTYARD_LOW, COURTYARD_LOW, COURTYARD_LOW, COURTYARD_LOW},
    {"Medium", COURTYARD_MEDIUM, COURTYARD_MEDIUM, COURTYARD_MEDIUM, COURTYARD_MEDIUM},
    {"High", COURTYARD_HIGH, COURTYARD_HIGH, COURTYARD_HIGH, COURTYARD_HIGH},
    {"Ultra", COURTYARD_ULTRA, COURTYARD_ULTRA, COURTYARD_OFF, COURTYARD_ULTRA},
};

typedef struct courtyard_scene
{
    courtyard_options options;
    courtyard_level ray_level;  /* what ray tracing is turned back on at */
    courtyard_level dlss_level; /* and DLSS */
    courtyard_world *world;
    courtyard_panel *panel;
    courtyard_measure *measure; /* NULL but while it runs */
    courtyard_options other;    /* what C compares with */
    courtyard_sky sky;          /* the one set */
    tb_camera camera;
    float yaw;
    float pitch;
    float distance;
    double tour_seconds;
    double seconds; /* of what moves */
    double mouse_x;
    double mouse_y;
    bool dragging;
    bool panel_shown;
} courtyard_scene;

float courtyard_render_scale(courtyard_level level)
{
    static const float scales[COURTYARD_LEVEL_COUNT] = {1.0f, 0.5f, 0.59f, 0.667f, 1.0f};
    return scales[level];
}

static bool courtyard_create(tb_host_context *context, void **state)
{
    courtyard_scene *const scene = tb_calloc(1, sizeof(*scene));
    const tb_engine_settings *const engine = tb_host_context_engine_settings(context);
    tb_rhi_device_info info = {0};

    *state = scene;
    tb_rhi_device_info_of(tb_renderer_device(tb_host_context_renderer(context)), &info);
    const bool has_preset = tb_graphics_preset_for_device(&info) != TB_GRAPHICS_PRESET_COUNT;
    scene->options =
        (courtyard_options){.shadows = COURTYARD_HIGH,
                            .ray_tracing = COURTYARD_HIGH,
                            .upscaling = COURTYARD_HIGH,
                            .dlss = COURTYARD_HIGH,
                            .reconstruction = true,
                            .occlusion = true,
                            .screen_reflections = true,
                            .exposure = true,
                            .film = true,
                            .mist = true,
                            .fire = true,
                            .marks = true,
                            .lens = true,
                            .generation = tb_renderer_frame_generation_from_settings(engine),
                            .latency = tb_renderer_latency_from_settings(engine),
                            .hdr = tb_setting_boolean(engine->display.hdr),
                            .sky = COURTYARD_SKY_DAY,
                            .output_4k = !info.software && !has_preset,
                            .by_settings = has_preset,
                            .moving = true,
                            .tour = true};
    scene->other = scene->options;
    scene->other.shadows = courtyard_presets[0].shadows;
    scene->other.ray_tracing = courtyard_presets[0].ray_tracing;
    scene->other.upscaling = courtyard_presets[0].upscaling;
    scene->other.dlss = courtyard_presets[0].dlss;
    scene->ray_level = scene->options.ray_tracing;
    scene->dlss_level = scene->options.dlss;
    scene->sky = COURTYARD_SKY_COUNT;
    scene->camera = tb_camera_perspective(tb_radians(50.0f));
    scene->pitch = 0.2f;
    scene->distance = COURTYARD_DISTANCE;
    scene->panel_shown = !tb_host_context_launch(context)->card;
    scene->world = courtyard_world_create(context);
    if (scene->world == NULL)
    {
        return false;
    }
    scene->panel = courtyard_panel_create(context, &scene->options);
    return scene->panel != NULL;
}

static void courtyard_destroy(tb_host_context *context, void *state)
{
    courtyard_scene *const scene = state;

    if (scene == NULL)
    {
        return;
    }
    if (scene->measure != NULL)
    {
        courtyard_measure_stop(scene->measure, &scene->options);
    }
    courtyard_panel_destroy(context, scene->panel);
    courtyard_world_destroy(scene->world);
    tb_renderer_set_exposure(tb_host_context_renderer(context), NULL);
    tb_renderer_set_picture(tb_host_context_renderer(context), NULL);
    tb_renderer_set_fog(tb_host_context_renderer(context), NULL);
    tb_free(scene);
}

static void courtyard_enter(tb_host_context *context, void *state)
{
    (void)state;
    tb_host_context_set_clear(context, (tb_vec4){0.02f, 0.02f, 0.03f, 1.0f});
}

/* Where the camera is: on its tour, or where the mouse left it. */
static void courtyard_place_camera(courtyard_scene *scene, double seconds)
{
    const tb_vec3 target = {0.0f, COURTYARD_TARGET_HEIGHT, -1.0f};
    tb_vec3 away = {0};

    if (scene->options.tour)
    {
        const double turn = scene->tour_seconds * 2.0 * (double)TB_PI / COURTYARD_SWING_SECONDS;
        scene->tour_seconds += seconds;
        scene->yaw = COURTYARD_SWING * (float)sin(turn);
        scene->pitch = 0.2f + 0.09f * (float)sin(turn * 2.0);
        scene->distance = COURTYARD_DISTANCE - 2.0f * (float)(0.5 - 0.5 * cos(turn));
    }
    away = (tb_vec3){sinf(scene->yaw) * cosf(scene->pitch), sinf(scene->pitch),
                     cosf(scene->yaw) * cosf(scene->pitch)};
    (void)tb_camera_look_at(&scene->camera,
                            tb_vec3_add(target, tb_vec3_scale(away, scene->distance)), target);
}

/* Give the renderer what the options ask for, over what the host gave it of
 * the player's settings this frame: the host gives it those again as soon
 * as the scene ends. */
static void courtyard_apply(tb_host_context *context, const courtyard_scene *scene)
{
    static const uint32_t sizes[COURTYARD_LEVEL_COUNT] = {0, 1024, 2048, 3072, 4096};
    static const uint32_t lights[COURTYARD_LEVEL_COUNT] = {0, 8, 16, 32,
                                                           TB_RENDERER_MAX_LIGHT_SHADOWS};
    static const tb_upscaler_mode modes[COURTYARD_LEVEL_COUNT] = {
        [COURTYARD_LOW] = TB_UPSCALER_MODE_PERFORMANCE,
        [COURTYARD_MEDIUM] = TB_UPSCALER_MODE_BALANCED,
        [COURTYARD_HIGH] = TB_UPSCALER_MODE_QUALITY,
        [COURTYARD_ULTRA] = TB_UPSCALER_MODE_NATIVE};
    tb_renderer *const renderer = tb_host_context_renderer(context);
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    tb_renderer_hdr_output hdr = {0};
    tb_picture picture = TB_PICTURE_INIT;
    const tb_picture film = TB_PICTURE_FILM_INIT;
    const tb_fog mist = TB_FOG_MIST_INIT;
    tb_renderer_exposure exposure = TB_RENDERER_EXPOSURE_INIT;

    quality.render_scale = courtyard_render_scale(scene->options.upscaling);
    quality.target_frame_rate = (float)tb_setting_integer(
        tb_host_context_engine_settings(context)->graphics.dynamic_resolution);
    quality.lowest_render_scale = (float)tb_setting_number(
        tb_host_context_engine_settings(context)->graphics.lowest_render_scale);
    quality.sharpening =
        (float)tb_setting_number(tb_host_context_engine_settings(context)->graphics.sharpening);
    if (scene->options.dlss != COURTYARD_OFF)
    {
        quality.upscaler = tb_upscaler_dlss()->name;
        quality.upscaler_mode = modes[scene->options.dlss];
    }
    quality.shadow_size = sizes[scene->options.shadows];
    quality.shadow_distance = 45.0f;
    quality.light_shadows = lights[scene->options.shadows];
    quality.occlusion_slices = scene->options.occlusion ? quality.occlusion_slices : 0u;
    quality.reflection_steps = scene->options.screen_reflections ? quality.reflection_steps : 0u;
    quality.ray_shadows = scene->options.ray_tracing >= COURTYARD_LOW;
    quality.ray_reflections = scene->options.ray_tracing >= COURTYARD_MEDIUM;
    quality.ray_bounce = scene->options.ray_tracing >= COURTYARD_HIGH;
    quality.ray_reconstruction = scene->options.reconstruction;
    quality.path_tracing = scene->options.ray_tracing >= COURTYARD_ULTRA;
    if (scene->options.by_settings)
    {
        tb_renderer_quality_from_settings(tb_host_context_engine_settings(context), &quality);
    }
    tb_renderer_set_quality(renderer, &quality);
    tb_renderer_set_frame_generation(renderer, scene->options.generation);
    tb_renderer_set_latency(renderer, scene->options.latency);
    tb_renderer_hdr_output_from_settings(tb_host_context_engine_settings(context), &hdr);
    hdr.enabled = scene->options.hdr;
    tb_renderer_set_hdr_output(renderer, &hdr);
    exposure.automatic = scene->options.exposure;
    /* What stands here is white for the most part, not gray. */
    exposure.stops = scene->options.exposure ? COURTYARD_EXPOSURE_STOPS : 0.0f;
    tb_renderer_set_exposure(renderer, &exposure);
    if (scene->options.film)
    {
        picture = film;
    }
    if (scene->options.lens)
    {
        /* On what stands in the middle, by a long lens, wide open. */
        picture.aperture = COURTYARD_APERTURE;
        picture.focus = scene->distance;
    }
    tb_renderer_set_picture(renderer, &picture);
    tb_renderer_set_fog(renderer, scene->options.mist ? &mist : NULL);
    if (scene->options.output_4k)
    {
        policy.design_width = COURTYARD_WIDTH;
        policy.design_height = COURTYARD_HEIGHT;
        policy.aspect = TB_VIEWPORT_ASPECT_KEEP;
        policy.render_mode = TB_VIEWPORT_RENDER_VIEWPORT;
        policy.bar_color = (tb_vec4){0.0f, 0.0f, 0.0f, 1.0f};
        tb_renderer_set_viewport_policy(renderer, &policy, 0.0f);
    }
}

/* Start, go on with or end the measurement, as the options ask. */
static void courtyard_measure_frame(tb_host_context *context, courtyard_scene *scene)
{
    double seconds = 0.0;

    if (scene->options.measuring && scene->measure == NULL)
    {
        scene->measure = courtyard_measure_start(context, &scene->options);
    }
    if (scene->measure == NULL)
    {
        return;
    }
    if (scene->options.measuring &&
        courtyard_measure_update(context, scene->measure, &scene->options, &seconds))
    {
        scene->seconds = seconds;
        scene->tour_seconds = seconds;
        courtyard_panel_refresh(scene->panel);
        courtyard_panel_say(scene->panel, courtyard_measure_text(scene->measure));
        return;
    }
    courtyard_measure_stop(scene->measure, &scene->options);
    scene->measure = NULL;
    courtyard_panel_refresh(scene->panel);
}

static void courtyard_update(tb_host_context *context, void *state, const tb_host_time *time)
{
    courtyard_scene *const scene = state;
    double seconds = time->paused ? 0.0 : time->frame_seconds;

    courtyard_measure_frame(context, scene);
    seconds = scene->measure != NULL ? 0.0 : seconds; /* the measurement's own */
    if (scene->options.sky != scene->sky)
    {
        scene->sky = scene->options.sky;
        courtyard_world_set_sky(scene->world, scene->sky);
    }
    if (scene->options.moving)
    {
        scene->seconds += seconds;
    }
    courtyard_place_camera(scene, seconds);
    courtyard_world_place_lights(scene->world, scene->seconds, &scene->options);
    courtyard_apply(context, scene);
    tb_host_context_set_camera(context, &scene->camera);
}

static void courtyard_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    courtyard_scene *const scene = state;

    courtyard_world_draw(scene->world, scene->seconds, &scene->options);
    courtyard_panel_draw(context, scene->panel, time,
                         scene->panel_shown && (scene->measure == NULL ||
                                                courtyard_measure_shows_panel(scene->measure)));
}

/* Change the option a key stands for; false for a key that stands for none. */
static bool courtyard_change_option(courtyard_options *options, tb_key key)
{
    if (key == TB_KEY_T)
    {
        options->tour = !options->tour;
    }
    else if (key == TB_KEY_SPACE)
    {
        options->moving = !options->moving;
    }
    else if (key == TB_KEY_F)
    {
        options->fair = !options->fair;
    }
    else if (key == TB_KEY_V)
    {
        options->by_settings = !options->by_settings;
    }
    else if (key == TB_KEY_K)
    {
        options->sky = (courtyard_sky)((options->sky + 1) % COURTYARD_SKY_COUNT);
    }
    else if (key == TB_KEY_N)
    {
        options->reconstruction = !options->reconstruction;
    }
    else if (key == TB_KEY_A)
    {
        options->occlusion = !options->occlusion;
    }
    else if (key == TB_KEY_E)
    {
        options->screen_reflections = !options->screen_reflections;
    }
    else if (key == TB_KEY_X)
    {
        options->exposure = !options->exposure;
    }
    else if (key == TB_KEY_B)
    {
        options->film = !options->film;
    }
    else if (key == TB_KEY_J)
    {
        options->mist = !options->mist;
    }
    else if (key == TB_KEY_I)
    {
        options->fire = !options->fire;
    }
    else if (key == TB_KEY_Q)
    {
        options->lens = !options->lens;
    }
    else if (key == TB_KEY_Z)
    {
        options->marks = !options->marks;
    }
    else if (key == TB_KEY_O)
    {
        options->hdr = !options->hdr;
    }
    else if (key == TB_KEY_L)
    {
        options->latency = (tb_latency_mode)((options->latency + 1) % (TB_LATENCY_BOOST + 1));
    }
    else if (key == TB_KEY_G)
    {
        options->generation = options->generation == TB_FRAME_GENERATION_OFF
                                  ? TB_FRAME_GENERATION_2X
                                  : TB_FRAME_GENERATION_OFF;
    }
    else if (key == TB_KEY_S)
    {
        options->shadows = (courtyard_level)((options->shadows + 1) % COURTYARD_LEVEL_COUNT);
    }
    else if (key == TB_KEY_U)
    {
        options->upscaling = (courtyard_level)((options->upscaling + 1) % COURTYARD_LEVEL_COUNT);
    }
    else
    {
        return false;
    }
    return true;
}

/* Turn a feature off, or on again at the level it had, which `kept` keeps;
 * or take the next level, of those up to `highest`. */
static void courtyard_change_level(courtyard_level *level, courtyard_level *kept,
                                   courtyard_level highest, bool next)
{
    if (*level != COURTYARD_OFF)
    {
        *kept = *level;
    }
    if (next)
    {
        *kept = (courtyard_level)(*kept % highest + 1);
        *level = *kept;
        return;
    }
    *level = *level == COURTYARD_OFF ? *kept : COURTYARD_OFF;
}

/* Draw with the levels kept aside, and keep these. */
static void courtyard_compare(courtyard_scene *scene)
{
    const courtyard_options shown = scene->options;

    scene->options.shadows = scene->other.shadows;
    scene->options.ray_tracing = scene->other.ray_tracing;
    scene->options.upscaling = scene->other.upscaling;
    scene->options.dlss = scene->other.dlss;
    scene->options.reconstruction = scene->other.reconstruction;
    scene->other = shown;
    courtyard_panel_refresh(scene->panel);
}

static bool courtyard_key(courtyard_scene *scene, tb_key key, bool shift)
{
    if (key == TB_KEY_M)
    {
        scene->options.measuring = !scene->options.measuring;
        return true;
    }
    if (scene->measure != NULL)
    {
        return false; /* it chooses the options */
    }
    if (key == TB_KEY_C)
    {
        courtyard_compare(scene);
        return true;
    }
    if (key == TB_KEY_D)
    {
        courtyard_change_level(&scene->options.dlss, &scene->dlss_level, COURTYARD_ULTRA, shift);
        courtyard_panel_refresh(scene->panel);
        return true;
    }
    if (key == TB_KEY_R)
    {
        courtyard_change_level(&scene->options.ray_tracing, &scene->ray_level, COURTYARD_ULTRA,
                               shift);
        courtyard_panel_refresh(scene->panel);
        return true;
    }
    if (key == TB_KEY_P)
    {
        courtyard_panel_next_preset(scene->panel);
        return true;
    }
    if (key == TB_KEY_H)
    {
        scene->panel_shown = !scene->panel_shown;
        return true;
    }
    if (!courtyard_change_option(&scene->options, key))
    {
        return false;
    }
    courtyard_panel_refresh(scene->panel);
    return true;
}

/* Turn the camera by a drag, and bring it nearer by the wheel; either ends
 * the tour where it is. */
static bool courtyard_drag(courtyard_scene *scene, const tb_window_event *event)
{
    if (event->type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN)
    {
        scene->dragging = true;
        scene->mouse_x = event->x;
        scene->mouse_y = event->y;
        return true;
    }
    if (event->type == TB_WINDOW_EVENT_MOUSE_BUTTON_UP || event->type == TB_WINDOW_EVENT_FOCUS_LOST)
    {
        scene->dragging = false;
        return false;
    }
    if (event->type == TB_WINDOW_EVENT_MOUSE_MOVED && scene->dragging)
    {
        const float across = (float)(event->x - scene->mouse_x);
        const float down = (float)(event->y - scene->mouse_y);
        scene->mouse_x = event->x;
        scene->mouse_y = event->y;
        scene->yaw -= across * COURTYARD_TURN;
        scene->pitch =
            fminf(fmaxf(scene->pitch + down * COURTYARD_TURN, COURTYARD_LOWEST), COURTYARD_HIGHEST);
    }
    else if (event->type == TB_WINDOW_EVENT_MOUSE_WHEEL)
    {
        scene->distance =
            fminf(fmaxf(scene->distance * powf(0.9f, (float)event->delta_y), COURTYARD_NEAREST),
                  COURTYARD_FARTHEST);
    }
    else
    {
        return false;
    }
    if (scene->options.tour)
    {
        scene->options.tour = false;
        courtyard_panel_refresh(scene->panel);
    }
    return true;
}

static bool courtyard_event(tb_host_context *context, void *state, const tb_window_event *event)
{
    courtyard_scene *const scene = state;

    (void)context;
    if (event->type == TB_WINDOW_EVENT_KEY_DOWN && !event->repeat &&
        courtyard_key(scene, event->key, (event->modifiers & TB_MODIFIER_SHIFT) != 0))
    {
        return true;
    }
    if (scene->panel_shown && courtyard_panel_event(scene->panel, event))
    {
        return true;
    }
    if (scene->measure != NULL)
    {
        return false;
    }
    return courtyard_drag(scene, event);
}

const tb_host_scene demo_scene_courtyard = {.create = courtyard_create,
                                            .enter = courtyard_enter,
                                            .update = courtyard_update,
                                            .draw = courtyard_draw,
                                            .event = courtyard_event,
                                            .destroy = courtyard_destroy};
