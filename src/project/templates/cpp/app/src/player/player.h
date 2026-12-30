// The player: where it is, and how it moves. It draws nothing and reads no key, so its
// rules are tested without a window.
#ifndef PLAYER_PLAYER_H
#define PLAYER_PLAYER_H

#include "badger/math.h"

class Player
{
  public:
    static constexpr float speed = 600.0f; // The units that it walks in a second.
    static constexpr float size = 128.0f;  // The units from one side of its picture to the other.

    // A player where the game begins.
    Player();

    // Walks for some seconds: to the left with a direction of -1, to the right with 1.
    // It stops at the sides of the screen.
    void move(float direction, float seconds);

    // The top left of its picture.
    tb_vec2 position() const
    {
        return position_;
    }

  private:
    tb_vec2 position_ = {};
};

#endif
