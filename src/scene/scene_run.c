/* What runs on a scene: behaviors attached to its actors' components, and
 * the calls of each actor's lifecycle, in Godot's order (badger/scene.h,
 * docs/data-model.md). */
#include "badger/scene.h"

#include "scene_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The calls a walk makes. */
typedef enum tb_scene_call
{
    TB_SCENE_CALL_FIXED_UPDATE,
    TB_SCENE_CALL_UPDATE,
    TB_SCENE_CALL_LATE_UPDATE,
    TB_SCENE_CALL_INPUT
} tb_scene_call;

typedef struct tb_scene_walk
{
    tb_scene_call call;
    double seconds;
    tb_scene_input_event *event;
} tb_scene_walk;

bool tb_scene_add_behavior(tb_scene *scene, const tb_scene_behavior *behavior)
{
    TB_ASSERT(scene != NULL && !scene->started);
    TB_ASSERT(behavior != NULL && behavior->component != NULL && behavior->attach != NULL);
    if (scene->behavior_count == TB_SCENE_MOST_BEHAVIORS)
    {
        return false;
    }
    scene->behaviors[scene->behavior_count] = *behavior;
    scene->behavior_count++;
    return true;
}

bool tb_scene_holds_behavior(const tb_scene *scene, const tb_scene_behavior *behavior)
{
    for (size_t index = 0; index < scene->behavior_count; index++)
    {
        const tb_scene_behavior *const held = &scene->behaviors[index];
        if (held->attach == behavior->attach && held->context == behavior->context &&
            tb_str_equal(held->component, behavior->component))
        {
            return true;
        }
    }
    return false;
}

bool tb_scene_started(const tb_scene *scene)
{
    TB_ASSERT(scene != NULL);
    return scene->started;
}

/* ---------------------------------------------------------------------------
 * Walking the tree.
 * ------------------------------------------------------------------------- */

/* The actor after one, top down, within a subtree (root 0 for the scene). */
static uint32_t tb_scene_next_down(const tb_scene *scene, uint32_t at, uint32_t root)
{
    if (scene->actors[at].first_child != 0)
    {
        return scene->actors[at].first_child;
    }
    while (at != root)
    {
        if (scene->actors[at].next_sibling != 0)
        {
            return scene->actors[at].next_sibling;
        }
        at = scene->actors[at].parent;
    }
    return 0;
}

/* The first actor, children first, of a subtree from an actor. */
static uint32_t tb_scene_first_up(const tb_scene *scene, uint32_t at)
{
    while (scene->actors[at].first_child != 0)
    {
        at = scene->actors[at].first_child;
    }
    return at;
}

/* The actor after one, children first, within a subtree (root 0 for the scene). */
static uint32_t tb_scene_next_up(const tb_scene *scene, uint32_t at, uint32_t root)
{
    if (at == root)
    {
        return 0;
    }
    if (scene->actors[at].next_sibling != 0)
    {
        return tb_scene_first_up(scene, scene->actors[at].next_sibling);
    }
    return scene->actors[at].parent;
}

/* Whether an actor is a subtree's root or under it; every actor is under 0. */
static bool tb_scene_under(const tb_scene *scene, uint32_t at, uint32_t root)
{
    if (root == 0)
    {
        return true;
    }
    while (at != 0)
    {
        if (at == root)
        {
            return true;
        }
        at = scene->actors[at].parent;
    }
    return false;
}

/* Whether a behavior serves a component's key: its type, or `type#name`. */
static bool tb_scene_serves(const tb_scene_behavior *behavior, const char *key)
{
    const size_t length = tb_str_length(behavior->component);
    return tb_str_starts_with(key, behavior->component) &&
           (key[length] == '\0' || key[length] == '#');
}

/* ---------------------------------------------------------------------------
 * Entering and leaving.
 * ------------------------------------------------------------------------- */

