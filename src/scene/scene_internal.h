/* What the parts of a scene share: the tree of actors, and what runs on it.
 * Private to src/scene. */
#ifndef TB_SCENE_INTERNAL_H
#define TB_SCENE_INTERNAL_H

#include "badger/scene.h"

#include "../core/blocks.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct tb_scene_actor
{
    tb_data_node *node;
    uint32_t parent; /* 0 at the top */
    uint32_t first_child;
    uint32_t next_sibling;
    uint32_t generation;
    bool alive;
    const char *id; /* the key it has in its map */
    /* Its components' attachments, made together when it entered. */
    size_t first_attachment;
    size_t attachment_count;
} tb_scene_actor;

/* A component that a behavior serves, on one actor. */
typedef struct tb_scene_attachment
{
    tb_actor actor;
    const char *key; /* the component's, as its actor keeps it */
    size_t behavior; /* in tb_scene::behaviors */
    void *state;     /* what the behavior's attach gave */
    bool ready;      /* its ready was called */
    bool attached;   /* until it is detached */
} tb_scene_attachment;

struct tb_scene
{
    /* Its registry's, copied: where the scene, its actors' slots and what
     * running it keeps come from. Its document's nodes are in the
     * document's arena. */
    tb_blocks blocks;
    tb_data_document *document;
    char *path;
    tb_scene_actor *actors; /* [0] is unused: index 0 is no actor */
    size_t count;           /* slots used, the unused one included */
    size_t capacity;
    size_t alive;
    uint32_t first; /* the first actor at the top */

    /* What spawning loads scenes with, as the scene was loaded. */
    const tb_data_registry *registry;
    struct tb_vfs *vfs;
    tb_data_stage stage;

    /* What runs on the actors (scene_run.c). */
    tb_scene_behavior behaviors[TB_SCENE_MOST_BEHAVIORS];
    size_t behavior_count;
    bool started;
    bool paused;  /* tb_scene_set_paused() */
    bool walking; /* a hook of a walk is being called */
    /* In the order the components entered: the tree's, top down. */
    tb_scene_attachment *attachments;
    size_t attachment_count;
    size_t attachment_capacity;
    /* Actors whose removal waits for the walk to end. */
    tb_actor *removals;
    size_t removal_count;
    size_t removal_capacity;
    /* Actors spawned during a walk, whose subtrees are made ready after it. */
    tb_actor *spawned;
    size_t spawned_count;
    size_t spawned_capacity;
};

/* Marks an actor and every actor under it removed, and unlinks it: what
 * tb_scene_remove() does when nothing runs on the scene. */
void tb_scene_remove_now(tb_scene *scene, tb_actor actor);

/* Whether a scene holds a behavior: one of the same functions for the same
 * component, as a stack gave it. */
bool tb_scene_holds_behavior(const tb_scene *scene, const tb_scene_behavior *behavior);

/* Attaches the behaviors to the components of an actor and every actor
 * under it, top down, then calls their ready, children first. */
void tb_scene_run_enter(tb_scene *scene, tb_actor root);

/* Exits and detaches what runs on an actor and every actor under it, in
 * the reverse of the order they entered. */
void tb_scene_run_leave(tb_scene *scene, tb_actor root);

/* Releases what the run keeps, after tb_scene_stop(). */
void tb_scene_run_release(tb_scene *scene);

#endif
