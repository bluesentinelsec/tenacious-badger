/* Cube Sky: the shapes under a cube map made in memory, a dusk with lines
 * every 15 degrees of latitude and longitude, to see its seams and its
 * orientation. The sky demo's parts draw it (../sky/sky.c). */
#include "../sky/sky.h"

static bool sky_cube_create(demo_kit *box, void **state)
{
    return sky_create_any(box, state, true);
}

/* ---------------------------------------------------------------------------
 * The demo.
 * ------------------------------------------------------------------------- */

static const demo_kit_scene sky_cube_kit = {.create = sky_cube_create,
                                            .draw = sky_draw,
                                            .destroy = sky_destroy,
                                            .clear = {0.10f, 0.11f, 0.13f, 1}};

static bool sky_cube_demo_create(demo_context *context, void **state)
{
    return demo_kit_create(context, &sky_cube_kit, state);
}

const demo_scene demo_scene_sky_cube = {.create = sky_cube_demo_create,
                                        .enter = demo_kit_enter,
                                        .update = demo_kit_update,
                                        .draw = demo_kit_draw,
                                        .event = demo_kit_event,
                                        .pause = demo_kit_pause,
                                        .settings_changed = demo_kit_settings_changed,
                                        .destroy = demo_kit_destroy};
