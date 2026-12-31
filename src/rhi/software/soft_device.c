/* The software backend's device: its memory, its heaps, its threads and its swap chains. */
#include "soft_internal.h"

#include "badger/fmt.h"
#include "badger/jobs.h"
#include "badger/memory.h"
#include "badger/window.h"

#include <math.h>

/* What memory begins at a multiple of: a line of a processor's cache. */
#define ALIGNMENT 64u

/* ---------------------------------------------------------------------------
 * What a thread works in.
 * ------------------------------------------------------------------------- */

/* Memory for `count` elements in place of what was there, which is not kept. */
static void *grown(void *memory, size_t *capacity, size_t count, size_t size)
{
    if (count <= *capacity)
    {
        return memory;
    }
    *capacity = count + count / 2u;
    tb_aligned_free(memory);
    return tb_aligned_alloc(ALIGNMENT, *capacity * size);
}

soft_scratch *tb_soft_borrow(soft_device *device, size_t in, size_t out, size_t words)
{
    tb_mutex_lock(&device->lock);
    soft_scratch *scratch = device->idle;
    if (scratch != NULL)
    {
        device->idle = scratch->next;
    }
    tb_mutex_unlock(&device->lock);
    if (scratch == NULL)
    {
        scratch = TB_NEW(soft_scratch);
    }
    scratch->in = (tb_lanes *)grown(scratch->in, &scratch->in_capacity, in, sizeof(*scratch->in));
    scratch->out =
        (tb_lanes *)grown(scratch->out, &scratch->out_capacity, out, sizeof(*scratch->out));
    scratch->words =
        (uint32_t *)grown(scratch->words, &scratch->word_capacity, words, sizeof(*scratch->words));
    return scratch;
}

soft_scratch *tb_soft_borrow_for_tile(soft_device *device, size_t in, size_t out)
{
    soft_scratch *const scratch = tb_soft_borrow(device, in, out, 0);

    scratch->tile = (soft_tile_memory *)grown(scratch->tile, &scratch->tile_capacity, 1,
                                              sizeof(*scratch->tile));
    return scratch;
}

void tb_soft_return(soft_device *device, soft_scratch *scratch)
{
    tb_mutex_lock(&device->lock);
    scratch->next = device->idle;
    device->idle = scratch;
    tb_mutex_unlock(&device->lock);
}

static void release_scratch(soft_device *device)
{
    while (device->idle != NULL)
    {
        soft_scratch *const scratch = device->idle;
        device->idle = scratch->next;
        tb_aligned_free(scratch->in);
        tb_aligned_free(scratch->out);
        tb_aligned_free(scratch->words);
        tb_aligned_free(scratch->tile);
        tb_free(scratch);
    }
}

/* ---------------------------------------------------------------------------
 * The device.
 * ------------------------------------------------------------------------- */

static tb_rhi_result device_create(struct tb_window *window, const tb_rhi_device_options *options,
                                   void **state, tb_rhi_device_info *info, tb_rhi_error *error)
{
    soft_device *const device = TB_NEW(soft_device);

    (void)window;
    (void)options;
    (void)error;
    device->jobs = tb_jobs_create(NULL);
    device->resource_count = info->bindless_resources;
    device->sampler_count = info->bindless_samplers;
    device->resources =
        (tb_soft_resource *)tb_calloc(device->resource_count, sizeof(*device->resources));
    device->samplers =
        (tb_soft_resource *)tb_calloc(device->sampler_count, sizeof(*device->samplers));
    device->draws = TB_ARRAY_CREATE(NULL, soft_draw);
    for (uint32_t code = 0; code < 256; code++)
    {
        const float stored = (float)code / 255.0f;
        device->light[code] =
            stored <= 0.04045f ? stored / 12.92f : powf((stored + 0.055f) / 1.055f, 2.4f);
    }
    (void)tb_fmt_buffer(info->adapter, sizeof(info->adapter), "Software renderer (%s, %zu threads)",
                        TB_SOFT_LANES_KERNEL, tb_jobs_worker_count(device->jobs) + 1u);
    info->software = true;
    info->features =
        TB_RHI_FEATURE_HEAP_INDICES | TB_RHI_FEATURE_RASTER_ONLY | TB_RHI_FEATURE_TIMESTAMPS;
    info->timestamp_frequency = TB_SOFT_TICKS;
    info->max_texture_size = TB_SOFT_MAX_SIZE;
    *state = device;
    return TB_RHI_OK;
}

