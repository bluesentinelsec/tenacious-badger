/* See soft_easel.h. */
#include "soft_easel.h"

#include "badger/hash.h"
#include "badger/memory.h"
#include "badger/str.h"

#include "badger/test.h"
#include "rhi/rhi_internal.h"
#include "rhi/software/soft_internal.h"

#include <math.h>

#define FLOATS_PITCH ((EASEL_WIDE * 16u + 255u) / 256u * 256u)

/* ---------------------------------------------------------------------------
 * Shaders, as badger-shaderc would write them.
 * ------------------------------------------------------------------------- */

static const tb_soft_part place_and_color[] = {{"POSITION", 4, false}, {"COLOR", 4, false}};
static const tb_soft_part position_and_color[] = {{"SV_Position", 4, false}, {"COLOR0", 4, false}};
static const tb_soft_part numbers[] = {{"SV_VertexID", 1, true}, {"SV_InstanceID", 1, true}};
static const tb_soft_part color_smooth[] = {{"COLOR0", 4, false}};
static const tb_soft_part color_flat[] = {{"COLOR0", 4, true}};
static const tb_soft_part position_and_face[] = {{"SV_Position", 4, false},
                                                 {"SV_IsFrontFace", 1, true}};
static const tb_soft_part one_target[] = {{"SV_Target0", 4, false}};
static const tb_soft_part two_targets[] = {{"SV_Target0", 4, false}, {"SV_Target1", 4, false}};

static void run_through(const tb_soft_context *context, size_t count, const tb_lanes *in,
                        tb_lanes *out)
{
    (void)context;
    for (size_t at = 0; at < count * 8u; at++)
    {
        out[at] = in[at];
    }
}

static void run_color(const tb_soft_context *context, size_t count, const tb_lanes *in,
                      tb_lanes *out)
{
    (void)context;
    for (size_t at = 0; at < count * 4u; at++)
    {
        out[at] = in[at];
    }
}

static void run_everywhere(const tb_soft_context *context, size_t count, const tb_lanes *in,
                           tb_lanes *out)
{
    const tb_lanes beyond = tb_lanes_number(3.0f);
    const tb_lanes least = tb_lanes_number(-1.0f);

    (void)context;
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes second = tb_lanes_eq_i(in[0], tb_lanes_bits(1u));
        const tb_lanes third = tb_lanes_eq_i(in[0], tb_lanes_bits(2u));
        out[0] = tb_lanes_select(second, beyond, least);
        out[1] = tb_lanes_select(third, beyond, least);
        out[2] = tb_lanes_bits(0u);
        out[3] = tb_lanes_number(1.0f);
        out[4] = tb_lanes_bits(0u);
        out[5] = tb_lanes_bits(0u);
        out[6] = tb_lanes_i_to_f(in[1]);
        out[7] = tb_lanes_number(1.0f);
        in += 2;
        out += 8;
    }
}

static void run_place(const tb_soft_context *context, size_t count, const tb_lanes *in,
                      tb_lanes *out)
{
    (void)context;
    for (size_t at = 0; at < count; at++)
    {
        out[0] = in[0];
        out[1] = in[1];
        out[2] = in[2];
        out[3] = tb_lanes_select(in[4], tb_lanes_number(1.0f), tb_lanes_bits(0u));
        in += 5;
        out += 4;
    }
}

static void run_discard(const tb_soft_context *context, size_t count, const tb_lanes *in,
                        tb_lanes *out)
{
    (void)context;
    for (size_t at = 0; at < count; at++)
    {
        for (size_t part = 0; part < 4; part++)
        {
            out[part] = in[part];
        }
        out[4] = tb_lanes_lt_f(in[0], tb_lanes_number(0.25f));
        in += 4;
        out += 5;
    }
}

static void run_constants(const tb_soft_context *context, size_t count, const tb_lanes *in,
                          tb_lanes *out)
{
    (void)in;
    for (size_t at = 0; at < count; at++)
    {
        out[0] = tb_soft_constant(context, 0, 0);
        out[1] = tb_soft_constant(context, 1, 0);
        out[2] = tb_soft_constant(context, 1, 4);
        out[3] = tb_lanes_number(1.0f);
        out += 4;
    }
}

static void run_two(const tb_soft_context *context, size_t count, const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    for (size_t at = 0; at < count; at++)
    {
        for (size_t part = 0; part < 4; part++)
        {
            out[part] = in[part];
            out[4u + part] = tb_lanes_sub_f(tb_lanes_number(1.0f), in[part]);
        }
        in += 4;
        out += 8;
    }
}

/* What each is found by, in place of C. */
static const char *const shader_codes[EASEL_SHADERS] = {"through", "everywhere", "no position",
                                                        "color",   "flat",       "place",
                                                        "discard", "constants",  "two"};

