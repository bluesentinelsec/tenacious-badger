/* Scenes at run time: a scene file made into one tree of actors, with the
 * scenes it places and extends merged in, and handles to its actors. */
#include "badger/scene.h"

#include "scene_internal.h"

#include "../data/data_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <string.h>

/* Bytes of an override's key, and of a path's step, at most. */
#define TB_SCENE_MOST_KEY 256u
/* Actors nested in one another at most, instances and bases included. */
#define TB_SCENE_MOST_DEPTH 256u

/* What one load needs: the files on the way to this one, against cycles. */
typedef struct tb_scene_loader
{
    const tb_data_registry *registry;
    struct tb_vfs *vfs;
    tb_data_stage stage;
    tb_data_diagnostics *diagnostics;
    const char *nesting[TB_SCENE_MOST_NESTING];
    size_t depth;
} tb_scene_loader;

const char *tb_scene_result_name(tb_scene_result result)
{
    switch (result)
    {
    case TB_SCENE_OK:
        return "ok";
    case TB_SCENE_INVALID:
        return "invalid argument";
    case TB_SCENE_NOT_FOUND:
        return "not found";
    case TB_SCENE_TOO_DEEP:
        return "too deep";
    case TB_SCENE_IN_USE:
        return "in use";
    case TB_SCENE_TOO_LARGE:
        return "too large";
    }
    return "unknown result";
}

/* ---------------------------------------------------------------------------
 * Merging documents.
 * ------------------------------------------------------------------------- */

/* A copy of a value put into an object under a key, in place of what it held. */
static void tb_scene_put_copy(tb_data_node *object, const char *key, const tb_data_node *value)
{
    tb_data_set_copy(tb_data_put(object, key), value);
}

/* An object member, made an object when it is not one. */
static tb_data_node *tb_scene_object(tb_data_node *object, const char *key)
{
    tb_data_node *const member = tb_data_put(object, key);
    if (tb_data_node_shape(member) != TB_DATA_OBJECT)
    {
        tb_data_set_object(member);
    }
    return member;
}

/* An actor merged into a map: a new one copied in whole; one of an ID the
 * map has takes the source's own values and components, and merges its
 * children the same way. The merge goes down a level a step, with an
 * explicit stack, as deep as actors nest. */
