#include "game.h"

/* One step of the game's time. Steps are of the same length at any frame rate, so
 * the game plays the same on every machine. */
static void game_tick(tb_app *app, const tb_game_time *time, void *user)
{
    game *const state = (game *)user;

    (void)app;
    state->seconds += time->tick_seconds;
}

/* One frame. The screen is 1920 by 1080 units, whatever the size of the display. */
static void game_draw(tb_app *app, const tb_game_time *time, void *user)
{
    (void)app;
    (void)time;
    (void)user;
}

tb_app_desc game_describe(game *state)
{
    tb_app_desc description = {0};

    description.profile = tb_app_profile_game();
    description.callbacks.tick = game_tick;
    description.callbacks.draw = game_draw;
    description.callbacks.user = state;
    return description;
}
