#include "level_edit.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"

#include <string.h>

#define LEVEL_STEP_NAME 96u

void level_edit_init(level_edit *edit, level_world *world)
{
    TB_ASSERT(edit != NULL && world != NULL);
    *edit = (level_edit){.world = world};
    edit->history = tb_history_create(&(tb_history_options){.user = edit});
}

void level_edit_free(level_edit *edit)
{
    TB_ASSERT(edit != NULL);
    tb_history_destroy(edit->history);
    *edit = (level_edit){0};
}

void level_edit_reset(level_edit *edit)
{
    TB_ASSERT(edit != NULL);
    tb_history_clear(edit->history);
    tb_history_mark_saved(edit->history);
    edit->stroking = false;
}

bool level_edit_undo(level_edit *edit)
{
    TB_ASSERT(edit != NULL);
    return !edit->world->playing && tb_history_undo(edit->history);
}

bool level_edit_redo(level_edit *edit)
{
    TB_ASSERT(edit != NULL);
    return !edit->world->playing && tb_history_redo(edit->history);
}

/* ---------------------------------------------------------------------------
 * Actors put in and taken out: adding, deleting and duplicating.
 * ------------------------------------------------------------------------- */

/* An actor as a step keeps it: where it was among the world's, and all of
 * it. */
typedef struct level_kept_actor
{
    size_t index;
    level_actor actor;
} level_kept_actor;

/* Actors and their keys, as the bytes of a step: the header, then the
 * actors in the world's order, then the keys. */
typedef struct level_kept_set
{
    size_t actor_count;
    size_t key_count;
} level_kept_set;

static const level_kept_actor *level_set_actors(const level_kept_set *set)
{
    return (const level_kept_actor *)(const void *)(set + 1);
}

static const level_key *level_set_keys(const level_kept_set *set)
{
    return (const level_key *)(const void *)(level_set_actors(set) + set->actor_count);
}

/* Take a set's actors out of the world. */
static void level_set_out(const void *data, void *user)
{
    const level_kept_set *const set = data;
    const level_kept_actor *const actors = level_set_actors(set);
    level_edit *const edit = user;

    /* One that is in another went with it. */
    for (size_t index = 0; index < set->actor_count; index++)
    {
        (void)level_remove_actor(edit->world, actors[index].actor.id);
    }
}

/* Put a set's actors back where they were, with their keys. */
static void level_set_in(const void *data, void *user)
{
    const level_kept_set *const set = data;
    const level_kept_actor *const actors = level_set_actors(set);
    const level_key *const keys = level_set_keys(set);
    level_edit *const edit = user;

    /* In the world's order, each index is right when its turn comes. */
    for (size_t index = 0; index < set->actor_count; index++)
    {
        (void)level_insert_actor(edit->world, actors[index].index, &actors[index].actor);
    }
    for (size_t index = 0; index < set->key_count; index++)
    {
        (void)level_put_key(edit->world, &keys[index]);
    }
}

/* Push a step for the actors of `ids` and all in them, as the world has
 * them now: one that takes them out and puts them back (`removes`), or
 * the other way about. Returns how many actors it holds. */
static size_t level_push_set(level_edit *edit, const char *name, const uint32_t *ids, size_t count,
                             bool removes)
{
    const level_world *const world = edit->world;
    bool *const chosen = tb_calloc(world->actor_count + 1u, sizeof(*chosen));
    size_t actor_count = 0;
    size_t key_count = 0;

    for (size_t index = 0; index < world->actor_count; index++)
    {
        for (size_t which = 0; which < count && !chosen[index]; which++)
        {
            chosen[index] = level_is_inside(world, world->actors[index].id, ids[which]);
        }
        actor_count += chosen[index] ? 1u : 0u;
    }
    for (size_t index = 0; index < world->key_count; index++)
    {
        const size_t actor = level_index_of(world, world->keys[index].actor);
        key_count += actor != SIZE_MAX && chosen[actor] ? 1u : 0u;
    }
    if (actor_count == 0)
    {
        tb_free(chosen);
        return 0;
    }
    const size_t size = sizeof(level_kept_set) + actor_count * sizeof(level_kept_actor) +
                        key_count * sizeof(level_key);
    level_kept_set *const set = tb_calloc(1, size);
    level_kept_actor *const actors = (level_kept_actor *)(void *)(set + 1);
    level_key *const keys = (level_key *)(void *)(actors + actor_count);
    size_t kept = 0;
    set->actor_count = actor_count;
    set->key_count = key_count;
    for (size_t index = 0; index < world->actor_count; index++)
    {
        if (chosen[index])
        {
            actors[kept] = (level_kept_actor){.index = index, .actor = world->actors[index]};
            kept++;
        }
    }
    kept = 0;
    for (size_t index = 0; index < world->key_count; index++)
    {
        const size_t actor = level_index_of(world, world->keys[index].actor);
        if (actor != SIZE_MAX && chosen[actor])
        {
            keys[kept] = world->keys[index];
            kept++;
        }
    }
    tb_history_push(edit->history,
                    &(tb_history_action){.name = name,
                                         .data = set,
                                         .size = size,
                                         .undo = removes ? level_set_in : level_set_out,
                                         .redo = removes ? level_set_out : level_set_in});
    tb_free(set);
    tb_free(chosen);
    return actor_count;
}

