/* Wayland: the clipboard, as the core protocol's data device, through
 * libwayland-client.so.0 loaded at run time, whose data it also takes the
 * protocol's interfaces from.
 *
 * A seat has a data device. The compositor tells the client that has the
 * keyboard what the selection is, as a data offer that lists its MIME
 * types; a client that does not have the keyboard is told nothing, and
 * finds the clipboard empty. Reading asks the offer to write one type into
 * a pipe, which is read without holding the thread: the window system's
 * events are read meanwhile, and the read gives up after a second without
 * progress. Copying makes a data source that lists its types, and sets it
 * as the selection with the serial of a recent event of the keyboard or
 * the mouse, without which a compositor refuses; the content stays here,
 * and is written into the pipe of whoever asks for it while the window
 * system is open. When the window system closes, the content goes with it,
 * unless a clipboard manager took a copy: the protocol has no way to hand
 * it over.
 *
 * A compositor without the data device manager, or without a seat, has no
 * clipboard: an unavailable capability. So is the primary selection, which
 * is another protocol. Text is offered and asked for by the names it has
 * (clipboard_transfer.h). */
#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "window_linux.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* How long the program that holds the content has to send more of it, and
 * how long one that reads this program's has to take more. */
#define TB_WL_TRANSFER_NANOSECONDS (UINT64_C(1000) * 1000000u)

/* Bytes read from a pipe at a time. */
#define TB_WL_READ_SIZE 16384

/* The highest version of the data device manager whose events are known. */
#define TB_WL_DATA_DEVICE_MANAGER_VERSION 3u

#define TB_WL_MARSHAL_DESTROY 1u

/* Requests, by their opcodes in the protocol's XML. */
enum
{
    TB_WL_REGISTRY_BIND = 0,
    TB_WL_MANAGER_CREATE_DATA_SOURCE = 0,
    TB_WL_MANAGER_GET_DATA_DEVICE = 1,
    TB_WL_SOURCE_OFFER = 0,
    TB_WL_SOURCE_DESTROY = 1,
    TB_WL_DEVICE_SET_SELECTION = 1,
    TB_WL_DEVICE_RELEASE = 2,
    TB_WL_OFFER_RECEIVE = 1,
    TB_WL_OFFER_DESTROY = 2
};

typedef void (*tb_wl_clipboard_handler)(void);

typedef struct tb_wl_clipboard_api
{
    void *(*marshal_flags)(void *proxy, uint32_t opcode, const void *interface, uint32_t version,
                           uint32_t flags, ...);
    int (*add_listener)(void *proxy, tb_wl_clipboard_handler *implementation, void *data);
    void (*destroy)(void *proxy);
    uint32_t (*get_version)(void *proxy);
    int (*flush)(void *display);
    int (*get_fd)(void *display);
} tb_wl_clipboard_api;

/* The protocol's interfaces, which libwayland exports as data. */
typedef struct tb_wl_clipboard_interfaces
{
    const void *manager;
    const void *device;
    const void *source;
    const void *offer;
} tb_wl_clipboard_interfaces;

/* What another program offers: a wl_data_offer and its MIME types. */
typedef struct tb_wl_offer
{
    tb_wl_clipboard *owner;
    void *proxy;
    char **types; /* The heap's, each the heap's. */
    size_t count;
} tb_wl_offer;

struct tb_wl_clipboard
{
    tb_window_system *system;
    tb_library *library;
    tb_wl_clipboard_api wl;
    tb_wl_clipboard_interfaces interfaces;
    void *display;
    void *manager; /* wl_data_device_manager; NULL where the compositor has none. */
    void *seat;
    void *device; /* wl_data_device; NULL without a manager or a seat. */
    uint32_t serial;
    bool has_serial;
    tb_array *announced;    /* tb_wl_offer *: offers not yet said to be of anything. */
    tb_wl_offer *selection; /* What the clipboard holds; NULL for nothing. */
    tb_wl_offer *drag;      /* What is dragged over a window, which is not taken. */
    void *source;           /* wl_data_source: what this program offers, while it does. */
    tb_clipboard_store store;
    bool owned;
    uint64_t changes;
    tb_clipboard_incoming incoming;
};

