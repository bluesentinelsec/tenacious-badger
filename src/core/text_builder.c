#include "badger/text_builder.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/size.h"
#include "badger/utf8.h"
#include "memory_internal.h"

#include <stdint.h>
#include <string.h>

/* Text is bytes, so it needs no alignment. */
#define TB_TEXT_BUILDER_ALIGNMENT ((size_t)1)

/* The capacity of a builder's first allocation. A builder is usually made to
 * hold a line or a name, and starting at this many bytes saves the first few
 * doublings without costing much when it holds less. */
#define TB_TEXT_BUILDER_FIRST_CAPACITY ((size_t)32)

/* The largest capacity: one byte of `SIZE_MAX` is the zero byte's. */
#define TB_TEXT_BUILDER_MAXIMUM_CAPACITY (SIZE_MAX - 1)

/* What C string an empty builder gives. */
static const char tb_text_builder_empty[] = "";

/* The allocator to pass to allocator.h: NULL, the heap, for a builder made
 * zero. */
static const tb_allocator *tb_text_builder_allocator(const tb_text_builder *builder)
{
    if (builder->allocator.function == NULL)
    {
        return NULL;
    }
    return &builder->allocator;
}

/* Bytes allocated for a capacity: the text's and the zero byte's. */
static size_t tb_text_builder_size(size_t capacity)
{
    return capacity + 1;
}

/* Copies bytes when there are any; the C library must not be given NULL. */
static void tb_text_builder_move(char *destination, const char *source, size_t length)
{
    if (length > 0)
    {
        memmove(destination, source, length);
    }
}

/* The capacity to grow to so that `required` bytes fit: at least double the
 * capacity now, and at least the first capacity. False when `required` is
 * more than any builder holds. */
static bool tb_text_builder_next_capacity(size_t capacity, size_t required, size_t *next)
{
    size_t grown = {0};

    if (required > TB_TEXT_BUILDER_MAXIMUM_CAPACITY)
    {
        return false;
    }
    if (required < TB_TEXT_BUILDER_FIRST_CAPACITY)
    {
        required = TB_TEXT_BUILDER_FIRST_CAPACITY;
    }
    if (!tb_size_grow(capacity, required, 1, &grown))
    {
        return false;
    }
    if (grown > TB_TEXT_BUILDER_MAXIMUM_CAPACITY)
    {
        grown = TB_TEXT_BUILDER_MAXIMUM_CAPACITY;
    }
    *next = grown;
    return true;
}

/* Grows a builder so that `additional` more bytes fit. When `fail_fast`, a
 * failure ends the process; otherwise it returns false and leaves the builder
 * as it was. */
static bool tb_text_builder_grow(tb_text_builder *builder, size_t additional, bool fail_fast)
{
    const tb_allocator *const allocator = tb_text_builder_allocator(builder);
    size_t required = {0};
    size_t capacity = {0};
    char *bytes = NULL;

    TB_ASSERT(builder != NULL);
    if (builder->bytes != NULL && additional <= builder->capacity - builder->length)
    {
        return true;
    }
    if (!tb_size_add(builder->length, additional, &required) ||
        !tb_text_builder_next_capacity(builder->capacity, required, &capacity))
    {
        if (fail_fast)
        {
            tb_memory_fail(1, SIZE_MAX, TB_TEXT_BUILDER_ALIGNMENT);
        }
        return false;
    }
    if (builder->bytes == NULL)
    {
        bytes = (char *)tb_allocator_try_alloc(allocator, tb_text_builder_size(capacity),
                                               TB_TEXT_BUILDER_ALIGNMENT);
    }
    else
    {
        bytes = (char *)tb_allocator_try_realloc(
            allocator, builder->bytes, tb_text_builder_size(builder->capacity),
            tb_text_builder_size(capacity), TB_TEXT_BUILDER_ALIGNMENT);
    }
    if (bytes == NULL)
    {
        if (fail_fast)
        {
            tb_memory_fail(1, tb_text_builder_size(capacity), TB_TEXT_BUILDER_ALIGNMENT);
        }
        return false;
    }
    bytes[builder->length] = '\0';
    builder->bytes = bytes;
    builder->capacity = capacity;
    return true;
}

/* Sets the length and writes the zero byte after it. */
static void tb_text_builder_set_length(tb_text_builder *builder, size_t length)
{
    builder->length = length;
    if (builder->bytes != NULL)
    {
        builder->bytes[length] = '\0';
    }
}

/* Leaves a builder empty and holding nothing, with its allocator. */
static void tb_text_builder_forget(tb_text_builder *builder)
{
    builder->bytes = NULL;
    builder->length = 0;
    builder->capacity = 0;
}

