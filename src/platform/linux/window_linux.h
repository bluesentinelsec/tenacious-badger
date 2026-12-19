/* Private to Linux windowing: the two backends, and what they share. */
#ifndef TB_LINUX_WINDOW_H
#define TB_LINUX_WINDOW_H

#include "../shared/clipboard_transfer.h"
#include "../shared/window.h"

#include "badger/library.h"
#include <stdbool.h>
#include <stdint.h>

/* Connect to a Wayland compositor; UNAVAILABLE without one. */
tb_window_result tb_wayland_open(tb_window_system *system, tb_window_error *error);

/* While EGL presents, configure events change size and scale without attaching a placeholder. */
void tb_wl_rendering(tb_window *window, bool active);

/* GLX installs XCloseDisplay callbacks. The display owns this library
 * reference until those callbacks finish. Called by its window thread. */
tb_library *tb_x11_glx_library(tb_window *window);

/* Connect to an X server; UNAVAILABLE without one. */
tb_window_result tb_x11_open(tb_window_system *system, tb_window_error *error);

/* ---------------------------------------------------------------------------
 * The clipboards: X11's selections (window_x11_clipboard.c) and Wayland's
 * data device (window_wayland_clipboard.c). Each backend makes one when it
 * opens, gives it what the clipboard needs to hear of, and closes it before
 * its connection.
 * ------------------------------------------------------------------------- */

typedef struct tb_x11_clipboard tb_x11_clipboard;

/* The X11 clipboard, for tb_window_system::clipboard. */
extern const tb_clipboard_ops tb_x11_clipboard_ops;

/* Make the clipboard of an X11 window system, on its Display and the root
 * window of its screen; NULL when Xlib lacks what it calls. */
tb_x11_clipboard *tb_x11_clipboard_open(tb_window_system *system, void *display,
                                        unsigned long root);

/* Hand what the program offers to the clipboard manager, where one runs,
 * and release the clipboard: before the display closes, while the window
 * system still pumps. NULL is ignored. */
void tb_x11_clipboard_close(tb_x11_clipboard *clipboard);

/* Give the clipboard an event of the display's, an XEvent; true when it was
 * the clipboard's, and is nobody else's. A NULL clipboard takes none. */
bool tb_x11_clipboard_event(tb_x11_clipboard *clipboard, void *event);

/* The clipboard of an X11 window system; defined with the window system. */
tb_x11_clipboard *tb_x11_clipboard_of(const tb_window_system *system);

typedef struct tb_wl_clipboard tb_wl_clipboard;

/* The Wayland clipboard, for tb_window_system::clipboard. */
extern const tb_clipboard_ops tb_wl_clipboard_ops;

/* Make the clipboard of a Wayland window system, on its wl_display; NULL
 * when libwayland-client lacks what it calls. */
tb_wl_clipboard *tb_wl_clipboard_open(tb_window_system *system, void *display);

/* The registry announced a global: the clipboard binds the data device
 * manager when it is that. `registry` is the wl_registry. A NULL clipboard
 * binds nothing. */
void tb_wl_clipboard_global(tb_wl_clipboard *clipboard, void *registry, uint32_t name,
                            const char *interface, uint32_t version);

/* The window system bound its seat, a wl_seat: the clipboard is the
 * seat's. */
void tb_wl_clipboard_seat(tb_wl_clipboard *clipboard, void *seat);

/* An event of the keyboard or the mouse came with this serial: a copy needs
 * the serial of a recent one. */
void tb_wl_clipboard_serial(tb_wl_clipboard *clipboard, uint32_t serial);

/* Release the clipboard: before the seat is released and the display
 * disconnected. NULL is ignored. */
void tb_wl_clipboard_close(tb_wl_clipboard *clipboard);

/* The clipboard of a Wayland window system; defined with the window
 * system. */
tb_wl_clipboard *tb_wl_clipboard_of(const tb_window_system *system);

/* Read a descriptor to its end without holding the thread: wait for it to
 * be readable, calling `pump` whenever `other`, a second descriptor, is, so
 * that the window system's events are read meanwhile; `other` may be -1,
 * for none. False when nothing came for `patience` nanoseconds, or the read
 * failed; the transfer is then unfinished. The descriptor must not block;
 * the caller closes it. */
bool tb_linux_read_all(int descriptor, int other, void (*pump)(void *context), void *context,
                       uint64_t patience, tb_clipboard_incoming *incoming);

/* Write bytes to a descriptor another program reads, and close it: all of
 * them, unless the reader stops reading for `patience` nanoseconds or goes
 * away, which is no signal to this program. True when all were written. */
bool tb_linux_write_all(int descriptor, const void *bytes, size_t length, uint64_t patience);

/* Wayland and X11 have no dialog of their own to ask a question with. */
tb_window_result tb_linux_confirm(tb_window *window, const char *title, const char *message,
                                  bool *confirmed);

/* The key a Linux input event code names: evdev's KEY_* values, which both
 * Wayland and X11 (less 8) report. */
tb_key tb_linux_key(uint32_t code);
uint32_t tb_linux_keycode(tb_key key);

/* The button a Linux input event code names: evdev's BTN_* values, which
 * Wayland reports; none for a code of no mouse button. */
tb_mouse_button tb_linux_button(uint32_t code);

/* How far an XInput2 raw motion event moved, from its valuators: the mask
 * of those it has, `mask_length` bytes, and their values, in order. A
 * valuator it lacks moved 0. */
void tb_x11_raw_motion(const unsigned char *mask, int mask_length, const double *raw_values,
                       double *delta_x, double *delta_y);

/* Read the compositor's entire NUL-terminated keymap from byte zero. The
 * caller frees the returned text and always retains ownership of fd. */
char *tb_wl_read_keymap(int fd, uint32_t size);

/* Wayland's repeating key, timed against the monotonic clock. */
typedef struct tb_wl_repeat
{
    uint64_t delay;
    uint64_t interval;
    uint64_t started;
    uint64_t duration;
    uint32_t key;
    bool active;
} tb_wl_repeat;

void tb_wl_repeat_configure(tb_wl_repeat *repeat, int32_t rate, int32_t delay, uint64_t now);
void tb_wl_repeat_key(tb_wl_repeat *repeat, uint32_t key, bool down, bool repeatable, uint64_t now);
uint64_t tb_wl_repeat_wait(const tb_wl_repeat *repeat, uint64_t now, uint64_t timeout);
bool tb_wl_repeat_due(tb_wl_repeat *repeat, uint64_t now);

/* A pipe that wakes a backend's wait, both ends non-blocking. */
typedef struct tb_linux_waker
{
    int read_end;
    int write_end;
} tb_linux_waker;

bool tb_linux_waker_open(tb_linux_waker *waker);
void tb_linux_waker_close(tb_linux_waker *waker);
/* Thread-safe. */
void tb_linux_waker_wake(tb_linux_waker *waker);
/* Empty the pipe; true when it held a wake. */
bool tb_linux_waker_drain(tb_linux_waker *waker);

/* Wait until one of two descriptors can be read, or time passes; returns
 * which could: bit 0 for the first, bit 1 for the second. */
unsigned tb_linux_wait(int first, int second, uint64_t nanoseconds);

#endif
