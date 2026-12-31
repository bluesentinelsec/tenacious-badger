/* Scripted Fireflies: a scene whose actors are Ruby. Each firefly of
 * fireflies.scene.json carries a script component naming the class Firefly
 * of scripts/fireflies.rb, whose properties the scene sets. The scene runs
 * the script behavior: each firefly is an instance of its class, moved by
 * its fixed_update; the demo reads where it is and how bright, draws it with
 * the 2D canvas, and rings each flash its script signals. */
#include "badger/host.h"

#include "badger/canvas.h"
#include "badger/data.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/scene.h"
#include "badger/script.h"
#include "badger/viewport.h"

#include <stdbool.h>
#include <stddef.h>

/* Fireflies the demo keeps flashes for, at most. */
#define FIREFLIES_MOST 16
/* Seconds a flash's ring grows for. */
#define FIREFLIES_FLASH_SECONDS 0.6
/* Design pixels of a firefly's glow at its brightest. */
#define FIREFLIES_SIZE 14.0f

typedef struct fireflies_flash
{
    tb_script_instance *instance; /* the firefly, or NULL */
    double at;                    /* the scene's seconds when it flashed */
} fireflies_flash;

typedef struct fireflies_scene
{
    tb_host_context *context;
    tb_data_registry *registry;
    tb_log *log;
    tb_script *script;
    tb_scene *scene;
    double seconds; /* the scene's simulated time */
    fireflies_flash flashes[FIREFLIES_MOST];
    size_t flashed; /* flashes seen */
} fireflies_scene;

/* What the scripts log goes to the demo's log. */
static bool fireflies_log_write(void *context, const tb_log_record *record, const char *text,
                                size_t text_length)
{
    (void)text;
    (void)text_length;
    tb_host_context_log((tb_host_context *)context, "%.*s", (int)record->length, record->message);
    return true;
}

/* A firefly's :flashed signal: its ring starts. */
static void fireflies_heard(void *context, tb_script_instance *instance, const char *signal)
{
    fireflies_scene *fireflies = (fireflies_scene *)context;
    (void)signal;
    for (size_t index = 0; index < FIREFLIES_MOST; index++)
    {
        fireflies_flash *const flash = &fireflies->flashes[index];
        if (flash->instance == NULL || flash->instance == instance)
        {
            *flash = TB_LITERAL(fireflies_flash){instance, fireflies->seconds};
            break;
        }
    }
    fireflies->flashed++;
}

static bool fireflies_start(fireflies_scene *fireflies)
{
    tb_host_context *const context = fireflies->context;
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_scene_behavior behavior = {0};
    tb_scene_result loaded = TB_SCENE_OK;
    bool started = false;

    fireflies->registry = tb_data_registry_create(NULL);
    /* The demo's own logger, which keeps what the scripts say to the demo. */
    fireflies->log = tb_log_get("demo.scripted_fireflies");
    tb_log_handler *const handler = tb_log_handler_create(fireflies_log_write, NULL, context);
    (void)tb_log_set_level(fireflies->log, TB_LOG_INFO);
    (void)tb_log_set_propagate(fireflies->log, false);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = tb_host_context_files(context);
    static const char *const roots[] = {"scripts"};
    config.roots = roots;
    config.root_count = 1;
    config.log = fireflies->log;
    config.registry = fireflies->registry;
    const bool heard = tb_log_add_handler(fireflies->log, handler) == TB_LOG_OK;
    tb_log_handler_release(handler);
    if (tb_data_register_engine(fireflies->registry) != TB_DATA_OK || !heard ||
        tb_script_create(&config, &fireflies->script) != TB_SCRIPT_OK)
    {
        tb_host_context_log(context, "the fireflies' scripts could not start");
        goto cleanup;
    }
    /* The classes register their types first, so that the scene's
     * properties are checked against them. */
    if (tb_script_require(fireflies->script, "fireflies") != TB_SCRIPT_OK)
    {
        const tb_script_error *const error = tb_script_last_error(fireflies->script);
        tb_host_context_log(context, "%s:%d: %s (%s)", error->file, (int)error->line,
                            error->message, error->class_name);
        goto cleanup;
    }
    loaded = tb_scene_load(fireflies->registry, tb_host_context_files(context),
                           "/fireflies.scene.json", NULL, &fireflies->scene, diagnostics);
    for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
    {
        tb_data_diagnostic diagnostic = TB_ZERO;
        tb_data_diagnostics_at(diagnostics, index, &diagnostic);
        tb_host_context_log(context, "%s: %s", diagnostic.path, diagnostic.message);
    }
    if (loaded != TB_SCENE_OK)
    {
        tb_host_context_log(context, "the fireflies' scene did not load: %s",
                            tb_scene_result_name(loaded));
        goto cleanup;
    }
    tb_script_scene_behavior(fireflies->script, &behavior);
    (void)tb_scene_add_behavior(fireflies->scene, &behavior);
    tb_scene_start(fireflies->scene);
    started = true;
cleanup:
    tb_data_diagnostics_destroy(diagnostics);
    return started;
}

/* Each firefly's instance hears its flashes. */
static void fireflies_connect(fireflies_scene *fireflies)
{
    const tb_actor meadow = tb_scene_find(fireflies->scene, "meadow");
    for (tb_actor actor = tb_scene_first_child(fireflies->scene, meadow); !tb_actor_is_none(actor);
         actor = tb_scene_next_sibling(fireflies->scene, actor))
    {
        tb_script_instance *const instance =
            (tb_script_instance *)tb_actor_behavior_state(fireflies->scene, actor, "script");
        if (instance != NULL)
        {
            (void)tb_script_instance_connect(instance, "flashed", fireflies_heard, fireflies);
        }
    }
}

