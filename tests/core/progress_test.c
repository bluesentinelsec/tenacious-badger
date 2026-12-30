/* Progress lines, byte for byte, on a virtual terminal and by a clock the
 * case moves: what is drawn in each mode, how often, how wide, and what is
 * left on the terminal when the work ends or is given up. */
#include "badger/progress.h"

#include "badger/assert.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/terminal.h"

#include "badger/test.h"

#include <stddef.h>
#include <stdint.h>

#define MILLISECOND ((uint64_t)1000000)
#define SECOND ((uint64_t)1000000000)
#define GIBIBYTE ((uint64_t)1 << 30)

/* A terminal that keeps what is written to it, and a clock that reads what
 * the case last set. */
typedef struct fixture
{
    tb_terminal *terminal;
    uint64_t now;
    size_t writes;
} fixture;

static void write_to_terminal(void *context, const char *bytes, size_t length)
{
    fixture *shown = (fixture *)context;
    shown->writes += 1;
    (void)tb_terminal_write(shown->terminal, bytes, length, NULL);
}

static uint64_t read_clock(void *context)
{
    const fixture *shown = (const fixture *)context;
    return shown->now;
}

static void open_fixture(fixture *shown)
{
    const tb_terminal_virtual_options options = {.columns = 80, .rows = 24};
    shown->now = 0;
    shown->writes = 0;
    tb_terminal_open_virtual(&options, &shown->terminal);
}

static tb_progress_options options_on(fixture *shown, tb_progress_mode mode)
{
    tb_progress_options options = TB_PROGRESS_OPTIONS_INIT;
    options.sink = write_to_terminal;
    options.sink_context = shown;
    options.mode = mode;
    options.clock = read_clock;
    options.clock_context = shown;
    return options;
}

/* Whether the terminal was written exactly `expected` since it was last
 * cleared; then clears it. */
static void expect_written(fixture *shown, const char *expected)
{
    size_t length = 0;
    const char *output = tb_terminal_output(shown->terminal, &length);
    const size_t wanted = tb_str_length(expected);

    TB_TEST_EXPECT_UINT(length, ==, wanted);
    if (length == wanted && wanted > 0)
    {
        TB_TEST_EXPECT_BYTES(output, expected, wanted);
    }
    tb_terminal_clear_output(shown->terminal);
}

/* On a terminal, work with a known total is one line: the label, a bar,
 * the percentage, how much of how much, the rate, and the time left. It
 * begins at the start of the line and erases what an earlier, longer line
 * left, and never ends the line. */
TB_TEST(core_progress, a_line_shows_a_bar_the_amounts_the_rate_and_the_time_left)
{
    fixture shown = {0};
    tb_progress progress = TB_PROGRESS_INIT;

    open_fixture(&shown);
    tb_progress_options options = options_on(&shown, TB_PROGRESS_LINE);
    options.label = "copying";
    options.total = 4 * GIBIBYTE;
    options.bytes = true;
    tb_progress_begin(&progress, &options);
    expect_written(&shown, "");

    /* Half of it in 21.25 seconds: 96.3 MiB a second, and as long again. */
    shown.now = 21250 * MILLISECOND;
    tb_progress_update(&progress, 2 * GIBIBYTE);
    expect_written(&shown, "\rcopying [###############---------------]  50% 2.0 GiB/4.0 GiB "
                           "96.3 MiB/s 0:21\x1b[K");
    TB_TEST_EXPECT_UINT(shown.writes, ==, 1);

    tb_progress_finish(&progress);
    tb_terminal_close(shown.terminal);
}

/* Work whose total is not known shows how much is done and how fast, as a
 * plain count when the amounts are not bytes. */
TB_TEST(core_progress, a_line_without_a_total_shows_a_count_and_a_rate)
{
    fixture shown = {0};
    tb_progress progress = TB_PROGRESS_INIT;

    open_fixture(&shown);
    tb_progress_options options = options_on(&shown, TB_PROGRESS_LINE);
    options.label = "lines";
    tb_progress_begin(&progress, &options);
    shown.now = 2 * SECOND;
    tb_progress_update(&progress, 1500);
    expect_written(&shown, "\rlines 1500 750/s\x1b[K");
    tb_progress_cancel(&progress);
    tb_terminal_close(shown.terminal);
}

