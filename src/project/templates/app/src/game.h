/* The game: what it holds, and how badger runs it. */
#ifndef GAME_H
#define GAME_H

#include "badger/app.h"
#include "player/player.h"

typedef struct game
{
    player hero;
    tb_image *hero_image;
} game;

/* The game as an application: what badger calls to start, move, draw and stop it.
 * `state` is borrowed until the application is closed. */
tb_app_desc game_describe(game *state);

#endif
