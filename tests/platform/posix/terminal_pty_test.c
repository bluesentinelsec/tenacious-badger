#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#define _DARWIN_C_SOURCE
/* The terminal driver of Linux and macOS, on a pseudo-terminal each case
 * makes with posix_openpt(): the case is the terminal emulator, writing what
 * a user types to the master and reading what the program shows from it,
 * while the driver has the slave, as a program has its terminal. */
#include "platform/posix/terminal_posix.h"

#include "badger/fmt.h"
#include "badger/process.h"
#include "badger/terminal.h"

#include "badger/language.h"
#include "badger/test.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

/* How long a case waits for bytes or an event that should come at once. */
#define PATIENCE_NANOSECONDS ((uint64_t)2000000000)
#define PATIENCE_SECONDS 2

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

/* Read `length` bytes the program wrote, waiting for them; returns how many
 * came. */
static size_t read_master(int master, char *bytes, size_t length)
{
    size_t got = 0;
    while (got < length)
    {
        fd_set ready;
        struct timeval wait = {PATIENCE_SECONDS, 0};
        FD_ZERO(&ready);
        FD_SET(master, &ready);
        if (select(master + 1, &ready, NULL, NULL, &wait) <= 0)
        {
            break;
        }
        const ssize_t count = read(master, bytes + got, length - got);
        if (count <= 0)
        {
            break;
        }
        got += (size_t)count;
    }
    return got;
}

static bool type(int master, const char *bytes, size_t length)
{
    return write(master, bytes, length) == (ssize_t)length;
}

static tb_terminal *open_on(const pty *pair, const tb_terminal_options *options)
{
    tb_terminal *terminal = NULL;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;
    if (tb_posix_terminal_open_descriptors(pair->slave, pair->slave, options, &terminal, &error) !=
        TB_TERMINAL_OK)
    {
        TB_TEST_FAIL("the terminal did not open: %s", error.message);
        return NULL;
    }
    return terminal;
}

/* Raw mode turns off what the system does with keys and output, and the
 * mode the terminal had is back once it is left. */