static bool fireflies_create(tb_host_context *context, void **state)
{
    fireflies_scene *const fireflies = (fireflies_scene *)tb_calloc(1, sizeof(fireflies_scene));
    *state = fireflies;
    fireflies->context = context;
    if (!fireflies_start(fireflies))
    {
        return false;
    }
    fireflies_connect(fireflies);
    return true;
}

static void fireflies_enter(tb_host_context *context, void *state)
{
    const fireflies_scene *const fireflies = (const fireflies_scene *)state;
    double background[4] = {0.0, 0.0, 0.0, 1.0};

    (void)tb_data_floats(tb_data_find(tb_scene_root(fireflies->scene), "environment.background"),
                         background, 4);
    tb_host_context_set_clear(context,
                              TB_LITERAL(tb_vec4){(float)background[0], (float)background[1],
                                                  (float)background[2], (float)background[3]});
}

static void fireflies_tick(tb_host_context *context, void *state, const tb_host_time *time)
{
    fireflies_scene *const fireflies = (fireflies_scene *)state;
    (void)context;
    fireflies->seconds = time->seconds;
    tb_scene_fixed_update(fireflies->scene, time->tick_seconds);
}

static void fireflies_update(tb_host_context *context, void *state, const tb_host_time *time)
{
    fireflies_scene *const fireflies = (fireflies_scene *)state;
    (void)context;
    tb_scene_update(fireflies->scene, time->frame_seconds);
}

/* A firefly's glow where its script put it, and its flash's ring. */
static void fireflies_draw_one(fireflies_scene *fireflies, tb_renderer *renderer, tb_vec2 middle,
                               tb_script_instance *instance)
{
    double position[2] = {0.0, 0.0};
    double glow = 0.0;
    double color[4] = {1.0, 1.0, 1.0, 1.0};
    if (!tb_script_instance_floats(instance, "position", position, 2) ||
        !tb_script_instance_floats(instance, "glow", &glow, 1))
    {
        return;
    }
    (void)tb_script_instance_floats(instance, "color", color, 4);
    const tb_vec2 at = {middle.x + (float)position[0], middle.y + (float)position[1]};
    const tb_vec4 tint = {(float)color[0], (float)color[1], (float)color[2], (float)color[3]};
    const float size = FIREFLIES_SIZE * (0.4f + 0.6f * (float)glow);
    tb_canvas_fill_circle(renderer, at, size * 2.5f,
                          TB_LITERAL(tb_vec4){tint.x, tint.y, tint.z, 0.15f * (float)glow});
    tb_canvas_fill_circle(renderer, at, size, tint);
    for (size_t index = 0; index < FIREFLIES_MOST; index++)
    {
        const fireflies_flash *const flash = &fireflies->flashes[index];
        const double since = fireflies->seconds - flash->at;
        if (flash->instance != instance || since < 0.0 || since > FIREFLIES_FLASH_SECONDS)
        {
            continue;
        }
        const float grown = (float)(since / FIREFLIES_FLASH_SECONDS);
        tb_canvas_stroke_circle(renderer, at, FIREFLIES_SIZE * (1.0f + 4.0f * grown), 2.0f,
                                TB_LITERAL(tb_vec4){tint.x, tint.y, tint.z, 1.0f - grown});
    }
}

static void fireflies_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    fireflies_scene *const fireflies = (fireflies_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    const tb_canvas_view view = tb_canvas_view_viewport(&viewport);
    const tb_vec2 middle = tb_viewport_design_anchor(&viewport, TB_LITERAL(tb_vec2){0.5f, 0.5f});
    const tb_actor meadow = tb_scene_find(fireflies->scene, "meadow");

    (void)time;
    tb_canvas_set_view(renderer, &view);
    for (tb_actor actor = tb_scene_first_child(fireflies->scene, meadow); !tb_actor_is_none(actor);
         actor = tb_scene_next_sibling(fireflies->scene, actor))
    {
        tb_script_instance *const instance =
            (tb_script_instance *)tb_actor_behavior_state(fireflies->scene, actor, "script");
        if (instance != NULL && tb_actor_enabled(fireflies->scene, actor))
        {
            fireflies_draw_one(fireflies, renderer, middle, instance);
        }
    }
}

static void fireflies_destroy(tb_host_context *context, void *state)
{
    fireflies_scene *const fireflies = (fireflies_scene *)state;

    (void)context;
    if (fireflies == NULL)
    {
        return;
    }
    if (fireflies->flashed > 0)
    {
        tb_host_context_log(fireflies->context, "the fireflies flashed %zu times",
                            fireflies->flashed);
    }
    /* The scene's instances belong to the script state, and its values are
     * described by the registry's types: the scene goes first. */
    tb_scene_destroy(fireflies->scene);
    tb_script_destroy(fireflies->script);
    (void)tb_log_clear_handlers(fireflies->log);
    tb_data_registry_destroy(fireflies->registry);
    tb_free(fireflies);
}

TB_EXTERN_C const tb_host_scene demo_scene_scripted_fireflies = {.create = fireflies_create,
                                                                 .enter = fireflies_enter,
                                                                 .tick = fireflies_tick,
                                                                 .update = fireflies_update,
                                                                 .draw = fireflies_draw,
                                                                 .destroy = fireflies_destroy};
