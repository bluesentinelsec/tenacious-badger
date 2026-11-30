/** @file scene.h
 * @brief Scenes at run time: a `badger-scene` file made into a tree of
 * actors, its instances placed and their overrides applied, its base scene
 * extended; a stack of scenes; and a project's flow between them.
 *
 * A scene file is a document of the data model (badger/data.h,
 * `docs/data-model.md`). Loading one makes a **scene**: every actor, those
 * of the scenes it places as prefabs (`instance`) and of the scene it
 * `extends` included, in one tree, each actor's children in the order of
 * their `order` and then their ID. An actor is a handle, which goes stale
 * when its actor is removed, as an entity of an ECS does; the scene is the
 * representation an ECS can be built from later, and keeps each component
 * as the document's node of it.
 *
 * A **scene stack** holds the scenes that run: one replaced by the next, or
 * an overlay pushed over another, which pauses what is under it. A
 * **flow** is a project's scenes as states, moved between by events and
 * timeouts, which says what the stack is to show next.
 *
 * @par Threading
 * Externally synchronized: a scene, a stack and a flow are each used by one
 * thread at a time, the game loop's. The registry and the VFS they load
 * through are only read.
 */
#ifndef TB_SCENE_H
#define TB_SCENE_H

#include "badger/api.h"
#include "badger/data.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_vfs;

/** @brief Why a scene could not be made. */
typedef enum tb_scene_result
{
    TB_SCENE_OK,      /**< Success. */
    TB_SCENE_INVALID, /**< A file has errors, or an override names nothing; see the diagnostics. */
    TB_SCENE_NOT_FOUND, /**< A scene file is not in the VFS. */
    TB_SCENE_TOO_DEEP   /**< Scenes place or extend one another in a cycle, or more than 16 deep. */
} tb_scene_result;

/** @brief Scenes placed or extended within one another at most. */
#define TB_SCENE_MOST_NESTING 16

/** @brief An actor of a scene: an index and the generation it was made in. */
typedef struct tb_actor
{
    uint32_t index;      /**< Its place in the scene, from 1; 0 is no actor. */
    uint32_t generation; /**< Which actor of that place it is. */
} tb_actor;

/** @brief No actor. */
#define TB_ACTOR_NONE ((tb_actor){0, 0})

/** @brief A scene made from its file. Opaque. */
typedef struct tb_scene tb_scene;

/** @brief How to load a scene. Zero-initialize for the run stage. */
typedef struct tb_scene_options
{
    tb_data_stage stage; /**< What its files are checked for. */
} tb_scene_options;

/**
 * @brief Load a scene, and the scenes it places and extends, into a tree of actors.
 *
 * Each file is checked as tb_data_load() checks it. An instance's actors
 * become its actor's children, before its own; then each of its
 * `overrides`, `"<actor path>/<component>.<field>": value`, sets a value of
 * the instance's; an override that names no actor, component or field is
 * an error. A scene that extends a base has the base's actors, and its own
 * merged into them by ID: an actor of the same ID takes its name, order,
 * `enabled` and tags, the base's components it does not name, and its
 * children merged the same way.
 * @param registry Required; it must outlive the scene.
 * @param vfs Required; where the scene and those it names are read from, and
 * where the resources they name must be.
 * @param path The scene's VFS path, `/Game/Scenes/title.scene.json`.
 * @param options Optional. @param[out] scene Required; the scene, or NULL on failure.
 * @param diagnostics Optional.
 * @return OK, INVALID, NOT_FOUND, or TOO_DEEP.
 */
TB_API tb_scene_result tb_scene_load(const tb_data_registry *registry, struct tb_vfs *vfs,
                                     const char *path, const tb_scene_options *options,
                                     tb_scene **scene, tb_data_diagnostics *diagnostics);

/** @brief Release a scene. @param scene A scene, or NULL to do nothing. */
TB_API void tb_scene_destroy(tb_scene *scene);

/** @brief The scene's path, as it was loaded. @param scene Required. */
TB_API const char *tb_scene_path(const tb_scene *scene);

