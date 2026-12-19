/* The clipboard of an interface, which the immediate interface and the GUI
 * each have one of: the text it keeps itself, the functions it was given
 * for a clipboard that is not its own, and which of the two Paste reads.
 * Private to the engine. */
#ifndef TB_UI_CLIPBOARD_H
#define TB_UI_CLIPBOARD_H

#include "badger/ui.h"

#include "../core/blocks.h"

#include <stdbool.h>
#include <stddef.h>

/* Zero-initialize it for an empty clipboard of the interface's own. */
typedef struct tb_ui_clipboard_state
{
    /* The interface's own, from the interface's memory (core/blocks.h),
     * with a NUL after it; NULL when empty. */
    char *text;
    size_t length;
    tb_ui_clipboard_functions functions; /* Zero without any. */
    /* The last copy did not reach the functions' clipboard, so the
     * interface's own holds what was copied last: Paste reads it. */
    bool own_is_newer;
    /* The last copy or paste used the interface's own because the
     * functions' clipboard could not be used. */
    bool fell_back;
} tb_ui_clipboard_state;

/* Release the interface's own text. `blocks` is the interface's memory,
 * here and below: the same for a state's whole life. */
void tb_ui_clipboard_state_free(tb_ui_clipboard_state *state, const tb_blocks *blocks);

/* Give the clipboard functions; NULL for the interface's own alone. */
void tb_ui_clipboard_state_set_functions(tb_ui_clipboard_state *state,
                                         const tb_ui_clipboard_functions *functions);

/* Give the clipboard the functions of a window system's clipboard; NULL
 * for the interface's own alone. */
void tb_ui_clipboard_state_use_system(tb_ui_clipboard_state *state, tb_window_system *system);

/* What Paste inserts: the functions' text, kept as the interface's own,
 * else the interface's own. Borrowed until the clipboard is next read or
 * set. */
tb_text tb_ui_clipboard_state_text(tb_ui_clipboard_state *state, const tb_blocks *blocks);

/* What Copy took: kept as the interface's own, and given to the functions. */
void tb_ui_clipboard_state_set_text(tb_ui_clipboard_state *state, const tb_blocks *blocks,
                                    tb_text text);

/* Make every line ending "\n", in place: "\r\n" and a lone "\r" both.
 * Returns the new length; a NUL follows the text if one followed it. */
size_t tb_ui_clipboard_unix_lines(char *text, size_t length);

#endif