/* The first update draws at once, with no rate yet to show; after that a
 * drawing waits for the interval, however often the work reports: a
 * terminal is not flooded, and updating costs a reading of the clock. */
TB_TEST(core_progress, a_line_is_never_drawn_more_often_than_its_interval)
{
    fixture shown = {0};
    tb_progress progress = TB_PROGRESS_INIT;

    open_fixture(&shown);
    tb_progress_options options = options_on(&shown, TB_PROGRESS_LINE);
    options.total = 1000;
    options.interval_nanoseconds = 100 * MILLISECOND;
    tb_progress_begin(&progress, &options);

    tb_progress_update(&progress, 0);
    expect_written(&shown, "\r[------------------------------]   0% 0/1000\x1b[K");
    for (uint64_t step = 1; step < 100; step++)
    {
        shown.now = step * MILLISECOND;
        tb_progress_update(&progress, step);
    }
    expect_written(&shown, "");
    TB_TEST_EXPECT_UINT(shown.writes, ==, 1);

    shown.now = 100 * MILLISECOND;
    tb_progress_update(&progress, 100);
    expect_written(&shown, "\r[###---------------------------]  10% 100/1000 1000/s 0:00\x1b[K");
    TB_TEST_EXPECT_UINT(shown.writes, ==, 2);
    tb_progress_cancel(&progress);
    tb_terminal_close(shown.terminal);
}

/* When the work ends, or is given up, the line is taken off the terminal
 * and the cursor left at its start: what the program writes next is not
 * drawn over the remains of a bar. Ending progress that never drew, or was
 * never begun, writes nothing. */
TB_TEST(core_progress, a_line_is_erased_when_the_work_ends_or_is_given_up)
{
    fixture shown = {0};
    tb_progress progress = TB_PROGRESS_INIT;

    open_fixture(&shown);
    tb_progress_options options = options_on(&shown, TB_PROGRESS_LINE);
    options.total = 10;

    tb_progress_begin(&progress, &options);
    tb_progress_update(&progress, 5);
    tb_terminal_clear_output(shown.terminal);
    tb_progress_finish(&progress);
    expect_written(&shown, "\r\x1b[K");

    tb_progress_begin(&progress, &options);
    tb_progress_update(&progress, 5);
    tb_terminal_clear_output(shown.terminal);
    tb_progress_cancel(&progress);
    expect_written(&shown, "\r\x1b[K");

    tb_progress_begin(&progress, &options);
    tb_progress_finish(&progress);
    expect_written(&shown, "");
    tb_progress_finish(&progress);
    tb_progress_cancel(&progress);
    expect_written(&shown, "");
    tb_terminal_close(shown.terminal);
}

/* A line is one column narrower than the terminal, so the terminal does
 * not wrap it: the bar gives way first, and then the text is cut, between
 * two characters of a label that is not ASCII. */
TB_TEST(core_progress, a_line_keeps_to_the_width_it_is_given)
{
    fixture shown = {0};
    tb_progress progress = TB_PROGRESS_INIT;

    open_fixture(&shown);
    tb_progress_options options = options_on(&shown, TB_PROGRESS_LINE);
    options.total = 1000;
    options.label = "work";

    /* Forty columns: a bar of what is left, thirty-nine in all. */
    options.columns = 40;
    tb_progress_begin(&progress, &options);
    tb_progress_update(&progress, 500);
    expect_written(&shown, "\rwork [#########---------]  50% 500/1000\x1b[K");
    tb_progress_cancel(&progress);
    tb_terminal_clear_output(shown.terminal);

    /* Twenty: no room for a bar worth drawing. */
    options.columns = 20;
    tb_progress_begin(&progress, &options);
    tb_progress_update(&progress, 500);
    expect_written(&shown, "\rwork  50% 500/1000\x1b[K");
    tb_progress_cancel(&progress);
    tb_terminal_clear_output(shown.terminal);

    /* Eight columns, seven bytes of text: the label's e-acute, two bytes,
     * is kept whole or left out, never halved. */
    options.columns = 8;
    options.label = "caf\xC3\xA9s et th\xC3\xA9s";
    tb_progress_begin(&progress, &options);
    tb_progress_update(&progress, 500);
    expect_written(&shown, "\rcaf\xC3\xA9s \x1b[K");
    tb_progress_cancel(&progress);
    tb_terminal_close(shown.terminal);
}