static void device_destroy(void *state)
{
    soft_device *const device = (soft_device *)state;

    tb_jobs_destroy(device->jobs);
    tb_soft_release_chunks(device);
    release_scratch(device);
    tb_array_destroy(device->draws);
    tb_free(device->resources);
    tb_free(device->samplers);
    tb_free(device);
}

/* ---------------------------------------------------------------------------
 * Buffers.
 * ------------------------------------------------------------------------- */

static tb_rhi_result buffer_create(void *state, const tb_rhi_buffer_desc *desc,
                                   tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    soft_device *const device = (soft_device *)state;
    uint8_t *const bytes = (uint8_t *)(desc->size > SIZE_MAX - ALIGNMENT
                                           ? NULL
                                           : tb_try_aligned_alloc(ALIGNMENT, (size_t)desc->size));

    if (bytes == NULL)
    {
        return tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "no memory for a buffer of %llu bytes",
                           (unsigned long long)desc->size);
    }
    memset(bytes, 0, (size_t)desc->size);
    soft_buffer *const buffer = TB_NEW(soft_buffer);
    *buffer = TB_LITERAL(soft_buffer){.bytes = bytes, .size = desc->size, .index = indices.read};
    if (buffer->index != TB_RHI_NO_INDEX)
    {
        device->resources[buffer->index] = TB_LITERAL(tb_soft_resource){
            .bytes = bytes, .size = desc->size > UINT32_MAX ? UINT32_MAX : (uint32_t)desc->size};
    }
    *object = buffer;
    return TB_RHI_OK;
}

static void buffer_destroy(void *state, void *object)
{
    soft_device *const device = (soft_device *)state;
    soft_buffer *const buffer = (soft_buffer *)object;

    if (buffer->index != TB_RHI_NO_INDEX)
    {
        device->resources[buffer->index] = TB_LITERAL(tb_soft_resource){0};
    }
    tb_aligned_free(buffer->bytes);
    tb_free(buffer);
}

static void buffer_write(void *state, void *object, uint64_t offset, const void *data, size_t size)
{
    const soft_buffer *const buffer = (const soft_buffer *)object;

    (void)state;
    memcpy(buffer->bytes + offset, data, size);
}

static void buffer_read(void *state, void *object, uint64_t offset, void *data, size_t size)
{
    const soft_buffer *const buffer = (const soft_buffer *)object;

    (void)state;
    memcpy(data, buffer->bytes + offset, size);
}

/* ---------------------------------------------------------------------------
 * Textures.
 * ------------------------------------------------------------------------- */

static uint32_t level_size(uint32_t size, uint32_t level)
{
    const uint32_t shrunk = size >> level;

    return shrunk == 0 ? 1u : shrunk;
}

/* Bytes of a level's row. A quad is read and written whole, so that a level has an even
 * number of columns and of rows whatever its size. */
static uint32_t pitch_of(const tb_rhi_texture_desc *desc, uint32_t width)
{
    const uint32_t bytes = (width + 1u) / 2u * 2u * tb_rhi_format_size(desc->format);

    return (bytes + ALIGNMENT - 1u) / ALIGNMENT * ALIGNMENT;
}

static size_t bytes_of_level(const tb_rhi_texture_desc *desc, uint32_t level)
{
    const uint32_t rows = (level_size(desc->height, level) + 1u) / 2u * 2u;

    return (size_t)pitch_of(desc, level_size(desc->width, level)) * rows;
}

