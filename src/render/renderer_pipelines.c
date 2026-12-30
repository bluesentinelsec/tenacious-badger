/* The shaders the renderer draws with, from its libraries or the compiler, and the
 * pipelines made of them. */
#include "renderer_internal.h"

#include "badger/arena.h"
#include "badger/d3dcompiler.h"
#include "badger/dxc.h"
#include "badger/rhi_shader_library.h"
#include "badger/shader.h"
#include "badger/shader_library.h"
#include "badger/str.h"

static tb_shader_stage tb_renderer_stage(tb_rhi_stage stage)
{
    switch (stage)
    {
    case TB_RHI_STAGE_VERTEX:
        return TB_SHADER_STAGE_VERTEX;
    case TB_RHI_STAGE_PIXEL:
        return TB_SHADER_STAGE_PIXEL;
    case TB_RHI_STAGE_COMPUTE:
        break;
    }
    return TB_SHADER_STAGE_COMPUTE;
}

/* Where a shader for a device comes from: a renderer's sources, or a
 * destination library alone while a switch stages resources. */
typedef struct tb_renderer_shader_origin
{
    tb_rhi_device *device;
    tb_rhi_backend backend;
    struct tb_dxc *dxc;
    struct tb_d3dcompiler *d3dcompiler;
    tb_shader_lookup lookup;
} tb_renderer_shader_origin;

static tb_rhi_result tb_renderer_shader_from(const tb_renderer_shader_origin *sources,
                                             const char *path, const char *source,
                                             const char *entry, tb_rhi_stage stage,
                                             tb_rhi_shader *shader, tb_rhi_error *error)
{
    const tb_shader_loader engine = tb_shader_engine_loader();
    tb_shader_file file = {path, source, 0};
    tb_shader_compile_request request = TB_ZERO;
    tb_shader_compiled compiled = TB_ZERO;
    tb_shader_key key = {0};
    tb_shader_origin origin = TB_SHADER_ORIGIN_COMPILE;
    tb_arena *const arena = tb_arena_create(0);
    tb_rhi_result result = TB_RHI_OK;

    request.source.path = path;
    request.source.loader = &engine;
    if (source != NULL)
    {
        file.length = tb_str_length(source);
        request.source.files = &file;
        request.source.file_count = 1;
    }
    request.entry_point = entry;
    request.stage = tb_renderer_stage(stage);
    request.target = tb_rhi_backend_shader_target(sources->backend);
    request.dxc = sources->dxc;
    request.d3dcompiler = sources->d3dcompiler;
    if (tb_shader_compile_cached(&request, &sources->lookup, arena, &compiled, &key, &origin) !=
        TB_SHADER_OK)
    {
        char line[TB_RHI_MESSAGE_CAPACITY] = {0};
        if (compiled.diagnostic_count > 0)
        {
            (void)tb_shader_diagnostic_format(&compiled.diagnostics[0], line, sizeof(line));
        }
        result =
            tb_renderer_fail(error, TB_RHI_SYSTEM_ERROR, "renderer: %s %s: %s", path, entry, line);
        goto done;
    }
    if (compiled.code == NULL)
    {
        /* The null backend keeps source bytes as its placeholder. */
        compiled.code = source != NULL ? source : path;
        compiled.code_size = tb_str_length((const char *)compiled.code);
    }
    result = tb_rhi_shader_create_compiled(sources->device, &request, compiled.code,
                                           compiled.code_size, shader, error);
done:
    tb_arena_destroy(arena);
    return result;
}

/* Load a renderer shader from the library or cache, or compile it for the device. */
tb_rhi_result tb_renderer_shader(tb_renderer *renderer, const char *path, const char *source,
                                 const char *entry, tb_rhi_stage stage, tb_rhi_shader *shader,
                                 tb_rhi_error *error)
{
    const tb_renderer_shader_origin sources = {
        .device = renderer->device,
        .backend = renderer->info.backend,
        .dxc = renderer->dxc,
        .d3dcompiler = renderer->d3dcompiler,
        .lookup = {.library = renderer->shader_library,
                   .cache = renderer->shader_cache,
                   .library_only = renderer->shader_library_only}};
    return tb_renderer_shader_from(&sources, path, source, entry, stage, shader, error);
}

