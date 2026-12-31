/* A submission: its lists' commands, run in order. */
#include "soft_internal.h"

#include "badger/jobs.h"
#include "badger/memory.h"
#include "badger/platform.h"

/* How many primitives a chunk has, and how many chunks are drawn at once, which
 * bounds what a pass of many triangles keeps. */
#define CHUNK_PRIMITIVES 256u
#define CHUNKS_AT_ONCE 4096u
/* The most bytes of a constant buffer that a shader reads. */
#define CONSTANT_BYTES 65536u

/* ---------------------------------------------------------------------------
 * A pass.
 * ------------------------------------------------------------------------- */

soft_target tb_soft_target_of(const soft_texture *texture, uint32_t mip, uint32_t layer)
{
    const tb_soft_level *const level =
        &texture->levels[(size_t)layer * texture->view.level_count + mip];

    return TB_LITERAL(soft_target){.texels = texture->texels + (level->texels - texture->texels),
                                   .pitch = level->pitch,
                                   .format = texture->desc.format,
                                   .bytes = tb_rhi_format_size(texture->desc.format)};
}

static void begin_pass(soft_device *device, const tb_rhi_pass_ref *ref)
{
    soft_pass *const pass = &device->pass;

    *pass = TB_LITERAL(soft_pass){
        .ref = *ref, .width = (int32_t)ref->width, .height = (int32_t)ref->height};
    for (uint32_t index = 0; index < ref->color_count; index++)
    {
        if (ref->color_textures[index].object != NULL)
        {
            pass->colors[index] =
                tb_soft_target_of((const soft_texture *)ref->color_textures[index].object,
                                  ref->colors[index].mip, ref->colors[index].layer);
        }
    }
    if (ref->depth_texture.object != NULL)
    {
        pass->depth = tb_soft_target_of((const soft_texture *)ref->depth_texture.object, 0, 0);
    }
    pass->tiles_across = (ref->width + TB_SOFT_TILE - 1u) / TB_SOFT_TILE;
    pass->tiles_down = (ref->height + TB_SOFT_TILE - 1u) / TB_SOFT_TILE;
    pass->viewport =
        TB_LITERAL(soft_viewport){0.0f, 0.0f, (float)ref->width, (float)ref->height, 0.0f, 1.0f};
    pass->scissor = TB_LITERAL(soft_bounds){0, 0, pass->width - 1, pass->height - 1};
}

static int32_t clamp_to(int64_t value, int32_t low, int32_t high)
{
    if (value < low)
    {
        return low;
    }
    return value > high ? high : (int32_t)value;
}

static void set_scissor(soft_pass *pass, const tb_rhi_rect *rect)
{
    const int64_t right = (int64_t)rect->x + rect->width - 1;
    const int64_t bottom = (int64_t)rect->y + rect->height - 1;

    pass->scissor.left = clamp_to(rect->x, 0, pass->width);
    pass->scissor.top = clamp_to(rect->y, 0, pass->height);
    pass->scissor.right = clamp_to(right, -1, pass->width - 1);
    pass->scissor.bottom = clamp_to(bottom, -1, pass->height - 1);
}

/* ---------------------------------------------------------------------------
 * Draws.
 * ------------------------------------------------------------------------- */

static soft_bytes bytes_of(const soft_range *range)
{
    if (range->buffer == NULL || range->offset >= range->buffer->size)
    {
        return TB_LITERAL(soft_bytes){NULL, 0};
    }
    return TB_LITERAL(soft_bytes){range->buffer->bytes + range->offset,
                                  range->buffer->size - range->offset};
}

/* What a shader reads: its constants, and what the heaps have where those say. */
static void fill_context(const soft_device *device, const soft_list *list,
                         const soft_draw_state *state, const tb_soft_shader *shader,
                         tb_soft_context *context)
{
    context->constants[0] = TB_ARRAY_AT(list->pushes, soft_push, state->push)->bytes;
    context->constant_sizes[0] = TB_RHI_PUSH_CONSTANT_BYTES;
    for (uint32_t slot = 0; slot < TB_RHI_CONSTANT_BUFFER_SLOTS; slot++)
    {
        const soft_bytes bytes = bytes_of(&state->constants[slot]);
        context->constants[slot + 1] = bytes.bytes;
        context->constant_sizes[slot + 1] =
            bytes.size < CONSTANT_BYTES ? (uint32_t)bytes.size : CONSTANT_BYTES;
    }
    for (size_t index = 0; index < shader->slot_count; index++)
    {
        const tb_soft_slot *const slot = &shader->slots[index];
        const uint32_t at = tb_soft_word(context, slot->buffer, slot->offset);
        const uint32_t count = slot->sampler ? device->sampler_count : device->resource_count;
        if (at < count)
        {
            context->slots[index] = slot->sampler ? device->samplers[at] : device->resources[at];
        }
    }
}

