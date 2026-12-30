#include "game.h"

namespace
{

// One step of the game's time. Steps are of the same length at any frame rate, so the
// game plays the same on every machine.
void tick(tb_app * /*app*/, const tb_game_time *time, void *user)
{
    static_cast<Game *>(user)->seconds += time->tick_seconds;
}

// One frame. The screen is 1920 by 1080 units, whatever the size of the display.
void draw(tb_app * /*app*/, const tb_game_time * /*time*/, void * /*user*/)
{
}

} // namespace

tb_app_desc describe_game(Game &game)
{
    tb_app_desc description = {};

    description.profile = tb_app_profile_game();
    description.callbacks.tick = tick;
    description.callbacks.draw = draw;
    description.callbacks.user = &game;
    return description;
}