static void tb_scene_attach_actor(tb_scene *scene, uint32_t index)
{
    const tb_actor actor = {index, scene->actors[index].generation};
    tb_data_node *const components = tb_data_get(scene->actors[index].node, "components");
    const size_t first = scene->attachment_count;
    for (size_t at = 0; components != NULL && at < tb_data_count(components); at++)
    {
        const char *const key = tb_data_key_at(components, at);
        for (size_t which = 0; which < scene->behavior_count; which++)
        {
            const tb_scene_behavior *const behavior = &scene->behaviors[which];
            void *state = NULL;
            if (!tb_scene_serves(behavior, key) ||
                !behavior->attach(behavior->context, scene, actor, tb_data_at(components, at),
                                  &state))
            {
                continue;
            }
            if (scene->attachment_count == scene->attachment_capacity)
            {
                scene->attachment_capacity =
                    scene->attachment_capacity == 0 ? 16 : scene->attachment_capacity * 2;
                scene->attachments = (tb_scene_attachment *)tb_blocks_realloc_array(
                    &scene->blocks, scene->attachments, scene->attachment_capacity,
                    sizeof(tb_scene_attachment));
            }
            scene->attachments[scene->attachment_count] =
                TB_LITERAL(tb_scene_attachment){actor, key, which, state, false, true};
            scene->attachment_count++;
        }
    }
    scene->actors[index].first_attachment = first;
    scene->actors[index].attachment_count = scene->attachment_count - first;
}

/* Calls enter of every attachment of a subtree, top down. */
static void tb_scene_enter_subtree(tb_scene *scene, uint32_t root)
{
    const uint32_t start = root == 0 ? scene->first : root;
    for (uint32_t at = start; at != 0; at = tb_scene_next_down(scene, at, root))
    {
        const size_t first = scene->actors[at].first_attachment;
        const size_t count = scene->actors[at].attachment_count;
        for (size_t index = first; index < first + count; index++)
        {
            const tb_scene_attachment attachment = scene->attachments[index];
            const tb_scene_behavior *const behavior = &scene->behaviors[attachment.behavior];
            if (attachment.attached && behavior->enter != NULL)
            {
                behavior->enter(behavior->context, attachment.state);
            }
        }
    }
}

/* Calls ready of every attachment of a subtree not ready yet, children first. */
static void tb_scene_ready_subtree(tb_scene *scene, uint32_t root)
{
    const uint32_t start = root == 0 ? scene->first : root;
    if (start == 0)
    {
        return;
    }
    for (uint32_t at = tb_scene_first_up(scene, start); at != 0;
         at = tb_scene_next_up(scene, at, root))
    {
        const size_t first = scene->actors[at].first_attachment;
        const size_t count = scene->actors[at].attachment_count;
        for (size_t index = first; index < first + count; index++)
        {
            tb_scene_attachment *const attachment = &scene->attachments[index];
            if (!attachment->attached || attachment->ready)
            {
                continue;
            }
            attachment->ready = true;
            const tb_scene_behavior *const behavior = &scene->behaviors[attachment->behavior];
            if (behavior->ready != NULL)
            {
                behavior->ready(behavior->context, attachment->state);
            }
        }
    }
}

/* Spawns' readies, and removals, that waited for a walk to end; what they
 * call may queue more, which are done in turn. */
static void tb_scene_settle(tb_scene *scene)
{
    TB_ASSERT(!scene->walking);
    while (scene->removal_count > 0 || scene->spawned_count > 0)
    {
        if (scene->removal_count > 0)
        {
            const tb_actor actor = scene->removals[0];
            scene->removal_count--;
            for (size_t index = 0; index < scene->removal_count; index++)
            {
                scene->removals[index] = scene->removals[index + 1];
            }
            if (tb_scene_alive(scene, actor))
            {
                tb_scene_remove(scene, actor);
            }
            continue;
        }
        const tb_actor actor = scene->spawned[0];
        scene->spawned_count--;
        for (size_t index = 0; index < scene->spawned_count; index++)
        {
            scene->spawned[index] = scene->spawned[index + 1];
        }
        if (tb_scene_alive(scene, actor))
        {
            scene->walking = true;
            tb_scene_ready_subtree(scene, actor.index);
            scene->walking = false;
        }
    }
}