tb_rhi_result tb_renderer_library_shader(tb_rhi_device *device, const tb_shader_library *library,
                                         const char *path, const char *entry, tb_rhi_stage stage,
                                         tb_rhi_shader *shader, tb_rhi_error *error)
{
    tb_rhi_device_info info = TB_ZERO;
    tb_rhi_device_info_of(device, &info);
    const tb_renderer_shader_origin sources = {
        .device = device,
        .backend = info.backend,
        .lookup = {.library = library, .library_only = true}};
    return tb_renderer_shader_from(&sources, path, NULL, entry, stage, shader, error);
}

tb_rhi_result tb_renderer_pipeline(tb_renderer *renderer, const char *path, const char *source,
                                   tb_rhi_graphics_pipeline_desc *desc, tb_rhi_pipeline *pipeline,
                                   tb_rhi_error *error)
{
    return tb_renderer_pipeline_of(renderer, path, source, "MainPS", desc, pipeline, error);
}

tb_rhi_result tb_renderer_pipeline_of(tb_renderer *renderer, const char *path, const char *source,
                                      const char *pixel_entry, tb_rhi_graphics_pipeline_desc *desc,
                                      tb_rhi_pipeline *pipeline, tb_rhi_error *error)
{
    tb_rhi_result result = tb_renderer_shader(renderer, path, source, "MainVS", TB_RHI_STAGE_VERTEX,
                                              &desc->vertex, error);

    if (result == TB_RHI_OK && pixel_entry != NULL)
    {
        result = tb_renderer_shader(renderer, path, source, pixel_entry, TB_RHI_STAGE_PIXEL,
                                    &desc->pixel, error);
    }
    if (result == TB_RHI_OK)
    {
        result = tb_rhi_graphics_pipeline_create(renderer->device, desc, pipeline, error);
    }
    tb_rhi_shader_destroy(renderer->device, desc->vertex);
    tb_rhi_shader_destroy(renderer->device, desc->pixel);
    desc->vertex = TB_LITERAL(tb_rhi_shader){0};
    desc->pixel = TB_LITERAL(tb_rhi_shader){0};
    return result;
}

static const tb_rhi_vertex_attribute tb_renderer_line_attributes[2] = {
    {.semantic = "POSITION", .format = TB_RHI_FORMAT_R32G32B32_FLOAT},
    {.semantic = "COLOR", .format = TB_RHI_FORMAT_R32G32B32A32_FLOAT, .offset = 12}};

/* coverage-off: only a device without bindless resources draws this way, and no
 * backend that tests run on lacks them */
/* The pipelines of a device without bindless resources: meshes lit by one
 * light, and lines tested by depth or on top, all into the swap chain. */
