/* The game: what it holds, and how badger runs it. */
#ifndef GAME_H
#define GAME_H

#include "badger/app.h"

typedef struct game
{
    double seconds; /* How long it has been played. */
} game;

/* The game as an application: what badger calls to move and to draw it. `state` is
 * borrowed until the application is closed. */
tb_app_desc game_describe(game *state);

#endif
