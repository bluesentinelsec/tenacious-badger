/* The Controls tab's bindings: a row for each of Burrow's controls, with a
 * button for its keyboard key and one for its gamepad button. Choosing a
 * button listens for the next key of its device (tb_input_listen());
 * Escape or Start cancels. A key captured is bound to the control for the
 * player, swapped with any control that had it, the rebinds are saved to
 * the bindings file, and every button shows its key again; Reset Controls
 * binds every control to its default.
 *
 * Threading: stage-owned; the menus call everything on the thread that
 * runs the game's loop. */
#ifndef BURROW_REBIND_H
#define BURROW_REBIND_H

#include "burrow_controls.h"

#include "badger/gui.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>

/* The controls the tab lists. */
#define BURROW_REBIND_ROWS 9u

/* A row's buttons: the keyboard's, then the gamepad's. */
#define BURROW_REBIND_COLUMNS 2u

/* Bytes of a button's text. */
#define BURROW_REBIND_TEXT_CAPACITY 64u

struct burrow_rebind;

/* What a button's choice is told: its row and its column. */
typedef struct burrow_rebind_slot
{
    struct burrow_rebind *rebind;
    size_t row;
    size_t column;
} burrow_rebind_slot;

/* The tab's rows, and the listening under way. Zero-initialize it, then set
 * the borrowed pointers. */
typedef struct burrow_rebind
{
    burrow_controls *controls; /* NULL for none: the tab lists nothing. */
    tb_window_system *system;  /* For the keyboard's labels; NULL for portable ones. */
    const char *bindings_path; /* Where the rebinds are saved; NULL for nowhere. */
    tb_widget keys[BURROW_REBIND_ROWS][BURROW_REBIND_COLUMNS];
    size_t mappings[BURROW_REBIND_ROWS][BURROW_REBIND_COLUMNS]; /* In the gameplay context. */
    burrow_rebind_slot slots[BURROW_REBIND_ROWS][BURROW_REBIND_COLUMNS];
    char texts[BURROW_REBIND_ROWS][BURROW_REBIND_COLUMNS][BURROW_REBIND_TEXT_CAPACITY];
    bool listening;
    size_t row;    /* What is listened for: a row, */
    size_t column; /* and its column. */
} burrow_rebind;

/* Make the rows in a frame of the Controls tab, in place of any made before:
 * when the options' file is loaded, and again when it reloads. */
void burrow_rebind_build(burrow_rebind *rebind, tb_widget frame);

/* Once a frame: a key captured is bound and saved, a listener canceled
 * shows the key it had. */
void burrow_rebind_update(burrow_rebind *rebind);

/* Whether a button waits for a key. */
bool burrow_rebind_listening(const burrow_rebind *rebind);

/* Bind every control to its default, and save. */
void burrow_rebind_reset(burrow_rebind *rebind);

/* Listen for a row's key, as choosing its button does: column 0 the
 * keyboard's, 1 the gamepad's. False for a control without one. */
bool burrow_rebind_listen(burrow_rebind *rebind, size_t row, size_t column);

/* The text a row's button shows now. */
const char *burrow_rebind_text(const burrow_rebind *rebind, size_t row, size_t column);

#endif