static tb_rhi_result texture_create(void *state, const tb_rhi_texture_desc *desc,
                                    tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    soft_device *const device = (soft_device *)state;
    size_t layer_bytes = 0;

    if (desc->samples > 1)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "the software renderer has one sample a pixel");
    }
    for (uint32_t level = 0; level < desc->mips; level++)
    {
        layer_bytes += bytes_of_level(desc, level);
    }
    uint8_t *const texels = (uint8_t *)tb_try_aligned_alloc(ALIGNMENT, layer_bytes * desc->layers);
    if (texels == NULL)
    {
        return tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "no memory for a texture of %u by %u",
                           desc->width, desc->height);
    }
    memset(texels, 0, layer_bytes * desc->layers);
    soft_texture *const texture = TB_NEW(soft_texture);
    texture->desc = *desc;
    texture->desc.name = NULL;
    texture->texels = texels;
    texture->index = indices.read;
    texture->levels =
        (tb_soft_level *)tb_calloc((size_t)desc->layers * desc->mips, sizeof(*texture->levels));
    texture->view = TB_LITERAL(tb_soft_texture){.format = desc->format,
                                                .level_count = desc->mips,
                                                .layer_count = desc->layers,
                                                .levels = texture->levels};
    size_t offset = 0;
    for (uint32_t layer = 0; layer < desc->layers; layer++)
    {
        for (uint32_t level = 0; level < desc->mips; level++)
        {
            const uint32_t width = level_size(desc->width, level);
            texture->levels[(size_t)layer * desc->mips + level] =
                TB_LITERAL(tb_soft_level){.texels = texels + offset,
                                          .width = width,
                                          .height = level_size(desc->height, level),
                                          .pitch = pitch_of(desc, width)};
            offset += bytes_of_level(desc, level);
        }
    }
    if (texture->index != TB_RHI_NO_INDEX)
    {
        device->resources[texture->index] = TB_LITERAL(tb_soft_resource){.texture = &texture->view};
    }
    *object = texture;
    return TB_RHI_OK;
}

static void texture_destroy(void *state, void *object)
{
    soft_device *const device = (soft_device *)state;
    soft_texture *const texture = (soft_texture *)object;

    if (texture->index != TB_RHI_NO_INDEX)
    {
        device->resources[texture->index] = TB_LITERAL(tb_soft_resource){0};
    }
    tb_aligned_free(texture->texels);
    tb_free(texture->levels);
    tb_free(texture);
}

static tb_rhi_result sampler_create(void *state, const tb_rhi_sampler_desc *desc,
                                    tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    soft_device *const device = (soft_device *)state;
    soft_sampler *const sampler = TB_NEW(soft_sampler);

    (void)error;
    sampler->desc = *desc;
    sampler->desc.name = NULL;
    sampler->index = indices.read;
    if (sampler->index != TB_RHI_NO_INDEX)
    {
        device->samplers[sampler->index] = TB_LITERAL(tb_soft_resource){.sampler = &sampler->desc};
    }
    *object = sampler;
    return TB_RHI_OK;
}

static void sampler_destroy(void *state, void *object)
{
    soft_device *const device = (soft_device *)state;
    soft_sampler *const sampler = (soft_sampler *)object;

    if (sampler->index != TB_RHI_NO_INDEX)
    {
        device->samplers[sampler->index] = TB_LITERAL(tb_soft_resource){0};
    }
    tb_free(sampler);
}

static tb_rhi_result compute_pipeline_create(void *state, const tb_rhi_compute_pipeline_desc *desc,
                                             void *shader, const tb_rhi_shader_desc *shader_desc,
                                             void **object, tb_rhi_error *error)
{
    (void)state;
    (void)desc;
    (void)shader;
    (void)shader_desc;
    (void)object;
    return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "the software renderer has no compute pipelines");
}

/* ---------------------------------------------------------------------------
 * Swap chains.
 * ------------------------------------------------------------------------- */

