/* The game: see game.h. Its sprite and its sound are beside the program, in
 * minimal_game.data, where the runner's VFS looks. */
#include "game.h"

#include "badger/audio.h"
#include "badger/canvas.h"

#define GAME_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Map the game's three actions to keys and to a gamepad, and load its
 * sprite. False, which stops the run, when the sprite is not there. */
static bool on_start(tb_app *app, void *user)
{
    static const tb_input_key left[] = {TB_INPUT_KEY_LEFT, TB_INPUT_KEY_GAMEPAD_DPAD_LEFT};
    static const tb_input_key right[] = {TB_INPUT_KEY_RIGHT, TB_INPUT_KEY_GAMEPAD_DPAD_RIGHT};
    static const tb_input_key jump[] = {TB_INPUT_KEY_SPACE, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH};
    game *const state = user;

    (void)tb_input_map_action(tb_app_input(app), "left", left, GAME_COUNT_OF(left));
    (void)tb_input_map_action(tb_app_input(app), "right", right, GAME_COUNT_OF(right));
    (void)tb_input_map_action(tb_app_input(app), "jump", jump, GAME_COUNT_OF(jump));
    return tb_image_load(tb_app_renderer(app), tb_app_vfs(app), "minimal_game.data/sprite.png",
                         NULL, &state->sprite, NULL) == TB_IMAGE_OK;
}

/* One tick of the simulation, the same at any frame rate: the sprite moves
 * the way that is held, and a jump is heard. */
static void on_tick(tb_app *app, const tb_game_time *time, void *user)
{
    game *const state = user;
    tb_input *const input = tb_app_input(app);
    const float way = (tb_input_down(input, 0, "right") ? 1.0f : 0.0f) -
                      (tb_input_down(input, 0, "left") ? 1.0f : 0.0f);

    state->position.x += way * GAME_SPEED * (float)time->tick_seconds;
    if (tb_input_pressed(input, 0, "jump"))
    {
        (void)tb_audio_play(tb_app_audio(app), "minimal_game.data/jump.wav", NULL, NULL);
    }
}

/* The frame's scene: the sprite, in the design's units. */
static void on_draw(tb_app *app, const tb_game_time *time, void *user)
{
    const game *const state = user;
    tb_renderer *const renderer = tb_app_renderer(app);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    const tb_canvas_view view = tb_canvas_view_viewport(&viewport);

    (void)time;
    tb_canvas_set_view(renderer, &view);
    tb_canvas_draw_image(renderer, state->sprite, state->position,
                         (tb_vec4){1.0f, 1.0f, 1.0f, 1.0f});
}

static void on_stop(tb_app *app, void *user)
{
    tb_image_destroy(tb_app_renderer(app), ((game *)user)->sprite);
}

tb_app_desc game_describe(game *state, int count, char **values)
{
    return (tb_app_desc){.name = "minimal_game",
                         .profile = tb_app_profile_game(),
                         .callbacks = {.start = on_start,
                                       .tick = on_tick,
                                       .draw = on_draw,
                                       .stop = on_stop,
                                       .user = state},
                         .argument_count = count,
                         .arguments = values};
}
