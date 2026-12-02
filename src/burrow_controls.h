/* Burrow's controls: the actions of Content/Input/burrow.input.json, the
 * gameplay context that binds them to the keyboard, the mouse and a
 * gamepad, the stack of contexts as the player moves between playing and
 * the menus, and the player's rebinds, saved beside the settings file.
 *
 * The game loop owns the input and ticks it; Burrow reads what each tick's
 * actions ask of the player (burrow_controls_read()), and the menus
 * navigate by the engine's ui actions.
 *
 * Threading: stage-owned; the game calls everything on the thread that
 * runs its loop. */
#ifndef BURROW_CONTROLS_H
#define BURROW_CONTROLS_H

#include "badger/first_person.h"

#include "badger/input.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>

/* The controls' file, by its path in Burrow's content. */
#define BURROW_INPUT_PATH "Content/Input/burrow.input.json"

/* The name of the context Burrow plays in. */
#define BURROW_GAMEPLAY_CONTEXT "gameplay"

/* The priorities of the contexts on the player's stack: gameplay above the
 * engine's ui while playing, and ui above gameplay while a menu shows. */
#define BURROW_GAMEPLAY_PRIORITY 10
#define BURROW_MENU_PRIORITY 20

/* Bytes of the message of a failure to load the controls. */
#define BURROW_CONTROLS_ERROR_CAPACITY 512

/* The actions and contexts of an input, and its first player. */
typedef struct burrow_controls
{
    tb_input *input;
    tb_input_player *player;
    tb_input_context gameplay;
    tb_input_context ui; /* The engine's; none when the input lacks it. */
    tb_input_action move;
    tb_input_action look;
    tb_input_action jump;
    tb_input_action crouch;
    tb_input_action sprint;
    tb_input_action interact;
    tb_input_action pause;
} burrow_controls;

/* Make Burrow's actions and gameplay context in an input, from its file in
 * `content`, and put gameplay on the first player's stack as playing has
 * it. Returns false, with why in `error`, when the file is missing or
 * wrong; the input is then as it was. */
bool burrow_controls_open(burrow_controls *controls, tb_input *input, tb_vfs *content,
                          char error[BURROW_CONTROLS_ERROR_CAPACITY]);

/* Order the player's contexts for playing, gameplay above ui, or for a
 * menu, ui above gameplay. Both are added again, so a key held through the
 * change (Escape, or Start, that paused) acts in neither until it is
 * released. */
void burrow_controls_set_playing(burrow_controls *controls, bool playing);

/* What the last tick's actions ask of the player. */
void burrow_controls_read(const burrow_controls *controls, tb_first_person_intent *intent);

/* Give the player the rebinds of a bindings file at a path, if there is one.
 * Returns false, saying why on standard error, for a file that cannot be
 * read or is not a bindings file; the player keeps the defaults then. */
bool burrow_controls_load_bindings(burrow_controls *controls, const char *path);

/* Write the player's rebinds to a bindings file at a path, in place of
 * what it held. Returns false, saying why on standard error, when it
 * cannot be written. */
bool burrow_controls_save_bindings(const burrow_controls *controls, const char *path);

/* The path of the bindings file beside the player's settings file, in
 * `path`, or false when it does not fit. */
bool burrow_bindings_path(const char *settings_path, char *path, size_t capacity);

#endif
