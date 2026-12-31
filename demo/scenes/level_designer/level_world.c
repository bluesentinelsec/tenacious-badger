#include "level_world.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

/* Meters between two of the grid's heights. */
#define LEVEL_CELL (LEVEL_SIZE / (float)(LEVEL_GRID - 1u))
#define LEVEL_HALF (LEVEL_SIZE * 0.5f)
/* How far in from the terrain's edge an actor is kept. */
#define LEVEL_MARGIN 0.5f
/* A ray is followed this far, in steps of this, then its meeting with the
 * ground narrowed this many times. */
#define LEVEL_RAY_REACH 400.0f
#define LEVEL_RAY_STEP 0.25f
#define LEVEL_RAY_HALVINGS 12
/* What each kind begins with: meters a second the player and an enemy
 * move, how near an enemy gives chase, what a pickup is worth, and how
 * near a finish is reached. */
#define LEVEL_PLAYER_SPEED 7.0f
#define LEVEL_ENEMY_SPEED 2.6f
#define LEVEL_ENEMY_SIGHT 11.0f
#define LEVEL_PICKUP_VALUE 10
#define LEVEL_FINISH_REACH 1.6f
/* How near two things touch. */
#define LEVEL_TOUCH 0.9f
/* Two lines whose directions are nearer than this to one another, as the
 * square of the sine of the angle between them, are parallel. */
#define LEVEL_PARALLEL 1.0e-6f
/* What the world's arrays first hold, and the seconds an animation lasts
 * before a key is put later. */
#define LEVEL_FIRST_ACTORS 64u
#define LEVEL_FIRST_SLOTS 128u
#define LEVEL_FIRST_KEYS 64u
#define LEVEL_FIRST_LENGTH 4.0f

static const char *const level_kind_names[LEVEL_KIND_COUNT] = {"Player", "Enemy", "Pickup",
                                                               "Finish", "Crate", "Group"};
static const char *const level_mood_names[LEVEL_MOOD_COUNT] = {"Chases", "Guards", "Sleeps"};
/* Each kind's radius at a size of 1. */
static const float level_kind_radius[LEVEL_KIND_COUNT] = {0.9f, 0.8f, 0.5f, 1.7f, 0.7f, 0.5f};
static const tb_vec4 level_kind_colors[LEVEL_KIND_COUNT] = {
    {0.20f, 0.52f, 0.96f, 1.0f}, {0.90f, 0.26f, 0.21f, 1.0f}, {0.98f, 0.76f, 0.16f, 1.0f},
    {0.22f, 0.78f, 0.42f, 1.0f}, {0.62f, 0.44f, 0.27f, 1.0f}, {0.60f, 0.62f, 0.66f, 1.0f}};

const char *level_kind_name(level_kind kind)
{
    return (size_t)kind < LEVEL_KIND_COUNT ? level_kind_names[kind] : "Actor";
}

const char *level_mood_name(level_mood mood)
{
    return (size_t)mood < LEVEL_MOOD_COUNT ? level_mood_names[mood] : "Mood";
}

tb_vec4 level_kind_color(level_kind kind)
{
    return (size_t)kind < LEVEL_KIND_COUNT ? level_kind_colors[kind]
                                           : TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 1.0f};
}

/* ---------------------------------------------------------------------------
 * The terrain.
 * ------------------------------------------------------------------------- */

static float level_clamp(float value, float low, float high)
{
    if (value < low)
    {
        return low;
    }
    return value > high ? high : value;
}

static float level_height(const level_world *world, uint32_t column, uint32_t row)
{
    return world->heights[(size_t)row * LEVEL_GRID + column];
}

bool level_on_terrain(float x, float z)
{
    return x >= -LEVEL_HALF && x <= LEVEL_HALF && z >= -LEVEL_HALF && z <= LEVEL_HALF;
}

float level_height_at(const level_world *world, float x, float z)
{
    const float last = (float)(LEVEL_GRID - 1u);
    const float across = level_clamp((x + LEVEL_HALF) / LEVEL_CELL, 0.0f, last);
    const float down = level_clamp((z + LEVEL_HALF) / LEVEL_CELL, 0.0f, last);
    uint32_t column = (uint32_t)across;
    uint32_t row = (uint32_t)down;

    column = column >= LEVEL_GRID - 1u ? LEVEL_GRID - 2u : column;
    row = row >= LEVEL_GRID - 1u ? LEVEL_GRID - 2u : row;
    const float u = across - (float)column;
    const float v = down - (float)row;
    const float near_edge =
        level_height(world, column, row) * (1.0f - u) + level_height(world, column + 1u, row) * u;
    const float far_edge = level_height(world, column, row + 1u) * (1.0f - u) +
                           level_height(world, column + 1u, row + 1u) * u;

    return near_edge * (1.0f - v) + far_edge * v;
}

/* How far a point of a ray is above the ground under it. */
static float level_ray_above(const level_world *world, tb_ray ray, float distance)
{
    const tb_vec3 point = tb_ray_at(ray, distance);

    return point.y - level_height_at(world, point.x, point.z);
}

