#include "player/player.h"

/* The screen's width in units, which is the game profile's. */
#define SCREEN_WIDTH 1920.0f

player player_begin(void)
{
    player who = {0};

    who.position.x = (SCREEN_WIDTH - PLAYER_SIZE) / 2.0f;
    who.position.y = 700.0f;
    return who;
}

void player_move(player *who, float direction, float seconds)
{
    const float farthest = SCREEN_WIDTH - PLAYER_SIZE;

    who->position.x += direction * PLAYER_SPEED * seconds;
    if (who->position.x < 0.0f)
    {
        who->position.x = 0.0f;
    }
    if (who->position.x > farthest)
    {
        who->position.x = farthest;
    }
}
