/* The game's entry: see game.h.
 *
 *     minimal_game
 *     minimal_game --display.window_mode=windowed
 *     minimal_game --renderer=null --frames=3      three frames, drawn by nothing
 *
 * Left and right, or a gamepad's d-pad, move the sprite; Space,
 * or a gamepad's bottom face button, plays a sound. Closing the window
 * leaves.
 *
 * Exit status: 0 when the window was closed; 1 when something could not be
 * opened, which standard error says; 77 where there is no window system,
 * which a test takes for "cannot run here". */
#include "game.h"

int main(int count, char **values)
{
    game state = {.position = {64.0f, 64.0f}};
    tb_app_report report = {0};
    const tb_app_desc desc = game_describe(&state, count, values);
    const int status = tb_app_run(&desc, &report);

    return report.result == TB_APP_NO_WINDOW ? GAME_EXIT_CANNOT_RUN_HERE : status;
}
