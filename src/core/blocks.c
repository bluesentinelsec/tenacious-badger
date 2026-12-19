#include "blocks.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/size.h"
#include "badger/str.h"
#include "memory_internal.h"

#include <string.h>

/* The header holds the size the subsystem asked for, and is as large as the
 * alignment so that the block after it keeps that alignment. */
TB_STATIC_ASSERT(TB_BLOCKS_HEADER >= sizeof(size_t), "a block's header holds its size");
TB_STATIC_ASSERT(TB_BLOCKS_HEADER % TB_BLOCKS_ALIGNMENT == 0, "a block keeps its alignment");

tb_blocks tb_blocks_make(const tb_allocator *allocator)
{
    const tb_allocator heap = tb_allocator_heap();
    tb_blocks blocks = {0};

    blocks.allocator = tb_allocator_resolve(allocator);
    blocks.sized =
        blocks.allocator.function != heap.function || blocks.allocator.context != heap.context;
    return blocks;
}

/* Every size the allocator sees for a block is at least 1, as memory.h
 * serves a request for 0. */
static size_t tb_blocks_at_least_one(size_t size)
{
    if (size == 0)
    {
        return 1;
    }
    return size;
}

static size_t tb_blocks_size_of(const void *memory)
{
    size_t size = 0;

    memcpy(&size, (const unsigned char *)memory - TB_BLOCKS_HEADER, sizeof(size));
    return size;
}

/* A sized block allocated, or one resized; never NULL. */
static void *tb_blocks_resize_sized(const tb_blocks *blocks, void *memory, size_t size)
{
    const size_t wanted = tb_blocks_at_least_one(size);
    unsigned char *header = NULL;
    unsigned char *resized = NULL;
    size_t old_total = 0;
    size_t new_total = 0;

    if (!tb_size_add(wanted, TB_BLOCKS_HEADER, &new_total))
    {
        tb_memory_fail(1, wanted, TB_BLOCKS_ALIGNMENT);
    }
    if (memory != NULL)
    {
        header = (unsigned char *)memory - TB_BLOCKS_HEADER;
        old_total = tb_blocks_size_of(memory) + TB_BLOCKS_HEADER;
    }
    resized = blocks->allocator.function(blocks->allocator.context, header, old_total, new_total,
                                         TB_BLOCKS_ALIGNMENT);
    if (resized == NULL)
    {
        tb_memory_fail(1, wanted, TB_BLOCKS_ALIGNMENT);
    }
    memcpy(resized, &wanted, sizeof(wanted));
    return resized + TB_BLOCKS_HEADER;
}

void *tb_blocks_alloc(const tb_blocks *blocks, size_t size)
{
    if (!blocks->sized)
    {
        return tb_malloc(size);
    }
    return tb_blocks_resize_sized(blocks, NULL, size);
}

void *tb_blocks_calloc(const tb_blocks *blocks, size_t count, size_t size)
{
    void *memory = NULL;
    size_t total = 0;

    if (!blocks->sized)
    {
        return tb_calloc(count, size);
    }
    if (!tb_size_multiply(tb_blocks_at_least_one(count), tb_blocks_at_least_one(size), &total))
    {
        tb_memory_fail(count, size, TB_BLOCKS_ALIGNMENT);
    }
    memory = tb_blocks_resize_sized(blocks, NULL, total);
    memset(memory, 0, total);
    return memory;
}

void *tb_blocks_realloc(const tb_blocks *blocks, void *memory, size_t size)
{
    if (!blocks->sized)
    {
        return tb_realloc(memory, size);
    }
    return tb_blocks_resize_sized(blocks, memory, size);
}

void *tb_blocks_realloc_array(const tb_blocks *blocks, void *memory, size_t count, size_t size)
{
    size_t total = 0;

    if (!blocks->sized)
    {
        return tb_realloc_array(memory, count, size);
    }
    if (!tb_size_multiply(tb_blocks_at_least_one(count), tb_blocks_at_least_one(size), &total))
    {
        tb_memory_fail(count, size, TB_BLOCKS_ALIGNMENT);
    }
    return tb_blocks_resize_sized(blocks, memory, total);
}

void tb_blocks_free(const tb_blocks *blocks, void *memory)
{
    if (!blocks->sized)
    {
        tb_free(memory);
        return;
    }
    if (memory == NULL)
    {
        return;
    }
    (void)blocks->allocator.function(
        blocks->allocator.context, (unsigned char *)memory - TB_BLOCKS_HEADER,
        tb_blocks_size_of(memory) + TB_BLOCKS_HEADER, 0, TB_BLOCKS_ALIGNMENT);
}

char *tb_blocks_copy_text(const tb_blocks *blocks, const char *bytes, size_t length)
{
    char *copy = NULL;
    size_t size = 0;

    if (!tb_size_add(length, 1, &size))
    {
        tb_memory_fail(1, length, TB_BLOCKS_ALIGNMENT);
    }
    copy = tb_blocks_alloc(blocks, size);
    if (length > 0)
    {
        memcpy(copy, bytes, length);
    }
    copy[length] = '\0';
    return copy;
}

char *tb_blocks_copy_string(const tb_blocks *blocks, const char *string)
{
    return tb_blocks_copy_text(blocks, string, tb_str_length(string));
}
