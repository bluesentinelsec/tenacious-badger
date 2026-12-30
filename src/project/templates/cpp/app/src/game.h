// The game: what it holds, and how badger runs it.
#ifndef GAME_H
#define GAME_H

#include "badger/app.h"
#include "player/player.h"

struct Game
{
    Player hero;
    tb_image *hero_image = nullptr;
};

// The game as an application: what badger calls to start, move, draw and stop it.
// `game` is borrowed until the application is closed.
tb_app_desc describe_game(Game &game);

#endif
