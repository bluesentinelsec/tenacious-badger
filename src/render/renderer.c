/* The renderer: a device and swap chain on a window, the shaders it draws
 * with, frames in flight, and each frame's meshes and debug lines recorded
 * through the render graph: into a G-buffer, lit, and tone mapped, in the
 * raster lighting mode; or, on a device without bindless resources, lit by
 * one light straight into the swap chain. */
#include "renderer_internal.h"

#include "badger/arena.h"
#include "badger/array.h"
#include "badger/assert.h"
#include "badger/d3dcompiler.h"
#include "badger/dxc.h"
#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/rhi_shader_library.h"
#include "badger/shader.h"
#include "badger/shader_cache.h"
#include "badger/shader_library.h"
#include "badger/skinning.h"
#include "badger/str.h"
#include "badger/window.h"

#include <math.h>
#include <stdarg.h>
#include <string.h>

/* Bytes each frame in flight may write for its draws' constants and lines. */
#define TB_RENDERER_UPLOAD_BYTES ((uint64_t)16 * 1024 * 1024)
/* Bytes of one draw's constants, at the alignment constant buffers need. */
#define TB_RENDERER_DRAW_BYTES 256u

/* What a line pipeline reads, as the line shaders' LineConstants lay it
 * out: the frame's clip transform and, with bindless resources, how to test
 * against the scene's depth. */
typedef struct tb_renderer_line_constants
{
    tb_mat4 clip;
    uint32_t depth;  /* the scene depth's bindless index */
    uint32_t test;   /* 1 to test against it */
    float scale[2];  /* from the viewport's pixels to the depth's */
    float origin[2]; /* the viewport's top left in the output's pixels */
} tb_renderer_line_constants;

static tb_rhi_result tb_renderer_fail(tb_rhi_error *error, tb_rhi_result result, const char *format,
                                      ...)
{
    va_list arguments;

    if (error != NULL)
    {
        error->result = result;
        va_start(arguments, format);
        (void)tb_fmt_vbuffer(error->message, sizeof(error->message), format, arguments);
        va_end(arguments);
    }
    return result;
}

/* ---------------------------------------------------------------------------
 * Shaders and pipelines.
 * ------------------------------------------------------------------------- */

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
    tb_shader_compile_request request = {0};
    tb_shader_compiled compiled = {0};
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
        compiled.code_size = tb_str_length(compiled.code);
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
    tb_rhi_device_info info = {0};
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
    desc->vertex = (tb_rhi_shader){0};
    desc->pixel = (tb_rhi_shader){0};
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
    tb_rhi_graphics_pipeline_desc desc = {0};
    tb_rhi_result result = TB_RHI_OK;

    desc.attributes = mesh_attributes;
    desc.attribute_count = 3;
    desc.buffers[0] = (tb_rhi_vertex_buffer_layout){.stride = sizeof(tb_mesh_vertex)};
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
    desc = (tb_rhi_graphics_pipeline_desc){0};
    desc.attributes = tb_renderer_line_attributes;
    desc.attribute_count = 2;
    desc.buffers[0] = (tb_rhi_vertex_buffer_layout){.stride = sizeof(tb_renderer_line_vertex)};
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
    tb_rhi_graphics_pipeline_desc desc = {0};

    desc.attributes = tb_renderer_line_attributes;
    desc.attribute_count = 2;
    desc.buffers[0] = (tb_rhi_vertex_buffer_layout){.stride = sizeof(tb_renderer_line_vertex)};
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
    *pipelines = (tb_output_pipelines){0};
}

static tb_rhi_result tb_renderer_pipelines(tb_renderer *renderer, tb_rhi_error *error)
{
    if (renderer->deferred)
    {
        return tb_renderer_output_pipelines(renderer, TB_RENDERER_COLOR_FORMAT, &renderer->output,
                                            error);
    }
    return tb_renderer_forward_pipelines(renderer, error);
}

/* ---------------------------------------------------------------------------
 * Making and destroying.
 * ------------------------------------------------------------------------- */

/* Say what a low profile leaves out, and why: never fatal, as a capability
 * that is not there is not. */
static void tb_renderer_report_profile(const tb_renderer *renderer)
{
    const tb_renderer_capabilities *const capabilities = &renderer->capabilities;

    if (renderer->log == NULL || capabilities->profile != TB_RENDERER_PROFILE_LOW)
    {
        return;
    }
    (void)tb_log_info(renderer->log,
                      "low profile, as %s: render scale at most %.2f, %s temporal "
                      "anti-aliasing, %u lights at most, %s reflections",
                      capabilities->reason, (double)capabilities->max_render_scale,
                      capabilities->temporal_aa ? "with" : "no", capabilities->max_lights,
                      capabilities->reflections ? "with" : "no");
}

/* Open the compiler of the device's backend: DXC for D3D12, D3DCompiler
 * for D3D11; Metal, OpenGL, Vulkan and the software renderer take what the
 * shader compiler writes itself. False, with why, where it is unavailable. */
static bool tb_renderer_open_compiler(tb_renderer *renderer, char *why, size_t size)
{
    if (renderer->info.backend == TB_RHI_BACKEND_METAL ||
        renderer->info.backend == TB_RHI_BACKEND_OPENGL ||
        renderer->info.backend == TB_RHI_BACKEND_VULKAN ||
        renderer->info.backend == TB_RHI_BACKEND_SOFTWARE)
    {
        return true;
    }
    if (renderer->info.backend == TB_RHI_BACKEND_D3D11)
    {
        tb_d3dcompiler_error error = TB_D3DCOMPILER_ERROR_INIT;
        const bool opened =
            tb_d3dcompiler_open(&renderer->d3dcompiler, &error) == TB_D3DCOMPILER_OK;
        (void)tb_fmt_buffer(why, size, "%s", error.message);
        return opened;
    }
    tb_dxc_error error = TB_DXC_ERROR_INIT;
    const bool opened = tb_dxc_open(&renderer->dxc, &error) == TB_DXC_OK;
    (void)tb_fmt_buffer(why, size, "%s", error.message);
    return opened;
}

size_t tb_renderer_describe_missing_shaders(char *message, size_t capacity, const char *library,
                                            bool has_files, const char *compiler)
{
    if (!has_files)
    {
        return tb_fmt_buffer(message, capacity,
                             "renderer: no shader files were given to find %s in "
                             "(tb_renderer_options::shader_vfs; in CMake, badger_target_shaders() "
                             "puts the engine's beside a program), and there is no shader "
                             "compiler: %s",
                             library, compiler);
    }
    return tb_fmt_buffer(message, capacity,
                         "renderer: %s is not in the shader files given (in CMake, "
                         "badger_target_shaders() puts the engine's beside a program; "
                         "docs/consuming.md), and there is no shader compiler: %s",
                         library, compiler);
}

/* Where the device's shaders come from: its backend's library, the cache,
 * and its backend's compiler, DXC for D3D12 or D3DCompiler for D3D11.
 * Without the compiler, the device draws only with what the library holds;
 * with no library either, it cannot draw, which is said at once. */
static tb_rhi_result tb_renderer_shader_sources(tb_renderer *renderer,
                                                const tb_renderer_options *options,
                                                tb_rhi_error *error)
{
    char name[64] = {0};
    char why[TB_DXC_MESSAGE_CAPACITY] = {0};

    renderer->shader_cache = options->shader_cache;
    renderer->shader_library_only = options->shader_library_only;
    if (tb_rhi_backend_shader_target(renderer->info.backend) == TB_SHADER_TARGET_NONE)
    {
        return TB_RHI_OK;
    }
    const size_t length = tb_fmt_buffer(name, sizeof(name), "Shaders/%s.tbsl",
                                        tb_rhi_backend_name(renderer->info.backend));
    if (options->shader_vfs != NULL)
    {
        const tb_shader_library_result loaded =
            tb_shader_library_load(options->shader_vfs, name, length, &renderer->shader_library);
        if (loaded != TB_SHADER_LIBRARY_OK && loaded != TB_SHADER_LIBRARY_NOT_FOUND &&
            renderer->log != NULL)
        {
            (void)tb_log_warning(renderer->log,
                                 "the shader library %s is %s; compiling its shaders instead", name,
                                 tb_shader_library_result_name(loaded));
        }
    }
    if (renderer->shader_library_only)
    {
        return TB_RHI_OK;
    }
    if (!tb_renderer_open_compiler(renderer, why, sizeof(why)) && renderer->shader_library == NULL)
    {
        char message[TB_RHI_MESSAGE_CAPACITY] = {0};
        (void)tb_renderer_describe_missing_shaders(message, sizeof(message), name,
                                                   options->shader_vfs != NULL, why);
        return tb_renderer_fail(error, TB_RHI_UNAVAILABLE, "%s", message);
    }
    return TB_RHI_OK;
}

