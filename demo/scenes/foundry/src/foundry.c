/* The foundry's scene: someone who walks through it, or the camera on its own way, and what
 * the renderer is told of the place's air and light. How it is drawn is the player's
 * settings', as in a game. */
#include "foundry.h"
#include "foundry_map.h"

#include "badger/first_person.h"
#include "badger/fog.h"
#include "badger/light.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/picture.h"
#include "badger/renderer.h"
#include "badger/sky.h"

#include <math.h>

/* Meters a second. */
#define WALK_SPEED 4.5f
#define RUN_FACTOR 1.7f
/* How fast the eyes follow the feet up a step, a second. */
#define EYES_FOLLOW 12.0f
/* Seconds into its way that the camera begins: beside the lava, before a lit passage. */
#define TOUR_BEGINS 70.25

typedef struct foundry_scene
{
    foundry_world *world;
    tb_camera camera;
    foundry_walker walker;
    tb_first_person view;
    float height; /* of the eyes, which follow the feet */
    bool touring; /* the camera goes its own way */
    bool forward;
    bool back;
    bool left;
    bool right;
    bool running;
    double tour_seconds;
    double seconds;
} foundry_scene;

static bool foundry_create(tb_host_context *context, void **state)
{
    foundry_scene *const scene = (foundry_scene *)tb_calloc(1, sizeof(*scene));
    float yaw = 0.0f;

    *state = scene;
    scene->walker = foundry_start(&yaw);
    scene->height = scene->walker.feet.y + FOUNDRY_EYES;
    scene->view = tb_first_person_spawn(
        TB_LITERAL(tb_vec3){scene->walker.feet.x, scene->height, scene->walker.feet.z}, yaw);
    scene->camera = tb_camera_perspective(tb_radians(60.0f));
    scene->touring = true;
    scene->tour_seconds = TOUR_BEGINS;
    scene->world = foundry_world_create(context);
    return true;
}

static tb_host_load foundry_load(tb_host_context *context, void *state, float *progress)
{
    foundry_scene *const scene = (foundry_scene *)state;

    (void)context;
    return foundry_world_load(scene->world, progress);
}

static void foundry_enter(tb_host_context *context, void *state)
{
    tb_renderer *const renderer = tb_host_context_renderer(context);
    tb_renderer_exposure exposure = TB_RENDERER_EXPOSURE_INIT;
    tb_picture picture = TB_PICTURE_FILM_INIT;
    tb_fog fog = TB_FOG_INIT;

    (void)state;
    tb_host_context_set_clear(context, TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 1.0f});
    tb_renderer_set_ambient(renderer, TB_LITERAL(tb_vec3){0.06f, 0.066f, 0.085f},
                            TB_LITERAL(tb_vec3){0.05f, 0.034f, 0.026f});
    exposure.automatic = true;
    /* A dark place stays dark. */
    exposure.stops = -0.3f;
    exposure.most = 2.5f;
    tb_renderer_set_exposure(renderer, &exposure);
    picture.bloom = 0.08f;
    picture.vignette = 0.45f;
    tb_renderer_set_picture(renderer, &picture);
    fog.density = 0.03f;
    fog.falloff = 0.1f;
    fog.color = TB_LITERAL(tb_vec3){0.9f, 0.9f, 0.95f};
    fog.sky_light = 1.0f;
    fog.forward = 0.4f;
    fog.reach = 30.0f;
    tb_renderer_set_fog(renderer, &fog);
}

/* Give the mouse back. */
static void foundry_leave(tb_host_context *context, void *state)
{
    foundry_scene *const scene = (foundry_scene *)state;

    if (scene->view.captured)
    {
        scene->view.captured = false;
        (void)tb_window_set_relative_mouse(tb_host_context_window(context), false, NULL);
    }
}

static void foundry_destroy(tb_host_context *context, void *state)
{
    foundry_scene *const scene = (foundry_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);

    if (scene == NULL)
    {
        return;
    }
    foundry_world_destroy(scene->world);
    tb_renderer_set_exposure(renderer, NULL);
    tb_renderer_set_picture(renderer, NULL);
    tb_renderer_set_fog(renderer, NULL);
    tb_free(scene);
}

