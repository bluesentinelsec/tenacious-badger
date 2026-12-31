/* Shapes: every shape the renderer generates, lit, turning, on a grid,
 * under the fly camera. The kit draws them (host_kit_shapes.c), as other
 * demos draw them under what they show. */
#include "badger/host_kit.h"

/* ---------------------------------------------------------------------------
 * The demo.
 * ------------------------------------------------------------------------- */

/* The kit's shapes are the scene. A table cannot hold the address of a
 * function of the engine's shared library, so it holds these. */
static bool shapes_create(tb_host_kit *box, void **state)
{
    return tb_host_kit_shapes_create(box, state);
}

static void shapes_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    tb_host_kit_shapes_draw(box, state, frame);
}

static void shapes_destroy(tb_host_kit *box, void *state)
{
    tb_host_kit_shapes_destroy(box, state);
}

static const tb_host_kit_scene shapes_kit = {.create = shapes_create,
                                             .draw = shapes_draw,
                                             .destroy = shapes_destroy,
                                             .clear = {0.10f, 0.11f, 0.13f, 1}};

TB_EXTERN_C const tb_host_scene demo_scene_shapes = {.kit = &shapes_kit};