void tb_text_builder_init(tb_text_builder *builder, const tb_allocator *allocator)
{
    const tb_text_builder empty = TB_TEXT_BUILDER_INIT;

    TB_ASSERT(builder != NULL);
    *builder = empty;
    if (allocator != NULL)
    {
        builder->allocator = *allocator;
    }
}

void tb_text_builder_release(tb_text_builder *builder)
{
    TB_ASSERT(builder != NULL);
    if (builder->bytes == NULL)
    {
        return;
    }
    tb_allocator_free(tb_text_builder_allocator(builder), builder->bytes,
                      tb_text_builder_size(builder->capacity), TB_TEXT_BUILDER_ALIGNMENT);
    tb_text_builder_forget(builder);
}

void tb_text_builder_reserve(tb_text_builder *builder, size_t additional)
{
    (void)tb_text_builder_grow(builder, additional, true);
}

bool tb_text_builder_try_reserve(tb_text_builder *builder, size_t additional)
{
    return tb_text_builder_grow(builder, additional, false);
}

void tb_text_builder_append(tb_text_builder *builder, tb_text text)
{
    uintptr_t first = {0};
    uintptr_t source = {0};
    size_t own_offset = {0};
    bool is_own = false;

    TB_ASSERT(builder != NULL);
    TB_ASSERT(text.bytes != NULL || text.length == 0);
    if (text.length == 0)
    {
        return;
    }
    /* A part of the builder's own text moves when the builder grows, so it is
     * found again by its offset. */
    first = (uintptr_t)builder->bytes;
    source = (uintptr_t)text.bytes;
    is_own = builder->bytes != NULL && source >= first && source <= first + builder->length;
    if (is_own)
    {
        own_offset = (size_t)(source - first);
    }
    tb_text_builder_reserve(builder, text.length);
    if (is_own)
    {
        text.bytes = builder->bytes + own_offset;
    }
    tb_text_builder_move(builder->bytes + builder->length, text.bytes, text.length);
    tb_text_builder_set_length(builder, builder->length + text.length);
}

void tb_text_builder_append_byte(tb_text_builder *builder, char byte)
{
    TB_ASSERT(builder != NULL);
    tb_text_builder_reserve(builder, 1);
    builder->bytes[builder->length] = byte;
    tb_text_builder_set_length(builder, builder->length + 1);
}

bool tb_text_builder_append_scalar(tb_text_builder *builder, uint32_t scalar)
{
    const size_t width = tb_utf8_encoded_size(scalar);

    TB_ASSERT(builder != NULL);
    if (width == 0)
    {
        return false;
    }
    tb_text_builder_reserve(builder, width);
    (void)tb_utf8_encode(scalar, builder->bytes + builder->length, width);
    tb_text_builder_set_length(builder, builder->length + width);
    return true;
}

size_t tb_text_builder_append_format(tb_text_builder *builder, const char *format, ...)
{
    va_list arguments;
    size_t length = {0};

    va_start(arguments, format);
    length = tb_text_builder_append_vformat(builder, format, arguments);
    va_end(arguments);
    return length;
}

size_t tb_text_builder_append_vformat(tb_text_builder *builder, const char *format,
                                      va_list arguments)
{
    va_list attempt;
    size_t spare = {0};
    size_t length = {0};

    TB_ASSERT(builder != NULL);
    TB_ASSERT(format != NULL);
    /* Most text fits in the room the builder has, and is formatted once.
     * Text that does not is measured by the same attempt, the builder grows
     * once, and it is formatted again. */
    if (builder->bytes != NULL)
    {
        spare = tb_text_builder_size(builder->capacity - builder->length);
    }
    va_copy(attempt, arguments);
    length =
        tb_fmt_vbuffer(spare > 0 ? builder->bytes + builder->length : NULL, spare, format, attempt);
    va_end(attempt);
    if (length == 0)
    {
        return 0;
    }
    if (length >= spare)
    {
        tb_text_builder_reserve(builder, length);
        (void)tb_fmt_vbuffer(builder->bytes + builder->length, length + 1, format, arguments);
    }
    tb_text_builder_set_length(builder, builder->length + length);
    return length;
}

/* Counts the occurrences tb_text_builder_replace() replaces, at most
 * `limit`. */
static size_t tb_text_builder_count(tb_text text, tb_text pattern, size_t limit)
{
    size_t count = {0};
    size_t position = {0};

    while (count < limit)
    {
        const size_t found = tb_text_find(text, position, TB_TEXT_END, pattern);

        if (found == TB_TEXT_NOT_FOUND)
        {
            break;
        }
        count++;
        position = found + pattern.length;
    }
    return count;
}

