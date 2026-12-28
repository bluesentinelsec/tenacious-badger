/* The software backend's command lists: commands recorded into memory on any thread,
 * which a submission runs (soft_replay.c). */
#include "soft_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"

void *tb_soft_list_begin(void *state)
{
    (void)state;
    soft_list *const list = TB_NEW(soft_list);
    list->commands = TB_ARRAY_CREATE(NULL, soft_command);
    list->pushes = TB_ARRAY_CREATE(NULL, soft_push);
    list->push_fresh = true;
    return list;
}

void tb_soft_list_discard(void *state, void *object)
{
    soft_list *const list = object;

    (void)state;
    tb_array_destroy(list->commands);
    tb_array_destroy(list->pushes);
    tb_free(list);
}

static void record(void *object, const soft_command *command)
{
    soft_list *const list = object;

    (void)tb_array_push(list->commands, command);
}

void tb_soft_cmd_barriers(void *list, const tb_rhi_barrier_ref *barriers, size_t count)
{
    /* A command is done before the next begins. */
    (void)list;
    (void)barriers;
    (void)count;
}

void tb_soft_cmd_begin_pass(void *list, const tb_rhi_pass_ref *pass)
{
    record(list, &(soft_command){.operation = SOFT_BEGIN_PASS, .data.pass = *pass});
}

void tb_soft_cmd_end_pass(void *list)
{
    record(list, &(soft_command){.operation = SOFT_END_PASS});
}

void tb_soft_cmd_viewport(void *list, float x, float y, float width, float height, float near_depth,
                          float far_depth)
{
    record(list, &(soft_command){.operation = SOFT_VIEWPORT,
                                 .data.viewport = {x, y, width, height, near_depth, far_depth}});
}

void tb_soft_cmd_scissor(void *list, tb_rhi_rect rect)
{
    record(list, &(soft_command){.operation = SOFT_SCISSOR, .data.scissor = rect});
}

void tb_soft_cmd_pipeline(void *object, void *pipeline, bool compute)
{
    soft_list *const list = object;

    TB_ASSERT(!compute);
    (void)compute;
    list->state.pipeline = pipeline;
}

void tb_soft_cmd_push_constants(void *object, const void *data, size_t size)
{
    soft_list *const list = object;

    if (memcmp(list->push.bytes, data, size) != 0)
    {
        memcpy(list->push.bytes, data, size);
        list->push_fresh = true;
    }
}

void tb_soft_cmd_constant_buffer(void *object, uint32_t slot, void *buffer, uint64_t offset)
{
    soft_list *const list = object;

    list->state.constants[slot] = (soft_range){buffer, offset};
}

void tb_soft_cmd_vertex_buffer(void *object, uint32_t slot, void *buffer, uint64_t offset,
                               uint64_t size, uint32_t stride)
{
    soft_list *const list = object;

    (void)size;
    (void)stride;
    list->state.vertices[slot] = (soft_range){buffer, offset};
}

void tb_soft_cmd_index_buffer(void *object, void *buffer, uint64_t offset, uint64_t size,
                              tb_rhi_format format)
{
    soft_list *const list = object;

    (void)size;
    list->state.indices = (soft_range){buffer, offset};
    list->state.index_format = format;
}

/* The bindings of a draw recorded now. */
static soft_draw_state bindings(soft_list *list)
{
    if (list->push_fresh)
    {
        list->state.push = (uint32_t)tb_array_length(list->pushes);
        (void)tb_array_push(list->pushes, &list->push);
        list->push_fresh = false;
    }
    return list->state;
}

void tb_soft_cmd_draw(void *list, uint32_t vertices, uint32_t instances, uint32_t first_vertex,
                      uint32_t first_instance)
{
    record(list, &(soft_command){.operation = SOFT_DRAW,
                                 .data.draw = {.state = bindings(list),
                                               .count = vertices,
                                               .instances = instances,
                                               .first = first_vertex,
                                               .first_instance = first_instance}});
}

void tb_soft_cmd_draw_indexed(void *list, uint32_t indices, uint32_t instances,
                              uint32_t first_index, int32_t vertex_offset, uint32_t first_instance)
{
    record(list, &(soft_command){.operation = SOFT_DRAW,
                                 .data.draw = {.state = bindings(list),
                                               .count = indices,
                                               .instances = instances,
                                               .first = first_index,
                                               .base = vertex_offset,
                                               .first_instance = first_instance,
                                               .indexed = true}});
}

void tb_soft_cmd_dispatch(void *list, uint32_t x, uint32_t y, uint32_t z)
{
    (void)list;
    (void)x;
    (void)y;
    (void)z;
    TB_ASSERT_MSG(false, "the software renderer has no compute pipelines");
}

void tb_soft_cmd_copy_buffer(void *list, void *dest, uint64_t dest_offset, void *source,
                             uint64_t source_offset, uint64_t size)
{
    record(list, &(soft_command){.operation = SOFT_COPY_BUFFER,
                                 .data.copy = {dest, dest_offset, {source, source_offset}, size}});
}

void tb_soft_cmd_copy_buffer_to_texture(void *list, const tb_rhi_texture_copy_ref *copy)
{
    record(list, &(soft_command){.operation = SOFT_FILL_TEXTURE, .data.image = *copy});
}

void tb_soft_cmd_copy_texture_to_buffer(void *list, const tb_rhi_texture_copy_ref *copy)
{
    record(list, &(soft_command){.operation = SOFT_READ_TEXTURE, .data.image = *copy});
}

void tb_soft_cmd_timestamp(void *list, void *dest, uint64_t dest_offset)
{
    record(list, &(soft_command){.operation = SOFT_STAMP, .data.stamp = {dest, dest_offset}});
}

void tb_soft_cmd_begin_marker(void *list, const char *name)
{
    (void)list;
    (void)name;
}

void tb_soft_cmd_end_marker(void *list)
{
    (void)list;
}
