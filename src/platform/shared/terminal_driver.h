/* What the shared front of the terminal interface (src/terminal/terminal.c)
 * and each platform's terminal driver share: the table of functions a driver
 * fills in, and the input a driver hands to the front. The front decodes,
 * queues events, and writes the sequences that turn reports on and off; a
 * driver only moves bytes and modes. */
#ifndef TB_PLATFORM_SHARED_TERMINAL_DRIVER_H
#define TB_PLATFORM_SHARED_TERMINAL_DRIVER_H

#include "badger/terminal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Where a driver puts what it read: bytes for the decoder, in the order
 * they came, and events it decoded itself, such as Windows' resize records.
 * Both functions are required. */
typedef struct tb_terminal_input
{
    void (*bytes)(void *context, const char *bytes, size_t length);
    void (*event)(void *context, const tb_terminal_event *event);
    void *context;
} tb_terminal_input;

/* What a driver does; each function is required. `native` is the driver's
 * own state, as it gave it to tb_terminal_create(). */
typedef struct tb_terminal_driver
{
    /* Give back what opening changed, and release the state. The terminal
     * is no longer raw when this is called. */
    void (*release)(void *native);
    /* Enter raw mode. `leave` holds the bytes that turn the reports off
     * again, for the driver to write when the process ends in raw mode;
     * the driver copies them. */
    tb_terminal_result (*enter_raw)(void *native, const char *leave, size_t leave_length,
                                    tb_terminal_error *error);
    /* Put back the mode that enter_raw replaced. */
    void (*leave_raw)(void *native);
    /* The size now; false when the system does not say. */
    bool (*size)(void *native, tb_terminal_size *size);
    /* Wait up to `nanoseconds` (or forever, for TB_TERMINAL_WAIT_FOREVER)
     * for input, and hand what came to `input`. OK when something was read,
     * though it may decode to nothing; TIMEOUT; CLOSED at the end of the
     * input; SYSTEM_ERROR. */
    tb_terminal_result (*receive)(void *native, uint64_t nanoseconds,
                                  const tb_terminal_input *input, tb_terminal_error *error);
    /* Write every byte, or say why not. */
    tb_terminal_result (*send)(void *native, const char *bytes, size_t length,
                               tb_terminal_error *error);
} tb_terminal_driver;

/* Make the front of a terminal around a driver; the terminal owns `native`
 * from then on, and closes it with the driver. Never fails. */
tb_terminal *tb_terminal_create(const tb_terminal_driver *driver, void *native,
                                const tb_terminal_options *options);

/* Fill in an error, if there is one to fill, and return its result.
 * `message` is a format for tb_fmt_buffer(). */
tb_terminal_result tb_terminal_fail(tb_terminal_error *error, tb_terminal_result result,
                                    const char *format, ...);

#endif