static void tb_scene_queue(tb_scene *scene, tb_actor **queue, size_t *count, size_t *capacity,
                           tb_actor actor)
{
    if (*count == *capacity)
    {
        *capacity = *capacity == 0 ? 8 : *capacity * 2;
        *queue = (tb_actor *)tb_blocks_realloc_array(&scene->blocks, *queue, *capacity,
                                                     sizeof(tb_actor));
    }
    (*queue)[*count] = actor;
    *count += 1;
}

void tb_scene_run_enter(tb_scene *scene, tb_actor root)
{
    const bool walking = scene->walking;
    const uint32_t start = tb_actor_is_none(root) ? scene->first : root.index;
    scene->walking = true;
    for (uint32_t at = start; at != 0; at = tb_scene_next_down(scene, at, root.index))
    {
        tb_scene_attach_actor(scene, at);
    }
    tb_scene_enter_subtree(scene, root.index);
    if (walking)
    {
        /* Ready once the walk under way ends. */
        tb_scene_queue(scene, &scene->spawned, &scene->spawned_count, &scene->spawned_capacity,
                       root);
        return;
    }
    tb_scene_ready_subtree(scene, root.index);
    scene->walking = false;
    tb_scene_settle(scene);
}

void tb_scene_run_leave(tb_scene *scene, tb_actor root)
{
    const bool walking = scene->walking;
    scene->walking = true;
    for (size_t index = scene->attachment_count; index > 0; index--)
    {
        const tb_scene_attachment attachment = scene->attachments[index - 1];
        const tb_scene_behavior *const behavior = &scene->behaviors[attachment.behavior];
        if (attachment.attached && behavior->leave != NULL &&
            tb_scene_under(scene, attachment.actor.index, root.index))
        {
            behavior->leave(behavior->context, attachment.state);
        }
    }
    for (size_t index = scene->attachment_count; index > 0; index--)
    {
        tb_scene_attachment *const attachment = &scene->attachments[index - 1];
        const tb_scene_behavior *const behavior = &scene->behaviors[attachment->behavior];
        if (!attachment->attached || !tb_scene_under(scene, attachment->actor.index, root.index))
        {
            continue;
        }
        attachment->attached = false;
        if (behavior->detach != NULL)
        {
            behavior->detach(behavior->context, attachment->state);
        }
    }
    scene->walking = walking;
}

void tb_scene_remove(tb_scene *scene, tb_actor actor)
{
    TB_ASSERT(scene != NULL && tb_scene_alive(scene, actor));
    if (!scene->started)
    {
        tb_scene_remove_now(scene, actor);
        return;
    }
    if (scene->walking)
    {
        tb_scene_queue(scene, &scene->removals, &scene->removal_count, &scene->removal_capacity,
                       actor);
        return;
    }
    tb_scene_run_leave(scene, actor);
    if (tb_scene_alive(scene, actor))
    {
        tb_scene_remove_now(scene, actor);
    }
    tb_scene_settle(scene);
}

/* ---------------------------------------------------------------------------
 * Running.
 * ------------------------------------------------------------------------- */

void *tb_actor_behavior_state(const tb_scene *scene, tb_actor actor, const char *key)
{
    TB_ASSERT(scene != NULL && key != NULL && tb_scene_alive(scene, actor));
    const size_t first = scene->actors[actor.index].first_attachment;
    const size_t count = scene->actors[actor.index].attachment_count;
    for (size_t index = first; scene->started && index < first + count; index++)
    {
        const tb_scene_attachment *const attachment = &scene->attachments[index];
        if (attachment->attached && tb_str_equal(attachment->key, key))
        {
            return attachment->state;
        }
    }
    return NULL;
}

