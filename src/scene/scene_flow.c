/* The scenes that run, and a project's flow between them. */
#include "badger/scene.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include "scene_internal.h"

struct tb_scene_stack
{
    tb_scene **scenes; /* bottom first */
    size_t count;
    size_t capacity;
    /* What every scene it is given runs. */
    tb_scene_behavior behaviors[TB_SCENE_MOST_BEHAVIORS];
    size_t behavior_count;
};

bool tb_scene_stack_add_behavior(tb_scene_stack *stack, const tb_scene_behavior *behavior)
{
    TB_ASSERT(stack != NULL && behavior != NULL);
    if (stack->behavior_count == TB_SCENE_MOST_BEHAVIORS)
    {
        return false;
    }
    stack->behaviors[stack->behavior_count] = *behavior;
    stack->behavior_count++;
    return true;
}

tb_scene_result tb_scene_stack_remove_behavior(tb_scene_stack *stack, const char *component)
{
    TB_ASSERT(stack != NULL && component != NULL);
    size_t found = 0;

    while (found < stack->behavior_count &&
           !tb_str_equal(stack->behaviors[found].component, component))
    {
        found++;
    }
    if (found == stack->behavior_count)
    {
        return TB_SCENE_NOT_FOUND;
    }
    for (size_t index = 0; index < stack->count; index++)
    {
        if (tb_scene_holds_behavior(stack->scenes[index], &stack->behaviors[found]))
        {
            return TB_SCENE_IN_USE;
        }
    }
    /* The others keep the order they were added in. */
    for (size_t index = found; index + 1 < stack->behavior_count; index++)
    {
        stack->behaviors[index] = stack->behaviors[index + 1];
    }
    stack->behavior_count--;
    stack->behaviors[stack->behavior_count] = TB_LITERAL(tb_scene_behavior){0};
    return TB_SCENE_OK;
}

tb_scene_stack *tb_scene_stack_create(void)
{
    return (tb_scene_stack *)tb_calloc(1, sizeof(tb_scene_stack));
}

static void tb_scene_stack_drop_all(tb_scene_stack *stack);

void tb_scene_stack_destroy(tb_scene_stack *stack)
{
    if (stack == NULL)
    {
        return;
    }
    tb_scene_stack_drop_all(stack);
    tb_free(stack->scenes);
    tb_free(stack);
}

/* Destroys every scene, top first, without resuming those under it: they
 * are going too. */
static void tb_scene_stack_drop_all(tb_scene_stack *stack)
{
    while (stack->count > 0)
    {
        stack->count--;
        tb_scene_destroy(stack->scenes[stack->count]);
        stack->scenes[stack->count] = NULL;
    }
}

/* Pauses each scene an overlay covers, and resumes each it no longer does. */
static void tb_scene_stack_cover(tb_scene_stack *stack)
{
    for (size_t index = 0; index < stack->count; index++)
    {
        tb_scene_set_paused(stack->scenes[index], tb_scene_stack_paused(stack, index));
    }
}

/* Whether a scene can take every behavior of the stack: one started has
 * what it runs already. */
static bool tb_scene_stack_fits(const tb_scene_stack *stack, const tb_scene *scene)
{
    return tb_scene_started(scene) ||
           scene->behavior_count + stack->behavior_count <= TB_SCENE_MOST_BEHAVIORS;
}

tb_scene_result tb_scene_stack_push(tb_scene_stack *stack, tb_scene *scene)
{
    TB_ASSERT(stack != NULL && scene != NULL);
    if (!tb_scene_stack_fits(stack, scene))
    {
        return TB_SCENE_TOO_LARGE;
    }
    if (stack->count == stack->capacity)
    {
        stack->capacity = stack->capacity == 0 ? 4 : stack->capacity * 2;
        stack->scenes =
            (tb_scene **)tb_realloc_array(stack->scenes, stack->capacity, sizeof(tb_scene *));
    }
    stack->scenes[stack->count] = scene;
    stack->count++;
    if (!tb_scene_started(scene))
    {
        for (size_t index = 0; index < stack->behavior_count; index++)
        {
            const bool added = tb_scene_add_behavior(scene, &stack->behaviors[index]);
            TB_ASSERT_MSG(added, "room for the stack's behaviors was made sure of");
            (void)added;
        }
        tb_scene_start(scene);
    }
    tb_scene_stack_cover(stack);
    return TB_SCENE_OK;
}