uint32_t level_edit_add(level_edit *edit, level_kind kind, float x, float z)
{
    char name[LEVEL_STEP_NAME] = {0};
    level_world *const world = edit->world;
    const bool single = kind == LEVEL_PLAYER || kind == LEVEL_FINISH;
    const level_actor *const had = single ? level_first_of(world, kind) : NULL;

    TB_ASSERT(edit != NULL);
    if (had != NULL)
    {
        /* A level has one: it is moved. */
        const level_actor before = *had;
        (void)level_add_actor(world, kind, x, z);
        (void)level_edit_moved(edit, &before);
        return before.id;
    }
    const level_actor *const actor = level_add_actor(world, kind, x, z);
    if (actor == NULL)
    {
        return 0;
    }
    const uint32_t id = actor->id;
    (void)tb_fmt_buffer(name, sizeof(name), "Add %s", level_kind_name(kind));
    (void)level_push_set(edit, name, &id, 1, false);
    return id;
}

size_t level_edit_delete(level_edit *edit, const uint32_t *ids, size_t count)
{
    char name[LEVEL_STEP_NAME] = {0};
    level_world *const world = edit->world;
    const level_actor *only = NULL;
    size_t found = 0;

    TB_ASSERT(edit != NULL);
    TB_ASSERT(ids != NULL || count == 0);
    for (size_t index = 0; index < count; index++)
    {
        const level_actor *const actor = level_find_actor(world, ids[index]);
        only = actor != NULL ? actor : only;
        found += actor != NULL ? 1u : 0u;
    }
    if (found == 0)
    {
        return 0;
    }
    if (found == 1)
    {
        (void)tb_fmt_buffer(name, sizeof(name), "Delete %s", only->name);
    }
    else
    {
        (void)tb_fmt_buffer(name, sizeof(name), "Delete %u Actors", (unsigned)found);
    }
    (void)level_push_set(edit, name, ids, count, true);
    for (size_t index = 0; index < count; index++)
    {
        (void)level_remove_actor(world, ids[index]);
    }
    return found;
}

size_t level_edit_duplicate(level_edit *edit, const uint32_t *ids, size_t count, uint32_t *copies)
{
    char name[LEVEL_STEP_NAME] = {0};
    level_world *const world = edit->world;
    uint32_t *const made = tb_calloc(count + 1u, sizeof(*made));
    size_t copied = 0;

    TB_ASSERT(edit != NULL);
    TB_ASSERT(ids != NULL || count == 0);
    for (size_t index = 0; index < count; index++)
    {
        const level_actor *const copy = level_duplicate(world, ids[index]);
        made[index] = copy != NULL ? copy->id : 0;
        if (copy != NULL && copied == 0)
        {
            const level_actor *const source = level_find_actor(world, ids[index]);
            (void)tb_fmt_buffer(name, sizeof(name), "Duplicate %s", source->name);
        }
        copied += copy != NULL ? 1u : 0u;
    }
    if (copied > 1)
    {
        (void)tb_fmt_buffer(name, sizeof(name), "Duplicate %u Actors", (unsigned)copied);
    }
    if (copied > 0)
    {
        (void)level_push_set(edit, name, made, count, false);
    }
    if (copies != NULL && count > 0)
    {
        memcpy(copies, made, count * sizeof(*made));
    }
    tb_free(made);
    return copied;
}