static tb_rhi_result tb_renderer_forward_pipelines(tb_renderer *renderer, tb_rhi_error *error)
{
    const tb_rhi_vertex_attribute mesh_attributes[3] = {
        {.semantic = "POSITION", .format = TB_RHI_FORMAT_R32G32B32_FLOAT},
        {.semantic = "NORMAL", .format = TB_RHI_FORMAT_R32G32B32_FLOAT, .offset = 12},
        {.semantic = "TEXCOORD", .format = TB_RHI_FORMAT_R32G32_FLOAT, .offset = 24}};
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;
    tb_rhi_result result = TB_RHI_OK;

    desc.attributes = mesh_attributes;
    desc.attribute_count = 3;
    desc.buffers[0] = TB_LITERAL(tb_rhi_vertex_buffer_layout){.stride = sizeof(tb_mesh_vertex)};
    desc.buffer_count = 1;
    desc.cull = TB_RHI_CULL_BACK;
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    desc.colors[0] = TB_RENDERER_COLOR_FORMAT;
    desc.color_count = 1;
    desc.depth = TB_RENDERER_DEPTH_FORMAT;
    desc.name = "mesh";
    result = tb_renderer_pipeline(renderer, "/Engine/Private/Mesh.hlsl", NULL, &desc,
                                  &renderer->mesh_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc = TB_LITERAL(tb_rhi_graphics_pipeline_desc) TB_ZERO;
    desc.attributes = tb_renderer_line_attributes;
    desc.attribute_count = 2;
    desc.buffers[0] =
        TB_LITERAL(tb_rhi_vertex_buffer_layout){.stride = sizeof(tb_renderer_line_vertex)};
    desc.buffer_count = 1;
    desc.topology = TB_RHI_TOPOLOGY_LINES;
    desc.depth_test = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER_EQUAL;
    desc.colors[0] = TB_RENDERER_COLOR_FORMAT;
    desc.color_count = 1;
    desc.depth = TB_RENDERER_DEPTH_FORMAT;
    desc.name = "debug lines";
    result = tb_renderer_pipeline(renderer, "/Engine/Private/DebugLines.hlsl", NULL, &desc,
                                  &renderer->line_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.depth_test = false;
    desc.depth = TB_RHI_FORMAT_UNKNOWN;
    desc.name = "debug lines on top";
    return tb_renderer_pipeline(renderer, "/Engine/Private/DebugLines.hlsl", NULL, &desc,
                                &renderer->line_top_pipeline, error);
}

/* coverage-on */

/* The line pipeline of the raster lighting mode: lines over the output,
 * tested in the shader against the scene's depth or not. */
static tb_rhi_result tb_renderer_output_line_pipeline(tb_renderer *renderer, tb_rhi_format format,
                                                      tb_rhi_pipeline *pipeline,
                                                      tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;

    desc.attributes = tb_renderer_line_attributes;
    desc.attribute_count = 2;
    desc.buffers[0] =
        TB_LITERAL(tb_rhi_vertex_buffer_layout){.stride = sizeof(tb_renderer_line_vertex)};
    desc.buffer_count = 1;
    desc.topology = TB_RHI_TOPOLOGY_LINES;
    desc.colors[0] = format;
    desc.color_count = 1;
    desc.name = "debug lines";
    return tb_renderer_pipeline(renderer, "/Engine/Private/DebugLinesOutput.hlsl", NULL, &desc,
                                pipeline, error);
}

const tb_output_pipelines *tb_renderer_output(const tb_renderer *renderer)
{
    return renderer->hdr.on ? &renderer->hdr.pipelines : &renderer->output;
}

tb_rhi_format tb_renderer_output_format(const tb_renderer *renderer)
{
    return renderer->hdr.on ? TB_RENDERER_HDR_FORMAT : TB_RENDERER_COLOR_FORMAT;
}

tb_rhi_result tb_renderer_output_pipelines(tb_renderer *renderer, tb_rhi_format format,
                                           tb_output_pipelines *pipelines, tb_rhi_error *error)
{
    tb_rhi_result result =
        tb_renderer_output_line_pipeline(renderer, format, &pipelines->lines, error);

    if (result == TB_RHI_OK)
    {
        result = tb_renderer_tonemap_pipeline(renderer, format, &pipelines->tonemap, error);
    }
    if (result == TB_RHI_OK)
    {
        result = tb_renderer_canvas_pipeline(renderer, format, &pipelines->canvas, error);
    }
    if (result == TB_RHI_OK)
    {
        result = tb_renderer_upscale_pipeline(renderer, format, &pipelines->upscale, error);
    }
    return result;
}

void tb_renderer_output_pipelines_destroy(tb_renderer *renderer, tb_output_pipelines *pipelines)
{
    tb_rhi_pipeline_destroy(renderer->device, pipelines->tonemap);
    tb_rhi_pipeline_destroy(renderer->device, pipelines->lines);
    tb_rhi_pipeline_destroy(renderer->device, pipelines->canvas);
    tb_rhi_pipeline_destroy(renderer->device, pipelines->upscale);
    *pipelines = TB_LITERAL(tb_output_pipelines) TB_ZERO;
}

tb_rhi_result tb_renderer_pipelines(tb_renderer *renderer, tb_rhi_error *error)
{
    if (renderer->deferred)
    {
        return tb_renderer_output_pipelines(renderer, TB_RENDERER_COLOR_FORMAT, &renderer->output,
                                            error);
    }
    return tb_renderer_forward_pipelines(renderer, error);
}
