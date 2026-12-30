/* The front of the clipboard, the same on every platform: the contracts,
 * the checks of a format's name and of text, and what a window system
 * without a clipboard answers. Each platform's backend does the rest
 * through its table. */
#include "window.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <string.h>

/* A format's name is a MIME type, or reads like one: printable ASCII
 * without spaces, which every system's own naming of formats can hold. */
static bool tb_clipboard_format_is_valid(const char *format)
{
    const size_t length = tb_str_length(format);

    if (length == 0 || length >= TB_CLIPBOARD_FORMAT_CAPACITY)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        const unsigned char character = (unsigned char)format[index];
        if (character <= 0x20u || character >= 0x7Fu)
        {
            return false;
        }
    }
    return true;
}

/* Text is UTF-8 with no NUL inside it: Windows ends text at its first NUL,
 * so text with one would not come back whole everywhere. */
static bool tb_clipboard_text_is_valid(const char *text, size_t length)
{
    size_t error = 0;

    return tb_utf8_validate(text, length, &error) && memchr(text, '\0', length) == NULL;
}

static tb_clipboard_result tb_clipboard_check_items(const tb_clipboard_item *items, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        const tb_clipboard_item *const item = &items[index];
        TB_ASSERT(item->format != NULL);
        TB_ASSERT(item->bytes != NULL || item->length == 0);
        if (!tb_clipboard_format_is_valid(item->format))
        {
            return TB_CLIPBOARD_INVALID;
        }
        if (tb_str_equal(item->format, TB_CLIPBOARD_TEXT) && item->length > 0 &&
            !tb_clipboard_text_is_valid((const char *)item->bytes, item->length))
        {
            return TB_CLIPBOARD_INVALID;
        }
        for (size_t before = 0; before < index; before++)
        {
            if (tb_str_equal(items[before].format, item->format))
            {
                return TB_CLIPBOARD_INVALID;
            }
        }
    }
    return TB_CLIPBOARD_OK;
}

static void tb_clipboard_check_id(tb_clipboard_id id)
{
    TB_ASSERT_MSG((unsigned)id <= TB_CLIPBOARD_PRIMARY, "the clipboard is a tb_clipboard_id");
    (void)id;
}

tb_clipboard_result tb_clipboard_query(tb_window_system *system, tb_clipboard_id id,
                                       const char *format)
{
    TB_ASSERT(system != NULL);
    TB_ASSERT(format != NULL);
    tb_clipboard_check_id(id);
    if (!tb_clipboard_format_is_valid(format))
    {
        return TB_CLIPBOARD_INVALID;
    }
    if (system->clipboard == NULL)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    return system->clipboard->query(system, id, format);
}

tb_clipboard_result tb_clipboard_read(tb_window_system *system, tb_clipboard_id id,
                                      const char *format, void **bytes, size_t *length)
{
    tb_clipboard_result result = TB_CLIPBOARD_OK;
    void *content = NULL;
    size_t content_length = 0;

    TB_ASSERT(system != NULL);
    TB_ASSERT(format != NULL);
    TB_ASSERT(bytes != NULL);
    TB_ASSERT(length != NULL);
    tb_clipboard_check_id(id);
    *bytes = NULL;
    *length = 0;
    if (!tb_clipboard_format_is_valid(format))
    {
        return TB_CLIPBOARD_INVALID;
    }
    if (system->clipboard == NULL)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    result = system->clipboard->read(system, id, format, &content, &content_length);
    if (result != TB_CLIPBOARD_OK)
    {
        return result;
    }
    if (tb_str_equal(format, TB_CLIPBOARD_TEXT))
    {
        const char *const text = (const char *)content;
        size_t error = 0;
        /* A program may count the NUL that ends its text as part of it. */
        const void *const end = memchr(text, '\0', content_length);
        if (end != NULL)
        {
            content_length = (size_t)((const char *)end - text);
        }
        if (!tb_utf8_validate(text, content_length, &error))
        {
            tb_free(content);
            return TB_CLIPBOARD_INVALID;
        }
    }
    *bytes = content;
    *length = content_length;
    return TB_CLIPBOARD_OK;
}

tb_clipboard_result tb_clipboard_write(tb_window_system *system, tb_clipboard_id id,
                                       const tb_clipboard_item *items, size_t count)
{
    tb_clipboard_result result = TB_CLIPBOARD_OK;

    TB_ASSERT(system != NULL);
    TB_ASSERT(items != NULL || count == 0);
    tb_clipboard_check_id(id);
    result = tb_clipboard_check_items(items, count);
    if (result != TB_CLIPBOARD_OK)
    {
        return result;
    }
    if (system->clipboard == NULL)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    return system->clipboard->write(system, id, items, count);
}

uint64_t tb_clipboard_change_count(tb_window_system *system, tb_clipboard_id id)
{
    TB_ASSERT(system != NULL);
    tb_clipboard_check_id(id);
    if (system->clipboard == NULL)
    {
        return 0;
    }
    return system->clipboard->change_count(system, id);
}