/**
 * @brief The scene's own values, its base's where it extends one: `world`,
 * `environment`, `camera` and the rest of its file, actors included.
 * @param scene Required. @return The root; it lives as long as the scene.
 */
TB_API tb_data_node *tb_scene_root(tb_scene *scene);

/** @brief The scene's `role`: `"level"`, `"overlay"`. @param scene Required. */
TB_API const char *tb_scene_role(const tb_scene *scene);

/** @brief Actors in the scene, at every depth. @param scene Required. */
TB_API size_t tb_scene_actor_count(const tb_scene *scene);

/**
 * @brief An actor by its path of IDs, `ship/gun`, through instances too.
 * @param scene Required. @param path Required.
 * @return The actor, or #TB_ACTOR_NONE.
 */
TB_API tb_actor tb_scene_find(const tb_scene *scene, const char *path);

/**
 * @brief The first actor at the top of the scene, or the first child of an actor.
 * @param scene Required. @param parent An actor, or #TB_ACTOR_NONE for the top.
 * @return The actor, or #TB_ACTOR_NONE when there is none.
 */
TB_API tb_actor tb_scene_first_child(const tb_scene *scene, tb_actor parent);

/**
 * @brief The actor after one among its siblings, in their order.
 * @param scene Required. @param actor An actor of the scene.
 * @return The next, or #TB_ACTOR_NONE.
 */
TB_API tb_actor tb_scene_next_sibling(const tb_scene *scene, tb_actor actor);

/**
 * @brief An actor's parent. @param scene Required. @param actor An actor of the scene.
 * @return Its parent, or #TB_ACTOR_NONE at the top.
 */
TB_API tb_actor tb_scene_parent(const tb_scene *scene, tb_actor actor);

/**
 * @brief Whether a handle is #TB_ACTOR_NONE, as a search that found nothing gives.
 * @param actor Any handle. @par Threading Thread-safe.
 */
TB_API bool tb_actor_is_none(tb_actor actor);

/** @brief Whether a handle names an actor of the scene that is alive. @param scene Required. */
TB_API bool tb_scene_alive(const tb_scene *scene, tb_actor actor);

/** @brief An actor's ID. @param scene Required. @param actor Alive. */
TB_API const char *tb_actor_id(const tb_scene *scene, tb_actor actor);

/** @brief An actor's name. @param scene Required. @param actor Alive. */
TB_API const char *tb_actor_name(const tb_scene *scene, tb_actor actor);

/**
 * @brief Whether an actor is enabled: it and every actor above it.
 * @param scene Required. @param actor Alive.
 */
TB_API bool tb_actor_enabled(const tb_scene *scene, tb_actor actor);

/**
 * @brief Whether an actor has a tag. @param scene Required. @param actor Alive.
 * @param tag Required.
 */
TB_API bool tb_actor_has_tag(const tb_scene *scene, tb_actor actor, const char *tag);

/**
 * @brief An actor's path of IDs from the top of the scene, `ship/gun`.
 * @param scene Required. @param actor Alive.
 * @param buffer Room for it, ended with a NUL, cut short. @param capacity Above 0.
 * @return The path's length, which may be more than was written.
 */
TB_API size_t tb_actor_path(const tb_scene *scene, tb_actor actor, char *buffer, size_t capacity);

/**
 * @brief An actor's components: its `components` object, by key, `"light#rim"`.
 * @param scene Required. @param actor Alive.
 * @return The object; tb_data_get(), tb_data_key_at() and tb_data_node_type()
 * read each component. It lives as long as the actor.
 */
TB_API tb_data_node *tb_actor_components(const tb_scene *scene, tb_actor actor);

/**
 * @brief An actor's component of a key, `"light"` or `"light#rim"`.
 * @param scene Required. @param actor Alive. @param key Required.
 * @return The component, or NULL.
 */
TB_API tb_data_node *tb_actor_component(const tb_scene *scene, tb_actor actor, const char *key);

/**
 * @brief Remove an actor and every actor under it: their handles go stale.
 * @param scene Required. @param actor Alive.
 */
TB_API void tb_scene_remove(tb_scene *scene, tb_actor actor);

/* -------------------------------------------------------------------------
 * The scene stack.
 * ------------------------------------------------------------------------- */

