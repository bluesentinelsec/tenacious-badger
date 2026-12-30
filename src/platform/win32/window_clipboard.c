/* Windows: the clipboard, through user32, which the toolchain links by
 * default.
 *
 * A program opens the clipboard, reads or replaces what it holds, and closes
 * it; while one program has it open no other can, so opening is tried again
 * for a short while before the call reports that the clipboard is busy.
 * Windows takes over each block of memory it is given, so what is written
 * outlives the program. Text is CF_UNICODETEXT, converted to and from UTF-8
 * here, with its line endings as they are; an image is the format
 * registered as "PNG", as browsers and office programs name it; any other
 * format is the one registered by its name. Windows has no primary
 * selection. */
#include "window_clipboard.h"

#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <string.h>

/* How often opening the clipboard is tried, and how long between: a
 * tenth of a second in all, which outlasts a program that holds the
 * clipboard only to read or write it. */
#define TB_WIN32_CLIPBOARD_TRIES 20
#define TB_WIN32_CLIPBOARD_RETRY_NANOSECONDS (UINT64_C(5) * 1000000u)

/* What stands in for a surrogate without its partner. */
#define TB_WIN32_REPLACEMENT 0xFFFDu

static bool tb_win32_clipboard_open(tb_window_system *system)
{
    const HWND owner = tb_win32_clipboard_owner(system);

    for (int attempt = 0; attempt < TB_WIN32_CLIPBOARD_TRIES; attempt++)
    {
        if (OpenClipboard(owner))
        {
            return true;
        }
        /* coverage-off: only another program holding the clipboard open refuses */
        tb_platform_sleep(TB_WIN32_CLIPBOARD_RETRY_NANOSECONDS);
        /* coverage-on */
    }
    /* coverage-off: see above */
    return false;
    /* coverage-on */
}

/* Windows' number of a format; 0 when it cannot be registered. */
static UINT tb_win32_clipboard_format(const char *format)
{
    wchar_t name[TB_CLIPBOARD_FORMAT_CAPACITY] = {0};
    const size_t length = tb_str_length(format);

    if (tb_str_equal(format, TB_CLIPBOARD_TEXT))
    {
        return CF_UNICODETEXT;
    }
    if (tb_str_equal(format, TB_CLIPBOARD_PNG))
    {
        return RegisterClipboardFormatW(L"PNG");
    }
    /* A format's name is ASCII, which is its own UTF-16. */
    for (size_t index = 0; index < length; index++)
    {
        name[index] = (wchar_t)(unsigned char)format[index];
    }
    return RegisterClipboardFormatW(name);
}

char *tb_win32_clipboard_narrow(const wchar_t *text, size_t units, size_t *length)
{
    uint16_t *repaired = NULL;
    char *narrow = NULL;
    size_t count = 0;
    size_t written = 0;

    while (count < units && text[count] != L'\0')
    {
        count++;
    }
    repaired = (uint16_t *)tb_malloc((count + 1u) * sizeof(uint16_t));
    for (size_t index = 0; index < count; index++)
    {
        const uint16_t unit = (uint16_t)text[index];
        const bool high = unit >= 0xD800u && unit <= 0xDBFFu;
        const bool low = unit >= 0xDC00u && unit <= 0xDFFFu;
        const bool followed = index + 1 < count && (uint16_t)text[index + 1] >= 0xDC00u &&
                              (uint16_t)text[index + 1] <= 0xDFFFu;
        const bool preceded = index > 0 && (uint16_t)text[index - 1] >= 0xD800u &&
                              (uint16_t)text[index - 1] <= 0xDBFFu;
        repaired[index] = (high && !followed) || (low && !preceded) ? TB_WIN32_REPLACEMENT : unit;
    }
    (void)tb_utf8_from_utf16(repaired, count, NULL, 0, &written);
    narrow = (char *)tb_malloc(written + 1u);
    (void)tb_utf8_from_utf16(repaired, count, narrow, written, &written);
    narrow[written] = '\0';
    tb_free(repaired);
    *length = written;
    return narrow;
}

static tb_clipboard_result tb_win32_clipboard_query(tb_window_system *system, tb_clipboard_id id,
                                                    const char *format)
{
    UINT number = 0;

    (void)system;
    if (id != TB_CLIPBOARD_SYSTEM)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    number = tb_win32_clipboard_format(format);
    if (number == 0)
    {
        /* coverage-off: only a system out of atoms registers no format */
        return TB_CLIPBOARD_OS_ERROR;
        /* coverage-on */
    }
    if (IsClipboardFormatAvailable(number))
    {
        return TB_CLIPBOARD_OK;
    }
    return CountClipboardFormats() == 0 ? TB_CLIPBOARD_EMPTY : TB_CLIPBOARD_NO_FORMAT;
}

static tb_clipboard_result tb_win32_clipboard_read(tb_window_system *system, tb_clipboard_id id,
                                                   const char *format, void **bytes, size_t *length)
{
    tb_clipboard_result result = TB_CLIPBOARD_OK;
    HANDLE handle = NULL;
    const void *locked = NULL;
    size_t size = 0;
    UINT number = 0;

    if (id != TB_CLIPBOARD_SYSTEM)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    number = tb_win32_clipboard_format(format);
    if (number == 0)
    {
        /* coverage-off: only a system out of atoms registers no format */
        return TB_CLIPBOARD_OS_ERROR;
        /* coverage-on */
    }
    if (!tb_win32_clipboard_open(system))
    {
        /* coverage-off: only another program holding the clipboard open refuses */
        return TB_CLIPBOARD_BUSY;
        /* coverage-on */
    }
    handle = GetClipboardData(number);
    if (handle == NULL)
    {
        result = CountClipboardFormats() == 0 ? TB_CLIPBOARD_EMPTY : TB_CLIPBOARD_NO_FORMAT;
        goto done;
    }
    locked = GlobalLock(handle);
    if (locked == NULL)
    {
        /* coverage-off: the clipboard's own blocks lock */
        result = TB_CLIPBOARD_OS_ERROR;
        goto done;
        /* coverage-on */
    }
    size = GlobalSize(handle);
    if (number == CF_UNICODETEXT)
    {
        *bytes = tb_win32_clipboard_narrow((const wchar_t *)locked, size / sizeof(wchar_t), length);
    }
    else
    {
        char *const copy = (char *)tb_malloc(size + 1u);
        memcpy(copy, locked, size);
        copy[size] = '\0';
        *bytes = copy;
        *length = size;
    }
    (void)GlobalUnlock(handle);

done:
    (void)CloseClipboard();
    return result;
}