/* More than the total is the total: work that undercounted itself does not
 * show a bar past its end. */
TB_TEST(core_progress, an_amount_past_the_total_is_shown_as_the_total)
{
    fixture shown = {0};
    tb_progress progress = TB_PROGRESS_INIT;

    open_fixture(&shown);
    tb_progress_options options = options_on(&shown, TB_PROGRESS_LINE);
    options.total = 10;
    options.columns = 30;
    tb_progress_begin(&progress, &options);
    tb_progress_update(&progress, 25);
    expect_written(&shown, "\r[################] 100% 10/10\x1b[K");
    tb_progress_cancel(&progress);
    tb_terminal_close(shown.terminal);
}

/* Where the output is a log, each report is a line of its own, at a pace
 * that keeps the log short, and the last says what was done and how long
 * it took. Work given up says nothing more. */
TB_TEST(core_progress, plain_progress_is_whole_lines_at_a_slower_pace)
{
    fixture shown = {0};
    tb_progress progress = TB_PROGRESS_INIT;

    open_fixture(&shown);
    tb_progress_options options = options_on(&shown, TB_PROGRESS_PLAIN);
    options.label = "copying";
    options.total = 4 * GIBIBYTE;
    options.bytes = true;
    tb_progress_begin(&progress, &options);

    shown.now = 1 * SECOND;
    tb_progress_update(&progress, GIBIBYTE / 2);
    expect_written(&shown, "copying:  12% 512.0 MiB/4.0 GiB 512.0 MiB/s 0:07\n");
    shown.now = 4 * SECOND;
    tb_progress_update(&progress, 2 * GIBIBYTE);
    expect_written(&shown, "");
    shown.now = 6 * SECOND;
    tb_progress_update(&progress, 3 * GIBIBYTE);
    expect_written(&shown, "copying:  75% 3.0 GiB/4.0 GiB 512.0 MiB/s 0:02\n");

    shown.now = 3723 * SECOND;
    tb_progress_update(&progress, 4 * GIBIBYTE);
    tb_terminal_clear_output(shown.terminal);
    tb_progress_finish(&progress);
    expect_written(&shown, "copying: 4.0 GiB in 1:02:03\n");

    tb_progress_begin(&progress, &options);
    tb_progress_update(&progress, 1);
    tb_terminal_clear_output(shown.terminal);
    tb_progress_cancel(&progress);
    expect_written(&shown, "");
    tb_terminal_close(shown.terminal);
}

/* Silent progress takes the same calls and writes nothing, so a program
 * reports its progress whether anyone is watching or not. It needs no
 * sink. */
TB_TEST(core_progress, silent_progress_writes_nothing)
{
    tb_progress progress = TB_PROGRESS_INIT;
    const tb_progress_options options = TB_PROGRESS_OPTIONS_INIT;

    tb_progress_begin(&progress, &options);
    tb_progress_update(&progress, 1);
    tb_progress_update(&progress, 2);
    tb_progress_finish(&progress);
    tb_progress_begin(&progress, &options);
    tb_progress_cancel(&progress);
}

/* On a standard stream, a line is drawn only where a terminal shows it:
 * with standard error a pipe or a file, as it is when the suite runs, the
 * caller's choice for that case is the mode, and silent writes nothing. */
TB_TEST(core_progress, progress_on_a_standard_stream_is_a_line_only_on_a_terminal)
{
    tb_progress progress = TB_PROGRESS_INIT;
    tb_progress_options options = TB_PROGRESS_OPTIONS_INIT;

    options.label = "testing";
    const tb_progress_mode mode =
        tb_progress_begin_standard(&progress, &options, TB_PROCESS_ERROR, TB_PROGRESS_SILENT);
    if (!tb_process_error_is_terminal())
    {
        TB_TEST_EXPECT_UINT(mode, ==, TB_PROGRESS_SILENT);
    }
    tb_progress_cancel(&progress);
}

static void update_it(void *context)
{
    tb_progress_update((tb_progress *)context, 1);
}

/* Progress that was not begun has nowhere to draw. */
TB_TEST(core_progress, updating_progress_that_was_not_begun_is_a_contract_violation)
{
    tb_progress progress = TB_PROGRESS_INIT;

    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    TB_TEST_EXPECT_TRAP(update_it, &progress, "the progress is begun before it is updated");
}
