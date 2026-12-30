/* macOS: the clipboard is AppKit's general pasteboard, reached from C
 * through the Objective-C runtime, as the windows are, with libobjc and
 * AppKit loaded at run time.
 *
 * The pasteboard server takes a copy of what is written, which outlives the
 * program, and counts its changes. Text is the type
 * public.utf8-plain-text, which the server also gives to programs that ask
 * for text by an older name; an image is public.png; any other format is
 * the type of its own name. macOS has no primary selection. Each call makes
 * its objects in an autorelease pool of its own, so that nothing of
 * AppKit's outlives it. */
#include "window_clipboard.h"

#include "badger/library.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

typedef void *tb_id;
typedef void *tb_sel;
typedef void (*tb_imp)(void);

/* NSUTF8StringEncoding. */
#define TB_PASTEBOARD_UTF8 4ul

/* The pasteboard's names of the formats that have one. */
#define TB_PASTEBOARD_TEXT_TYPE "public.utf8-plain-text"
#define TB_PASTEBOARD_PNG_TYPE "public.png"

/* The runtime, loaded once for the process, as the windows' is. */
typedef struct tb_pasteboard_runtime
{
    bool loaded;
    tb_library *objc;
    tb_library *appkit;
    tb_id (*get_class)(const char *name);
    tb_sel (*register_name)(const char *name);
    tb_imp send;
    void *(*pool_push)(void);
    void (*pool_pop)(void *pool);
} tb_pasteboard_runtime;

static tb_pasteboard_runtime tb_pasteboard = {0};

static bool tb_pasteboard_load(void)
{
    tb_library_function functions[5] = {0};
    const tb_library_binding bindings[5] = {
        {.name = "objc_getClass", .function = &functions[0], .required = true},
        {.name = "sel_registerName", .function = &functions[1], .required = true},
        {.name = "objc_msgSend", .function = &functions[2], .required = true},
        {.name = "objc_autoreleasePoolPush", .function = &functions[3], .required = true},
        {.name = "objc_autoreleasePoolPop", .function = &functions[4], .required = true},
    };

    if (tb_pasteboard.loaded)
    {
        return true;
    }
    if (tb_library_open("libobjc.A.dylib", TB_LIBRARY_SEARCH_SYSTEM, &tb_pasteboard.objc, NULL) !=
            TB_LIBRARY_OK ||
        tb_library_open("AppKit.framework/AppKit", TB_LIBRARY_SEARCH_SYSTEM, &tb_pasteboard.appkit,
                        NULL) != TB_LIBRARY_OK ||
        tb_library_bind(tb_pasteboard.objc, bindings, 5, NULL) != TB_LIBRARY_OK)
    {
        /* coverage-off: every macOS has the Objective-C runtime and AppKit */
        tb_library_close(tb_pasteboard.appkit);
        tb_library_close(tb_pasteboard.objc);
        tb_pasteboard.appkit = NULL;
        tb_pasteboard.objc = NULL;
        return false;
        /* coverage-on */
    }
    tb_pasteboard.get_class = (tb_id (*)(const char *))functions[0];
    tb_pasteboard.register_name = (tb_sel (*)(const char *))functions[1];
    tb_pasteboard.send = functions[2];
    tb_pasteboard.pool_push = (void *(*)(void))functions[3];
    tb_pasteboard.pool_pop = (void (*)(void *))functions[4];
    tb_pasteboard.loaded = true;
    return true;
}

static tb_sel tb_pasteboard_sel(const char *name)
{
    return tb_pasteboard.register_name(name);
}

static tb_id tb_pasteboard_send(tb_id receiver, const char *selector)
{
    return ((tb_id (*)(tb_id, tb_sel))tb_pasteboard.send)(receiver, tb_pasteboard_sel(selector));
}

static tb_id tb_pasteboard_send_id(tb_id receiver, const char *selector, tb_id argument)
{
    return ((tb_id (*)(tb_id, tb_sel, tb_id))tb_pasteboard.send)(
        receiver, tb_pasteboard_sel(selector), argument);
}

static unsigned long tb_pasteboard_get_unsigned(tb_id receiver, const char *selector)
{
    return ((unsigned long (*)(tb_id, tb_sel))tb_pasteboard.send)(receiver,
                                                                  tb_pasteboard_sel(selector));
}

/* A new NSString of a C string, autoreleased. */
static tb_id tb_pasteboard_string(const char *text)
{
    return ((tb_id (*)(tb_id, tb_sel, const char *))tb_pasteboard.send)(
        tb_pasteboard.get_class("NSString"), tb_pasteboard_sel("stringWithUTF8String:"), text);
}