/* A movable block holding an item as Windows wants it: text as UTF-16 with
 * its NUL, anything else as its bytes. NULL when Windows has no memory for
 * it. A block is never of no bytes, which Windows does not allocate. */
static HGLOBAL tb_win32_clipboard_block(const tb_clipboard_item *item, UINT number)
{
    HGLOBAL block = NULL;
    void *locked = NULL;
    size_t units = 0;

    if (number != CF_UNICODETEXT)
    {
        block = GlobalAlloc(GMEM_MOVEABLE, item->length > 0 ? item->length : 1u);
        locked = block != NULL ? GlobalLock(block) : NULL;
        if (locked == NULL)
        {
            /* coverage-off: only a system out of memory has no block */
            (void)GlobalFree(block);
            return NULL;
            /* coverage-on */
        }
        if (item->length > 0)
        {
            memcpy(locked, item->bytes, item->length);
        }
        (void)GlobalUnlock(block);
        return block;
    }
    /* The front has checked that the text is UTF-8. */
    (void)tb_utf8_to_utf16((const char *)item->bytes, item->length, NULL, 0, &units);
    if (item->length == 0)
    {
        units = 0;
    }
    block = GlobalAlloc(GMEM_MOVEABLE, (units + 1u) * sizeof(wchar_t));
    locked = block != NULL ? GlobalLock(block) : NULL;
    if (locked == NULL)
    {
        /* coverage-off: only a system out of memory has no block */
        (void)GlobalFree(block);
        return NULL;
        /* coverage-on */
    }
    if (units > 0)
    {
        (void)tb_utf8_to_utf16((const char *)item->bytes, item->length, (uint16_t *)locked, units,
                               &units);
    }
    ((wchar_t *)locked)[units] = L'\0';
    (void)GlobalUnlock(block);
    return block;
}

/* A format made ready to be put on the clipboard. */
typedef struct tb_win32_clipboard_ready
{
    UINT number;
    HGLOBAL block; /* The program's until the clipboard takes it, and NULL after. */
} tb_win32_clipboard_ready;

static tb_clipboard_result tb_win32_clipboard_write(tb_window_system *system, tb_clipboard_id id,
                                                    const tb_clipboard_item *items, size_t count)
{
    tb_clipboard_result result = TB_CLIPBOARD_OK;
    tb_win32_clipboard_ready *ready = NULL;

    if (id != TB_CLIPBOARD_SYSTEM)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    /* Everything is made ready before the clipboard is emptied, so that a
     * failure leaves it as it was. */
    ready = (tb_win32_clipboard_ready *)tb_calloc(count + 1u, sizeof(*ready));
    for (size_t index = 0; index < count; index++)
    {
        const UINT number = tb_win32_clipboard_format(items[index].format);
        const HGLOBAL block = number != 0 ? tb_win32_clipboard_block(&items[index], number) : NULL;
        if (block == NULL)
        {
            /* coverage-off: only a system out of atoms or memory refuses */
            result = number == 0 ? TB_CLIPBOARD_OS_ERROR : TB_CLIPBOARD_TOO_LARGE;
            goto done;
            /* coverage-on */
        }
        ready[index].number = number;
        ready[index].block = block;
    }
    if (!tb_win32_clipboard_open(system))
    {
        /* coverage-off: only another program holding the clipboard open refuses */
        result = TB_CLIPBOARD_BUSY;
        goto done;
        /* coverage-on */
    }
    if (!EmptyClipboard())
    {
        /* coverage-off: an open clipboard is emptied */
        result = TB_CLIPBOARD_OS_ERROR;
        /* coverage-on */
    }
    for (size_t index = 0; index < count && result == TB_CLIPBOARD_OK; index++)
    {
        if (SetClipboardData(ready[index].number, ready[index].block) == NULL)
        {
            /* coverage-off: an open, emptied clipboard takes a block */
            result = TB_CLIPBOARD_OS_ERROR;
            break;
            /* coverage-on */
        }
        /* The block is the system's now. */
        ready[index].block = NULL;
    }
    (void)CloseClipboard();

done:
    for (size_t index = 0; index < count; index++)
    {
        if (ready[index].block != NULL)
        {
            /* coverage-off: only a failure above leaves a block the program's */
            (void)GlobalFree(ready[index].block);
            /* coverage-on */
        }
    }
    tb_free(ready);
    return result;
}

static uint64_t tb_win32_clipboard_change_count(tb_window_system *system, tb_clipboard_id id)
{
    (void)system;
    if (id != TB_CLIPBOARD_SYSTEM)
    {
        return 0;
    }
    return GetClipboardSequenceNumber();
}

const tb_clipboard_ops tb_win32_clipboard_ops = {
    .query = tb_win32_clipboard_query,
    .read = tb_win32_clipboard_read,
    .write = tb_win32_clipboard_write,
    .change_count = tb_win32_clipboard_change_count,
};
