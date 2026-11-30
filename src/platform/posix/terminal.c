#define _GNU_SOURCE
#define _DARWIN_C_SOURCE
/* The terminal driver of Linux and macOS: termios for raw mode, TIOCGWINSZ
 * for the size, SIGWINCH for resizes, and select() to wait, which, unlike
 * poll(), waits on a terminal on macOS too. A resize is passed from its
 * signal handler to the reader through a pipe. */
#include "terminal_posix.h"

#include "../shared/terminal_driver.h"

#include "badger/allocator.h"
#include "badger/assert.h"
#include "badger/platform.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

/* Bytes read from the terminal at a time. */
#define TB_POSIX_TERMINAL_READ_SIZE 256

/* Room for the sequences that turn the reports off. */
#define TB_POSIX_TERMINAL_LEAVE_CAPACITY 64

/* The signals after which raw mode is put back. The first four end the
 * process when they are not handled, and are raised again once the mode is
 * back. The others are faults: the handler returns, and the instruction that
 * faulted faults again, now to the handler that was there before, which
 * sees where it faulted. */
static const int tb_posix_terminal_signals[] = {SIGHUP,  SIGINT, SIGQUIT, SIGTERM, SIGABRT,
                                                SIGSEGV, SIGBUS, SIGFPE,  SIGILL};
#define TB_POSIX_TERMINAL_SIGNAL_COUNT                                                             \
    (sizeof(tb_posix_terminal_signals) / sizeof(tb_posix_terminal_signals[0]))
#define TB_POSIX_TERMINAL_FIRST_FAULT 5u

typedef struct tb_posix_terminal
{
    tb_allocator allocator;
    int input;
    int output;
    tb_terminal_size size; /* As last reported. */
} tb_posix_terminal;

/* The process's one terminal: whether it is open, the pipe its resizes come
 * through, and the handler of SIGWINCH that was there before. */
static tb_platform_atomic_size tb_posix_terminal_open_count;
static int tb_posix_terminal_resize_pipe[2] = {-1, -1};
static struct sigaction tb_posix_terminal_previous_resize;

/* What puts raw mode back, read by the handlers: set before `raw_active`
 * says so, and not changed while it does. */
static tb_platform_atomic_size tb_posix_terminal_raw_active;
static int tb_posix_terminal_raw_descriptor = -1;
static int tb_posix_terminal_raw_output = -1;
static struct termios tb_posix_terminal_cooked;
static char tb_posix_terminal_leave[TB_POSIX_TERMINAL_LEAVE_CAPACITY];
static size_t tb_posix_terminal_leave_length;
static struct sigaction tb_posix_terminal_previous[TB_POSIX_TERMINAL_SIGNAL_COUNT];
static bool tb_posix_terminal_exit_registered;

/* ---------------------------------------------------------------------------
 * Putting the mode back, from anywhere: only async-signal-safe calls.
 * ------------------------------------------------------------------------- */

static void tb_posix_terminal_write_all(int descriptor, const char *bytes, size_t length)
{
    while (length > 0)
    {
        const ssize_t written = write(descriptor, bytes, length);
        if (written < 0 && errno == EINTR)
        {
            continue;
        }
        if (written <= 0)
        {
            return;
        }
        bytes += written;
        length -= (size_t)written;
    }
}

/* Put the cooked mode back if raw mode is on; with `report_off`, write the
 * sequences that turn the reports off first, for a process that ends
 * without the front having done so. */
static void tb_posix_terminal_restore(bool report_off)
{
    if (tb_platform_atomic_size_exchange(&tb_posix_terminal_raw_active, 0) == 0)
    {
        return;
    }
    if (report_off)
    {
        tb_posix_terminal_write_all(tb_posix_terminal_raw_output, tb_posix_terminal_leave,
                                    tb_posix_terminal_leave_length);
    }
    while (tcsetattr(tb_posix_terminal_raw_descriptor, TCSADRAIN, &tb_posix_terminal_cooked) != 0 &&
           errno == EINTR)
    {
    }
}

static void tb_posix_terminal_at_exit(void)
{
    tb_posix_terminal_restore(true);
}

