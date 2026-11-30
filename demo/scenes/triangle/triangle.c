/* Triangle: three colored corners, turning, drawn through the RHI itself
 * inside the renderer's scene pass, with shaders compiled as it starts. */
#include "demo_kit.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/memory.h"

#include <math.h>

static const char triangle_source[] =
    "struct DrawConstants { float Angle; float Aspect; };\n"
    "ConstantBuffer<DrawConstants> Draw : register(b0);\n"
    "struct VertexOut { float4 Position : SV_Position; float4 Color : COLOR0; };\n"
    "VertexOut MainVS(uint id : SV_VertexID)\n"
    "{\n"
    "    const float turn = Draw.Angle + id * 2.0943951;\n"
    "    VertexOut output;\n"
    "    output.Position = float4(sin(turn) * 0.8 / Draw.Aspect, cos(turn) * 0.8, 0.5, 1);\n"
    "    output.Color = float4(id == 0, id == 1, id == 2, 1);\n"
    "    return output;\n"
    "}\n"
    "float4 MainPS(VertexOut input) : SV_Target { return input.Color; }\n";

typedef struct triangle_scene
{
    tb_rhi_pipeline pipeline;
    float angle;
} triangle_scene;

static bool triangle_create(demo_kit *box, void **state)
{
    triangle_scene *const scene = tb_calloc(1, sizeof(*scene));
    tb_rhi_graphics_pipeline_desc desc = demo_kit_pipeline_desc(box);

    *state = scene;
    desc.name = "triangle";
    return demo_kit_pipeline(box, "/Demo/Triangle.hlsl", triangle_source, &desc, &scene->pipeline);
}

static void triangle_record(const tb_renderer_draw_context *draw)
{
    const triangle_scene *const scene = draw->context;
    const float constants[2] = {scene->angle, (float)draw->width / (float)draw->height};

    tb_rhi_cmd_pipeline(draw->list, scene->pipeline);
    tb_rhi_cmd_push_constants(draw->list, constants, sizeof(constants));
    tb_rhi_cmd_draw(draw->list, 3, 1, 0, 0);
}

static void triangle_draw(demo_kit *box, void *state, const demo_kit_frame *frame)
{
    triangle_scene *const scene = state;

    scene->angle = (float)frame->seconds;
    tb_renderer_draw_custom(box->renderer, triangle_record, scene);
}

static void triangle_destroy(demo_kit *box, void *state)
{
    triangle_scene *const scene = state;

    tb_rhi_pipeline_destroy(box->device, scene->pipeline);
    tb_free(scene);
}

/* The device that held the scene's objects is gone: its memory alone. */
static void triangle_forget(void *state)
{
    tb_free(state);
}

/* ---------------------------------------------------------------------------
 * The demo.
 * ------------------------------------------------------------------------- */

static const demo_kit_scene triangle_kit = {.create = triangle_create,
                                            .draw = triangle_draw,
                                            .destroy = triangle_destroy,
                                            .forget = triangle_forget,
                                            .clear = {0.08f, 0.09f, 0.11f, 1}};

static bool triangle_demo_create(demo_context *context, void **state)
{
    return demo_kit_create(context, &triangle_kit, state);
}

const demo_scene demo_scene_triangle = {.create = triangle_demo_create,
                                        .enter = demo_kit_enter,
                                        .update = demo_kit_update,
                                        .draw = demo_kit_draw,
                                        .event = demo_kit_event,
                                        .pause = demo_kit_pause,
                                        .settings_changed = demo_kit_settings_changed,
                                        .destroy = demo_kit_destroy};
