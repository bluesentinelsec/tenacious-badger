/* Data Orrery: a scene made of data. Its planets and moons are actors of a
 * badger-scene file, each moon a scene placed as a prefab with overrides,
 * and their orbits a behavior the demo registers as a type of its own, as a
 * game module registers its behaviors. The demo loads the scene through the
 * data model and draws its tree of actors with the 2D canvas. */
#include "badger/host.h"

#include "badger/canvas.h"
#include "badger/data.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/scene.h"
#include "badger/viewport.h"

#include <math.h>

typedef struct orrery_scene
{
    tb_data_registry *registry;
    tb_scene *scene;
    double seconds; /* The scene's simulated time, at the last frame. */
} orrery_scene;

/* The behavior of an actor that circles its parent, as the game module's
 * registration of it would be. */
static bool orrery_register(tb_data_registry *registry)
{
    static const tb_data_field_info fields[] = {
        {.name = "radius",
         .kind = TB_DATA_KIND_FLOAT,
         .doc = "How far from its parent it circles, in units.",
         .flags = TB_DATA_FIELD_MINIMUM},
        {.name = "period",
         .kind = TB_DATA_KIND_FLOAT,
         .doc = "Seconds it takes to go round.",
         .default_json = "10",
         .flags = TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_EXCLUSIVE_MINIMUM},
        {.name = "phase", .kind = TB_DATA_KIND_FLOAT, .doc = "Where it starts, in turns."},
        {.name = "size",
         .kind = TB_DATA_KIND_FLOAT,
         .doc = "Its radius, in units.",
         .default_json = "12",
         .flags = TB_DATA_FIELD_MINIMUM},
        {.name = "color", .kind = TB_DATA_KIND_COLOR, .doc = "Its color."},
    };
    tb_data_type *orbit = NULL;

    if (tb_data_register_engine(registry) != TB_DATA_OK ||
        tb_data_define_type(registry,
                            TB_TEMPORARY(tb_data_type_info, .name = "demo.orbit",
                                         .doc = "An actor that circles its parent.",
                                         .origin = "game"),
                            &orbit) != TB_DATA_OK)
    {
        return false;
    }
    for (size_t index = 0; index < sizeof(fields) / sizeof(fields[0]); index++)
    {
        if (tb_data_add_field(orbit, &fields[index]) != TB_DATA_OK)
        {
            return false;
        }
    }
    return true;
}

static void orrery_log(tb_host_context *context, const tb_data_diagnostics *diagnostics)
{
    tb_data_diagnostic diagnostic = TB_ZERO;

    for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
    {
        tb_data_diagnostics_at(diagnostics, index, &diagnostic);
        tb_host_context_log(context, "%s", diagnostic.message);
    }
}

static bool orrery_create(tb_host_context *context, void **state)
{
    orrery_scene *const orrery = (orrery_scene *)tb_calloc(1, sizeof(orrery_scene));
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_scene_result loaded = TB_SCENE_OK;

    *state = orrery;
    orrery->registry = tb_data_registry_create(NULL);
    if (!orrery_register(orrery->registry))
    {
        tb_data_diagnostics_destroy(diagnostics);
        return false;
    }
    loaded = tb_scene_load(orrery->registry, tb_host_context_files(context), "/orrery.scene.json",
                           NULL, &orrery->scene, diagnostics);
    orrery_log(context, diagnostics);
    tb_data_diagnostics_destroy(diagnostics);
    if (loaded != TB_SCENE_OK)
    {
        tb_host_context_log(context, "the orrery's scene did not load: %s",
                            tb_scene_result_name(loaded));
        return false;
    }
    return true;
}

static void orrery_enter(tb_host_context *context, void *state)
{
    const orrery_scene *const orrery = (const orrery_scene *)state;
    double background[4] = {0.0, 0.0, 0.0, 1.0};

    (void)tb_data_floats(tb_data_find(tb_scene_root(orrery->scene), "environment.background"),
                         background, 4);
    tb_host_context_set_clear(context,
                              TB_LITERAL(tb_vec4){(float)background[0], (float)background[1],
                                                  (float)background[2], (float)background[3]});
}

