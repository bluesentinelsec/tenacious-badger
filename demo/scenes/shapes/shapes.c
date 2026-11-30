/* Shapes: every shape the renderer generates, lit, turning, on a grid,
 * under the fly camera. The kit draws them (demo_kit_shapes.c), as other
 * demos draw them under what they show. */
#include "demo_kit.h"

/* ---------------------------------------------------------------------------
 * The demo.
 * ------------------------------------------------------------------------- */

static const demo_kit_scene shapes_kit = {.create = demo_kit_shapes_create,
                                          .draw = demo_kit_shapes_draw,
                                          .destroy = demo_kit_shapes_destroy,
                                          .clear = {0.10f, 0.11f, 0.13f, 1}};

static bool shapes_demo_create(demo_context *context, void **state)
{
    return demo_kit_create(context, &shapes_kit, state);
}

const demo_scene demo_scene_shapes = {.create = shapes_demo_create,
                                      .enter = demo_kit_enter,
                                      .update = demo_kit_update,
                                      .draw = demo_kit_draw,
                                      .event = demo_kit_event,
                                      .pause = demo_kit_pause,
                                      .settings_changed = demo_kit_settings_changed,
                                      .destroy = demo_kit_destroy};