/* ---------------------------------------------------------------------------
 * Pipes: content is read from one, and written into another program's.
 * ------------------------------------------------------------------------- */

bool tb_linux_read_all(int descriptor, int other, void (*pump)(void *context), void *context,
                       uint64_t patience, tb_clipboard_incoming *incoming)
{
    char buffer[TB_WL_READ_SIZE] = {0};
    uint64_t deadline = tb_platform_clock_nanoseconds() + patience;

    for (;;)
    {
        const ssize_t count = read(descriptor, buffer, sizeof(buffer));
        struct pollfd descriptors[2] = {{.fd = descriptor, .events = POLLIN},
                                        {.fd = other, .events = POLLIN}};
        uint64_t now = 0;
        uint64_t milliseconds = 0;
        if (count > 0)
        {
            tb_clipboard_incoming_append(incoming, buffer, (size_t)count);
            if (tb_clipboard_incoming_finished(incoming))
            {
                /* Too large. */
                return false;
            }
            deadline = tb_platform_clock_nanoseconds() + patience;
            continue;
        }
        if (count == 0)
        {
            tb_clipboard_incoming_end(incoming);
            return true;
        }
        if (errno == EINTR)
        {
            /* coverage-off: only a signal that arrives during the read interrupts it */
            continue;
            /* coverage-on */
        }
        if (errno != EAGAIN && errno != EWOULDBLOCK)
        {
            return false;
        }
        now = tb_platform_clock_nanoseconds();
        if (now >= deadline)
        {
            return false;
        }
        milliseconds = (deadline - now + 999999u) / 1000000u;
        if (poll(descriptors, 2, milliseconds > 1000u ? 1000 : (int)milliseconds) > 0 &&
            (descriptors[1].revents & (POLLIN | POLLHUP | POLLERR)) != 0 && pump != NULL)
        {
            pump(context);
        }
    }
}