static void tb_scene_merge_actors(tb_data_node *target_map, const tb_data_node *source_map)
{
    static const char *const own[] = {"name",     "order",     "enabled",    "tags",
                                      "instance", "overrides", "connections"};
    tb_data_node *targets[TB_SCENE_MOST_DEPTH] = {0};
    const tb_data_node *sources[TB_SCENE_MOST_DEPTH] = {0};
    size_t count = 1;

    targets[0] = target_map;
    sources[0] = source_map;
    while (count > 0)
    {
        count--;
        tb_data_node *const into = targets[count];
        const tb_data_node *const from = sources[count];
        for (size_t index = 0; index < tb_data_count(from); index++)
        {
            const char *const key = tb_data_key_at(from, index);
            const tb_data_node *const source = tb_data_at(from, index);
            tb_data_node *const target = tb_data_get(into, key);
            const tb_data_node *components = NULL;
            const tb_data_node *children = NULL;

            if (target == NULL || tb_data_node_shape(target) != TB_DATA_OBJECT ||
                tb_data_node_shape(source) != TB_DATA_OBJECT)
            {
                tb_scene_put_copy(into, key, source);
                continue;
            }
            for (size_t at = 0; at < sizeof(own) / sizeof(own[0]); at++)
            {
                const tb_data_node *const value = tb_data_get(source, own[at]);
                if (value != NULL)
                {
                    tb_scene_put_copy(target, own[at], value);
                }
            }
            components = tb_data_get(source, "components");
            if (components != NULL)
            {
                tb_data_node *const merged = tb_scene_object(target, "components");
                for (size_t at = 0; at < tb_data_count(components); at++)
                {
                    tb_scene_put_copy(merged, tb_data_key_at(components, at),
                                      tb_data_at(components, at));
                }
            }
            children = tb_data_get(source, "children");
            if (children != NULL && count < TB_SCENE_MOST_DEPTH)
            {
                targets[count] = tb_scene_object(target, "children");
                sources[count] = children;
                count++;
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Loading, with instances and bases.
 * ------------------------------------------------------------------------- */

static tb_scene_result tb_scene_load_expanded(tb_scene_loader *loader, const char *path,
                                              tb_data_document **document);

/* An override, `"<actor path>/<component>.<field>": value`, applied to the
 * actors an instance placed under an actor; false when it names nothing. */
static bool tb_scene_override(tb_scene_loader *loader, tb_data_node *children, const char *key,
                              const tb_data_node *value)
{
    char text[TB_SCENE_MOST_KEY] = {0};
    const size_t length = tb_str_length(key);
    size_t slash = 0;
    size_t dot = 0;
    size_t begin = 0;
    tb_data_node *map = children;
    tb_data_node *actor = NULL;
    tb_data_node *field = NULL;

    if (length >= sizeof(text))
    {
        tb_data_diagnostics_add_at(loader->diagnostics, TB_DATA_ERROR, value,
                                   "an override's key is too long", NULL);
        return false;
    }
    memcpy(text, key, length + 1);
    slash = tb_str_rfind_char(text, 0, length, '/');
    dot = slash != TB_STR_NOT_FOUND ? tb_str_find_char(text, slash, length, '.') : TB_STR_NOT_FOUND;
    if (slash == TB_STR_NOT_FOUND || slash == 0 || dot == TB_STR_NOT_FOUND || dot == slash + 1 ||
        dot + 1 == length)
    {
        tb_data_diagnostics_add_at(loader->diagnostics, TB_DATA_ERROR, value,
                                   "expected an override of <actor path>/<component>.<field>", key);
        return false;
    }
    text[slash] = '\0';
    text[dot] = '\0';
    /* The actor, a step of its path at a time. */
    for (size_t index = 0; index <= slash; index++)
    {
        if (text[index] != '/' && text[index] != '\0')
        {
            continue;
        }
        text[index] = '\0';
        actor = map != NULL ? tb_data_get(map, text + begin) : NULL;
        map = actor != NULL ? tb_data_get(actor, "children") : NULL;
        begin = index + 1;
    }
    if (actor == NULL)
    {
        tb_data_diagnostics_add_at(loader->diagnostics, TB_DATA_ERROR, value,
                                   "an override of no actor of the instance", key);
        return false;
    }
    field = tb_data_get(tb_data_get(actor, "components") != NULL ? tb_data_get(actor, "components")
                                                                 : actor,
                        text + slash + 1);
    field = field != NULL ? tb_data_find(field, text + dot + 1) : NULL;
    if (field == NULL)
    {
        tb_data_diagnostics_add_at(loader->diagnostics, TB_DATA_ERROR, value,
                                   "an override of no component's field", key);
        return false;
    }
    tb_data_set_copy(field, value);
    return true;
}

/* An actor's instance: the scene's actors put under it, before its own
 * children, then its overrides applied to them. */
static tb_scene_result tb_scene_place(tb_scene_loader *loader, tb_data_node *actor)
{
    const tb_data_node *const instance = tb_data_get(actor, "instance");
    tb_data_document *placed = NULL;
    tb_data_node *children = NULL;
    tb_data_node *merged = NULL;
    const tb_data_node *overrides = NULL;
    tb_scene_result result = TB_SCENE_OK;

    result = tb_scene_load_expanded(loader, tb_data_string(instance, NULL), &placed);
    if (result != TB_SCENE_OK)
    {
        /* The scene was checked as a reference before: what failed is in it. */
        return result;
    }
    /* The instance's actors first, then the actor's own over them. */
    merged = tb_data_put(actor, "placed");
    tb_data_set_copy(merged, tb_data_get(tb_data_root(placed), "actors"));
    tb_data_document_destroy(placed);
    children = tb_data_get(actor, "children");
    if (children != NULL)
    {
        tb_scene_merge_actors(merged, children);
    }
    tb_data_set_copy(tb_scene_object(actor, "children"), merged);
    (void)tb_data_remove(actor, "placed");
    children = tb_data_get(actor, "children");
    overrides = tb_data_get(actor, "overrides");
    for (size_t index = 0; overrides != NULL && index < tb_data_count(overrides); index++)
    {
        if (!tb_scene_override(loader, children, tb_data_key_at(overrides, index),
                               tb_data_at(overrides, index)))
        {
            result = TB_SCENE_INVALID;
        }
    }
    return result;
}

/* Every actor of a document's own that places a scene, before any is placed,
 * so that the actors an instance brings are not placed twice. */
static tb_scene_result tb_scene_place_all(tb_scene_loader *loader, tb_data_node *actors)
{
    tb_data_node **stack = NULL;
    tb_data_node **placing = NULL;
    size_t count = 0;
    size_t places = 0;
    size_t capacity = 64;
    tb_scene_result result = TB_SCENE_OK;

    stack = (tb_data_node **)tb_blocks_alloc(tb_data_registry_blocks(loader->registry),
                                             capacity * sizeof(*stack));
    placing = (tb_data_node **)tb_blocks_alloc(tb_data_registry_blocks(loader->registry),
                                               capacity * sizeof(*placing));
    stack[count] = actors;
    count++;
    while (count > 0)
    {
        count--;
        tb_data_node *const map = stack[count];
        for (size_t index = 0; index < tb_data_count(map); index++)
        {
            tb_data_node *const actor = tb_data_at(map, index);
            const tb_data_node *const instance = tb_data_get(actor, "instance");
            tb_data_node *const children = tb_data_get(actor, "children");
            if (count + places + 2 > capacity)
            {
                capacity *= 2;
                stack = (tb_data_node **)tb_blocks_realloc_array(
                    tb_data_registry_blocks(loader->registry), stack, capacity, sizeof(*stack));
                placing = (tb_data_node **)tb_blocks_realloc_array(
                    tb_data_registry_blocks(loader->registry), placing, capacity, sizeof(*placing));
            }
            if (instance != NULL && tb_data_string(instance, NULL)[0] != '\0')
            {
                placing[places] = actor;
                places++;
            }
            if (children != NULL)
            {
                stack[count] = children;
                count++;
            }
        }
    }
    for (size_t index = 0; index < places; index++)
    {
        const tb_scene_result placed = tb_scene_place(loader, placing[index]);
        if (placed != TB_SCENE_OK && result == TB_SCENE_OK)
        {
            result = placed;
        }
    }
    tb_blocks_free(tb_data_registry_blocks(loader->registry), placing);
    tb_blocks_free(tb_data_registry_blocks(loader->registry), stack);
    return result;
}

/* A scene that extends a base: the base's actors, with its own merged in. */
static tb_scene_result tb_scene_extend(tb_scene_loader *loader, tb_data_document *document)
{
    tb_data_node *const root = tb_data_root(document);
    const tb_data_node *const extends = tb_data_get(root, "extends");
    tb_data_document *base = NULL;
    tb_data_node *merged = NULL;
    tb_scene_result result = TB_SCENE_OK;

    if (extends == NULL || tb_data_string(extends, NULL)[0] == '\0')
    {
        return TB_SCENE_OK;
    }
    result = tb_scene_load_expanded(loader, tb_data_string(extends, NULL), &base);
    if (result != TB_SCENE_OK)
    {
        /* The scene was checked as a reference before: what failed is in it. */
        return result;
    }
    merged = tb_data_put(root, "based");
    tb_data_set_copy(merged, tb_data_get(tb_data_root(base), "actors"));
    tb_data_document_destroy(base);
    tb_scene_merge_actors(merged, tb_scene_object(root, "actors"));
    tb_data_set_copy(tb_data_get(root, "actors"), merged);
    (void)tb_data_remove(root, "based");
    return TB_SCENE_OK;
}

static tb_scene_result tb_scene_load_expanded(tb_scene_loader *loader, const char *path,
                                              tb_data_document **document)
{
    const tb_data_load_options options = {
        .file_name = path, .format = "badger-scene", .stage = loader->stage, .vfs = loader->vfs};
    tb_data_result loaded = TB_DATA_OK;
    tb_scene_result result = TB_SCENE_OK;

    *document = NULL;
    for (size_t index = 0; index < loader->depth; index++)
    {
        if (tb_str_equal(loader->nesting[index], path))
        {
            tb_data_diagnostics_add(loader->diagnostics, TB_DATA_ERROR, path,
                                    "a scene that places or extends itself", NULL);
            return TB_SCENE_TOO_DEEP;
        }
    }
    if (loader->depth == TB_SCENE_MOST_NESTING)
    {
        tb_data_diagnostics_add(loader->diagnostics, TB_DATA_ERROR, path,
                                "scenes placed or extended too deep", NULL);
        return TB_SCENE_TOO_DEEP;
    }
    if (path[0] != '/')
    {
        tb_data_diagnostics_add(loader->diagnostics, TB_DATA_ERROR, path,
                                "expected a VFS path such as /Game/name", NULL);
        return TB_SCENE_NOT_FOUND;
    }
    loaded = tb_data_load_file(loader->registry, loader->vfs, path + 1, &options, document,
                               loader->diagnostics);
    if (loaded == TB_DATA_NOT_FOUND)
    {
        return TB_SCENE_NOT_FOUND;
    }
    if (loaded != TB_DATA_OK)
    {
        return TB_SCENE_INVALID;
    }
    loader->nesting[loader->depth] = path;
    loader->depth++;
    result = tb_scene_place_all(loader, tb_scene_object(tb_data_root(*document), "actors"));
    if (result == TB_SCENE_OK)
    {
        result = tb_scene_extend(loader, *document);
    }
    loader->depth--;
    if (result != TB_SCENE_OK)
    {
        tb_data_document_destroy(*document);
        *document = NULL;
    }
    return result;
}

/* ---------------------------------------------------------------------------
 * The tree of actors.
 * ------------------------------------------------------------------------- */

typedef struct tb_scene_sibling
{
    int64_t order;
    const char *id;
    tb_data_node *node;
} tb_scene_sibling;

static int tb_scene_compare_siblings(const void *left, const void *right, void *context)
{
    const tb_scene_sibling *const a = (const tb_scene_sibling *)left;
    const tb_scene_sibling *const b = (const tb_scene_sibling *)right;
    (void)context;
    if (a->order != b->order)
    {
        return a->order < b->order ? -1 : 1;
    }
    return tb_str_compare(a->id, b->id);
}

static uint32_t tb_scene_new_actor(tb_scene *scene, tb_data_node *node, const char *id,
                                   uint32_t parent)
{
    if (scene->count == scene->capacity)
    {
        scene->capacity *= 2;
        scene->actors = (tb_scene_actor *)tb_blocks_realloc_array(
            &scene->blocks, scene->actors, scene->capacity, sizeof(tb_scene_actor));
    }
    scene->actors[scene->count] = TB_LITERAL(tb_scene_actor){
        .node = node, .parent = parent, .generation = 1, .alive = true, .id = id};
    scene->count++;
    scene->alive++;
    return (uint32_t)(scene->count - 1);
}

/* The actors of a map, as children of an actor (0 for the top), in order;
 * returns the first. */
static uint32_t tb_scene_add_children(tb_scene *scene, tb_data_node *map, uint32_t parent)
{
    const size_t count = tb_data_count(map);
    tb_scene_sibling *siblings = NULL;
    uint32_t first = 0;
    uint32_t previous = 0;

    if (count == 0)
    {
        return 0;
    }
    siblings = (tb_scene_sibling *)tb_blocks_alloc(&scene->blocks, count * sizeof(*siblings));
    for (size_t index = 0; index < count; index++)
    {
        tb_data_node *const actor = tb_data_at(map, index);
        const tb_data_node *const order = tb_data_get(actor, "order");
        siblings[index] =
            TB_LITERAL(tb_scene_sibling){.order = order != NULL ? tb_data_int(order) : 0,
                                         .id = tb_data_key_at(map, index),
                                         .node = actor};
    }
    tb_sort(siblings, count, sizeof(*siblings), tb_scene_compare_siblings, NULL);
    for (size_t index = 0; index < count; index++)
    {
        const uint32_t made =
            tb_scene_new_actor(scene, siblings[index].node, siblings[index].id, parent);
        if (previous == 0)
        {
            first = made;
        }
        else
        {
            scene->actors[previous].next_sibling = made;
        }
        previous = made;
    }
    tb_blocks_free(&scene->blocks, siblings);
    return first;
}

/* Every actor, breadth first, each map's actors made together so that their
 * order is kept. */
static void tb_scene_build(tb_scene *scene)
{
    tb_data_node *const actors = tb_data_get(tb_data_root(scene->document), "actors");

    scene->capacity = 64;
    scene->actors =
        (tb_scene_actor *)tb_blocks_calloc(&scene->blocks, scene->capacity, sizeof(tb_scene_actor));
    scene->count = 1;
    if (actors == NULL)
    {
        return;
    }
    scene->first = tb_scene_add_children(scene, actors, 0);
    for (size_t index = 1; index < scene->count; index++)
    {
        tb_data_node *const children = tb_data_get(scene->actors[index].node, "children");
        if (children != NULL)
        {
            scene->actors[index].first_child =
                tb_scene_add_children(scene, children, (uint32_t)index);
        }
    }
}

tb_scene_result tb_scene_load(const tb_data_registry *registry, struct tb_vfs *vfs,
                              const char *path, const tb_scene_options *options, tb_scene **scene,
                              tb_data_diagnostics *diagnostics)
{
    tb_scene_loader loader = {0};
    tb_data_document *document = NULL;
    tb_scene_result result = TB_SCENE_OK;

    TB_ASSERT(registry != NULL && vfs != NULL && path != NULL && scene != NULL);
    *scene = NULL;
    loader =
        TB_LITERAL(tb_scene_loader){.registry = registry,
                                    .vfs = vfs,
                                    .stage = options != NULL ? options->stage : TB_DATA_STAGE_RUN,
                                    .diagnostics = diagnostics};
    result = tb_scene_load_expanded(&loader, path, &document);
    if (result != TB_SCENE_OK)
    {
        return result;
    }
    /* What was merged in is described again, and filled in, by its types;
     * an error only the merged scene has, such as an override of the wrong
     * kind, is found here. */
    if (tb_data_check_document(document, TB_TEMPORARY(tb_data_load_options, .stage = loader.stage),
                               diagnostics) != TB_DATA_OK)
    {
        tb_data_document_destroy(document);
        return TB_SCENE_INVALID;
    }
    /* A scene is made with a registry, and takes its memory where the
     * registry takes its own. */
    const tb_blocks *const blocks = tb_data_registry_blocks(registry);
    *scene = (tb_scene *)tb_blocks_calloc(blocks, 1, sizeof(tb_scene));
    (*scene)->blocks = *blocks;
    (*scene)->document = document;
    (*scene)->path = tb_blocks_copy_string(blocks, path);
    (*scene)->registry = registry;
    (*scene)->vfs = vfs;
    (*scene)->stage = loader.stage;
    tb_scene_build(*scene);
    return TB_SCENE_OK;
}

void tb_scene_destroy(tb_scene *scene)
{
    if (scene == NULL)
    {
        return;
    }
    tb_scene_stop(scene);
    tb_scene_run_release(scene);
    tb_data_document_destroy(scene->document);
    tb_blocks_free(&scene->blocks, scene->path);
    tb_blocks_free(&scene->blocks, scene->actors);
    /* The scene is itself a block of its memory: a copy outlives it. */
    const tb_blocks blocks = scene->blocks;
    tb_blocks_free(&blocks, scene);
}

const char *tb_scene_path(const tb_scene *scene)
{
    TB_ASSERT(scene != NULL);
    return scene->path;
}

tb_data_node *tb_scene_root(tb_scene *scene)
{
    TB_ASSERT(scene != NULL);
    return tb_data_root(scene->document);
}

const char *tb_scene_role(const tb_scene *scene)
{
    TB_ASSERT(scene != NULL);
    return tb_data_string(tb_data_get(tb_data_root(scene->document), "role"), NULL);
}

size_t tb_scene_actor_count(const tb_scene *scene)
{
    TB_ASSERT(scene != NULL);
    return scene->alive;
}

bool tb_actor_is_none(tb_actor actor)
{
    return actor.index == 0;
}

bool tb_scene_alive(const tb_scene *scene, tb_actor actor)
{
    TB_ASSERT(scene != NULL);
    return actor.index > 0 && actor.index < scene->count && scene->actors[actor.index].alive &&
           scene->actors[actor.index].generation == actor.generation;
}

static tb_actor tb_scene_handle(const tb_scene *scene, uint32_t index)
{
    if (index == 0)
    {
        return TB_ACTOR_NONE;
    }
    return TB_LITERAL(tb_actor){index, scene->actors[index].generation};
}

static const tb_scene_actor *tb_scene_actor_of(const tb_scene *scene, tb_actor actor)
{
    TB_ASSERT(tb_scene_alive(scene, actor));
    return &scene->actors[actor.index];
}

tb_actor tb_scene_first_child(const tb_scene *scene, tb_actor parent)
{
    TB_ASSERT(scene != NULL);
    if (parent.index == 0)
    {
        return tb_scene_handle(scene, scene->first);
    }
    return tb_scene_handle(scene, tb_scene_actor_of(scene, parent)->first_child);
}

tb_actor tb_scene_next_sibling(const tb_scene *scene, tb_actor actor)
{
    TB_ASSERT(scene != NULL);
    return tb_scene_handle(scene, tb_scene_actor_of(scene, actor)->next_sibling);
}

tb_actor tb_scene_parent(const tb_scene *scene, tb_actor actor)
{
    TB_ASSERT(scene != NULL);
    return tb_scene_handle(scene, tb_scene_actor_of(scene, actor)->parent);
}

tb_actor tb_scene_find(const tb_scene *scene, const char *path)
{
    char step[TB_SCENE_MOST_KEY] = {0};
    const size_t length = tb_str_length(path);
    size_t begin = 0;
    uint32_t at = 0;

    TB_ASSERT(scene != NULL && path != NULL);
    while (begin <= length)
    {
        size_t end = tb_str_find_char(path, begin, length, '/');
        uint32_t child = 0;
        if (end == TB_STR_NOT_FOUND)
        {
            end = length;
        }
        if (end - begin >= sizeof(step) || end == begin)
        {
            return TB_ACTOR_NONE;
        }
        memcpy(step, path + begin, end - begin);
        step[end - begin] = '\0';
        child = at == 0 ? scene->first : scene->actors[at].first_child;
        while (child != 0 && !tb_str_equal(scene->actors[child].id, step))
        {
            child = scene->actors[child].next_sibling;
        }
        if (child == 0)
        {
            return TB_ACTOR_NONE;
        }
        at = child;
        begin = end + 1;
    }
    return tb_scene_handle(scene, at);
}

const char *tb_actor_id(const tb_scene *scene, tb_actor actor)
{
    TB_ASSERT(scene != NULL);
    return tb_scene_actor_of(scene, actor)->id;
}

const char *tb_actor_name(const tb_scene *scene, tb_actor actor)
{
    TB_ASSERT(scene != NULL);
    return tb_data_string(tb_data_get(tb_scene_actor_of(scene, actor)->node, "name"), NULL);
}

bool tb_actor_enabled(const tb_scene *scene, tb_actor actor)
{
    uint32_t at = 0;

    TB_ASSERT(scene != NULL);
    at = actor.index;
    (void)tb_scene_actor_of(scene, actor);
    while (at != 0)
    {
        const tb_data_node *const enabled = tb_data_get(scene->actors[at].node, "enabled");
        if (enabled != NULL && !tb_data_bool(enabled))
        {
            return false;
        }
        at = scene->actors[at].parent;
    }
    return true;
}

bool tb_actor_has_tag(const tb_scene *scene, tb_actor actor, const char *tag)
{
    const tb_data_node *tags = NULL;

    TB_ASSERT(scene != NULL && tag != NULL);
    tags = tb_data_get(tb_scene_actor_of(scene, actor)->node, "tags");
    for (size_t index = 0; tags != NULL && index < tb_data_count(tags); index++)
    {
        if (tb_str_equal(tb_data_string(tb_data_at(tags, index), NULL), tag))
        {
            return true;
        }
    }
    return false;
}

size_t tb_actor_path(const tb_scene *scene, tb_actor actor, char *buffer, size_t capacity)
{
    uint32_t chain[TB_SCENE_MOST_DEPTH] = {0};
    size_t depth = 0;
    size_t used = 0;

    TB_ASSERT(scene != NULL && buffer != NULL && capacity > 0);
    buffer[0] = '\0';
    for (uint32_t at = tb_scene_actor_of(scene, actor) != NULL ? actor.index : 0;
         at != 0 && depth < TB_SCENE_MOST_DEPTH; at = scene->actors[at].parent)
    {
        chain[depth] = at;
        depth++;
    }
    for (size_t index = depth; index > 0; index--)
    {
        const char *const id = scene->actors[chain[index - 1]].id;
        const size_t length = tb_str_length(id);
        for (size_t at = 0; at <= length; at++)
        {
            const char c = at < length ? id[at] : '/';
            if (at == length && index == 1)
            {
                break;
            }
            if (used + 1 < capacity)
            {
                buffer[used] = c;
                buffer[used + 1] = '\0';
            }
            used++;
        }
    }
    return used;
}

tb_data_node *tb_actor_components(const tb_scene *scene, tb_actor actor)
{
    TB_ASSERT(scene != NULL);
    return tb_data_get(tb_scene_actor_of(scene, actor)->node, "components");
}

tb_data_node *tb_actor_component(const tb_scene *scene, tb_actor actor, const char *key)
{
    tb_data_node *const components = tb_actor_components(scene, actor);
    TB_ASSERT(key != NULL);
    return components != NULL ? tb_data_get(components, key) : NULL;
}

void tb_scene_remove_now(tb_scene *scene, tb_actor actor)
{
    tb_scene_actor *removed = NULL;
    uint32_t *link = NULL;

    TB_ASSERT(scene != NULL && tb_scene_alive(scene, actor));
    removed = &scene->actors[actor.index];
    /* Out of its siblings. */
    link = removed->parent == 0 ? &scene->first : &scene->actors[removed->parent].first_child;
    while (*link != actor.index)
    {
        link = &scene->actors[*link].next_sibling;
    }
    *link = removed->next_sibling;
    /* It and every actor under it: each made after its parent, so one pass
     * in order of the slots finds them all. */
    for (size_t index = actor.index; index < scene->count; index++)
    {
        tb_scene_actor *const at = &scene->actors[index];
        const bool under = index == actor.index ||
                           (at->alive && at->parent != 0 && !scene->actors[at->parent].alive);
        if (at->alive && under)
        {
            at->alive = false;
            at->generation++;
            scene->alive--;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Spawning.
 * ------------------------------------------------------------------------- */

/* An ID, as the data model has them: 1 to 64 of A-Z a-z 0-9 _ -. */
static bool tb_scene_valid_id(const char *id)
{
    const size_t length = tb_str_length(id);
    if (length == 0 || length > 64)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        const char c = id[index];
        const bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        const bool digit = c >= '0' && c <= '9';
        if (!letter && !digit && c != '_' && c != '-')
        {
            return false;
        }
    }
    return true;
}

/* Links a new actor into its parent's children, at its place by order and ID. */
static void tb_scene_link_sibling(tb_scene *scene, uint32_t made)
{
    const tb_scene_actor *const actor = &scene->actors[made];
    const tb_data_node *const order_node = tb_data_get(actor->node, "order");
    const tb_scene_sibling mine = {.order = order_node != NULL ? tb_data_int(order_node) : 0,
                                   .id = actor->id};
    uint32_t *link = actor->parent == 0 ? &scene->first : &scene->actors[actor->parent].first_child;
    while (*link != 0)
    {
        const tb_scene_actor *const sibling = &scene->actors[*link];
        const tb_data_node *const other = tb_data_get(sibling->node, "order");
        const tb_scene_sibling theirs = {.order = other != NULL ? tb_data_int(other) : 0,
                                         .id = sibling->id};
        if (tb_scene_compare_siblings(&mine, &theirs, NULL) < 0)
        {
            break;
        }
        link = &scene->actors[*link].next_sibling;
    }
    scene->actors[made].next_sibling = *link;
    *link = made;
}

/* The key of a map's member, as the map keeps it. */
static const char *tb_scene_key(const tb_data_node *map, const char *key)
{
    for (size_t index = 0; index < tb_data_count(map); index++)
    {
        if (tb_str_equal(tb_data_key_at(map, index), key))
        {
            return tb_data_key_at(map, index);
        }
    }
    return NULL;
}

tb_scene_result tb_scene_spawn(tb_scene *scene, tb_actor parent, const char *id,
                               const char *instance, tb_actor *spawned,
                               tb_data_diagnostics *diagnostics)
{
    TB_ASSERT(scene != NULL && id != NULL && instance != NULL && spawned != NULL);
    TB_ASSERT(tb_actor_is_none(parent) || tb_scene_alive(scene, parent));
    *spawned = TB_ACTOR_NONE;
    tb_data_node *const map = tb_actor_is_none(parent)
                                  ? tb_scene_object(tb_data_root(scene->document), "actors")
                                  : tb_scene_object(scene->actors[parent.index].node, "children");
    if (!tb_scene_valid_id(id))
    {
        tb_data_diagnostics_add(diagnostics, TB_DATA_ERROR, instance,
                                "an actor's ID is 1 to 64 of A-Z a-z 0-9 _ -", id);
        return TB_SCENE_INVALID;
    }
    if (tb_data_get(map, id) != NULL)
    {
        tb_data_diagnostics_add(diagnostics, TB_DATA_ERROR, instance,
                                "the ID of an actor there already", id);
        return TB_SCENE_INVALID;
    }
    tb_scene_loader loader = {.registry = scene->registry,
                              .vfs = scene->vfs,
                              .stage = scene->stage,
                              .diagnostics = diagnostics};
    tb_data_node *const actor = tb_data_put(map, id);
    tb_data_set_object(actor);
    tb_data_set_string(tb_data_put(actor, "instance"), instance, tb_str_length(instance));
    tb_scene_result result = tb_scene_place(&loader, actor);
    if (result != TB_SCENE_OK)
    {
        (void)tb_data_remove(map, id);
        return result;
    }
    /* What was placed is described, and filled in, by its types; an error
     * only the placed scene has takes it away again. */
    if (tb_data_check_document(scene->document,
                               TB_TEMPORARY(tb_data_load_options, .stage = scene->stage),
                               diagnostics) != TB_DATA_OK)
    {
        (void)tb_data_remove(map, id);
        return TB_SCENE_INVALID;
    }
    const uint32_t made = tb_scene_new_actor(scene, actor, tb_scene_key(map, id), parent.index);
    tb_scene_link_sibling(scene, made);
    for (size_t index = made; index < scene->count; index++)
    {
        tb_data_node *const children = tb_data_get(scene->actors[index].node, "children");
        if (children != NULL)
        {
            scene->actors[index].first_child =
                tb_scene_add_children(scene, children, (uint32_t)index);
        }
    }
    *spawned = tb_scene_handle(scene, made);
    if (scene->started)
    {
        tb_scene_run_enter(scene, *spawned);
    }
    return TB_SCENE_OK;
}
