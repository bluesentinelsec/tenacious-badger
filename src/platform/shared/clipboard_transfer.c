/* What the clipboards of X11 and Wayland share: see clipboard_transfer.h. */
#include "clipboard_transfer.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <stdint.h>
#include <string.h>

/* The first size of a transfer's buffer. */
#define TB_CLIPBOARD_INCOMING_FIRST 4096u

/* ---------------------------------------------------------------------------
 * Targets.
 * ------------------------------------------------------------------------- */

/* Text's names, the best first: the two that say UTF-8, then the one that
 * does not say, which today's programs fill with UTF-8, then ICCCM's
 * Latin-1, then the one whose holder chooses. */
static const char *const tb_clipboard_text_targets[] = {
    "UTF8_STRING", TB_CLIPBOARD_TEXT, "text/plain", "STRING", "TEXT",
};

size_t tb_clipboard_text_target_count(void)
{
    return sizeof(tb_clipboard_text_targets) / sizeof(tb_clipboard_text_targets[0]);
}

const char *tb_clipboard_text_target(size_t index)
{
    TB_ASSERT(index < tb_clipboard_text_target_count());
    return tb_clipboard_text_targets[index];
}

bool tb_clipboard_target_is_text(const char *target)
{
    for (size_t index = 0; index < tb_clipboard_text_target_count(); index++)
    {
        if (tb_str_equal(tb_clipboard_text_targets[index], target))
        {
            return true;
        }
    }
    return false;
}

bool tb_clipboard_target_is_latin1(const char *target)
{
    return tb_str_equal(target, "STRING");
}