static tb_soft_shader easel_shaders[EASEL_SHADERS] = {
    {0, run_through, place_and_color, 2, position_and_color, 2, NULL, 0, 8, 8, false, false},
    {0, run_everywhere, numbers, 2, position_and_color, 2, NULL, 0, 2, 8, false, false},
    {0, run_color, color_smooth, 1, color_smooth, 1, NULL, 0, 4, 4, false, false},
    {0, run_color, color_smooth, 1, one_target, 1, NULL, 0, 4, 4, true, false},
    {0, run_color, color_flat, 1, one_target, 1, NULL, 0, 4, 4, true, false},
    {0, run_place, position_and_face, 2, one_target, 1, NULL, 0, 5, 4, true, false},
    {0, run_discard, color_smooth, 1, one_target, 1, NULL, 0, 4, 4, true, true},
    {0, run_constants, NULL, 0, one_target, 1, NULL, 0, 0, 4, true, false},
    {0, run_two, color_smooth, 1, two_targets, 2, NULL, 0, 4, 8, true, false}};

static const tb_soft_shader *const shader_list[EASEL_SHADERS] = {
    &easel_shaders[0], &easel_shaders[1], &easel_shaders[2], &easel_shaders[3], &easel_shaders[4],
    &easel_shaders[5], &easel_shaders[6], &easel_shaders[7], &easel_shaders[8]};

/* ---------------------------------------------------------------------------
 * The easel.
 * ------------------------------------------------------------------------- */

tb_rhi_buffer easel_buffer(easel *e, uint64_t size, uint32_t usage, tb_rhi_memory memory)
{
    const tb_rhi_buffer_desc desc = {.size = size, .usage = usage, .memory = memory};
    tb_rhi_buffer made = {0};

    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(e->device, &desc, &made, NULL), ==, TB_RHI_OK);
    return made;
}

tb_rhi_texture easel_target(easel *e, tb_rhi_format format, uint32_t usage)
{
    const tb_rhi_texture_desc desc = {
        .format = format, .width = EASEL_WIDE, .height = EASEL_HIGH, .usage = usage};
    tb_rhi_texture made = {0};

    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(e->device, &desc, &made, NULL), ==, TB_RHI_OK);
    return made;
}

easel *easel_open(void)
{
    easel *const e = TB_NEW(easel);
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_SOFTWARE, .validation = true};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    TB_TEST_REQUIRE_UINT(tb_rhi_device_create(&options, &e->device, &error), ==, TB_RHI_OK);
    for (size_t index = 0; index < EASEL_SHADERS; index++)
    {
        const size_t length = tb_str_length(shader_codes[index]);
        easel_shaders[index].hash = tb_hash_bytes(shader_codes[index], length);
    }
    tb_soft_add_shaders((soft_device *)e->device->state, shader_list, EASEL_SHADERS);
    for (size_t index = 0; index < EASEL_SHADERS; index++)
    {
        const tb_rhi_shader_desc desc = {.stage = easel_shaders[index].pixel ? TB_RHI_STAGE_PIXEL
                                                                             : TB_RHI_STAGE_VERTEX,
                                         .code = shader_codes[index],
                                         .size = tb_str_length(shader_codes[index]),
                                         .name = shader_codes[index]};
        TB_TEST_REQUIRE_UINT(tb_rhi_shader_create(e->device, &desc, &e->shaders[index], &error), ==,
                             TB_RHI_OK);
    }
    e->color = easel_target(e, TB_RHI_FORMAT_R32G32B32A32_FLOAT,
                            TB_RHI_TEXTURE_RENDER_TARGET | TB_RHI_TEXTURE_SAMPLED);
    e->depth = easel_target(e, TB_RHI_FORMAT_D32_FLOAT, TB_RHI_TEXTURE_DEPTH);
    e->vertices = easel_buffer(e, EASEL_VERTICES * sizeof(easel_vertex), TB_RHI_BUFFER_VERTEX,
                               TB_RHI_MEMORY_UPLOAD);
    e->indices = easel_buffer(e, 4096, TB_RHI_BUFFER_INDEX, TB_RHI_MEMORY_UPLOAD);
    e->readback = easel_buffer(e, (uint64_t)EASEL_HIGH * FLOATS_PITCH, 0, TB_RHI_MEMORY_READBACK);
    return e;
}

void easel_close(easel *e)
{
    tb_rhi_buffer_destroy(e->device, e->readback);
    tb_rhi_buffer_destroy(e->device, e->indices);
    tb_rhi_buffer_destroy(e->device, e->vertices);
    tb_rhi_texture_destroy(e->device, e->depth);
    tb_rhi_texture_destroy(e->device, e->color);
    for (size_t index = 0; index < EASEL_SHADERS; index++)
    {
        tb_rhi_shader_destroy(e->device, e->shaders[index]);
    }
    tb_rhi_device_destroy(e->device);
    tb_free(e);
}

