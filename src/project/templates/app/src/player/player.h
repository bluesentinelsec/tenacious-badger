/* The player: where it is, and how it moves. It draws nothing and reads no key, so
 * its rules are tested without a window. */
#ifndef PLAYER_PLAYER_H
#define PLAYER_PLAYER_H

#include "badger/math.h"

/* The units that it walks in a second. */
#define PLAYER_SPEED 600.0f
/* The units from one side of its picture to the other. */
#define PLAYER_SIZE 128.0f

typedef struct player
{
    tb_vec2 position; /* The top left of its picture. */
} player;

/* A player where the game begins. */
player player_begin(void);

/* Walks for some seconds: to the left with a direction of -1, to the right with 1.
 * It stops at the sides of the screen. */
void player_move(player *who, float direction, float seconds);

#endif
