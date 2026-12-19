/* The level editor's world: a terrain of heights on a grid, the actors
 * placed on it in a hierarchy, the keys that move them over time, and the
 * small game played in it. It knows nothing of the GUI or the renderer but
 * the vertices it fills, so that it is tested alone.
 *
 * A world owns memory: level_world_init() makes one, and level_world_free()
 * releases it. A pointer to an actor or a key is good until the next
 * actor or key is added or removed; an id is good for the world's life. */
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

/* The most actors a level holds: a generated level of ten thousand fits. */
#define LEVEL_MOST_ACTORS 16384u
#define LEVEL_NAME_CAPACITY 32u
/* The most keys a level holds, and the seconds its animation may last. */
#define LEVEL_MOST_KEYS 65536u
#define LEVEL_LONGEST 600.0f
/* Two keys of an actor nearer in time than this are one key. */
#define LEVEL_KEY_NEAR 0.0005f

/* What an actor is. */
typedef enum level_kind
{
    LEVEL_PLAYER, /* the one the player moves; a level has one */
    LEVEL_ENEMY,  /* chases the player, and sends them back to the start */
    LEVEL_PICKUP, /* collected by touching it */
    LEVEL_FINISH, /* the area that ends the level; a level has one */
    LEVEL_CRATE,  /* scenery */
    LEVEL_GROUP,  /* nothing to see: a folder of other actors */
    LEVEL_KIND_COUNT
} level_kind;

/* What an enemy does about the player. */
typedef enum level_mood
{
    LEVEL_MOOD_CHASES, /* gives chase while the player is in sight */
    LEVEL_MOOD_GUARDS, /* gives chase in sight, and walks home out of it */
    LEVEL_MOOD_SLEEPS, /* never moves; touching it still catches the player */
    LEVEL_MOOD_COUNT
} level_mood;

typedef struct level_actor
{
    uint32_t id;     /* never reused in a world; 0 is no actor */
    uint32_t parent; /* the actor it is in; 0 at the top */
    level_kind kind;
    char name[LEVEL_NAME_CAPACITY];
    float x; /* meters, on the terrain */
    float z;
    float lift; /* meters above the ground */
    float yaw;  /* radians about Y */
    float size; /* a factor on its kind's size */
    bool hidden;
    tb_vec4 color; /* its material's */
    /* What only some kinds use. */
    float speed;   /* a player's and an enemy's, meters a second */
    float sight;   /* how near an enemy sees the player, meters */
    int32_t mood;  /* an enemy's level_mood */
    int32_t value; /* what collecting a pickup is worth */
    float reach;   /* how near a finish ends the level, meters */
    int32_t stack; /* how many crates stand on one another */
    /* While the level is played: where it was placed, and whether a pickup
     * was collected. */
    float home_x;
    float home_z;
    float home_yaw;
    bool taken;
} level_actor;

/* Where an actor is at a time: between two keys it is between their
 * places. */
typedef struct level_key
{
    uint32_t id; /* never reused in a world; 0 is no key */
    uint32_t actor;
    float time; /* seconds from the animation's start */
    float x;
    float z;
} level_key;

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
    /* The actors. Those of one parent are in the hierarchy in the order
     * they have here. */
    level_actor *actors;
    size_t actor_count;
    size_t actor_capacity;
    uint32_t next_id;
    /* Grows when an actor is added, removed, renamed, hidden, or moved in
     * the hierarchy: when a list of them would read otherwise. */
    uint64_t actors_version;
    /* Where each id's actor is: its index and one, or 0 for none. */
    uint32_t *slots;
    size_t slot_capacity;
    /* The keys, each actor's together and in the order of their times. */
    level_key *keys;
    size_t key_count;
    size_t key_capacity;
    uint32_t next_key;
    uint64_t keys_version; /* grows when a key is added, removed or changed */
    float length;          /* seconds the animation lasts */
    float time;            /* the time the animated actors are shown at */
    bool playing;
    size_t collected; /* pickups taken in this play */
    int32_t score;    /* what they were worth */
} level_world;

/* A world of rolling ground with a small level on it: a player, enemies,
 * pickups, crates and a finish. `world` is memory not yet a world. */
void level_world_init(level_world *world);
/* A world of flat ground with nothing on it. */
void level_world_init_empty(level_world *world);
/* Release what a world holds; it is zero, and may be made again. */
void level_world_free(level_world *world);

/* A kind's name: "Player". */
const char *level_kind_name(level_kind kind);
/* A mood's name: "Chases". */
const char *level_mood_name(level_mood mood);
/* The color a kind's actors are made with. */
tb_vec4 level_kind_color(level_kind kind);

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

/* An actor of a kind with the values its kind begins with, and no id: not
 * yet in any world. */
level_actor level_actor_of(level_kind kind);

/* Add an actor at a point of the terrain, clamped onto it, at the top of
 * the hierarchy, with its kind's values. A level has one player and one
 * finish: adding another moves the one it has. NULL when the world is
 * full. */
level_actor *level_add_actor(level_world *world, level_kind kind, float x, float z);
/* Put a copy of an actor in the world at an index, with the id, the parent
 * and every value it has: what was removed, back where it was. NULL when
 * the world is full, or has an actor of its id. */
