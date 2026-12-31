#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#define _DARWIN_C_SOURCE
/* The shutdown interface and a raw terminal together, on Linux and macOS:
 * both catch SIGTERM, the terminal to put its mode back before the process
 * is ended, the interface so that it is not ended at all. Whichever was
 * installed second runs first; in either order the request is recorded,
 * the process goes on, and every handler is put back at the end. The
 * terminal is a pseudo-terminal the case makes. */
#include "platform/posix/terminal_posix.h"

#include "badger/shutdown.h"
#include "badger/terminal.h"

#include "badger/test.h"

#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>

typedef struct pty
{
    int master;
    int slave;
} pty;

static bool open_pty(pty *pair)
{
    pair->master = posix_openpt(O_RDWR | O_NOCTTY);
    pair->slave = -1;
    if (pair->master < 0 || grantpt(pair->master) != 0 || unlockpt(pair->master) != 0)
    {
        return false;
    }
    const char *name = ptsname(pair->master);
    if (name == NULL)
    {
        return false;
    }
    pair->slave = open(name, O_RDWR | O_NOCTTY);
    return pair->slave >= 0;
}

static void close_pty(pty *pair)
{
    if (pair->slave >= 0)
    {
        (void)close(pair->slave);
    }
    if (pair->master >= 0)
    {
        (void)close(pair->master);
    }
}

/* Whether the terminal edits lines, as a cooked one does and a raw one does
 * not. */
static bool is_cooked(int descriptor)
{
    struct termios mode = {0};
    return tcgetattr(descriptor, &mode) == 0 && (mode.c_lflag & (tcflag_t)ICANON) != 0;
}

static bool handler_is_default(int number)
{
    struct sigaction current = TB_ZERO;
    return sigaction(number, NULL, &current) == 0 && (current.sa_flags & SA_SIGINFO) == 0 &&
           current.sa_handler == SIG_DFL;
}

/* SIGTERM with the default handler, whatever the process was started with;
 * `saved` receives what it had. */
static void make_default(struct sigaction *saved)
{
    struct sigaction standard = TB_ZERO;
    standard.sa_handler = SIG_DFL;
    (void)sigemptyset(&standard.sa_mask);
    (void)sigaction(SIGTERM, &standard, saved);
}

/* The terminal went raw first, so the interface's handler is the one that
 * runs: the request is recorded, the terminal's handler is not called, and
 * the terminal is still raw for the program to leave in its own time. */
TB_TEST(platform_shutdown_terminal, a_request_reaches_a_program_that_went_raw_before_it_listened)
{
    pty pair = {-1, -1};
    struct sigaction saved = TB_ZERO;
    tb_terminal *terminal = NULL;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    make_default(&saved);
    TB_TEST_REQUIRE(open_pty(&pair));
    TB_TEST_REQUIRE_UINT(
        tb_posix_terminal_open_descriptors(pair.slave, pair.slave, NULL, &terminal, &error), ==,
        TB_TERMINAL_OK);
    TB_TEST_REQUIRE_UINT(tb_terminal_enter_raw(terminal, &error), ==, TB_TERMINAL_OK);
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);

    TB_TEST_REQUIRE(raise(SIGTERM) == 0);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_TERMINATE);
    TB_TEST_EXPECT(!is_cooked(pair.slave));

    tb_shutdown_release();
    tb_terminal_leave_raw(terminal);
    TB_TEST_EXPECT(is_cooked(pair.slave));
    tb_terminal_close(terminal);
    TB_TEST_EXPECT(handler_is_default(SIGTERM));
    close_pty(&pair);
    (void)sigaction(SIGTERM, &saved, NULL);
}

/* The interface listened first, so the terminal's handler is the one that
 * runs: it puts the terminal's mode back, as it does before a process is
 * ended, and passes the signal on to the interface's handler, which records
 * the request. The process goes on, with a cooked terminal. */
TB_TEST(platform_shutdown_terminal, a_request_reaches_a_program_that_listened_before_it_went_raw)
{
    pty pair = {-1, -1};
    struct sigaction saved = TB_ZERO;
    tb_terminal *terminal = NULL;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    make_default(&saved);
    TB_TEST_REQUIRE(open_pty(&pair));
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_REQUIRE_UINT(
        tb_posix_terminal_open_descriptors(pair.slave, pair.slave, NULL, &terminal, &error), ==,
        TB_TERMINAL_OK);
    TB_TEST_REQUIRE_UINT(tb_terminal_enter_raw(terminal, &error), ==, TB_TERMINAL_OK);
    TB_TEST_REQUIRE(!is_cooked(pair.slave));

    TB_TEST_REQUIRE(raise(SIGTERM) == 0);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_TERMINATE);
    TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 1);
    TB_TEST_EXPECT(is_cooked(pair.slave));

    tb_terminal_leave_raw(terminal);
    tb_terminal_close(terminal);
    tb_shutdown_release();
    TB_TEST_EXPECT(handler_is_default(SIGTERM));
    close_pty(&pair);
    (void)sigaction(SIGTERM, &saved, NULL);
}