/* ---------------------------------------------------------------------------
 * An actor's values.
 * ------------------------------------------------------------------------- */

typedef struct level_kept_change
{
    level_actor before;
    level_actor after;
} level_kept_change;

/* Give an actor the values of another: all that is not its place in the
 * world or what play keeps. */
static void level_assign(level_world *world, const level_actor *values)
{
    level_actor *const actor = level_find_actor(world, values->id);

    if (actor == NULL)
    {
        return;
    }
    const bool listed =
        actor->hidden != values->hidden || strcmp(actor->name, values->name) != 0;
    level_actor made = *values;
    made.parent = actor->parent;
    made.home_x = actor->home_x;
    made.home_z = actor->home_z;
    made.home_yaw = actor->home_yaw;
    made.taken = actor->taken;
    *actor = made;
    world->actors_version += listed ? 1u : 0u;
}

static void level_change_back(const void *data, void *user)
{
    const level_kept_change *const change = data;
    level_edit *const edit = user;

    level_assign(edit->world, &change->before);
}

static void level_change_again(const void *data, void *user)
{
    const level_kept_change *const change = data;
    level_edit *const edit = user;

    level_assign(edit->world, &change->after);
}

/* Whether two actors have the same values. */
static bool level_same_values(const level_actor *a, const level_actor *b)
{
    return strcmp(a->name, b->name) == 0 && a->x == b->x && a->z == b->z && a->lift == b->lift &&
           a->yaw == b->yaw && a->size == b->size && a->hidden == b->hidden &&
           memcmp(&a->color, &b->color, sizeof(a->color)) == 0 && a->speed == b->speed &&
           a->sight == b->sight && a->mood == b->mood && a->value == b->value &&
           a->reach == b->reach && a->stack == b->stack;
}

bool level_edit_changed(level_edit *edit, const char *name, const level_actor *before)
{
    char step[LEVEL_STEP_NAME] = {0};
    const level_actor *const actor = level_find_actor(edit->world, before->id);

    TB_ASSERT(edit != NULL && name != NULL && before != NULL);
    if (actor == NULL || level_same_values(before, actor))
    {
        return false;
    }
    const level_kept_change change = {.before = *before, .after = *actor};
    (void)tb_fmt_buffer(step, sizeof(step), "%s %s", name, before->name);
    tb_history_push(edit->history, &(tb_history_action){.name = step,
                                                        .data = &change,
                                                        .size = sizeof(change),
                                                        .undo = level_change_back,
                                                        .redo = level_change_again});
    return true;
}

bool level_edit_rename(level_edit *edit, uint32_t id, const char *name, size_t length)
{
    level_actor *const actor = level_find_actor(edit->world, id);

    TB_ASSERT(edit != NULL);
    if (actor == NULL)
    {
        return false;
    }
    const level_actor before = *actor;
    level_rename_actor(edit->world, actor, name, length);
    return level_edit_changed(edit, "Rename", &before);
}

bool level_edit_moved(level_edit *edit, const level_actor *before)
{
    level_world *const world = edit->world;
    const level_actor *const actor = level_find_actor(world, before->id);
    size_t first = 0;

    TB_ASSERT(edit != NULL && before != NULL);
    if (actor == NULL || (actor->x == before->x && actor->z == before->z))
    {
        return actor != NULL && level_edit_changed(edit, "Move", before);
    }
    if (level_keys_of(world, actor->id, &first) > 0)
    {
        return level_edit_set_key(edit, actor->id, world->time, actor->x, actor->z) != 0;
    }
    return level_edit_changed(edit, "Move", before);
}

/* ---------------------------------------------------------------------------
 * The hierarchy.
 * ------------------------------------------------------------------------- */

/* One actor's move, as a step keeps it. */
typedef struct level_kept_move
{
    uint32_t id;
    uint32_t parent_before;
    uint32_t parent_after;
    size_t index_before;
    size_t index_after;
} level_kept_move;

static void level_moves_back(const void *data, void *user)
{
    const level_kept_move *const moves = data;
    level_edit *const edit = user;
    size_t count = 0;

    /* The list ends at an id of 0. The last made is taken back first. */
    while (moves[count].id != 0)
    {
        count++;
    }
    while (count > 0)
    {
        count--;
        (void)level_place_actor(edit->world, moves[count].id, moves[count].parent_before,
                                moves[count].index_before);
    }
}

