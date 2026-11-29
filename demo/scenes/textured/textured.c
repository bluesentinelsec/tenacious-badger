/* Textured: a checkerboard made in memory, on a turning quad, reached by
 * the texture's and the sampler's bindless indices. */
#include "demo_kit.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/memory.h"

#include <math.h>

static const char textured_source[] =
    "struct DrawConstants { uint Texture; uint Sampler; float Angle; float Aspect; };\n"
    "ConstantBuffer<DrawConstants> Draw : register(b0);\n"
    "struct VertexOut { float4 Position : SV_Position; float2 UV : TEXCOORD0; };\n"
    "VertexOut MainVS(uint id : SV_VertexID)\n"
    "{\n"
    "    const float2 corner = float2(id & 1, id >> 1);\n"
    "    const float2 centered = (corner - 0.5) * 1.4;\n"
    "    const float s = sin(Draw.Angle);\n"
    "    const float c = cos(Draw.Angle);\n"
    "    VertexOut output;\n"
    "    output.Position = float4((centered.x * c - centered.y * s) / Draw.Aspect,\n"
    "                             centered.x * s + centered.y * c, 0.5, 1);\n"
    "    output.UV = corner * 4;\n"
    "    return output;\n"
    "}\n"
    "float4 MainPS(VertexOut input) : SV_Target\n"
    "{\n"
    "    Texture2D<float4> image = ResourceDescriptorHeap[Draw.Texture];\n"
    "    SamplerState sampler = SamplerDescriptorHeap[Draw.Sampler];\n"
    "    return image.Sample(sampler, input.UV);\n"
    "}\n";

#define CHECKER_SIZE 64u
#define CHECKER_PITCH (CHECKER_SIZE * 4u) /* a multiple of 256, as copies need */

typedef struct textured_scene
{
    tb_rhi_pipeline pipeline;
    tb_rhi_texture texture;
    tb_rhi_sampler sampler;
    uint32_t texture_index;
    uint32_t sampler_index;
    float angle;
} textured_scene;

/* Fill the texture through a staging buffer, once, before any frame uses it. */
static bool textured_upload(demo_kit *box, textured_scene *scene)
{
    uint8_t *texels = tb_calloc(CHECKER_SIZE * CHECKER_PITCH, 1);
    tb_rhi_buffer staging = {0};
    tb_rhi_command_list *list = NULL;

    for (uint32_t y = 0; y < CHECKER_SIZE; y++)
    {
        for (uint32_t x = 0; x < CHECKER_SIZE; x++)
        {
            const bool light = ((x / 8u) + (y / 8u)) % 2u == 0;
            uint8_t *const texel = &texels[y * CHECKER_PITCH + x * 4u];
            texel[0] = light ? 230 : (uint8_t)(40 + x * 2);
            texel[1] = light ? 230 : 50;
            texel[2] = light ? 230 : (uint8_t)(40 + y * 2);
            texel[3] = 255;
        }
    }
    if (tb_rhi_buffer_create(box->device,
                             &(tb_rhi_buffer_desc){.size = CHECKER_SIZE * CHECKER_PITCH,
                                                   .memory = TB_RHI_MEMORY_UPLOAD},
                             &staging, NULL) != TB_RHI_OK)
    {
        tb_free(texels);
        return false;
    }
    tb_rhi_buffer_write(box->device, staging, 0, texels, CHECKER_SIZE * CHECKER_PITCH);
    tb_free(texels);
    list = tb_rhi_command_list_begin(box->device);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = scene->texture,
                                               .before = TB_RHI_STATE_COMMON,
                                               .after = TB_RHI_STATE_COPY_DEST});
    tb_rhi_cmd_copy_buffer_to_texture(list, &(tb_rhi_texture_copy){.buffer = staging,
                                                                   .row_pitch = CHECKER_PITCH,
                                                                   .texture = scene->texture});
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = scene->texture,
                                               .before = TB_RHI_STATE_COPY_DEST,
                                               .after = TB_RHI_STATE_SHADER_READ});
    (void)tb_rhi_submit(box->device, &list, 1);
    tb_rhi_buffer_destroy(box->device, staging);
    return true;
}

static bool textured_create(demo_kit *box, void **state)
{
    textured_scene *const scene = tb_calloc(1, sizeof(*scene));
    tb_rhi_graphics_pipeline_desc desc = demo_kit_pipeline_desc(box);

    *state = scene;
    if (tb_rhi_texture_create(box->device,
                              &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                                     .width = CHECKER_SIZE,
                                                     .height = CHECKER_SIZE,
                                                     .usage = TB_RHI_TEXTURE_SAMPLED,
                                                     .name = "checkerboard"},
                              &scene->texture, NULL) != TB_RHI_OK ||
        tb_rhi_sampler_create(box->device,
                              &(tb_rhi_sampler_desc){.min_filter = TB_RHI_FILTER_NEAREST,
                                                     .mag_filter = TB_RHI_FILTER_NEAREST},
                              &scene->sampler, NULL) != TB_RHI_OK ||
        !textured_upload(box, scene))
    {
        return false;
    }
    scene->texture_index = tb_rhi_texture_index(box->device, scene->texture);
    scene->sampler_index = tb_rhi_sampler_index(box->device, scene->sampler);
    desc.topology = TB_RHI_TOPOLOGY_TRIANGLE_STRIP;
    desc.name = "textured";
    return demo_kit_pipeline(box, "/Demo/Textured.hlsl", textured_source, &desc, &scene->pipeline);
}

static void textured_record(const tb_renderer_draw_context *draw)
{
    const textured_scene *const scene = draw->context;
    const struct
    {
        uint32_t texture;
        uint32_t sampler;
        float angle;
        float aspect;
    } constants = {scene->texture_index, scene->sampler_index, scene->angle,
                   (float)draw->width / (float)draw->height};

    tb_rhi_cmd_pipeline(draw->list, scene->pipeline);
    tb_rhi_cmd_push_constants(draw->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(draw->list, 4, 1, 0, 0);
}

static void textured_draw(demo_kit *box, void *state, const demo_kit_frame *frame)
{
    textured_scene *const scene = state;

    scene->angle = (float)frame->seconds * 0.5f;
    tb_renderer_draw_custom(box->renderer, textured_record, scene);
}

static void textured_destroy(demo_kit *box, void *state)
{
    textured_scene *const scene = state;

    tb_rhi_pipeline_destroy(box->device, scene->pipeline);
    tb_rhi_texture_destroy(box->device, scene->texture);
    tb_rhi_sampler_destroy(box->device, scene->sampler);
    tb_free(scene);
}

/* The device that held the scene's objects is gone: its memory alone. */
static void textured_forget(void *state)
{
    tb_free(state);
}

/* ---------------------------------------------------------------------------
 * The demo.
 * ------------------------------------------------------------------------- */

static const demo_kit_scene textured_kit = {.create = textured_create,
                                            .draw = textured_draw,
                                            .destroy = textured_destroy,
                                            .forget = textured_forget,
                                            .clear = {0.08f, 0.09f, 0.11f, 1}};

static bool textured_demo_create(demo_context *context, void **state)
{
    return demo_kit_create(context, &textured_kit, state);
}

const demo_scene demo_scene_textured = {.create = textured_demo_create,
                                        .enter = demo_kit_enter,
                                        .update = demo_kit_update,
                                        .draw = demo_kit_draw,
                                        .event = demo_kit_event,
                                        .pause = demo_kit_pause,
                                        .settings_changed = demo_kit_settings_changed,
                                        .destroy = demo_kit_destroy};
