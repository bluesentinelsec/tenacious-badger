/* X11: the clipboard and the primary selection, as ICCCM's selections, from
 * libX11.so.6 loaded at run time, and libXfixes.so.3 where it is, to be
 * told when another program copies.
 *
 * A selection's content stays with the program that owns the selection.
 * Copying is taking ownership, with a hidden window of the window system's,
 * and keeping the content; pasting is asking the owner to convert the
 * selection to a target, which it does by writing a property on the asking
 * window and sending SelectionNotify. Everything is an event, so:
 *
 * - While its window system is open, a program that owns a selection
 *   answers SelectionRequest events from the window system's pump: TARGETS
 *   with what it offers, and each target with its bytes.
 * - Reading waits for the owner's answer, pumping the window system's
 *   events meanwhile, which are queued as ever, and gives up after a second
 *   without progress.
 * - Content larger than a request holds is sent and received in parts, by
 *   ICCCM's INCR: the property is rewritten each time the reader deletes
 *   it, and an empty part ends the transfer.
 * - When the window system closes while it owns the clipboard, the
 *   clipboard manager is asked to take the content over (SAVE_TARGETS of
 *   the CLIPBOARD_MANAGER selection), where one runs; without one the
 *   content goes with the program, which is how X11 is.
 *
 * Text is asked for as UTF8_STRING, or the best of its other names the
 * owner has (clipboard_transfer.h), and offered under all of them, as
 * Latin-1 for STRING. The few structures of Xlib used are declared here, as
 * its ABI fixes them. */
#include "library_linux.h"
#include "window_linux.h"

#include "../shared/clipboard_transfer.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"

#include <stdint.h>
#include <string.h>

typedef unsigned long tb_x11_id; /* XID, Window, Atom, Time */

enum
{
    TB_X11_PROPERTY_NOTIFY = 28,
    TB_X11_SELECTION_CLEAR = 29,
    TB_X11_SELECTION_REQUEST = 30,
    TB_X11_SELECTION_NOTIFY = 31
};

#define TB_X11_NONE 0ul
#define TB_X11_CURRENT_TIME 0ul
#define TB_X11_ANY_PROPERTY_TYPE 0ul
#define TB_X11_ATOM_TYPE 4ul    /* XA_ATOM */
#define TB_X11_PRIMARY_ATOM 1ul /* XA_PRIMARY */
#define TB_X11_PROPERTY_CHANGE_MASK (1L << 22)
#define TB_X11_REPLACE 0
#define TB_X11_SUCCESS 0
#define TB_X11_PROPERTY_NEW_VALUE 0
#define TB_X11_PROPERTY_DELETE 1
/* As much of a property as there is, in 32-bit units. */
#define TB_X11_WHOLE_PROPERTY 0x1FFFFFFFL
/* XFixes: the owner changed, its window went, or its client did. */
#define TB_XFIXES_SELECTION_MASK 7ul
#define TB_XFIXES_SELECTION_NOTIFY 0

/* How long an owner has to answer, or to send its next part, and how long
 * a clipboard manager has to take the content over. */
#define TB_X11_ANSWER_NANOSECONDS (UINT64_C(1000) * 1000000u)
#define TB_X11_HANDOFF_NANOSECONDS (UINT64_C(3000) * 1000000u)
/* How long a reader has to take content sent in parts before it is
 * forgotten: a reader that went away. */
#define TB_X11_OUTGOING_NANOSECONDS (UINT64_C(30000) * 1000000u)

/* The least and the most bytes of a part of content sent in parts. */
#define TB_X11_SMALLEST_PART 4096u
#define TB_X11_LARGEST_PART ((size_t)1 << 20)

typedef struct tb_x11_selection_request
{
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    tb_x11_id owner;
    tb_x11_id requestor;
    tb_x11_id selection;
    tb_x11_id target;
    tb_x11_id property;
    tb_x11_id time;
} tb_x11_selection_request;

typedef struct tb_x11_selection_notify
{
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    tb_x11_id requestor;
    tb_x11_id selection;
    tb_x11_id target;
    tb_x11_id property;
    tb_x11_id time;
} tb_x11_selection_notify;

typedef struct tb_x11_selection_clear
{
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    tb_x11_id window;
    tb_x11_id selection;
    tb_x11_id time;
} tb_x11_selection_clear;

typedef struct tb_x11_property_notify
{
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    tb_x11_id window;
    tb_x11_id atom;
    tb_x11_id time;
    int state;
} tb_x11_property_notify;

typedef struct tb_xfixes_selection_notify
{
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    tb_x11_id window;
    int subtype;
    tb_x11_id owner;
    tb_x11_id selection;
    tb_x11_id timestamp;
    tb_x11_id selection_timestamp;
} tb_xfixes_selection_notify;

/* An event to send, as large as Xlib's XEvent. */
typedef union tb_x11_sent_event {
    tb_x11_selection_notify notify;
    long pad[24];
} tb_x11_sent_event;