static tb_rhi_result attach_chain(tb_renderer *renderer, tb_renderer_attach *attach,
                                  tb_rhi_error *error)
{
    tb_rhi_texture_desc image = {0};
    const tb_rhi_result result = attach(
        renderer->device, renderer->window,
        &(tb_rhi_swap_chain_desc){
            .format = renderer->hdr.on ? TB_RENDERER_HDR10_FORMAT : TB_RENDERER_COLOR_FORMAT,
            .color_space = renderer->hdr.on ? TB_RHI_COLOR_SPACE_HDR10 : TB_RHI_COLOR_SPACE_SRGB,
            .vsync = renderer->vsync},
        &renderer->chain, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    tb_rhi_texture_desc_of(renderer->device, tb_rhi_swap_chain_current(renderer->chain), &image);
    renderer->width = image.width;
    renderer->height = image.height;
    tb_renderer_update_viewport(renderer);
    return TB_RHI_OK;
}

static tb_rhi_result tb_renderer_open_chain(tb_renderer *renderer, tb_rhi_error *error)
{
    const tb_rhi_result result = attach_chain(renderer, tb_rhi_swap_chain_create, error);

    if (result == TB_RHI_OK || result == TB_RHI_DEVICE_LOST || !renderer->hdr.on)
    {
        return result;
    }
    /* coverage-off: only a driver that refuses the mode its display is in */
    tb_renderer_hdr_refuse(renderer, error != NULL ? error->message : "no swap chain of it");
    return attach_chain(renderer, tb_rhi_swap_chain_create, error);
    /* coverage-on */
}

static tb_rhi_result upload_scene(tb_renderer *renderer, tb_renderer_upload_target target,
                                  tb_rhi_error *error)
{
    for (tb_list_link *link = tb_list_first(&renderer->sources); link != NULL;
         link = tb_list_next(&renderer->sources, link))
    {
        tb_renderer_source *const source = TB_LIST_ENTRY(link, tb_renderer_source, link);
        const tb_rhi_result result = source->upload(target, source, error);
        if (result != TB_RHI_OK)
        {
            return result;
        }
        const tb_rhi_result waited = tb_rhi_wait_idle(target.device);
        if (waited != TB_RHI_OK)
        {
            return tb_renderer_fail(error, waited,
                                    "Device failed while waiting for a scene upload");
        }
    }
    return TB_RHI_OK;
}

static tb_rhi_result stage_resources(tb_renderer *renderer, bool for_frames,
                                     const tb_rhi_device_options *options,
                                     const tb_shader_library *library, tb_rhi_device **staged,
                                     tb_rhi_error *error)
{
    TB_ASSERT(renderer != NULL && options != NULL && staged != NULL && !renderer->in_frame);
    *staged = NULL;
    tb_array *const buffers = TB_ARRAY_CREATE(NULL, tb_rhi_buffer);
    tb_array *const textures = TB_ARRAY_CREATE(NULL, tb_rhi_texture);
    bool mipmapped = false;
    for (tb_list_link *link = tb_list_first(&renderer->sources); link != NULL;
         link = tb_list_next(&renderer->sources, link))
    {
        const tb_renderer_source *const source = TB_LIST_ENTRY(link, tb_renderer_source, link);
        if (source->mesh != NULL)
        {
            (void)tb_array_push(buffers, &source->mesh->vertices);
            (void)tb_array_push(buffers, &source->mesh->indices);
        }
        if (source->texture.generation != 0)
        {
            (void)tb_array_push(textures, &source->texture);
            mipmapped = mipmapped || source->mipmapped;
        }
    }
    if (for_frames)
    {
        for (size_t i = 0; i < TB_RENDERER_FRAMES; i++)
        {
            (void)tb_array_push(buffers, &renderer->frames[i].upload);
        }
        if (renderer->glyph_texture.generation != 0)
        {
            (void)tb_array_push(textures, &renderer->glyph_texture);
        }
    }
    const tb_rhi_sampler samplers[] = {renderer->material_sampler, renderer->canvas_samplers[0],
                                       renderer->canvas_samplers[1]};
    const tb_rhi_resource_set resources = {.buffers = tb_array_data(buffers),
                                           .buffer_count = tb_array_length(buffers),
                                           .textures = tb_array_data(textures),
                                           .texture_count = tb_array_length(textures),
                                           .samplers = samplers,
                                           .sampler_count = 3};
    tb_renderer_upload_target target = {0};
    tb_rhi_result result = tb_rhi_device_stage_resources_for_window(
        for_frames ? renderer->window : NULL, renderer->device, options, &resources, &target.device,
        error);
    tb_array_destroy(textures);
    tb_array_destroy(buffers);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    if (mipmapped)
    {
        tb_rhi_device_info info = {0};
        tb_rhi_device_info_of(target.device, &info);
        if ((info.features & TB_RHI_FEATURE_RASTER_ONLY) == 0 &&
            renderer->mip_pipeline.generation == 0 && library != NULL)
        {
            /* A raster-only source has no mip pipeline to copy. Make the
             * destination's from its library, so that it draws the levels a
             * device that started on its backend would. */
            result = tb_renderer_create_library_mip_pipeline(target.device, library,
                                                             &target.mip_pipeline, error);
        }
        else if ((info.features & TB_RHI_FEATURE_RASTER_ONLY) == 0 &&
                 renderer->mip_pipeline.generation != 0)
        {
            if (library == NULL && info.backend == renderer->info.backend)
            {
                library = renderer->shader_library;
            }
            if (library == NULL)
            {
                result =
                    tb_renderer_fail(error, TB_RHI_UNAVAILABLE,
                                     "A cooked %s shader library is required to restore mipmaps",
                                     tb_rhi_backend_name(info.backend));
            }
            else
            {
                result = tb_rhi_pipeline_create_from_library(renderer->device,
                                                             renderer->mip_pipeline, target.device,
                                                             library, &target.mip_pipeline, error);
            }
        }
    }
    if (result == TB_RHI_OK)
    {
        result = upload_scene(renderer, target, error);
    }
    tb_rhi_pipeline_destroy(target.device, target.mip_pipeline);
    if (result != TB_RHI_OK)
    {
        tb_rhi_device_destroy(target.device);
        return result;
    }
    *staged = target.device;
    return TB_RHI_OK;
}

tb_rhi_result tb_renderer_stage_resources(tb_renderer *renderer,
                                          const tb_rhi_device_options *options,
                                          const tb_shader_library *library, tb_rhi_device **staged,
                                          tb_rhi_error *error)
{
    return stage_resources(renderer, false, options, library, staged, error);
}

tb_rhi_result tb_renderer_switch_device(tb_renderer *renderer, const tb_rhi_device_options *options,
                                        struct tb_vfs *shaders, tb_rhi_error *error)
{
    return tb_renderer_switch_with(renderer, options, shaders, tb_rhi_swap_chain_create, error);
}

tb_rhi_result tb_renderer_switch_with(tb_renderer *renderer, const tb_rhi_device_options *options,
                                      struct tb_vfs *shaders, tb_renderer_attach *attach,
                                      tb_rhi_error *error)
{
    TB_ASSERT(renderer != NULL && options != NULL && !renderer->in_frame);
    if (!tb_rhi_backend_implemented(options->backend) ||
        tb_rhi_backend_shader_target(options->backend) == TB_SHADER_TARGET_NONE)
    {
        return tb_renderer_fail(error, TB_RHI_UNAVAILABLE,
                                "%s has no presenting renderer on this platform",
                                tb_rhi_backend_name(options->backend));
    }

    /* On the heap: a renderer is large for a thread's stack. */
    tb_renderer *const destination = tb_calloc(1, sizeof(*destination));
    destination->window = renderer->window;
    destination->log = renderer->log;
    destination->vsync = renderer->vsync;
    destination->viewport_policy = renderer->viewport_policy;
    destination->aspect_ratio = renderer->aspect_ratio;
    destination->info.backend = options->backend;
    const tb_renderer_options sources = {.shader_vfs = shaders,
                                         .shader_cache = renderer->shader_cache,
                                         .shader_library_only = renderer->shader_library_only};
    tb_rhi_result result = tb_renderer_shader_sources(destination, &sources, error);
    if (result != TB_RHI_OK)
    {
        goto done;
    }
    if (destination->shader_library == NULL)
    {
        result = tb_renderer_fail(error, TB_RHI_UNAVAILABLE,
                                  "Switch requires the cooked %s shader library",
                                  tb_rhi_backend_name(options->backend));
        goto done;
    }
    /* Rays are traced on a device that can when a frame next asks. */
    tb_renderer_rays_forget(renderer);
    result = stage_resources(renderer, true, options, destination->shader_library,
                             &destination->device, error);
    if (result != TB_RHI_OK)
    {
        goto done;
    }
    tb_rhi_device_info_of(destination->device, &destination->info);
    if (renderer->deferred != ((destination->info.features & TB_RHI_FEATURE_HEAP_INDICES) != 0))
    {
        result = tb_renderer_fail(error, TB_RHI_UNAVAILABLE,
                                  "Destination cannot reproduce the current raster path");
        goto done;
    }

    result = tb_renderer_create_mip_pipeline(destination, error);
    if (result != TB_RHI_OK)
    {
        goto done;
    }
    result = tb_renderer_skinning_create(destination, error);
    if (result != TB_RHI_OK)
    {
        goto done;
    }
    /* Build every active pass before releasing the window. The source
     * descriptors carry shader identities for both directions of a switch. */
    tb_rhi_pipeline *const active[] = {&renderer->mesh_pipeline,
                                       &renderer->line_pipeline,
                                       &renderer->line_top_pipeline,
                                       &renderer->material_pipeline,
                                       &renderer->two_sided_pipeline,
                                       &renderer->masked_pipeline,
                                       &renderer->transparent_pipelines[0],
                                       &renderer->transparent_pipelines[1],
                                       &renderer->scene_behind_pipeline,
                                       &renderer->sky_pipeline,
                                       &renderer->lighting_pipeline,
                                       &renderer->lighting_unshadowed_pipeline,
                                       &renderer->output.tonemap,
                                       &renderer->output.lines,
                                       &renderer->output.canvas,
                                       &renderer->output.upscale,
                                       &renderer->exposure_meter_pipeline,
                                       &renderer->exposure_adapt_pipeline,
                                       &renderer->bloom_down_pipeline,
                                       &renderer->bloom_up_pipeline,
                                       &renderer->blur_pixels_pipeline,
                                       &renderer->blur_pipeline,
                                       &renderer->reach_tiles_pipeline,
                                       &renderer->reach_near_pipeline,
                                       &renderer->lens_half_pipeline,
                                       &renderer->lens_blur_pipeline,
                                       &renderer->lens_fill_pipeline,
                                       &renderer->lens_apply_pipeline,
                                       &renderer->decal_pipeline,
                                       &renderer->decal_guide_pipeline,
                                       &renderer->particle_pipeline,
                                       &renderer->fog_light_pipeline,
                                       &renderer->fog_gather_pipeline,
                                       &renderer->fog_apply_pipeline,
                                       &renderer->sky_filter_pipeline,
                                       &renderer->occlusion_pipeline,
                                       &renderer->occlusion_filter_pipeline,
                                       &renderer->reflection_pipeline,
                                       &renderer->reflection_apply_pipeline,
                                       &renderer->upscale_opacity_pipeline,
                                       &renderer->upscaler_motion_pipeline,
                                       &renderer->upscaler_guides_pipeline,
                                       &renderer->temporal_pipeline,
                                       &renderer->canvas_opacity_pipeline,
                                       &renderer->shadow_pipeline,
                                       &renderer->shadow_cutout_pipeline,
                                       &renderer->shadow_clear_pipeline};
    tb_rhi_pipeline replacements[sizeof(active) / sizeof(active[0])] = {0};
    for (size_t i = 0; i < sizeof(active) / sizeof(active[0]); i++)
    {
        if (active[i]->generation != 0)
        {
            result = tb_rhi_pipeline_create_from_library(
                renderer->device, *active[i], destination->device, destination->shader_library,
                &replacements[i], error);
            if (result != TB_RHI_OK)
            {
                goto done;
            }
        }
    }
    result = tb_rhi_wait_idle(renderer->device);
    if (result != TB_RHI_OK)
    {
        result =
            tb_renderer_fail(error, result, "Could not drain the current device before switching");
        goto done;
    }

    /* An upscaler goes with its device, and before the chain it may stand
     * in front of. */
    tb_renderer_upscaler_stop(renderer);
    tb_renderer_latency_stop(renderer);
    tb_renderer_hdr_stop(renderer);
    tb_renderer_brightness_stop(renderer);
    /* Flip-model swap chains require exclusive ownership of their window.
     * Keep the old device, scene and graph alive until its successor attaches. */
    tb_rhi_swap_chain_destroy(renderer->chain);
    renderer->chain = NULL;
    tb_renderer_generation_stop(renderer);
    renderer->generation.most = 0;
    result = attach_chain(destination, attach, error);
    if (result != TB_RHI_OK)
    {
        tb_rhi_error rollback = TB_RHI_ERROR_INIT;
        if (tb_renderer_open_chain(renderer, &rollback) != TB_RHI_OK)
        {
            tb_rhi_error original = TB_RHI_ERROR_INIT;
            if (error != NULL)
            {
                original = *error;
            }
            result = tb_renderer_fail(error, rollback.result,
                                      "Destination: %s; restoring the previous window: %s",
                                      original.message, rollback.message);
        }
        goto done;
    }

    tb_render_graph_destroy(renderer->graph);
    tb_rhi_device_destroy(renderer->device);
    tb_dxc_close(renderer->dxc);
    tb_d3dcompiler_close(renderer->d3dcompiler);
    tb_shader_library_close(renderer->shader_library);
    renderer->device = destination->device;
    renderer->chain = destination->chain;
    renderer->info = destination->info;
    renderer->dxc = destination->dxc;
    renderer->d3dcompiler = destination->d3dcompiler;
    renderer->shader_library = destination->shader_library;
    renderer->skin_pipeline = destination->skin_pipeline;
    renderer->mip_pipeline = destination->mip_pipeline;
    memcpy(renderer->skin_unavailable, destination->skin_unavailable,
           sizeof(renderer->skin_unavailable));
    renderer->graph = tb_render_graph_create(renderer->device);
    renderer->width = destination->width;
    renderer->height = destination->height;
    renderer->capabilities = tb_renderer_capabilities_for(&renderer->info, renderer->profile_asked);
    tb_renderer_update_viewport(renderer);
    for (size_t i = 0; i < sizeof(active) / sizeof(active[0]); i++)
    {
        *active[i] = replacements[i];
    }
    for (size_t i = 0; i < TB_RENDERER_FRAMES; i++)
    {
        renderer->frames[i].submission = 0;
    }
    renderer->capture = (tb_rhi_buffer){0};
    memset(renderer->skinned_vertices, 0, sizeof(renderer->skinned_vertices));
    memset(renderer->skinned_capacity, 0, sizeof(renderer->skinned_capacity));
    memset(renderer->skinned_state, 0, sizeof(renderer->skinned_state));
    tb_renderer_motion_forget(renderer);
    tb_renderer_sky_light_forget(renderer, false);
    tb_renderer_exposure_forget(renderer, false);
    tb_renderer_fog_forget(renderer, false);
    tb_renderer_light_shadows_forget(renderer, false);
    memset(renderer->history, 0, sizeof(renderer->history));
    memset(renderer->history_surface, 0, sizeof(renderer->history_surface));
    renderer->history_width = 0;
    renderer->history_height = 0;
    renderer->history_valid = false;
    renderer->jitter_frame = 0;
    renderer->glyph_texture_written = false;
    tb_free(destination);
    return TB_RHI_OK;
done:
    tb_rhi_device_destroy(destination->device);
    tb_dxc_close(destination->dxc);
    tb_d3dcompiler_close(destination->d3dcompiler);
    tb_shader_library_close(destination->shader_library);
    tb_free(destination);
    return result;
}

tb_rhi_result tb_renderer_recover_device(tb_renderer *renderer, tb_rhi_error *error)
{
    TB_ASSERT(renderer != NULL && !renderer->in_frame);
    if ((renderer->info.features & TB_RHI_FEATURE_DEVICE_RECOVERY) == 0)
    {
        return tb_renderer_fail(error, TB_RHI_UNAVAILABLE,
                                "Renderer device recovery is unavailable");
    }
    if (tb_rhi_wait(renderer->device, 0) != TB_RHI_DEVICE_LOST)
    {
        return tb_renderer_fail(error, TB_RHI_SYSTEM_ERROR,
                                "Renderer recovery requires a reported device loss");
    }
    tb_renderer_upscaler_stop(renderer);
    tb_renderer_latency_stop(renderer);
    tb_renderer_rays_forget(renderer);
    tb_rhi_swap_chain_destroy(renderer->chain);
    renderer->chain = NULL;
    tb_renderer_generation_stop(renderer);
    renderer->generation.most = 0;
    tb_render_graph_discard_pool(renderer->graph);
    tb_rhi_buffer_destroy(renderer->device, renderer->capture);
    renderer->capture = (tb_rhi_buffer){0};
    tb_rhi_result result = tb_rhi_device_recover(renderer->device, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    result = tb_renderer_open_chain(renderer, error);
    if (result == TB_RHI_OK)
    {
        result = upload_scene(
            renderer, (tb_renderer_upload_target){renderer->device, renderer->mip_pipeline}, error);
    }
    if (result != TB_RHI_OK)
    {
        tb_rhi_device_report_loss(renderer->device);
        return result;
    }
    renderer->skinned_state[0] = TB_RHI_STATE_COMMON;
    renderer->skinned_state[1] = TB_RHI_STATE_COMMON;
    tb_renderer_sky_light_forget(renderer, true);
    tb_renderer_exposure_forget(renderer, true);
    tb_renderer_fog_forget(renderer, true);
    tb_renderer_light_shadows_forget(renderer, true);
    tb_renderer_motion_forget(renderer);
    renderer->history_valid = false;
    renderer->history_state[0] = TB_RHI_STATE_COMMON;
    renderer->history_state[1] = TB_RHI_STATE_COMMON;
    renderer->jitter_frame = 0;
    renderer->glyph_texture_written = false;
    return TB_RHI_OK;
}

tb_rhi_result tb_renderer_create(const tb_renderer_options *options, tb_renderer **made,
                                 tb_rhi_error *error)
{
    tb_renderer *renderer = NULL;
    tb_rhi_device_options device = {0};
    tb_rhi_result result = TB_RHI_OK;

    TB_ASSERT(options != NULL && options->window != NULL && made != NULL);
    const bool anisotropy_offered =
        options->anisotropy == 0 || tb_renderer_anisotropy_offered(options->anisotropy);
    TB_ASSERT_MSG(anisotropy_offered, "an anisotropy of 1, 2, 4, 8 or 16");
    (void)anisotropy_offered;
    *made = NULL;
    renderer = tb_calloc(1, sizeof(*renderer));
    tb_list_init(&renderer->sources);
    renderer->window = options->window;
    renderer->log = options->log;
    renderer->vsync = options->vsync;
    device = options->device;
    device.log = device.log != NULL ? device.log : options->log;
    result = tb_rhi_device_create_for_window(options->window, &device, &renderer->device, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    tb_rhi_device_info_of(renderer->device, &renderer->info);
    renderer->deferred = (renderer->info.features & TB_RHI_FEATURE_HEAP_INDICES) != 0;
    renderer->profile_asked = options->profile;
    renderer->capabilities = tb_renderer_capabilities_for(&renderer->info, options->profile);
    renderer->quality_asked = (tb_renderer_quality)TB_RENDERER_QUALITY_INIT;
    renderer->viewport_policy = (tb_viewport_policy)TB_VIEWPORT_POLICY_LOGICAL;
    tb_renderer_report_profile(renderer);
    result = tb_renderer_shader_sources(renderer, options, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_open_chain(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_pipelines(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    for (uint32_t slot = 0; slot < TB_RENDERER_FRAMES; slot++)
    {
        result = tb_rhi_buffer_create(renderer->device,
                                      &(tb_rhi_buffer_desc){.size = TB_RENDERER_UPLOAD_BYTES,
                                                            .usage = TB_RHI_BUFFER_CONSTANT |
                                                                     TB_RHI_BUFFER_VERTEX |
                                                                     TB_RHI_BUFFER_SHADER_READ,
                                                            .memory = TB_RHI_MEMORY_UPLOAD,
                                                            .name = "frame uploads"},
                                      &renderer->frames[slot].upload, error);
        if (result != TB_RHI_OK)
        {
            goto failed;
        }
    }
    result = tb_renderer_canvas_create(renderer, options->glyph_atlas_size, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_materials_create(renderer, options->anisotropy, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_transparent_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_sky_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_skinning_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_lighting_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_exposure_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_bloom_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_reach_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_lens_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_motion_blur_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_decals_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_particles_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_fog_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_sky_light_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_reflection_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_occlusion_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_temporal_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_upscaler_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    result = tb_renderer_upscale_create(renderer, error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    renderer->quality =
        tb_renderer_quality_within(&renderer->quality_asked, &renderer->capabilities);
    tb_render_size_of(renderer->scene_rect.width, renderer->scene_rect.height,
                      renderer->quality.render_scale, renderer->info.max_texture_size,
                      &renderer->render_width, &renderer->render_height);
    renderer->graph = tb_render_graph_create(renderer->device);
    *made = renderer;
    return TB_RHI_OK;

failed:
    tb_renderer_destroy(renderer);
    return result;
}

void tb_renderer_destroy(tb_renderer *renderer)
{
    if (renderer == NULL)
    {
        return;
    }
    if (renderer->device != NULL)
    {
        (void)tb_rhi_wait_idle(renderer->device);
        tb_renderer_upscaler_destroy(renderer);
        tb_renderer_latency_stop(renderer);
        tb_render_graph_destroy(renderer->graph);
        tb_renderer_upscale_destroy(renderer);
        tb_renderer_temporal_destroy(renderer);
        tb_renderer_occlusion_destroy(renderer);
        tb_renderer_reflection_destroy(renderer);
        tb_renderer_sky_light_destroy(renderer);
        tb_renderer_exposure_destroy(renderer);
        tb_renderer_bloom_destroy(renderer);
        tb_renderer_reach_destroy(renderer);
        tb_renderer_lens_destroy(renderer);
        tb_renderer_motion_blur_destroy(renderer);
        tb_renderer_fog_destroy(renderer);
        tb_renderer_particles_destroy(renderer);
        tb_renderer_decals_destroy(renderer);
        tb_renderer_lighting_destroy(renderer);
        tb_renderer_shadows_destroy(renderer);
        tb_renderer_rays_destroy(renderer);
        tb_renderer_skinning_destroy(renderer);
        tb_renderer_motion_destroy(renderer);
        tb_renderer_sky_destroy(renderer);
        tb_renderer_transparent_destroy(renderer);
        tb_renderer_materials_destroy(renderer);
        tb_renderer_canvas_destroy(renderer);
        for (uint32_t slot = 0; slot < TB_RENDERER_FRAMES; slot++)
        {
            tb_rhi_buffer_destroy(renderer->device, renderer->frames[slot].upload);
        }
        tb_rhi_buffer_destroy(renderer->device, renderer->capture);
        tb_renderer_hdr_stop(renderer);
        tb_renderer_brightness_stop(renderer);
        tb_renderer_output_pipelines_destroy(renderer, &renderer->output);
        tb_rhi_pipeline_destroy(renderer->device, renderer->mesh_pipeline);
        tb_rhi_pipeline_destroy(renderer->device, renderer->line_pipeline);
        tb_rhi_pipeline_destroy(renderer->device, renderer->line_top_pipeline);
    }
    tb_rhi_swap_chain_destroy(renderer->chain);
    renderer->chain = NULL;
    tb_renderer_generation_stop(renderer);
    tb_rhi_device_destroy(renderer->device);
    tb_dxc_close(renderer->dxc);
    tb_d3dcompiler_close(renderer->d3dcompiler);
    tb_shader_library_close(renderer->shader_library);
    tb_free(renderer->draws);
    tb_renderer_batches_destroy(renderer);
    tb_free(renderer->customs);
    tb_free(renderer->lines[0].vertices);
    tb_free(renderer->lines[1].vertices);
    tb_free(renderer->captured);
    tb_free(renderer->lights);
    tb_free(renderer->packed_lights);
    tb_free(renderer->light_masks);
    tb_free(renderer);
}

tb_rhi_device *tb_renderer_device(tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    return renderer->device;
}

const tb_render_graph *tb_renderer_graph(const tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    return renderer->graph;
}

void tb_renderer_size(const tb_renderer *renderer, uint32_t *width, uint32_t *height)
{
    TB_ASSERT(renderer != NULL && width != NULL && height != NULL);
    *width = renderer->width;
    *height = renderer->height;
}

void tb_renderer_set_vsync(tb_renderer *renderer, bool vsync)
{
    TB_ASSERT(renderer != NULL);
    renderer->vsync_wanted = vsync;
    renderer->vsync_changed = vsync != renderer->vsync;
}

/* ---------------------------------------------------------------------------
 * The viewport.
 * ------------------------------------------------------------------------- */

void tb_renderer_update_viewport(tb_renderer *renderer)
{
    tb_window_state state = {0};

    tb_window_state_of(renderer->window, &state);
    renderer->viewport =
        tb_viewport_compute(&renderer->viewport_policy,
                            &(tb_viewport_frame){.width = renderer->width,
                                                 .height = renderer->height,
                                                 .display_scale = (float)state.content_scale,
                                                 .aspect_ratio = renderer->aspect_ratio});
    renderer->viewport.target_width =
        renderer->viewport.target_width < renderer->info.max_texture_size
            ? renderer->viewport.target_width
            : renderer->info.max_texture_size;
    renderer->viewport.target_height =
        renderer->viewport.target_height < renderer->info.max_texture_size
            ? renderer->viewport.target_height
            : renderer->info.max_texture_size;
    if (!renderer->deferred)
    {
        /* coverage-off: only a device without bindless resources draws this way,
         * and no backend that tests run on lacks them */
        /* The upscale reads its target by bindless index, as the canvas
         * reads its quads: without, the viewport has no target. */
        renderer->viewport.target_width = 0;
        renderer->viewport.target_height = 0;
        /* coverage-on */
    }
    renderer->scene_rect =
        (tb_rhi_rect){(int32_t)renderer->viewport.x, (int32_t)renderer->viewport.y,
                      renderer->viewport.width, renderer->viewport.height};
    if (renderer->viewport.target_width > 0)
    {
        renderer->scene_rect =
            (tb_rhi_rect){0, 0, renderer->viewport.target_width, renderer->viewport.target_height};
    }
}

void tb_renderer_set_camera_rect(tb_renderer *renderer, float x, float y, float width, float height)
{
    const bool sized = width > 0.0f && height > 0.0f;

    TB_ASSERT(renderer != NULL);
    renderer->camera_rect[0] = sized ? x : 0.0f;
    renderer->camera_rect[1] = sized ? y : 0.0f;
    renderer->camera_rect[2] = sized ? width : 0.0f;
    renderer->camera_rect[3] = sized ? height : 0.0f;
}

tb_camera_rect tb_renderer_camera_rect(const tb_renderer *renderer)
{
    const tb_vec2 size = renderer->viewport.size;
    const float *const rect = renderer->camera_rect;

    if (!(rect[2] > 0.0f) || !(rect[3] > 0.0f) || !(size.x > 0.0f) || !(size.y > 0.0f))
    {
        return (tb_camera_rect){0.0f, 0.0f, 1.0f, 1.0f};
    }
    return (tb_camera_rect){rect[0] / size.x, rect[1] / size.y, rect[2] / size.x, rect[3] / size.y};
}

float tb_renderer_camera_aspect(const tb_renderer *renderer)
{
    const tb_viewport *const viewport = &renderer->viewport;
    const float *const rect = renderer->camera_rect;
    const float across = rect[2] * viewport->scale.x;
    const float down = rect[3] * viewport->scale.y;

    return across > 0.0f && down > 0.0f ? across / down : 0.0f;
}

tb_mat4 tb_renderer_projection(const tb_renderer *renderer)
{
    const tb_viewport *const viewport = &renderer->viewport;
    const float aspect = tb_renderer_camera_aspect(renderer);

    if (aspect > 0.0f)
    {
        /* A picture in a rectangle keeps the camera's vertical extent: its
         * shape is the panel's, not the design's. */
        return tb_camera_projection_in(&renderer->camera, aspect, 0.0f,
                                       tb_renderer_camera_rect(renderer));
    }
    return tb_camera_projection_fit(&renderer->camera, tb_viewport_aspect_of(viewport),
                                    tb_viewport_design_aspect(viewport));
}

void tb_renderer_set_viewport_policy(tb_renderer *renderer, const tb_viewport_policy *policy,
                                     float aspect_ratio)
{
    TB_ASSERT(renderer != NULL && policy != NULL);
    renderer->viewport_policy = *policy;
    renderer->aspect_ratio = aspect_ratio;
    if (policy->render_mode == TB_VIEWPORT_RENDER_VIEWPORT && !renderer->deferred &&
        !renderer->viewport_mode_said && renderer->log != NULL)
    {
        /* coverage-off: only a device without bindless resources draws this way,
         * and no backend that tests run on lacks them */
        (void)tb_log_info(renderer->log,
                          "the viewport render mode needs bindless resources, which %s has "
                          "not; drawing the canvas mode",
                          renderer->info.adapter);
        renderer->viewport_mode_said = true;
        /* coverage-on */
    }
    tb_renderer_update_viewport(renderer);
}

void tb_renderer_viewport_policy(const tb_renderer *renderer, tb_viewport_policy *policy)
{
    TB_ASSERT(renderer != NULL && policy != NULL);
    *policy = renderer->viewport_policy;
}

tb_viewport tb_renderer_viewport(const tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    return renderer->viewport;
}

void tb_renderer_cmd_viewport(const tb_renderer *renderer, tb_rhi_command_list *list)
{
    const tb_rhi_rect rect = renderer->scene_rect;

    tb_rhi_cmd_viewport(list, (float)rect.x, (float)rect.y, (float)rect.width, (float)rect.height,
                        0.0f, 1.0f);
    tb_rhi_cmd_scissor(list, rect);
}

/* ---------------------------------------------------------------------------
 * Frames.
 * ------------------------------------------------------------------------- */

/* Follow the window's size, and vsync as asked. */
static bool tb_renderer_follow_window(tb_renderer *renderer)
{
    tb_window_state state = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    tb_window_state_of(renderer->window, &state);
    if (state.minimized || state.pixel_width == 0 || state.pixel_height == 0)
    {
        tb_renderer_generation_unsteady(renderer);
        return false;
    }
    if (!tb_renderer_hdr_prepare(renderer))
    {
        return false;
    }
    if (renderer->chain == NULL)
    {
        if (tb_renderer_open_chain(renderer, &error) != TB_RHI_OK)
        {
            tb_renderer_generation_chain_failed(renderer, error.message);
            return false;
        }
        return true;
    }
    if (state.pixel_width == renderer->width && state.pixel_height == renderer->height &&
        !renderer->vsync_changed)
    {
        return true;
    }
    renderer->vsync = renderer->vsync_changed ? renderer->vsync_wanted : renderer->vsync;
    renderer->vsync_changed = false;
    tb_renderer_generation_unsteady(renderer);
    if (tb_rhi_swap_chain_resize(renderer->chain, state.pixel_width, state.pixel_height,
                                 renderer->vsync, &error) != TB_RHI_OK)
    {
        if (renderer->log != NULL)
        {
            (void)tb_log_error(renderer->log, "%s", error.message);
        }
        return false;
    }
    renderer->width = state.pixel_width;
    renderer->height = state.pixel_height;
    return true;
}

/* sRGB's decoding of one channel, as the display reads the swap chain. */
static double tb_renderer_srgb_decode(double encoded)
{
    if (encoded <= 0.04045)
    {
        return encoded / 12.92;
    }
    return pow((encoded + 0.055) / 1.055, 2.4);
}

/* The inverse of Tonemap.hlsl's FilmicACES on one channel: the x for which
 * Narkowicz's fit, x (2.51 x + 0.03) / (x (2.43 x + 0.59) + 0.14), of
 * 0.6 x is `shown`, the root of (2.43 y - 2.51) x^2 + (0.59 y - 0.03) x +
 * 0.14 y = 0 that is not negative. Its leading coefficient is negative for
 * every shown value up to 1, so the root is the one below. */
static double tb_renderer_inverse_aces(double shown)
{
    const double a = 2.43 * shown - 2.51;
    const double b = 0.59 * shown - 0.03;
    const double c = 0.14 * shown;
    const double discriminant = b * b - 4.0 * a * c;
    const double scaled = (b + sqrt(discriminant)) / (-2.0 * a);

    return scaled / 0.6;
}

/* The scene's value of one channel that the output transform shows as
 * `display`, an sRGB-encoded value clamped to 0 to 1, under an exposure. */
static float tb_renderer_display_channel(float display, float exposure)
{
    double encoded = (double)display;

    if (encoded < 0.0)
    {
        encoded = 0.0;
    }
    if (encoded > 1.0)
    {
        encoded = 1.0;
    }
    const double shown = tb_renderer_srgb_decode(encoded);

    return (float)(tb_renderer_inverse_aces(shown) / (double)exposure);
}

tb_vec4 tb_renderer_display_clear(const tb_renderer *renderer, tb_vec4 display)
{
    TB_ASSERT(renderer != NULL);
    /* coverage-off: only a device without bindless resources clears its
     * output directly, and no backend that tests run on lacks them */
    if (!renderer->deferred)
    {
        return display;
    }
    /* coverage-on */
    const float exposure = tb_renderer_exposure_scale(renderer);
    return (tb_vec4){tb_renderer_display_channel(display.x, exposure),
                     tb_renderer_display_channel(display.y, exposure),
                     tb_renderer_display_channel(display.z, exposure), display.w};
}

bool tb_renderer_begin_frame(tb_renderer *renderer, const tb_camera *camera, tb_vec4 clear)
{
    tb_renderer_frame *frame = NULL;

    TB_ASSERT(renderer != NULL && camera != NULL);
    TB_ASSERT_MSG(!renderer->in_frame, "a frame begun inside a frame");
    tb_renderer_generation_prepare(renderer);
    if (!tb_renderer_follow_window(renderer))
    {
        return false;
    }
    renderer->slot = (renderer->slot + 1) % TB_RENDERER_FRAMES;
    frame = &renderer->frames[renderer->slot];
    /* This slot's uploads were read by the frame two before; wait for it. */
    if (tb_renderer_latency_follow_gpu(renderer, renderer->slot) != TB_RHI_OK)
    {
        return false;
    }
    tb_renderer_latency_begin_frame(renderer);
    frame->used = 0;
    tb_renderer_motion_begin_frame(renderer);
    tb_renderer_skinning_begin_frame(renderer);
    renderer->camera = *camera;
    renderer->clear = clear;
    tb_renderer_update_viewport(renderer);
    tb_renderer_quality_begin_frame(renderer);
    tb_renderer_materials_begin_frame(renderer);
    renderer->draw_count = 0;
    renderer->transparent_count = 0;
    renderer->transmissive_count = 0;
    renderer->glossy_count = 0;
    renderer->custom_count = 0;
    tb_renderer_particles_begin_frame(renderer);
    renderer->decals.count = 0;
    tb_canvas_batch_begin(&renderer->canvas, renderer->width, renderer->height,
                          renderer->viewport.target_width, renderer->viewport.target_height);
    tb_renderer_text_begin_frame(renderer);
    tb_mutex_lock(&renderer->lines_lock);
    renderer->lines[0].count = 0;
    renderer->lines[1].count = 0;
    tb_mutex_unlock(&renderer->lines_lock);
    renderer->in_frame = true;
    return true;
}

uint64_t tb_renderer_upload_room(const tb_renderer *renderer, uint64_t alignment)
{
    const tb_renderer_frame *const frame = &renderer->frames[renderer->slot];
    const uint64_t offset = (frame->used + alignment - 1) / alignment * alignment;

    return offset >= TB_RENDERER_UPLOAD_BYTES ? 0 : TB_RENDERER_UPLOAD_BYTES - offset;
}

uint64_t tb_renderer_upload(tb_renderer *renderer, const void *data, size_t size,
                            uint64_t alignment)
{
    const uint64_t offset = tb_renderer_upload_reserve(renderer, size, alignment);

    if (offset != UINT64_MAX)
    {
        tb_rhi_buffer_write(renderer->device, renderer->frames[renderer->slot].upload, offset, data,
                            size);
    }
    return offset;
}

uint64_t tb_renderer_upload_reserve(tb_renderer *renderer, size_t size, uint64_t alignment)
{
    tb_renderer_frame *const frame = &renderer->frames[renderer->slot];
    const uint64_t offset = (frame->used + alignment - 1) / alignment * alignment;

    if (offset > TB_RENDERER_UPLOAD_BYTES || size > TB_RENDERER_UPLOAD_BYTES - offset)
    {
        return UINT64_MAX;
    }
    frame->used = offset + size;
    return offset;
}

void tb_renderer_draw_mesh(tb_renderer *renderer, const tb_mesh *mesh, tb_mat4 transform,
                           tb_vec4 color)
{
    tb_renderer_draw_mesh_shaded(renderer, mesh, transform, color, TB_MESH_LIT);
}

void tb_renderer_add_draw(tb_renderer *renderer, const tb_renderer_draw *draw)
{
    TB_ASSERT(renderer != NULL && draw != NULL && draw->mesh != NULL);
    TB_ASSERT_MSG(renderer->in_frame, "a mesh drawn outside a frame");
    if (renderer->draw_count == renderer->draw_capacity)
    {
        renderer->draw_capacity = renderer->draw_capacity == 0 ? 256 : renderer->draw_capacity * 2;
        renderer->draws =
            tb_realloc_array(renderer->draws, renderer->draw_capacity, sizeof(*renderer->draws));
    }
    renderer->draws[renderer->draw_count] = *draw;
    if (!draw->skinned)
    {
        renderer->draws[renderer->draw_count].bounds = tb_sphere_transformed(
            &draw->transform, (tb_shadow_sphere){.center = draw->mesh->bound_center,
                                                 .radius = draw->mesh->bound_radius});
    }
    tb_renderer_motion_follow(renderer, &renderer->draws[renderer->draw_count]);
    renderer->draw_count++;
    renderer->transparent_count += tb_material_is_transparent(draw->material) ? 1u : 0u;
    renderer->transmissive_count += tb_material_is_transmissive(draw->material) ? 1u : 0u;
    renderer->glossy_count += tb_material_is_glossy(draw->material) ? 1u : 0u;
}

void tb_renderer_draw_mesh_shaded(tb_renderer *renderer, const tb_mesh *mesh, tb_mat4 transform,
                                  tb_vec4 color, tb_mesh_shading shading)
{
    TB_ASSERT(renderer != NULL && mesh != NULL);
    tb_renderer_add_draw(
        renderer, &(tb_renderer_draw){
                      .mesh = mesh, .transform = transform, .color = color, .shading = shading});
}

void tb_renderer_draw_custom(tb_renderer *renderer, tb_renderer_draw_function *draw, void *context)
{
    TB_ASSERT(renderer != NULL && draw != NULL);
    TB_ASSERT_MSG(renderer->in_frame, "a custom draw outside a frame");
    if (renderer->custom_count == renderer->custom_capacity)
    {
        renderer->custom_capacity =
            renderer->custom_capacity == 0 ? 16 : renderer->custom_capacity * 2;
        renderer->customs = tb_realloc_array(renderer->customs, renderer->custom_capacity,
                                             sizeof(*renderer->customs));
    }
    renderer->customs[renderer->custom_count] = (tb_renderer_custom){draw, context};
    renderer->custom_count++;
}

void tb_renderer_target_formats(const tb_renderer *renderer, tb_rhi_format *color,
                                tb_rhi_format *depth)
{
    TB_ASSERT(renderer != NULL && color != NULL && depth != NULL);
    *color = renderer->deferred ? TB_RENDERER_SCENE_FORMAT : TB_RENDERER_COLOR_FORMAT;
    *depth = TB_RENDERER_DEPTH_FORMAT;
}

/* The constants of the frame's draws, and its lines, into its uploads, and
 * the graph's resources its passes share. */
typedef struct tb_renderer_recording
{
    tb_renderer *renderer;
    tb_mat4 view;
    tb_mat4 projection;      /* jittered, as the scene is drawn */
    tb_mat4 clip;            /* `projection * view` */
    tb_mat4 unjittered_clip; /* what the lines and temporal anti-aliasing see through */
    uint64_t sky;            /* the sky's constants in the frame's uploads; UINT64_MAX for none */
    tb_temporal_recording temporal; /* its constants are UINT64_MAX without it */
    uint64_t lighting;              /* the lighting pass's; UINT64_MAX when they did not fit */
    uint64_t lines_offset[2];
    tb_batch_view seen;             /* the draws the camera sees */
    tb_skinning_recording skinning; /* the frame's skinned vertices, and the last's */
    uint64_t cpu_previous;          /* where the last frame's skinned on the CPU are in the
                                       uploads; UINT64_MAX for none */
    tb_shadow_recording shadows;
    tb_light_shadow_recording light_shadows;
    tb_ray_recording rays;
    tb_decal_recording decals;
    tb_occlusion_recording occlusion;
    tb_reflection_recording reflection;
    tb_exposure_recording exposure;
    tb_lens_recording lens;
    tb_motion_blur_recording motion_blur;
    tb_bloom_recording bloom;
    tb_render_graph_texture pictured; /* what the output transform shows */
    tb_fog_recording fog;
    tb_render_graph_texture gbuffer[TB_RENDERER_GBUFFER_TARGETS];
    tb_render_graph_texture depth;
    tb_render_graph_texture scene;     /* the scene's light, before tone mapping */
    tb_render_graph_texture settled;   /* it, or what the last frames had of it: what is copied */
    tb_render_graph_texture behind[2]; /* a copy of it, and of depth, for what lets light through */
    tb_upscale_recording upscale;      /* in the viewport render mode */
} tb_renderer_recording;

/* coverage-off: only a device without bindless resources draws this way, and no
 * backend that tests run on lacks them */
/* The draws' constants for the pipeline of a device without bindless
 * resources: each one's color, lit by the frame's default light or flat. */
static void tb_renderer_forward_upload(tb_renderer *renderer, tb_mat4 clip)
{
    const tb_vec3 light = tb_renderer_default_light(renderer).direction;

    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        tb_renderer_draw *const draw = &renderer->draws[index];
        const tb_renderer_draw_constants constants = {
            .clip = tb_mat4_mul(clip, draw->transform),
            .model = draw->transform,
            .color = draw->color,
            .light = {light.x, light.y, light.z, draw->shading == TB_MESH_LIT ? 1.0f : 0.0f}};
        draw->constants =
            tb_renderer_upload(renderer, &constants, sizeof(constants), TB_RENDERER_DRAW_BYTES);
    }
}

/* coverage-on */

/* What the camera sees of the frame's draws, and the constants of each batch of them. */
static void tb_renderer_upload_draws(tb_renderer *renderer, const tb_renderer_view *view,
                                     tb_batch_view *seen)
{
    const tb_frustum frustum = tb_frustum_from_matrix(view->clip);

    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        renderer->draws[index].constants = UINT64_MAX;
    }
    tb_renderer_choose_levels(renderer);
    tb_renderer_batches_prepare(renderer);
    *seen = tb_renderer_batches_see(renderer, tb_batch_seen_through, &frustum);
    for (size_t index = 0; index < seen->run_count; index++)
    {
        const tb_batch_run *const run = tb_renderer_batch_run(renderer, seen, index);
        tb_renderer_draw *const draw = &renderer->draws[run->draw];
        draw->constants = tb_renderer_material_upload(renderer, draw, view,
                                                      seen->list + run->first * sizeof(uint32_t));
    }
}

static void tb_renderer_upload_frame(tb_renderer *renderer, tb_renderer_recording *recording)
{
    const tb_mat4 projection = tb_renderer_projection(renderer);
    tb_renderer_view seen = {0};
    tb_vec2 jitter = {0};

    if (renderer->quality.temporal_aa)
    {
        jitter = tb_temporal_jitter(renderer->jitter_frame, tb_renderer_jitter_samples(renderer));
        renderer->jitter_frame++;
    }
    recording->renderer = renderer;
    recording->view = tb_camera_view(&renderer->camera);
    recording->unjittered_clip = tb_mat4_mul(projection, recording->view);
    recording->projection =
        tb_temporal_jittered(projection, jitter, renderer->render_width, renderer->render_height);
    recording->clip = tb_mat4_mul(recording->projection, recording->view);
    recording->lighting = UINT64_MAX;
    recording->temporal.constants = UINT64_MAX;
    if (renderer->deferred)
    {
        tb_renderer_temporal_upload(renderer, jitter, recording->unjittered_clip,
                                    &recording->temporal);
    }
    tb_renderer_skinning_upload(renderer, &recording->shadows.skinned.on_cpu,
                                &recording->cpu_previous);
    seen.clip = recording->clip;
    seen.previous_clip =
        renderer->previous_clip_known ? renderer->previous_clip : recording->unjittered_clip;
    seen.jitter = (tb_vec2){2.0f * jitter.x / (float)renderer->render_width,
                            -2.0f * jitter.y / (float)renderer->render_height};
    if (renderer->deferred)
    {
        tb_renderer_upload_draws(renderer, &seen, &recording->seen);
    }
    else
    {
        tb_renderer_forward_upload(renderer, recording->clip);
    }
    tb_renderer_decals_upload(renderer, recording->projection, recording->clip);
    tb_renderer_particles_upload(renderer, &seen);
    tb_renderer_sky_light_prepare(renderer);
    recording->sky = tb_renderer_sky_upload(renderer);
    if (renderer->deferred)
    {
        tb_renderer_rays_prepare(renderer, jitter, recording->shadows.skinned.on_cpu,
                                 &recording->rays);
        tb_renderer_shadows_prepare(renderer, &recording->shadows);
        tb_renderer_light_shadows_prepare(renderer, &recording->light_shadows);
        recording->lighting = tb_renderer_lighting_upload(
            renderer, recording->clip, &recording->shadows, &recording->light_shadows);
        recording->rays.lighting = recording->lighting;
    }
    tb_mutex_lock(&renderer->lines_lock);
    for (int layer = 0; layer < 2; layer++)
    {
        recording->lines_offset[layer] =
            renderer->lines[layer].count == 0
                ? UINT64_MAX
                : tb_renderer_upload(renderer, renderer->lines[layer].vertices,
                                     renderer->lines[layer].count * sizeof(tb_renderer_line_vertex),
                                     16);
    }
    tb_mutex_unlock(&renderer->lines_lock);
}

/* Draw a layer of lines: 0 tested against depth, 1 on top. In the raster
 * lighting mode, depth is the scene's, read by the shader. */
static void tb_renderer_record_lines(tb_renderer_recording *recording,
                                     const tb_render_graph_pass_context *pass, int layer)
{
    tb_renderer *const renderer = recording->renderer;
    const tb_renderer_frame *const frame = &renderer->frames[renderer->slot];
    tb_renderer_line_constants constants = {
        .clip = recording->unjittered_clip,
        .scale = {(float)renderer->render_width / (float)renderer->scene_rect.width,
                  (float)renderer->render_height / (float)renderer->scene_rect.height},
        .origin = {(float)renderer->scene_rect.x, (float)renderer->scene_rect.y}};
    tb_rhi_pipeline pipeline = renderer->line_pipeline;

    if (recording->lines_offset[layer] == UINT64_MAX)
    {
        return;
    }
    if (renderer->deferred)
    {
        pipeline = tb_renderer_output(renderer)->lines;
        constants.test = layer == 0 ? 1u : 0u;
        constants.depth = tb_rhi_texture_index(
            renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->depth));
    }
    else if (layer == 1)
    {
        pipeline = renderer->line_top_pipeline;
    }
    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_vertex_buffer(pass->list, 0, frame->upload, recording->lines_offset[layer]);
    tb_rhi_cmd_draw(pass->list, (uint32_t)renderer->lines[layer].count, 1, 0, 0);
}

/* Bind the vertices of a draw and, for the G-buffer, those of its object in
 * the last frame: whether they are there. */
static bool tb_renderer_bind_vertices(const tb_renderer_recording *recording,
                                      const tb_render_graph_pass_context *pass,
                                      const tb_renderer_draw *draw)
{
    const tb_renderer *const renderer = recording->renderer;
    tb_rhi_buffer vertices = {0};
    tb_rhi_buffer previous = {0};
    uint64_t offset = 0;
    uint64_t previous_offset = 0;

    if (!tb_renderer_draw_vertices(renderer, pass->graph, &recording->shadows.skinned, draw,
                                   &vertices, &offset))
    {
        return false; /* the frame's uploads ran out */
    }
    previous = vertices;
    previous_offset = offset;
    if (draw->previous_skinned && draw->skinned_on_cpu && recording->cpu_previous != UINT64_MAX)
    {
        previous_offset = recording->cpu_previous + draw->previous_offset;
    }
    else if (draw->previous_skinned && !draw->skinned_on_cpu &&
             recording->skinning.previous.id != 0)
    {
        previous = tb_render_graph_rhi_buffer(pass->graph, recording->skinning.previous);
        previous_offset = draw->previous_offset;
    }
    tb_rhi_cmd_vertex_buffer(pass->list, 0, vertices, offset);
    if (renderer->deferred)
    {
        tb_rhi_cmd_vertex_buffer(pass->list, 1, previous, previous_offset);
    }
    return true;
}

/* Say that a pass reads the frame's skinned vertices, and the last's. */
static void tb_renderer_access_skinned(const tb_renderer_recording *recording,
                                       tb_render_graph_pass *pass)
{
    if (recording->skinning.vertices.id != 0)
    {
        pass->accesses[pass->access_count] = (tb_render_graph_access){
            .buffer = recording->skinning.vertices, .state = TB_RHI_STATE_GEOMETRY};
        pass->access_count++;
    }
    if (recording->skinning.previous.id != 0)
    {
        pass->accesses[pass->access_count] = (tb_render_graph_access){
            .buffer = recording->skinning.previous, .state = TB_RHI_STATE_GEOMETRY};
        pass->access_count++;
    }
}

/* The shadow maps the frame draws, which a pass that lights surfaces reads. */
static void tb_renderer_access_shadows(const tb_renderer_recording *recording,
                                       tb_render_graph_pass *pass)
{
    const tb_render_graph_texture maps[2] = {recording->shadows.map,
                                             recording->light_shadows.atlas};

    for (size_t index = 0; index < 2; index++)
    {
        if (maps[index].id != 0)
        {
            pass->accesses[pass->access_count] =
                (tb_render_graph_access){.texture = maps[index], .state = TB_RHI_STATE_SHADER_READ};
            pass->access_count++;
        }
    }
}

/* Draw the meshes that the camera sees and that are solid, a batch at a time, each with the
 * pipeline its material asks for. */
static void tb_renderer_record_batches(tb_renderer_recording *recording,
                                       const tb_render_graph_pass_context *pass)
{
    tb_renderer *const renderer = recording->renderer;
    const tb_rhi_buffer uploads = renderer->frames[renderer->slot].upload;
    tb_rhi_pipeline bound = {0};

    for (size_t index = 0; index < recording->seen.run_count; index++)
    {
        const tb_batch_run *const run = tb_renderer_batch_run(renderer, &recording->seen, index);
        const tb_renderer_draw *const draw = &renderer->draws[run->draw];
        if (draw->constants == UINT64_MAX)
        {
            continue; /* the frame's uploads ran out */
        }
        if (tb_material_is_transparent(draw->material))
        {
            continue; /* the transparent pass's */
        }
        const tb_rhi_pipeline pipeline = tb_renderer_material_pipeline(renderer, draw);
        if (pipeline.index != bound.index || pipeline.generation != bound.generation)
        {
            tb_rhi_cmd_pipeline(pass->list, pipeline);
            bound = pipeline;
        }
        if (!tb_renderer_bind_vertices(recording, pass, draw))
        {
            continue;
        }
        tb_rhi_cmd_constant_buffer(pass->list, 0, uploads, draw->constants);
        tb_rhi_cmd_index_buffer(pass->list, draw->mesh->indices, 0, TB_RHI_FORMAT_R32_UINT);
        const tb_mesh_part part = tb_renderer_draw_part(draw);
        tb_rhi_cmd_draw_indexed(pass->list, part.index_count, run->count, part.first_index, 0, 0);
    }
}

static void tb_renderer_record_customs(tb_renderer_recording *recording,
                                       const tb_render_graph_pass_context *pass)
{
    tb_renderer *const renderer = recording->renderer;

    for (size_t index = 0; index < renderer->custom_count; index++)
    {
        const tb_renderer_draw_context context = {.device = renderer->device,
                                                  .list = pass->list,
                                                  .view = recording->view,
                                                  .projection = recording->projection,
                                                  .clip = recording->clip,
                                                  .width = renderer->render_width,
                                                  .height = renderer->render_height,
                                                  .context = renderer->customs[index].context};
        renderer->customs[index].draw(&context);
    }
}

/* coverage-off: only a device without bindless resources draws this way, and no
 * backend that tests run on lacks them */
/* Draw every mesh with one pipeline, but those whose constants did not fit in the frame's
 * uploads. */
static void tb_renderer_record_draws(tb_renderer_recording *recording,
                                     const tb_render_graph_pass_context *pass)
{
    tb_renderer *const renderer = recording->renderer;

    tb_rhi_cmd_pipeline(pass->list, renderer->mesh_pipeline);
    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        const tb_renderer_draw *const draw = &renderer->draws[index];
        if (draw->constants == UINT64_MAX || !tb_renderer_bind_vertices(recording, pass, draw))
        {
            continue;
        }
        tb_rhi_cmd_constant_buffer(pass->list, 0, renderer->frames[renderer->slot].upload,
                                   draw->constants);
        tb_rhi_cmd_index_buffer(pass->list, draw->mesh->indices, 0, TB_RHI_FORMAT_R32_UINT);
        tb_rhi_cmd_draw_indexed(pass->list, draw->mesh->index_count, 1, 0, 0, 0);
    }
}

/* Without bindless resources: the meshes, the custom draws, and the lines
 * tested against depth, into the swap chain. */
static void tb_renderer_record_scene(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = pass->context;

    tb_renderer_cmd_viewport(recording->renderer, pass->list);
    tb_renderer_record_draws(recording, pass);
    tb_renderer_record_customs(recording, pass);
    tb_renderer_record_lines(recording, pass, 0);
}

static void tb_renderer_record_overlay(const tb_render_graph_pass_context *pass)
{
    const tb_renderer_recording *const recording = pass->context;

    tb_renderer_cmd_viewport(recording->renderer, pass->list);
    tb_renderer_record_lines(pass->context, pass, 1);
}

/* coverage-on */

static void tb_renderer_record_gbuffer(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = pass->context;

    tb_renderer_record_batches(recording, pass);
}

static uint32_t tb_renderer_graph_index(const tb_render_graph_pass_context *pass,
                                        tb_render_graph_texture texture)
{
    const tb_renderer_recording *const recording = pass->context;

    return tb_rhi_texture_index(recording->renderer->device,
                                tb_render_graph_rhi_texture(pass->graph, texture));
}

/* One draw of what is seen through, its far faces or its near ones. */
static void tb_renderer_draw_faces(const tb_render_graph_pass_context *pass,
                                   const tb_renderer_draw *draw, tb_rhi_pipeline pipeline)
{
    const tb_mesh_part part = tb_renderer_draw_part(draw);

    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_draw_indexed(pass->list, part.index_count, 1, part.first_index, 0, 0);
}

/* Whether what is seen through reads the scene behind it: for the light it lets through,
 * for what it reflects, or for how near it is. */
static bool tb_renderer_reads_behind(const tb_renderer *renderer)
{
    return renderer->transmissive_count > 0 || renderer->particles.soft ||
           tb_renderer_seen_through_reflects(renderer);
}

/* What is seen through, the farthest first, and of a surface with two sides
 * the faces turned away before those turned toward the camera. */
static void tb_renderer_record_transparent(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = pass->context;
    tb_renderer *const renderer = recording->renderer;
    const tb_rhi_buffer uploads = renderer->frames[renderer->slot].upload;
    tb_transparent_order *const order =
        tb_calloc(renderer->transparent_count + renderer->particles.group_count, sizeof(*order));
    const size_t count = tb_renderer_transparent_sort(renderer, order);
    tb_transparent_constants shared = {.world_to_clip = recording->clip,
                                       .frame = renderer->jitter_frame % TB_TRANSPARENT_TURNS};
    const bool traced = renderer->rays.effects != 0;
    const tb_rhi_pipeline *const pipelines =
        traced ? renderer->rays.seen_through : renderer->transparent_pipelines;

    if (traced)
    {
        memcpy(shared.scene, recording->rays.scene, sizeof(shared.scene));
        shared.scene[2] = shared.frame;
        shared.cone = recording->rays.cone;
    }
    shared.scene[3] =
        tb_renderer_seen_through_reflects(renderer) ? renderer->quality.seen_through_steps : 0u;
    if (recording->shadows.side != 0)
    {
        shared.shadows = tb_renderer_graph_index(pass, recording->shadows.map);
    }
    if (tb_renderer_reads_behind(renderer))
    {
        shared.light_behind = tb_renderer_graph_index(pass, recording->behind[0]);
        shared.depth_behind = tb_renderer_graph_index(pass, recording->behind[1]);
    }
    if (recording->fog.gathered.id != 0)
    {
        shared.fog_gathered = tb_renderer_graph_index(pass, recording->fog.gathered);
    }
    for (size_t index = 0; index < count; index++)
    {
        if (order[index].draw >= renderer->draw_count)
        {
            tb_renderer_particles_record(renderer, pass->list,
                                         order[index].draw - renderer->draw_count,
                                         recording->lighting, &shared);
            continue;
        }
        const tb_renderer_draw *const draw = &renderer->draws[order[index].draw];
        const bool mirrored = tb_transform_mirrors(&draw->transform);
        const tb_rhi_pipeline toward = pipelines[mirrored ? 1 : 0];
        const tb_rhi_pipeline away = pipelines[mirrored ? 0 : 1];
        if (draw->constants == UINT64_MAX)
        {
            continue; /* the camera does not see it, or the frame's uploads ran out */
        }
        tb_rhi_cmd_pipeline(pass->list, toward);
        if (!tb_renderer_bind_vertices(recording, pass, draw))
        {
            continue;
        }
        tb_rhi_cmd_push_constants(pass->list, &shared, sizeof(shared));
        tb_rhi_cmd_constant_buffer(pass->list, 0, uploads, draw->constants);
        tb_rhi_cmd_constant_buffer(pass->list, 1, uploads, recording->lighting);
        tb_rhi_cmd_index_buffer(pass->list, draw->mesh->indices, 0, TB_RHI_FORMAT_R32_UINT);
        if (tb_material_is_double_sided(draw->material))
        {
            tb_renderer_draw_faces(pass, draw, away);
        }
        tb_renderer_draw_faces(pass, draw, toward);
    }
    tb_free(order);
}

static void tb_renderer_record_lighting(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = pass->context;
    tb_renderer_gbuffer_indices indices = {
        .base_color = tb_renderer_graph_index(pass, recording->gbuffer[0]),
        .normal = tb_renderer_graph_index(pass, recording->gbuffer[1]),
        .surface = tb_renderer_graph_index(pass, recording->gbuffer[2]),
        .depth = tb_renderer_graph_index(pass, recording->depth),
        .emissive = tb_renderer_graph_index(pass, recording->gbuffer[3]),
        .shadows = recording->shadows.side != 0
                       ? tb_renderer_graph_index(pass, recording->shadows.map)
                       : 0u};

    for (size_t effect = 0; effect < TB_RAY_EFFECT_COUNT; effect++)
    {
        if (recording->rays.signals[effect].output.id != 0)
        {
            indices.traced[effect] =
                tb_renderer_graph_index(pass, recording->rays.signals[effect].output);
        }
    }
    if (recording->occlusion.output.id != 0)
    {
        indices.occlusion = tb_renderer_graph_index(pass, recording->occlusion.output);
    }
    tb_renderer_lighting_record(recording->renderer, pass->list, recording->lighting, &indices,
                                recording->shadows.side != 0 ||
                                    recording->light_shadows.map_count > 0);
}

/* After lighting, what is drawn into the scene's light as it is: the
 * custom draws, then the sky behind everything, so that it shades only the
 * pixels left. */
static void tb_renderer_record_forward(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = pass->context;

    tb_renderer_record_customs(recording, pass);
    tb_renderer_sky_record(recording->renderer, pass->list, recording->sky);
}

static void tb_renderer_record_tonemap(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = pass->context;

    const bool metered = recording->exposure.output.id != 0;
    const uint32_t stops = metered ? tb_renderer_graph_index(pass, recording->exposure.output) : 0u;
    const bool blooms = recording->bloom.output.id != 0;
    const uint32_t bloom = blooms ? tb_renderer_graph_index(pass, recording->bloom.output) : 0u;

    tb_renderer_tonemap_record(recording->renderer, pass->list,
                               tb_renderer_graph_index(pass, recording->pictured),
                               metered ? &stops : NULL, blooms ? &bloom : NULL);
}

/* Both layers of lines over the tone-mapped output, in the viewport. */
static void tb_renderer_record_output_lines(const tb_render_graph_pass_context *pass)
{
    const tb_renderer_recording *const recording = pass->context;

    tb_renderer_cmd_viewport(recording->renderer, pass->list);
    tb_renderer_record_lines(pass->context, pass, 0);
    tb_renderer_record_lines(pass->context, pass, 1);
}

static tb_render_graph_texture tb_renderer_target(tb_renderer *renderer, tb_rhi_format format,
                                                  const char *name)
{
    return tb_render_graph_create_texture(renderer->graph,
                                          &(tb_rhi_texture_desc){.format = format,
                                                                 .width = renderer->render_width,
                                                                 .height = renderer->render_height},
                                          name);
}

/* coverage-off: only a device without bindless resources draws this way, and no
 * backend that tests run on lacks them */
/* Without bindless resources: the scene pass straight into the swap
 * chain's image, in the viewport, and the lines on top. Its depth is the
 * image's size, as a pass's targets are one size; its clear covers the
 * bars too, as nothing without bindless resources draws them apart. */
static void tb_renderer_add_forward_passes(tb_renderer *renderer, tb_renderer_recording *recording,
                                           tb_render_graph_texture image)
{
    tb_render_graph_pass pass = {
        .name = "scene", .execute = tb_renderer_record_scene, .context = recording};

    tb_renderer_access_skinned(recording, &pass);
    pass.colors[0] = (tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_CLEAR};
    memcpy(pass.colors[0].clear, &renderer->clear, sizeof(pass.colors[0].clear));
    pass.color_count = 1;
    recording->depth =
        tb_render_graph_create_texture(renderer->graph,
                                       &(tb_rhi_texture_desc){.format = TB_RENDERER_DEPTH_FORMAT,
                                                              .width = renderer->width,
                                                              .height = renderer->height},
                                       "depth");
    pass.depth = (tb_render_graph_depth){.texture = recording->depth, .load = TB_RHI_LOAD_CLEAR};
    tb_render_graph_add_pass(renderer->graph, &pass);
    if (recording->lines_offset[1] != UINT64_MAX)
    {
        pass = (tb_render_graph_pass){
            .name = "debug on top", .execute = tb_renderer_record_overlay, .context = recording};
        pass.colors[0] = (tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_KEEP};
        pass.color_count = 1;
        tb_render_graph_add_pass(renderer->graph, &pass);
    }
}

/* coverage-on */

/* The G-buffer: each mesh's surface, and depth. */
static void tb_renderer_add_gbuffer_pass(tb_renderer *renderer, tb_renderer_recording *recording)
{
    static const tb_rhi_format formats[TB_RENDERER_GBUFFER_MOTION] = {
        TB_RENDERER_BASE_COLOR_FORMAT, TB_RENDERER_NORMAL_FORMAT, TB_RENDERER_SURFACE_FORMAT,
        TB_RENDERER_EMISSIVE_FORMAT};
    static const char *const names[TB_RENDERER_GBUFFER_MOTION] = {"base color", "normal", "surface",
                                                                  "emissive"};
    tb_render_graph_pass pass = {
        .name = "gbuffer", .execute = tb_renderer_record_gbuffer, .context = recording};

    tb_renderer_access_skinned(recording, &pass);
    for (uint32_t target = 0; target < TB_RENDERER_GBUFFER_MOTION; target++)
    {
        recording->gbuffer[target] = tb_renderer_target(renderer, formats[target], names[target]);
        /* The lighting pass reads the G-buffer only where depth says a
         * mesh was drawn, so what was there before need not be cleared. */
        pass.colors[target] =
            (tb_render_graph_color){.texture = recording->gbuffer[target], .load = TB_RHI_LOAD_ANY};
    }
    /* Motion is read everywhere. */
    recording->gbuffer[TB_RENDERER_GBUFFER_MOTION] = tb_render_graph_create_texture(
        renderer->graph,
        &(tb_rhi_texture_desc){.format = TB_RENDERER_MOTION_FORMAT,
                               .width = renderer->render_width,
                               .height = renderer->render_height,
                               .clear = {TB_RENDERER_NO_MOTION, TB_RENDERER_NO_MOTION}},
        "motion");
    pass.colors[TB_RENDERER_GBUFFER_MOTION] =
        (tb_render_graph_color){.texture = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION],
                                .load = TB_RHI_LOAD_CLEAR,
                                .clear = {TB_RENDERER_NO_MOTION, TB_RENDERER_NO_MOTION}};
    pass.color_count = TB_RENDERER_GBUFFER_TARGETS;
    recording->depth = tb_renderer_target(renderer, TB_RENDERER_DEPTH_FORMAT, "depth");
    pass.depth = (tb_render_graph_depth){.texture = recording->depth, .load = TB_RHI_LOAD_CLEAR};
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* The lit scene and its depth, copied, since what lets light through, or reflects the
 * screen, reads both while it is drawn over them. */
static void tb_renderer_record_scene_behind(const tb_render_graph_pass_context *pass)
{
    const tb_renderer_recording *const recording = pass->context;
    const uint32_t indices[2] = {tb_renderer_graph_index(pass, recording->settled),
                                 tb_renderer_graph_index(pass, recording->depth)};

    tb_rhi_cmd_pipeline(pass->list, recording->renderer->scene_behind_pipeline);
    tb_rhi_cmd_push_constants(pass->list, indices, sizeof(indices));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_renderer_add_scene_behind_pass(tb_renderer *renderer,
                                              tb_renderer_recording *recording)
{
    tb_render_graph_pass pass = {
        .name = "scene behind", .execute = tb_renderer_record_scene_behind, .context = recording};

    recording->settled = tb_renderer_rays_settle(renderer, &recording->rays, recording->scene);
    recording->behind[0] = tb_renderer_target(renderer, TB_RENDERER_SCENE_FORMAT, "light behind");
    recording->behind[1] = tb_renderer_target(renderer, TB_RENDERER_BEHIND_FORMAT, "depth behind");
    pass.accesses[0] =
        (tb_render_graph_access){.texture = recording->settled, .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[1] =
        (tb_render_graph_access){.texture = recording->depth, .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 2;
    pass.colors[0] =
        (tb_render_graph_color){.texture = recording->behind[0], .load = TB_RHI_LOAD_ANY};
    pass.colors[1] =
        (tb_render_graph_color){.texture = recording->behind[1], .load = TB_RHI_LOAD_ANY};
    pass.color_count = 2;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* What is seen through, over the scene's light and into its motion. */
static void tb_renderer_add_transparent_pass(tb_renderer *renderer,
                                             tb_renderer_recording *recording)
{
    tb_render_graph_pass pass = {
        .name = "transparent", .execute = tb_renderer_record_transparent, .context = recording};

    if (renderer->transparent_count + renderer->particles.group_count == 0 ||
        recording->lighting == UINT64_MAX)
    {
        return;
    }
    if (tb_renderer_reads_behind(renderer))
    {
        tb_renderer_add_scene_behind_pass(renderer, recording);
    }
    tb_renderer_access_skinned(recording, &pass);
    tb_renderer_access_shadows(recording, &pass);
    for (size_t copy = 0; copy < 2 && tb_renderer_reads_behind(renderer); copy++)
    {
        pass.accesses[pass.access_count] = (tb_render_graph_access){
            .texture = recording->behind[copy], .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    if (recording->fog.gathered.id != 0)
    {
        pass.accesses[pass.access_count] = (tb_render_graph_access){
            .texture = recording->fog.gathered, .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    pass.colors[0] = (tb_render_graph_color){.texture = recording->scene, .load = TB_RHI_LOAD_KEEP};
    pass.colors[1] = (tb_render_graph_color){
        .texture = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION], .load = TB_RHI_LOAD_KEEP};
    recording->temporal.seen_through =
        tb_renderer_target(renderer, TB_RENDERER_SEEN_THROUGH_FORMAT, "surfaces seen through");
    pass.colors[2] = (tb_render_graph_color){.texture = recording->temporal.seen_through,
                                             .load = TB_RHI_LOAD_CLEAR};
    pass.color_count = 3;
    pass.depth = (tb_render_graph_depth){.texture = recording->depth, .load = TB_RHI_LOAD_KEEP};
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* The raster lighting mode: the G-buffer, lit into the scene's light, the
 * custom draws and the sky over it, tone mapped into `image`, the swap
 * chain's or the viewport's target, and the lines over that. */
static void tb_renderer_add_deferred_passes(tb_renderer *renderer, tb_renderer_recording *recording,
                                            tb_render_graph_texture image)
{
    tb_render_graph_pass pass = {0};

    tb_renderer_shadows_record(renderer, &recording->shadows);
    recording->light_shadows.skinned = recording->shadows.skinned;
    tb_renderer_light_shadows_record(renderer, &recording->light_shadows);
    tb_renderer_add_gbuffer_pass(renderer, recording);
    memcpy(recording->decals.gbuffer, recording->gbuffer, sizeof(recording->decals.gbuffer));
    recording->decals.depth = recording->depth;
    recording->decals.lighting = recording->lighting;
    tb_renderer_decals_record(renderer, &recording->decals);
    recording->rays.skinned = recording->skinning.vertices;
    recording->rays.base_color = recording->gbuffer[0];
    recording->rays.normal = recording->gbuffer[1];
    recording->rays.surface = recording->gbuffer[2];
    recording->rays.depth = recording->depth;
    recording->rays.motion = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION];
    tb_renderer_rays_record(renderer, &recording->rays);
    recording->occlusion.projection = recording->projection;
    recording->occlusion.depth = recording->depth;
    recording->occlusion.normal = recording->gbuffer[1];
    tb_renderer_occlusion_record(renderer, &recording->occlusion);
    recording->scene = tb_renderer_target(renderer, TB_RENDERER_SCENE_FORMAT, "scene color");
    pass = (tb_render_graph_pass){
        .name = "lighting", .execute = tb_renderer_record_lighting, .context = recording};
    for (uint32_t target = 0; target < TB_RENDERER_GBUFFER_MOTION; target++)
    {
        pass.accesses[target] = (tb_render_graph_access){.texture = recording->gbuffer[target],
                                                         .state = TB_RHI_STATE_SHADER_READ};
    }
    pass.accesses[TB_RENDERER_GBUFFER_MOTION] =
        (tb_render_graph_access){.texture = recording->depth, .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = TB_RENDERER_GBUFFER_MOTION + 1u;
    tb_renderer_access_shadows(recording, &pass);
    for (size_t effect = 0; effect < TB_RAY_EFFECT_COUNT; effect++)
    {
        if (recording->rays.signals[effect].output.id != 0)
        {
            pass.accesses[pass.access_count] =
                (tb_render_graph_access){.texture = recording->rays.signals[effect].output,
                                         .state = TB_RHI_STATE_SHADER_READ};
            pass.access_count++;
        }
    }
    if (recording->occlusion.output.id != 0)
    {
        pass.accesses[pass.access_count] = (tb_render_graph_access){
            .texture = recording->occlusion.output, .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    pass.colors[0] = (tb_render_graph_color){.texture = recording->scene, .load = TB_RHI_LOAD_ANY};
    if (recording->lighting == UINT64_MAX)
    {
        /* The frame's uploads had no room for the lighting: the clear color. */
        pass.colors[0].load = TB_RHI_LOAD_CLEAR;
        memcpy(pass.colors[0].clear, &renderer->clear, sizeof(pass.colors[0].clear));
    }
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
    recording->reflection = (tb_reflection_recording){.projection = recording->projection,
                                                      .lighting = recording->lighting,
                                                      .base_color = recording->gbuffer[0],
                                                      .normal = recording->gbuffer[1],
                                                      .surface = recording->gbuffer[2],
                                                      .depth = recording->depth,
                                                      .occlusion = recording->occlusion.output,
                                                      .scene = recording->scene};
    tb_renderer_reflection_record(renderer, &recording->reflection);
    if (renderer->custom_count > 0 || recording->sky != UINT64_MAX)
    {
        pass = (tb_render_graph_pass){
            .name = "forward", .execute = tb_renderer_record_forward, .context = recording};
        pass.colors[0] =
            (tb_render_graph_color){.texture = recording->scene, .load = TB_RHI_LOAD_KEEP};
        pass.color_count = 1;
        pass.depth = (tb_render_graph_depth){.texture = recording->depth, .load = TB_RHI_LOAD_KEEP};
        tb_render_graph_add_pass(renderer->graph, &pass);
    }
    recording->fog = (tb_fog_recording){.lighting = recording->lighting,
                                        .clip = recording->unjittered_clip,
                                        .depth = recording->depth,
                                        .shadows = recording->shadows.map,
                                        .light_shadows = recording->light_shadows.atlas,
                                        .scene = recording->scene};
    tb_renderer_fog_record(renderer, &recording->fog);
    tb_renderer_add_transparent_pass(renderer, recording);
    if (recording->temporal.constants != UINT64_MAX)
    {
        recording->temporal.scene = recording->scene;
        recording->temporal.depth = recording->depth;
        recording->temporal.motion = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION];
        recording->temporal.lighting = recording->lighting;
        recording->temporal.base_color = recording->gbuffer[0];
        recording->temporal.normal = recording->gbuffer[1];
        recording->temporal.surface = recording->gbuffer[2];
        recording->temporal.reflections = recording->rays.signals[TB_RAY_REFLECTIONS].output;
        if (renderer->upscaling)
        {
            tb_renderer_upscaler_record(renderer, &recording->temporal);
        }
        else
        {
            tb_renderer_temporal_record(renderer, &recording->temporal);
        }
    }
    recording->exposure = (tb_exposure_recording){
        .scene = recording->temporal.constants != UINT64_MAX ? recording->temporal.output
                                                             : recording->scene};
    tb_renderer_exposure_record(renderer, &recording->exposure);
    recording->pictured = recording->exposure.scene;
    recording->lens = (tb_lens_recording){.projection = recording->projection,
                                          .scene = recording->pictured,
                                          .depth = recording->depth};
    tb_renderer_lens_record(renderer, &recording->lens);
    if (recording->lens.output.id != 0)
    {
        recording->pictured = recording->lens.output;
    }
    recording->motion_blur =
        (tb_motion_blur_recording){.projection = recording->projection,
                                   .jitter = recording->temporal.jitter,
                                   .scene = recording->pictured,
                                   .depth = recording->depth,
                                   .motion = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION]};
    tb_renderer_motion_blur_record(renderer, recording->unjittered_clip, &recording->motion_blur);
    if (recording->motion_blur.output.id != 0)
    {
        recording->pictured = recording->motion_blur.output;
    }
    recording->bloom = (tb_bloom_recording){.scene = recording->pictured};
    tb_renderer_bloom_record(renderer, &recording->bloom);
    pass = (tb_render_graph_pass){
        .name = "tonemap", .execute = tb_renderer_record_tonemap, .context = recording};
    pass.accesses[0] =
        (tb_render_graph_access){.texture = recording->pictured, .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 1;
    if (recording->exposure.output.id != 0)
    {
        pass.accesses[1] = (tb_render_graph_access){.texture = recording->exposure.output,
                                                    .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count = 2;
    }
    if (recording->bloom.output.id != 0)
    {
        pass.accesses[pass.access_count] = (tb_render_graph_access){
            .texture = recording->bloom.output, .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    /* The bars beside the viewport are cleared to the policy's color; the
     * scene covers the whole of the viewport's target. */
    pass.colors[0] = (tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_CLEAR};
    memcpy(pass.colors[0].clear, &renderer->viewport_policy.bar_color,
           sizeof(pass.colors[0].clear));
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
    if (recording->lines_offset[0] != UINT64_MAX || recording->lines_offset[1] != UINT64_MAX)
    {
        pass = (tb_render_graph_pass){.name = "debug lines",
                                      .execute = tb_renderer_record_output_lines,
                                      .context = recording};
        pass.accesses[0] = (tb_render_graph_access){.texture = recording->depth,
                                                    .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count = 1;
        pass.colors[0] = (tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_KEEP};
        pass.color_count = 1;
        tb_render_graph_add_pass(renderer->graph, &pass);
    }
}

/* The viewport render mode: the raster lighting mode and the design's
 * canvas into the viewport's target, at a pixel a unit, then the target
 * upscaled into the viewport's rectangle of the swap chain's image, with
 * the bars cleared around it. A frame that generates others keeps the scene
 * without the canvas too: `generation` is NULL for any other. */
static void tb_renderer_add_viewport_passes(tb_renderer *renderer, tb_renderer_recording *recording,
                                            tb_canvas_recording *canvas,
                                            tb_generation_recording *generation,
                                            tb_render_graph_texture image)
{
    const uint32_t width = renderer->viewport.target_width;
    const uint32_t height = renderer->viewport.target_height;
    const tb_render_graph_texture target = tb_render_graph_create_texture(
        renderer->graph,
        &(tb_rhi_texture_desc){
            .format = tb_renderer_output_format(renderer), .width = width, .height = height},
        "viewport target");

    tb_renderer_add_deferred_passes(renderer, recording, target);
    if (generation != NULL)
    {
        tb_renderer_generation_target(renderer, generation, target);
    }
    tb_renderer_canvas_record(renderer, canvas, TB_CANVAS_TARGET_VIEWPORT, target, width, height);
    tb_renderer_upscale_record(renderer, &recording->upscale, target, image);
}

typedef struct tb_renderer_capturing
{
    tb_renderer *renderer;
    tb_render_graph_texture image;
    uint32_t pitch;
} tb_renderer_capturing;

static void tb_renderer_record_capture(const tb_render_graph_pass_context *pass)
{
    const tb_renderer_capturing *const capturing = pass->context;

    tb_rhi_cmd_copy_texture_to_buffer(
        pass->list, &(tb_rhi_texture_copy){
                        .buffer = capturing->renderer->capture,
                        .row_pitch = capturing->pitch,
                        .texture = tb_render_graph_rhi_texture(pass->graph, capturing->image)});
}

/* Copy the captured frame out of its readback buffer, rows packed. */
static void tb_renderer_keep_capture(tb_renderer *renderer, uint64_t submission, uint32_t pitch)
{
    const size_t row = (size_t)renderer->width * 4u;
    uint8_t *padded = NULL;

    if (tb_rhi_wait(renderer->device, submission) != TB_RHI_OK)
    {
        return;
    }
    padded = tb_malloc((size_t)pitch * renderer->height);
    tb_rhi_buffer_read(renderer->device, renderer->capture, 0, padded,
                       (size_t)pitch * renderer->height);
    renderer->captured = tb_malloc(row * renderer->height);
    for (uint32_t y = 0; y < renderer->height; y++)
    {
        memcpy(&renderer->captured[row * y], &padded[(size_t)pitch * y], row);
    }
    if (renderer->hdr.on)
    {
        tb_hdr_to_standard(renderer->captured, (size_t)renderer->width * renderer->height,
                           renderer->hdr.white);
    }
    renderer->captured_width = renderer->width;
    renderer->captured_height = renderer->height;
    tb_free(padded);
    tb_rhi_buffer_destroy(renderer->device, renderer->capture);
    renderer->capture = (tb_rhi_buffer){0};
}

tb_rhi_result tb_renderer_end_frame(tb_renderer *renderer)
{
    tb_renderer_recording recording = {0};
    tb_renderer_capturing capturing = {0};
    tb_canvas_recording canvas = {0};
    tb_generation_recording generation = {0};
    tb_finish_recording finish = {0};
    tb_render_graph_texture chain = {0};
    tb_render_graph_texture image = {0};
    tb_render_graph_texture scene = {0};
    tb_render_graph_pass pass = {0};
    uint64_t submission = 0;
    tb_rhi_result result = TB_RHI_OK;

    TB_ASSERT(renderer != NULL);
    TB_ASSERT_MSG(renderer->in_frame, "a frame ended that was not begun");
    tb_renderer_text_end_frame(renderer);
    renderer->in_frame = false;
    tb_renderer_latency_mark(renderer, TB_LATENCY_SUBMIT_START);
    tb_renderer_upload_frame(renderer, &recording);

    tb_render_graph_begin(renderer->graph);
    chain =
        tb_render_graph_import_texture(renderer->graph, tb_rhi_swap_chain_current(renderer->chain),
                                       TB_RHI_STATE_PRESENT, TB_RHI_STATE_PRESENT, "back buffer");
    image = chain;
    renderer->finishing = renderer->hdr.on || tb_renderer_brightens(renderer);
    if (renderer->finishing)
    {
        /* Made for the color its first pass clears it to, which D3D12 asks for. */
        const tb_vec4 bars = renderer->viewport_policy.bar_color;
        image = tb_render_graph_create_texture(
            renderer->graph,
            &(tb_rhi_texture_desc){.format = tb_renderer_output_format(renderer),
                                   .width = renderer->width,
                                   .height = renderer->height,
                                   .clear = {bars.x, bars.y, bars.z, bars.w}},
            "output to finish");
    }
    tb_renderer_skinning_record(renderer, &recording.skinning);
    recording.shadows.skinned.vertices = recording.skinning.vertices;
    tb_renderer_canvas_upload(renderer, &canvas);
    const bool generating =
        tb_renderer_generation_begin(renderer) && recording.temporal.constants != UINT64_MAX;
    scene = generating ? tb_renderer_generation_scene(renderer, &generation) : image;
    if (renderer->viewport.target_width > 0)
    {
        tb_renderer_add_viewport_passes(renderer, &recording, &canvas,
                                        generating ? &generation : NULL, image);
    }
    else if (renderer->deferred)
    {
        tb_renderer_add_deferred_passes(renderer, &recording, scene);
    }
    else
    {
        tb_renderer_add_forward_passes(renderer, &recording, image);
    }
    if (generating)
    {
        tb_renderer_generation_interface(renderer, &generation, &canvas, image);
    }
    tb_renderer_canvas_record(renderer, &canvas, TB_CANVAS_TARGET_FRAME, image, renderer->width,
                              renderer->height);
    if (renderer->finishing)
    {
        tb_renderer_finish_record(renderer, &finish, image, chain);
    }
    if (generating)
    {
        tb_renderer_generation_record(renderer, &generation, &recording.temporal);
    }
    if (renderer->capture_next)
    {
        tb_free(renderer->captured);
        renderer->captured = NULL;
        renderer->captured_width = 0;
        renderer->captured_height = 0;
        capturing = (tb_renderer_capturing){renderer, chain, (renderer->width * 4u + 255u) & ~255u};
        if (tb_rhi_buffer_create(
                renderer->device,
                &(tb_rhi_buffer_desc){.size = (uint64_t)capturing.pitch * renderer->height,
                                      .memory = TB_RHI_MEMORY_READBACK,
                                      .name = "capture"},
                &renderer->capture, NULL) == TB_RHI_OK)
        {
            pass = (tb_render_graph_pass){.name = "capture",
                                          .execute = tb_renderer_record_capture,
                                          .context = &capturing,
                                          .never_cull = true};
            pass.accesses[0] =
                (tb_render_graph_access){.texture = chain, .state = TB_RHI_STATE_COPY_SOURCE};
            pass.access_count = 1;
            tb_render_graph_add_pass(renderer->graph, &pass);
        }
    }
    tb_renderer_latency_submitting(renderer);
    result = tb_render_graph_execute(renderer->graph, &submission);
    tb_renderer_latency_submitted(renderer, submission);
    renderer->frames[renderer->slot].submission = submission;
    tb_renderer_temporal_end_frame(renderer, recording.unjittered_clip);
    tb_renderer_upscaler_end_frame(renderer);
    tb_renderer_rays_end_frame(renderer);
    if (renderer->capture.generation != 0 && result == TB_RHI_OK)
    {
        tb_renderer_keep_capture(renderer, submission, capturing.pitch);
    }
    else if (renderer->capture.generation != 0)
    {
        /* The frame ran none of its work: there is nothing to keep. */
        tb_rhi_buffer_destroy(renderer->device, renderer->capture);
        renderer->capture = (tb_rhi_buffer){0};
    }
    renderer->capture_next = false;
    if (result != TB_RHI_OK)
    {
        return result;
    }
    tb_renderer_latency_mark(renderer, TB_LATENCY_PRESENT_START);
    result = tb_rhi_swap_chain_present(renderer->chain);
    tb_renderer_latency_mark(renderer, TB_LATENCY_PRESENT_END);
    tb_renderer_generation_presented(renderer);
    return result;
}

void tb_renderer_capture_next_frame(tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    renderer->capture_next = true;
}

const uint8_t *tb_renderer_captured(const tb_renderer *renderer, uint32_t *width, uint32_t *height)
{
    TB_ASSERT(renderer != NULL && width != NULL && height != NULL);
    *width = renderer->captured_width;
    *height = renderer->captured_height;
    return renderer->captured;
}

/* ---------------------------------------------------------------------------
 * Meshes.
 * ------------------------------------------------------------------------- */

static tb_rhi_result tb_mesh_upload(tb_rhi_device *device, const tb_mesh *mesh,
                                    const void *vertices, const uint32_t *indices,
                                    tb_rhi_error *error)
{
    const tb_mesh_part last = mesh->levels[mesh->level_count - 1u];
    const size_t index_bytes =
        ((size_t)last.first_index + (size_t)last.index_count) * sizeof(*indices);
    tb_rhi_buffer staging = {0};
    tb_rhi_command_list *list = NULL;
    const tb_rhi_result result =
        tb_rhi_buffer_create(device,
                             &(tb_rhi_buffer_desc){.size = mesh->vertex_bytes + index_bytes,
                                                   .memory = TB_RHI_MEMORY_UPLOAD},
                             &staging, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    tb_rhi_buffer_write(device, staging, 0, vertices, mesh->vertex_bytes);
    tb_rhi_buffer_write(device, staging, mesh->vertex_bytes, indices, index_bytes);
    list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_barriers(list,
                        (const tb_rhi_barrier[]){{.buffer = mesh->vertices,
                                                  .before = TB_RHI_STATE_COMMON,
                                                  .after = TB_RHI_STATE_COPY_DEST},
                                                 {.buffer = mesh->indices,
                                                  .before = TB_RHI_STATE_COMMON,
                                                  .after = TB_RHI_STATE_COPY_DEST}},
                        2);
    tb_rhi_cmd_copy_buffer(list, mesh->vertices, 0, staging, 0, mesh->vertex_bytes);
    tb_rhi_cmd_copy_buffer(list, mesh->indices, 0, staging, mesh->vertex_bytes, index_bytes);
    tb_rhi_cmd_barriers(list,
                        (const tb_rhi_barrier[]){{.buffer = mesh->vertices,
                                                  .before = TB_RHI_STATE_COPY_DEST,
                                                  .after = mesh->vertex_state},
                                                 {.buffer = mesh->indices,
                                                  .before = TB_RHI_STATE_COPY_DEST,
                                                  .after = TB_RHI_STATE_GEOMETRY}},
                        2);
    uint64_t submission = 0;
    const tb_rhi_result submitted = tb_rhi_submit(device, &list, 1, &submission);
    /* The staging buffer goes once the GPU has copied it. */
    tb_rhi_buffer_destroy(device, staging);
    return submitted;
}

/* A sphere around a mesh's vertices, each of which begins with its place. */
static void tb_mesh_measure(tb_mesh *mesh, size_t stride)
{
    const unsigned char *const bytes = mesh->cpu_vertices;
    tb_vec3 low = {INFINITY, INFINITY, INFINITY};
    tb_vec3 high = {-INFINITY, -INFINITY, -INFINITY};
    float farthest = 0.0f;

    for (size_t at = 0; at + stride <= mesh->vertex_bytes; at += stride)
    {
        tb_vec3 place = {0};
        memcpy(&place, &bytes[at], sizeof(place));
        low = (tb_vec3){fminf(low.x, place.x), fminf(low.y, place.y), fminf(low.z, place.z)};
        high = (tb_vec3){fmaxf(high.x, place.x), fmaxf(high.y, place.y), fmaxf(high.z, place.z)};
    }
    mesh->bound_center = tb_vec3_scale(tb_vec3_add(low, high), 0.5f);
    for (size_t at = 0; at + stride <= mesh->vertex_bytes; at += stride)
    {
        tb_vec3 place = {0};
        memcpy(&place, &bytes[at], sizeof(place));
        farthest = fmaxf(farthest, tb_vec3_length_squared(tb_vec3_sub(place, mesh->bound_center)));
    }
    mesh->bound_radius = sqrtf(farthest);
}

static tb_rhi_result tb_mesh_restore(tb_renderer_upload_target target, tb_renderer_source *source,
                                     tb_rhi_error *error)
{
    const tb_mesh *const mesh = TB_LIST_ENTRY(source, tb_mesh, source);
    return tb_mesh_upload(target.device, mesh, mesh->cpu_vertices, mesh->cpu_indices, error);
}

void tb_renderer_mesh_init(tb_renderer *renderer, tb_mesh *mesh, const void *vertices,
                           size_t vertex_bytes, const tb_mesh_level *levels, size_t level_count,
                           bool skinned)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    size_t index_count = 0;
    for (size_t index = 0; index < level_count; index++)
    {
        TB_ASSERT_MSG(index_count + levels[index].index_count <= UINT32_MAX,
                      "levels of 4 billion indices at most, together");
        mesh->levels[index] = (tb_mesh_part){.first_index = (uint32_t)index_count,
                                             .index_count = (uint32_t)levels[index].index_count,
                                             .error = levels[index].error};
        index_count += levels[index].index_count;
    }
    mesh->level_count = (uint32_t)level_count;
    mesh->index_count = mesh->levels[0].index_count;
    TB_ASSERT(index_count <= (SIZE_MAX - vertex_bytes) / sizeof(*mesh->cpu_indices));
    const size_t index_bytes = index_count * sizeof(*mesh->cpu_indices);
    mesh->vertex_bytes = vertex_bytes;
    mesh->vertex_state = skinned ? TB_RHI_STATE_SHADER_READ : TB_RHI_STATE_GEOMETRY;
    mesh->ray_slot = tb_renderer_rays_add_mesh(renderer);
    mesh->cpu_vertices = tb_malloc(vertex_bytes);
    memcpy(mesh->cpu_vertices, vertices, vertex_bytes);
    tb_mesh_measure(mesh, skinned ? sizeof(tb_skinned_vertex) : sizeof(tb_mesh_vertex));
    mesh->cpu_indices = tb_malloc(index_bytes);
    for (size_t index = 0; index < level_count; index++)
    {
        memcpy(&mesh->cpu_indices[mesh->levels[index].first_index], levels[index].indices,
               levels[index].index_count * sizeof(*mesh->cpu_indices));
    }
    mesh->source.mesh = mesh;
    mesh->source.upload = tb_mesh_restore;
    tb_list_push_back(&renderer->sources, &mesh->source.link);
    if (tb_rhi_buffer_create(renderer->device,
                             &(tb_rhi_buffer_desc){.size = vertex_bytes,
                                                   .usage = TB_RHI_BUFFER_SHADER_READ |
                                                            (skinned ? 0u : TB_RHI_BUFFER_VERTEX),
                                                   .name = "mesh vertices"},
                             &mesh->vertices, &error) != TB_RHI_OK ||
        tb_rhi_buffer_create(
            renderer->device,
            &(tb_rhi_buffer_desc){.size = index_bytes,
                                  .usage = TB_RHI_BUFFER_INDEX | TB_RHI_BUFFER_SHADER_READ,
                                  .name = "mesh indices"},
            &mesh->indices, &error) != TB_RHI_OK ||
        tb_mesh_upload(renderer->device, mesh, vertices, mesh->cpu_indices, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no memory for a mesh: %s", error.message);
    }
}

tb_mesh *tb_mesh_create(tb_renderer *renderer, const tb_mesh_vertex *vertices, size_t vertex_count,
                        const uint32_t *indices, size_t index_count)
{
    return tb_mesh_create_levels(renderer, vertices, vertex_count,
                                 &(tb_mesh_level){.indices = indices, .index_count = index_count},
                                 1);
}

tb_mesh *tb_mesh_create_levels(tb_renderer *renderer, const tb_mesh_vertex *vertices,
                               size_t vertex_count, const tb_mesh_level *levels, size_t level_count)
{
    TB_ASSERT(renderer != NULL && vertices != NULL && levels != NULL);
    TB_ASSERT_MSG(level_count > 0 && level_count <= TB_MESH_MAX_LEVELS,
                  "from 1 to TB_MESH_MAX_LEVELS levels");
    TB_ASSERT_MSG(vertex_count > 0 && vertex_count <= SIZE_MAX / sizeof(*vertices),
                  "a mesh of vertices");
    for (size_t index = 0; index < level_count; index++)
    {
        TB_ASSERT_MSG(levels[index].indices != NULL && levels[index].index_count > 0 &&
                          levels[index].index_count % 3 == 0 &&
                          levels[index].index_count <= UINT32_MAX,
                      "a mesh of whole triangles");
        TB_ASSERT_MSG(levels[index].error >= (index == 0 ? 0.0f : levels[index - 1u].error),
                      "each level with an error no less than the one before");
    }
    tb_mesh *const mesh = tb_calloc(1, sizeof(*mesh));
    tb_renderer_mesh_init(renderer, mesh, vertices, vertex_count * sizeof(*vertices), levels,
                          level_count, false);
    return mesh;
}

size_t tb_mesh_level_count(const tb_mesh *mesh)
{
    TB_ASSERT(mesh != NULL);
    return mesh->level_count;
}

tb_mesh *tb_mesh_create_shape(tb_renderer *renderer, tb_mesh_shape shape, uint32_t detail)
{
    tb_mesh_vertex *vertices = NULL;
    uint32_t *indices = NULL;
    size_t vertex_count = 0;
    size_t index_count = 0;
    tb_mesh *mesh = NULL;

    tb_mesh_generate(shape, detail, &vertices, &vertex_count, &indices, &index_count);
    mesh = tb_mesh_create(renderer, vertices, vertex_count, indices, index_count);
    tb_free(vertices);
    tb_free(indices);
    return mesh;
}

void tb_renderer_mesh_release(tb_renderer *renderer, tb_mesh *mesh)
{
    tb_list_remove(&mesh->source.link);
    tb_free(mesh->cpu_vertices);
    tb_free(mesh->cpu_indices);
    tb_renderer_rays_remove_mesh(renderer, mesh->ray_slot);
    tb_rhi_buffer_destroy(renderer->device, mesh->vertices);
    tb_rhi_buffer_destroy(renderer->device, mesh->indices);
}

void tb_mesh_destroy(tb_renderer *renderer, tb_mesh *mesh)
{
    TB_ASSERT(renderer != NULL);
    if (mesh == NULL)
    {
        return;
    }
    tb_renderer_mesh_release(renderer, mesh);
    tb_free(mesh);
}
