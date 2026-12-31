#include "counting_allocator.h"

#include "badger/assert.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* What marks the header of a live block of a counting allocator. */
#define TB_COUNTING_MAGIC UINT64_C(0x626c6f636b6c6976)
/* What it becomes when the block is released, so that a second release, or
 * a resize after it, is seen where a sanitizer is not watching. */
#define TB_COUNTING_RELEASED UINT64_C(0x72656c6561736564)
/* The least a header takes: a multiple of every alignment up to it. */
#define TB_COUNTING_HEADER_SIZE ((size_t)32)

/* What is kept before each block. */
typedef struct tb_counting_header
{
    uint64_t magic;
    size_t size;      /* the size the block was last given */
    size_t alignment; /* the alignment it was allocated with */
    const tb_counting_allocator *owner;
} tb_counting_header;

TB_STATIC_ASSERT(sizeof(tb_counting_header) <= TB_COUNTING_HEADER_SIZE, "a header fits its room");

static void tb_counting_report(tb_counting_allocator *counting, const char *violation)
{
    tb_mutex_lock(&counting->lock);
    if (counting->violation_count == 0)
    {
        counting->first_violation = violation;
    }
    counting->violation_count++;
    tb_mutex_unlock(&counting->lock);
}

static bool tb_counting_is_power_of_two(size_t value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

/* The bytes before a block of an alignment that hold its header: at least
 * the header's, and a multiple of the alignment, so the block keeps it. */
static size_t tb_counting_header_size(size_t alignment)
{
    if (alignment > TB_COUNTING_HEADER_SIZE)
    {
        return alignment;
    }
    return TB_COUNTING_HEADER_SIZE;
}

/* The alignment the heap is asked for: the block's, and the header's. */
static size_t tb_counting_heap_alignment(size_t alignment)
{
    if (alignment < TB_ALIGN_OF(tb_counting_header))
    {
        return TB_ALIGN_OF(tb_counting_header);
    }
    return alignment;
}

static tb_counting_header tb_counting_read(const void *memory)
{
    tb_counting_header header = {0};

    memcpy(&header, (const unsigned char *)memory - TB_COUNTING_HEADER_SIZE, sizeof(header));
    return header;
}

static void tb_counting_write(void *memory, const tb_counting_header *header)
{
    memcpy((unsigned char *)memory - TB_COUNTING_HEADER_SIZE, header, sizeof(*header));
}

/* A new block from the heap, with its header; NULL when the heap has none. */
static void *tb_counting_new(tb_counting_allocator *counting, size_t size, size_t alignment)
{
    const tb_allocator heap = tb_allocator_heap();
    const size_t header_size = tb_counting_header_size(alignment);
    const tb_counting_header header = {
        .magic = TB_COUNTING_MAGIC, .size = size, .alignment = alignment, .owner = counting};
    unsigned char *whole = NULL;

    if (size > SIZE_MAX - header_size)
    {
        return NULL;
    }
    whole = (unsigned char *)tb_allocator_try_alloc(&heap, header_size + size,
                                                    tb_counting_heap_alignment(alignment));
    if (whole == NULL)
    {
        return NULL;
    }
    tb_counting_write(whole + header_size, &header);
    return whole + header_size;
}

static void tb_counting_delete(void *memory, const tb_counting_header *header)
{
    const tb_allocator heap = tb_allocator_heap();
    const size_t header_size = tb_counting_header_size(header->alignment);
    tb_counting_header released = *header;

    released.magic = TB_COUNTING_RELEASED;
    tb_counting_write(memory, &released);
    tb_allocator_free(&heap, (unsigned char *)memory - header_size, header_size + header->size,
                      tb_counting_heap_alignment(header->alignment));
}

/* Check a block that is resized or released against its header. false when
 * it is not a live block of this allocator, and must not be touched. */
static bool tb_counting_check(tb_counting_allocator *counting, const tb_counting_header *header,
                              size_t old_size, size_t alignment)
{
    if (header->magic == TB_COUNTING_RELEASED)
    {
        tb_counting_report(counting, "a block was resized or released after it was released");
        return false;
    }
    if (header->magic != TB_COUNTING_MAGIC || header->owner != counting)
    {
        tb_counting_report(counting,
                           "a block was resized or released that this allocator does not own");
        return false;
    }
    if (header->size != old_size)
    {
        tb_counting_report(counting,
                           "a block was resized or released with a size it was not given");
    }
    if (header->alignment != alignment)
    {
        tb_counting_report(counting,
                           "a block was resized or released with an alignment it was not given");
    }
    return true;
}

static void tb_counting_note_bytes(tb_counting_allocator *counting)
{
    if (counting->live_byte_count > counting->peak_byte_count)
    {
        counting->peak_byte_count = counting->live_byte_count;
    }
}

static void *tb_counting_function(void *context, void *memory, size_t old_size, size_t new_size,
                                  size_t alignment)
{
    tb_counting_allocator *const counting = (tb_counting_allocator *)context;
    tb_counting_header header = {0};
    void *replacement = NULL;
    size_t kept_size = 0;

    if (!tb_counting_is_power_of_two(alignment))
    {
        tb_counting_report(counting, "an alignment was not a power of two");
        return NULL;
    }
    if (memory == NULL && (new_size == 0 || old_size != 0))
    {
        tb_counting_report(counting, "a request without a block was not a plain allocation");
        return NULL;
    }
    if (memory != NULL)
    {
        header = tb_counting_read(memory);
        if (!tb_counting_check(counting, &header, old_size, alignment))
        {
            return NULL;
        }
    }
    /* The header, not the caller, says how the block was really allocated. */
    if (new_size == 0)
    {
        tb_mutex_lock(&counting->lock);
        counting->release_count++;
        counting->live_block_count--;
        counting->live_byte_count -= header.size;
        tb_mutex_unlock(&counting->lock);
        tb_counting_delete(memory, &header);
        return NULL;
    }
    /* A resized block always moves, so that a pointer kept into the old one
     * is an invalid access and not a lucky one. */
    replacement =
        tb_counting_new(counting, new_size, memory != NULL ? header.alignment : alignment);
    if (replacement == NULL)
    {
        return NULL;
    }
    tb_mutex_lock(&counting->lock);
    if (memory == NULL)
    {
        counting->allocation_count++;
        counting->live_block_count++;
    }
    else
    {
        counting->reallocation_count++;
        counting->live_byte_count -= header.size;
    }
    counting->live_byte_count += new_size;
    tb_counting_note_bytes(counting);
    tb_mutex_unlock(&counting->lock);
    if (memory != NULL)
    {
        kept_size = header.size < new_size ? header.size : new_size;
        memcpy(replacement, memory, kept_size);
        tb_counting_delete(memory, &header);
    }
    return replacement;
}

tb_allocator tb_counting_allocator_start(tb_counting_allocator *counting)
{
    const tb_allocator allocator = {.function = tb_counting_function, .context = counting};

    memset(counting, 0, sizeof(*counting));
    counting->first_violation = "none";
    return allocator;
}

size_t tb_counting_allocator_live(tb_counting_allocator *counting)
{
    size_t count = 0;

    tb_mutex_lock(&counting->lock);
    count = counting->live_block_count;
    tb_mutex_unlock(&counting->lock);
    return count;
}

size_t tb_counting_allocator_live_bytes(tb_counting_allocator *counting)
{
    size_t count = 0;

    tb_mutex_lock(&counting->lock);
    count = counting->live_byte_count;
    tb_mutex_unlock(&counting->lock);
    return count;
}

size_t tb_counting_allocator_made(tb_counting_allocator *counting)
{
    size_t count = 0;

    tb_mutex_lock(&counting->lock);
    count = counting->allocation_count + counting->reallocation_count;
    tb_mutex_unlock(&counting->lock);
    return count;
}

size_t tb_counting_allocator_released(tb_counting_allocator *counting)
{
    size_t count = 0;

    tb_mutex_lock(&counting->lock);
    count = counting->release_count;
    tb_mutex_unlock(&counting->lock);
    return count;
}

const char *tb_counting_allocator_violation(tb_counting_allocator *counting)
{
    const char *violation = NULL;

    tb_mutex_lock(&counting->lock);
    violation = counting->first_violation;
    tb_mutex_unlock(&counting->lock);
    return violation;
}