tb_rhi_graphics_pipeline_desc easel_describe(const easel *e, easel_shader vertex,
                                             easel_shader pixel)
{
    static const tb_rhi_vertex_attribute attributes[2] = {
        {.semantic = "POSITION", .format = TB_RHI_FORMAT_R32G32B32A32_FLOAT},
        {.semantic = "COLOR", .format = TB_RHI_FORMAT_R32G32B32A32_FLOAT, .offset = 16}};
    tb_rhi_graphics_pipeline_desc desc = {.vertex = e->shaders[vertex],
                                          .pixel = e->shaders[pixel],
                                          .colors = {TB_RHI_FORMAT_R32G32B32A32_FLOAT},
                                          .color_count = 1,
                                          .name = "a case's"};

    if (vertex == VS_THROUGH)
    {
        desc.attributes = attributes;
        desc.attribute_count = 2;
        desc.buffers[0].stride = sizeof(easel_vertex);
        desc.buffer_count = 1;
    }
    return desc;
}

tb_rhi_pipeline easel_pipeline(easel *e, const tb_rhi_graphics_pipeline_desc *desc)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_pipeline made = {0};
    const tb_rhi_result result = tb_rhi_graphics_pipeline_create(e->device, desc, &made, &error);

    TB_TEST_CONTEXT("pipeline: %s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    return made;
}

void easel_begin(easel *e, float depth)
{
    tb_rhi_pass pass = {.colors = {{.texture = e->color, .load = TB_RHI_LOAD_CLEAR}},
                        .color_count = 1};

    if (depth >= 0.0f)
    {
        pass.depth = TB_LITERAL(tb_rhi_depth_target){
            .texture = e->depth, .load = TB_RHI_LOAD_CLEAR, .clear = depth};
    }
    e->list = tb_rhi_command_list_begin(e->device);
    tb_rhi_cmd_begin_pass(e->list, &pass);
}

void easel_set_vertices(easel *e, const easel_vertex *vertices, size_t count)
{
    TB_TEST_REQUIRE_UINT(count, <=, EASEL_VERTICES);
    tb_rhi_buffer_write(e->device, e->vertices, 0, vertices, count * sizeof(*vertices));
}

void easel_draw(easel *e, tb_rhi_pipeline pipeline, uint32_t first, uint32_t count)
{
    tb_rhi_cmd_pipeline(e->list, pipeline);
    tb_rhi_cmd_vertex_buffer(e->list, 0, e->vertices, 0);
    tb_rhi_cmd_draw(e->list, count, 1, first, 0);
}

void easel_finish_from(easel *e, tb_rhi_texture texture)
{
    const tb_rhi_texture_copy copy = {
        .buffer = e->readback, .row_pitch = FLOATS_PITCH, .texture = texture};
    uint64_t submission = 0;

    tb_rhi_cmd_end_pass(e->list);
    tb_rhi_cmd_copy_texture_to_buffer(e->list, &copy);
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(e->device, &e->list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(e->device, submission), ==, TB_RHI_OK);
    for (uint32_t row = 0; row < EASEL_HIGH; row++)
    {
        tb_rhi_buffer_read(e->device, e->readback, (uint64_t)row * FLOATS_PITCH, e->pixels[row],
                           sizeof(e->pixels[row]));
    }
}

void easel_finish(easel *e)
{
    easel_finish_from(e, e->color);
}

easel_vertex easel_corner(float x, float y, float depth, float w, const float color[4])
{
    const float across = x / (float)EASEL_WIDE * 2.0f - 1.0f;
    const float up = 1.0f - y / (float)EASEL_HIGH * 2.0f;
    const easel_vertex made = {{across * w, up * w, depth * w, w},
                               {color[0], color[1], color[2], color[3]}};

    return made;
}

void easel_rectangle(easel_vertex out[6], float left, float top, float right, float bottom,
                     float depth, const float color[4])
{
    static const size_t order[6] = {0, 1, 2, 2, 1, 3};
    const easel_vertex corners[4] = {easel_corner(left, top, depth, 1.0f, color),
                                     easel_corner(left, bottom, depth, 1.0f, color),
                                     easel_corner(right, top, depth, 1.0f, color),
                                     easel_corner(right, bottom, depth, 1.0f, color)};

    for (size_t index = 0; index < 6; index++)
    {
        out[index] = corners[order[index]];
    }
}

size_t easel_count(const easel *e, size_t channel, float value)
{
    size_t count = 0;

    for (size_t row = 0; row < EASEL_HIGH; row++)
    {
        for (size_t column = 0; column < EASEL_WIDE; column++)
        {
            count += fabsf(e->pixels[row][column][channel] - value) < 1.0e-4f ? 1u : 0u;
        }
    }
    return count;
}