typedef struct tb_x11_clipboard_api
{
    tb_x11_id (*intern_atom)(void *display, const char *name, int only_if_exists);
    char *(*get_atom_name)(void *display, tb_x11_id atom);
    int (*free_data)(void *data);
    tb_x11_id (*create_simple_window)(void *display, tb_x11_id parent, int x, int y, unsigned width,
                                      unsigned height, unsigned border_width, unsigned long border,
                                      unsigned long background);
    int (*destroy_window)(void *display, tb_x11_id window);
    int (*select_input)(void *display, tb_x11_id window, long mask);
    int (*set_selection_owner)(void *display, tb_x11_id selection, tb_x11_id owner, tb_x11_id time);
    tb_x11_id (*get_selection_owner)(void *display, tb_x11_id selection);
    int (*convert_selection)(void *display, tb_x11_id selection, tb_x11_id target,
                             tb_x11_id property, tb_x11_id requestor, tb_x11_id time);
    int (*change_property)(void *display, tb_x11_id window, tb_x11_id property, tb_x11_id type,
                           int format, int mode, const unsigned char *data, int count);
    int (*get_window_property)(void *display, tb_x11_id window, tb_x11_id property, long offset,
                               long length, int remove, tb_x11_id type, tb_x11_id *actual_type,
                               int *actual_format, unsigned long *count, unsigned long *remaining,
                               unsigned char **data);
    int (*delete_property)(void *display, tb_x11_id window, tb_x11_id property);
    int (*send_event)(void *display, tb_x11_id window, int propagate, long mask, void *event);
    int (*flush)(void *display);
    long (*max_request_size)(void *display);
} tb_x11_clipboard_api;

typedef struct tb_xfixes_api
{
    int (*query_extension)(void *display, int *event_base, int *error_base);
    void (*select_selection_input)(void *display, tb_x11_id window, tb_x11_id selection,
                                   unsigned long mask);
} tb_xfixes_api;

/* One of the two selections. */
typedef struct tb_x11_selection
{
    tb_x11_id atom;
    tb_clipboard_store store; /* What this program offers, while it owns the selection. */
    bool owned;
    uint64_t changes;
    tb_x11_id last_owner; /* Without XFixes: the owner last seen, to tell a change by. */
} tb_x11_selection;

/* Content being sent in parts to a program that asked for it. */
typedef struct tb_x11_outgoing
{
    tb_x11_id requestor;
    tb_x11_id property;
    tb_x11_id type;
    char *bytes; /* The heap's: the store may change before the reader is done. */
    size_t length;
    size_t offset;
    uint64_t started;
} tb_x11_outgoing;

struct tb_x11_clipboard
{
    tb_window_system *system;
    tb_library *xlib;
    tb_library *xfixes_library;
    tb_x11_clipboard_api x;
    tb_xfixes_api xfixes;
    bool has_xfixes;
    int xfixes_event_base;
    void *display;
    tb_x11_id window; /* Hidden: it owns the selections, and receives what is asked for. */
    tb_x11_id targets;
    tb_x11_id incr;
    tb_x11_id utf8_string;
    tb_x11_id manager;
    tb_x11_id save_targets;
    tb_x11_id property; /* The property of the window that answers arrive in. */
    tb_x11_selection selections[2];
    /* The conversion waited for, and what has arrived of it. */
    bool waiting;
    tb_x11_id pending_selection;
    tb_x11_id pending_target;
    int incoming_format;
    tb_clipboard_incoming incoming;
    tb_array *outgoing; /* tb_x11_outgoing */
    size_t part_size;
};

/* ---------------------------------------------------------------------------
 * Loading.
 * ------------------------------------------------------------------------- */

static bool tb_x11_clipboard_load(tb_x11_clipboard *clipboard)
{
    static const char *const names[] = {
        "XInternAtom",
        "XGetAtomName",
        "XFree",
        "XCreateSimpleWindow",
        "XDestroyWindow",
        "XSelectInput",
        "XSetSelectionOwner",
        "XGetSelectionOwner",
        "XConvertSelection",
        "XChangeProperty",
        "XGetWindowProperty",
        "XDeleteProperty",
        "XSendEvent",
        "XFlush",
        "XMaxRequestSize",
    };
    enum
    {
        COUNT = sizeof(names) / sizeof(names[0])
    };
    tb_library_function functions[COUNT] = {0};
    tb_library_binding bindings[COUNT] = TB_ZERO;

    TB_STATIC_ASSERT(sizeof(tb_x11_clipboard_api) == COUNT * sizeof(tb_library_function),
                     "the clipboard's Xlib table has a function for each name");
    for (size_t index = 0; index < COUNT; index++)
    {
        bindings[index] = TB_LITERAL(tb_library_binding){
            .name = names[index], .function = &functions[index], .required = true};
    }
    /* The library is loaded already: the display is its own. */
    if (tb_library_open("libX11.so.6", TB_LIBRARY_SEARCH_SYSTEM, &clipboard->xlib, NULL) !=
            TB_LIBRARY_OK ||
        tb_library_bind(clipboard->xlib, bindings, COUNT, NULL) != TB_LIBRARY_OK)
    {
        /* coverage-off: every libX11.so.6 exports these */
        return false;
        /* coverage-on */
    }
    memcpy(&clipboard->x, functions, sizeof(clipboard->x));
    return true;
}

/* XFixes, to be told of a selection's new owner: without it, a change is
 * seen only by asking who the owner is. */
