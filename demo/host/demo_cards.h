/* A demo's card: the picture of it the build captured, Cards/<name>.png
 * among the host's files, or, without one, a gradient made in its
 * category's color.
 *
 * Threading: stage-owned, on the thread that renders, outside a frame. */
#ifndef DEMO_CARDS_H
#define DEMO_CARDS_H

#include "demo.h"

#include "badger/canvas.h"

#include <stdbool.h>

/* A category's color: the same for every demo of its first part, a hue of
 * its name, muted. */
tb_vec4 demo_card_color(const char *category);

/* Make a demo's card on a renderer: the captured picture when `files` has
 * one, which `captured` says, else one made. The caller destroys it with
 * tb_image_destroy(). */
tb_image *demo_card_create(tb_renderer *renderer, tb_vfs *files, const demo_entry *entry,
                           bool *captured);

#endif
