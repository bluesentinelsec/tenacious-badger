/* A demo's card: the picture of it the build captured, Cards/<name>.png
 * among the host's files, or, without one, a gradient made in its
 * top-level category's color.
 *
 * Threading: stage-owned, on the thread that renders, outside a frame. */
#ifndef TB_HOST_CARDS_H
#define TB_HOST_CARDS_H

#include "badger/host.h"

#include "badger/canvas.h"

#include <stdbool.h>
#include <stddef.h>

/* A top-level category's color, by its place among the categories: muted
 * hues, the golden angle apart, so that neighbouring rows differ. */
tb_vec4 tb_host_card_color(size_t category);

/* Make a demo's card on a renderer: the captured picture when `files` has
 * one, which `captured` says, else one made. The caller destroys it with
 * tb_image_destroy(). */
tb_image *tb_host_card_create(tb_renderer *renderer, tb_vfs *files, const tb_host_entry *entry,
                              size_t category, bool *captured);

#endif