static void tb_x11_clipboard_load_xfixes(tb_x11_clipboard *clipboard)
{
    static const char *const names[] = {"XFixesQueryExtension", "XFixesSelectSelectionInput"};
    enum
    {
        COUNT = sizeof(names) / sizeof(names[0])
    };
    tb_library_function functions[COUNT] = {0};
    tb_library_binding bindings[COUNT] = TB_ZERO;
    int error_base = 0;

    TB_STATIC_ASSERT(sizeof(tb_xfixes_api) == COUNT * sizeof(tb_library_function),
                     "the XFixes table has a function for each name");
    for (size_t index = 0; index < COUNT; index++)
    {
        bindings[index] = TB_LITERAL(tb_library_binding){
            .name = names[index], .function = &functions[index], .required = true};
    }
    if (tb_library_open("libXfixes.so.3", TB_LIBRARY_SEARCH_SYSTEM, &clipboard->xfixes_library,
                        NULL) != TB_LIBRARY_OK ||
        tb_library_bind(clipboard->xfixes_library, bindings, COUNT, NULL) != TB_LIBRARY_OK)
    {
        /* coverage-off: every desktop's X libraries include XFixes */
        return;
        /* coverage-on */
    }
    memcpy(&clipboard->xfixes, functions, sizeof(clipboard->xfixes));
    /* Asking after the extension has libXfixes leave a function of its own
     * with the display, which XCloseDisplay() calls: the library stays
     * mapped for the process, whenever the clipboard lets go of it. */
    (void)tb_linux_library_keep_loaded("libXfixes.so.3");
    if (clipboard->xfixes.query_extension(clipboard->display, &clipboard->xfixes_event_base,
                                          &error_base) == 0)
    {
        /* coverage-off: every X server since 2004 has the extension */
        return;
        /* coverage-on */
    }
    clipboard->has_xfixes = true;
    for (size_t index = 0; index < 2; index++)
    {
        clipboard->xfixes.select_selection_input(clipboard->display, clipboard->window,
                                                 clipboard->selections[index].atom,
                                                 TB_XFIXES_SELECTION_MASK);
    }
}

/* ---------------------------------------------------------------------------
 * Atoms and properties.
 * ------------------------------------------------------------------------- */

static tb_x11_id tb_x11_clipboard_atom(tb_x11_clipboard *clipboard, const char *name)
{
    return clipboard->x.intern_atom(clipboard->display, name, 0);
}

/* An atom's name; empty for an atom the server does not know, or a name
 * longer than a format's. */
static void tb_x11_clipboard_name(tb_x11_clipboard *clipboard, tb_x11_id atom,
                                  char name[TB_CLIPBOARD_FORMAT_CAPACITY])
{
    char *const found =
        atom != TB_X11_NONE ? clipboard->x.get_atom_name(clipboard->display, atom) : NULL;

    name[0] = '\0';
    if (found == NULL)
    {
        return;
    }
    if (tb_str_length(found) < TB_CLIPBOARD_FORMAT_CAPACITY)
    {
        memcpy(name, found, tb_str_length(found) + 1u);
    }
    (void)clipboard->x.free_data(found);
}

static tb_x11_selection *tb_x11_clipboard_selection(tb_x11_clipboard *clipboard, tb_x11_id atom)
{
    for (size_t index = 0; index < 2; index++)
    {
        if (clipboard->selections[index].atom == atom)
        {
            return &clipboard->selections[index];
        }
    }
    return NULL;
}

/* Take the transfer property's value off the hidden window: its type, the
 * size of its items, and its bytes, which the caller frees with Xlib. */
static bool tb_x11_clipboard_take_property(tb_x11_clipboard *clipboard, tb_x11_id *type,
                                           int *format, unsigned char **data, size_t *length)
{
    unsigned long count = 0;
    unsigned long remaining = 0;

    *type = TB_X11_NONE;
    *format = 0;
    *data = NULL;
    *length = 0;
    if (clipboard->x.get_window_property(clipboard->display, clipboard->window, clipboard->property,
                                         0, TB_X11_WHOLE_PROPERTY, 1, TB_X11_ANY_PROPERTY_TYPE,
                                         type, format, &count, &remaining, data) != TB_X11_SUCCESS)
    {
        /* coverage-off: the window is the window system's own, and is there */
        return false;
        /* coverage-on */
    }
    /* Xlib hands items of 32 bits over as longs. */
    *length = *format == 32 ? count * sizeof(long) : count * (size_t)(*format / 8);
    return true;
}

/* ---------------------------------------------------------------------------
 * Answering: this program owns a selection, and another asks for it.
 * ------------------------------------------------------------------------- */

/* The targets the store's items are offered under, after TARGETS itself. */
static size_t tb_x11_clipboard_list_targets(tb_x11_clipboard *clipboard,
                                            const tb_clipboard_store *store, tb_x11_id *atoms,
                                            size_t capacity)
{
    size_t count = 0;

    atoms[count] = clipboard->targets;
    count++;
    for (size_t index = 0; index < store->count; index++)
    {
        const char *const format = store->items[index].format;
        if (!tb_str_equal(format, TB_CLIPBOARD_TEXT))
        {
            if (count < capacity)
            {
                atoms[count] = tb_x11_clipboard_atom(clipboard, format);
                count++;
            }
            continue;
        }
        for (size_t name = 0; name < tb_clipboard_text_target_count() && count < capacity; name++)
        {
            atoms[count] = tb_x11_clipboard_atom(clipboard, tb_clipboard_text_target(name));
            count++;
        }
    }
    return count;
}

