// A file named _test.cpp holds tests: it is found, and never ships.
#include "game.h"

#include "badger/test.h"

TB_TEST(game, counts_the_time_it_is_played)
{
    Game game;
    tb_game_time time = {};
    const tb_app_desc description = describe_game(game);

    time.tick_seconds = 0.5;
    description.callbacks.tick(nullptr, &time, description.callbacks.user);
    description.callbacks.tick(nullptr, &time, description.callbacks.user);
    TB_TEST_EXPECT(game.seconds == 1.0);
}
