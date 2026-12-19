/* The application runner's program with no front, and the console profile
 * that names it: a command-line program, which is its `main`, or a daemon,
 * which is its `tick` at a period until it is told to quit or asked to
 * stop. Nothing is opened, and no module of a window or a terminal is
 * named, so that a console program on the runner carries neither. */
#include "app_internal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static const tb_app_profile tb_app_console = {
    .name = "console",
    .title = "Console program",
    .summary = "A command-line program or a daemon: arguments, streams and an exit code.",
    .version = 1,
    .front = TB_APP_FRONT_NONE,
    .driver = &tb_app_none_front,
    .host = TB_APP_HOST_DESKTOP,
    .input = TB_APP_INPUT_KEYS};

const tb_app_profile *tb_app_profile_console(void)
{
    return &tb_app_console;
}

const tb_app_front_functions *tb_app_front_none(void)
{
    return &tb_app_none_front;
}

static bool tb_app_open_none(tb_app *app)
{
    /* A daemon's first tick is a period after its start. */
    if (app->desc->callbacks.main == NULL)
    {
        tb_app_begin_ticks(app);
    }
    return true;
}

/* One step: the program, whole; or a wait for the next tick, and the tick. */
static bool tb_app_step_none(tb_app *app)
{
    const tb_app_desc *const desc = app->desc;

    if (desc->callbacks.main != NULL)
    {
        app->status =
            desc->callbacks.main(app, desc->argument_count, desc->arguments, desc->callbacks.user);
        return false;
    }
    if (desc->callbacks.tick == NULL || tb_app_stop_requested(app))
    {
        return false;
    }
    tb_app_wait_until(app, tb_app_tick_due(app));
    /* Whatever ended the wait, a request to stop comes before a tick. */
    if (tb_app_stop_requested(app))
    {
        return false;
    }
    if (tb_app_run_tick(app) && desc->frames > 0 && app->time.tick >= desc->frames)
    {
        return false;
    }
    return true;
}

static void tb_app_close_none(tb_app *app)
{
    tb_app_finish_work(app);
}

const tb_app_front_functions tb_app_none_front = {.front = TB_APP_FRONT_NONE,
                                                  .open_front = tb_app_open_none,
                                                  .step = tb_app_step_none,
                                                  .close_front = tb_app_close_none};