static void foundry_tick(tb_host_context *context, void *state, const tb_host_time *time)
{
    foundry_scene *const scene = (foundry_scene *)state;
    const float tick = (float)time->tick_seconds;
    const float speed = WALK_SPEED * (scene->running ? RUN_FACTOR : 1.0f) * tick;
    tb_first_person_intent intent = TB_ZERO;
    tb_vec3 way = {0};

    (void)context;
    if (scene->touring)
    {
        return;
    }
    intent.move.x = (scene->right ? 1.0f : 0.0f) - (scene->left ? 1.0f : 0.0f);
    intent.move.y = (scene->forward ? 1.0f : 0.0f) - (scene->back ? 1.0f : 0.0f);
    way = tb_first_person_move_direction(scene->view.yaw, &intent);
    foundry_walk(&scene->walker, TB_LITERAL(tb_vec2){way.x * speed, way.z * speed}, tick);
    const float eyes = scene->walker.feet.y + FOUNDRY_EYES;
    scene->height += (eyes - scene->height) * fminf(EYES_FOLLOW * tick, 1.0f);
    if (scene->walker.burned)
    {
        scene->height = eyes;
    }
    scene->view.previous_position = scene->view.position;
    scene->view.position =
        TB_LITERAL(tb_vec3){scene->walker.feet.x, scene->height, scene->walker.feet.z};
    if (scene->walker.burned)
    {
        scene->view.previous_position = scene->view.position;
    }
}

static void foundry_update(tb_host_context *context, void *state, const tb_host_time *time)
{
    foundry_scene *const scene = (foundry_scene *)state;
    const double seconds = time->paused ? 0.0 : time->frame_seconds;

    scene->seconds += seconds;
    if (scene->touring)
    {
        tb_vec3 eye = {0};
        tb_vec3 target = {0};
        scene->tour_seconds += seconds;
        foundry_tour(scene->tour_seconds, &eye, &target);
        (void)tb_camera_look_at(&scene->camera, eye, target);
    }
    else
    {
        scene->camera.position = tb_first_person_eye(&scene->view, time->alpha);
        scene->camera.orientation = tb_first_person_orientation(scene->view.yaw, scene->view.pitch);
    }
    foundry_world_update(scene->world, scene->seconds);
    tb_host_context_set_camera(context, &scene->camera);
}

static void foundry_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    const foundry_scene *const scene = (const foundry_scene *)state;

    (void)context;
    (void)time;
    foundry_world_draw(scene->world);
}

/* A key's part in walking; false for one that has none. */
static bool foundry_move_key(foundry_scene *scene, tb_key key, bool down)
{
    if (key == TB_KEY_W || key == TB_KEY_UP)
    {
        scene->forward = down;
    }
    else if (key == TB_KEY_S || key == TB_KEY_DOWN)
    {
        scene->back = down;
    }
    else if (key == TB_KEY_A || key == TB_KEY_LEFT)
    {
        scene->left = down;
    }
    else if (key == TB_KEY_D || key == TB_KEY_RIGHT)
    {
        scene->right = down;
    }
    else if (key == TB_KEY_LEFT_SHIFT)
    {
        scene->running = down;
    }
    else
    {
        return false;
    }
    return true;
}

static void foundry_let_go(foundry_scene *scene)
{
    scene->forward = false;
    scene->back = false;
    scene->left = false;
    scene->right = false;
    scene->running = false;
}

static bool foundry_event(tb_host_context *context, void *state, const tb_window_event *event)
{
    foundry_scene *const scene = (foundry_scene *)state;
    const tb_first_person_look_options look =
        tb_first_person_look_from_settings(tb_host_context_engine_settings(context));
    tb_first_person_mouse request = TB_FIRST_PERSON_MOUSE_KEEP;

    if (event->type == TB_WINDOW_EVENT_FOCUS_LOST)
    {
        foundry_let_go(scene);
    }
    if (tb_first_person_event(&scene->view, event, &look, &request))
    {
        if (request != TB_FIRST_PERSON_MOUSE_KEEP)
        {
            const bool capture = request == TB_FIRST_PERSON_MOUSE_CAPTURE;
            (void)tb_window_set_relative_mouse(tb_host_context_window(context), capture, NULL);
            /* A click is how one begins to walk. */
            scene->touring = scene->touring && !capture;
        }
        return true;
    }
    if (event->type == TB_WINDOW_EVENT_KEY_UP)
    {
        return foundry_move_key(scene, event->key, false);
    }
    if (event->type != TB_WINDOW_EVENT_KEY_DOWN)
    {
        return false;
    }
    if (event->key == TB_KEY_T && !event->repeat)
    {
        scene->touring = !scene->touring;
        return true;
    }
    if (foundry_move_key(scene, event->key, true))
    {
        scene->touring = false;
        return true;
    }
    return false;
}

TB_EXTERN_C const tb_host_scene demo_scene_foundry = {.create = foundry_create,
                                                      .load = foundry_load,
                                                      .enter = foundry_enter,
                                                      .tick = foundry_tick,
                                                      .update = foundry_update,
                                                      .draw = foundry_draw,
                                                      .event = foundry_event,
                                                      .leave = foundry_leave,
                                                      .destroy = foundry_destroy};