typedef struct soft_chain
{
    struct tb_window *window;
    tb_rhi_swap_chain_images images;
    uint32_t current;
    uint8_t *turned; /* an image of red first, made blue first for the window */
} soft_chain;

static void release_images(soft_device *device, const tb_rhi_swap_chain_images *images)
{
    for (uint32_t index = 0; index < images->count; index++)
    {
        if (images->objects[index] != NULL)
        {
            texture_destroy(device, images->objects[index]);
        }
    }
}

static tb_rhi_result swap_chain_resize(void *state, void *object, uint32_t width, uint32_t height,
                                       bool vsync, tb_rhi_swap_chain_images *images,
                                       tb_rhi_error *error)
{
    soft_device *const device = (soft_device *)state;
    soft_chain *const chain = (soft_chain *)object;
    tb_window_state window = TB_ZERO;

    /* A window takes an image without waiting for its display. */
    (void)vsync;
    tb_window_state_of(chain->window, &window);
    tb_rhi_swap_chain_images made = {.count = chain->images.count,
                                     .width = width != 0 ? width : window.pixel_width,
                                     .height = height != 0 ? height : window.pixel_height,
                                     .format = chain->images.format};
    if (made.width == 0 || made.height == 0)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "the window has no pixels to draw in");
    }
    const tb_rhi_texture_desc desc = {.format = made.format,
                                      .width = made.width,
                                      .height = made.height,
                                      .layers = 1,
                                      .mips = 1,
                                      .samples = 1,
                                      .usage = TB_RHI_TEXTURE_RENDER_TARGET};
    const tb_rhi_indices none = {.read = TB_RHI_NO_INDEX, .write = TB_RHI_NO_INDEX};
    for (uint32_t index = 0; index < made.count; index++)
    {
        const tb_rhi_result result =
            texture_create(device, &desc, none, &made.objects[index], error);
        if (result != TB_RHI_OK)
        {
            release_images(device, &made);
            return result;
        }
    }
    release_images(device, &chain->images);
    tb_free(chain->turned);
    chain->turned = NULL;
    chain->images = made;
    chain->current = 0;
    *images = made;
    return TB_RHI_OK;
}

static tb_rhi_result swap_chain_create(void *state, struct tb_window *window,
                                       const tb_rhi_swap_chain_desc *desc, void **object,
                                       tb_rhi_swap_chain_images *images, tb_rhi_error *error)
{
    if (tb_rhi_format_size(desc->format) != 4 || desc->format == TB_RHI_FORMAT_R10G10B10A2_UNORM)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "the software renderer shows images of 8 bits a color");
    }
    soft_chain *const chain = TB_NEW(soft_chain);
    chain->window = window;
    chain->images.count = desc->images;
    chain->images.format = desc->format;
    const tb_rhi_result result = swap_chain_resize(state, chain, 0, 0, desc->vsync, images, error);
    if (result != TB_RHI_OK)
    {
        tb_free(chain);
        return result;
    }
    *object = chain;
    return TB_RHI_OK;
}

static void swap_chain_destroy(void *state, void *object)
{
    soft_chain *const chain = (soft_chain *)object;

    release_images((soft_device *)state, &chain->images);
    tb_free(chain->turned);
    tb_free(chain);
}

static uint32_t swap_chain_current(void *state, void *object)
{
    const soft_chain *const chain = (const soft_chain *)object;

    (void)state;
    return chain->current;
}

/* An image of red first as a window takes it, blue first. */
static const uint8_t *turn(soft_chain *chain, const tb_soft_level *level)
{
    const size_t words = level->pitch / sizeof(uint32_t);

    if (chain->turned == NULL)
    {
        chain->turned = (uint8_t *)tb_calloc(level->height, level->pitch);
    }
    for (size_t row = 0; row < level->height; row++)
    {
        const uint8_t *const from = level->texels + row * level->pitch;
        uint8_t *const to = chain->turned + row * level->pitch;
        for (size_t at = 0; at < words; at++)
        {
            uint32_t texel = 0;
            memcpy(&texel, from + at * sizeof(texel), sizeof(texel));
            texel = (texel & 0xff00ff00u) | ((texel & 0xffu) << 16) | ((texel >> 16) & 0xffu);
            memcpy(to + at * sizeof(texel), &texel, sizeof(texel));
        }
    }
    return chain->turned;
}

