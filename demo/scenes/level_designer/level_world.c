#include "level_world.h"

#include "badger/assert.h"
#include "badger/fmt.h"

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
/* Play: meters a second the player and an enemy move, how near an enemy
 * gives chase, and how near two things touch. */
#define LEVEL_PLAYER_SPEED 7.0f
#define LEVEL_ENEMY_SPEED 2.6f
#define LEVEL_ENEMY_SIGHT 11.0f
#define LEVEL_TOUCH 0.9f
#define LEVEL_FINISH_REACH 1.6f

static const char *const level_kind_names[LEVEL_KIND_COUNT] = {"Player", "Enemy", "Pickup",
                                                               "Finish", "Crate"};
/* Each kind's radius at a size of 1. */
static const float level_kind_radius[LEVEL_KIND_COUNT] = {0.9f, 0.8f, 0.5f, 1.7f, 0.7f};

const char *level_kind_name(level_kind kind)
{
    return (size_t)kind < LEVEL_KIND_COUNT ? level_kind_names[kind] : "Actor";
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
            vertex->position =
                (tb_vec3){(float)column * LEVEL_CELL - LEVEL_HALF, level_height(world, column, row),
                          (float)row * LEVEL_CELL - LEVEL_HALF};
            vertex->normal = tb_vec3_normalize((tb_vec3){-slope_x, 1.0f, -slope_z});
            vertex->uv = (tb_vec2){(float)column, (float)row};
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

level_actor *level_find_actor(level_world *world, uint32_t id)
{
    TB_ASSERT(world != NULL);
    for (size_t index = 0; id != 0 && index < world->actor_count; index++)
    {
        if (world->actors[index].id == id)
        {
            return &world->actors[index];
        }
    }
    return NULL;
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
    if (world->actor_count == LEVEL_MOST_ACTORS)
    {
        return NULL;
    }
    actor = &world->actors[world->actor_count];
    world->actor_count++;
    world->next_id++;
    *actor = (level_actor){.id = world->next_id, .kind = kind, .size = 1.0f};
    if (single)
    {
        (void)tb_fmt_buffer(actor->name, sizeof(actor->name), "%s", level_kind_name(kind));
    }
    else
    {
        (void)tb_fmt_buffer(actor->name, sizeof(actor->name), "%s %u", level_kind_name(kind),
                            (unsigned)level_count_of(world, kind));
    }
    level_move_actor(world, actor, x, z);
    world->actors_version++;
    return actor;
}

bool level_remove_actor(level_world *world, uint32_t id)
{
    level_actor *const actor = level_find_actor(world, id);

    if (actor == NULL)
    {
        return false;
    }
    const size_t index = (size_t)(actor - world->actors);
    memmove(actor, actor + 1, (world->actor_count - index - 1u) * sizeof(*actor));
    world->actor_count--;
    world->actors_version++;
    return true;
}

void level_clear_actors(level_world *world)
{
    TB_ASSERT(world != NULL);
    world->actor_count = 0;
    world->actors_version++;
}

float level_actor_radius(const level_actor *actor)
{
    TB_ASSERT(actor != NULL);
    return level_kind_radius[actor->kind] * actor->size;
}

tb_vec3 level_actor_center(const level_world *world, const level_actor *actor)
{
    TB_ASSERT(world != NULL && actor != NULL);
    return (tb_vec3){
        actor->x, level_height_at(world, actor->x, actor->z) + level_actor_radius(actor), actor->z};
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
        if (actor->hidden || (world->playing && actor->taken) ||
            !tb_ray_intersect_sphere(ray, bounds, &distance))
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
        const float scale = LEVEL_PLAYER_SPEED * seconds / (length > 1.0f ? length : 1.0f);
        level_move_actor(world, player, player->x + right * scale, player->z - forward * scale);
        player->yaw = atan2f(right, -forward) + TB_PI;
    }
    for (size_t index = 0; index < world->actor_count; index++)
    {
        level_actor *const actor = &world->actors[index];
        if (actor->hidden)
        {
            continue;
        }
        if (actor->kind == LEVEL_ENEMY)
        {
            const float away = hypotf(player->x - actor->x, player->z - actor->z);
            if (away <= LEVEL_ENEMY_SIGHT && away > 0.0f)
            {
                const float step = LEVEL_ENEMY_SPEED * seconds / away;
                level_move_actor(world, actor, actor->x + (player->x - actor->x) * step,
                                 actor->z + (player->z - actor->z) * step);
                actor->yaw = atan2f(player->x - actor->x, player->z - actor->z);
            }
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
            happened = LEVEL_PLAY_COLLECTED;
        }
        else if (actor->kind == LEVEL_FINISH && level_near(actor, player, LEVEL_FINISH_REACH))
        {
            return LEVEL_PLAY_FINISHED;
        }
    }
    return happened;
}

/* ---------------------------------------------------------------------------
 * The world a designer starts from.
 * ------------------------------------------------------------------------- */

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

    TB_ASSERT(world != NULL);
    *world = (level_world){0};
    level_hills(world, 7u);
    for (size_t index = 0; index < sizeof(placed) / sizeof(placed[0]); index++)
    {
        (void)level_add_actor(world, placed[index].kind, placed[index].x, placed[index].z);
    }
}
