/* The level designer's world: a terrain of heights on a grid, the actors
 * placed on it, and the small game played in it. It knows nothing of the
 * GUI or the renderer but the vertices it fills, so that it is tested
 * alone. */
#ifndef LEVEL_WORLD_H
#define LEVEL_WORLD_H

#include "badger/geometry.h"
#include "badger/math.h"
#include "badger/renderer.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The terrain: vertices a side, and meters a side, centered on the origin. */
#define LEVEL_GRID 33u
#define LEVEL_SIZE 32.0f
#define LEVEL_VERTEX_COUNT (LEVEL_GRID * LEVEL_GRID)
#define LEVEL_INDEX_COUNT ((LEVEL_GRID - 1u) * (LEVEL_GRID - 1u) * 6u)
/* The heights a brush may reach, in meters. */
#define LEVEL_LOWEST (-4.0f)
#define LEVEL_HIGHEST 8.0f

#define LEVEL_MOST_ACTORS 96u
#define LEVEL_NAME_CAPACITY 32u

/* What an actor is. */
typedef enum level_kind
{
    LEVEL_PLAYER, /* the one the player moves; a level has one */
    LEVEL_ENEMY,  /* chases the player, and sends them back to the start */
    LEVEL_PICKUP, /* collected by touching it */
    LEVEL_FINISH, /* the area that ends the level; a level has one */
    LEVEL_CRATE,  /* scenery */
    LEVEL_KIND_COUNT
} level_kind;

typedef struct level_actor
{
    uint32_t id; /* never reused in a world; 0 is no actor */
    level_kind kind;
    char name[LEVEL_NAME_CAPACITY];
    float x; /* meters, on the terrain */
    float z;
    float yaw;  /* radians about Y */
    float size; /* a factor on its kind's size */
    bool hidden;
    /* While the level is played: where it was placed, and whether a pickup
     * was collected. */
    float home_x;
    float home_z;
    float home_yaw;
    bool taken;
} level_actor;

/* How a brush changes the heights under it. */
typedef enum level_brush
{
    LEVEL_BRUSH_RAISE,
    LEVEL_BRUSH_LOWER,
    LEVEL_BRUSH_SMOOTH,
    LEVEL_BRUSH_FLATTEN,
    LEVEL_BRUSH_COUNT
} level_brush;

/* What a step of play did. */
typedef enum level_play_event
{
    LEVEL_PLAY_NOTHING,
    LEVEL_PLAY_COLLECTED, /* a pickup was taken */
    LEVEL_PLAY_CAUGHT,    /* an enemy touched the player, who is back at the start */
    LEVEL_PLAY_FINISHED   /* the player reached the finish */
} level_play_event;

typedef struct level_world
{
    float heights[LEVEL_VERTEX_COUNT]; /* row by row along Z, each along X */
    uint64_t terrain_version;          /* grows when a height changes */
    level_actor actors[LEVEL_MOST_ACTORS];
    size_t actor_count;
    uint32_t next_id;
    uint64_t actors_version; /* grows when an actor is added, removed or renamed */
    bool playing;
    size_t collected; /* pickups taken in this play */
} level_world;

/* A world of rolling ground with a small level on it: a player, enemies,
 * pickups, crates and a finish. */
void level_world_init(level_world *world);

/* A kind's name: "Player". */
const char *level_kind_name(level_kind kind);

/* --- The terrain. --- */

/* The ground's height at a point, between the grid's heights; a point off
 * the terrain is the nearest point on it. */
float level_height_at(const level_world *world, float x, float z);
/* Whether a point is over the terrain. */
bool level_on_terrain(float x, float z);
/* Where a ray first meets the ground; false when it does not. */
bool level_ray_terrain(const level_world *world, tb_ray ray, tb_vec3 *hit);
/* Move the heights within `radius` of a point by a brush, `strength`
 * meters a second at its middle, for `seconds`. */
void level_sculpt(level_world *world, float x, float z, float radius, float strength,
                  level_brush brush, float seconds);
/* Every height to 0. */
void level_flatten(level_world *world);
/* Rolling hills, the same for the same seed. */
void level_hills(level_world *world, uint32_t seed);
/* The terrain's triangles: LEVEL_VERTEX_COUNT vertices with their normals,
 * and LEVEL_INDEX_COUNT indices. */
void level_build_mesh(const level_world *world, tb_mesh_vertex *vertices, uint32_t *indices);

/* --- Actors. --- */

/* Add an actor at a point of the terrain, clamped onto it. A level has one
 * player and one finish: adding another moves the one it has. NULL when
 * the world is full. */
level_actor *level_add_actor(level_world *world, level_kind kind, float x, float z);
/* An actor by its id; NULL when there is none. */
level_actor *level_find_actor(level_world *world, uint32_t id);
/* The first actor of a kind; NULL when there is none. */
level_actor *level_first_of(level_world *world, level_kind kind);
bool level_remove_actor(level_world *world, uint32_t id);
/* Remove every actor. */
void level_clear_actors(level_world *world);
/* Move an actor to a point, clamped onto the terrain. */
void level_move_actor(const level_world *world, level_actor *actor, float x, float z);
/* Where an actor's middle is, on the ground under it. */
tb_vec3 level_actor_center(const level_world *world, const level_actor *actor);
/* The radius of the sphere an actor is picked and touched by. */
float level_actor_radius(const level_actor *actor);
/* The actor a ray meets first, hidden ones passed over; NULL for none. */
level_actor *level_pick_actor(level_world *world, tb_ray ray);
/* How many actors of a kind there are. */
size_t level_count_of(const level_world *world, level_kind kind);

/* --- Play. --- */

/* Begin playing: false, with nothing changed, without a player. */
bool level_play_begin(level_world *world);
/* Stop playing: every actor is back where it was placed. */
void level_play_end(level_world *world);
/* A step of play: the player moves by `right` and `forward`, each from -1
 * to 1, along X and -Z; enemies near them give chase. */
level_play_event level_play_step(level_world *world, float right, float forward, float seconds);

#endif