/* The pasteboard's type of a format, autoreleased. */
static tb_id tb_pasteboard_type(const char *format)
{
    if (tb_str_equal(format, TB_CLIPBOARD_TEXT))
    {
        return tb_pasteboard_string(TB_PASTEBOARD_TEXT_TYPE);
    }
    if (tb_str_equal(format, TB_CLIPBOARD_PNG))
    {
        return tb_pasteboard_string(TB_PASTEBOARD_PNG_TYPE);
    }
    return tb_pasteboard_string(format);
}

/* The general pasteboard; NULL where there is none to reach. */
static tb_id tb_pasteboard_general(void)
{
    return tb_pasteboard_send(tb_pasteboard.get_class("NSPasteboard"), "generalPasteboard");
}

/* How many types the pasteboard holds content in. */
static unsigned long tb_pasteboard_type_count(tb_id pasteboard)
{
    const tb_id types = tb_pasteboard_send(pasteboard, "types");

    return types != NULL ? tb_pasteboard_get_unsigned(types, "count") : 0ul;
}

/* What a pasteboard without the type holds: nothing, or something else. */
static tb_clipboard_result tb_pasteboard_absent(tb_id pasteboard)
{
    return tb_pasteboard_type_count(pasteboard) == 0 ? TB_CLIPBOARD_EMPTY : TB_CLIPBOARD_NO_FORMAT;
}

/* A copy of bytes with a NUL after it. */
static void *tb_pasteboard_copy(const void *bytes, size_t length)
{
    char *const copy = (char *)tb_malloc(length + 1u);

    if (length > 0)
    {
        memcpy(copy, bytes, length);
    }
    copy[length] = '\0';
    return copy;
}

static tb_clipboard_result tb_cocoa_clipboard_query(tb_window_system *system, tb_clipboard_id id,
                                                    const char *format)
{
    tb_clipboard_result result = TB_CLIPBOARD_UNAVAILABLE;
    void *pool = NULL;
    tb_id pasteboard = NULL;

    (void)system;
    if (id != TB_CLIPBOARD_SYSTEM || !tb_pasteboard_load())
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    pool = tb_pasteboard.pool_push();
    pasteboard = tb_pasteboard_general();
    if (pasteboard != NULL)
    {
        const tb_id wanted = tb_pasteboard_send_id(tb_pasteboard.get_class("NSArray"),
                                                   "arrayWithObject:", tb_pasteboard_type(format));
        const tb_id found = tb_pasteboard_send_id(pasteboard, "availableTypeFromArray:", wanted);
        result = found != NULL ? TB_CLIPBOARD_OK : tb_pasteboard_absent(pasteboard);
    }
    tb_pasteboard.pool_pop(pool);
    return result;
}

static tb_clipboard_result tb_cocoa_clipboard_read(tb_window_system *system, tb_clipboard_id id,
                                                   const char *format, void **bytes, size_t *length)
{
    tb_clipboard_result result = TB_CLIPBOARD_UNAVAILABLE;
    void *pool = NULL;
    tb_id pasteboard = NULL;
    tb_id type = NULL;

    (void)system;
    if (id != TB_CLIPBOARD_SYSTEM || !tb_pasteboard_load())
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    pool = tb_pasteboard.pool_push();
    pasteboard = tb_pasteboard_general();
    if (pasteboard == NULL)
    {
        /* coverage-off: only a process with no pasteboard server has none */
        goto done;
        /* coverage-on */
    }
    type = tb_pasteboard_type(format);
    if (tb_str_equal(format, TB_CLIPBOARD_TEXT))
    {
        const tb_id string = tb_pasteboard_send_id(pasteboard, "stringForType:", type);
        const char *text = NULL;
        if (string == NULL)
        {
            result = tb_pasteboard_absent(pasteboard);
            goto done;
        }
        text = ((const char *(*)(tb_id, tb_sel))tb_pasteboard.send)(
            string, tb_pasteboard_sel("UTF8String"));
        if (text == NULL)
        {
            /* coverage-off: an NSString always has a UTF-8 form */
            result = TB_CLIPBOARD_OS_ERROR;
            goto done;
            /* coverage-on */
        }
        *length = ((unsigned long (*)(tb_id, tb_sel, unsigned long))tb_pasteboard.send)(
            string, tb_pasteboard_sel("lengthOfBytesUsingEncoding:"), TB_PASTEBOARD_UTF8);
        *bytes = tb_pasteboard_copy(text, *length);
        result = TB_CLIPBOARD_OK;
    }
    else
    {
        const tb_id data = tb_pasteboard_send_id(pasteboard, "dataForType:", type);
        const void *content = NULL;
        if (data == NULL)
        {
            result = tb_pasteboard_absent(pasteboard);
            goto done;
        }
        content =
            ((const void *(*)(tb_id, tb_sel))tb_pasteboard.send)(data, tb_pasteboard_sel("bytes"));
        *length = tb_pasteboard_get_unsigned(data, "length");
        *bytes = tb_pasteboard_copy(content, *length);
        result = TB_CLIPBOARD_OK;
    }

done:
    tb_pasteboard.pool_pop(pool);
    return result;
}