static void level_moves_again(const void *data, void *user)
{
    const level_kept_move *const moves = data;
    level_edit *const edit = user;

    for (size_t index = 0; moves[index].id != 0; index++)
    {
        (void)level_place_actor(edit->world, moves[index].id, moves[index].parent_after,
                                moves[index].index_after);
    }
}

size_t level_edit_reparent(level_edit *edit, const uint32_t *ids, size_t count, uint32_t parent,
                           size_t place)
{
    char name[LEVEL_STEP_NAME] = {0};
    level_world *const world = edit->world;
    level_kept_move *const moves = tb_calloc(count + 1u, sizeof(*moves));
    size_t moved = 0;

    TB_ASSERT(edit != NULL);
    TB_ASSERT(ids != NULL || count == 0);
    for (size_t index = 0; index < count; index++)
    {
        const level_actor *const actor = level_find_actor(world, ids[index]);
        if (actor == NULL)
        {
            continue;
        }
        const level_kept_move move = {.id = actor->id,
                                      .parent_before = actor->parent,
                                      .parent_after = parent,
                                      .index_before = level_index_of(world, actor->id)};
        /* Each after the one before it. */
        const size_t at = place == SIZE_MAX ? SIZE_MAX : place + moved;
        if (!level_reparent(world, ids[index], parent, at))
        {
            continue;
        }
        moves[moved] = move;
        moves[moved].index_after = level_index_of(world, move.id);
        if (moves[moved].index_after == move.index_before && move.parent_before == parent)
        {
            /* It was there already. */
            continue;
        }
        moved++;
    }
    moves[moved] = (level_kept_move){0};
    if (moved > 0)
    {
        const level_actor *const first = level_find_actor(world, moves[0].id);
        const level_actor *const into = level_find_actor(world, parent);
        if (moved == 1 && into != NULL)
        {
            (void)tb_fmt_buffer(name, sizeof(name), "Move %s into %s", first->name, into->name);
        }
        else if (moved == 1)
        {
            (void)tb_fmt_buffer(name, sizeof(name), "Move %s", first->name);
        }
        else
        {
            (void)tb_fmt_buffer(name, sizeof(name), "Move %u Actors", (unsigned)moved);
        }
        tb_history_push(edit->history,
                        &(tb_history_action){.name = name,
                                             .data = moves,
                                             .size = (moved + 1u) * sizeof(*moves),
                                             .undo = level_moves_back,
                                             .redo = level_moves_again});
    }
    tb_free(moves);
    return moved;
}

/* ---------------------------------------------------------------------------
 * The terrain.
 * ------------------------------------------------------------------------- */

typedef struct level_kept_terrain
{
    float before[LEVEL_VERTEX_COUNT];
    float after[LEVEL_VERTEX_COUNT];
} level_kept_terrain;

static void level_terrain_back(const void *data, void *user)
{
    const level_kept_terrain *const terrain = data;
    level_edit *const edit = user;

    memcpy(edit->world->heights, terrain->before, sizeof(terrain->before));
    edit->world->terrain_version++;
}

static void level_terrain_again(const void *data, void *user)
{
    const level_kept_terrain *const terrain = data;
    level_edit *const edit = user;

    memcpy(edit->world->heights, terrain->after, sizeof(terrain->after));
    edit->world->terrain_version++;
}

void level_edit_stroke_begin(level_edit *edit)
{
    TB_ASSERT(edit != NULL);
    memcpy(edit->stroke, edit->world->heights, sizeof(edit->stroke));
    edit->stroking = true;
}

bool level_edit_stroke_end(level_edit *edit, const char *name)
{
    TB_ASSERT(edit != NULL && name != NULL);
    if (!edit->stroking)
    {
        return false;
    }
    edit->stroking = false;
    if (memcmp(edit->stroke, edit->world->heights, sizeof(edit->stroke)) == 0)
    {
        return false;
    }
    level_kept_terrain *const terrain = tb_malloc(sizeof(*terrain));
    memcpy(terrain->before, edit->stroke, sizeof(terrain->before));
    memcpy(terrain->after, edit->world->heights, sizeof(terrain->after));
    tb_history_push(edit->history, &(tb_history_action){.name = name,
                                                        .data = terrain,
                                                        .size = sizeof(*terrain),
                                                        .undo = level_terrain_back,
                                                        .redo = level_terrain_again});
    tb_free(terrain);
    return true;
}