TB_TEST(platform_terminal_posix, raw_mode_is_entered_and_left)
{
    pty pair = {-1, -1};
    struct termios before = {0};
    struct termios raw = {0};
    struct termios after = {0};
    const tb_terminal_options options = {NULL, false, true, false};
    char shown[16] = {0};

    TB_TEST_REQUIRE(open_pty(&pair));
    TB_TEST_REQUIRE(tcgetattr(pair.slave, &before) == 0);
    tb_terminal *terminal = open_on(&pair, &options);
    TB_TEST_REQUIRE(terminal != NULL);
    TB_TEST_REQUIRE_INT(tb_terminal_enter_raw(terminal, NULL), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT(tcgetattr(pair.slave, &raw) == 0);
    TB_TEST_EXPECT_UINT(raw.c_lflag & (ICANON | ECHO | ISIG | IEXTEN), ==, 0);
    TB_TEST_EXPECT_UINT(raw.c_iflag & (ICRNL | IXON), ==, 0);
    TB_TEST_EXPECT_UINT(raw.c_oflag & OPOST, ==, 0);
    TB_TEST_EXPECT_UINT(read_master(pair.master, shown, 8), ==, 8);
    TB_TEST_EXPECT_BYTES(shown, "\x1b[?2004h", 8);
    tb_terminal_leave_raw(terminal);
    TB_TEST_EXPECT(tcgetattr(pair.slave, &after) == 0);
    /* The local flags raw mode changes; macOS also sets PENDIN, the
     * kernel's own note to retype pending input, when ICANON comes back. */
    const tcflag_t local = ICANON | ECHO | ISIG | IEXTEN;
    TB_TEST_EXPECT_UINT(after.c_lflag & local, ==, before.c_lflag & local);
    TB_TEST_EXPECT_UINT(after.c_iflag, ==, before.c_iflag);
    TB_TEST_EXPECT_UINT(after.c_oflag, ==, before.c_oflag);
    TB_TEST_EXPECT_UINT(read_master(pair.master, shown, 8), ==, 8);
    TB_TEST_EXPECT_BYTES(shown, "\x1b[?2004l", 8);
    tb_terminal_close(terminal);
    close_pty(&pair);
}

/* What is typed comes as events: text, cursor keys, Control with a letter,
 * which raw mode does not turn into a signal, and a paste. */
TB_TEST(platform_terminal_posix, typed_bytes_are_events)
{
    static const char typed[] = "a\xC3\xA9\x1b[A\x03\x1b[200~hi\x1b[201~";
    pty pair = {-1, -1};
    const tb_terminal_options options = {NULL, false, true, false};
    tb_terminal_event events[5] = TB_ZERO;
    size_t count = 0;

    TB_TEST_REQUIRE(open_pty(&pair));
    tb_terminal *terminal = open_on(&pair, &options);
    TB_TEST_REQUIRE(terminal != NULL);
    TB_TEST_REQUIRE_INT(tb_terminal_enter_raw(terminal, NULL), ==, TB_TERMINAL_OK);
    TB_TEST_REQUIRE(type(pair.master, typed, sizeof(typed) - 1));
    while (count < TB_TEST_COUNT_OF(events) &&
           tb_terminal_read(terminal, PATIENCE_NANOSECONDS, &events[count], NULL) == TB_TERMINAL_OK)
    {
        count++;
    }
    tb_terminal_close(terminal);
    close_pty(&pair);
    TB_TEST_REQUIRE_UINT(count, ==, 5);
    TB_TEST_EXPECT_UINT(events[0].scalar, ==, 'a');
    TB_TEST_EXPECT_UINT(events[1].scalar, ==, 0xE9);
    TB_TEST_EXPECT_INT(events[2].key, ==, TB_TERMINAL_KEY_UP);
    TB_TEST_EXPECT_UINT(events[3].scalar, ==, 'c');
    TB_TEST_EXPECT_UINT(events[3].modifiers, ==, TB_TERMINAL_MODIFIER_CONTROL);
    TB_TEST_EXPECT_INT(events[4].type, ==, TB_TERMINAL_EVENT_PASTE);
}

/* Escape alone is the Escape key once the escape delay has passed; nothing
 * at all is a timeout. */
TB_TEST(platform_terminal_posix, escape_alone_waits_then_is_a_key)
{
    pty pair = {-1, -1};
    tb_terminal_event event = TB_ZERO;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    TB_TEST_REQUIRE(open_pty(&pair));
    tb_terminal *terminal = open_on(&pair, NULL);
    TB_TEST_REQUIRE(terminal != NULL);
    TB_TEST_REQUIRE_INT(tb_terminal_enter_raw(terminal, NULL), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_INT(tb_terminal_read(terminal, 1000000, &event, &error), ==,
                       TB_TERMINAL_TIMEOUT);
    TB_TEST_REQUIRE(type(pair.master, "\x1b", 1));
    const tb_terminal_result result =
        tb_terminal_read(terminal, PATIENCE_NANOSECONDS, &event, NULL);
    tb_terminal_close(terminal);
    close_pty(&pair);
    TB_TEST_REQUIRE_INT(result, ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_INT(event.key, ==, TB_TERMINAL_KEY_ESCAPE);
}

/* Output is written as it is, a byte at a time if need be. */
TB_TEST(platform_terminal_posix, output_is_written_byte_for_byte)
{
    static const char text[] = "h\xC3\xA9llo\r\n\x1b[1mbold\x1b[0m";
    pty pair = {-1, -1};
    char shown[sizeof(text)] = {0};

    TB_TEST_REQUIRE(open_pty(&pair));
    tb_terminal *terminal = open_on(&pair, NULL);
    TB_TEST_REQUIRE(terminal != NULL);
    TB_TEST_REQUIRE_INT(tb_terminal_enter_raw(terminal, NULL), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_INT(tb_terminal_write(terminal, text, sizeof(text) - 1, NULL), ==,
                       TB_TERMINAL_OK);
    TB_TEST_EXPECT_UINT(read_master(pair.master, shown, sizeof(text) - 1), ==, sizeof(text) - 1);
    TB_TEST_EXPECT_BYTES(shown, text, sizeof(text) - 1);
    tb_terminal_close(terminal);
    close_pty(&pair);
}

/* The size is the terminal's, and a change of it, which SIGWINCH announces,
 * is an event. */
TB_TEST(platform_terminal_posix, the_size_and_its_changes)
{
    pty pair = {-1, -1};
    tb_terminal_size size = {0};
    tb_terminal_event event = TB_ZERO;
    struct winsize first = {30, 100, 0, 0};
    struct winsize second = {40, 120, 0, 0};

    TB_TEST_REQUIRE(open_pty(&pair));
    TB_TEST_REQUIRE(ioctl(pair.master, TIOCSWINSZ, &first) == 0);
    tb_terminal *terminal = open_on(&pair, NULL);
    TB_TEST_REQUIRE(terminal != NULL);
    tb_terminal_size_of(terminal, &size);
    TB_TEST_EXPECT_UINT(size.columns, ==, 100);
    TB_TEST_EXPECT_UINT(size.rows, ==, 30);
    TB_TEST_REQUIRE(ioctl(pair.master, TIOCSWINSZ, &second) == 0);
    /* The pseudo-terminal is no process's controlling terminal, so the
     * signal the kernel would send its foreground group is sent here. */
    TB_TEST_REQUIRE(raise(SIGWINCH) == 0);
    const tb_terminal_result result =
        tb_terminal_read(terminal, PATIENCE_NANOSECONDS, &event, NULL);
    /* A signal with no change reports nothing. */
    TB_TEST_REQUIRE(raise(SIGWINCH) == 0);
    tb_terminal_event again = TB_ZERO;
    const tb_terminal_result repeated = tb_terminal_read(terminal, 20000000, &again, NULL);
    tb_terminal_close(terminal);
    close_pty(&pair);
    TB_TEST_REQUIRE_INT(result, ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_INT(event.type, ==, TB_TERMINAL_EVENT_RESIZE);
    TB_TEST_EXPECT_UINT(event.size.columns, ==, 120);
    TB_TEST_EXPECT_UINT(event.size.rows, ==, 40);
    TB_TEST_EXPECT_INT(repeated, ==, TB_TERMINAL_TIMEOUT);
}

/* A terminal whose other end is gone has ended its input, and takes no
 * more output. */
TB_TEST(platform_terminal_posix, a_hung_up_terminal_is_closed)
{
    pty pair = {-1, -1};
    tb_terminal_event event = TB_ZERO;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    TB_TEST_REQUIRE(open_pty(&pair));
    tb_terminal *terminal = open_on(&pair, NULL);
    TB_TEST_REQUIRE(terminal != NULL);
    TB_TEST_REQUIRE_INT(tb_terminal_enter_raw(terminal, NULL), ==, TB_TERMINAL_OK);
    (void)close(pair.master);
    pair.master = -1;
    const tb_terminal_result read = tb_terminal_read(terminal, PATIENCE_NANOSECONDS, &event, NULL);
    const tb_terminal_result written = tb_terminal_write(terminal, "x", 1, &error);
    tb_terminal_close(terminal);
    close_pty(&pair);
    TB_TEST_EXPECT_INT(read, ==, TB_TERMINAL_CLOSED);
    TB_TEST_EXPECT_INT(written, ==, TB_TERMINAL_CLOSED);
}

/* A process has one terminal of the system open at a time. */
TB_TEST(platform_terminal_posix, one_terminal_at_a_time)
{
    pty pair = {-1, -1};
    tb_terminal *second = NULL;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    TB_TEST_REQUIRE(open_pty(&pair));
    tb_terminal *terminal = open_on(&pair, NULL);
    TB_TEST_REQUIRE(terminal != NULL);
    const tb_terminal_result result =
        tb_posix_terminal_open_descriptors(pair.slave, pair.slave, NULL, &second, &error);
    const tb_terminal_result unwaitable =
        tb_posix_terminal_open_descriptors(FD_SETSIZE, pair.slave, NULL, &second, NULL);
    tb_terminal_close(terminal);
    close_pty(&pair);
    TB_TEST_EXPECT_INT(result, ==, TB_TERMINAL_SYSTEM_ERROR);
    TB_TEST_EXPECT_POINTER(second, ==, NULL);
    TB_TEST_EXPECT_INT(unwaitable, ==, TB_TERMINAL_SYSTEM_ERROR);
}

/* tb_terminal_open() takes standard input and output, and only when both
 * are terminals. Each is set to what the case needs, then put back. */
TB_TEST(platform_terminal_posix, the_standard_streams)
{
    pty pair = {-1, -1};
    int pipe_ends[2] = {-1, -1};
    tb_terminal *terminal = NULL;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    TB_TEST_REQUIRE(open_pty(&pair));
    TB_TEST_REQUIRE(pipe(pipe_ends) == 0);
    const int saved_input = dup(STDIN_FILENO);
    const int saved_output = dup(STDOUT_FILENO);
    TB_TEST_REQUIRE(saved_input >= 0 && saved_output >= 0);

    (void)dup2(pipe_ends[0], STDIN_FILENO);
    const bool pipe_is_terminal = tb_process_input_is_terminal();
    const tb_terminal_result from_pipe = tb_terminal_open(NULL, &terminal, &error);
    (void)dup2(pair.slave, STDIN_FILENO);
    (void)dup2(pipe_ends[1], STDOUT_FILENO);
    const tb_terminal_result to_pipe = tb_terminal_open(NULL, &terminal, NULL);
    (void)dup2(pair.slave, STDOUT_FILENO);
    const bool input_is_terminal = tb_process_input_is_terminal();
    const bool output_is_terminal = tb_process_output_is_terminal();
    const tb_terminal_result opened = tb_terminal_open(NULL, &terminal, NULL);
    tb_terminal_close(terminal);

    (void)dup2(saved_input, STDIN_FILENO);
    (void)dup2(saved_output, STDOUT_FILENO);
    (void)close(saved_input);
    (void)close(saved_output);
    (void)close(pipe_ends[0]);
    (void)close(pipe_ends[1]);
    close_pty(&pair);
    TB_TEST_EXPECT(!pipe_is_terminal);
    TB_TEST_EXPECT_INT(from_pipe, ==, TB_TERMINAL_UNAVAILABLE);
    TB_TEST_EXPECT_STRING(error.message, ==, "standard input is not a terminal");
    TB_TEST_EXPECT_INT(to_pipe, ==, TB_TERMINAL_UNAVAILABLE);
    TB_TEST_EXPECT(input_is_terminal && output_is_terminal);
    TB_TEST_EXPECT_INT(opened, ==, TB_TERMINAL_OK);
}

/* A child that makes the slave raw, then ends as `how` says; returns
 * whether the mode was cooked again once it had ended, and how it ended. */
typedef enum ending
{
    ENDING_EXIT,
    ENDING_TERMINATE,
    ENDING_FAULT_SIGNAL
} ending;

static bool cooked_after(ending how, int *status)
{
    pty pair = {-1, -1};
    struct termios after = {0};

    if (!open_pty(&pair))
    {
        return false;
    }
    /* What the parent holds in its streams is not written twice by the child. */
    (void)tb_fmt_flush();
    (void)tb_fmt_flush_error();
    const pid_t child = fork();
    if (child == 0)
    {
        const tb_terminal_options options = {NULL, false, true, false};
        tb_terminal *terminal = NULL;
        if (tb_posix_terminal_open_descriptors(pair.slave, pair.slave, &options, &terminal, NULL) !=
                TB_TERMINAL_OK ||
            tb_terminal_enter_raw(terminal, NULL) != TB_TERMINAL_OK)
        {
            _exit(2);
        }
        if (how == ENDING_TERMINATE)
        {
            (void)raise(SIGTERM);
        }
        if (how == ENDING_FAULT_SIGNAL)
        {
            /* A fault signal raised rather than caused returns from the
             * handler, the mode back. */
            (void)raise(SIGSEGV);
            exit(5);
        }
        exit(0);
    }
    bool cooked = false;
    if (child > 0 && waitpid(child, status, 0) == child && tcgetattr(pair.slave, &after) == 0)
    {
        cooked = (after.c_lflag & ICANON) != 0;
    }
    close_pty(&pair);
    return cooked;
}

/* The mode is put back when the process exits in raw mode, or is ended by a
 * signal. */
TB_TEST(platform_terminal_posix, ending_in_raw_mode_puts_the_mode_back)
{
    int status = 0;
    TB_TEST_EXPECT(cooked_after(ENDING_EXIT, &status));
    TB_TEST_EXPECT(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    TB_TEST_EXPECT(cooked_after(ENDING_TERMINATE, &status));
    TB_TEST_EXPECT(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM);
    TB_TEST_EXPECT(cooked_after(ENDING_FAULT_SIGNAL, &status));
    TB_TEST_EXPECT(WIFEXITED(status) && WEXITSTATUS(status) == 5);
}
