/* A file named _test.c holds tests: it is found, and never ships. */
#include "game.h"

#include "badger/test.h"

TB_TEST(game, counts_the_time_it_is_played)
{
    game state = {0};
    const tb_game_time time = {.tick_seconds = 0.5};
    const tb_app_desc description = game_describe(&state);

    description.callbacks.tick(NULL, &time, description.callbacks.user);
    description.callbacks.tick(NULL, &time, description.callbacks.user);
    TB_TEST_EXPECT(state.seconds == 1.0);
}