static size_t tb_posix_terminal_signal_index(int number)
{
    for (size_t index = 0; index < TB_POSIX_TERMINAL_SIGNAL_COUNT; index++)
    {
        if (tb_posix_terminal_signals[index] == number)
        {
            return index;
        }
    }
    return TB_POSIX_TERMINAL_SIGNAL_COUNT;
}

static void tb_posix_terminal_on_signal(int number, siginfo_t *information, void *context)
{
    const int saved_errno = errno;
    const size_t index = tb_posix_terminal_signal_index(number);

    (void)information;
    (void)context;
    tb_posix_terminal_restore(true);
    if (index < TB_POSIX_TERMINAL_SIGNAL_COUNT)
    {
        (void)sigaction(number, &tb_posix_terminal_previous[index], NULL);
        if (index < TB_POSIX_TERMINAL_FIRST_FAULT)
        {
            (void)raise(number);
        }
    }
    errno = saved_errno;
}

static bool tb_posix_terminal_handler_is_ours(int number)
{
    struct sigaction current = {0};
    if (sigaction(number, NULL, &current) != 0)
    {
        return false;
    }
    return (current.sa_flags & SA_SIGINFO) != 0 &&
           current.sa_sigaction == tb_posix_terminal_on_signal;
}

static void tb_posix_terminal_catch_signals(void)
{
    struct sigaction action = {0};
    action.sa_sigaction = tb_posix_terminal_on_signal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    (void)sigemptyset(&action.sa_mask);
    for (size_t index = 0; index < TB_POSIX_TERMINAL_SIGNAL_COUNT; index++)
    {
        (void)sigaction(tb_posix_terminal_signals[index], &action,
                        &tb_posix_terminal_previous[index]);
    }
}

/* Give each signal back the handler it had, unless another has replaced
 * ours since. */
static void tb_posix_terminal_release_signals(void)
{
    for (size_t index = 0; index < TB_POSIX_TERMINAL_SIGNAL_COUNT; index++)
    {
        const int number = tb_posix_terminal_signals[index];
        if (tb_posix_terminal_handler_is_ours(number))
        {
            (void)sigaction(number, &tb_posix_terminal_previous[index], NULL);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Resizes.
 * ------------------------------------------------------------------------- */

static void tb_posix_terminal_on_resize(int number, siginfo_t *information, void *context)
{
    const int saved_errno = errno;
    const char byte = 0;
    const ssize_t written = write(tb_posix_terminal_resize_pipe[1], &byte, 1);

    (void)written;
    /* A handler that was there before hears of it too. */
    const struct sigaction *previous = &tb_posix_terminal_previous_resize;
    if ((previous->sa_flags & SA_SIGINFO) != 0 && previous->sa_sigaction != NULL)
    {
        previous->sa_sigaction(number, information, context);
    }
    else if ((previous->sa_flags & SA_SIGINFO) == 0 && previous->sa_handler != SIG_DFL &&
             previous->sa_handler != SIG_IGN && previous->sa_handler != NULL)
    {
        previous->sa_handler(number);
    }
    errno = saved_errno;
}

static bool tb_posix_terminal_set_flags(int descriptor)
{
    const int flags = fcntl(descriptor, F_GETFL);
    return flags >= 0 && fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) == 0 &&
           fcntl(descriptor, F_SETFD, FD_CLOEXEC) == 0;
}

static tb_terminal_result tb_posix_terminal_watch_resizes(tb_terminal_error *error)
{
    struct sigaction action = {0};

    if (pipe(tb_posix_terminal_resize_pipe) != 0)
    {
        /* coverage-off: pipe fails only when the process is out of descriptors */
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "no pipe for the terminal's resizes: %s", strerror(errno));
        /* coverage-on */
    }
    if (!tb_posix_terminal_set_flags(tb_posix_terminal_resize_pipe[0]) ||
        !tb_posix_terminal_set_flags(tb_posix_terminal_resize_pipe[1]))
    {
        /* coverage-off: fcntl fails on a new pipe only for a bad descriptor */
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the resize pipe's flags could not be set: %s", strerror(errno));
        /* coverage-on */
    }
    action.sa_sigaction = tb_posix_terminal_on_resize;
    action.sa_flags = SA_SIGINFO | SA_RESTART;
    (void)sigemptyset(&action.sa_mask);
    if (sigaction(SIGWINCH, &action, &tb_posix_terminal_previous_resize) != 0)
    {
        /* coverage-off: sigaction fails only for a signal that is not one */
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "SIGWINCH could not be handled: %s", strerror(errno));
        /* coverage-on */
    }
    return TB_TERMINAL_OK;
}