void tb_scene_start(tb_scene *scene)
{
    TB_ASSERT(scene != NULL && !scene->started);
    scene->started = true;
    tb_scene_run_enter(scene, TB_ACTOR_NONE);
}

static void tb_scene_call_all(tb_scene *scene, const tb_scene_walk *walk)
{
    TB_ASSERT(scene != NULL && !scene->walking);
    if (!scene->started)
    {
        return;
    }
    scene->walking = true;
    /* What enters during the walk is not reached by it. */
    const size_t end = scene->attachment_count;
    for (size_t index = 0; index < end; index++)
    {
        const tb_scene_attachment attachment = scene->attachments[index];
        if (!attachment.attached || !attachment.ready || !tb_actor_enabled(scene, attachment.actor))
        {
            continue;
        }
        const tb_scene_behavior *const behavior = &scene->behaviors[attachment.behavior];
        if (walk->call == TB_SCENE_CALL_FIXED_UPDATE && behavior->fixed_update != NULL)
        {
            behavior->fixed_update(behavior->context, attachment.state, walk->seconds);
        }
        else if (walk->call == TB_SCENE_CALL_UPDATE && behavior->update != NULL)
        {
            behavior->update(behavior->context, attachment.state, walk->seconds);
        }
        else if (walk->call == TB_SCENE_CALL_LATE_UPDATE && behavior->late_update != NULL)
        {
            behavior->late_update(behavior->context, attachment.state, walk->seconds);
        }
        else if (walk->call == TB_SCENE_CALL_INPUT && behavior->input != NULL)
        {
            behavior->input(behavior->context, attachment.state, walk->event);
            if (walk->event->consumed)
            {
                break;
            }
        }
    }
    scene->walking = false;
    tb_scene_settle(scene);
}

void tb_scene_fixed_update(tb_scene *scene, double seconds)
{
    const tb_scene_walk walk = {TB_SCENE_CALL_FIXED_UPDATE, seconds, NULL};
    tb_scene_call_all(scene, &walk);
}

void tb_scene_update(tb_scene *scene, double seconds)
{
    const tb_scene_walk walk = {TB_SCENE_CALL_UPDATE, seconds, NULL};
    tb_scene_call_all(scene, &walk);
}

void tb_scene_late_update(tb_scene *scene, double seconds)
{
    const tb_scene_walk walk = {TB_SCENE_CALL_LATE_UPDATE, seconds, NULL};
    tb_scene_call_all(scene, &walk);
}

bool tb_scene_input(tb_scene *scene, tb_scene_input_event *event)
{
    TB_ASSERT(event != NULL && event->action != NULL);
    TB_ASSERT(event->values != NULL || event->count == 0);
    if (event->consumed)
    {
        return true;
    }
    const tb_scene_walk walk = {TB_SCENE_CALL_INPUT, 0.0, event};
    tb_scene_call_all(scene, &walk);
    return event->consumed;
}

/* ---------------------------------------------------------------------------
 * Enabling and pausing.
 * ------------------------------------------------------------------------- */

/* What an actor or its scene is told. */
typedef enum tb_scene_notice
{
    TB_SCENE_NOTICE_ENABLED,
    TB_SCENE_NOTICE_DISABLED,
    TB_SCENE_NOTICE_PAUSED,
    TB_SCENE_NOTICE_RESUMED
} tb_scene_notice;

static tb_scene_hook_function *tb_scene_notice_hook(const tb_scene_behavior *behavior,
                                                    tb_scene_notice notice)
{
    switch (notice)
    {
    case TB_SCENE_NOTICE_ENABLED:
        return behavior->enabled;
    case TB_SCENE_NOTICE_DISABLED:
        return behavior->disabled;
    case TB_SCENE_NOTICE_PAUSED:
        return behavior->paused;
    case TB_SCENE_NOTICE_RESUMED:
        return behavior->resumed;
    }
    return NULL;
}

/* Tells each attachment that is ready, and chosen when `chosen` is not NULL,
 * in the order they entered or its reverse. */
