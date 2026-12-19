/* The application runner, the productivity layer of badger/app.h: the
 * profile chosen, its front run, and what an application reads of any
 * front. Each front opens what it needs with the public functions of the
 * modules beneath it, in a source of its own (app_internal.h); this one
 * names none of those modules. Each opinion is a field of the profile or a
 * setting, and everything opened is handed to the application. */
#include "app_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* The longer side of the window a stub is simulated in, in logical units:
 * what fits a laptop's display with room around it. */
#define TB_APP_SIMULATED_SIDE 800u

/* The size of the window a stub is simulated in: its design's shape, its
 * longer side TB_APP_SIMULATED_SIDE units. */
static void tb_app_simulated_size(const tb_app_profile *profile, uint32_t *width, uint32_t *height)
{
    const uint32_t design_width = profile->policy.design_width;
    const uint32_t design_height = profile->policy.design_height;
    const uint32_t longer = design_width > design_height ? design_width : design_height;

    if (design_width == 0 || design_height == 0)
    {
        return;
    }
    *width = (uint32_t)((uint64_t)design_width * TB_APP_SIMULATED_SIDE / longer);
    *height = (uint32_t)((uint64_t)design_height * TB_APP_SIMULATED_SIDE / longer);
}

/* The description's profile, with the description's own changes, and the
 * shape of a desktop window for a stub that is simulated. */
static void tb_app_choose_profile(tb_app *app)
{
    const tb_app_desc *const desc = app->desc;

    app->profile = desc->profile != NULL ? *desc->profile : *tb_app_profile_desktop();
    if (desc->design_width > 0 && desc->design_height > 0)
    {
        app->profile.policy.design_width = desc->design_width;
        app->profile.policy.design_height = desc->design_height;
    }
    if (desc->orientations != 0)
    {
        app->profile.orientations = desc->orientations;
    }
    if (desc->look != NULL)
    {
        app->profile.look = desc->look;
    }
    if (desc->simulate && app->profile.host != TB_APP_HOST_DESKTOP)
    {
        app->profile.window_mode = TB_WINDOW_MODE_WINDOWED;
        tb_app_simulated_size(&app->profile, &app->profile.window_width,
                              &app->profile.window_height);
    }
}

void tb_app_fail(tb_app *app, const char *what, const char *why)
{
    (void)tb_fmt_print_error("%s: error: %s: %s\n", app->desc->name, what, why);
    app->status = EXIT_FAILURE;
}

/* Call the application's start; false when it refused. */
bool tb_app_start(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (callbacks->start != NULL && !callbacks->start(app, callbacks->user))
    {
        tb_app_fail(app, "the application could not start", "its start returned false");
        return false;
    }
    app->started = true;
    return true;
}

void tb_app_stop(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (app->started && callbacks->stop != NULL)
    {
        callbacks->stop(app, callbacks->user);
    }
    app->started = false;
}

/* ---------------------------------------------------------------------------
 * The runner.
 * ------------------------------------------------------------------------- */

int tb_app_run(const tb_app_desc *desc)
{
    TB_ASSERT(desc != NULL);
    TB_ASSERT_MSG(desc->name != NULL, "an application without a name");
    tb_app *const app = tb_calloc(1, sizeof(*app));
    char why[256] = {0};
    int status = EXIT_SUCCESS;

    app->desc = desc;
    tb_app_choose_profile(app);
    if (!desc->simulate &&
        tb_app_profile_status(&app->profile, why, sizeof(why)) == TB_APP_PROFILE_NOT_IMPLEMENTED)
    {
        (void)tb_fmt_print_error("%s: error: app: tb_app_run: %s\n", desc->name, why);
        tb_free(app);
        return TB_APP_EXIT_NOT_IMPLEMENTED;
    }
    switch (app->profile.front)
    {
    case TB_APP_FRONT_WINDOW:
        tb_app_run_window(app);
        break;
    case TB_APP_FRONT_TERMINAL:
        tb_app_run_terminal(app);
        break;
    case TB_APP_FRONT_NONE:
    case TB_APP_FRONT_COUNT:
        if (desc->callbacks.main != NULL)
        {
            app->status = desc->callbacks.main(app, desc->argument_count, desc->arguments,
                                               desc->callbacks.user);
        }
        break;
    }
    status = app->status;
    tb_free(app);
    return status;
}

const tb_app_profile *tb_app_profile_of(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return &app->profile;
}

const char *tb_app_name(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->desc->name;
}

tb_window *tb_app_window(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->window;
}

tb_window_system *tb_app_window_system(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->system;
}

tb_renderer *tb_app_renderer(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->renderer;
}

tb_gui *tb_app_gui(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->gui;
}

tb_game_loop *tb_app_loop(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->loop;
}

tb_settings *tb_app_settings(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->settings;
}

const tb_engine_settings *tb_app_engine_settings(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->engine;
}

tb_font_catalog *tb_app_fonts(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->catalog;
}

tb_terminal *tb_app_terminal(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->terminal;
}

tb_screen *tb_app_screen(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->screen;
}

void tb_app_set_camera(tb_app *app, const tb_camera *camera)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT(camera != NULL);
    app->camera = *camera;
}

void tb_app_set_clear(tb_app *app, tb_vec4 color)
{
    TB_ASSERT(app != NULL);
    app->clear = color;
    app->clear_chosen = true;
}

void tb_app_quit(tb_app *app, int status)
{
    TB_ASSERT(app != NULL);
    app->status = status;
    app->quitting = true;
    if (app->quit_front != NULL)
    {
        app->quit_front(app);
    }
}