/* Replaces `count` occurrences of a text that starts at `source` in the
 * builder's bytes, writing the result from the start of the bytes. The
 * writing never passes the reading: a caller that grows the text first moves
 * it up by the growth, so that there is room ahead of it. */
static size_t tb_text_builder_rewrite(tb_text_builder *builder, size_t source, size_t length,
                                      tb_text pattern, tb_text replacement, size_t count)
{
    const tb_text text = tb_text_make(builder->bytes + source, length);
    size_t read = {0};
    size_t written = {0};

    for (size_t replaced = 0; replaced < count; replaced++)
    {
        const size_t found = tb_text_find(text, read, TB_TEXT_END, pattern);

        tb_text_builder_move(builder->bytes + written, text.bytes + read, found - read);
        written += found - read;
        tb_text_builder_move(builder->bytes + written, replacement.bytes, replacement.length);
        written += replacement.length;
        read = found + pattern.length;
    }
    tb_text_builder_move(builder->bytes + written, text.bytes + read, length - read);
    return written + length - read;
}

size_t tb_text_builder_replace(tb_text_builder *builder, tb_text pattern, tb_text replacement,
                               size_t limit)
{
    size_t count = {0};
    size_t growth = {0};
    size_t length = {0};

    TB_ASSERT(builder != NULL);
    TB_ASSERT(pattern.bytes != NULL || pattern.length == 0);
    TB_ASSERT(replacement.bytes != NULL || replacement.length == 0);
    TB_ASSERT_MSG(pattern.length > 0, "the empty pattern cannot be replaced");
    count = tb_text_builder_count(tb_text_builder_text(builder), pattern, limit);
    if (count == 0)
    {
        return 0;
    }
    if (replacement.length <= pattern.length)
    {
        length = tb_text_builder_rewrite(builder, 0, builder->length, pattern, replacement, count);
        tb_text_builder_set_length(builder, length);
        return count;
    }
    if (!tb_size_multiply(count, replacement.length - pattern.length, &growth))
    {
        tb_memory_fail(count, replacement.length - pattern.length, TB_TEXT_BUILDER_ALIGNMENT);
    }
    tb_text_builder_reserve(builder, growth);
    tb_text_builder_move(builder->bytes + growth, builder->bytes, builder->length);
    length = tb_text_builder_rewrite(builder, growth, builder->length, pattern, replacement, count);
    tb_text_builder_set_length(builder, length);
    return count;
}

void tb_text_builder_truncate(tb_text_builder *builder, size_t length)
{
    TB_ASSERT(builder != NULL);
    TB_ASSERT_MSG(length <= builder->length, "a builder is truncated to at most its length");
    tb_text_builder_set_length(builder, length);
}

tb_text tb_text_builder_text(const tb_text_builder *builder)
{
    TB_ASSERT(builder != NULL);
    return tb_text_make(builder->bytes, builder->length);
}

const char *tb_text_builder_cstr(const tb_text_builder *builder)
{
    TB_ASSERT(builder != NULL);
    if (builder->bytes == NULL)
    {
        return tb_text_builder_empty;
    }
    return builder->bytes;
}

/* Shrinks the builder's bytes to `size` and hands them over. */
static char *tb_text_builder_hand_over(tb_text_builder *builder, size_t size)
{
    const tb_allocator *const allocator = tb_text_builder_allocator(builder);
    char *bytes = NULL;

    if (builder->bytes == NULL)
    {
        bytes = (char *)tb_allocator_alloc(allocator, size, TB_TEXT_BUILDER_ALIGNMENT);
    }
    else
    {
        bytes = (char *)tb_allocator_realloc(allocator, builder->bytes,
                                             tb_text_builder_size(builder->capacity), size,
                                             TB_TEXT_BUILDER_ALIGNMENT);
    }
    tb_text_builder_forget(builder);
    return bytes;
}

tb_text tb_text_builder_finish(tb_text_builder *builder)
{
    size_t length = {0};

    TB_ASSERT(builder != NULL);
    length = builder->length;
    if (length == 0)
    {
        tb_text_builder_release(builder);
        return tb_text_make(NULL, 0);
    }
    return tb_text_make(tb_text_builder_hand_over(builder, length), length);
}

char *tb_text_builder_finish_cstr(tb_text_builder *builder, size_t *length)
{
    size_t text_length = {0};
    char *string = NULL;

    TB_ASSERT(builder != NULL);
    text_length = builder->length;
    string = tb_text_builder_hand_over(builder, text_length + 1);
    string[text_length] = '\0';
    if (length != NULL)
    {
        *length = text_length;
    }
    return string;
}