static void tb_posix_terminal_close_pipe(void)
{
    for (size_t index = 0; index < 2; index++)
    {
        if (tb_posix_terminal_resize_pipe[index] >= 0)
        {
            (void)close(tb_posix_terminal_resize_pipe[index]);
            tb_posix_terminal_resize_pipe[index] = -1;
        }
    }
}

static void tb_posix_terminal_unwatch_resizes(void)
{
    struct sigaction current = {0};
    if (sigaction(SIGWINCH, NULL, &current) == 0 && (current.sa_flags & SA_SIGINFO) != 0 &&
        current.sa_sigaction == tb_posix_terminal_on_resize)
    {
        (void)sigaction(SIGWINCH, &tb_posix_terminal_previous_resize, NULL);
    }
    tb_posix_terminal_close_pipe();
}

/* ---------------------------------------------------------------------------
 * The driver.
 * ------------------------------------------------------------------------- */

static bool tb_posix_terminal_size(void *native, tb_terminal_size *size)
{
    const tb_posix_terminal *terminal = native;
    struct winsize window = {0};

    if (ioctl(terminal->output, TIOCGWINSZ, &window) != 0 &&
        ioctl(terminal->input, TIOCGWINSZ, &window) != 0)
    {
        return false;
    }
    size->columns = window.ws_col;
    size->rows = window.ws_row;
    return window.ws_col > 0 && window.ws_row > 0;
}

static void tb_posix_terminal_close(void *native)
{
    tb_posix_terminal *terminal = native;
    tb_posix_terminal_unwatch_resizes();
    const tb_allocator allocator = terminal->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_posix_terminal, terminal);
    tb_platform_atomic_size_store(&tb_posix_terminal_open_count, 0);
}

static tb_terminal_result tb_posix_terminal_enter_raw(void *native, const char *leave,
                                                      size_t leave_length, tb_terminal_error *error)
{
    const tb_posix_terminal *terminal = native;
    struct termios cooked = {0};

    TB_ASSERT(leave_length <= sizeof(tb_posix_terminal_leave));
    if (tcgetattr(terminal->input, &cooked) != 0)
    {
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the terminal's mode could not be read: %s", strerror(errno));
    }
    struct termios raw = cooked;
    raw.c_iflag &= ~(tcflag_t)(BRKINT | ICRNL | INPCK | ISTRIP | IXON | INLCR | IGNCR);
    raw.c_oflag &= ~(tcflag_t)OPOST;
    raw.c_cflag |= (tcflag_t)CS8;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;

    tb_posix_terminal_cooked = cooked;
    tb_posix_terminal_raw_descriptor = terminal->input;
    tb_posix_terminal_raw_output = terminal->output;
    memcpy(tb_posix_terminal_leave, leave, leave_length);
    tb_posix_terminal_leave_length = leave_length;
    if (!tb_posix_terminal_exit_registered)
    {
        tb_posix_terminal_exit_registered = atexit(tb_posix_terminal_at_exit) == 0;
    }
    tb_posix_terminal_catch_signals();
    tb_platform_atomic_size_store(&tb_posix_terminal_raw_active, 1);
    while (tcsetattr(terminal->input, TCSADRAIN, &raw) != 0)
    {
        if (errno == EINTR)
        {
            continue;
        }
        const int failure = errno;
        tb_platform_atomic_size_store(&tb_posix_terminal_raw_active, 0);
        tb_posix_terminal_release_signals();
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the terminal could not be made raw: %s", strerror(failure));
    }
    return TB_TERMINAL_OK;
}