/* Begin sending content in parts: the reader is told how much is coming,
 * and asks for each part by deleting the property. */
static void tb_x11_clipboard_send_in_parts(tb_x11_clipboard *clipboard, tb_x11_id requestor,
                                           tb_x11_id property, tb_x11_id type, char *bytes,
                                           size_t length)
{
    const tb_x11_outgoing outgoing = {.requestor = requestor,
                                      .property = property,
                                      .type = type,
                                      .bytes = bytes,
                                      .length = length,
                                      .started = tb_platform_clock_nanoseconds()};
    long size = (long)length;

    (void)clipboard->x.select_input(clipboard->display, requestor, TB_X11_PROPERTY_CHANGE_MASK);
    (void)clipboard->x.change_property(clipboard->display, requestor, property, clipboard->incr, 32,
                                       TB_X11_REPLACE, (const unsigned char *)&size, 1);
    (void)tb_array_push(clipboard->outgoing, &outgoing);
}

static void tb_x11_clipboard_answer(tb_x11_clipboard *clipboard,
                                    const tb_x11_selection_request *request)
{
    tb_x11_selection *const selection = tb_x11_clipboard_selection(clipboard, request->selection);
    /* A requestor of before ICCCM names no property: the target stands in. */
    const tb_x11_id property =
        request->property != TB_X11_NONE ? request->property : request->target;
    tb_x11_sent_event sent = TB_ZERO;

    sent.notify = TB_LITERAL(tb_x11_selection_notify){.type = TB_X11_SELECTION_NOTIFY,
                                                      .display = request->display,
                                                      .requestor = request->requestor,
                                                      .selection = request->selection,
                                                      .target = request->target,
                                                      .property = TB_X11_NONE,
                                                      .time = request->time};
    if (selection == NULL || !selection->owned)
    {
        /* Refused: the selection is no longer this program's. */
    }
    else if (request->target == clipboard->targets)
    {
        tb_x11_id atoms[64] = {0};
        const size_t count = tb_x11_clipboard_list_targets(clipboard, &selection->store, atoms, 64);
        (void)clipboard->x.change_property(clipboard->display, request->requestor, property,
                                           TB_X11_ATOM_TYPE, 32, TB_X11_REPLACE,
                                           (const unsigned char *)atoms, (int)count);
        sent.notify.property = property;
    }
    else
    {
        char name[TB_CLIPBOARD_FORMAT_CAPACITY] = {0};
        size_t length = 0;
        char *bytes = NULL;
        tb_x11_clipboard_name(clipboard, request->target, name);
        bytes =
            (char *)(name[0] != '\0' ? tb_clipboard_store_serve(&selection->store, name, &length)
                                     : NULL);
        if (bytes != NULL)
        {
            /* TEXT lets the owner choose the encoding: UTF-8. */
            const tb_x11_id type =
                tb_str_equal(name, "TEXT") ? clipboard->utf8_string : request->target;
            sent.notify.property = property;
            if (length > clipboard->part_size)
            {
                tb_x11_clipboard_send_in_parts(clipboard, request->requestor, property, type, bytes,
                                               length);
            }
            else
            {
                (void)clipboard->x.change_property(clipboard->display, request->requestor, property,
                                                   type, 8, TB_X11_REPLACE,
                                                   (const unsigned char *)bytes, (int)length);
                tb_free(bytes);
            }
        }
    }
    (void)clipboard->x.send_event(clipboard->display, request->requestor, 0, 0, &sent);
    (void)clipboard->x.flush(clipboard->display);
}

/* Forget content being sent to a reader that has gone quiet. */
static void tb_x11_clipboard_forget_stale(tb_x11_clipboard *clipboard)
{
    const uint64_t now = tb_platform_clock_nanoseconds();
    size_t index = 0;

    while (index < tb_array_length(clipboard->outgoing))
    {
        const tb_x11_outgoing *const outgoing =
            TB_ARRAY_AT(clipboard->outgoing, tb_x11_outgoing, index);
        if (now - outgoing->started < TB_X11_OUTGOING_NANOSECONDS)
        {
            index++;
            continue;
        }
        /* coverage-off: only a reader that stops reading leaves content unsent */
        tb_free(outgoing->bytes);
        tb_array_remove(clipboard->outgoing, index, NULL);
        /* coverage-on */
    }
}

/* A reader deleted the property: send it the next part, or the empty part
 * that ends the transfer. True when the event was a reader's. */
