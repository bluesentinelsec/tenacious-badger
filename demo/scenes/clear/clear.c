/* Clear: nothing but the clear color, to see the swap chain present. */
#include "badger/host_kit.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/memory.h"

#include <math.h>

static bool clear_create(tb_host_kit *box, void **state)
{
    (void)box;
    *state = NULL;
    return true;
}

static void clear_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    (void)box;
    (void)state;
    (void)frame;
}

static void clear_destroy(tb_host_kit *box, void *state)
{
    (void)box;
    (void)state;
}

/* ---------------------------------------------------------------------------
 * The demo.
 * ------------------------------------------------------------------------- */

static const tb_host_kit_scene clear_kit = {.create = clear_create,
                                            .draw = clear_draw,
                                            .destroy = clear_destroy,
                                            .clear = {0.20f, 0.35f, 0.55f, 1}};

TB_EXTERN_C const tb_host_scene demo_scene_clear = {.kit = &clear_kit};