bool tb_linux_write_all(int descriptor, const void *bytes, size_t length, uint64_t patience)
{
    const char *const content = (const char *)bytes;
    const int milliseconds = (int)((patience + 999999u) / 1000000u);
    sigset_t pipe_signal;
    sigset_t previous;
    sigset_t pending;
    bool pending_before = false;
    size_t written = 0;

    /* A reader that goes away before it has read everything makes the
     * write raise SIGPIPE, which would end the program: the signal is held
     * back for the write, and taken away if the write raised it. */
    (void)sigemptyset(&pipe_signal);
    (void)sigaddset(&pipe_signal, SIGPIPE);
    (void)pthread_sigmask(SIG_BLOCK, &pipe_signal, &previous);
    (void)sigemptyset(&pending);
    (void)sigpending(&pending);
    pending_before = sigismember(&pending, SIGPIPE) == 1;
    /* The pipe is another program's: it is written without blocking, so
     * that a reader that stops reading cannot hold this program. */
    (void)fcntl(descriptor, F_SETFL, fcntl(descriptor, F_GETFL) | O_NONBLOCK);
    while (written < length)
    {
        const ssize_t count = write(descriptor, content + written, length - written);
        struct pollfd writable = {.fd = descriptor, .events = POLLOUT};
        if (count > 0)
        {
            written += (size_t)count;
            continue;
        }
        if (count < 0 && errno == EINTR)
        {
            /* coverage-off: only a signal that arrives during the write interrupts it */
            continue;
            /* coverage-on */
        }
        if (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        {
            break;
        }
        if (poll(&writable, 1, milliseconds) <= 0 || (writable.revents & POLLOUT) == 0)
        {
            break;
        }
    }
    (void)close(descriptor);
    (void)sigemptyset(&pending);
    (void)sigpending(&pending);
    if (!pending_before && sigismember(&pending, SIGPIPE) == 1)
    {
        const struct timespec at_once = {0};
        (void)sigtimedwait(&pipe_signal, NULL, &at_once);
    }
    (void)pthread_sigmask(SIG_SETMASK, &previous, NULL);
    return written == length;
}

/* ---------------------------------------------------------------------------
 * Loading, and the globals.
 * ------------------------------------------------------------------------- */

static bool tb_wl_clipboard_load(tb_wl_clipboard *clipboard)
{
    static const char *const functions[] = {
        "wl_proxy_marshal_flags", "wl_proxy_add_listener", "wl_proxy_destroy",
        "wl_proxy_get_version",   "wl_display_flush",      "wl_display_get_fd",
    };
    static const char *const interfaces[] = {
        "wl_data_device_manager_interface",
        "wl_data_device_interface",
        "wl_data_source_interface",
        "wl_data_offer_interface",
    };
    enum
    {
        FUNCTIONS = sizeof(functions) / sizeof(functions[0]),
        INTERFACES = sizeof(interfaces) / sizeof(interfaces[0])
    };
    tb_library_function found[FUNCTIONS] = {0};
    tb_library_binding bindings[FUNCTIONS] = TB_ZERO;
    const void *data[INTERFACES] = {NULL};

    TB_STATIC_ASSERT(sizeof(tb_wl_clipboard_api) == FUNCTIONS * sizeof(tb_library_function),
                     "the clipboard's libwayland table has a function for each name");
    TB_STATIC_ASSERT(sizeof(tb_wl_clipboard_interfaces) == INTERFACES * sizeof(const void *),
                     "the clipboard's table has an interface for each name");
    for (size_t index = 0; index < FUNCTIONS; index++)
    {
        bindings[index] = TB_LITERAL(tb_library_binding){
            .name = functions[index], .function = &found[index], .required = true};
    }
    /* The library is loaded already: the display is its own. */
    if (tb_library_open("libwayland-client.so.0", TB_LIBRARY_SEARCH_SYSTEM, &clipboard->library,
                        NULL) != TB_LIBRARY_OK ||
        tb_library_bind(clipboard->library, bindings, FUNCTIONS, NULL) != TB_LIBRARY_OK)
    {
        /* coverage-off: every libwayland-client since 1.20 exports these */
        return false;
        /* coverage-on */
    }
    for (size_t index = 0; index < INTERFACES; index++)
    {
        void *interface = NULL;
        if (tb_library_find_data(clipboard->library, interfaces[index], &interface, NULL) !=
            TB_LIBRARY_OK)
        {
            /* coverage-off: libwayland-client exports every core interface */
            return false;
            /* coverage-on */
        }
        data[index] = interface;
    }
    memcpy(&clipboard->wl, found, sizeof(clipboard->wl));
    memcpy(&clipboard->interfaces, data, sizeof(clipboard->interfaces));
    return true;
}

tb_wl_clipboard *tb_wl_clipboard_open(tb_window_system *system, void *display)
{
    tb_wl_clipboard *const clipboard = (tb_wl_clipboard *)tb_calloc(1, sizeof(tb_wl_clipboard));

    clipboard->system = system;
    clipboard->display = display;
    if (!tb_wl_clipboard_load(clipboard))
    {
        /* coverage-off: see tb_wl_clipboard_load() */
        tb_library_close(clipboard->library);
        tb_free(clipboard);
        return NULL;
        /* coverage-on */
    }
    clipboard->announced = TB_ARRAY_CREATE(NULL, tb_wl_offer *);
    return clipboard;
}

static void tb_wl_clipboard_make_device(tb_wl_clipboard *clipboard);

void tb_wl_clipboard_global(tb_wl_clipboard *clipboard, void *registry, uint32_t name,
                            const char *interface, uint32_t version)
{
    const uint32_t bound =
        version < TB_WL_DATA_DEVICE_MANAGER_VERSION ? version : TB_WL_DATA_DEVICE_MANAGER_VERSION;

    if (clipboard == NULL || clipboard->manager != NULL ||
        !tb_str_equal(interface, "wl_data_device_manager"))
    {
        return;
    }
    clipboard->manager =
        clipboard->wl.marshal_flags(registry, TB_WL_REGISTRY_BIND, clipboard->interfaces.manager,
                                    bound, 0, name, "wl_data_device_manager", bound, NULL);
    tb_wl_clipboard_make_device(clipboard);
}

void tb_wl_clipboard_seat(tb_wl_clipboard *clipboard, void *seat)
{
    if (clipboard == NULL)
    {
        /* coverage-off: see tb_wl_clipboard_load() */
        return;
        /* coverage-on */
    }
    /* coverage-off: the headless compositor that CI tests under has no seat, so no data device;
     * the pipes, the store and the choice of a type are tested without a compositor */
    clipboard->seat = seat;
    tb_wl_clipboard_make_device(clipboard);
    /* coverage-on */
}

void tb_wl_clipboard_serial(tb_wl_clipboard *clipboard, uint32_t serial)
{
    /* coverage-off: see tb_wl_clipboard_seat() */
    if (clipboard == NULL)
    {
        return;
    }
    clipboard->serial = serial;
    clipboard->has_serial = true;
    /* coverage-on */
}

/* ---------------------------------------------------------------------------
 * Offers: what other programs hold.
 * ------------------------------------------------------------------------- */

/* coverage-off: see tb_wl_clipboard_seat() */

static void tb_wl_clipboard_destroy_offer(tb_wl_clipboard *clipboard, tb_wl_offer *offer)
{
    if (offer == NULL)
    {
        return;
    }
    (void)clipboard->wl.marshal_flags(offer->proxy, TB_WL_OFFER_DESTROY, NULL,
                                      clipboard->wl.get_version(offer->proxy),
                                      TB_WL_MARSHAL_DESTROY);
    for (size_t index = 0; index < offer->count; index++)
    {
        tb_free(offer->types[index]);
    }
    tb_free(offer->types);
    tb_free(offer);
}

/* Take an announced offer out of those not yet said to be of anything. */
static tb_wl_offer *tb_wl_clipboard_claim(tb_wl_clipboard *clipboard, void *proxy)
{
    for (size_t index = 0; index < tb_array_length(clipboard->announced); index++)
    {
        tb_wl_offer *const offer = *TB_ARRAY_AT(clipboard->announced, tb_wl_offer *, index);
        if (offer->proxy == proxy)
        {
            tb_array_remove(clipboard->announced, index, NULL);
            return offer;
        }
    }
    return NULL;
}

static void tb_wl_offer_type(void *data, void *proxy, const char *type)
{
    tb_wl_offer *const offer = (tb_wl_offer *)data;

    (void)proxy;
    offer->types = (char **)tb_realloc_array(offer->types, offer->count + 1u, sizeof(char *));
    offer->types[offer->count] = tb_str_dup(NULL, type);
    offer->count++;
}

static void tb_wl_offer_source_actions(void *data, void *proxy, uint32_t actions)
{
    (void)data;
    (void)proxy;
    (void)actions;
}

static void tb_wl_offer_action(void *data, void *proxy, uint32_t action)
{
    (void)data;
    (void)proxy;
    (void)action;
}

static struct
{
    void (*offer)(void *, void *, const char *);
    void (*source_actions)(void *, void *, uint32_t);
    void (*action)(void *, void *, uint32_t);
} tb_wl_offer_listener = {tb_wl_offer_type, tb_wl_offer_source_actions, tb_wl_offer_action};

/* The compositor announces an offer, then says what it is of. */
static void tb_wl_device_data_offer(void *data, void *device, void *proxy)
{
    tb_wl_clipboard *const clipboard = (tb_wl_clipboard *)data;
    tb_wl_offer *const offer = (tb_wl_offer *)tb_calloc(1, sizeof(tb_wl_offer));

    (void)device;
    offer->owner = clipboard;
    offer->proxy = proxy;
    (void)clipboard->wl.add_listener(proxy, (tb_wl_clipboard_handler *)&tb_wl_offer_listener,
                                     offer);
    (void)tb_array_push(clipboard->announced, &offer);
}

/* A drag came over a window: its offer is not taken, only let go. */
static void tb_wl_device_enter(void *data, void *device, uint32_t serial, void *surface, int32_t x,
                               int32_t y, void *proxy)
{
    tb_wl_clipboard *const clipboard = (tb_wl_clipboard *)data;

    (void)device;
    (void)serial;
    (void)surface;
    (void)x;
    (void)y;
    tb_wl_clipboard_destroy_offer(clipboard, clipboard->drag);
    clipboard->drag = proxy != NULL ? tb_wl_clipboard_claim(clipboard, proxy) : NULL;
}

static void tb_wl_device_leave(void *data, void *device)
{
    tb_wl_clipboard *const clipboard = (tb_wl_clipboard *)data;

    (void)device;
    tb_wl_clipboard_destroy_offer(clipboard, clipboard->drag);
    clipboard->drag = NULL;
}

static void tb_wl_device_motion(void *data, void *device, uint32_t time, int32_t x, int32_t y)
{
    (void)data;
    (void)device;
    (void)time;
    (void)x;
    (void)y;
}

static void tb_wl_device_drop(void *data, void *device)
{
    (void)data;
    (void)device;
}

/* The clipboard's content changed, or the window gained the keyboard and is
 * told what the clipboard holds. */
static void tb_wl_device_selection(void *data, void *device, void *proxy)
{
    tb_wl_clipboard *const clipboard = (tb_wl_clipboard *)data;

    (void)device;
    tb_wl_clipboard_destroy_offer(clipboard, clipboard->selection);
    clipboard->selection = proxy != NULL ? tb_wl_clipboard_claim(clipboard, proxy) : NULL;
    /* This program's own copy was counted when it was made. */
    if (!clipboard->owned)
    {
        clipboard->changes++;
    }
}

static struct
{
    void (*data_offer)(void *, void *, void *);
    void (*enter)(void *, void *, uint32_t, void *, int32_t, int32_t, void *);
    void (*leave)(void *, void *);
    void (*motion)(void *, void *, uint32_t, int32_t, int32_t);
    void (*drop)(void *, void *);
    void (*selection)(void *, void *, void *);
} tb_wl_device_listener = {tb_wl_device_data_offer, tb_wl_device_enter, tb_wl_device_leave,
                           tb_wl_device_motion,     tb_wl_device_drop,  tb_wl_device_selection};

/* coverage-on */

static void tb_wl_clipboard_make_device(tb_wl_clipboard *clipboard)
{
    if (clipboard->manager == NULL || clipboard->seat == NULL || clipboard->device != NULL)
    {
        return;
    }
    /* coverage-off: see tb_wl_clipboard_seat() */
    clipboard->device = clipboard->wl.marshal_flags(
        clipboard->manager, TB_WL_MANAGER_GET_DATA_DEVICE, clipboard->interfaces.device,
        clipboard->wl.get_version(clipboard->manager), 0, NULL, clipboard->seat);
    (void)clipboard->wl.add_listener(clipboard->device,
                                     (tb_wl_clipboard_handler *)&tb_wl_device_listener, clipboard);
    /* coverage-on */
}

/* ---------------------------------------------------------------------------
 * The source: what this program holds.
 * ------------------------------------------------------------------------- */

/* coverage-off: see tb_wl_clipboard_seat() */

static void tb_wl_clipboard_destroy_source(tb_wl_clipboard *clipboard)
{
    if (clipboard->source == NULL)
    {
        return;
    }
    (void)clipboard->wl.marshal_flags(clipboard->source, TB_WL_SOURCE_DESTROY, NULL,
                                      clipboard->wl.get_version(clipboard->source),
                                      TB_WL_MARSHAL_DESTROY);
    clipboard->source = NULL;
}

static void tb_wl_source_target(void *data, void *source, const char *type)
{
    (void)data;
    (void)source;
    (void)type;
}

/* Another program asks for the content in one of its types: it is written
 * into the pipe the program gave, which is then closed. */
static void tb_wl_source_send(void *data, void *source, const char *type, int32_t descriptor)
{
    tb_wl_clipboard *const clipboard = (tb_wl_clipboard *)data;
    size_t length = 0;
    void *const bytes = tb_clipboard_store_serve(&clipboard->store, type, &length);

    (void)source;
    (void)tb_linux_write_all(descriptor, bytes, length, TB_WL_TRANSFER_NANOSECONDS);
    tb_free(bytes);
}

/* Another program copied: what this one offered is not asked for again. */
static void tb_wl_source_cancelled(void *data, void *source)
{
    tb_wl_clipboard *const clipboard = (tb_wl_clipboard *)data;

    if (source != clipboard->source)
    {
        return;
    }
    tb_wl_clipboard_destroy_source(clipboard);
    tb_clipboard_store_clear(&clipboard->store);
    clipboard->owned = false;
    clipboard->changes++;
}

static void tb_wl_source_drop_performed(void *data, void *source)
{
    (void)data;
    (void)source;
}

static void tb_wl_source_finished(void *data, void *source)
{
    (void)data;
    (void)source;
}

static void tb_wl_source_action(void *data, void *source, uint32_t action)
{
    (void)data;
    (void)source;
    (void)action;
}

static struct
{
    void (*target)(void *, void *, const char *);
    void (*send)(void *, void *, const char *, int32_t);
    void (*cancelled)(void *, void *);
    void (*dnd_drop_performed)(void *, void *);
    void (*dnd_finished)(void *, void *);
    void (*action)(void *, void *, uint32_t);
} tb_wl_source_listener = {tb_wl_source_target,    tb_wl_source_send,
                           tb_wl_source_cancelled, tb_wl_source_drop_performed,
                           tb_wl_source_finished,  tb_wl_source_action};

/* Say that the source has a type. */
static void tb_wl_clipboard_offer_type(tb_wl_clipboard *clipboard, void *source, const char *type)
{
    (void)clipboard->wl.marshal_flags(source, TB_WL_SOURCE_OFFER, NULL,
                                      clipboard->wl.get_version(source), 0, type);
}

/* coverage-on */

/* ---------------------------------------------------------------------------
 * The clipboard's table.
 * ------------------------------------------------------------------------- */

/* The clipboard, when the window system has one for the id: a compositor
 * with a data device manager and a seat, and the clipboard, not the primary
 * selection. */
static tb_wl_clipboard *tb_wl_clipboard_for(tb_window_system *system, tb_clipboard_id id)
{
    tb_wl_clipboard *const clipboard = tb_wl_clipboard_of(system);

    if (id != TB_CLIPBOARD_SYSTEM || clipboard == NULL || clipboard->device == NULL)
    {
        return NULL;
    }
    /* coverage-off: see tb_wl_clipboard_seat() */
    return clipboard;
    /* coverage-on */
}

static tb_clipboard_result tb_wl_clipboard_query(tb_window_system *system, tb_clipboard_id id,
                                                 const char *format)
{
    tb_wl_clipboard *const clipboard = tb_wl_clipboard_for(system, id);

    if (clipboard == NULL)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    /* coverage-off: see tb_wl_clipboard_seat() */
    if (clipboard->owned)
    {
        return tb_clipboard_store_query(&clipboard->store, format);
    }
    if (clipboard->selection == NULL || clipboard->selection->count == 0)
    {
        return TB_CLIPBOARD_EMPTY;
    }
    return tb_clipboard_choose_target(format, (const char *const *)clipboard->selection->types,
                                      clipboard->selection->count) != SIZE_MAX
               ? TB_CLIPBOARD_OK
               : TB_CLIPBOARD_NO_FORMAT;
    /* coverage-on */
}

/* coverage-off: see tb_wl_clipboard_seat() */

static void tb_wl_clipboard_pump(void *context)
{
    tb_wl_clipboard *const clipboard = (tb_wl_clipboard *)context;

    clipboard->system->ops->pump(clipboard->system, 0);
}

/* Have the selection's offer write one of its types into a pipe, and read
 * the pipe to its end. */
static tb_clipboard_result tb_wl_clipboard_receive(tb_wl_clipboard *clipboard, const char *type,
                                                   void **bytes, size_t *length)
{
    int ends[2] = {-1, -1};
    bool whole = false;

    if (pipe2(ends, O_CLOEXEC) != 0)
    {
        return TB_CLIPBOARD_OS_ERROR;
    }
    /* Only this end: the other is the holder's to write as it likes. */
    (void)fcntl(ends[0], F_SETFL, fcntl(ends[0], F_GETFL) | O_NONBLOCK);
    (void)clipboard->wl.marshal_flags(clipboard->selection->proxy, TB_WL_OFFER_RECEIVE, NULL,
                                      clipboard->wl.get_version(clipboard->selection->proxy), 0,
                                      type, ends[1]);
    /* The holder's end is its own once the request has it. */
    (void)close(ends[1]);
    (void)clipboard->wl.flush(clipboard->display);
    tb_clipboard_incoming_begin(&clipboard->incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    whole =
        tb_linux_read_all(ends[0], clipboard->wl.get_fd(clipboard->display), tb_wl_clipboard_pump,
                          clipboard, TB_WL_TRANSFER_NANOSECONDS, &clipboard->incoming);
    (void)close(ends[0]);
    if (!whole)
    {
        const bool too_large = clipboard->incoming.state == TB_CLIPBOARD_INCOMING_TOO_LARGE;
        tb_clipboard_incoming_free(&clipboard->incoming);
        return too_large ? TB_CLIPBOARD_TOO_LARGE : TB_CLIPBOARD_TIMED_OUT;
    }
    *bytes = tb_clipboard_incoming_take(&clipboard->incoming, length);
    return TB_CLIPBOARD_OK;
}

/* coverage-on */

static tb_clipboard_result tb_wl_clipboard_read(tb_window_system *system, tb_clipboard_id id,
                                                const char *format, void **bytes, size_t *length)
{
    tb_wl_clipboard *const clipboard = tb_wl_clipboard_for(system, id);

    if (clipboard == NULL)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    /* coverage-off: see tb_wl_clipboard_seat() */
    if (clipboard->owned)
    {
        /* This program's own: no pipe to itself. */
        return tb_clipboard_store_read(&clipboard->store, format, bytes, length);
    }
    if (clipboard->selection == NULL || clipboard->selection->count == 0)
    {
        return TB_CLIPBOARD_EMPTY;
    }
    {
        const size_t chosen = tb_clipboard_choose_target(
            format, (const char *const *)clipboard->selection->types, clipboard->selection->count);
        tb_clipboard_result result = TB_CLIPBOARD_NO_FORMAT;
        char type[TB_CLIPBOARD_FORMAT_CAPACITY] = {0};
        if (chosen == SIZE_MAX ||
            tb_str_length(clipboard->selection->types[chosen]) >= TB_CLIPBOARD_FORMAT_CAPACITY)
        {
            return TB_CLIPBOARD_NO_FORMAT;
        }
        /* A copy: the offer may be replaced while the pipe is read. */
        memcpy(type, clipboard->selection->types[chosen],
               tb_str_length(clipboard->selection->types[chosen]) + 1u);
        result = tb_wl_clipboard_receive(clipboard, type, bytes, length);
        if (result == TB_CLIPBOARD_OK && tb_clipboard_target_is_latin1(type))
        {
            void *const converted = tb_clipboard_latin1_to_utf8(*bytes, *length, length);
            tb_free(*bytes);
            *bytes = converted;
        }
        return result;
    }
    /* coverage-on */
}

static tb_clipboard_result tb_wl_clipboard_write(tb_window_system *system, tb_clipboard_id id,
                                                 const tb_clipboard_item *items, size_t count)
{
    tb_wl_clipboard *const clipboard = tb_wl_clipboard_for(system, id);

    if (clipboard == NULL)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    /* coverage-off: see tb_wl_clipboard_seat() */
    if (!clipboard->has_serial)
    {
        /* A compositor takes a selection only from a program that names an
         * event of the keyboard or the mouse, and this one has had none. */
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    {
        const uint32_t version = clipboard->wl.get_version(clipboard->device);
        void *source = NULL;
        if (count > 0)
        {
            source = clipboard->wl.marshal_flags(
                clipboard->manager, TB_WL_MANAGER_CREATE_DATA_SOURCE, clipboard->interfaces.source,
                clipboard->wl.get_version(clipboard->manager), 0, NULL);
            (void)clipboard->wl.add_listener(
                source, (tb_wl_clipboard_handler *)&tb_wl_source_listener, clipboard);
        }
        for (size_t index = 0; index < count; index++)
        {
            if (!tb_str_equal(items[index].format, TB_CLIPBOARD_TEXT))
            {
                tb_wl_clipboard_offer_type(clipboard, source, items[index].format);
                continue;
            }
            for (size_t name = 0; name < tb_clipboard_text_target_count(); name++)
            {
                tb_wl_clipboard_offer_type(clipboard, source, tb_clipboard_text_target(name));
            }
        }
        /* No source is no selection: the clipboard is emptied. */
        (void)clipboard->wl.marshal_flags(clipboard->device, TB_WL_DEVICE_SET_SELECTION, NULL,
                                          version, 0, source, clipboard->serial);
        tb_wl_clipboard_destroy_source(clipboard);
        clipboard->source = source;
        tb_clipboard_store_set(&clipboard->store, items, count);
        clipboard->owned = count > 0;
        clipboard->changes++;
        (void)clipboard->wl.flush(clipboard->display);
        return TB_CLIPBOARD_OK;
    }
    /* coverage-on */
}

static uint64_t tb_wl_clipboard_change_count(tb_window_system *system, tb_clipboard_id id)
{
    const tb_wl_clipboard *const clipboard = tb_wl_clipboard_for(system, id);

    if (clipboard == NULL)
    {
        return 0;
    }
    /* coverage-off: see tb_wl_clipboard_seat() */
    /* Never 0, which is what a clipboard that is not there counts. */
    return clipboard->changes + 1u;
    /* coverage-on */
}

const tb_clipboard_ops tb_wl_clipboard_ops = {
    .query = tb_wl_clipboard_query,
    .read = tb_wl_clipboard_read,
    .write = tb_wl_clipboard_write,
    .change_count = tb_wl_clipboard_change_count,
};

void tb_wl_clipboard_close(tb_wl_clipboard *clipboard)
{
    if (clipboard == NULL)
    {
        /* coverage-off: see tb_wl_clipboard_load() */
        return;
        /* coverage-on */
    }
    if (clipboard->device != NULL)
    {
        /* coverage-off: see tb_wl_clipboard_seat() */
        for (size_t index = 0; index < tb_array_length(clipboard->announced); index++)
        {
            tb_wl_clipboard_destroy_offer(clipboard,
                                          *TB_ARRAY_AT(clipboard->announced, tb_wl_offer *, index));
        }
        tb_wl_clipboard_destroy_offer(clipboard, clipboard->selection);
        tb_wl_clipboard_destroy_offer(clipboard, clipboard->drag);
        tb_wl_clipboard_destroy_source(clipboard);
        if (clipboard->wl.get_version(clipboard->device) >= 2)
        {
            (void)clipboard->wl.marshal_flags(clipboard->device, TB_WL_DEVICE_RELEASE, NULL,
                                              clipboard->wl.get_version(clipboard->device),
                                              TB_WL_MARSHAL_DESTROY);
        }
        else
        {
            clipboard->wl.destroy(clipboard->device);
        }
        /* coverage-on */
    }
    if (clipboard->manager != NULL)
    {
        /* wl_data_device_manager has no destructor request. */
        clipboard->wl.destroy(clipboard->manager);
    }
    tb_array_destroy(clipboard->announced);
    tb_clipboard_incoming_free(&clipboard->incoming);
    tb_clipboard_store_clear(&clipboard->store);
    tb_library_close(clipboard->library);
    tb_free(clipboard);
}
