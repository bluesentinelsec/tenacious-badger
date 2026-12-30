// The game: what it holds, and how badger runs it.
#ifndef GAME_H
#define GAME_H

#include "badger/app.h"

struct Game
{
    double seconds = 0.0; // How long it has been played.
};

// The game as an application: what badger calls to move and to draw it. `game` is
// borrowed until the application is closed.
tb_app_desc describe_game(Game &game);

#endif
