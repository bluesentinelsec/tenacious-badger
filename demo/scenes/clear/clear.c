/* Clear: nothing but the clear color, to see the swap chain present. */
#include "demo_kit.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/memory.h"

#include <math.h>

static bool clear_create(demo_kit *box, void **state)
{
    (void)box;
    *state = NULL;
    return true;
}

static void clear_draw(demo_kit *box, void *state, const demo_kit_frame *frame)
{
    (void)box;
    (void)state;
    (void)frame;
}

static void clear_destroy(demo_kit *box, void *state)
{
    (void)box;
    (void)state;
}

/* ---------------------------------------------------------------------------
 * The demo.
 * ------------------------------------------------------------------------- */

static const demo_kit_scene clear_kit = {.create = clear_create,
                                         .draw = clear_draw,
                                         .destroy = clear_destroy,
                                         .clear = {0.20f, 0.35f, 0.55f, 1}};

static bool clear_demo_create(demo_context *context, void **state)
{
    return demo_kit_create(context, &clear_kit, state);
}

const demo_scene demo_scene_clear = {.create = clear_demo_create,
                                     .enter = demo_kit_enter,
                                     .update = demo_kit_update,
                                     .draw = demo_kit_draw,
                                     .event = demo_kit_event,
                                     .pause = demo_kit_pause,
                                     .settings_changed = demo_kit_settings_changed,
                                     .destroy = demo_kit_destroy};
