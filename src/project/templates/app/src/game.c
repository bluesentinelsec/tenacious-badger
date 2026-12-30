#include "game.h"

#include "badger/canvas.h"

/* The data of the project is read by the names it has there. */
#define HERO_IMAGE "data/player.png"

/* Names the actions and the keys that do them, and loads what the game draws.
 * Returning false ends the program. */
static bool game_start(tb_app *app, void *user)
{
    static const tb_input_key left[] = {TB_INPUT_KEY_LEFT, TB_INPUT_KEY_GAMEPAD_DPAD_LEFT};
    static const tb_input_key right[] = {TB_INPUT_KEY_RIGHT, TB_INPUT_KEY_GAMEPAD_DPAD_RIGHT};
    game *const state = (game *)user;
    tb_input *const input = tb_app_input(app);

    (void)tb_input_map_action(input, "left", left, sizeof(left) / sizeof(left[0]));
    (void)tb_input_map_action(input, "right", right, sizeof(right) / sizeof(right[0]));
    state->hero = player_begin();
    return tb_image_load(tb_app_renderer(app), tb_app_vfs(app), HERO_IMAGE, NULL,
                         &state->hero_image, NULL) == TB_IMAGE_OK;
}

/* One step of the game's time. Steps are of the same length at any frame rate, so
 * the game plays the same on every machine. */
static void game_tick(tb_app *app, const tb_game_time *time, void *user)
{
    game *const state = (game *)user;
    tb_input *const input = tb_app_input(app);
    const float direction = (tb_input_down(input, 0, "right") ? 1.0f : 0.0f) -
                            (tb_input_down(input, 0, "left") ? 1.0f : 0.0f);

    player_move(&state->hero, direction, (float)time->tick_seconds);
}

/* One frame. The screen is 1920 by 1080 units, whatever the size of the display. */
static void game_draw(tb_app *app, const tb_game_time *time, void *user)
{
    const game *const state = (const game *)user;
    tb_renderer *const renderer = tb_app_renderer(app);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    const tb_canvas_view view = tb_canvas_view_viewport(&viewport);
    const tb_vec4 untinted = {1.0f, 1.0f, 1.0f, 1.0f};

    (void)time;
    tb_canvas_set_view(renderer, &view);
    tb_canvas_draw_image(renderer, state->hero_image, state->hero.position, untinted);
}

static void game_stop(tb_app *app, void *user)
{
    tb_image_destroy(tb_app_renderer(app), ((game *)user)->hero_image);
}

tb_app_desc game_describe(game *state)
{
    tb_app_desc description = {0};

    description.profile = tb_app_profile_game();
    description.callbacks.start = game_start;
    description.callbacks.tick = game_tick;
    description.callbacks.draw = game_draw;
    description.callbacks.stop = game_stop;
    description.callbacks.user = state;
    return description;
}