static void tb_posix_terminal_leave_raw(void *native)
{
    (void)native;
    tb_posix_terminal_restore(false);
    tb_posix_terminal_release_signals();
}

/* Read what the resize pipe holds, and report the size if it changed. */
static void tb_posix_terminal_take_resizes(tb_posix_terminal *terminal,
                                           const tb_terminal_input *input)
{
    char bytes[16] = {0};
    tb_terminal_size size = {0};

    while (read(tb_posix_terminal_resize_pipe[0], bytes, sizeof(bytes)) > 0)
    {
    }
    if (!tb_posix_terminal_size(terminal, &size) ||
        (size.columns == terminal->size.columns && size.rows == terminal->size.rows))
    {
        return;
    }
    terminal->size = size;
    tb_terminal_event event = {0};
    event.type = TB_TERMINAL_EVENT_RESIZE;
    event.size = size;
    input->event(input->context, &event);
}

static tb_terminal_result tb_posix_terminal_read(void *native, uint64_t nanoseconds,
                                                 const tb_terminal_input *input,
                                                 tb_terminal_error *error)
{
    tb_posix_terminal *terminal = native;
    const int resizes = tb_posix_terminal_resize_pipe[0];
    struct timeval timeout = {0};
    struct timeval *wait = NULL;
    fd_set ready;
    char bytes[TB_POSIX_TERMINAL_READ_SIZE] = {0};

    FD_ZERO(&ready);
    FD_SET(terminal->input, &ready);
    FD_SET(resizes, &ready);
    if (nanoseconds != TB_TERMINAL_WAIT_FOREVER)
    {
        const uint64_t seconds = nanoseconds / 1000000000u;
        timeout.tv_sec = seconds > (uint64_t)INT32_MAX ? INT32_MAX : (time_t)seconds;
        timeout.tv_usec = (suseconds_t)((nanoseconds % 1000000000u) / 1000u);
        wait = &timeout;
    }
    const int highest = terminal->input > resizes ? terminal->input : resizes;
    const int count = select(highest + 1, &ready, NULL, NULL, wait);
    if (count < 0)
    {
        if (errno == EINTR)
        {
            /* A signal came, as a resize does: the caller asks again. */
            return TB_TERMINAL_OK;
        }
        /* coverage-off: select fails otherwise only for a bad descriptor */
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the terminal could not be waited on: %s", strerror(errno));
        /* coverage-on */
    }
    if (count == 0)
    {
        return TB_TERMINAL_TIMEOUT;
    }
    if (FD_ISSET(resizes, &ready))
    {
        tb_posix_terminal_take_resizes(terminal, input);
    }
    if (!FD_ISSET(terminal->input, &ready))
    {
        return TB_TERMINAL_OK;
    }
    const ssize_t length = read(terminal->input, bytes, sizeof(bytes));
    if (length > 0)
    {
        input->bytes(input->context, bytes, (size_t)length);
        return TB_TERMINAL_OK;
    }
    /* A terminal hung up reads as the end of the input, or as EIO. */
    if (length == 0 || errno == EIO)
    {
        return TB_TERMINAL_CLOSED;
    }
    if (errno == EINTR || errno == EAGAIN)
    {
        return TB_TERMINAL_OK;
    }
    /* coverage-off: read fails otherwise only for a bad descriptor */
    return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR, "the terminal could not be read: %s",
                            strerror(errno));
    /* coverage-on */
}

static tb_terminal_result tb_posix_terminal_write(void *native, const char *bytes, size_t length,
                                                  tb_terminal_error *error)
{
    const tb_posix_terminal *terminal = native;
    while (length > 0)
    {
        const ssize_t written = write(terminal->output, bytes, length);
        if (written > 0)
        {
            bytes += written;
            length -= (size_t)written;
            continue;
        }
        if (written < 0 && errno == EINTR)
        {
            continue;
        }
        if (written < 0 && errno == EAGAIN)
        {
            /* A descriptor someone made nonblocking: wait until it takes more. */
            fd_set writable;
            FD_ZERO(&writable);
            FD_SET(terminal->output, &writable);
            (void)select(terminal->output + 1, NULL, &writable, NULL, NULL);
            continue;
        }
        if (written < 0 && (errno == EIO || errno == EPIPE))
        {
            return tb_terminal_fail(error, TB_TERMINAL_CLOSED, "the terminal is gone");
        }
        /* coverage-off: write fails otherwise only for a bad descriptor */
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the terminal could not be written: %s", strerror(errno));
        /* coverage-on */
    }
    return TB_TERMINAL_OK;
}

