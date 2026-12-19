/* The application runner's terminal: the terminal, raw, and a screen of
 * its size, drawn and flushed, then an event waited for, until the
 * application quits or the terminal's input ends; and the terminal given
 * back as it was on every way out. The runner (app.c) calls
 * tb_app_run_terminal() for a profile whose front is a terminal. */
#include "app_internal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool tb_app_open_terminal(tb_app *app)
{
    const tb_terminal_options options = {.mouse = true, .bracketed_paste = true};
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    app->terminal = app->desc->terminal;
    if (app->terminal == NULL)
    {
        if (tb_terminal_open(&options, &app->terminal, &error) != TB_TERMINAL_OK)
        {
            tb_app_fail(app, "no terminal", error.message);
            return false;
        }
        app->owns_terminal = true;
    }
    app->was_raw = tb_terminal_is_raw(app->terminal);
    /* coverage-off: only a terminal the system takes away refuses these */
    if (!app->was_raw && tb_terminal_enter_raw(app->terminal, &error) != TB_TERMINAL_OK)
    {
        tb_app_fail(app, "the terminal could not be made raw", error.message);
        return false;
    }
    if (tb_screen_open(app->terminal, NULL, &app->screen, &error) != TB_TERMINAL_OK)
    {
        tb_app_fail(app, "the terminal's screen could not be opened", error.message);
        return false;
    }
    /* coverage-on */
    return true;
}

/* Give the user back the terminal as it was. */
static void tb_app_close_terminal(tb_app *app)
{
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
        tb_app_fail(app, "the terminal could not be written", error.message);
        return false;
    }
    /* coverage-on */
    return true;
}

/* Draw, then wait for an event and give it to the application, until it
 * quits, the terminal's input ends, or the frames asked for are drawn. */
static void tb_app_loop_terminal(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;
    uint64_t drawn = 0;

    while (!app->quitting)
    {
        tb_terminal_event event = {0};
        tb_terminal_error error = TB_TERMINAL_ERROR_INIT;
        if (!tb_app_draw_terminal(app))
        {
            return;
        }
        drawn++;
        if (app->desc->frames > 0 && drawn >= app->desc->frames)
        {
            return;
        }
        const tb_terminal_result result =
            tb_terminal_read(app->terminal, TB_TERMINAL_WAIT_FOREVER, &event, &error);
        if (result == TB_TERMINAL_CLOSED)
        {
            return;
        }
        /* coverage-off: a wait without end does not time out, and only a
         * terminal the system takes away cannot be read */
        if (result == TB_TERMINAL_TIMEOUT)
        {
            continue;
        }
        if (result != TB_TERMINAL_OK)
        {
            tb_app_fail(app, "the terminal could not be read", error.message);
            return;
        }
        /* coverage-on */
        if (event.type == TB_TERMINAL_EVENT_RESIZE && event.size.columns > 0 && event.size.rows > 0)
        {
            tb_screen_resize(app->screen, &event.size);
        }
        if (callbacks->terminal_event != NULL)
        {
            callbacks->terminal_event(app, &event, callbacks->user);
        }
    }
}

void tb_app_run_terminal(tb_app *app)
{
    if (tb_app_open_terminal(app))
    {
        if (tb_app_start(app))
        {
            tb_app_loop_terminal(app);
        }
        tb_app_stop(app);
    }
    tb_app_close_terminal(app);
}
