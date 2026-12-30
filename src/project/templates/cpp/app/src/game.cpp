#include "game.h"

#include "badger/canvas.h"

#include <iterator>

namespace
{

// The data of the project is read by the names it has there.
constexpr const char *hero_image_file = "data/player.png";

// Names the actions and the keys that do them, and loads what the game draws.
// Returning false ends the program.
bool start(tb_app *app, void *user)
{
    constexpr tb_input_key left[] = {TB_INPUT_KEY_LEFT, TB_INPUT_KEY_GAMEPAD_DPAD_LEFT};
    constexpr tb_input_key right[] = {TB_INPUT_KEY_RIGHT, TB_INPUT_KEY_GAMEPAD_DPAD_RIGHT};
    Game &game = *static_cast<Game *>(user);
    tb_input *const input = tb_app_input(app);

    (void)tb_input_map_action(input, "left", left, std::size(left));
    (void)tb_input_map_action(input, "right", right, std::size(right));
    return tb_image_load(tb_app_renderer(app), tb_app_vfs(app), hero_image_file, nullptr,
                         &game.hero_image, nullptr) == TB_IMAGE_OK;
}

// One step of the game's time. Steps are of the same length at any frame rate, so the
// game plays the same on every machine.
void tick(tb_app *app, const tb_game_time *time, void *user)
{
    Game &game = *static_cast<Game *>(user);
    tb_input *const input = tb_app_input(app);
    const float direction = (tb_input_down(input, 0, "right") ? 1.0f : 0.0f) -
                            (tb_input_down(input, 0, "left") ? 1.0f : 0.0f);

    game.hero.move(direction, static_cast<float>(time->tick_seconds));
}

// One frame. The screen is 1920 by 1080 units, whatever the size of the display.
void draw(tb_app *app, const tb_game_time * /*time*/, void *user)
{
    const Game &game = *static_cast<const Game *>(user);
    tb_renderer *const renderer = tb_app_renderer(app);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    const tb_canvas_view view = tb_canvas_view_viewport(&viewport);
    const tb_vec4 untinted = {1.0f, 1.0f, 1.0f, 1.0f};

    tb_canvas_set_view(renderer, &view);
    tb_canvas_draw_image(renderer, game.hero_image, game.hero.position(), untinted);
}

void stop(tb_app *app, void *user)
{
    tb_image_destroy(tb_app_renderer(app), static_cast<Game *>(user)->hero_image);
}

} // namespace

tb_app_desc describe_game(Game &game)
{
    tb_app_desc description = {};

    description.profile = tb_app_profile_game();
    description.callbacks.start = start;
    description.callbacks.tick = tick;
    description.callbacks.draw = draw;
    description.callbacks.stop = stop;
    description.callbacks.user = &game;
    return description;
}