static uint32_t primitives_of(tb_rhi_topology topology, uint32_t vertices)
{
    switch (topology)
    {
    case TB_RHI_TOPOLOGY_TRIANGLE_STRIP:
        return vertices < 3 ? 0 : vertices - 2;
    case TB_RHI_TOPOLOGY_LINES:
        return vertices / 2;
    case TB_RHI_TOPOLOGY_LINE_STRIP:
        return vertices < 2 ? 0 : vertices - 1;
    case TB_RHI_TOPOLOGY_POINTS:
        return vertices;
    case TB_RHI_TOPOLOGY_TRIANGLES:
    default:
        return vertices / 3;
    }
}

static size_t larger(size_t a, size_t b)
{
    return a > b ? a : b;
}

static void add_draw(soft_device *device, const soft_list *list, const soft_draw_command *command)
{
    const soft_pipeline *const pipeline = command->state.pipeline;
    soft_pass *const pass = &device->pass;
    const soft_bounds *const bounds = &pass->scissor;
    const uint32_t primitives = primitives_of(pipeline->desc.topology, command->count);
    soft_draw made = {.pipeline = pipeline,
                      .indices = bytes_of(&command->state.indices),
                      .indexed = command->indexed,
                      .wide = command->state.index_format == TB_RHI_FORMAT_R32_UINT,
                      .first = command->first,
                      .first_instance = command->first_instance,
                      .base = command->base,
                      .primitives = primitives,
                      .all = (uint64_t)primitives * command->instances,
                      .viewport = pass->viewport,
                      .bounds = *bounds};

    if (made.all == 0 || bounds->left > bounds->right || bounds->top > bounds->bottom)
    {
        return;
    }
    for (uint32_t slot = 0; slot < TB_RHI_VERTEX_BUFFERS; slot++)
    {
        made.vertices[slot] = bytes_of(&command->state.vertices[slot]);
    }
    fill_context(device, list, &command->state, pipeline->vertex, &made.vertex);
    if (pipeline->pixel != NULL)
    {
        fill_context(device, list, &command->state, pipeline->pixel, &made.pixel);
        pass->most_in = larger(pass->most_in, pipeline->pixel->input_count);
        /* One more than it gives, for what it discards. */
        pass->most_out = larger(pass->most_out, pipeline->pixel->output_count + 1u);
    }
    (void)tb_array_push(device->draws, &made);
}

/* ---------------------------------------------------------------------------
 * Drawing what a pass has kept.
 * ------------------------------------------------------------------------- */

static void run_chunks(void *argument, size_t first, size_t count)
{
    soft_device *const device = (soft_device *)argument;

    for (size_t index = first; index < first + count; index++)
    {
        tb_soft_run_chunk(device, &device->chunks[index]);
    }
}

static void run_tiles(void *argument, size_t first, size_t count)
{
    soft_device *const device = (soft_device *)argument;

    for (size_t index = first; index < first + count; index++)
    {
        tb_soft_run_tile(device, (uint32_t)index);
    }
}

/* Draw the chunks there are, each in turn in every tile, and forget them. */
static void draw_chunks(soft_device *device)
{
    const size_t tiles = (size_t)device->pass.tiles_across * device->pass.tiles_down;

    tb_jobs_for(device->jobs, device->chunk_count, 1, run_chunks, device);
    tb_jobs_for(device->jobs, tiles, 1, run_tiles, device);
    device->pass.cleared = true;
    device->chunk_count = 0;
}

static void add_chunk(soft_device *device, const soft_draw *draw, uint64_t first, uint32_t count)
{
    if (device->chunk_count == device->chunk_capacity)
    {
        const size_t capacity = device->chunk_capacity == 0 ? 64 : device->chunk_capacity * 2;
        device->chunks =
            (soft_chunk *)tb_realloc_array(device->chunks, capacity, sizeof(*device->chunks));
        for (size_t index = device->chunk_capacity; index < capacity; index++)
        {
            device->chunks[index] = TB_LITERAL(soft_chunk){0};
        }
        device->chunk_capacity = capacity;
    }
    soft_chunk *const chunk = &device->chunks[device->chunk_count];
    chunk->draw = draw;
    chunk->first = first;
    chunk->count = count;
    device->chunk_count++;
}