static size_t tb_clipboard_find_target(const char *name, const char *const *offered, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        if (offered[index] != NULL && tb_str_equal(offered[index], name))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

size_t tb_clipboard_choose_target(const char *format, const char *const *offered, size_t count)
{
    if (!tb_clipboard_target_is_text(format))
    {
        return tb_clipboard_find_target(format, offered, count);
    }
    for (size_t index = 0; index < tb_clipboard_text_target_count(); index++)
    {
        const size_t found =
            tb_clipboard_find_target(tb_clipboard_text_targets[index], offered, count);
        if (found != SIZE_MAX)
        {
            return found;
        }
    }
    return SIZE_MAX;
}

char *tb_clipboard_latin1_to_utf8(const void *bytes, size_t length, size_t *converted)
{
    const unsigned char *const source = (const unsigned char *)bytes;
    /* A Latin-1 character is two bytes of UTF-8 at most. */
    char *const text = (char *)tb_malloc(length * 2u + 1u);
    size_t written = 0;

    for (size_t index = 0; index < length; index++)
    {
        const unsigned char character = source[index];
        if (character < 0x80u)
        {
            text[written] = (char)character;
            written++;
            continue;
        }
        text[written] = (char)(0xC0u | (character >> 6));
        text[written + 1] = (char)(0x80u | (character & 0x3Fu));
        written += 2;
    }
    text[written] = '\0';
    *converted = written;
    return text;
}

char *tb_clipboard_utf8_to_latin1(const char *text, size_t length, size_t *converted)
{
    /* A character of UTF-8 is one byte of Latin-1 at most. */
    char *const bytes = (char *)tb_malloc(length + 1u);
    size_t written = 0;
    size_t offset = 0;

    while (offset < length)
    {
        uint32_t scalar = 0;
        size_t next = 0;
        if (!tb_utf8_decode(text, length, offset, &scalar, &next))
        {
            /* A byte that begins no character is skipped. */
            offset++;
            continue;
        }
        bytes[written] = scalar <= 0xFFu ? (char)(unsigned char)scalar : '?';
        written++;
        offset = next;
    }
    bytes[written] = '\0';
    *converted = written;
    return bytes;
}

/* ---------------------------------------------------------------------------
 * The store.
 * ------------------------------------------------------------------------- */

/* A copy of bytes with a NUL after it. */
static void *tb_clipboard_copy(const void *bytes, size_t length)
{
    char *const copy = (char *)tb_malloc(length + 1u);

    if (length > 0)
    {
        memcpy(copy, bytes, length);
    }
    copy[length] = '\0';
    return copy;
}

void tb_clipboard_store_clear(tb_clipboard_store *store)
{
    for (size_t index = 0; index < store->count; index++)
    {
        tb_free(store->items[index].format);
        tb_free(store->items[index].bytes);
    }
    tb_free(store->items);
    *store = TB_LITERAL(tb_clipboard_store){0};
}

void tb_clipboard_store_set(tb_clipboard_store *store, const tb_clipboard_item *items, size_t count)
{
    tb_clipboard_store_clear(store);
    if (count == 0)
    {
        return;
    }
    store->items = (tb_clipboard_stored *)tb_calloc(count, sizeof(tb_clipboard_stored));
    store->count = count;
    for (size_t index = 0; index < count; index++)
    {
        store->items[index].format = tb_str_dup(NULL, items[index].format);
        store->items[index].bytes = tb_clipboard_copy(items[index].bytes, items[index].length);
        store->items[index].length = items[index].length;
    }
}

const tb_clipboard_stored *tb_clipboard_store_find(const tb_clipboard_store *store,
                                                   const char *target)
{
    const bool text = tb_clipboard_target_is_text(target);

    for (size_t index = 0; index < store->count; index++)
    {
        const tb_clipboard_stored *const item = &store->items[index];
        if (tb_str_equal(item->format, target) ||
            (text && tb_str_equal(item->format, TB_CLIPBOARD_TEXT)))
        {
            return item;
        }
    }
    return NULL;
}

tb_clipboard_result tb_clipboard_store_query(const tb_clipboard_store *store, const char *format)
{
    if (store->count == 0)
    {
        return TB_CLIPBOARD_EMPTY;
    }
    return tb_clipboard_store_find(store, format) != NULL ? TB_CLIPBOARD_OK
                                                          : TB_CLIPBOARD_NO_FORMAT;
}

tb_clipboard_result tb_clipboard_store_read(const tb_clipboard_store *store, const char *format,
                                            void **bytes, size_t *length)
{
    const tb_clipboard_stored *const item = tb_clipboard_store_find(store, format);

    if (item == NULL)
    {
        return tb_clipboard_store_query(store, format);
    }
    *bytes = tb_clipboard_copy(item->bytes, item->length);
    *length = item->length;
    return TB_CLIPBOARD_OK;
}

void *tb_clipboard_store_serve(const tb_clipboard_store *store, const char *target, size_t *length)
{
    const tb_clipboard_stored *const item = tb_clipboard_store_find(store, target);

    *length = 0;
    if (item == NULL)
    {
        return NULL;
    }
    if (tb_clipboard_target_is_latin1(target) && tb_str_equal(item->format, TB_CLIPBOARD_TEXT))
    {
        return tb_clipboard_utf8_to_latin1((const char *)item->bytes, item->length, length);
    }
    *length = item->length;
    return tb_clipboard_copy(item->bytes, item->length);
}

/* ---------------------------------------------------------------------------
 * Content that arrives.
 * ------------------------------------------------------------------------- */

void tb_clipboard_incoming_free(tb_clipboard_incoming *incoming)
{
    tb_free(incoming->bytes);
    incoming->bytes = NULL;
    incoming->length = 0;
    incoming->capacity = 0;
}

void tb_clipboard_incoming_begin(tb_clipboard_incoming *incoming, size_t limit)
{
    tb_clipboard_incoming_free(incoming);
    incoming->state = TB_CLIPBOARD_INCOMING_WAITING;
    incoming->limit = limit;
}

void tb_clipboard_incoming_append(tb_clipboard_incoming *incoming, const void *bytes, size_t length)
{
    size_t needed = 0;

    if (tb_clipboard_incoming_finished(incoming))
    {
        return;
    }
    if (length > incoming->limit || incoming->length > incoming->limit - length)
    {
        tb_clipboard_incoming_free(incoming);
        incoming->state = TB_CLIPBOARD_INCOMING_TOO_LARGE;
        return;
    }
    /* One byte more, for the NUL that follows what is taken. */
    needed = incoming->length + length + 1u;
    if (needed > incoming->capacity)
    {
        size_t capacity =
            incoming->capacity != 0 ? incoming->capacity : TB_CLIPBOARD_INCOMING_FIRST;
        while (capacity < needed)
        {
            capacity = capacity <= SIZE_MAX / 2u ? capacity * 2u : needed;
        }
        incoming->bytes = (char *)tb_realloc(incoming->bytes, capacity);
        incoming->capacity = capacity;
    }
    if (length > 0)
    {
        memcpy(incoming->bytes + incoming->length, bytes, length);
    }
    incoming->length += length;
}

void tb_clipboard_incoming_end(tb_clipboard_incoming *incoming)
{
    if (tb_clipboard_incoming_finished(incoming))
    {
        return;
    }
    /* Content of no bytes still has the NUL after it. */
    tb_clipboard_incoming_append(incoming, NULL, 0);
    incoming->state = TB_CLIPBOARD_INCOMING_DONE;
}

void tb_clipboard_incoming_answer(tb_clipboard_incoming *incoming, bool refused, bool in_parts,
                                  const void *bytes, size_t length)
{
    if (incoming->state != TB_CLIPBOARD_INCOMING_WAITING)
    {
        return;
    }
    if (refused)
    {
        incoming->state = TB_CLIPBOARD_INCOMING_REFUSED;
        return;
    }
    if (in_parts)
    {
        incoming->state = TB_CLIPBOARD_INCOMING_PARTS;
        return;
    }
    tb_clipboard_incoming_append(incoming, bytes, length);
    tb_clipboard_incoming_end(incoming);
}

void tb_clipboard_incoming_part(tb_clipboard_incoming *incoming, const void *bytes, size_t length)
{
    if (incoming->state != TB_CLIPBOARD_INCOMING_PARTS)
    {
        return;
    }
    if (length == 0)
    {
        tb_clipboard_incoming_end(incoming);
        return;
    }
    tb_clipboard_incoming_append(incoming, bytes, length);
}

bool tb_clipboard_incoming_finished(const tb_clipboard_incoming *incoming)
{
    return incoming->state == TB_CLIPBOARD_INCOMING_DONE ||
           incoming->state == TB_CLIPBOARD_INCOMING_REFUSED ||
           incoming->state == TB_CLIPBOARD_INCOMING_TOO_LARGE;
}

void *tb_clipboard_incoming_take(tb_clipboard_incoming *incoming, size_t *length)
{
    void *bytes = NULL;

    *length = 0;
    if (incoming->state != TB_CLIPBOARD_INCOMING_DONE)
    {
        return NULL;
    }
    bytes = incoming->bytes;
    incoming->bytes[incoming->length] = '\0';
    *length = incoming->length;
    incoming->bytes = NULL;
    incoming->length = 0;
    incoming->capacity = 0;
    incoming->state = TB_CLIPBOARD_INCOMING_WAITING;
    return bytes;
}
