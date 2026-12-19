/* The smallest meaningful game: a sprite that a mapped action moves across
 * a display of the game's design, in a simulation of fixed ticks, with a
 * sound.
 *
 * It is the game profile's entry of library benchmark D ("the minimal
 * useful application"), so what it takes to write is counted here, and
 * kept true by whoever changes it. The game is game.c and main.c;
 * game_test.c plays it with no player.
 *
 * Lines of game.c, the game: 72 in all; 55 without blank lines and
 * comments, of which 43 are statements, declarations and directives, and
 * the rest lone braces. main.c, its entry, is 9 more of code: the game is
 * apart from its entry so that its test plays it.
 *
 * API concepts, 6:
 *   1. an application described and run       tb_app_desc, tb_app_run, tb_app_report
 *   2. a profile, for a kind of program       tb_app_profile_game
 *   3. an action mapped to keys, and read     tb_input_map_action, tb_input_down, tb_input_pressed
 *   4. an image from a file, drawn            tb_image_load, tb_canvas_draw_image
 *   5. the display's design, as a view        tb_renderer_viewport, tb_canvas_view_viewport
 *   6. a sound played by its path             tb_audio_play
 *
 * Manual resource-management operations, 1: tb_image_destroy, for the
 * sprite.
 *
 * What the runner does that is not written here: the display, borderless
 * and of any shape, with the design of 1920 by 1080 fitted to it; the
 * fixed ticks and the frames between them; the keyboard, and gamepads
 * given to the player as they come and go; the sound's device, its volumes
 * from the settings, and its pause with the game; the files read from
 * beside the program; settings on the command line; and stopping when the
 * window is closed or the system asks. */
#ifndef MINIMAL_GAME_H
#define MINIMAL_GAME_H

#include "badger/app.h"

/* Units of the design the sprite moves in a second. */
#define GAME_SPEED 240.0f

/* What a test is told when the program cannot run on this machine. */
#define GAME_EXIT_CANNOT_RUN_HERE 77

/* The game's state: its sprite, and where it is, in the design's units. */
typedef struct game
{
    tb_image *sprite;
    tb_vec2 position;
} game;

/* The game, as an application to run: its callbacks, and the command line.
 * `state` holds where the sprite begins, and is borrowed until the
 * application is closed. */
tb_app_desc game_describe(game *state, int count, char **values);

#endif
