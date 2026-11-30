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

/* The category of what the behavior logs. */
#define TB_SCRIPT_SCENE_LOG_CATEGORY "script"

/* Logs the state's last error, and what it was doing for which actor. */
static void tb_script_scene_report(tb_script *script, const char *doing, const char *actor)
{
    if (script->log == NULL)
    {
        return;
    }
    const tb_script_error *error = &script->error;
    (void)tb_log_printf(script->log, TB_LOG_ERROR, TB_SCRIPT_SCENE_LOG_CATEGORY,
                        "%s:%d: %s (%s), in %s of actor %s\n%s", error->file, (int)error->line,
                        error->message, error->class_name, doing, actor, error->backtrace);
}

static bool tb_script_scene_attach(void *context, tb_scene *scene, tb_actor actor,
                                   tb_data_node *component, void **state)
{
    tb_script *script = context;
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

static void tb_script_scene_ready(void *context, void *state)
{
    (void)context;
    tb_script_scene_check(state, tb_script_instance_ready(state), "ready");
}

static void tb_script_scene_update(void *context, void *state, double seconds)
{
    (void)context;
    tb_script_scene_check(state, tb_script_instance_update(state, seconds), "update");
}

static void tb_script_scene_fixed_update(void *context, void *state, double seconds)
{
    (void)context;
    tb_script_scene_check(state, tb_script_instance_fixed_update(state, seconds), "fixed_update");
}

static void tb_script_scene_input(void *context, void *state, const char *action,
                                  const double *values, size_t count)
{
    (void)context;
    tb_script_scene_check(state, tb_script_instance_input(state, action, values, count),
                          "on_input");
}

static void tb_script_scene_exit(void *context, void *state)
{
    (void)context;
    tb_script_scene_check(state, tb_script_instance_exit(state), "exit");
}

static void tb_script_scene_detach(void *context, void *state)
{
    (void)context;
    tb_script_instance_destroy(state);
}

void tb_script_scene_behavior(tb_script *script, tb_scene_behavior *behavior)
{
    TB_ASSERT(script != NULL && behavior != NULL);
    *behavior = (tb_scene_behavior){.component = "script",
                                    .context = script,
                                    .attach = tb_script_scene_attach,
                                    .ready = tb_script_scene_ready,
                                    .update = tb_script_scene_update,
                                    .fixed_update = tb_script_scene_fixed_update,
                                    .input = tb_script_scene_input,
                                    .exit = tb_script_scene_exit,
                                    .detach = tb_script_scene_detach};
}