/* Put one item on a pasteboard that has declared its type. */
static bool tb_pasteboard_put(tb_id pasteboard, const tb_clipboard_item *item)
{
    const tb_id type = tb_pasteboard_type(item->format);

    if (tb_str_equal(item->format, TB_CLIPBOARD_TEXT))
    {
        /* The front has checked that the text is UTF-8, without a NUL. */
        tb_id string = tb_pasteboard_send(tb_pasteboard.get_class("NSString"), "alloc");
        string = ((tb_id (*)(tb_id, tb_sel, const void *, unsigned long,
                             unsigned long))tb_pasteboard.send)(
            string, tb_pasteboard_sel("initWithBytes:length:encoding:"),
            item->length > 0 ? item->bytes : "", (unsigned long)item->length, TB_PASTEBOARD_UTF8);
        if (string == NULL)
        {
            /* coverage-off: text that is UTF-8 makes a string */
            return false;
            /* coverage-on */
        }
        (void)tb_pasteboard_send(string, "autorelease");
        return ((bool (*)(tb_id, tb_sel, tb_id, tb_id))tb_pasteboard.send)(
            pasteboard, tb_pasteboard_sel("setString:forType:"), string, type);
    }
    {
        const tb_id data =
            ((tb_id (*)(tb_id, tb_sel, const void *, unsigned long))tb_pasteboard.send)(
                tb_pasteboard.get_class("NSData"), tb_pasteboard_sel("dataWithBytes:length:"),
                item->length > 0 ? item->bytes : "", (unsigned long)item->length);
        return ((bool (*)(tb_id, tb_sel, tb_id, tb_id))tb_pasteboard.send)(
            pasteboard, tb_pasteboard_sel("setData:forType:"), data, type);
    }
}

static tb_clipboard_result tb_cocoa_clipboard_write(tb_window_system *system, tb_clipboard_id id,
                                                    const tb_clipboard_item *items, size_t count)
{
    tb_clipboard_result result = TB_CLIPBOARD_OK;
    void *pool = NULL;
    tb_id pasteboard = NULL;
    tb_id types = NULL;

    (void)system;
    if (id != TB_CLIPBOARD_SYSTEM || !tb_pasteboard_load())
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    pool = tb_pasteboard.pool_push();
    pasteboard = tb_pasteboard_general();
    if (pasteboard == NULL)
    {
        /* coverage-off: only a process with no pasteboard server has none */
        result = TB_CLIPBOARD_UNAVAILABLE;
        goto done;
        /* coverage-on */
    }
    if (count == 0)
    {
        (void)tb_pasteboard_send(pasteboard, "clearContents");
        goto done;
    }
    /* Declaring the types empties the pasteboard and makes the program its
     * owner; each item then fills its type. */
    types = tb_pasteboard_send(tb_pasteboard.get_class("NSMutableArray"), "array");
    for (size_t index = 0; index < count; index++)
    {
        (void)tb_pasteboard_send_id(types, "addObject:", tb_pasteboard_type(items[index].format));
    }
    (void)((long (*)(tb_id, tb_sel, tb_id, tb_id))tb_pasteboard.send)(
        pasteboard, tb_pasteboard_sel("declareTypes:owner:"), types, NULL);
    for (size_t index = 0; index < count; index++)
    {
        if (!tb_pasteboard_put(pasteboard, &items[index]))
        {
            /* coverage-off: a pasteboard takes what its owner declared */
            result = TB_CLIPBOARD_OS_ERROR;
            break;
            /* coverage-on */
        }
    }

done:
    tb_pasteboard.pool_pop(pool);
    return result;
}

static uint64_t tb_cocoa_clipboard_change_count(tb_window_system *system, tb_clipboard_id id)
{
    uint64_t count = 0;
    void *pool = NULL;
    tb_id pasteboard = NULL;

    (void)system;
    if (id != TB_CLIPBOARD_SYSTEM || !tb_pasteboard_load())
    {
        return 0;
    }
    pool = tb_pasteboard.pool_push();
    pasteboard = tb_pasteboard_general();
    if (pasteboard != NULL)
    {
        /* One more than the pasteboard's own count, which starts at 0: 0 is
         * what a clipboard that is not there counts. */
        count = (uint64_t)((long (*)(tb_id, tb_sel))tb_pasteboard.send)(
                    pasteboard, tb_pasteboard_sel("changeCount")) +
                1u;
    }
    tb_pasteboard.pool_pop(pool);
    return count;
}

const tb_clipboard_ops tb_cocoa_clipboard_ops = {
    .query = tb_cocoa_clipboard_query,
    .read = tb_cocoa_clipboard_read,
    .write = tb_cocoa_clipboard_write,
    .change_count = tb_cocoa_clipboard_change_count,
};