static void orrery_update(tb_host_context *context, void *state, const tb_host_time *time)
{
    orrery_scene *const orrery = (orrery_scene *)state;

    (void)context;
    orrery->seconds = time->seconds + time->alpha * time->tick_seconds;
}

/* A float field of a component, or a value when there is none. */
static float orrery_float(const tb_data_node *component, const char *field, float otherwise)
{
    const tb_data_node *const value = component != NULL ? tb_data_get(component, field) : NULL;
    return value != NULL ? (float)tb_data_float(value) : otherwise;
}

typedef struct orrery_frame
{
    tb_actor actor;
    tb_vec2 at; /* where its parent is */
} orrery_frame;

/* Each enabled actor with an orbit, around its parent, and its children
 * around it, without recursion. */
static void orrery_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    orrery_scene *const orrery = (orrery_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    const tb_canvas_view view = tb_canvas_view_viewport(&viewport);
    const tb_vec2 middle = tb_viewport_design_anchor(&viewport, TB_LITERAL(tb_vec2){0.5f, 0.5f});
    orrery_frame stack[64] = TB_ZERO;
    size_t count = 0;

    (void)time;
    tb_canvas_set_view(renderer, &view);
    for (tb_actor actor = tb_scene_first_child(orrery->scene, TB_ACTOR_NONE);
         !tb_actor_is_none(actor) && count < 64;
         actor = tb_scene_next_sibling(orrery->scene, actor))
    {
        stack[count] = TB_LITERAL(orrery_frame){actor, middle};
        count++;
    }
    while (count > 0)
    {
        count--;
        const orrery_frame frame = stack[count];
        const tb_data_node *const behavior =
            tb_actor_component(orrery->scene, frame.actor, "behavior");
        const tb_data_node *const orbit =
            behavior != NULL ? tb_data_get(behavior, "properties") : NULL;
        const float radius = orrery_float(orbit, "radius", 0.0f);
        const float period = orrery_float(orbit, "period", 10.0f);
        const float phase = orrery_float(orbit, "phase", 0.0f);
        const float angle = 2.0f * TB_PI * ((float)orrery->seconds / period + phase);
        const tb_vec2 at = {frame.at.x + radius * cosf(angle), frame.at.y + radius * sinf(angle)};
        double color[4] = {1.0, 1.0, 1.0, 1.0};

        if (!tb_actor_enabled(orrery->scene, frame.actor))
        {
            continue;
        }
        if (orbit != NULL)
        {
            (void)tb_data_floats(tb_data_get(orbit, "color"), color, 4);
            if (radius > 0.0f)
            {
                tb_canvas_stroke_circle(renderer, frame.at, radius, 1.0f,
                                        TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.1f});
            }
            tb_canvas_fill_circle(renderer, at, orrery_float(orbit, "size", 12.0f),
                                  TB_LITERAL(tb_vec4){(float)color[0], (float)color[1],
                                                      (float)color[2], (float)color[3]});
        }
        for (tb_actor child = tb_scene_first_child(orrery->scene, frame.actor);
             !tb_actor_is_none(child) && count < 64;
             child = tb_scene_next_sibling(orrery->scene, child))
        {
            stack[count] = TB_LITERAL(orrery_frame){child, at};
            count++;
        }
    }
}

static void orrery_destroy(tb_host_context *context, void *state)
{
    orrery_scene *const orrery = (orrery_scene *)state;

    (void)context;
    if (orrery == NULL)
    {
        return;
    }
    /* The scene's values are described by the registry's types: it goes first. */
    tb_scene_destroy(orrery->scene);
    tb_data_registry_destroy(orrery->registry);
    tb_free(orrery);
}

TB_EXTERN_C const tb_host_scene demo_scene_data_orrery = {.create = orrery_create,
                                                          .enter = orrery_enter,
                                                          .update = orrery_update,
                                                          .draw = orrery_draw,
                                                          .destroy = orrery_destroy};
