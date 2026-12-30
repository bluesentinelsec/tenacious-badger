/* The renderer: a device and a swap chain on a window, and what its frames draw with,
 * made, moved to another device, recovered and destroyed. */
#include "renderer_internal.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/d3dcompiler.h"
#include "badger/dxc.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/rhi_shader_library.h"
#include "badger/shader_library.h"

#include <stdarg.h>
#include <string.h>

tb_rhi_result tb_renderer_fail(tb_rhi_error *error, tb_rhi_result result, const char *format, ...)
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
    tb_rhi_texture_desc image = TB_ZERO;
    const tb_rhi_result result = attach(
        renderer->device, renderer->window,
        TB_TEMPORARY(
            tb_rhi_swap_chain_desc,
            .format = renderer->hdr.on ? TB_RENDERER_HDR10_FORMAT : TB_RENDERER_COLOR_FORMAT,
            .color_space = renderer->hdr.on ? TB_RHI_COLOR_SPACE_HDR10 : TB_RHI_COLOR_SPACE_SRGB,
            .vsync = renderer->vsync),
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

tb_rhi_result tb_renderer_open_chain(tb_renderer *renderer, tb_rhi_error *error)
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
    const tb_rhi_resource_set resources = {.buffers = (const tb_rhi_buffer *)tb_array_data(buffers),
                                           .buffer_count = tb_array_length(buffers),
                                           .textures =
                                               (const tb_rhi_texture *)tb_array_data(textures),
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
        tb_rhi_device_info info = TB_ZERO;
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
    tb_rhi_pipeline replacements[sizeof(active) / sizeof(active[0])] = TB_ZERO;

    /* On the heap: a renderer is large for a thread's stack. */
    tb_renderer *const destination = (tb_renderer *)tb_calloc(1, sizeof(*destination));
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
    tb_renderer_flashing_stop(renderer);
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
    renderer->capture = TB_LITERAL(tb_rhi_buffer){0};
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
    renderer->capture = TB_LITERAL(tb_rhi_buffer){0};
    tb_rhi_result result = tb_rhi_device_recover(renderer->device, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    result = tb_renderer_open_chain(renderer, error);
    if (result == TB_RHI_OK)
    {
        result = upload_scene(
            renderer,
            TB_LITERAL(tb_renderer_upload_target){renderer->device, renderer->mip_pipeline}, error);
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
    tb_renderer_flashing_forget(renderer);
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
    tb_rhi_device_options device = TB_ZERO;
    tb_rhi_result result = TB_RHI_OK;

    TB_ASSERT(options != NULL && options->window != NULL && made != NULL);
    const bool anisotropy_offered =
        options->anisotropy == 0 || tb_renderer_anisotropy_offered(options->anisotropy);
    TB_ASSERT_MSG(anisotropy_offered, "an anisotropy of 1, 2, 4, 8 or 16");
    (void)anisotropy_offered;
    *made = NULL;
    renderer = (tb_renderer *)tb_calloc(1, sizeof(*renderer));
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
    renderer->quality_asked = TB_LITERAL(tb_renderer_quality) TB_RENDERER_QUALITY_INIT;
    renderer->viewport_policy = TB_LITERAL(tb_viewport_policy) TB_VIEWPORT_POLICY_LOGICAL;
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
        result = tb_rhi_buffer_create(
            renderer->device,
            TB_TEMPORARY(tb_rhi_buffer_desc, .size = TB_RENDERER_UPLOAD_BYTES,
                         .usage = TB_RHI_BUFFER_CONSTANT | TB_RHI_BUFFER_VERTEX |
                                  TB_RHI_BUFFER_SHADER_READ,
                         .memory = TB_RHI_MEMORY_UPLOAD, .name = "frame uploads"),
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
        tb_renderer_flashing_stop(renderer);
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