bool level_ray_terrain(const level_world *world, tb_ray ray, tb_vec3 *hit)
{
    float before = 0.0f;

    TB_ASSERT(world != NULL && hit != NULL);
    for (float distance = LEVEL_RAY_STEP; distance <= LEVEL_RAY_REACH; distance += LEVEL_RAY_STEP)
    {
        const tb_vec3 point = tb_ray_at(ray, distance);
        if (!level_on_terrain(point.x, point.z) || level_ray_above(world, ray, distance) > 0.0f)
        {
            before = distance;
            continue;
        }
        /* Between the last point above the ground and this one below it. */
        float after = distance;
        for (int halving = 0; halving < LEVEL_RAY_HALVINGS; halving++)
        {
            const float middle = (before + after) * 0.5f;
            if (level_ray_above(world, ray, middle) > 0.0f)
            {
                before = middle;
            }
            else
            {
                after = middle;
            }
        }
        *hit = tb_ray_at(ray, after);
        hit->y = level_height_at(world, hit->x, hit->z);
        return true;
    }
    return false;
}

/* The mean of a vertex's height and its neighbors'. */
static float level_mean_around(const level_world *world, uint32_t column, uint32_t row)
{
    float sum = 0.0f;
    float count = 0.0f;

    for (int32_t down = -1; down <= 1; down++)
    {
        for (int32_t across = -1; across <= 1; across++)
        {
            const int32_t at_column = (int32_t)column + across;
            const int32_t at_row = (int32_t)row + down;
            if (at_column < 0 || at_row < 0 || at_column >= (int32_t)LEVEL_GRID ||
                at_row >= (int32_t)LEVEL_GRID)
            {
                continue;
            }
            sum += level_height(world, (uint32_t)at_column, (uint32_t)at_row);
            count += 1.0f;
        }
    }
    return sum / count;
}

void level_sculpt(level_world *world, float x, float z, float radius, float strength,
                  level_brush brush, float seconds)
{
    const float level = level_height_at(world, x, z);
    bool changed = false;

    TB_ASSERT(world != NULL);
    if (!(radius > 0.0f) || !(seconds > 0.0f))
    {
        return;
    }
    for (uint32_t row = 0; row < LEVEL_GRID; row++)
    {
        for (uint32_t column = 0; column < LEVEL_GRID; column++)
        {
            const float at_x = (float)column * LEVEL_CELL - LEVEL_HALF;
            const float at_z = (float)row * LEVEL_CELL - LEVEL_HALF;
            const float away = hypotf(at_x - x, at_z - z) / radius;
            float *const height = &world->heights[(size_t)row * LEVEL_GRID + column];
            if (away >= 1.0f)
            {
                continue;
            }
            /* Strongest in the middle, fading smoothly to the brush's edge. */
            const float falloff = (1.0f - away * away) * (1.0f - away * away);
            const float amount = strength * falloff * seconds;
            /* How far toward a target a height goes this step, at most all
             * the way. */
            const float blend = amount > 1.0f ? 1.0f : amount;
            if (brush == LEVEL_BRUSH_RAISE)
            {
                *height += amount;
            }
            else if (brush == LEVEL_BRUSH_LOWER)
            {
                *height -= amount;
            }
            else if (brush == LEVEL_BRUSH_SMOOTH)
            {
                *height += (level_mean_around(world, column, row) - *height) * blend;
            }
            else
            {
                *height += (level - *height) * blend;
            }
            *height = level_clamp(*height, LEVEL_LOWEST, LEVEL_HIGHEST);
            changed = true;
        }
    }
    if (changed)
    {
        world->terrain_version++;
    }
}

void level_flatten(level_world *world)
{
    TB_ASSERT(world != NULL);
    memset(world->heights, 0, sizeof(world->heights));
    world->terrain_version++;
}

void level_hills(level_world *world, uint32_t seed)
{
    /* A few waves of different lengths and directions, their phases from
     * the seed: smooth, and the same every time. */
    const float phase = (float)(seed % 628u) * 0.01f;

    TB_ASSERT(world != NULL);
    for (uint32_t row = 0; row < LEVEL_GRID; row++)
    {
        for (uint32_t column = 0; column < LEVEL_GRID; column++)
        {
            const float x = (float)column * LEVEL_CELL - LEVEL_HALF;
            const float z = (float)row * LEVEL_CELL - LEVEL_HALF;
            const float rolling = sinf(x * 0.21f + phase) * cosf(z * 0.17f - phase) * 1.3f;
            const float ridges = sinf((x + z) * 0.11f + phase * 2.0f) * 0.9f;
            const float bumps = sinf(x * 0.53f - phase) * sinf(z * 0.47f + phase) * 0.35f;
            world->heights[(size_t)row * LEVEL_GRID + column] = rolling + ridges + bumps;
        }
    }
    world->terrain_version++;
}