/* ---------------------------------------------------------------------------
 * Keys.
 * ------------------------------------------------------------------------- */

/* A key before and after a step; an id of 0 is no key. */
typedef struct level_kept_key
{
    level_key before;
    level_key after;
} level_kept_key;

/* Make a key what one side of a step has: there or not, and its values. */
static void level_key_become(level_world *world, const level_key *from, const level_key *to)
{
    if (from->id != 0 && from->id != to->id)
    {
        (void)level_remove_key(world, from->id);
    }
    if (to->id != 0)
    {
        (void)level_put_key(world, to);
    }
    level_set_time(world, world->time);
}

static void level_key_back(const void *data, void *user)
{
    const level_kept_key *const kept = data;
    level_edit *const edit = user;

    level_key_become(edit->world, &kept->after, &kept->before);
}

static void level_key_again(const void *data, void *user)
{
    const level_kept_key *const kept = data;
    level_edit *const edit = user;

    level_key_become(edit->world, &kept->before, &kept->after);
}

static void level_push_key(level_edit *edit, const char *name, const level_key *before,
                           const level_key *after)
{
    const level_kept_key kept = {.before = before != NULL ? *before : (level_key){0},
                                 .after = after != NULL ? *after : (level_key){0}};

    tb_history_push(edit->history, &(tb_history_action){.name = name,
                                                        .data = &kept,
                                                        .size = sizeof(kept),
                                                        .undo = level_key_back,
                                                        .redo = level_key_again});
}

uint32_t level_edit_set_key(level_edit *edit, uint32_t actor, float time, float x, float z)
{
    char name[LEVEL_STEP_NAME] = {0};
    level_world *const world = edit->world;
    const level_actor *const owner = level_find_actor(world, actor);
    const level_key *const had = level_key_at(world, actor, time);
    const level_key before = had != NULL ? *had : (level_key){0};
    level_key made = {.id = before.id, .actor = actor, .time = time, .x = x, .z = z};

    TB_ASSERT(edit != NULL);
    if (owner == NULL)
    {
        return 0;
    }
    made.id = level_put_key(world, &made);
    if (made.id == 0)
    {
        return 0;
    }
    made = *level_find_key(world, made.id);
    (void)tb_fmt_buffer(name, sizeof(name), "Key %s", owner->name);
    level_push_key(edit, name, &before, &made);
    level_set_time(world, world->time);
    return made.id;
}

bool level_edit_key_changed(level_edit *edit, const level_key *before)
{
    const level_key *const key = level_find_key(edit->world, before->id);

    TB_ASSERT(edit != NULL && before != NULL);
    if (key == NULL || (key->time == before->time && key->x == before->x && key->z == before->z))
    {
        return false;
    }
    level_push_key(edit, "Move Key", before, key);
    return true;
}

size_t level_edit_delete_keys(level_edit *edit, const uint32_t *ids, size_t count)
{
    char name[LEVEL_STEP_NAME] = {0};
    level_world *const world = edit->world;
    size_t found = 0;

    TB_ASSERT(edit != NULL);
    TB_ASSERT(ids != NULL || count == 0);
    for (size_t index = 0; index < count; index++)
    {
        found += level_find_key(world, ids[index]) != NULL ? 1u : 0u;
    }
    if (found == 0)
    {
        return 0;
    }
    if (found == 1)
    {
        (void)tb_fmt_buffer(name, sizeof(name), "Delete Key");
    }
    else
    {
        (void)tb_fmt_buffer(name, sizeof(name), "Delete %u Keys", (unsigned)found);
    }
    /* Each key is an action; together they are the step. */
    tb_history_begin(edit->history, name);
    for (size_t index = 0; index < count; index++)
    {
        const level_key *const key = level_find_key(world, ids[index]);
        if (key == NULL)
        {
            continue;
        }
        const level_key before = *key;
        (void)level_remove_key(world, before.id);
        level_push_key(edit, name, &before, NULL);
    }
    tb_history_end(edit->history);
    level_set_time(world, world->time);
    return found;
}
