/* The SGR sequence of a style, shared by badger/vt.h and the screen of
 * badger/screen.h, so that both write a style the same way. */
#ifndef TB_TERMINAL_VT_INTERNAL_H
#define TB_TERMINAL_VT_INTERNAL_H

#include "badger/screen.h"

#include <stddef.h>

/* Bytes the longest SGR sequence of a style takes, and more. */
#define TB_VT_STYLE_CAPACITY 96u

/* Write the SGR sequence of a style, from the default (`ESC [ 0 ; ... m`),
 * with the nearest colors a terminal of `colors` shows, into `sequence`;
 * return its length. Not terminated. */
size_t tb_vt_style_sequence(const tb_screen_style *style, tb_screen_colors colors,
                            char sequence[TB_VT_STYLE_CAPACITY]);

#endif