void level_build_mesh(const level_world *world, tb_mesh_vertex *vertices, uint32_t *indices)
{
    size_t index = 0;

    TB_ASSERT(world != NULL && vertices != NULL && indices != NULL);
    for (uint32_t row = 0; row < LEVEL_GRID; row++)
    {
        for (uint32_t column = 0; column < LEVEL_GRID; column++)
        {
            /* The slope across a vertex is between its neighbors, or to the
             * edge where it has none. */
            const uint32_t left = column > 0 ? column - 1u : column;
            const uint32_t right = column + 1u < LEVEL_GRID ? column + 1u : column;
            const uint32_t back = row > 0 ? row - 1u : row;
            const uint32_t front = row + 1u < LEVEL_GRID ? row + 1u : row;
            const float slope_x =
                (level_height(world, right, row) - level_height(world, left, row)) /
                ((float)(right - left) * LEVEL_CELL);
            const float slope_z =
                (level_height(world, column, front) - level_height(world, column, back)) /
                ((float)(front - back) * LEVEL_CELL);
            tb_mesh_vertex *const vertex = &vertices[(size_t)row * LEVEL_GRID + column];
            vertex->position = TB_LITERAL(tb_vec3){(float)column * LEVEL_CELL - LEVEL_HALF,
                                                   level_height(world, column, row),
                                                   (float)row * LEVEL_CELL - LEVEL_HALF};
            vertex->normal = tb_vec3_normalize(TB_LITERAL(tb_vec3){-slope_x, 1.0f, -slope_z});
            vertex->uv = TB_LITERAL(tb_vec2){(float)column, (float)row};
        }
    }
    for (uint32_t row = 0; row + 1u < LEVEL_GRID; row++)
    {
        for (uint32_t column = 0; column + 1u < LEVEL_GRID; column++)
        {
            const uint32_t corner = row * LEVEL_GRID + column;
            /* Counter-clockwise seen from above. */
            indices[index++] = corner;
            indices[index++] = corner + LEVEL_GRID;
            indices[index++] = corner + 1u;
            indices[index++] = corner + 1u;
            indices[index++] = corner + LEVEL_GRID;
            indices[index++] = corner + LEVEL_GRID + 1u;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Actors.
 * ------------------------------------------------------------------------- */

/* Make the table of slots long enough for an id. */
static void level_slots_fit(level_world *world, uint32_t id)
{
    size_t grown = world->slot_capacity == 0 ? LEVEL_FIRST_SLOTS : world->slot_capacity;

    if ((size_t)id < world->slot_capacity)
    {
        return;
    }
    while (grown <= (size_t)id)
    {
        grown *= 2;
    }
    world->slots = (uint32_t *)tb_realloc_array(world->slots, grown, sizeof(*world->slots));
    memset(world->slots + world->slot_capacity, 0,
           (grown - world->slot_capacity) * sizeof(*world->slots));
    world->slot_capacity = grown;
}

/* Say again where the actors from an index on are. */
static void level_index_from(level_world *world, size_t from)
{
    for (size_t index = from; index < world->actor_count; index++)
    {
        world->slots[world->actors[index].id] = (uint32_t)index + 1u;
    }
}

size_t level_index_of(const level_world *world, uint32_t id)
{
    TB_ASSERT(world != NULL);
    if (id == 0 || (size_t)id >= world->slot_capacity || world->slots[id] == 0)
    {
        return SIZE_MAX;
    }
    return (size_t)world->slots[id] - 1u;
}

level_actor *level_find_actor(level_world *world, uint32_t id)
{
    const size_t index = level_index_of(world, id);

    return index != SIZE_MAX ? &world->actors[index] : NULL;
}

const level_actor *level_find_actor_const(const level_world *world, uint32_t id)
{
    const size_t index = level_index_of(world, id);

    return index != SIZE_MAX ? &world->actors[index] : NULL;
}

level_actor *level_first_of(level_world *world, level_kind kind)
{
    TB_ASSERT(world != NULL);
    for (size_t index = 0; index < world->actor_count; index++)
    {
        if (world->actors[index].kind == kind)
        {
            return &world->actors[index];
        }
    }
    return NULL;
}

size_t level_count_of(const level_world *world, level_kind kind)
{
    size_t count = 0;

    TB_ASSERT(world != NULL);
    for (size_t index = 0; index < world->actor_count; index++)
    {
        count += world->actors[index].kind == kind ? 1u : 0u;
    }
    return count;
}

void level_move_actor(const level_world *world, level_actor *actor, float x, float z)
{
    const float edge = LEVEL_HALF - LEVEL_MARGIN;

    (void)world;
    TB_ASSERT(actor != NULL);
    actor->x = level_clamp(x, -edge, edge);
    actor->z = level_clamp(z, -edge, edge);
}

void level_rename_actor(level_world *world, level_actor *actor, const char *name, size_t length)
{
    const size_t kept = length < LEVEL_NAME_CAPACITY - 1u ? length : LEVEL_NAME_CAPACITY - 1u;

    TB_ASSERT(world != NULL && actor != NULL);
    TB_ASSERT(name != NULL || length == 0);
    if (kept > 0)
    {
        memmove(actor->name, name, kept);
    }
    actor->name[kept] = '\0';
    world->actors_version++;
}

level_actor level_actor_of(level_kind kind)
{
    level_actor actor = {.kind = kind, .size = 1.0f, .color = level_kind_color(kind)};

    if (kind == LEVEL_PLAYER)
    {
        actor.speed = LEVEL_PLAYER_SPEED;
    }
    else if (kind == LEVEL_ENEMY)
    {
        actor.speed = LEVEL_ENEMY_SPEED;
        actor.sight = LEVEL_ENEMY_SIGHT;
        actor.mood = LEVEL_MOOD_CHASES;
    }
    else if (kind == LEVEL_PICKUP)
    {
        actor.value = LEVEL_PICKUP_VALUE;
    }
    else if (kind == LEVEL_FINISH)
    {
        actor.reach = LEVEL_FINISH_REACH;
    }
    else if (kind == LEVEL_CRATE)
    {
        actor.stack = 1;
    }
    return actor;
}

/* Make room for an actor at an index; NULL when the world is full. */
static level_actor *level_open_slot(level_world *world, size_t index)
{
    if (world->actor_count == LEVEL_MOST_ACTORS)
    {
        return NULL;
    }
    if (world->actor_count == world->actor_capacity)
    {
        world->actor_capacity =
            world->actor_capacity == 0 ? LEVEL_FIRST_ACTORS : world->actor_capacity * 2;
        world->actors = (level_actor *)tb_realloc_array(world->actors, world->actor_capacity,
                                                        sizeof(*world->actors));
    }
    memmove(world->actors + index + 1, world->actors + index,
            (world->actor_count - index) * sizeof(*world->actors));
    world->actor_count++;
    return &world->actors[index];
}

level_actor *level_insert_actor(level_world *world, size_t index, const level_actor *actor)
{
    TB_ASSERT(world != NULL && actor != NULL);
    if (actor->id == 0 || level_index_of(world, actor->id) != SIZE_MAX)
    {
        return NULL;
    }
    const size_t at = index < world->actor_count ? index : world->actor_count;
    level_actor *const slot = level_open_slot(world, at);
    if (slot == NULL)
    {
        return NULL;
    }
    *slot = *actor;
    slot->name[LEVEL_NAME_CAPACITY - 1u] = '\0';
    world->next_id = actor->id > world->next_id ? actor->id : world->next_id;
    level_slots_fit(world, actor->id);
    level_index_from(world, at);
    world->actors_version++;
    return slot;
}

/* Add an actor at the end, with a new id. */
static level_actor *level_append(level_world *world, const level_actor *actor)
{
    level_actor made = *actor;

    made.id = world->next_id + 1u;
    return level_insert_actor(world, world->actor_count, &made);
}

level_actor *level_add_actor(level_world *world, level_kind kind, float x, float z)
{
    const bool single = kind == LEVEL_PLAYER || kind == LEVEL_FINISH;
    level_actor *actor = single ? level_first_of(world, kind) : NULL;

    TB_ASSERT((size_t)kind < LEVEL_KIND_COUNT);
    if (actor != NULL)
    {
        level_move_actor(world, actor, x, z);
        return actor;
    }
    level_actor made = level_actor_of(kind);
    if (single)
    {
        (void)tb_fmt_buffer(made.name, sizeof(made.name), "%s", level_kind_name(kind));
    }
    else
    {
        (void)tb_fmt_buffer(made.name, sizeof(made.name), "%s %u", level_kind_name(kind),
                            (unsigned)level_count_of(world, kind) + 1u);
    }
    level_move_actor(world, &made, x, z);
    return level_append(world, &made);
}

bool level_is_inside(const level_world *world, uint32_t id, uint32_t ancestor)
{
    uint32_t at = id;

    TB_ASSERT(world != NULL);
    /* No deeper than there are actors: a ring of parents ends the walk. */
    for (size_t depth = 0; at != 0 && depth <= world->actor_count; depth++)
    {
        if (at == ancestor)
        {
            return true;
        }
        const level_actor *const actor = level_find_actor_const(world, at);
        at = actor != NULL ? actor->parent : 0;
    }
    return false;
}

size_t level_subtree(const level_world *world, uint32_t id, uint32_t *ids, size_t capacity)
{
    size_t count = 0;

    TB_ASSERT(world != NULL);
    TB_ASSERT(ids != NULL || capacity == 0);
    if (level_index_of(world, id) == SIZE_MAX)
    {
        return 0;
    }
    for (size_t index = 0; index < world->actor_count; index++)
    {
        if (!level_is_inside(world, world->actors[index].id, id))
        {
            continue;
        }
        if (count < capacity)
        {
            ids[count] = world->actors[index].id;
        }
        count++;
    }
    return count;
}

/* Remove the keys of actors that are no longer there. */
static void level_drop_orphan_keys(level_world *world)
{
    size_t kept = 0;

    for (size_t index = 0; index < world->key_count; index++)
    {
        if (level_index_of(world, world->keys[index].actor) != SIZE_MAX)
        {
            world->keys[kept] = world->keys[index];
            kept++;
        }
    }
    if (kept != world->key_count)
    {
        world->key_count = kept;
        world->keys_version++;
    }
}

bool level_remove_actor(level_world *world, uint32_t id)
{
    size_t kept = 0;

    TB_ASSERT(world != NULL);
    if (level_index_of(world, id) == SIZE_MAX)
    {
        return false;
    }
    /* Which go is decided before any goes: the walk to an actor's parents
     * reads them all. */
    bool *const doomed = (bool *)tb_calloc(world->actor_count, sizeof(*doomed));
    for (size_t index = 0; index < world->actor_count; index++)
    {
        doomed[index] = level_is_inside(world, world->actors[index].id, id);
    }
    for (size_t index = 0; index < world->actor_count; index++)
    {
        if (doomed[index])
        {
            world->slots[world->actors[index].id] = 0;
            continue;
        }
        world->actors[kept] = world->actors[index];
        kept++;
    }
    tb_free(doomed);
    world->actor_count = kept;
    level_index_from(world, 0);
    level_drop_orphan_keys(world);
    world->actors_version++;
    return true;
}

void level_clear_actors(level_world *world)
{
    TB_ASSERT(world != NULL);
    if (world->slot_capacity > 0)
    {
        memset(world->slots, 0, world->slot_capacity * sizeof(*world->slots));
    }
    world->actor_count = 0;
    world->key_count = 0;
    world->actors_version++;
    world->keys_version++;
}

float level_actor_radius(const level_actor *actor)
{
    TB_ASSERT(actor != NULL);
    return level_kind_radius[actor->kind] * actor->size;
}

tb_vec3 level_actor_center(const level_world *world, const level_actor *actor)
{
    TB_ASSERT(world != NULL && actor != NULL);
    return TB_LITERAL(tb_vec3){actor->x,
                               level_height_at(world, actor->x, actor->z) + actor->lift +
                                   level_actor_radius(actor),
                               actor->z};
}

bool level_actor_shown(const level_world *world, const level_actor *actor)
{
    TB_ASSERT(world != NULL && actor != NULL);
    for (size_t depth = 0; actor != NULL && depth <= world->actor_count; depth++)
    {
        if (actor->hidden)
        {
            return false;
        }
        actor = level_find_actor_const(world, actor->parent);
    }
    return true;
}

level_actor *level_pick_actor(level_world *world, tb_ray ray)
{
    level_actor *nearest = NULL;
    float nearest_distance = 0.0f;

    TB_ASSERT(world != NULL);
    for (size_t index = 0; index < world->actor_count; index++)
    {
        level_actor *const actor = &world->actors[index];
        const tb_sphere bounds = {level_actor_center(world, actor), level_actor_radius(actor)};
        float distance = 0.0f;
        if (actor->kind == LEVEL_GROUP || (world->playing && actor->taken) ||
            !level_actor_shown(world, actor) || !tb_ray_intersect_sphere(ray, bounds, &distance))
        {
            continue;
        }
        if (nearest == NULL || distance < nearest_distance)
        {
            nearest = actor;
            nearest_distance = distance;
        }
    }
    return nearest;
}

bool level_axis_along(tb_ray ray, tb_vec3 origin, tb_vec3 axis, float *along)
{
    /* The nearest points of two lines: the axis, and the ray. */
    const tb_vec3 between = tb_vec3_sub(origin, ray.origin);
    const float axis_axis = tb_vec3_dot(axis, axis);
    const float axis_ray = tb_vec3_dot(axis, ray.direction);
    const float ray_ray = tb_vec3_dot(ray.direction, ray.direction);
    const float axis_between = tb_vec3_dot(axis, between);
    const float ray_between = tb_vec3_dot(ray.direction, between);
    const float spread = axis_axis * ray_ray - axis_ray * axis_ray;

    TB_ASSERT(along != NULL);
    if (!(spread > LEVEL_PARALLEL * axis_axis * ray_ray))
    {
        return false;
    }
    *along = (axis_ray * ray_between - ray_ray * axis_between) / spread;
    return true;
}

/* ---------------------------------------------------------------------------
 * The hierarchy.
 * ------------------------------------------------------------------------- */

void level_children(const level_world *world, size_t *first, size_t *next)
{
    const size_t count = world->actor_count;
    /* Each parent's last child so far, the top's at the end. */
    size_t *const last = (size_t *)tb_malloc((count + 1u) * sizeof(*last));

    TB_ASSERT(world != NULL && first != NULL);
    TB_ASSERT(next != NULL || count == 0);
    for (size_t index = 0; index <= count; index++)
    {
        first[index] = SIZE_MAX;
        last[index] = SIZE_MAX;
    }
    for (size_t index = 0; index < count; index++)
    {
        const size_t found = level_index_of(world, world->actors[index].parent);
        /* An actor whose parent is not there is at the top. */
        const size_t parent = found != SIZE_MAX ? found : count;
        next[index] = SIZE_MAX;
        if (first[parent] == SIZE_MAX)
        {
            first[parent] = index;
        }
        else
        {
            next[last[parent]] = index;
        }
        last[parent] = index;
    }
    tb_free(last);
}

bool level_place_actor(level_world *world, uint32_t id, uint32_t parent, size_t index)
{
    const size_t at = level_index_of(world, id);

    TB_ASSERT(world != NULL);
    if (at == SIZE_MAX || parent == id ||
        (parent != 0 && level_index_of(world, parent) == SIZE_MAX))
    {
        return false;
    }
    const size_t to = index < world->actor_count ? index : world->actor_count - 1u;
    level_actor moved = world->actors[at];
    moved.parent = parent;
    if (to > at)
    {
        memmove(world->actors + at, world->actors + at + 1, (to - at) * sizeof(*world->actors));
    }
    else if (to < at)
    {
        memmove(world->actors + to + 1, world->actors + to, (at - to) * sizeof(*world->actors));
    }
    world->actors[to] = moved;
    level_index_from(world, to < at ? to : at);
    world->actors_version++;
    return true;
}

bool level_reparent(level_world *world, uint32_t id, uint32_t parent, size_t place)
{
    const size_t at = level_index_of(world, id);
    size_t before = SIZE_MAX; /* the sibling it goes before */
    size_t last = SIZE_MAX;   /* its last sibling to be */
    size_t counted = 0;

    TB_ASSERT(world != NULL);
    if (at == SIZE_MAX || (parent != 0 && level_index_of(world, parent) == SIZE_MAX) ||
        level_is_inside(world, parent, id))
    {
        return false;
    }
    for (size_t index = 0; index < world->actor_count && before == SIZE_MAX; index++)
    {
        if (index == at || world->actors[index].parent != parent)
        {
            continue;
        }
        if (counted == place)
        {
            before = index;
        }
        last = index;
        counted++;
    }
    /* Taking it out of the array moves those after it down by one. */
    size_t to = at;
    if (before != SIZE_MAX)
    {
        to = before > at ? before - 1u : before;
    }
    else if (last != SIZE_MAX)
    {
        to = last > at ? last : last + 1u;
    }
    return level_place_actor(world, id, parent, to);
}

level_actor *level_duplicate(level_world *world, uint32_t id)
{
    const size_t count = level_subtree(world, id, NULL, 0);
    size_t root = 0;

    TB_ASSERT(world != NULL);
    if (count == 0 || world->actor_count + count > LEVEL_MOST_ACTORS)
    {
        return NULL;
    }
    uint32_t *const ids = (uint32_t *)tb_malloc(count * sizeof(*ids));
    /* The copy of the `index`th actor has the id `first_copy + index`. */
    const uint32_t first_copy = world->next_id + 1u;
    (void)level_subtree(world, id, ids, count);
    for (size_t index = 0; index < count; index++)
    {
        const level_kind kind = world->actors[level_index_of(world, ids[index])].kind;
        if (kind == LEVEL_PLAYER || kind == LEVEL_FINISH)
        {
            tb_free(ids);
            return NULL;
        }
        root = ids[index] == id ? index : root;
    }
    for (size_t index = 0; index < count; index++)
    {
        const uint32_t source = ids[index];
        level_actor made = world->actors[level_index_of(world, source)];
        size_t from = 0;
        const size_t key_count = level_keys_of(world, source, &from);

        if (index == root)
        {
            const size_t length = tb_str_length(made.name);
            (void)tb_fmt_buffer(made.name + length, sizeof(made.name) - length, " copy");
        }
        for (size_t parent = 0; index != root && parent < count; parent++)
        {
            if (ids[parent] == made.parent)
            {
                made.parent = first_copy + (uint32_t)parent;
                break;
            }
        }
        made.id = first_copy + (uint32_t)index;
        (void)level_insert_actor(world, world->actor_count, &made);
        for (size_t key = 0; key < key_count; key++)
        {
            /* Putting a key moves the keys after it: the source's are
             * found again each time. */
            (void)level_keys_of(world, source, &from);
            level_key again = world->keys[from + key];
            again.id = 0;
            again.actor = made.id;
            (void)level_put_key(world, &again);
        }
    }
    tb_free(ids);
    return level_find_actor(world, first_copy + (uint32_t)root);
}

/* ---------------------------------------------------------------------------
 * Keys.
 * ------------------------------------------------------------------------- */

/* The first key that is not before an actor's key at a time. */
static size_t level_key_lower(const level_world *world, uint32_t actor, float time)
{
    size_t low = 0;
    size_t high = world->key_count;

    while (low < high)
    {
        const size_t middle = low + (high - low) / 2u;
        const level_key *const key = &world->keys[middle];
        if (key->actor < actor || (key->actor == actor && key->time < time))
        {
            low = middle + 1u;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

level_key *level_find_key(level_world *world, uint32_t id)
{
    TB_ASSERT(world != NULL);
    for (size_t index = 0; id != 0 && index < world->key_count; index++)
    {
        if (world->keys[index].id == id)
        {
            return &world->keys[index];
        }
    }
    return NULL;
}

bool level_remove_key(level_world *world, uint32_t id)
{
    level_key *const key = level_find_key(world, id);

    if (key == NULL)
    {
        return false;
    }
    const size_t index = (size_t)(key - world->keys);
    memmove(key, key + 1, (world->key_count - index - 1u) * sizeof(*key));
    world->key_count--;
    world->keys_version++;
    return true;
}

uint32_t level_put_key(level_world *world, const level_key *key)
{
    level_key made = *key;

    TB_ASSERT(world != NULL);
    if (level_index_of(world, key->actor) == SIZE_MAX)
    {
        return 0;
    }
    if (made.id != 0)
    {
        (void)level_remove_key(world, made.id);
    }
    if (world->key_count == LEVEL_MOST_KEYS)
    {
        return 0;
    }
    if (made.id == 0)
    {
        made.id = world->next_key + 1u;
    }
    world->next_key = made.id > world->next_key ? made.id : world->next_key;
    made.time = level_clamp(made.time, 0.0f, LEVEL_LONGEST);
    if (world->key_count == world->key_capacity)
    {
        world->key_capacity = world->key_capacity == 0 ? LEVEL_FIRST_KEYS : world->key_capacity * 2;
        world->keys =
            (level_key *)tb_realloc_array(world->keys, world->key_capacity, sizeof(*world->keys));
    }
    const size_t at = level_key_lower(world, made.actor, made.time);
    memmove(world->keys + at + 1, world->keys + at, (world->key_count - at) * sizeof(*world->keys));
    world->keys[at] = made;
    world->key_count++;
    world->keys_version++;
    /* The animation lasts as long as its last key at least. */
    world->length = made.time > world->length ? made.time : world->length;
    return made.id;
}

size_t level_keys_of(const level_world *world, uint32_t actor, size_t *first)
{
    const size_t from = level_key_lower(world, actor, -1.0f);
    size_t count = 0;

    TB_ASSERT(first != NULL);
    while (from + count < world->key_count && world->keys[from + count].actor == actor)
    {
        count++;
    }
    *first = from;
    return count;
}

level_key *level_key_at(level_world *world, uint32_t actor, float time)
{
    size_t first = 0;
    const size_t count = level_keys_of(world, actor, &first);

    for (size_t index = 0; index < count; index++)
    {
        if (fabsf(world->keys[first + index].time - time) <= LEVEL_KEY_NEAR)
        {
            return &world->keys[first + index];
        }
    }
    return NULL;
}

/* Where `count` keys from `first` on, of one actor, put it at a time. */
static void level_sample_keys(const level_key *keys, size_t count, float time, float *x, float *z)
{
    size_t after = 0;

    while (after < count && keys[after].time <= time)
    {
        after++;
    }
    if (after == 0 || after == count)
    {
        /* Before its first key it is at the first; after its last, the last. */
        const level_key *const end = &keys[after == 0 ? 0 : count - 1u];
        *x = end->x;
        *z = end->z;
        return;
    }
    const level_key *const from = &keys[after - 1u];
    const level_key *const to = &keys[after];
    const float span = to->time - from->time;
    const float along = span > 0.0f ? (time - from->time) / span : 0.0f;
    *x = from->x + (to->x - from->x) * along;
    *z = from->z + (to->z - from->z) * along;
}

bool level_sample(const level_world *world, uint32_t actor, float time, float *x, float *z)
{
    size_t first = 0;
    const size_t count = level_keys_of(world, actor, &first);

    TB_ASSERT(x != NULL && z != NULL);
    if (count == 0)
    {
        return false;
    }
    level_sample_keys(world->keys + first, count, time, x, z);
    return true;
}

void level_set_time(level_world *world, float time)
{
    size_t first = 0;

    TB_ASSERT(world != NULL);
    world->time = level_clamp(time, 0.0f, world->length);
    while (first < world->key_count)
    {
        const uint32_t id = world->keys[first].actor;
        level_actor *const actor = level_find_actor(world, id);
        size_t count = 1;
        float x = 0.0f;
        float z = 0.0f;
        while (first + count < world->key_count && world->keys[first + count].actor == id)
        {
            count++;
        }
        if (actor != NULL)
        {
            level_sample_keys(world->keys + first, count, world->time, &x, &z);
            level_move_actor(world, actor, x, z);
        }
        first += count;
    }
}

/* ---------------------------------------------------------------------------
 * Play.
 * ------------------------------------------------------------------------- */

bool level_play_begin(level_world *world)
{
    TB_ASSERT(world != NULL);
    if (world->playing || level_first_of(world, LEVEL_PLAYER) == NULL)
    {
        return false;
    }
    for (size_t index = 0; index < world->actor_count; index++)
    {
        level_actor *const actor = &world->actors[index];
        actor->home_x = actor->x;
        actor->home_z = actor->z;
        actor->home_yaw = actor->yaw;
        actor->taken = false;
    }
    world->collected = 0;
    world->score = 0;
    world->playing = true;
    return true;
}

void level_play_end(level_world *world)
{
    TB_ASSERT(world != NULL);
    if (!world->playing)
    {
        return;
    }
    for (size_t index = 0; index < world->actor_count; index++)
    {
        level_actor *const actor = &world->actors[index];
        actor->x = actor->home_x;
        actor->z = actor->home_z;
        actor->yaw = actor->home_yaw;
        actor->taken = false;
    }
    world->playing = false;
}

/* Whether two actors are within a distance of each other on the ground. */
static bool level_near(const level_actor *a, const level_actor *b, float distance)
{
    return hypotf(a->x - b->x, a->z - b->z) <= distance;
}

/* Send the player, and every enemy, back to where they were placed. */
static void level_play_restart(level_world *world)
{
    for (size_t index = 0; index < world->actor_count; index++)
    {
        level_actor *const actor = &world->actors[index];
        if (actor->kind == LEVEL_PLAYER || actor->kind == LEVEL_ENEMY)
        {
            actor->x = actor->home_x;
            actor->z = actor->home_z;
            actor->yaw = actor->home_yaw;
        }
    }
}

/* Move an enemy a step toward a point, facing it. */
static void level_enemy_toward(const level_world *world, level_actor *enemy, float x, float z,
                               float seconds)
{
    const float away = hypotf(x - enemy->x, z - enemy->z);

    if (!(away > 0.0f))
    {
        return;
    }
    const float step = enemy->speed * seconds / away;
    const float part = step < 1.0f ? step : 1.0f;
    level_move_actor(world, enemy, enemy->x + (x - enemy->x) * part,
                     enemy->z + (z - enemy->z) * part);
    enemy->yaw = atan2f(x - enemy->x, z - enemy->z);
}

/* What an enemy does in a step, by its mood. */
static void level_enemy_step(const level_world *world, level_actor *enemy,
                             const level_actor *player, float seconds)
{
    const float away = hypotf(player->x - enemy->x, player->z - enemy->z);

    if (enemy->mood == LEVEL_MOOD_SLEEPS)
    {
        return;
    }
    if (away <= enemy->sight)
    {
        level_enemy_toward(world, enemy, player->x, player->z, seconds);
    }
    else if (enemy->mood == LEVEL_MOOD_GUARDS)
    {
        level_enemy_toward(world, enemy, enemy->home_x, enemy->home_z, seconds);
    }
}

level_play_event level_play_step(level_world *world, float right, float forward, float seconds)
{
    level_actor *const player = level_first_of(world, LEVEL_PLAYER);
    level_play_event happened = LEVEL_PLAY_NOTHING;

    TB_ASSERT(world != NULL);
    if (!world->playing || player == NULL || !(seconds > 0.0f))
    {
        return LEVEL_PLAY_NOTHING;
    }
    const float length = hypotf(right, forward);
    if (length > 0.0f)
    {
        /* As fast along a diagonal as along an axis. */
        const float scale = player->speed * seconds / (length > 1.0f ? length : 1.0f);
        level_move_actor(world, player, player->x + right * scale, player->z - forward * scale);
        player->yaw = atan2f(right, -forward) + TB_PI;
    }
    for (size_t index = 0; index < world->actor_count; index++)
    {
        level_actor *const actor = &world->actors[index];
        if (actor->kind == LEVEL_GROUP || !level_actor_shown(world, actor))
        {
            continue;
        }
        if (actor->kind == LEVEL_ENEMY)
        {
            level_enemy_step(world, actor, player, seconds);
            if (level_near(actor, player, LEVEL_TOUCH))
            {
                level_play_restart(world);
                return LEVEL_PLAY_CAUGHT;
            }
        }
        else if (actor->kind == LEVEL_PICKUP && !actor->taken &&
                 level_near(actor, player, LEVEL_TOUCH))
        {
            actor->taken = true;
            world->collected++;
            world->score += actor->value;
            happened = LEVEL_PLAY_COLLECTED;
        }
        else if (actor->kind == LEVEL_FINISH && level_near(actor, player, actor->reach))
        {
            return LEVEL_PLAY_FINISHED;
        }
    }
    return happened;
}

/* ---------------------------------------------------------------------------
 * The worlds a designer starts from.
 * ------------------------------------------------------------------------- */

void level_world_init_empty(level_world *world)
{
    TB_ASSERT(world != NULL);
    *world = TB_LITERAL(level_world){.length = LEVEL_FIRST_LENGTH};
    world->terrain_version = 1;
}

void level_world_free(level_world *world)
{
    TB_ASSERT(world != NULL);
    tb_free(world->actors);
    tb_free(world->slots);
    tb_free(world->keys);
    *world = TB_LITERAL(level_world) TB_ZERO;
}

void level_world_init(level_world *world)
{
    static const struct
    {
        level_kind kind;
        float x;
        float z;
    } placed[] = {
        {LEVEL_PLAYER, -11.0f, 11.0f}, {LEVEL_FINISH, 11.0f, -11.0f}, {LEVEL_ENEMY, -2.0f, 2.0f},
        {LEVEL_ENEMY, 7.0f, -3.0f},    {LEVEL_ENEMY, 1.0f, -10.0f},   {LEVEL_PICKUP, -7.0f, 5.0f},
        {LEVEL_PICKUP, -3.0f, -5.0f},  {LEVEL_PICKUP, 5.0f, 4.0f},    {LEVEL_PICKUP, 9.0f, -7.0f},
        {LEVEL_CRATE, -9.0f, -2.0f},   {LEVEL_CRATE, -7.6f, -2.8f},   {LEVEL_CRATE, 3.0f, 9.0f},
    };

    level_world_init_empty(world);
    level_hills(world, 7u);
    for (size_t index = 0; index < sizeof(placed) / sizeof(placed[0]); index++)
    {
        (void)level_add_actor(world, placed[index].kind, placed[index].x, placed[index].z);
    }
}

void level_generate(level_world *world, size_t count, size_t group)
{
    static const level_kind kinds[] = {LEVEL_CRATE, LEVEL_PICKUP, LEVEL_ENEMY};
    const size_t each = group > 0 ? group : 1u;
    const float edge = LEVEL_HALF - 1.0f;
    uint32_t outer = 0;
    uint32_t inner = 0;

    TB_ASSERT(world != NULL);
    level_clear_actors(world);
    for (size_t index = 0; index < count; index++)
    {
        level_actor made = level_actor_of(kinds[index % (sizeof(kinds) / sizeof(kinds[0]))]);
        /* A group of groups for every `each` groups, and a group for every
         * `each` actors. */
        if (index % (each * each) == 0)
        {
            level_actor folder = level_actor_of(LEVEL_GROUP);
            (void)tb_fmt_buffer(folder.name, sizeof(folder.name), "Region %u",
                                (unsigned)(index / (each * each)) + 1u);
            const level_actor *const added = level_append(world, &folder);
            outer = added != NULL ? added->id : 0;
        }
        if (index % each == 0)
        {
            level_actor folder = level_actor_of(LEVEL_GROUP);
            folder.parent = outer;
            (void)tb_fmt_buffer(folder.name, sizeof(folder.name), "Group %u",
                                (unsigned)(index / each) + 1u);
            const level_actor *const added = level_append(world, &folder);
            inner = added != NULL ? added->id : 0;
        }
        made.parent = inner;
        (void)tb_fmt_buffer(made.name, sizeof(made.name), "%s %u", level_kind_name(made.kind),
                            (unsigned)index + 1u);
        /* Rows across the terrain, a hundred to a row. */
        made.x = -edge + (float)(index % 100u) * (2.0f * edge / 100.0f);
        made.z = -edge + (float)((index / 100u) % 100u) * (2.0f * edge / 100.0f);
        if (level_append(world, &made) == NULL)
        {
            return;
        }
    }
}