static void tb_scene_tell(tb_scene *scene, tb_scene_notice notice, const bool *chosen, bool reverse)
{
    const bool walking = scene->walking;
    const size_t count = scene->attachment_count;
    scene->walking = true;
    for (size_t step = 0; step < count; step++)
    {
        const size_t index = reverse ? count - 1 - step : step;
        const tb_scene_attachment attachment = scene->attachments[index];
        if (!attachment.attached || !attachment.ready || (chosen != NULL && !chosen[index]))
        {
            continue;
        }
        const tb_scene_behavior *const behavior = &scene->behaviors[attachment.behavior];
        tb_scene_hook_function *const hook = tb_scene_notice_hook(behavior, notice);
        if (hook != NULL)
        {
            hook(behavior->context, attachment.state);
        }
    }
    scene->walking = walking;
    if (!walking)
    {
        tb_scene_settle(scene);
    }
}

void tb_actor_set_enabled(tb_scene *scene, tb_actor actor, bool enabled)
{
    TB_ASSERT(scene != NULL && tb_scene_alive(scene, actor));
    tb_data_node *const node = scene->actors[actor.index].node;
    if (!scene->started || scene->attachment_count == 0)
    {
        tb_data_set_bool(tb_data_put(node, "enabled"), enabled);
        return;
    }
    /* Which attachments' actors change, under the one set. */
    const size_t count = scene->attachment_count;
    bool *const changed = (bool *)tb_blocks_calloc(&scene->blocks, count, sizeof(bool));
    for (size_t index = 0; index < count; index++)
    {
        const tb_scene_attachment *const attachment = &scene->attachments[index];
        changed[index] = attachment->attached &&
                         tb_scene_under(scene, attachment->actor.index, actor.index) &&
                         tb_actor_enabled(scene, attachment->actor);
    }
    tb_data_set_bool(tb_data_put(node, "enabled"), enabled);
    bool any = false;
    for (size_t index = 0; index < count; index++)
    {
        const tb_scene_attachment *const attachment = &scene->attachments[index];
        const bool under =
            attachment->attached && tb_scene_under(scene, attachment->actor.index, actor.index);
        const bool now = under && tb_actor_enabled(scene, attachment->actor);
        changed[index] = under && changed[index] != now;
        any = any || changed[index];
    }
    if (any)
    {
        /* Disabled children first; enabled top down. */
        tb_scene_tell(scene, enabled ? TB_SCENE_NOTICE_ENABLED : TB_SCENE_NOTICE_DISABLED, changed,
                      !enabled);
    }
    tb_blocks_free(&scene->blocks, changed);
}

void tb_scene_set_paused(tb_scene *scene, bool paused)
{
    TB_ASSERT(scene != NULL);
    if (scene->paused == paused)
    {
        return;
    }
    scene->paused = paused;
    if (scene->started)
    {
        tb_scene_tell(scene, paused ? TB_SCENE_NOTICE_PAUSED : TB_SCENE_NOTICE_RESUMED, NULL,
                      false);
    }
}

bool tb_scene_paused(const tb_scene *scene)
{
    TB_ASSERT(scene != NULL);
    return scene->paused;
}

void tb_scene_stop(tb_scene *scene)
{
    TB_ASSERT(scene != NULL && !scene->walking);
    if (!scene->started)
    {
        return;
    }
    tb_scene_run_leave(scene, TB_ACTOR_NONE);
    /* What the leaves queued has nothing left to run on. */
    scene->removal_count = 0;
    scene->spawned_count = 0;
    scene->attachment_count = 0;
    scene->started = false;
}

void tb_scene_run_release(tb_scene *scene)
{
    tb_blocks_free(&scene->blocks, scene->attachments);
    tb_blocks_free(&scene->blocks, scene->removals);
    tb_blocks_free(&scene->blocks, scene->spawned);
    scene->attachments = NULL;
    scene->removals = NULL;
    scene->spawned = NULL;
}
