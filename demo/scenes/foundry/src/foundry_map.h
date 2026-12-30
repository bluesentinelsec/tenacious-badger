/* The foundry's map, without a renderer: a grid of sectors, each with a floor and a
 * ceiling at heights of its own, as the first shooters' maps were made; the faces that
 * close it; its lamps; walking through it; and the way the camera takes by itself.
 *
 * The grid's columns go along the world's X and its rows along Z, each a cell of
 * FOUNDRY_CELL meters, from 0. Heights are up Y. */
#ifndef FOUNDRY_MAP_H
#define FOUNDRY_MAP_H

#include "badger/math.h"

#include <stdbool.h>
#include <stddef.h>

#define FOUNDRY_COLUMNS 32
#define FOUNDRY_ROWS 29
/* Meters a side of a cell. */
#define FOUNDRY_CELL 2.0f
/* The highest step that is walked up. */
#define FOUNDRY_STEP 0.45f
/* From the feet to the eyes. */
#define FOUNDRY_EYES 1.7f

typedef enum foundry_surface
{
    FOUNDRY_PLATES, /* worn steel, in large plates */
    FOUNDRY_GRID,   /* rusted panels in a frame */
    FOUNDRY_SLABS,  /* concrete */
    FOUNDRY_TREAD,  /* steel to walk on */
    FOUNDRY_TILES,  /* stone */
    FOUNDRY_IRON,   /* corrugated */
    FOUNDRY_ROCK,
    FOUNDRY_PAINT, /* blue paint on steel */
    FOUNDRY_LAVA,
    FOUNDRY_SURFACE_COUNT
} foundry_surface;

typedef struct foundry_sector
{
    char letter; /* in the map's plan */
    float floor;
    float ceiling;
    foundry_surface ground;
    foundry_surface walls;
    foundry_surface roof;
} foundry_sector;

/* The sector of a cell; NULL where it is solid, or out of the map. */
const foundry_sector *foundry_sector_at(int column, int row);

/* A flat rectangle that closes the map: its corners go counterclockwise as it is seen from
 * where one walks. Its texture coordinates are in meters. */
typedef struct foundry_face
{
    tb_vec3 corners[4];
    tb_vec3 normal;
    tb_vec2 across[4];
    foundry_surface surface;
} foundry_face;

/* The most faces a cell has: a floor, a ceiling, and a riser and a lintel each side. */
#define FOUNDRY_CELL_FACES 10

/* The faces of a cell, and how many. */
size_t foundry_cell_faces(int column, int row, foundry_face faces[FOUNDRY_CELL_FACES]);

typedef enum foundry_flicker
{
    FOUNDRY_STEADY,
    FOUNDRY_FAILING, /* a tube that goes out and comes back */
    FOUNDRY_PULSING, /* slowly, as an alarm does */
    FOUNDRY_BURNING
} foundry_flicker;

typedef struct foundry_lamp
{
    tb_vec3 position;
    tb_vec3 color;
    float intensity;
    float range;
    float cone; /* radians from its axis, straight down; 0 lights every way */
    foundry_flicker flicker;
    bool casts_shadow;
    bool has_fixture; /* a lamp that is seen, not the glow of something else */
} foundry_lamp;

/* The map's lamps, and how many. */
const foundry_lamp *foundry_lamps(size_t *count);

/* How bright a lamp is at a time, as a share of its intensity. */
float foundry_lamp_level(size_t lamp, double seconds);

/* Someone who walks. */
typedef struct foundry_walker
{
    tb_vec3 feet;
    tb_vec3 safe;  /* where they last stood on what does not burn */
    float falling; /* meters a second, down */
    bool burned;   /* the last move ended in lava, and took them back to `safe` */
} foundry_walker;

/* Where the map begins, and which way its first corridor is, as a yaw. */
foundry_walker foundry_start(float *yaw);

/* Walk by `motion`, across the ground, in a tick of `seconds`: along walls, up steps and
 * down edges. */
void foundry_walk(foundry_walker *walker, tb_vec2 motion, float seconds);

/* The camera's own way round the map: the eye and what it looks at, at a time. It comes back
 * to where it began every FOUNDRY_TOUR_SECONDS. */
#define FOUNDRY_TOUR_SECONDS 80.0
void foundry_tour(double seconds, tb_vec3 *eye, tb_vec3 *target);

#endif