static bool tb_x11_clipboard_send_part(tb_x11_clipboard *clipboard,
                                       const tb_x11_property_notify *event)
{
    for (size_t index = 0; index < tb_array_length(clipboard->outgoing); index++)
    {
        tb_x11_outgoing *const outgoing = TB_ARRAY_AT(clipboard->outgoing, tb_x11_outgoing, index);
        size_t part = 0;
        if (outgoing->requestor != event->window || outgoing->property != event->atom)
        {
            continue;
        }
        if (event->state != TB_X11_PROPERTY_DELETE)
        {
            return true;
        }
        part = outgoing->length - outgoing->offset;
        if (part > clipboard->part_size)
        {
            part = clipboard->part_size;
        }
        (void)clipboard->x.change_property(
            clipboard->display, outgoing->requestor, outgoing->property, outgoing->type, 8,
            TB_X11_REPLACE, (const unsigned char *)outgoing->bytes + outgoing->offset, (int)part);
        (void)clipboard->x.flush(clipboard->display);
        outgoing->offset += part;
        outgoing->started = tb_platform_clock_nanoseconds();
        if (part == 0)
        {
            (void)clipboard->x.select_input(clipboard->display, outgoing->requestor, 0);
            tb_free(outgoing->bytes);
            tb_array_remove(clipboard->outgoing, index, NULL);
        }
        return true;
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * Asking: another program owns a selection, and this one reads it.
 * ------------------------------------------------------------------------- */

/* The owner answered the conversion waited for. */
static void tb_x11_clipboard_on_notify(tb_x11_clipboard *clipboard,
                                       const tb_x11_selection_notify *event)
{
    tb_x11_id type = TB_X11_NONE;
    unsigned char *data = NULL;
    size_t length = 0;

    if (!clipboard->waiting || event->selection != clipboard->pending_selection ||
        event->target != clipboard->pending_target)
    {
        /* coverage-off: only an answer later than its timeout is unexpected */
        return;
        /* coverage-on */
    }
    if (event->property == TB_X11_NONE ||
        !tb_x11_clipboard_take_property(clipboard, &type, &clipboard->incoming_format, &data,
                                        &length))
    {
        tb_clipboard_incoming_answer(&clipboard->incoming, true, false, NULL, 0);
        return;
    }
    /* Taking the property deleted it, which is how the owner of content in
     * parts is asked for the first. */
    tb_clipboard_incoming_answer(&clipboard->incoming, false, type == clipboard->incr, data,
                                 length);
    if (data != NULL)
    {
        (void)clipboard->x.free_data(data);
    }
    (void)clipboard->x.flush(clipboard->display);
}

/* The owner wrote the next part of content that comes in parts. */
static void tb_x11_clipboard_on_part(tb_x11_clipboard *clipboard)
{
    tb_x11_id type = TB_X11_NONE;
    int format = 0;
    unsigned char *data = NULL;
    size_t length = 0;

    if (!tb_x11_clipboard_take_property(clipboard, &type, &format, &data, &length))
    {
        /* coverage-off: the window is the window system's own, and is there */
        return;
        /* coverage-on */
    }
    tb_clipboard_incoming_part(&clipboard->incoming, data, length);
    if (data != NULL)
    {
        (void)clipboard->x.free_data(data);
    }
    (void)clipboard->x.flush(clipboard->display);
}

/* Ask a selection's owner to convert it to a target, and wait for all of
 * the answer, reading the window system's events meanwhile. The state the
 * transfer ended in; still waiting when the owner did not answer in time. */
static tb_clipboard_incoming_state tb_x11_clipboard_convert(tb_x11_clipboard *clipboard,
                                                            tb_x11_id selection, tb_x11_id target,
                                                            uint64_t patience)
{
    uint64_t deadline = tb_platform_clock_nanoseconds() + patience;
    size_t progress = 0;

    (void)clipboard->x.delete_property(clipboard->display, clipboard->window, clipboard->property);
    tb_clipboard_incoming_begin(&clipboard->incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    clipboard->waiting = true;
    clipboard->pending_selection = selection;
    clipboard->pending_target = target;
    clipboard->incoming_format = 0;
    (void)clipboard->x.convert_selection(clipboard->display, selection, target, clipboard->property,
                                         clipboard->window, TB_X11_CURRENT_TIME);
    (void)clipboard->x.flush(clipboard->display);
    while (!tb_clipboard_incoming_finished(&clipboard->incoming))
    {
        const uint64_t now = tb_platform_clock_nanoseconds();
        if (now >= deadline)
        {
            break;
        }
        clipboard->system->ops->pump(clipboard->system, deadline - now);
        if (clipboard->incoming.length != progress)
        {
            /* A part came: the owner is still sending. */
            progress = clipboard->incoming.length;
            deadline = tb_platform_clock_nanoseconds() + patience;
        }
    }
    clipboard->waiting = false;
    return clipboard->incoming.state;
}

static tb_clipboard_result tb_x11_clipboard_failure(tb_clipboard_incoming_state state)
{
    switch (state)
    {
    case TB_CLIPBOARD_INCOMING_DONE:
        return TB_CLIPBOARD_OK;
    case TB_CLIPBOARD_INCOMING_REFUSED:
        return TB_CLIPBOARD_NO_FORMAT;
    case TB_CLIPBOARD_INCOMING_TOO_LARGE:
        return TB_CLIPBOARD_TOO_LARGE;
    case TB_CLIPBOARD_INCOMING_WAITING:
    case TB_CLIPBOARD_INCOMING_PARTS:
        break;
    }
    return TB_CLIPBOARD_TIMED_OUT;
}

/* Whether a target is content, and not one of ICCCM's own. */
static bool tb_x11_clipboard_is_content(const char *name)
{
    return name[0] != '\0' && !tb_str_equal(name, "TARGETS") && !tb_str_equal(name, "MULTIPLE") &&
           !tb_str_equal(name, "TIMESTAMP") && !tb_str_equal(name, "SAVE_TARGETS");
}

/* The target to ask a selection's owner for a format by, from what the
 * owner says it offers; and whether its bytes will be Latin-1. */
static tb_clipboard_result tb_x11_clipboard_choose(tb_x11_clipboard *clipboard,
                                                   const tb_x11_selection *selection,
                                                   const char *format, tb_x11_id *target,
                                                   bool *latin1)
{
    const tb_clipboard_incoming_state state = tb_x11_clipboard_convert(
        clipboard, selection->atom, clipboard->targets, TB_X11_ANSWER_NANOSECONDS);
    tb_clipboard_result result = TB_CLIPBOARD_NO_FORMAT;
    char (*names)[TB_CLIPBOARD_FORMAT_CAPACITY] = NULL;
    const char **offered = NULL;
    tb_x11_id *atoms = NULL;
    size_t length = 0;
    size_t count = 0;
    size_t content = 0;
    size_t chosen = SIZE_MAX;

    *latin1 = false;
    if (state == TB_CLIPBOARD_INCOMING_REFUSED)
    {
        /* coverage-off: only an owner of before ICCCM says nothing of what it offers */
        *target = tb_clipboard_target_is_text(format) ? clipboard->utf8_string
                                                      : tb_x11_clipboard_atom(clipboard, format);
        return TB_CLIPBOARD_OK;
        /* coverage-on */
    }
    if (state != TB_CLIPBOARD_INCOMING_DONE)
    {
        return tb_x11_clipboard_failure(state);
    }
    atoms = (tb_x11_id *)tb_clipboard_incoming_take(&clipboard->incoming, &length);
    count = atoms != NULL && clipboard->incoming_format == 32 ? length / sizeof(tb_x11_id) : 0;
    names = (char (*)[128])tb_calloc(count + 1u, sizeof(*names));
    offered = (const char **)tb_calloc(count + 1u, sizeof(*offered));
    for (size_t index = 0; index < count; index++)
    {
        tb_x11_clipboard_name(clipboard, atoms[index], names[index]);
        offered[index] = names[index];
        content += tb_x11_clipboard_is_content(names[index]) ? 1u : 0u;
    }
    chosen = tb_clipboard_choose_target(format, offered, count);
    if (chosen != SIZE_MAX && atoms != NULL)
    {
        *target = atoms[chosen];
        *latin1 = tb_clipboard_target_is_latin1(offered[chosen]);
        result = TB_CLIPBOARD_OK;
    }
    else if (content == 0)
    {
        /* An owner that offers nothing holds an emptied clipboard. */
        result = TB_CLIPBOARD_EMPTY;
    }
    tb_free(offered);
    tb_free(names);
    tb_free(atoms);
    return result;
}

/* ---------------------------------------------------------------------------
 * The clipboard's table.
 * ------------------------------------------------------------------------- */

static tb_x11_selection *tb_x11_clipboard_of_id(tb_window_system *system, tb_clipboard_id id)
{
    tb_x11_clipboard *const clipboard = tb_x11_clipboard_of(system);

    return &clipboard->selections[id == TB_CLIPBOARD_PRIMARY ? 1 : 0];
}

static tb_clipboard_result tb_x11_clipboard_query(tb_window_system *system, tb_clipboard_id id,
                                                  const char *format)
{
    tb_x11_clipboard *const clipboard = tb_x11_clipboard_of(system);
    tb_x11_selection *const selection = tb_x11_clipboard_of_id(system, id);
    tb_x11_id target = TB_X11_NONE;
    bool latin1 = false;

    if (selection->owned)
    {
        return tb_clipboard_store_query(&selection->store, format);
    }
    if (clipboard->x.get_selection_owner(clipboard->display, selection->atom) == TB_X11_NONE)
    {
        return TB_CLIPBOARD_EMPTY;
    }
    return tb_x11_clipboard_choose(clipboard, selection, format, &target, &latin1);
}

static tb_clipboard_result tb_x11_clipboard_read(tb_window_system *system, tb_clipboard_id id,
                                                 const char *format, void **bytes, size_t *length)
{
    tb_x11_clipboard *const clipboard = tb_x11_clipboard_of(system);
    tb_x11_selection *const selection = tb_x11_clipboard_of_id(system, id);
    tb_clipboard_result result = TB_CLIPBOARD_OK;
    tb_clipboard_incoming_state state = TB_CLIPBOARD_INCOMING_WAITING;
    tb_x11_id target = TB_X11_NONE;
    bool latin1 = false;
    void *content = NULL;
    size_t content_length = 0;

    if (selection->owned)
    {
        /* This program's own: no question need be asked of the server. */
        return tb_clipboard_store_read(&selection->store, format, bytes, length);
    }
    if (clipboard->x.get_selection_owner(clipboard->display, selection->atom) == TB_X11_NONE)
    {
        return TB_CLIPBOARD_EMPTY;
    }
    result = tb_x11_clipboard_choose(clipboard, selection, format, &target, &latin1);
    if (result != TB_CLIPBOARD_OK)
    {
        return result;
    }
    state = tb_x11_clipboard_convert(clipboard, selection->atom, target, TB_X11_ANSWER_NANOSECONDS);
    if (state != TB_CLIPBOARD_INCOMING_DONE)
    {
        tb_clipboard_incoming_free(&clipboard->incoming);
        return tb_x11_clipboard_failure(state);
    }
    content = tb_clipboard_incoming_take(&clipboard->incoming, &content_length);
    if (latin1)
    {
        /* coverage-off: only an owner of before UTF8_STRING offers Latin-1 alone */
        void *const converted = tb_clipboard_latin1_to_utf8(content, content_length, length);
        tb_free(content);
        *bytes = converted;
        return TB_CLIPBOARD_OK;
        /* coverage-on */
    }
    *bytes = content;
    *length = content_length;
    return TB_CLIPBOARD_OK;
}

static tb_clipboard_result tb_x11_clipboard_write(tb_window_system *system, tb_clipboard_id id,
                                                  const tb_clipboard_item *items, size_t count)
{
    tb_x11_clipboard *const clipboard = tb_x11_clipboard_of(system);
    tb_x11_selection *const selection = tb_x11_clipboard_of_id(system, id);

    for (size_t index = 0; index < count; index++)
    {
        if (items[index].length > TB_CLIPBOARD_TRANSFER_LIMIT)
        {
            return TB_CLIPBOARD_TOO_LARGE;
        }
    }
    /* Nothing is offered by owning the selection with nothing to give: an
     * X selection without an owner is the same to whoever asks. */
    tb_clipboard_store_set(&selection->store, items, count);
    (void)clipboard->x.set_selection_owner(clipboard->display, selection->atom, clipboard->window,
                                           TB_X11_CURRENT_TIME);
    if (clipboard->x.get_selection_owner(clipboard->display, selection->atom) != clipboard->window)
    {
        /* coverage-off: the server gives a selection to whoever asks last */
        tb_clipboard_store_clear(&selection->store);
        selection->owned = false;
        return TB_CLIPBOARD_OS_ERROR;
        /* coverage-on */
    }
    selection->owned = true;
    selection->last_owner = clipboard->window;
    selection->changes++;
    return TB_CLIPBOARD_OK;
}

static uint64_t tb_x11_clipboard_change_count(tb_window_system *system, tb_clipboard_id id)
{
    tb_x11_clipboard *const clipboard = tb_x11_clipboard_of(system);
    tb_x11_selection *const selection = tb_x11_clipboard_of_id(system, id);

    if (!clipboard->has_xfixes)
    {
        /* coverage-off: every X server CI has runs XFixes, which counts for itself */
        const tb_x11_id owner =
            clipboard->x.get_selection_owner(clipboard->display, selection->atom);
        if (owner != selection->last_owner)
        {
            selection->last_owner = owner;
            selection->changes++;
        }
        /* coverage-on */
    }
    /* Never 0, which is what a clipboard that is not there counts. */
    return selection->changes + 1u;
}

const tb_clipboard_ops tb_x11_clipboard_ops = {
    .query = tb_x11_clipboard_query,
    .read = tb_x11_clipboard_read,
    .write = tb_x11_clipboard_write,
    .change_count = tb_x11_clipboard_change_count,
};

/* ---------------------------------------------------------------------------
 * Events, opening and closing.
 * ------------------------------------------------------------------------- */

bool tb_x11_clipboard_event(tb_x11_clipboard *clipboard, void *event)
{
    int type = 0;

    if (clipboard == NULL)
    {
        return false;
    }
    type = *(const int *)event;
    if (clipboard->has_xfixes && type == clipboard->xfixes_event_base + TB_XFIXES_SELECTION_NOTIFY)
    {
        const tb_xfixes_selection_notify *const changed = (const tb_xfixes_selection_notify *)event;
        tb_x11_selection *const selection =
            tb_x11_clipboard_selection(clipboard, changed->selection);
        /* This program's own copy was counted when it was made. */
        if (selection != NULL && changed->owner != clipboard->window)
        {
            selection->changes++;
        }
        return true;
    }
    switch (type)
    {
    case TB_X11_SELECTION_REQUEST:
        tb_x11_clipboard_forget_stale(clipboard);
        tb_x11_clipboard_answer(clipboard, (const tb_x11_selection_request *)event);
        return true;
    case TB_X11_SELECTION_CLEAR: {
        const tb_x11_selection_clear *const cleared = (const tb_x11_selection_clear *)event;
        tb_x11_selection *const selection =
            tb_x11_clipboard_selection(clipboard, cleared->selection);
        if (selection != NULL)
        {
            /* Another program copied: what this one offered is not asked
             * for again. */
            selection->owned = false;
            tb_clipboard_store_clear(&selection->store);
        }
        return true;
    }
    case TB_X11_SELECTION_NOTIFY:
        if (((const tb_x11_selection_notify *)event)->requestor != clipboard->window)
        {
            /* coverage-off: answers are sent to the window that asked */
            return false;
            /* coverage-on */
        }
        tb_x11_clipboard_on_notify(clipboard, (const tb_x11_selection_notify *)event);
        return true;
    case TB_X11_PROPERTY_NOTIFY: {
        const tb_x11_property_notify *const changed = (const tb_x11_property_notify *)event;
        if (changed->window != clipboard->window)
        {
            return tb_x11_clipboard_send_part(clipboard, changed);
        }
        if (changed->atom == clipboard->property && changed->state == TB_X11_PROPERTY_NEW_VALUE &&
            clipboard->incoming.state == TB_CLIPBOARD_INCOMING_PARTS)
        {
            tb_x11_clipboard_on_part(clipboard);
        }
        return true;
    }
    default:
        break;
    }
    return false;
}

tb_x11_clipboard *tb_x11_clipboard_open(tb_window_system *system, void *display, unsigned long root)
{
    tb_x11_clipboard *const clipboard = (tb_x11_clipboard *)tb_calloc(1, sizeof(tb_x11_clipboard));
    long request_bytes = 0;

    clipboard->system = system;
    clipboard->display = display;
    if (!tb_x11_clipboard_load(clipboard))
    {
        /* coverage-off: see tb_x11_clipboard_load() */
        tb_library_close(clipboard->xlib);
        tb_free(clipboard);
        return NULL;
        /* coverage-on */
    }
    clipboard->outgoing = TB_ARRAY_CREATE(NULL, tb_x11_outgoing);
    clipboard->window = clipboard->x.create_simple_window(display, root, -10, -10, 1, 1, 0, 0, 0);
    (void)clipboard->x.select_input(display, clipboard->window, TB_X11_PROPERTY_CHANGE_MASK);
    clipboard->selections[0].atom = tb_x11_clipboard_atom(clipboard, "CLIPBOARD");
    clipboard->selections[1].atom = TB_X11_PRIMARY_ATOM;
    clipboard->targets = tb_x11_clipboard_atom(clipboard, "TARGETS");
    clipboard->incr = tb_x11_clipboard_atom(clipboard, "INCR");
    clipboard->utf8_string = tb_x11_clipboard_atom(clipboard, "UTF8_STRING");
    clipboard->manager = tb_x11_clipboard_atom(clipboard, "CLIPBOARD_MANAGER");
    clipboard->save_targets = tb_x11_clipboard_atom(clipboard, "SAVE_TARGETS");
    clipboard->property = tb_x11_clipboard_atom(clipboard, "TENACIOUS_BADGER_CLIPBOARD");
    /* A part is half of what a request holds, which Xlib counts in 32-bit
     * units, so that the request's own fields fit beside it. */
    request_bytes = clipboard->x.max_request_size(display) * 4L;
    clipboard->part_size = request_bytes > 0 ? (size_t)request_bytes / 2u : TB_X11_SMALLEST_PART;
    if (clipboard->part_size < TB_X11_SMALLEST_PART)
    {
        /* coverage-off: every X server's requests hold 64 KiB at least */
        clipboard->part_size = TB_X11_SMALLEST_PART;
        /* coverage-on */
    }
    if (clipboard->part_size > TB_X11_LARGEST_PART)
    {
        /* coverage-off: only a server with the largest requests exceeds it */
        clipboard->part_size = TB_X11_LARGEST_PART;
        /* coverage-on */
    }
    tb_x11_clipboard_load_xfixes(clipboard);
    return clipboard;
}

void tb_x11_clipboard_close(tb_x11_clipboard *clipboard)
{
    if (clipboard == NULL)
    {
        return;
    }
    if (clipboard->selections[0].owned && clipboard->selections[0].store.count > 0 &&
        clipboard->x.get_selection_owner(clipboard->display, clipboard->manager) != TB_X11_NONE)
    {
        /* coverage-off: CI's X server runs no clipboard manager */
        /* The manager asks for what is offered, target by target, while
         * this waits for it to say that it has them; the window system's
         * pump answers it. Without a list of targets, it saves them all. */
        (void)tb_x11_clipboard_convert(clipboard, clipboard->manager, clipboard->save_targets,
                                       TB_X11_HANDOFF_NANOSECONDS);
        /* coverage-on */
    }
    for (size_t index = 0; index < tb_array_length(clipboard->outgoing); index++)
    {
        /* coverage-off: only a reader mid-transfer at closing leaves content unsent */
        tb_free(TB_ARRAY_AT(clipboard->outgoing, tb_x11_outgoing, index)->bytes);
        /* coverage-on */
    }
    tb_array_destroy(clipboard->outgoing);
    tb_clipboard_incoming_free(&clipboard->incoming);
    tb_clipboard_store_clear(&clipboard->selections[0].store);
    tb_clipboard_store_clear(&clipboard->selections[1].store);
    /* The server takes the selections from a window that is gone. */
    (void)clipboard->x.destroy_window(clipboard->display, clipboard->window);
    (void)clipboard->x.flush(clipboard->display);
    tb_library_close(clipboard->xfixes_library);
    tb_library_close(clipboard->xlib);
    tb_free(clipboard);
}
