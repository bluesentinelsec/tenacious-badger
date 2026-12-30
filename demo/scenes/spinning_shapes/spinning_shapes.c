/* Spinning Shapes: a cube, a sphere and a torus turning on a floor, lit by
 * a sun and two colored lamps that circle them. The simplest 3D demo: meshes
 * the renderer generates, lights added on entering and removed on leaving,
 * motion at the fixed tick, and frames drawn between ticks. */
#include "badger/host.h"

#include "badger/light.h"
#include "badger/math.h"
#include "badger/memory.h"

/* Radians a second the shapes turn, and the lamps circle. */
#define SHAPES_TURN_SPEED 0.8f
#define SHAPES_LAMP_SPEED 0.5f

/* The lamps' circle: its radius and height, in meters. */
#define SHAPES_LAMP_RADIUS 3.0f
#define SHAPES_LAMP_HEIGHT 1.6f

/* How many lamps circle the shapes. */
#define SHAPES_LAMP_COUNT 2u

typedef struct shapes_scene
{
    tb_mesh *cube;
    tb_mesh *sphere;
    tb_mesh *torus;
    tb_mesh *floor;
    tb_light_id sun;
    tb_light_id lamps[SHAPES_LAMP_COUNT];
    float angle;      /* The shapes' turn at the last tick. */
    float last_angle; /* At the tick before, to draw between. */
} shapes_scene;

static const tb_vec3 shapes_lamp_colors[SHAPES_LAMP_COUNT] = {{1.0f, 0.55f, 0.25f},
                                                              {0.3f, 0.6f, 1.0f}};

static bool shapes_create(tb_host_context *context, void **state)
{
    tb_renderer *const renderer = tb_host_context_renderer(context);
    shapes_scene *const scene = (shapes_scene *)tb_calloc(1, sizeof(*scene));

    *state = scene;
    scene->cube = tb_mesh_create_shape(renderer, TB_MESH_CUBE, 0);
    scene->sphere = tb_mesh_create_shape(renderer, TB_MESH_SPHERE, 0);
    scene->torus = tb_mesh_create_shape(renderer, TB_MESH_TORUS, 0);
    scene->floor = tb_mesh_create_shape(renderer, TB_MESH_PLANE, 0);
    return true;
}

static tb_light shapes_lamp(size_t index, float angle)
{
    tb_light lamp = TB_LIGHT_INIT;
    const float around = angle * SHAPES_LAMP_SPEED / SHAPES_TURN_SPEED +
                         (float)index * 2.0f * TB_PI / (float)SHAPES_LAMP_COUNT;

    lamp.color = shapes_lamp_colors[index];
    lamp.intensity = 6.0f;
    lamp.range = 8.0f;
    lamp.position = TB_LITERAL(tb_vec3){SHAPES_LAMP_RADIUS * cosf(around), SHAPES_LAMP_HEIGHT,
                                        SHAPES_LAMP_RADIUS * sinf(around)};
    return lamp;
}

static void shapes_enter(tb_host_context *context, void *state)
{
    shapes_scene *const scene = (shapes_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);
    tb_light sun = TB_LIGHT_INIT;
    tb_camera camera = tb_camera_perspective(tb_radians(55.0f));

    sun.kind = TB_LIGHT_DIRECTIONAL;
    sun.direction = TB_LITERAL(tb_vec3){-0.4f, -1.0f, -0.3f};
    sun.intensity = 1.5f;
    scene->sun = tb_renderer_add_light(renderer, &sun);
    for (size_t index = 0; index < SHAPES_LAMP_COUNT; index++)
    {
        const tb_light lamp = shapes_lamp(index, 0.0f);
        scene->lamps[index] = tb_renderer_add_light(renderer, &lamp);
    }
    (void)tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){0.0f, 2.4f, 6.0f},
                            TB_LITERAL(tb_vec3){0.0f, 0.5f, 0.0f});
    tb_host_context_set_camera(context, &camera);
    tb_host_context_set_clear(context, TB_LITERAL(tb_vec4){0.08f, 0.09f, 0.12f, 1.0f});
}

static void shapes_tick(tb_host_context *context, void *state, const tb_host_time *time)
{
    shapes_scene *const scene = (shapes_scene *)state;

    (void)context;
    scene->last_angle = scene->angle;
    scene->angle += SHAPES_TURN_SPEED * (float)time->tick_seconds;
}

static void shapes_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    shapes_scene *const scene = (shapes_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);
    const float angle = scene->last_angle + (scene->angle - scene->last_angle) * (float)time->alpha;
    const tb_quat spin = tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f}, angle);
    const tb_quat tumble = tb_quat_mul(
        spin, tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){1.0f, 0.0f, 0.0f}, angle * 0.7f));

    for (size_t index = 0; index < SHAPES_LAMP_COUNT; index++)
    {
        const tb_light lamp = shapes_lamp(index, angle);
        (void)tb_renderer_set_light(renderer, scene->lamps[index], &lamp);
    }
    tb_renderer_draw_mesh(renderer, scene->floor,
                          tb_mat4_from_trs(TB_LITERAL(tb_vec3){0.0f, 0.0f, 0.0f},
                                           tb_quat_identity(),
                                           TB_LITERAL(tb_vec3){10.0f, 1.0f, 10.0f}),
                          TB_LITERAL(tb_vec4){0.5f, 0.5f, 0.52f, 1.0f});
    tb_renderer_draw_mesh(renderer, scene->cube,
                          tb_mat4_from_trs(TB_LITERAL(tb_vec3){-1.8f, 0.6f, 0.0f}, tumble,
                                           TB_LITERAL(tb_vec3){1.0f, 1.0f, 1.0f}),
                          TB_LITERAL(tb_vec4){0.85f, 0.3f, 0.25f, 1.0f});
    tb_renderer_draw_mesh(renderer, scene->sphere,
                          tb_mat4_from_trs(TB_LITERAL(tb_vec3){0.0f, 0.7f, 0.0f}, spin,
                                           TB_LITERAL(tb_vec3){1.3f, 1.3f, 1.3f}),
                          TB_LITERAL(tb_vec4){0.9f, 0.85f, 0.75f, 1.0f});
    tb_renderer_draw_mesh(renderer, scene->torus,
                          tb_mat4_from_trs(TB_LITERAL(tb_vec3){1.8f, 0.7f, 0.0f}, tumble,
                                           TB_LITERAL(tb_vec3){1.2f, 1.2f, 1.2f}),
                          TB_LITERAL(tb_vec4){0.25f, 0.6f, 0.4f, 1.0f});
}

static void shapes_leave(tb_host_context *context, void *state)
{
    shapes_scene *const scene = (shapes_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);

    tb_renderer_remove_light(renderer, scene->sun);
    for (size_t index = 0; index < SHAPES_LAMP_COUNT; index++)
    {
        tb_renderer_remove_light(renderer, scene->lamps[index]);
    }
}

static void shapes_destroy(tb_host_context *context, void *state)
{
    shapes_scene *const scene = (shapes_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);

    if (scene == NULL)
    {
        return;
    }
    tb_mesh_destroy(renderer, scene->cube);
    tb_mesh_destroy(renderer, scene->sphere);
    tb_mesh_destroy(renderer, scene->torus);
    tb_mesh_destroy(renderer, scene->floor);
    tb_free(scene);
}

TB_EXTERN_C const tb_host_scene demo_scene_spinning_shapes = {.create = shapes_create,
                                                              .enter = shapes_enter,
                                                              .tick = shapes_tick,
                                                              .draw = shapes_draw,
                                                              .leave = shapes_leave,
                                                              .destroy = shapes_destroy};