bool tb_scene_stack_pop(tb_scene_stack *stack)
{
    TB_ASSERT(stack != NULL);
    if (stack->count == 0)
    {
        return false;
    }
    stack->count--;
    tb_scene_destroy(stack->scenes[stack->count]);
    stack->scenes[stack->count] = NULL;
    tb_scene_stack_cover(stack);
    return true;
}

tb_scene_result tb_scene_stack_replace(tb_scene_stack *stack, tb_scene *scene)
{
    TB_ASSERT(stack != NULL && scene != NULL);
    if (!tb_scene_stack_fits(stack, scene))
    {
        return TB_SCENE_TOO_LARGE;
    }
    tb_scene_stack_drop_all(stack);
    return tb_scene_stack_push(stack, scene);
}

size_t tb_scene_stack_count(const tb_scene_stack *stack)
{
    TB_ASSERT(stack != NULL);
    return stack->count;
}

tb_scene *tb_scene_stack_at(const tb_scene_stack *stack, size_t index)
{
    TB_ASSERT(stack != NULL && index < stack->count);
    return stack->scenes[index];
}

bool tb_scene_stack_paused(const tb_scene_stack *stack, size_t index)
{
    TB_ASSERT(stack != NULL && index < stack->count);
    for (size_t above = index + 1; above < stack->count; above++)
    {
        if (tb_str_equal(tb_scene_role(stack->scenes[above]), "overlay"))
        {
            return true;
        }
    }
    return false;
}

void tb_scene_stack_update(tb_scene_stack *stack, double seconds)
{
    TB_ASSERT(stack != NULL);
    for (size_t index = 0; index < stack->count; index++)
    {
        if (!tb_scene_stack_paused(stack, index))
        {
            tb_scene_update(stack->scenes[index], seconds);
        }
    }
}

void tb_scene_stack_fixed_update(tb_scene_stack *stack, double seconds)
{
    TB_ASSERT(stack != NULL);
    for (size_t index = 0; index < stack->count; index++)
    {
        if (!tb_scene_stack_paused(stack, index))
        {
            tb_scene_fixed_update(stack->scenes[index], seconds);
        }
    }
}

void tb_scene_stack_late_update(tb_scene_stack *stack, double seconds)
{
    TB_ASSERT(stack != NULL);
    for (size_t index = 0; index < stack->count; index++)
    {
        if (!tb_scene_stack_paused(stack, index))
        {
            tb_scene_late_update(stack->scenes[index], seconds);
        }
    }
}

bool tb_scene_stack_input(tb_scene_stack *stack, tb_scene_input_event *event)
{
    TB_ASSERT(stack != NULL && event != NULL);
    for (size_t above = stack->count; above > 0; above--)
    {
        if (!tb_scene_stack_paused(stack, above - 1) &&
            tb_scene_input(stack->scenes[above - 1], event))
        {
            return true;
        }
    }
    return event->consumed;
}

/* ---------------------------------------------------------------------------
 * The flow.
 * ------------------------------------------------------------------------- */

struct tb_flow
{
    tb_data_node *states;
    const char *state;     /* the state's key, in the project's document */
    tb_data_node *current; /* the state's object */
    double elapsed;        /* seconds in the state */
};

/* A state by name, or NULL. */
static tb_data_node *tb_flow_find(const tb_flow *flow, const char *name, const char **key)
{
    for (size_t index = 0; index < tb_data_count(flow->states); index++)
    {
        if (tb_str_equal(tb_data_key_at(flow->states, index), name))
        {
            *key = tb_data_key_at(flow->states, index);
            return tb_data_at(flow->states, index);
        }
    }
    return NULL;
}

