#include "player/player.h"

#include <algorithm>

namespace
{

// The screen's width in units, which is the game profile's.
constexpr float screen_width = 1920.0f;
constexpr float farthest = screen_width - Player::size;

} // namespace

Player::Player()
{
    position_.x = farthest / 2.0f;
    position_.y = 700.0f;
}

void Player::move(float direction, float seconds)
{
    position_.x = std::clamp(position_.x + direction * speed * seconds, 0.0f, farthest);
}