static const tb_terminal_driver tb_posix_terminal_driver = {
    tb_posix_terminal_close, tb_posix_terminal_enter_raw, tb_posix_terminal_leave_raw,
    tb_posix_terminal_size,  tb_posix_terminal_read,      tb_posix_terminal_write,
};

tb_terminal_result tb_posix_terminal_open_descriptors(int input, int output,
                                                      const tb_terminal_options *options,
                                                      tb_terminal **terminal,
                                                      tb_terminal_error *error)
{
    size_t expected = 0;

    TB_ASSERT(terminal != NULL);
    *terminal = NULL;
    if (input < 0 || input >= FD_SETSIZE || output < 0)
    {
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "descriptor %d cannot be waited on with select()", input);
    }
    if (!tb_platform_atomic_size_compare_exchange(&tb_posix_terminal_open_count, &expected, 1))
    {
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the process has a terminal open already");
    }
    const tb_terminal_result watched = tb_posix_terminal_watch_resizes(error);
    if (watched != TB_TERMINAL_OK)
    {
        /* coverage-off: as tb_posix_terminal_watch_resizes() */
        tb_posix_terminal_close_pipe();
        tb_platform_atomic_size_store(&tb_posix_terminal_open_count, 0);
        return watched;
        /* coverage-on */
    }
    const tb_terminal_options defaults = TB_TERMINAL_OPTIONS_INIT;
    const tb_allocator allocator =
        tb_allocator_resolve(options != NULL ? options->allocator : defaults.allocator);
    tb_posix_terminal *native = TB_ALLOCATOR_NEW(&allocator, tb_posix_terminal);
    native->allocator = allocator;
    native->input = input;
    native->output = output;
    (void)tb_posix_terminal_size(native, &native->size);
    *terminal = tb_terminal_create(&tb_posix_terminal_driver, native, options);
    if (error != NULL)
    {
        *error = (tb_terminal_error)TB_TERMINAL_ERROR_INIT;
    }
    return TB_TERMINAL_OK;
}

static int tb_posix_terminal_descriptor(tb_terminal_stream stream)
{
    switch (stream)
    {
    case TB_TERMINAL_STANDARD_INPUT:
        return STDIN_FILENO;
    case TB_TERMINAL_STANDARD_OUTPUT:
        return STDOUT_FILENO;
    case TB_TERMINAL_STANDARD_ERROR:
        return STDERR_FILENO;
    }
    return -1;
}

bool tb_terminal_stream_is_terminal(tb_terminal_stream stream)
{
    const int descriptor = tb_posix_terminal_descriptor(stream);
    return descriptor >= 0 && isatty(descriptor) == 1;
}

tb_terminal_result tb_terminal_open(const tb_terminal_options *options, tb_terminal **terminal,
                                    tb_terminal_error *error)
{
    TB_ASSERT(terminal != NULL);
    *terminal = NULL;
    if (!tb_terminal_stream_is_terminal(TB_TERMINAL_STANDARD_INPUT))
    {
        return tb_terminal_fail(error, TB_TERMINAL_UNAVAILABLE, "standard input is not a terminal");
    }
    if (!tb_terminal_stream_is_terminal(TB_TERMINAL_STANDARD_OUTPUT))
    {
        return tb_terminal_fail(error, TB_TERMINAL_UNAVAILABLE,
                                "standard output is not a terminal");
    }
    return tb_posix_terminal_open_descriptors(STDIN_FILENO, STDOUT_FILENO, options, terminal,
                                              error);
}