bool tb_flow_create(tb_data_document *project, tb_flow **flow)
{
    tb_data_node *const root = tb_data_root(project);
    const tb_data_node *const initial = tb_data_find(root, "flow.initial");
    tb_data_node *const states = tb_data_find(root, "flow.states");
    tb_flow *made = NULL;
    const char *key = NULL;
    tb_data_node *state = NULL;

    TB_ASSERT(flow != NULL);
    *flow = NULL;
    if (initial == NULL || states == NULL || tb_data_string(initial, NULL)[0] == '\0')
    {
        return false;
    }
    made = (tb_flow *)tb_calloc(1, sizeof(tb_flow));
    made->states = states;
    state = tb_flow_find(made, tb_data_string(initial, NULL), &key);
    if (state == NULL)
    {
        /* A checked project's initial state is one of its states. */
        tb_free(made);
        return false;
    }
    made->state = key;
    made->current = state;
    *flow = made;
    return true;
}

void tb_flow_destroy(tb_flow *flow)
{
    tb_free(flow);
}

const char *tb_flow_state(const tb_flow *flow)
{
    TB_ASSERT(flow != NULL);
    return flow->state;
}

const char *tb_flow_scene(const tb_flow *flow)
{
    TB_ASSERT(flow != NULL);
    return tb_data_string(tb_data_get(flow->current, "scene"), NULL);
}

/* Go by a transition, and say where to. */
static bool tb_flow_take(tb_flow *flow, const tb_data_node *transition, tb_flow_change *change)
{
    const char *key = NULL;
    tb_data_node *const state =
        tb_flow_find(flow, tb_data_string(tb_data_get(transition, "to"), NULL), &key);
    const tb_data_node *const fade = tb_data_get(transition, "fade");

    if (state == NULL)
    {
        return false;
    }
    flow->state = key;
    flow->current = state;
    flow->elapsed = 0.0;
    if (change != NULL)
    {
        *change = TB_LITERAL(tb_flow_change){
            .state = key,
            .scene = tb_flow_scene(flow),
            .fade = fade != NULL ? tb_data_float(tb_data_get(fade, "duration")) : 0.0,
            .easing = fade != NULL ? tb_data_string(tb_data_get(fade, "easing"), NULL) : "smooth",
            .color = {0.0, 0.0, 0.0, 1.0}};
        if (fade != NULL)
        {
            (void)tb_data_floats(tb_data_get(fade, "color"), change->color, 4);
        }
    }
    return true;
}

bool tb_flow_send(tb_flow *flow, const char *event, tb_flow_change *change)
{
    const tb_data_node *transitions = NULL;

    TB_ASSERT(flow != NULL && event != NULL);
    transitions = tb_data_get(flow->current, "transitions");
    for (size_t index = 0; transitions != NULL && index < tb_data_count(transitions); index++)
    {
        const tb_data_node *const transition = tb_data_at(transitions, index);
        if (tb_str_equal(tb_data_string(tb_data_get(transition, "on"), NULL), event))
        {
            return tb_flow_take(flow, transition, change);
        }
    }
    return false;
}

bool tb_flow_update(tb_flow *flow, double seconds, tb_flow_change *change)
{
    const tb_data_node *transitions = NULL;

    TB_ASSERT(flow != NULL && seconds >= 0.0);
    flow->elapsed += seconds;
    transitions = tb_data_get(flow->current, "transitions");
    for (size_t index = 0; transitions != NULL && index < tb_data_count(transitions); index++)
    {
        const tb_data_node *const transition = tb_data_at(transitions, index);
        if (tb_str_equal(tb_data_string(tb_data_get(transition, "on"), NULL), "timeout") &&
            flow->elapsed >= tb_data_float(tb_data_get(transition, "after")))
        {
            return tb_flow_take(flow, transition, change);
        }
    }
    return false;
}
