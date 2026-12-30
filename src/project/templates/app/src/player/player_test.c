/* A file named _test.c holds tests: it is found, and never ships. */
#include "player/player.h"

#include "badger/test.h"

TB_TEST(player, walks_as_far_as_its_speed_takes_it)
{
    player who = player_begin();
    const float before = who.position.x;

    player_move(&who, 1.0f, 0.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(who.position.x, before + PLAYER_SPEED * 0.5f, 0.01f);
}

TB_TEST(player, stops_at_the_side_of_the_screen)
{
    player who = player_begin();

    player_move(&who, -1.0f, 60.0f);
    TB_TEST_EXPECT_FLOAT(who.position.x, ==, 0.0f);
}