static tb_rhi_result swap_chain_present(void *state, void *object)
{
    soft_chain *const chain = (soft_chain *)object;
    const soft_texture *const image = (const soft_texture *)chain->images.objects[chain->current];
    const tb_soft_level *const level = &image->levels[0];
    const bool blue_first = image->desc.format == TB_RHI_FORMAT_B8G8R8A8_UNORM ||
                            image->desc.format == TB_RHI_FORMAT_B8G8R8A8_SRGB;
    const tb_window_pixels pixels = {.pixels = blue_first ? level->texels : turn(chain, level),
                                     .width = level->width,
                                     .height = level->height,
                                     .pitch = level->pitch};

    (void)state;
    chain->current = (chain->current + 1u) % chain->images.count;
    return tb_window_present_pixels(chain->window, &pixels, NULL) == TB_WINDOW_OK
               ? TB_RHI_OK
               : TB_RHI_SYSTEM_ERROR;
}

const tb_rhi_backend_table tb_rhi_soft_backend = {
    .backend = TB_RHI_BACKEND_SOFTWARE,
    .device_create = device_create,
    .device_destroy = device_destroy,
    .buffer_create = buffer_create,
    .buffer_destroy = buffer_destroy,
    .buffer_write = buffer_write,
    .buffer_read = buffer_read,
    .texture_create = texture_create,
    .texture_destroy = texture_destroy,
    .sampler_create = sampler_create,
    .sampler_destroy = sampler_destroy,
    .shader_create = tb_soft_shader_create,
    .shader_destroy = tb_soft_shader_destroy,
    .graphics_pipeline_create = tb_soft_pipeline_create,
    .compute_pipeline_create = compute_pipeline_create,
    .pipeline_destroy = tb_soft_pipeline_destroy,
    .swap_chain_create = swap_chain_create,
    .swap_chain_destroy = swap_chain_destroy,
    .swap_chain_current = swap_chain_current,
    .swap_chain_present = swap_chain_present,
    .swap_chain_resize = swap_chain_resize,
    .list_begin = tb_soft_list_begin,
    .list_discard = tb_soft_list_discard,
    .submit = tb_soft_submit,
    .completed = tb_soft_completed,
    .wait = tb_soft_wait,
    .cmd_barriers = tb_soft_cmd_barriers,
    .cmd_begin_pass = tb_soft_cmd_begin_pass,
    .cmd_end_pass = tb_soft_cmd_end_pass,
    .cmd_viewport = tb_soft_cmd_viewport,
    .cmd_scissor = tb_soft_cmd_scissor,
    .cmd_pipeline = tb_soft_cmd_pipeline,
    .cmd_push_constants = tb_soft_cmd_push_constants,
    .cmd_constant_buffer = tb_soft_cmd_constant_buffer,
    .cmd_vertex_buffer = tb_soft_cmd_vertex_buffer,
    .cmd_index_buffer = tb_soft_cmd_index_buffer,
    .cmd_draw = tb_soft_cmd_draw,
    .cmd_draw_indexed = tb_soft_cmd_draw_indexed,
    .cmd_dispatch = tb_soft_cmd_dispatch,
    .cmd_copy_buffer = tb_soft_cmd_copy_buffer,
    .cmd_copy_buffer_to_texture = tb_soft_cmd_copy_buffer_to_texture,
    .cmd_copy_texture_to_buffer = tb_soft_cmd_copy_texture_to_buffer,
    .cmd_timestamp = tb_soft_cmd_timestamp,
    .cmd_begin_marker = tb_soft_cmd_begin_marker,
    .cmd_end_marker = tb_soft_cmd_end_marker,
};
