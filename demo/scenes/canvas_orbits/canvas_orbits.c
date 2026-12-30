/* Canvas Orbits: rings of dots orbiting the middle of the design, drawn
 * with the 2D canvas in the viewport's units, so that the picture keeps its
 * place at every window size and display scale. A scene with no 3D at all:
 * it draws its canvas over the clear color alone. */
#include "badger/host.h"

#include "badger/canvas.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/viewport.h"

/* The rings, the dots on each, and how far apart the rings are, in units. */
#define ORBITS_RINGS 7u
#define ORBITS_DOTS 18u
#define ORBITS_SPACING 58.0f
#define ORBITS_DOT_RADIUS 9.0f

typedef struct orbits_scene
{
    double seconds; /* The scene's simulated time, at the last frame. */
} orbits_scene;

static bool orbits_create(tb_host_context *context, void **state)
{
    (void)context;
    *state = tb_calloc(1, sizeof(orbits_scene));
    return true;
}

static void orbits_enter(tb_host_context *context, void *state)
{
    (void)state;
    tb_host_context_set_clear(context, TB_LITERAL(tb_vec4){0.03f, 0.04f, 0.08f, 1.0f});
}

static void orbits_update(tb_host_context *context, void *state, const tb_host_time *time)
{
    orbits_scene *const scene = (orbits_scene *)state;

    (void)context;
    /* Between ticks, as the frame stands. */
    scene->seconds = time->seconds + time->alpha * time->tick_seconds;
}

static void orbits_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    const orbits_scene *const scene = (const orbits_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    const tb_canvas_view view = tb_canvas_view_viewport(&viewport);
    const tb_vec2 middle = tb_viewport_design_anchor(&viewport, TB_LITERAL(tb_vec2){0.5f, 0.5f});

    (void)time;
    tb_canvas_set_view(renderer, &view);
    for (size_t ring = 0; ring < ORBITS_RINGS; ring++)
    {
        const float radius = ORBITS_SPACING * (float)(ring + 1);
        const float speed = 0.6f / (float)(ring + 1) * ((ring % 2u) == 0 ? 1.0f : -1.0f);
        const float hue = (float)ring / (float)ORBITS_RINGS;
        const tb_vec4 color = {0.4f + 0.6f * hue, 0.5f + 0.3f * (1.0f - hue), 1.0f - 0.5f * hue,
                               0.9f};
        tb_canvas_stroke_circle(renderer, middle, radius, 1.5f,
                                TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.08f});
        for (size_t dot = 0; dot < ORBITS_DOTS; dot++)
        {
            const float angle =
                (float)scene->seconds * speed + (float)dot * 2.0f * TB_PI / (float)ORBITS_DOTS;
            const tb_vec2 at = {middle.x + radius * cosf(angle), middle.y + radius * sinf(angle)};
            const float pulse = 0.6f + 0.4f * sinf((float)scene->seconds * 2.0f + (float)dot);
            tb_canvas_fill_circle(renderer, at, ORBITS_DOT_RADIUS * pulse, color);
        }
    }
}

static void orbits_destroy(tb_host_context *context, void *state)
{
    (void)context;
    tb_free(state);
}

TB_EXTERN_C const tb_host_scene demo_scene_canvas_orbits = {.create = orbits_create,
                                                            .enter = orbits_enter,
                                                            .update = orbits_update,
                                                            .draw = orbits_draw,
                                                            .destroy = orbits_destroy};
