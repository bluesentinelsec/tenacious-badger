/* The application runner's terminal, and the console GUI's profile that
 * names it: the terminal, raw, and a screen of its size, drawn and flushed,
 * then an event or the next tick waited for, until the application quits,
 * the terminal's input ends or the program is asked to stop; and the
 * terminal given back as it was on every way out. */
#include "app_internal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The longest the runner waits on the terminal before it looks again for a
 * wake, a posted function or a request to stop: a terminal's read is not
 * ended from another thread. */
#define TB_APP_TERMINAL_SLICE_NANOSECONDS UINT64_C(50000000)

static const tb_app_profile tb_app_console_gui = {
    .name = "console_gui",
    .title = "Console GUI",
    .summary = "A GUI of cells in a terminal, as curses makes.",
    .version = 1,
    .front = TB_APP_FRONT_TERMINAL,
    .driver = &tb_app_terminal_front,
    .host = TB_APP_HOST_DESKTOP,
    .input = TB_APP_INPUT_KEYS};

const tb_app_profile *tb_app_profile_console_gui(void)
{
    return &tb_app_console_gui;
}

const tb_app_front_functions *tb_app_front_terminal(void)
{
    return &tb_app_terminal_front;
}

static bool tb_app_open_terminal(tb_app *app)
{
    const tb_terminal_options options = {.mouse = true, .bracketed_paste = true};
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    app->terminal = app->desc->terminal;
    if (app->terminal == NULL)
    {
        if (tb_terminal_open(&options, &app->terminal, &error) != TB_TERMINAL_OK)
        {
            tb_app_fail(app, TB_APP_NO_TERMINAL, "no terminal", error.message);
            return false;
        }
        app->owns_terminal = true;
    }
    app->was_raw = tb_terminal_is_raw(app->terminal);
    /* coverage-off: only a terminal the system takes away refuses these */
    if (!app->was_raw && tb_terminal_enter_raw(app->terminal, &error) != TB_TERMINAL_OK)
    {
        tb_app_fail(app, TB_APP_NO_TERMINAL, "the terminal could not be made raw", error.message);
        return false;
    }
    if (tb_screen_open(app->terminal, NULL, &app->screen, &error) != TB_TERMINAL_OK)
    {
        tb_app_fail(app, TB_APP_NO_TERMINAL, "the terminal's screen could not be opened",
                    error.message);
        return false;
    }
    /* coverage-on */
    tb_app_begin_ticks(app);
    return true;
}

/* Give the user back the terminal as it was. */
static void tb_app_close_terminal(tb_app *app)
{
    tb_app_finish_work(app);
    tb_screen_close(app->screen);
    app->screen = NULL;
    if (app->terminal != NULL && !app->was_raw && tb_terminal_is_raw(app->terminal))
    {
        tb_terminal_leave_raw(app->terminal);
    }
    if (app->owns_terminal)
    {
        tb_terminal_close(app->terminal);
    }
    app->terminal = NULL;
}

/* Draw the screen, and write what changed. False when the terminal could
 * not be written. */
static bool tb_app_draw_terminal(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    if (callbacks->terminal_draw != NULL)
    {
        callbacks->terminal_draw(app, app->screen, callbacks->user);
    }
    /* coverage-off: only a terminal the system takes away cannot be written */
    if (tb_screen_flush(app->screen, &error) != TB_TERMINAL_OK)
    {
        tb_app_fail(app, TB_APP_TERMINAL_FAILED, "the terminal could not be written",
                    error.message);
        return false;
    }
    /* coverage-on */
    return true;
}

/* How long the terminal is read for: until the next tick, and no longer
 * than a slice. */
static uint64_t tb_app_terminal_wait(const tb_app *app)
{
    const uint64_t due = tb_app_tick_due(app);
    const uint64_t now = tb_app_now(app);
    uint64_t wait = TB_APP_TERMINAL_SLICE_NANOSECONDS;

    if (due <= now)
    {
        return 0;
    }
    if (due != UINT64_MAX && due - now < wait)
    {
        wait = due - now;
    }
    return wait;
}

/* Wait for an event, the next tick, a wake or a request to stop, whichever
 * is first. The result is the read's: a timeout when it was not an event. */
static tb_terminal_result tb_app_wait_terminal(tb_app *app, tb_terminal_event *event,
                                               tb_terminal_error *error)
{
    for (;;)
    {
        const tb_terminal_result result =
            tb_terminal_read(app->terminal, tb_app_terminal_wait(app), event, error);
        if (result != TB_TERMINAL_TIMEOUT)
        {
            return result;
        }
        if (tb_app_take_wake(app) || tb_app_stop_pending(app))
        {
            return TB_TERMINAL_TIMEOUT;
        }
        if (tb_app_tick_due(app) == UINT64_MAX)
        {
            /* A virtual terminal never waits: with nothing left to read
             * and no tick, the step has nothing to wait for. */
            if (tb_terminal_is_virtual(app->terminal))
            {
                return TB_TERMINAL_TIMEOUT;
            }
            continue;
        }
        if (tb_app_now(app) >= tb_app_tick_due(app))
        {
            return TB_TERMINAL_TIMEOUT;
        }
        /* A clock of the caller's, or a terminal that does not wait: the
         * clock waits for the tick. */
        if (!app->platform_clock || tb_terminal_is_virtual(app->terminal))
        {
            tb_app_wait_until(app, tb_app_tick_due(app));
            return TB_TERMINAL_TIMEOUT;
        }
    }
}

/* One step: draw, then wait for an event or the next tick and give it to
 * the application. False once it quits, the terminal's input ends, the
 * frames asked for are drawn, the program is asked to stop, or the
 * terminal fails. */
static bool tb_app_step_terminal(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;
    tb_terminal_event event = {0};
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;
    tb_terminal_result result = TB_TERMINAL_OK;

    if (tb_app_stop_requested(app) || !tb_app_draw_terminal(app))
    {
        return false;
    }
    app->drawn++;
    if (app->desc->frames > 0 && app->drawn >= app->desc->frames)
    {
        return false;
    }
    result = tb_app_wait_terminal(app, &event, &error);
    if (result == TB_TERMINAL_CLOSED || tb_app_stop_requested(app))
    {
        return false;
    }
    /* coverage-off: only a terminal the system takes away cannot be read */
    if (result != TB_TERMINAL_OK && result != TB_TERMINAL_TIMEOUT)
    {
        tb_app_fail(app, TB_APP_TERMINAL_FAILED, "the terminal could not be read", error.message);
        return false;
    }
    /* coverage-on */
    if (result == TB_TERMINAL_OK)
    {
        if (event.type == TB_TERMINAL_EVENT_RESIZE && event.size.columns > 0 && event.size.rows > 0)
        {
            tb_screen_resize(app->screen, &event.size);
        }
        if (callbacks->terminal_event != NULL)
        {
            callbacks->terminal_event(app, &event, callbacks->user);
        }
    }
    (void)tb_app_run_tick(app);
    return true;
}

const tb_app_front_functions tb_app_terminal_front = {.front = TB_APP_FRONT_TERMINAL,
                                                      .open_front = tb_app_open_terminal,
                                                      .step = tb_app_step_terminal,
                                                      .close_front = tb_app_close_terminal};
