// A file named _test.cpp holds tests: it is found, and never ships.
#include "player/player.h"

#include "badger/test.h"

TB_TEST(player, walks_as_far_as_its_speed_takes_it)
{
    Player player;
    const float before = player.position().x;

    player.move(1.0f, 0.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(player.position().x, before + Player::speed * 0.5f, 0.01f);
}

TB_TEST(player, stops_at_the_side_of_the_screen)
{
    Player player;

    player.move(-1.0f, 60.0f);
    TB_TEST_EXPECT_FLOAT(player.position().x, ==, 0.0f);
}
