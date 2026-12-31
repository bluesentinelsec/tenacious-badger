/* The behavior that runs script components on a scene: an instance of the
 * component's class for each, driven by the scene's lifecycle
 * (badger/script.h, docs/scripting.md). */
#include "badger/script.h"

#include "script_internal.h"

#include "badger/assert.h"
#include "badger/log.h"
#include "badger/scene.h"

#include <stdbool.h>
#include <stddef.h>

/* Logs the state's last error, and what it was doing for which actor. */
static void tb_script_scene_report(tb_script *script, const char *doing, const char *actor)
{
    if (script->log == NULL)
    {
        return;
    }
    const tb_script_error *error = &script->error;
    (void)tb_log_error(script->log, "%s:%d: %s (%s), in %s of actor %s\n%s", error->file,
                       (int)error->line, error->message, error->class_name, doing, actor,
                       error->backtrace);
}

static bool tb_script_scene_attach(void *context, tb_scene *scene, tb_actor actor,
                                   tb_data_node *component, void **state)
{
    tb_script *script = (tb_script *)context;
    const tb_data_node *class_name = tb_data_get(component, "class");
    const char *id = tb_actor_id(scene, actor);
    tb_script_instance_config config = TB_SCRIPT_INSTANCE_CONFIG_INIT;
    config.class_name = class_name == NULL ? "" : tb_data_string(class_name, NULL);
    config.id = id;
    config.properties = tb_data_get(component, "properties");
    tb_script_instance *instance = NULL;
    if (tb_script_instance_create(script, &config, &instance) != TB_SCRIPT_OK)
    {
        tb_script_scene_report(script, "making its instance", id);
        return false;
    }
    *state = instance;
    return true;
}

static void tb_script_scene_check(tb_script_instance *instance, tb_script_result result,
                                  const char *hook)
{
    if (result != TB_SCRIPT_OK)
    {
        tb_script *script = tb_script_instance_state(instance);
        tb_script_scene_report(script, hook, tb_script_instance_id(instance));
    }
}

static void tb_script_scene_enter(void *context, void *state)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_enter((tb_script_instance *)state), "enter");
}

static void tb_script_scene_ready(void *context, void *state)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_ready((tb_script_instance *)state), "ready");
}

static void tb_script_scene_fixed_update(void *context, void *state, double seconds)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_fixed_update((tb_script_instance *)state, seconds),
                          "fixed_update");
}

static void tb_script_scene_update(void *context, void *state, double seconds)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_update((tb_script_instance *)state, seconds),
                          "update");
}

static void tb_script_scene_late_update(void *context, void *state, double seconds)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_late_update((tb_script_instance *)state, seconds),
                          "late_update");
}

static void tb_script_scene_input(void *context, void *state, tb_scene_input_event *event)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_input((tb_script_instance *)state, event), "on_input");
}

static void tb_script_scene_enabled(void *context, void *state)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_enabled((tb_script_instance *)state), "on_enabled");
}

static void tb_script_scene_disabled(void *context, void *state)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_disabled((tb_script_instance *)state), "on_disabled");
}

static void tb_script_scene_paused(void *context, void *state)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_paused((tb_script_instance *)state), "on_paused");
}

static void tb_script_scene_resumed(void *context, void *state)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_resumed((tb_script_instance *)state), "on_resumed");
}

static void tb_script_scene_leave(void *context, void *state)
{
    (void)context;
    tb_script_scene_check((tb_script_instance *)state,
                          tb_script_instance_leave((tb_script_instance *)state), "leave");
}

static void tb_script_scene_detach(void *context, void *state)
{
    (void)context;
    tb_script_instance_destroy((tb_script_instance *)state);
}

void tb_script_scene_behavior(tb_script *script, tb_scene_behavior *behavior)
{
    TB_ASSERT(script != NULL && behavior != NULL);
    *behavior = TB_LITERAL(tb_scene_behavior){.component = "script",
                                              .context = script,
                                              .attach = tb_script_scene_attach,
                                              .enter = tb_script_scene_enter,
                                              .ready = tb_script_scene_ready,
                                              .fixed_update = tb_script_scene_fixed_update,
                                              .update = tb_script_scene_update,
                                              .late_update = tb_script_scene_late_update,
                                              .input = tb_script_scene_input,
                                              .enabled = tb_script_scene_enabled,
                                              .disabled = tb_script_scene_disabled,
                                              .paused = tb_script_scene_paused,
                                              .resumed = tb_script_scene_resumed,
                                              .leave = tb_script_scene_leave,
                                              .detach = tb_script_scene_detach};
}