void tb_soft_flush_pass(soft_device *device)
{
    const size_t draws = tb_array_length(device->draws);

    for (size_t index = 0; index < draws; index++)
    {
        const soft_draw *const draw = TB_ARRAY_AT(device->draws, soft_draw, index);
        for (uint64_t first = 0; first < draw->all; first += CHUNK_PRIMITIVES)
        {
            const uint64_t rest = draw->all - first;
            if (device->chunk_count == CHUNKS_AT_ONCE)
            {
                draw_chunks(device);
            }
            add_chunk(device, draw, first,
                      rest < CHUNK_PRIMITIVES ? (uint32_t)rest : CHUNK_PRIMITIVES);
        }
    }
    if (device->chunk_count > 0 || !device->pass.cleared)
    {
        draw_chunks(device);
    }
    tb_array_clear(device->draws);
}

void tb_soft_release_chunks(soft_device *device)
{
    for (size_t index = 0; index < device->chunk_capacity; index++)
    {
        soft_chunk *const chunk = &device->chunks[index];
        tb_free(chunk->kept);
        tb_free(chunk->triangles);
        tb_free(chunk->starts);
        tb_free(chunk->binned);
    }
    tb_free(device->chunks);
}

/* ---------------------------------------------------------------------------
 * Copies.
 * ------------------------------------------------------------------------- */

/* Copy a region between a texture and a buffer, to the texture or from it. */
static void copy_image(const tb_rhi_texture_copy_ref *copy, bool fill)
{
    const soft_target level =
        tb_soft_target_of((const soft_texture *)copy->texture.object, copy->mip, copy->layer);
    const soft_buffer *const buffer = (const soft_buffer *)copy->buffer;
    const size_t bytes = (size_t)copy->region.width * level.bytes;
    uint8_t *const first =
        level.texels + (size_t)copy->region.y * level.pitch + (size_t)copy->region.x * level.bytes;

    for (uint32_t row = 0; row < copy->region.height; row++)
    {
        uint8_t *const texels = first + (size_t)row * level.pitch;
        uint8_t *const packed = buffer->bytes + copy->offset + (size_t)row * copy->row_pitch;
        memcpy(fill ? texels : packed, fill ? packed : texels, bytes);
    }
}

static void copy_buffer(const soft_buffer_copy *copy)
{
    memmove(copy->dest->bytes + copy->dest_offset, copy->source.buffer->bytes + copy->source.offset,
            (size_t)copy->bytes);
}

static void stamp(const soft_stamp *to)
{
    const uint64_t now = tb_platform_clock_nanoseconds();

    memcpy(to->buffer->bytes + to->offset, &now, sizeof(now));
}

/* ---------------------------------------------------------------------------
 * Submissions.
 * ------------------------------------------------------------------------- */

static void execute(soft_device *device, const soft_list *list, const soft_command *command)
{
    switch (command->operation)
    {
    case SOFT_BEGIN_PASS:
        begin_pass(device, &command->data.pass);
        break;
    case SOFT_END_PASS:
        tb_soft_flush_pass(device);
        break;
    case SOFT_VIEWPORT:
        device->pass.viewport = command->data.viewport;
        break;
    case SOFT_SCISSOR:
        set_scissor(&device->pass, &command->data.scissor);
        break;
    case SOFT_DRAW:
        add_draw(device, list, &command->data.draw);
        break;
    case SOFT_COPY_BUFFER:
        copy_buffer(&command->data.copy);
        break;
    case SOFT_FILL_TEXTURE:
        copy_image(&command->data.image, true);
        break;
    case SOFT_READ_TEXTURE:
        copy_image(&command->data.image, false);
        break;
    case SOFT_STAMP:
        stamp(&command->data.stamp);
        break;
    }
}

tb_rhi_result tb_soft_submit(void *state, void *const *lists, size_t count, uint64_t submission)
{
    soft_device *const device = (soft_device *)state;

    for (size_t index = 0; index < count; index++)
    {
        const soft_list *const list = (const soft_list *)lists[index];
        const size_t commands = tb_array_length(list->commands);
        for (size_t at = 0; at < commands; at++)
        {
            execute(device, list, TB_ARRAY_AT(list->commands, soft_command, at));
        }
        tb_soft_list_discard(device, lists[index]);
    }
    tb_mutex_lock(&device->lock);
    device->completed = submission;
    tb_mutex_unlock(&device->lock);
    return TB_RHI_OK;
}

uint64_t tb_soft_completed(void *state)
{
    soft_device *const device = (soft_device *)state;

    tb_mutex_lock(&device->lock);
    const uint64_t completed = device->completed;
    tb_mutex_unlock(&device->lock);
    return completed;
}

tb_rhi_result tb_soft_wait(void *state, uint64_t submission)
{
    /* A submission is done when it returns. */
    (void)state;
    (void)submission;
    return TB_RHI_OK;
}