level_actor *level_insert_actor(level_world *world, size_t index, const level_actor *actor);
/* An actor by its id; NULL when there is none. */
level_actor *level_find_actor(level_world *world, uint32_t id);
const level_actor *level_find_actor_const(const level_world *world, uint32_t id);
/* Where an actor is among the world's; SIZE_MAX for none. */
size_t level_index_of(const level_world *world, uint32_t id);
/* The first actor of a kind; NULL when there is none. */
level_actor *level_first_of(level_world *world, level_kind kind);
/* Remove an actor, every actor in it, and their keys. */
bool level_remove_actor(level_world *world, uint32_t id);
/* Remove every actor and every key. */
void level_clear_actors(level_world *world);
/* Move an actor to a point, clamped onto the terrain. */
void level_move_actor(const level_world *world, level_actor *actor, float x, float z);
/* Give an actor another name, cut to what a name holds. */
void level_rename_actor(level_world *world, level_actor *actor, const char *name, size_t length);
/* Where an actor's middle is, over the ground under it. */
tb_vec3 level_actor_center(const level_world *world, const level_actor *actor);
/* The radius of the sphere an actor is picked and touched by. */
float level_actor_radius(const level_actor *actor);
/* Whether an actor is seen: neither it nor an actor it is in is hidden. */
bool level_actor_shown(const level_world *world, const level_actor *actor);
/* The actor a ray meets first, hidden ones and groups passed over; NULL
 * for none. */
level_actor *level_pick_actor(level_world *world, tb_ray ray);
/* How many actors of a kind there are. */
size_t level_count_of(const level_world *world, level_kind kind);

/* How far along an axis through a point the point of it nearest a ray is,
 * in meters: what a handle dragged along the axis reads the mouse by.
 * False when the ray runs along the axis, and no point is nearest. */
bool level_axis_along(tb_ray ray, tb_vec3 origin, tb_vec3 axis, float *along);

/* --- The hierarchy. --- */

/* Whether an actor is another, or in it at any depth. */
bool level_is_inside(const level_world *world, uint32_t id, uint32_t ancestor);
/* The ids of an actor and of every actor in it, in the world's order.
 * Returns how many there are, which may be more than `capacity`. */
size_t level_subtree(const level_world *world, uint32_t id, uint32_t *ids, size_t capacity);
/* Each actor's first child and next sibling, as indices among the world's
 * actors, SIZE_MAX for none: `first` has an entry for each actor and one
 * more, the last, for the top of the hierarchy; `next` one for each
 * actor. */
void level_children(const level_world *world, size_t *first, size_t *next);
/* Move an actor to another parent, 0 for the top, before the child that is
 * `place`th among that parent's children with the actor itself not
 * counted; past the last is at the end. False, with nothing changed, for a
 * parent that is the actor or in it, or an id not there. */
bool level_reparent(level_world *world, uint32_t id, uint32_t parent, size_t place);
/* Give an actor a parent and an index among the world's actors, with no
 * check but that both exist: what an undo puts back. */
bool level_place_actor(level_world *world, uint32_t id, uint32_t parent, size_t index);
/* Copy an actor and every actor in it, beside the first, named after it.
 * NULL when the world would be full, or the copy would be a second player
 * or finish. */
level_actor *level_duplicate(level_world *world, uint32_t id);

/* --- Keys. --- */

/* A key by its id; NULL when there is none. */
level_key *level_find_key(level_world *world, uint32_t id);
/* Put a key in the world: one with an id the world has replaces it, one
 * with an id it has not is put back with that id, and one with id 0 is
 * new. Its time is kept within the animation. Returns its id; 0 when the
 * world is full or its actor is not there. */
uint32_t level_put_key(level_world *world, const level_key *key);
bool level_remove_key(level_world *world, uint32_t id);
/* The key of an actor at a time, within LEVEL_KEY_NEAR; NULL for none. */
level_key *level_key_at(level_world *world, uint32_t actor, float time);
/* An actor's keys: the first's index among the world's, and how many. */
size_t level_keys_of(const level_world *world, uint32_t actor, size_t *first);
/* Where an actor's keys put it at a time; false when it has none. */
bool level_sample(const level_world *world, uint32_t actor, float time, float *x, float *z);
/* Show the animation at a time: every actor with keys is moved to where
 * they put it. */
void level_set_time(level_world *world, float time);

/* --- Play. --- */

/* Begin playing: false, with nothing changed, without a player. */
bool level_play_begin(level_world *world);
/* Stop playing: every actor is back where it was placed. */
void level_play_end(level_world *world);
/* A step of play: the player moves by `right` and `forward`, each from -1
 * to 1, along X and -Z; enemies that see them give chase. */
level_play_event level_play_step(level_world *world, float right, float forward, float seconds);

/* --- A level made to measure. --- */

/* Replace the actors with `count` generated ones, in groups of `group`
 * and groups of groups, for testing a long hierarchy. */
void level_generate(level_world *world, size_t count, size_t group);

#endif