/** @brief The scenes that run, bottom to top. Opaque. */
typedef struct tb_scene_stack tb_scene_stack;

/** @brief Create an empty stack. @return The stack; never NULL. */
TB_API tb_scene_stack *tb_scene_stack_create(void);

/** @brief Release a stack and every scene on it. @param stack A stack, or NULL. */
TB_API void tb_scene_stack_destroy(tb_scene_stack *stack);

/**
 * @brief Put a scene on top, over what is there.
 * @param stack Required. @param scene Required; the stack owns it from now on.
 */
TB_API void tb_scene_stack_push(tb_scene_stack *stack, tb_scene *scene);

/**
 * @brief Take the top scene off and destroy it. @param stack Required.
 * @return false when the stack is empty.
 */
TB_API bool tb_scene_stack_pop(tb_scene_stack *stack);

/**
 * @brief Destroy every scene on the stack and put one in their place, as a
 * flow moves from one state to the next.
 * @param stack Required. @param scene Required; the stack owns it from now on.
 */
TB_API void tb_scene_stack_replace(tb_scene_stack *stack, tb_scene *scene);

/** @brief Scenes on the stack. @param stack Required. */
TB_API size_t tb_scene_stack_count(const tb_scene_stack *stack);

/**
 * @brief A scene by position, from the bottom.
 * @param stack Required. @param index Below tb_scene_stack_count().
 */
TB_API tb_scene *tb_scene_stack_at(const tb_scene_stack *stack, size_t index);

/**
 * @brief Whether a scene of the stack is paused: a scene of role `overlay`
 * is above it, as a pause menu pauses the level under it.
 * @param stack Required. @param index Below tb_scene_stack_count().
 */
TB_API bool tb_scene_stack_paused(const tb_scene_stack *stack, size_t index);

/* -------------------------------------------------------------------------
 * The flow.
 * ------------------------------------------------------------------------- */

/** @brief A project's flow, from one state to the next. Opaque. */
typedef struct tb_flow tb_flow;

/** @brief Where a flow went. */
typedef struct tb_flow_change
{
    const char *state;  /**< The state it is in now; valid as long as the flow. */
    const char *scene;  /**< Its scene's VFS path; valid as long as the flow. */
    double fade;        /**< Seconds of the transition's fade. */
    const char *easing; /**< Its easing: `"smooth"`, `"linear"` or `"cubic"`. */
    double color[4];    /**< The color it fades through. */
} tb_flow_change;

/**
 * @brief Create a project's flow, in its initial state.
 * @param project Required; a `badger-project` document, checked. It must
 * outlive the flow.
 * @param[out] flow Required; the flow, or NULL when the project has no flow
 * (`flow.initial` is empty).
 * @return true with a flow, false without one.
 */
TB_API bool tb_flow_create(tb_data_document *project, tb_flow **flow);

/** @brief Release a flow. @param flow A flow, or NULL. */
TB_API void tb_flow_destroy(tb_flow *flow);

/** @brief The state a flow is in. @param flow Required. */
TB_API const char *tb_flow_state(const tb_flow *flow);

/** @brief The scene of the state a flow is in. @param flow Required. */
TB_API const char *tb_flow_scene(const tb_flow *flow);

/**
 * @brief An event a scene sent, `"play"`, `"next"`: the first of the
 * state's transitions on it is taken.
 * @param flow Required. @param event Required.
 * @param[out] change Optional; where it went, when it went.
 * @return true when it went to another state.
 */
TB_API bool tb_flow_send(tb_flow *flow, const char *event, tb_flow_change *change);

/**
 * @brief Time passed in the state: a transition on `"timeout"` is taken once
 * its `after` seconds have passed since the state was entered.
 * @param flow Required. @param seconds Seconds since the last update; at least 0.
 * @param[out] change Optional, as tb_flow_send().
 * @return true when it went to another state.
 */
TB_API bool tb_flow_update(tb_flow *flow, double seconds, tb_flow_change *change);

/**
 * @brief Name a result: "ok", "too deep".
 * @param result Any value. @return Static; "unknown result" for none.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_scene_result_name(tb_scene_result result);

#endif
