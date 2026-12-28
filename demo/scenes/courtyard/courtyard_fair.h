/* The courtyard's fair: where the lanterns, the visitors, the hills and the
 * glass of a busy yard are. It is a load for the renderer, of the kinds a game
 * has: many small lights, many draws, many skinned meshes, and glass over glass.
 * Everything here is worked out from an index and a time, so that every frame of
 * a moment is the same. */
#ifndef COURTYARD_FAIR_H
#define COURTYARD_FAIR_H

#include "badger/math.h"

#include <stddef.h>

/* Strings of lanterns over the yard, from side to side. */
#define FAIR_STRINGS 7
#define FAIR_STRING_LANTERNS 16
#define FAIR_LANTERNS (FAIR_STRINGS * FAIR_STRING_LANTERNS)

/* Visitors, who go round the yard in rings. */
#define FAIR_RINGS 3
#define FAIR_VISITORS 48

/* Hills beyond the back wall, in rows that rise: a block and a plant each. */
#define FAIR_HILL_ROWS 6
#define FAIR_HILL_COLUMNS 18
#define FAIR_HILLS (FAIR_HILL_ROWS * FAIR_HILL_COLUMNS)

/* Balls and panes of glass along the walk, a ball before each pane. */
#define FAIR_GLASS 8

/* Where something is, and which way it faces, in radians about up. */
typedef struct fair_place
{
    tb_vec3 position;
    float turn;
} fair_place;

/* A lantern, which sways with its string. */
tb_vec3 fair_lantern(size_t index, double seconds);

/* A visitor on their ring; each ring goes the other way from the last. */
fair_place fair_visitor(size_t index, double seconds);

/* The base of a hill's block. */
fair_place fair_hill(size_t index);

/* The middle of a pane, on the ground; its ball is before it. */
fair_place fair_glass(size_t index);

#endif
